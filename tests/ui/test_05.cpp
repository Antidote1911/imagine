#include "common.h"

class UiTest05 : public UiTests {
    Q_OBJECT
private slots:
    // Créer un rectangle : 100 × 100 à chaque fois, et une largeur de 0 ne crée rien (PhotoCraft 409d9424a5)
    void createRectangleDialog()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        Session* s = w.currentSession();
        const auto create = [&](double width, double expected) {
            QTimer::singleShot(0, this, [=] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                auto* field = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("shapeWidth"));
                QCOMPARE(field->value(), expected);
                QVERIFY(!dlg->findChild<QCheckBox*>(QStringLiteral("fromCenter"))->isChecked());
                field->setValue(width);
                dlg->findChild<QCheckBox*>(QStringLiteral("fromCenter"))->setChecked(true);
                dlg->accept();
            });
            emit c->shapeDialogRequested(QPointF(150, 150));
        };
        w.setTool(Tool::Rectangle);
        const int before = s->doc().layerCount();
        create(0, 100);
        QCOMPARE(s->doc().layerCount(), before);
        create(60, 100);
        QCOMPARE(s->doc().layerCount(), before + 1);
        create(0, 100); // pas la dernière taille
        QCOMPARE(s->doc().layerCount(), before + 1);

        // Créer une ellipse et Créer un triangle partent de la taille de la forme active du même genre (#13229, #24004)
        const auto open = [&](std::pair<double, double> expected, double width) {
            QTimer::singleShot(0, this, [=] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                QCOMPARE(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("shapeWidth"))->value(), expected.first);
                QCOMPARE(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("shapeHeight"))->value(), expected.second);
                dlg->findChild<QDoubleSpinBox*>(QStringLiteral("shapeWidth"))->setValue(width);
                dlg->findChild<QDoubleSpinBox*>(QStringLiteral("shapeHeight"))->setValue(40);
                dlg->accept();
            });
            emit c->shapeDialogRequested(QPointF(150, 150));
        };
        w.setTool(Tool::EllipseShape);
        open({100, 100}, 70); // le rectangle actif : valeurs retenues (100 × 100 au départ)
        open({70, 40}, 50);   // l'ellipse active
        s->addLayer();         // un calque de pixels : 100 × 100
        open({100, 100}, 50);
        w.setTool(Tool::Triangle);
        open({50, 40}, 80);   // l'ellipse active : valeurs retenues
        open({80, 40}, 30);   // le triangle actif, d'après son contour
        // Créer un polygone : le contour du polygone actif, ou 100 × 100 sur un calque de pixels
        w.setTool(Tool::Polygon);
        s->addLayer();
        open({100, 100}, 90);
        const img::Layer* made = s->doc().activeLayer();
        std::array<double, 4> b{1e300, 1e300, -1e300, -1e300};
        for (const img::Subpath& sp : made->vmask->path.subpaths) {
            const auto sb = img::subpathBounds(sp);
            b = {std::min(b[0], sb[0]), std::min(b[1], sb[1]), std::max(b[2], sb[2]), std::max(b[3], sb[3])};
        }
        open({std::round(b[2] - b[0]), std::round(b[3] - b[1])}, 55);
    }

    void matchViews()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* a = w.newDocument(2000, 1000, true);
        for (const char* id : {"matchZoom", "matchLocation", "matchRotation", "matchAll"}) // dès un document (PhotoCraft #16890)
            QVERIFY(w.command(QStringLiteral("window.arrange.") + QLatin1String(id))->isEnabled());
        const double alone = a->zoom();
        w.command(QStringLiteral("window.arrange.matchAll"))->trigger();
        QCOMPARE(a->zoom(), alone);
        CanvasWidget* b = w.newDocument(4000, 500, true);
        QTRY_VERIFY(b->width() > 100);
        QVERIFY(w.command(QStringLiteral("window.arrange.matchAll"))->isEnabled());
        // Le document actif (b) : zoom 200 %, centre en (1000, 100), rotation 30°
        b->zoomTo(2.0, QPointF(b->rect().center()));
        b->centerOn({1000, 100});
        b->setViewAngle(30);
        w.command(QStringLiteral("window.arrange.matchZoom"))->trigger();
        QCOMPARE(a->zoom(), 2.0);
        QCOMPARE(a->viewAngle(), 0.0);
        const QPointF from = b->toDoc(QPointF(b->rect().center())); // (1000, 100), ramené dans l'image par les bords
        w.command(QStringLiteral("window.arrange.matchLocation"))->trigger();
        const QPointF center = a->toDoc(QPointF(a->rect().center()));
        QVERIFY(std::abs(center.x() - from.x() / 4000 * 2000) < 1); // la même position relative
        QVERIFY(std::abs(center.y() - from.y() / 500 * 1000) < 1);
        const auto place = [&] { return a->viewRotation().map(a->fromDoc({1000, 500})); };
        a->centerOn({900, 450}); // le centre de l'image est visible, hors du milieu : il garde sa place (PhotoCraft #28288)
        const QPointF kept = place();
        w.command(QStringLiteral("window.arrange.matchRotation"))->trigger();
        QCOMPARE(a->viewAngle(), 30.0);
        QVERIFY(QLineF(place(), kept).length() < 1e-6 && QLineF(kept, QPointF(a->rect().center())).length() > 100);
        // Hors de vue, il vient au milieu, même quand l'angle est déjà le bon
        a->centerOn({0, 0});
        w.command(QStringLiteral("window.arrange.matchRotation"))->trigger();
        QVERIFY(QLineF(place(), QRectF(a->rect()).center()).length() < 1e-6);
        // Une petite image reste entière dans la vue, au bord le plus proche
        {
            CanvasWidget* small = w.newDocument(300, 200, true);
            QTRY_VERIFY(small->width() > 100);
            w.findChild<DocumentArea*>()->tabs()->setCurrentIndex(1);
            b->setViewAngle(0);
            b->centerOn({3900, 480});
            w.command(QStringLiteral("window.arrange.matchLocation"))->trigger();
            QVERIFY(small->fromDoc({0, 0}).x() >= 0 && small->fromDoc({300, 200}).x() <= small->width());
            QVERIFY(small->fromDoc({0, 0}).y() >= 0 && small->fromDoc({300, 200}).y() <= small->height());
            QVERIFY(w.closeDocumentView(small));
            w.findChild<DocumentArea*>()->tabs()->setCurrentIndex(1);
        }
        // Tout faire correspondre
        b->zoomTo(0.5, QPointF(b->rect().center()));
        b->setViewAngle(0);
        w.command(QStringLiteral("window.arrange.matchAll"))->trigger();
        QCOMPARE(a->zoom(), 0.5);
        QCOMPARE(a->viewAngle(), 0.0);
    }

    void workspaceCapture()
    {
        QSettings settings;
        const auto move = toolBindings(Tool::Move);
        const auto clean = qScopeGuard([&] {
            setToolBindings({{Tool::Move, move}});
            settings.clear();
        });
        settings.clear();
        const auto rulers = QStringLiteral("view.rulers");
        const auto duplicate = QStringLiteral("image.duplicate");
        const auto open = QStringLiteral("file.open");
        const QString base = QStringLiteral("custom:Défaut");
        const QString custom = QStringLiteral("custom:Retouche");
        {
            MainWindow w;
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            w.newWorkspace(QStringLiteral("Défaut"), {true, true, true});
            w.selectWorkspace(QStringLiteral("essentials"));
            w.close();
        }
        // Un autre ensemble, avec une commande sans touche, un raccourci secondaire et un outil masqué.
        settings.setValue(QStringLiteral("shortcuts/") + rulers, QStringLiteral("Ctrl+Alt+F11"));
        settings.setValue(QStringLiteral("alternateShortcuts/") + rulers, QStringList{QStringLiteral("Ctrl+Alt+F12")});
        settings.setValue(QStringLiteral("shortcuts/") + open, QString());
        settings.setValue(QStringLiteral("menus/hidden"), QStringList{duplicate});
        settings.setValue(QStringLiteral("menus/colors"), QVariantMap{{open, 2}});
        settings.setValue(QStringLiteral("menus/set"), QStringLiteral("Photo"));
        settings.setValue(QStringLiteral("keyboard/set"), QStringLiteral("Touches photo"));
        setToolBindings({{Tool::Move, {}}});
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        ToolbarLayout bar = ToolbarLayout::defaults();
        bar.groups.erase(std::find(bar.groups.begin(), bar.groups.end(), std::vector<Tool>{Tool::Frame}));
        bar.extras.push_back(Tool::Frame);
        w.setToolbarLayout(bar);
        const auto keys = w.command(rulers)->shortcuts();
        QCOMPARE(keys.size(), 2);
        QVERIFY(w.command(open)->shortcuts().isEmpty());
        w.newWorkspace(QStringLiteral("Touches"), {true, false, false});
        w.newWorkspace(QStringLiteral("Menus"), {false, true, false});
        w.newWorkspace(QStringLiteral("Barre"), {false, false, true});
        QTimer::singleShot(0, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto finish = qScopeGuard([&] { dlg->accept(); });
            dlg->findChild<QLineEdit*>(QStringLiteral("workspaceName"))->setText(QStringLiteral("Retouche"));
            for (const char* id : {"workspaceShortcuts", "workspaceMenus", "workspaceToolbar"}) {
                auto* box = dlg->findChild<QCheckBox*>(QLatin1String(id));
                QVERIFY(box && box->isEnabled() && !box->isChecked());
                box->click();
            }
        });
        w.command(QStringLiteral("workspace.new"))->trigger();
        QCOMPARE(w.workspace(), custom);
        w.selectWorkspace(base);
        QCOMPARE(w.command(rulers)->shortcuts(), QList<QKeySequence>{QKeySequence(QStringLiteral("Ctrl+R"))});
        QVERIFY(!w.command(open)->shortcuts().isEmpty() && !w.command(duplicate)->property(ColorMenu::kHidden).toBool());
        QCOMPARE(toolBindings(Tool::Move), move);
        QCOMPARE(w.toolBox()->toolbarLayout(), ToolbarLayout::defaults());
        w.selectWorkspace(QStringLiteral("custom:Menus"));
        QVERIFY(w.command(duplicate)->property(ColorMenu::kHidden).toBool());
        QCOMPARE(w.command(open)->property(ColorMenu::kColor).toInt(), 2);
        QCOMPARE(w.command(rulers)->shortcuts().size(), 1);
        QCOMPARE(w.toolBox()->toolbarLayout(), ToolbarLayout::defaults());
        w.selectWorkspace(base);
        w.selectWorkspace(QStringLiteral("custom:Touches"));
        QCOMPARE(w.command(rulers)->shortcuts(), keys);
        QVERIFY(w.command(open)->shortcuts().isEmpty() && !w.command(duplicate)->property(ColorMenu::kHidden).toBool());
        QVERIFY(toolBindings(Tool::Move).isEmpty());
        QCOMPARE(w.toolBox()->toolbarLayout(), ToolbarLayout::defaults());
        w.selectWorkspace(base);
        w.selectWorkspace(QStringLiteral("custom:Barre"));
        QCOMPARE(w.toolBox()->toolbarLayout(), bar);
        QCOMPARE(w.command(rulers)->shortcuts().size(), 1);
        QVERIFY(!w.command(duplicate)->property(ColorMenu::kHidden).toBool());
        w.selectWorkspace(custom);
        QCOMPARE(w.command(rulers)->shortcuts(), keys);
        QCOMPARE(settings.value(QStringLiteral("keyboard/set")).toString(), QStringLiteral("Touches photo"));
        QCOMPARE(settings.value(QStringLiteral("menus/set")).toString(), QStringLiteral("Photo"));
        QVERIFY(w.command(duplicate)->property(ColorMenu::kHidden).toBool());
        QCOMPARE(w.toolBox()->toolbarLayout(), bar);
        w.setToolbarLayout(ToolbarLayout::defaults());
        w.selectWorkspace(base);
        w.selectWorkspace(custom);
        QCOMPARE(w.toolBox()->toolbarLayout(), ToolbarLayout::defaults());
        w.resetWorkspace();
        QCOMPARE(w.toolBox()->toolbarLayout(), bar);
        // Un espace limité aux panneaux, même en remplacement, laisse les réglages courants en place.
        w.newWorkspace(QStringLiteral("Retouche"));
        w.selectWorkspace(base);
        w.selectWorkspace(custom);
        QCOMPARE(w.toolBox()->toolbarLayout(), ToolbarLayout::defaults());
        QCOMPARE(w.command(rulers)->shortcuts().size(), 1);
        QVERIFY(!w.command(duplicate)->property(ColorMenu::kHidden).toBool());
    }

    // Chaque espace garde sa barre d'options, montrée ou masquée (PhotoCraft #31226) ; Échap après un clic dans le panneau
    // Calques va au canevas, pas en Mode Masque (#28386)
    void workspaceOptionsBarAndLayersEscape()
    {
        QSettings().remove(QStringLiteral("workspace"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("workspace")); });
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        Session* s = w.newDocument(100, 80, true)->session();
        auto* bar = w.findChild<OptionsBar*>();
        QAction* toggle = bar->toggleViewAction();
        QVERIFY(toggle->isChecked());
        const QString base = w.workspace();
        const QString other = base == QStringLiteral("painting") ? QStringLiteral("essentials") : QStringLiteral("painting");
        toggle->trigger();
        QVERIFY(!bar->isVisible());
        w.selectWorkspace(other);
        QVERIFY(bar->isVisible());
        w.selectWorkspace(base);
        QVERIFY(!bar->isVisible());
        w.newWorkspace(QStringLiteral("Sans barre"));
        w.selectWorkspace(other);
        QVERIFY(bar->isVisible());
        w.selectWorkspace(QStringLiteral("custom:Sans barre"));
        QVERIFY(!bar->isVisible());
        toggle->trigger();
        w.selectWorkspace(QStringLiteral("essentials"));
        if (!bar->isVisible()) toggle->trigger();
        s->addLayer();
        s->combineSelection(img::Mask::rect(100, 80, {10, 10, 30, 30}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        w.setTool(Tool::Eyedropper); // le Lasso et les rectangles de sélection gardent la sélection (PhotoCraft #33060, #34073)
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        const auto press = [&] {
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualItemRect(list->item(0)).center());
            list->setFocus(Qt::MouseFocusReason);
            QTest::keyClick(list, Qt::Key_Escape);
        };
        press();
        QVERIFY(!s->doc().hasSelection());
        QCOMPARE(s->doc().active(), 1);
        s->combineSelection(img::Mask::rect(100, 80, {10, 10, 30, 30}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        list->setFocus(Qt::TabFocusReason);
        QTest::keyClick(list, Qt::Key_Escape);
        QVERIFY(s->doc().hasSelection());
    }

    // Outils de base : une barre d'outils à elle, gardée avec ses changements ; celle des autres espaces revient ensuite
    // (PhotoCraft #27197)
    void coreToolsWorkspace()
    {
        QSettings().remove(QStringLiteral("workspace"));
        QSettings().remove(QStringLiteral("window/docks"));
        QSettings().remove(QStringLiteral("window/icons"));
        MainWindow w;
        w.resize(1300, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto restore = qScopeGuard([&] {
            w.selectWorkspace(QStringLiteral("essentials"));
            w.setToolbarLayout(ToolbarLayout::defaults());
            QSettings().remove(QStringLiteral("workspace"));
        });
        const auto without = [](Tool hidden) {
            ToolbarLayout l = ToolbarLayout::defaults();
            for (auto& g : l.groups) std::erase(g, hidden);
            std::erase_if(l.groups, [](const auto& g) { return g.empty(); });
            l.extras = {hidden};
            return l;
        };
        const auto now = [&] { return w.toolBox()->toolbarLayout(); };
        const auto choose = [&](const char* id) { w.selectWorkspace(QLatin1String(id)); };
        const auto count = [](const ToolbarLayout& l) {
            size_t n = l.extras.size();
            for (const auto& g : l.groups) n += g.size();
            return n;
        };
        const auto open = [&](const char* id) { return w.command(QStringLiteral("window.panel.") + QLatin1String(id))->isChecked(); };
        const ToolbarLayout mine = without(Tool::Frame), edited = without(Tool::Crop);
        w.setToolbarLayout(mine);
        w.command(QStringLiteral("window.workspace.coreTools"))->trigger();
        const ToolbarLayout core = now();
        QCOMPARE(core.groups.size(), size_t(16));
        QCOMPARE(count(core), count(mine));
        QVERIFY(std::ranges::find(core.extras, Tool::Eraser) != core.extras.end());
        QVERIFY(open("properties") && open("adjustments") && open("layers") && !open("channels") && !open("paths") && !open("color"));
        QVERIFY(w.shownIconPanels().contains(QStringLiteral("history")) && !w.shownIconPanels().contains(QStringLiteral("navigator")));
        w.setToolbarLayout(edited);
        choose("coreTools");
        QCOMPARE(now(), edited);
        choose("painting"); // la barre partagée avec Les indispensables
        QCOMPARE(now(), mine);
        choose("essentials");
        QCOMPARE(now(), mine);
        choose("coreTools");
        QCOMPARE(now(), edited);
        w.resetWorkspace();
        QCOMPARE(now(), core);
        // Un espace enregistré ici, avec ou sans sa barre, laisse la barre partagée intacte
        for (const bool captures : {false, true}) {
            choose("coreTools");
            w.newWorkspace(QStringLiteral("Petit"), {false, false, captures});
            QCOMPARE(now(), captures ? core : mine);
            choose("coreTools");
            QCOMPARE(now(), core);
            choose("custom:Petit");
            QCOMPARE(now(), captures ? core : mine);
            choose("essentials");
            QCOMPARE(now(), mine);
        }
    }

    void workspaces()
    {
        QSettings().remove(QStringLiteral("workspace"));
        QSettings().remove(QStringLiteral("window/docks")); // la disposition par défaut, pas celle d'un autre test
        QSettings().remove(QStringLiteral("window/icons"));
        MainWindow w;
        w.resize(1300, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        const auto open = [&](const char* id) {
            if (QLatin1String(id) == QLatin1String("panelIcons")) {
                for (auto* d : w.findChildren<ads::CDockWidget*>())
                    if (d->objectName() == QLatin1String(id)) return !d->isClosed();
                return false;
            }
            return w.command(QStringLiteral("window.panel.") + QLatin1String(id))->isChecked(); // ouvert, même en onglet caché
        };
        QCOMPARE(w.workspace(), QStringLiteral("essentials"));
        QVERIFY(w.command(QStringLiteral("window.workspace.essentials"))->isChecked());
        QCOMPARE(w.command(QStringLiteral("workspace.reset"))->text(), QStringLiteral("Réinitialiser Les indispensables"));
        // Rien à supprimer : la commande reste active et le dit (PhotoCraft #28125)
        const auto nothingToDelete = [&] {
            bool said = false;
            QTimer::singleShot(0, &w, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                said = box && box->text().startsWith(QStringLiteral("Il n'y a aucun espace de travail à supprimer."));
                if (auto* any = qobject_cast<QDialog*>(QApplication::activeModalWidget())) any->reject();
            });
            QAction* remove = w.command(QStringLiteral("workspace.delete"));
            if (!remove->isEnabled()) return false;
            remove->trigger();
            return said;
        };
        // Aucun espace de l'utilisateur, et tous les prédéfinis déjà supprimés sauf l'actif (PhotoCraft #26020)
        for (const char* id : {"coreTools", "graphicAndWeb", "motion", "painting", "photography", "pixelArt"}) QVERIFY(w.deleteWorkspace(QLatin1String(id)));
        QVERIFY(nothingToDelete());
        QSettings().remove(QStringLiteral("workspace/deletedBuiltin"));
        w.deleteWorkspace(QStringLiteral("motion")); // refait le menu
        QSettings().remove(QStringLiteral("workspace/deletedBuiltin"));
        // Peinture : Couleur et Calques, ni Propriétés ni colonne d'icônes (règle de PhotoCraft)
        w.command(QStringLiteral("window.workspace.painting"))->trigger();
        QCOMPARE(w.workspace(), QStringLiteral("painting"));
        QVERIFY(open("color") && open("swatches") && open("layers") && open("channels"));
        QVERIFY(!open("properties") && !open("adjustments"));
        QVERIFY(w.shownIconPanels().isEmpty());
        QVERIFY(!open("panelIcons"));
        QCOMPARE(w.command(QStringLiteral("workspace.reset"))->text(), QStringLiteral("Réinitialiser Peinture"));
        // Photographie : Navigation et Historique en icônes, Propriétés, Calques
        w.command(QStringLiteral("window.workspace.photography"))->trigger();
        QVERIFY(open("properties") && open("layers") && !open("color"));
        QCOMPARE(w.shownIconPanels(), (QStringList{QStringLiteral("navigator"), QStringLiteral("histogram"), QStringLiteral("info"), QStringLiteral("history"),
                                                   QStringLiteral("actions"), QStringLiteral("layerComps")}));
        // Une modification est gardée par l'espace jusqu'à Réinitialiser
        w.command(QStringLiteral("window.panel.layers"))->trigger(); // ferme Calques
        QVERIFY(!open("layers"));
        w.command(QStringLiteral("window.workspace.essentials"))->trigger();
        QVERIFY(open("layers") && open("color") && open("properties"));
        QCOMPARE(w.shownIconPanels().size(), 8); // avec Formes et Paramètres de forme
        w.command(QStringLiteral("window.workspace.photography"))->trigger();
        QVERIFY(!open("layers"));
        w.command(QStringLiteral("workspace.reset"))->trigger();
        QVERIFY(open("layers"));
        // Nouvel espace : la disposition actuelle, sous son nom, coché après les prédéfinis
        w.command(QStringLiteral("window.panel.properties"))->trigger();
        QTimer::singleShot(0, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* name = dlg->findChild<QLineEdit*>(QStringLiteral("workspaceName"));
            QCOMPARE(name->text(), QStringLiteral("Espace de travail 1"));
            name->setText(QStringLiteral("Retouche"));
            dlg->accept();
        });
        w.command(QStringLiteral("workspace.new"))->trigger();
        QCOMPARE(w.workspace(), QStringLiteral("custom:Retouche"));
        QCOMPARE(w.customWorkspaces(), QStringList{QStringLiteral("Retouche")});
        QCOMPARE(w.command(QStringLiteral("workspace.reset"))->text(), QStringLiteral("Réinitialiser Retouche"));
        // Le nom proposé est le premier libre (PhotoCraft #29128)
        const auto offered = [&] {
            QString text;
            QTimer::singleShot(0, [&text] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                if (auto* name = dlg->findChild<QLineEdit*>(QStringLiteral("workspaceName"))) text = name->text();
                dlg->reject();
            });
            w.command(QStringLiteral("workspace.new"))->trigger();
            return text;
        };
        QCOMPARE(offered(), QStringLiteral("Espace de travail 1"));
        // L'espace actif ne se supprime pas : la liste ne montre que les prédéfinis (PhotoCraft #26020)
        QStringList listed;
        QTimer::singleShot(0, [&listed] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            if (auto* list = dlg->findChild<QComboBox*>(QStringLiteral("workspaceList")))
                for (int i = 0; i < list->count(); ++i) listed << list->itemText(i);
            dlg->reject();
        });
        w.command(QStringLiteral("workspace.delete"))->trigger();
        QVERIFY(listed.size() == 7 && !listed.contains(QStringLiteral("Retouche")));
        QVERIFY(!w.deleteWorkspace(QStringLiteral("Retouche")));
        QMenu* menu = nullptr;
        for (QObject* o : w.command(QStringLiteral("window.workspace.pixelArt"))->associatedObjects())
            if (auto* m = qobject_cast<QMenu*>(o)) menu = m;
        QVERIFY(menu);
        const QList<QAction*> items = menu->actions();
        // L'ordre de Photoshop (PhotoCraft #27190, #27197)
        qsizetype previous = -1;
        for (const char* id : {"coreTools", "essentials", "graphicAndWeb", "motion", "painting", "photography", "pixelArt"}) {
            const qsizetype here = items.indexOf(w.command(QStringLiteral("window.workspace.") + QLatin1String(id)));
            QVERIFY(here > previous);
            previous = here;
        }
        // Au-dessus des prédéfinis, avec un séparateur (PhotoCraft #29132)
        const qsizetype at = items.indexOf(w.command(QStringLiteral("window.workspace.coreTools"))) - 2;
        QCOMPARE(items.value(at)->text(), QStringLiteral("Retouche"));
        QVERIFY(items.value(at)->isChecked() && items.value(at + 1)->isSeparator());
        QVERIFY(!w.command(QStringLiteral("window.workspace.photography"))->isChecked());
        // L'espace de l'utilisateur revient tel qu'enregistré
        w.command(QStringLiteral("window.workspace.essentials"))->trigger();
        QVERIFY(open("properties"));
        menu->actions().value(at)->trigger();
        QCOMPARE(w.workspace(), QStringLiteral("custom:Retouche"));
        QVERIFY(!open("properties") && open("layers"));
        // Supprimer : la boîte liste les espaces qui ne sont pas actifs
        w.command(QStringLiteral("window.workspace.essentials"))->trigger();
        QVERIFY(w.command(QStringLiteral("workspace.delete"))->isEnabled());
        QVERIFY(w.deleteWorkspace(QStringLiteral("Retouche")));
        QVERIFY(w.customWorkspaces().isEmpty());
        QCOMPARE(menu->actions().value(at), w.command(QStringLiteral("window.workspace.coreTools"))); // plus de séparateur
        // Verrouiller
        w.command(QStringLiteral("workspace.lock"))->trigger();
        QVERIFY(w.workspaceLocked());
        for (auto* d : w.findChildren<ads::CDockWidget*>())
            if (d->objectName() == QLatin1String("layers")) QVERIFY(!d->features().testFlag(ads::CDockWidget::DockWidgetMovable));
        QSettings().remove(QStringLiteral("window/docks"));
        QSettings().remove(QStringLiteral("window/icons"));
        w.setWorkspaceLocked(false);
        QVERIFY(!w.command(QStringLiteral("workspace.lock"))->isChecked());
        QSettings().remove(QStringLiteral("workspace"));
    }

    void statusBarInfo()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(1000, 800, true);
        QTRY_VERIFY(canvas->width() > 100);
        // Champ du zoom : une valeur tapée puis Entrée
        QLineEdit* zoom = w.zoomField();
        zoom->setText(QStringLiteral("50"));
        emit zoom->editingFinished();
        QCOMPARE(canvas->zoom(), 0.5);
        zoom->setText(QStringLiteral("33,3 %"));
        emit zoom->editingFinished();
        QVERIFY(std::abs(canvas->zoom() - 0.333) < 1e-9);
        QCOMPARE(zoom->text(), QStringLiteral("33,30 %"));
        // Informations du document, au choix
        w.setStatusInfo(MainWindow::StatusInfo::DocumentSizes);
        QCOMPARE(w.statusInfoText(), QStringLiteral("Doc : 2,3M/0 octet")); // 1000 × 800 × 3 ; l'arrière-plan ne compte pas à droite (PhotoCraft #27842)
        w.setStatusInfo(MainWindow::StatusInfo::DocumentDimensions);
        QCOMPARE(w.statusInfoText(), QStringLiteral("1000 px x 800 px (72 ppp)"));
        w.setStatusInfo(MainWindow::StatusInfo::LayerCount);
        QCOMPARE(w.statusInfoText(), QStringLiteral("Calques : 1"));
        canvas->session()->addLayer();
        QCOMPARE(w.findChild<QLabel*>(QStringLiteral("statusInfo"))->text(), QStringLiteral("Calques : 2"));
        // Une échelle à soi se dit (PhotoCraft #27858)
        w.setStatusInfo(MainWindow::StatusInfo::MeasurementScale);
        QCOMPARE(w.statusInfoText(), QStringLiteral("1 pixel = 1,0000 pixels"));
        canvas->session()->setMeasurementScale({150, 2.5, "cm"}, QStringLiteral("Échelle"));
        QCOMPARE(w.statusInfoText(), QStringLiteral("Personnalisée (150 pixels = 2,5000 cm)"));
        w.setStatusInfo(MainWindow::StatusInfo::CurrentTool);
        w.setTool(Tool::Brush);
        QCOMPARE(w.findChild<QLabel*>(QStringLiteral("statusInfo"))->text(), toolName(Tool::Brush));
        // Le choix est gardé
        QCOMPARE(QSettings().value(QStringLiteral("status/info")).toInt(), int(MainWindow::StatusInfo::CurrentTool));
        w.setStatusInfo(MainWindow::StatusInfo::DocumentSizes);
        {
            // Au bas de la zone du document, entre les colonnes de panneaux ; elle en suit la largeur
            QWidget* area = w.findChild<QWidget*>(QStringLiteral("documentsPage"));
            QVERIFY(area && area->isAncestorOf(w.statusBar()));
            const auto left = [&](QWidget* x) { return x->mapTo(&w, QPoint()).x(); };
            QTRY_COMPARE(w.statusBar()->width(), area->width());
            QVERIFY(left(w.statusBar()) >= left(w.toolBox()) + w.toolBox()->width());
            QVERIFY(left(w.statusBar()) + w.statusBar()->width() <= left(w.panelIcons()));
            const int before = w.statusBar()->width();
            w.togglePanels(false);
            QTRY_VERIFY(w.statusBar()->width() > before + 100);
            w.togglePanels(false);
            w.statusBar()->clearMessage();
            QStatusTipEvent tip(QStringLiteral("Essai"));
            QApplication::sendEvent(&w, &tip);
            QCOMPARE(w.statusBar()->currentMessage(), QStringLiteral("Essai"));
        }
    }

    void colorLibraries()
    {
        auto& store = SwatchStore::instance();
        const auto initial = store.groups();
        const auto restore = qScopeGuard([&] { store.setGroups(initial); });
        auto blue = img::SwatchEntry::make("Bleu 130", img::SwatchColor::rgb(0, 0, 1));
        blue.kind = img::SwatchKind::Spot;
        const auto red = img::SwatchEntry::make("Rouge 42", img::SwatchColor::rgb(1, 0, 0));
        const auto ink = img::SwatchEntry::make("Encre 17", img::SwatchColor::cmyk(.25f, .43f, .12f, .53f));
        const auto paper = img::SwatchEntry::make("Papier", img::SwatchColor::lab(100, 0, 0));
        const auto saturated = img::SwatchEntry::make("Outremer", img::SwatchColor::lab(29, 78, -128));
        const auto azure = img::SwatchEntry::make("Azur", img::SwatchColor::lab(32, 65, -110));
        const auto paint = img::SwatchEntry::withPaint("Motif", img::SwatchPaint::Pattern);
        const auto unknown = img::SwatchEntry::make("Inconnue", img::SwatchColor::book(99, {}));
        store.setGroups({{"Impression", {ink, paper}}, {"Vide", {paint, unknown}}, {"Studio", {red, blue}}, {"Lab", {saturated, azure}}});
        const auto saved = store.groups();
        const QColor before(2, 4, 250);
        ColorPickerDialog picker(before, nullptr, {});
        auto* button = picker.findChild<QPushButton*>(QStringLiteral("pickerLibraries"));
        QVERIFY(button && button->isEnabled());
        QSignalSpy changes(&picker, &ColorPickerDialog::currentColorChanged);
        const auto choose = [&](int pass) {
            bool opened = false;
            QTimer::singleShot(0, &picker, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
                QCOMPARE(d->objectName(), QStringLiteral("colorLibraries"));
                opened = true;
                auto* combo = d->findChild<QComboBox*>(QStringLiteral("colorBook"));
                auto* search = d->findChild<QLineEdit*>(QStringLiteral("colorBookSearch"));
                auto* list = d->findChild<QListWidget*>(QStringLiteral("bookColors"));
                auto* info = d->findChild<QLabel*>(QStringLiteral("bookColorInfo"));
                auto* ok = d->findChild<QPushButton*>(QStringLiteral("useBookColor"));
                QVERIFY(combo && search && list && info && ok);
                if (pass == 3) {
                    QCOMPARE(list->count(), 0);
                    QVERIFY(!ok->isEnabled());
                    return;
                }
                QCOMPARE(combo->count(), 4);
                QCOMPARE(list->count(), 6);
                QVERIFY(list->currentItem());
                QCOMPARE(list->currentItem()->text(), QStringLiteral("Bleu 130"));
                QVERIFY(info->text().contains(QStringLiteral("Ton direct")));
                QVERIFY(info->text().contains(QStringLiteral("ΔE76")));
                if (pass == 0) {
                    // La surbrillance de la ligne ne doit pas teinter la nuance.
                    const QImage view = list->viewport()->grab().toImage();
                    const QPoint chip(list->iconSize().width() / 2, list->visualItemRect(list->currentItem()).center().y());
                    QCOMPARE(view.pixelColor(chip * view.devicePixelRatio()), QColor(Qt::blue));
                    if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
                        d->grab().save(dir + QStringLiteral("/bibliotheques.png"));
                    // Outremer s'affiche en bleu pur, mais Azur est plus proche en Lab avant écrêtage.
                    combo->setCurrentIndex(3);
                    QCOMPARE(list->currentItem()->text(), QStringLiteral("Azur"));
                    list->setCurrentRow(0);
                    QVERIFY(info->text().startsWith(QStringLiteral("Outremer\n")));
                    QVERIFY(info->text().contains(QStringLiteral("#0000FF")));
                    combo->setCurrentIndex(1);
                    QCOMPARE(list->count(), 2);
                    search->setText(QStringLiteral("42"));
                    QVERIFY(!ok->isEnabled());
                    QCOMPARE(list->count(), 0);
                    combo->setCurrentIndex(2);
                    QVERIFY(ok->isEnabled());
                    QCOMPARE(list->currentItem()->text(), QStringLiteral("Rouge 42"));
                    QTest::keyClick(search, Qt::Key_Escape);
                } else if (pass == 1) {
                    search->setText(QStringLiteral(" BLEU "));
                    QCOMPARE(list->count(), 1);
                    ok->click();
                } else {
                    search->setText(QStringLiteral("17"));
                    QCOMPARE(list->count(), 1);
                    QTest::keyClick(list, Qt::Key_Return);
                }
            });
            button->click();
            QVERIFY(opened);
        };
        choose(0);
        QCOMPARE(changes.count(), 0);
        QCOMPARE(picker.color(), before);
        choose(1);
        QCOMPARE(picker.color(), QColor(Qt::blue));
        QCOMPARE(changes.count(), 1);
        choose(2);
        QCOMPARE(changes.count(), 2);
        QCOMPARE(picker.findChild<QSpinBox*>(QStringLiteral("pickerC"))->value(), 25);
        QCOMPARE(picker.findChild<QSpinBox*>(QStringLiteral("pickerM"))->value(), 43);
        QCOMPARE(picker.findChild<QSpinBox*>(QStringLiteral("pickerY"))->value(), 12);
        QCOMPARE(picker.findChild<QSpinBox*>(QStringLiteral("pickerK"))->value(), 53);
        QCOMPARE(store.groups(), saved);
        store.setGroups({});
        choose(3);
    }

    void colorPicker()
    {
        // Une couleur plus précise que les champs, ou plus claire que le blanc (32 bits), reste intacte sans autre choix
        for (const QColor& exact : {QColor::fromRgbF(0.30123f, 0.5f, 0.70456f), QColor::fromRgbF(1.5f, 0.25f, 0.f)}) {
            ColorPickerDialog keep(exact, nullptr, {});
            QCOMPARE(keep.color(), exact);
            const int red = exact.red();
            auto* field = keep.findChild<QSpinBox*>(QStringLiteral("pickerR"));
            QCOMPARE(field->value(), red);
            field->setValue(12);
            QCOMPARE(keep.color(), QColor(12, exact.green(), exact.blue()));
        }
        ColorPickerDialog dlg(QColor(255, 0, 0), nullptr, QStringLiteral("Sélecteur de couleurs (couleur de premier plan)"));
        dlg.show();
        const auto spin = [&](const char* name) { return dlg.findChild<QSpinBox*>(QLatin1String(name))->value(); };
        // Champs de Photoshop pour le rouge pur
        QCOMPARE(spin("pickerH"), 0);
        QCOMPARE(spin("pickerS"), 100);
        QCOMPARE(spin("pickerB"), 100);
        QCOMPARE(spin("pickerR"), 255);
        QCOMPARE(spin("pickerG"), 0);
        QCOMPARE(dlg.findChild<QLineEdit*>(QStringLiteral("pickerHex"))->text(), QStringLiteral("FF0000"));
        QCOMPARE(spin("pickerLabL"), 54); // Lab D50 de Photoshop : 54, 81, 70 à un près
        QVERIFY(std::abs(spin("pickerLabA") - 81) <= 1);
        QVERIFY(std::abs(spin("pickerLabB") - 70) <= 1);
        QCOMPARE(spin("pickerM"), 95); // par le profil couché intégré, comme PhotoCraft
        QCOMPARE(spin("pickerY"), 100);
        // Teinte choisie : le carré va du blanc (en haut à gauche) à la teinte pure (en haut à droite), noir en bas
        QCOMPARE(dlg.colorAtField(0, 0), QColor(255, 255, 255));
        QCOMPARE(dlg.colorAtField(1, 0), QColor(255, 0, 0));
        QCOMPARE(dlg.colorAtField(0.5, 1), QColor(0, 0, 0));
        // Un clic dans le carré : saturation et luminosité ; la bande : la teinte
        dlg.pickField(0.5, 0.5);
        QCOMPARE(spin("pickerS"), 50);
        QCOMPARE(spin("pickerB"), 50);
        dlg.pickStrip(2.0 / 3.0); // 120° : vert
        QCOMPARE(spin("pickerH"), 120);
        QCOMPARE(dlg.color().green(), 128);
        // Un gris garde sa teinte
        dlg.findChild<QSpinBox*>(QStringLiteral("pickerS"))->setValue(0);
        QCOMPARE(spin("pickerH"), 120);
        // Saisie RVB et hexadécimale
        dlg.findChild<QSpinBox*>(QStringLiteral("pickerR"))->setValue(10);
        QCOMPARE(dlg.color().red(), 10);
        auto* hex = dlg.findChild<QLineEdit*>(QStringLiteral("pickerHex"));
        hex->setText(QStringLiteral("3366CC"));
        emit hex->editingFinished();
        QCOMPARE(dlg.color(), QColor(0x33, 0x66, 0xcc));
        // CMJN saisi
        {
            // Les encres passent par le profil (PhotoCraft) : C et M restent sous 100 % de noir, et les champs gardent la saisie
            const int c = spin("pickerC"), m = spin("pickerM");
            dlg.findChild<QSpinBox*>(QStringLiteral("pickerK"))->setValue(100);
            QVERIFY(dlg.color().red() <= 2 && dlg.color().green() <= 2 && dlg.color().blue() < 20);
            QVERIFY(spin("pickerC") == c && spin("pickerM") == m && spin("pickerK") == 100);
        }
        // Alertes : hors impression et hors Web, chacune avec la couleur proche, qu'un clic prend
        dlg.setColor(QColor(0, 0, 255));
        QVERIFY(dlg.printable() && !dlg.webColor());
        const QColor near = *dlg.printable();
        dlg.findChild<QToolButton*>(QStringLiteral("pickerGamut"))->click();
        QCOMPARE(dlg.color(), near);
        dlg.setColor(QColor(120, 130, 140));
        QVERIFY(!dlg.printable());
        QCOMPARE(dlg.webColor(), std::optional(QColor(102, 153, 153)));
        dlg.findChild<QToolButton*>(QStringLiteral("pickerNotWeb"))->click();
        QCOMPARE(dlg.color(), QColor(102, 153, 153));
        QVERIFY(!dlg.webColor());
        // Bande du rouge : le carré montre bleu (x) et vert (y)
        dlg.setColor(QColor(200, 10, 20));
        dlg.setChannel(ColorPickerDialog::Channel::Red);
        QCOMPARE(dlg.colorAtField(1, 0), QColor(200, 255, 255));
        dlg.pickStrip(1); // rouge à 0
        QCOMPARE(dlg.color().red(), 0);
        // Couleurs Web uniquement : multiples de 51
        dlg.setColor(QColor(100, 30, 240));
        dlg.findChild<QCheckBox*>(QStringLiteral("pickerWeb"))->setChecked(true);
        QCOMPARE(dlg.color(), QColor(102, 51, 255));
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            dlg.setColor(QColor(40, 120, 200));
            dlg.setChannel(ColorPickerDialog::Channel::Hue);
            dlg.findChild<QCheckBox*>(QStringLiteral("pickerWeb"))->setChecked(false);
            dlg.adjustSize();
            dlg.grab().save(dir + QStringLiteral("/selecteur-couleurs.png"));
        }
        // Ajouter au nuancier : la boîte « Nom du nuancier », puis la nuance au bout du nuancier
        {
            SwatchStore::instance().reset();
            SwatchesPanel panel(nullptr);
            const int before = panel.swatchCount();
            dlg.findChild<QCheckBox*>(QStringLiteral("pickerWeb"))->setChecked(false);
            dlg.setColor(QColor(12, 34, 56));
            QTimer::singleShot(0, [] {
                auto* name = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
                QVERIFY(name);
                QCOMPARE(name->textValue(), QStringLiteral("Nuancier 1"));
                name->accept();
            });
            dlg.findChild<QPushButton*>(QStringLiteral("pickerAddSwatch"))->click();
            QCOMPARE(panel.swatchCount(), before + 1);
            // Dans le premier groupe, à sa fin (PhotoCraft, swatches.add sans groupe)
            const img::SwatchGroup& first = SwatchStore::instance().groups().front();
            QCOMPARE(SwatchStore::display(first.entries.back()), QColor(12, 34, 56));
            QCOMPARE(QString::fromStdString(first.entries.back().name), QStringLiteral("Nuancier 1"));
            SwatchStore::instance().reset();
        }
        // Annuler rend une couleur invalide, OK la couleur choisie
        QTimer::singleShot(0, [] {
            auto* d = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            d->setColor(QColor(1, 2, 3));
            d->accept();
        });
        QCOMPARE(ColorPickerDialog::getColor(Qt::white, nullptr, QString()), QColor(1, 2, 3));
        QTimer::singleShot(0, [] {
            if (auto* d = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget())) d->reject();
        });
        QVERIFY(!ColorPickerDialog::getColor(Qt::white, nullptr, QString()).isValid());
    }

    // Document 32 bits : R, V et B en virgule flottante, aux valeurs des pixels (PhotoCraft, 91c4551534)
    void colorPickerLight()
    {
        using Light = std::array<float, 3>;
        const auto off = qScopeGuard([] { ColorPickerDialog::setLight(false); });
        const auto field = [](ColorPickerDialog& d, const char* name) { return d.findChild<QDoubleSpinBox*>(QLatin1String(name)); };
        ColorPickerDialog::setLight(false);
        {
            ColorPickerDialog whole(Qt::red, nullptr, {});
            whole.useLight(); // document 8 ou 16 bits : les champs entiers
            QVERIFY(!field(whole, "pickerR") && whole.findChild<QSpinBox*>(QStringLiteral("pickerR")));
        }
        ColorPickerDialog::setLight(true);
        QColor typed;
        {
            ColorPickerDialog dlg(Qt::black, nullptr, {});
            dlg.useLight();
            dlg.show();
            auto *r = field(dlg, "pickerR"), *g = field(dlg, "pickerG"), *b = field(dlg, "pickerBl");
            QVERIFY(r && g && b && !dlg.findChild<QSpinBox*>(QStringLiteral("pickerR")));
            const QLocale locale = r->locale();
            r->setFocus();
            r->selectAll();
            QTest::keyClicks(r, QStringLiteral("2") + locale.decimalPoint() + QStringLiteral("5"));
            g->setFocus();
            g->selectAll();
            QTest::keyClicks(g, QStringLiteral("0") + locale.decimalPoint() + QStringLiteral("1234567"));
            b->setFocus();
            b->selectAll();
            QTest::keyClicks(b, QStringLiteral("-0") + locale.decimalPoint() + QStringLiteral("25"));
            typed = dlg.color();
            QVERIFY(lightOf(typed) == (Light{2.5f, 0.1234567f, -0.25f}));
            QCOMPARE(typed.red(), 255);
            QCOMPARE(typed.blue(), 0);
            QTest::keyClick(b, Qt::Key_Up);
            QCOMPARE(lightOf(dlg.color())[2], 0.75f);
            QTest::keyClick(b, Qt::Key_Down, Qt::ShiftModifier);
            QCOMPARE(lightOf(dlg.color())[2], -9.25f);
        }
        {
            // Rouvert : mêmes valeurs, même quand un champ perd le focus sans saisie
            ColorPickerDialog dlg(typed, nullptr, {});
            dlg.useLight();
            QCOMPARE(field(dlg, "pickerG")->text(), QStringLiteral("0") + field(dlg, "pickerG")->locale().decimalPoint() + QStringLiteral("1234567"));
            auto* hex = dlg.findChild<QLineEdit*>(QStringLiteral("pickerHex"));
            emit hex->editingFinished();
            QCOMPARE(dlg.color(), typed);
            // La bande du vert ne change que le vert ; le carré garde la composante de la bande
            dlg.setChannel(ColorPickerDialog::Channel::Green);
            dlg.pickStrip(0);
            QVERIFY(lightOf(dlg.color()) == (Light{2.5f, 1.f, -0.25f}));
            dlg.setChannel(ColorPickerDialog::Channel::Red);
            dlg.pickField(1, 1);
            QVERIFY(lightOf(dlg.color()) == (Light{2.5f, 0.f, 1.f}));
            // Couleur hexadécimale saisie, même égale à celle montrée : elle ne dépasse plus le blanc
            dlg.setColor(typed);
            hex->selectAll();
            QTest::keyClicks(hex, typed.name().mid(1));
            emit hex->editingFinished();
            QVERIFY(lightOf(dlg.color())[0] == 1.f && lightOf(dlg.color())[2] == 0.f);
            dlg.setColor(typed);
            dlg.findChild<QCheckBox*>(QStringLiteral("pickerWeb"))->setChecked(true);
            QVERIFY(lightOf(dlg.color())[0] == 1.f && lightOf(dlg.color())[2] == 0.f);
        }
        {
            // D'un lancement à l'autre
            QTemporaryDir directory;
            QSettings prefs(directory.filePath(QStringLiteral("tools.ini")), QSettings::IniFormat);
            ToolState tools, back;
            tools.foreground = typed;
            tools.background = QColor(12, 34, 56);
            saveToolSettings(prefs, tools);
            loadToolSettings(prefs, back);
            QVERIFY(lightOf(back.foreground) == (Light{2.5f, 0.1234567f, -0.25f}));
            QCOMPARE(back.background, QColor(12, 34, 56));
        }
        // Les outils posent ces valeurs
        MainWindow w;
        w.resize(1100, 740);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, true);
        Session* s = canvas->session();
        QVERIFY(img::convertDepth(s->doc(), img::SampleType::F32, false, "", ""));
        emit s->layersChanged();
        w.tools().foreground = typed;
        w.tools().background = lightColor({0.33334f, 1.25f, 4.f});
        const auto at = [&](int x, int y) {
            float px[4] = {};
            const img::Plane& plane = *s->doc().activeLayer();
            img::readNative(plane.pixels, *plane.pixels.color(), {x, y, 1, 1}, px);
            return Light{px[0], px[1], px[2]};
        };
        const auto near = [](const Light& a, const Light& b) {
            for (size_t i = 0; i < 3; ++i)
                if (std::abs(a[i] - b[i]) > 1e-5f) return false;
            return true;
        };
        const Light fg{2.5f, 0.1234567f, -0.25f}, bg{0.33334f, 1.25f, 4.f};
        QVERIFY(s->fill(s->docColor(toToolColor(w.tools().background)), {}, QStringLiteral("Remplir")));
        QVERIFY(near(at(3, 3), bg));
        // Pinceau, Crayon puis Pot de peinture sur le canevas
        for (const Tool tool : {Tool::Brush, Tool::Pencil, Tool::PaintBucket}) {
            QVERIFY(s->fill(s->docColor(toToolColor(w.tools().background)), {}, QStringLiteral("Remplir")));
            w.setTool(tool);
            w.tools().brush.size = w.tools().pencil.size = 9;
            w.tools().brush.hardness = 1;
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->rect().center());
            bool painted = false;
            for (int y = 0; y < 30 && !painted; ++y)
                for (int x = 0; x < 40 && !painted; ++x) painted = near(at(x, y), fg);
            QVERIFY2(painted, qPrintable(QString::number(int(tool))));
        }
        // La Pipette reprend les valeurs du document
        QVERIFY(s->fill(s->docColor(toToolColor(w.tools().background)), {}, QStringLiteral("Remplir")));
        const auto picked = s->pickColor({5, 5}, 1);
        QVERIFY(picked && near(lightOf(*picked), bg));
        // Pinceau mélangeur et Peinture au doigt
        w.tools().mixer = {.wet = 0, .load = 1, .mix = 0, .flow = 1};
        w.tools().mixerBrush.size = 9;
        w.tools().mixerBrush.hardness = 1;
        auto& smudge = w.tools().retouchSettings(Tool::Smudge);
        smudge.brush.size = 9;
        smudge.brush.hardness = 1;
        smudge.retouch.fingerPainting = true;
        for (const Tool tool : {Tool::MixerBrush, Tool::Smudge}) {
            QVERIFY(s->fill(img::ToolColor(0, 0, 0, 255), {}, QStringLiteral("Remplir")));
            w.setTool(tool);
            w.tools().retouchSettings(Tool::Smudge).retouch.strength = 1;
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->rect().center());
            float most = 0;
            for (int y = 0; y < 30; ++y)
                for (int x = 0; x < 40; ++x) most = std::max(most, at(x, y)[0]);
            QVERIFY2(tool == Tool::Smudge ? most > 1.5f : std::abs(most - fg[0]) < 1e-5f, qPrintable(QString::number(most)));
        }
        // Contour (par sa boîte), Gomme sur l'arrière-plan et forme en pixels posent ces valeurs
        const auto count = [&](const Light& c) {
            int n = 0;
            for (int y = 0; y < 30; ++y)
                for (int x = 0; x < 40; ++x) n += near(at(x, y), c);
            return n;
        };
        const auto pos = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        };
        const auto blank = [&] { QVERIFY(s->fill(img::ToolColor(0, 0, 0, 255), {}, QStringLiteral("Remplir"))); };
        blank();
        s->combineSelection(img::Mask::rect(40, 30, {10, 10, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            dlg->findChild<QSpinBox*>(QStringLiteral("strokeWidth"))->setValue(2);
            dlg->findChild<QRadioButton*>(QStringLiteral("strokePosition0"))->setChecked(true);
            dlg->accept();
        });
        w.command(QStringLiteral("edit.stroke"))->trigger();
        QCOMPARE(count(fg), 10 * 10 - 6 * 6);
        s->deselect();
        blank();
        w.setTool(Tool::Eraser);
        w.tools().eraser.size = 9;
        w.tools().eraser.hardness = 1;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, pos(20, 15));
        QVERIFY(count(bg) > 30 && count(fg) == 0);
        blank();
        w.setTool(Tool::Rectangle);
        const auto shapeMode = std::exchange(w.tools().shape.mode, ToolState::ShapeMode::Pixels);
        drag(pos(5, 5), pos(25, 20));
        w.tools().shape.mode = shapeMode;
        QVERIFY(near(at(15, 12), fg) && near(at(35, 25), {0, 0, 0}));
        blank();
        w.setTool(Tool::Gradient);
        w.tools().gradient.classic = true;
        w.tools().gradient.dither = false;
        w.tools().gradient.preset = GradientSettings{}.preset; // premier plan vers arrière-plan
        drag(pos(10, 15), pos(30, 15));
        // Le mélange des couleurs du dégradé s'arrête au blanc et au noir (PhotoCraft gradient_bake)
        const auto held = [](const Light& c, const Light& v) {
            for (size_t i = 0; i < 3; ++i)
                if (std::abs(c[i] - std::clamp(v[i], 0.f, 1.f)) > 1e-3f) return false;
            return true;
        };
        QVERIFY2(held(at(2, 15), fg) && held(at(38, 15), bg), qPrintable(QStringLiteral("%1 %2").arg(at(2, 15)[0]).arg(at(38, 15)[2])));
        // Un clic de la Pipette, puis Alt pour l'arrière-plan : la valeur du pixel, pas celle de l'écran
        QVERIFY(s->fill(s->docColor(toToolColor(w.tools().foreground)), {}, QStringLiteral("Remplir")));
        s->combineSelection(img::Mask::rect(40, 30, {20, 0, 20, 30}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(s->fill(s->docColor(toToolColor(w.tools().background)), {}, QStringLiteral("Remplir")));
        s->deselect();
        w.setTool(Tool::Eyedropper);
        w.tools().foreground = Qt::black;
        w.tools().background = Qt::white;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, pos(2, 15));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, pos(38, 15));
        QVERIFY(near(lightOf(w.tools().foreground), fg) && near(lightOf(w.tools().background), bg));
        // Remplacement de couleur et Gomme d'arrière-plan refusent une image RVB 32 bits et ne changent rien (PhotoCraft #11923, #11912)
        QSignalSpy refused(canvas, &CanvasWidget::refused);
        for (const Tool tool : {Tool::ColorReplacement, Tool::BackgroundEraser}) {
            w.setTool(tool);
            refused.clear();
            const int states = s->history().count();
            QObject turn; // sans alerte, la minuterie s'arrête ici et ne valide pas la boîte d'un autre essai
            QTimer::singleShot(0, &turn, [&] { // l'alerte, si c'en est une
                if (auto* box = qobject_cast<QDialog*>(QApplication::activeModalWidget())) box->accept();
            });
            QTest::mouseClick(canvas, Qt::LeftButton, {}, pos(2, 15));
            QCOMPARE(refused.count(), 1);
            QVERIFY(refused[0][0].toString().contains(QStringLiteral("32 bits par couche")));
            QCOMPARE(s->history().count(), states);
            QVERIFY(near(at(2, 15), fg));
        }
        // Un document 8 bits prend la couleur montrée
        Session* small = w.newDocument(20, 20, true)->session();
        QVERIFY(small->fill(small->docColor(toToolColor(typed)), {}, QStringLiteral("Remplir")));
        const img::Rgba8 shown = small->doc().activeLayer()->pixelAt(4, 4);
        QVERIFY(shown.r == typed.red() && shown.g == typed.green() && shown.b == typed.blue());
    }

    // Document 32 bits : texte, formes, Couleur unie, Remplir derrière, plan de travail, comptage, arrêts et panneau Couleur
    void layerColorsBeyondWhite()
    {
        using Light = std::array<float, 3>;
        const auto off = qScopeGuard([] { ColorPickerDialog::setLight(false); });
        const Light fg{2.5f, 0.1234567f, -0.25f}, other{4.f, 0.5f, -1.f};
        const auto near = [](const Light& a, const Light& b) {
            for (size_t i = 0; i < 3; ++i)
                if (std::abs(a[i] - b[i]) > 1e-4f) return false;
            return true;
        };
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(120, 80, true)->session();
        QVERIFY(img::convertDepth(s->doc(), img::SampleType::F32, false, "", ""));
        emit s->layersChanged();
        QCoreApplication::processEvents();
        w.tools().foreground = lightColor(fg);
        const auto at = [&](int x, int y) {
            std::array<float, 4> px{};
            s->doc().compositeNative({x, y, 1, 1}, px.data());
            return Light{px[0], px[1], px[2]};
        };
        // Le sélecteur s'ouvre en virgule flottante sur la couleur du calque ; from reçoit celle qu'il montre
        Light from{};
        const auto pick = [&](const Light& c) {
            QTimer::singleShot(0, qApp, [&from, c] {
                auto* d = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
                if (!d) return;
                const char* names[] = {"pickerR", "pickerG", "pickerBl"};
                for (size_t i = 0; i < 3; ++i)
                    if (auto* f = d->findChild<QDoubleSpinBox*>(QLatin1String(names[i]))) {
                        from[i] = static_cast<float>(f->value());
                        f->setValue(c[i]);
                    }
                d->accept();
            });
        };
        // Remplir derrière puis Couleur unie : la couleur de premier plan même ; la boîte en choisit une autre
        w.command(QStringLiteral("layer.fillBehind"))->trigger();
        QVERIFY(near(at(5, 5), fg));
        pick(other);
        QVERIFY(runSolidColorFill(&w, s, s->doc().active(), QStringLiteral("Couleur")));
        QVERIFY(from == fg);
        QVERIFY(near(at(5, 5), other));
        // Une forme, puis son Fond
        const int shape = s->newShapeLayer(img::rectShape(10, 10, 40, 40), s->docColor(toToolColor(w.tools().foreground)), QStringLiteral("Forme"));
        QVERIFY(near(at(30, 30), fg));
        s->setShapeColor(shape, toToolColor(lightColor({1.5f, 3, 0})));
        QVERIFY(near(at(30, 30), {1.5f, 3, 0}));
        // Un texte de deux couleurs que l'écran montre de même : chaque lettre garde la sienne
        {
            img::TextContent t;
            t.text = "MM";
            t.family = QApplication::font().family().toStdString();
            t.size = 40;
            t.color = toolRgb(lightColor({2, 2, 2}), true);
            img::CharRun run;
            run.start = 1;
            run.style = t;
            run.style.color = toolRgb(lightColor({8, 8, 8}), true);
            t.runs = {run};
            t.m = {1, 0, 0, 1, 10, 60};
            img::Layer l;
            l.text = std::make_shared<const img::TextContent>(t);
            l.pixels.setColor(std::make_shared<const img::DocumentColor>(s->doc().color));
            renderTextLayer(l);
            int first = 0, second = 0, odd = 0;
            for (int y = 0; y < 80; ++y)
                for (int x = 0; x < 120; ++x) {
                    float px[4] = {};
                    img::readNative(l.pixels, s->doc().color, {x, y, 1, 1}, px);
                    if (px[3] < .9f) continue;
                    ++(near({px[0], px[1], px[2]}, {2, 2, 2}) ? first : near({px[0], px[1], px[2]}, {8, 8, 8}) ? second : odd);
                }
            QVERIFY2(first > 50 && second > 50 && !odd, qPrintable(QStringLiteral("%1 %2 %3").arg(first).arg(second).arg(odd)));
        }
        // Le champ de couleur du texte garde ces valeurs
        w.tools().setTextColor(lightColor(fg));
        QVERIFY(lightOf(w.tools().textColor()) == fg);
        // Un groupe de comptage et un plan de travail
        s->addCount({5, 5});
        const Session* view = s;
        s->editCountGroup([&](img::CountGroup& g) { g.color = view->keptColor(toToolColor(lightColor(fg))); }, QStringLiteral("Couleur"));
        QVERIFY(s->doc().countGroups[0].color.light == fg);
        QVERIFY(lightOf(toolColor(s->doc().countGroups[0].color)) == fg);
        s->makeArtboard({0, 0, 120, 80}, QStringLiteral("Plan"), {.background = img::Artboard::Background::Custom, .color = toToolColor(lightColor(other))});
        for (int i = 0; i < s->doc().layerCount(); ++i) // l'ancien arrière-plan est entré dans le plan
            if (!s->doc().layer(i).group) s->doc().layer(i).visible = false;
        QVERIFY(near(at(100, 70), other));
        // Un arrêt de dégradé reste de 0 à 1
        {
            ColorPickerDialog dlg(QColor::fromRgbF(.5f, .5f, .5f), nullptr, {});
            dlg.useLight(true);
            auto* r = dlg.findChild<QDoubleSpinBox*>(QStringLiteral("pickerR"));
            QVERIFY(r);
            r->setValue(3);
            QCOMPARE(r->value(), 1.);
            r->setValue(.25);
            r->stepBy(1);
            QVERIFY(qAbs(r->value() - .26) < 1e-6);
        }
        // Le panneau Couleur montre la couleur sans la changer ; un curseur donne une couleur de 0 à 1
        ToolState tools;
        tools.foreground = lightColor(fg);
        ColorPanel panel(&tools);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        for (int m = 0; m < ColorPanel::ModeCount; ++m) {
            panel.setMode(static_cast<ColorPanel::Mode>(m));
            panel.refresh();
            QCoreApplication::processEvents();
            QVERIFY(lightOf(tools.foreground) == fg);
        }
        // Un document 8 bits prend les couleurs montrées
        Session* small = w.newDocument(20, 20, true)->session();
        small->fillBehind(toolRgb(lightColor(fg), true), QStringLiteral("Fond"));
        QCOMPARE(small->doc().activeLayer()->fill->color[0], 1.f);
        small->addCount({5, 5});
        small->editCountGroup([&](img::CountGroup& g) { g.color = small->keptColor(toToolColor(lightColor(fg))); }, QStringLiteral("Couleur"));
        QVERIFY(!small->doc().countGroups[0].color.light);
    }

    // Avec une police plus large que celle des essais, les champs de la barre d'options s'élargissent (« 10 % » du Lissage était coupé)
    void barFieldsFollowTheFont()
    {
        const QFont before = QApplication::font();
        const auto restore = qScopeGuard([&] { QApplication::setFont(before); });
        QFont wide = before;
        wide.setPointSizeF(before.pointSizeF() * 1.3);
        QApplication::setFont(wide);
        MainWindow w;
        w.resize(1920, 1080);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(400, 300, false);
        auto* bar = w.findChild<OptionsBar*>();
        QVERIFY(bar);
        QStringList cut;
        int fields = 0;
        for (const Tool t : {Tool::Brush, Tool::Eraser, Tool::Pencil, Tool::Move, Tool::MagicWand, Tool::Gradient, Tool::Type, Tool::Rectangle}) {
            w.setTool(t);
            QApplication::processEvents();
            for (auto* s : bar->findChildren<QSpinBox*>()) {
                auto* edit = s->findChild<QLineEdit*>();
                if (!s->isVisibleTo(bar) || !edit || s->minimumWidth() != s->maximumWidth()) continue;
                QStyleOptionFrame option;
                option.initFrom(edit);
                const int room = edit->style()->subElementRect(QStyle::SE_LineEditContents, &option, edit).width() - 4;
                const QString text = QString::number(s->maximum()) + s->suffix();
                ++fields;
                if (edit->fontMetrics().horizontalAdvance(text) > room) cut << QStringLiteral("%1 %2 %3 > %4").arg(toolName(t), s->objectName(), text).arg(room);
            }
        }
        // Opacité et Fond du panneau Calques
        auto* layers = w.findChild<LayersPanel*>();
        QVERIFY(layers);
        for (auto* s : layers->findChildren<QSpinBox*>()) {
            auto* edit = s->findChild<QLineEdit*>();
            if (!s->isVisibleTo(layers) || !edit) continue;
            QStyleOptionFrame option;
            option.initFrom(edit);
            const int room = edit->style()->subElementRect(QStyle::SE_LineEditContents, &option, edit).width() - 4;
            ++fields;
            if (edit->fontMetrics().horizontalAdvance(QStringLiteral("100 %")) > room) cut << QStringLiteral("Calques %1 > %2").arg(s->objectName()).arg(room);
        }
        QVERIFY(fields > 8);
        QVERIFY2(cut.isEmpty(), qPrintable(cut.join(QLatin1Char('\n'))));
    }

    // Aucun champ de nombre ne coupe ses valeurs extrêmes, aucune liste son choix de départ : barre d'options de chaque
    // outil, chaque panneau
    void shownValuesFit()
    {
        MainWindow w;
        w.resize(1920, 1080);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, false);
        QTRY_VERIFY(canvas->width() > 50);
        QStringList cut;
        int spins = 0, combos = 0;
        const auto check = [&](QWidget* root, const QString& where) {
            for (auto* s : root->findChildren<QAbstractSpinBox*>()) {
                auto* edit = s->findChild<QLineEdit*>();
                if (!s->isVisibleTo(root) || !edit || edit->text().isEmpty()) continue;
                QStyleOptionFrame option;
                option.initFrom(edit);
                const int room = edit->style()->subElementRect(QStyle::SE_LineEditContents, &option, edit).width() - 4;
                ++spins;
                QString text = edit->text();
                QStringList bounds;
                if (auto* q = qobject_cast<QSpinBox*>(s)) bounds << q->prefix() + QString::number(q->minimum()) + q->suffix() << q->prefix() + QString::number(q->maximum()) + q->suffix();
                if (auto* q = qobject_cast<QDoubleSpinBox*>(s))
                    for (const double v : {q->minimum(), q->maximum()}) bounds << q->prefix() + q->textFromValue(v) + q->suffix();
                for (const QString& b : bounds)
                    if (edit->fontMetrics().horizontalAdvance(b) > edit->fontMetrics().horizontalAdvance(text)) text = b;
                const int need = edit->fontMetrics().horizontalAdvance(text);
                if (need > room) cut << QStringLiteral("%1 | champ %2 « %3 » %4 > %5").arg(where, s->objectName(), text).arg(need).arg(room);
            }
            for (auto* c : root->findChildren<QComboBox*>()) {
                if (!c->isVisibleTo(root) || c->currentText().isEmpty() || c->isEditable()) continue;
                QStyleOptionComboBox option;
                option.initFrom(c);
                const int room = c->style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxEditField, c).width();
                ++combos;
                const int need = c->fontMetrics().horizontalAdvance(c->currentText());
                if (need > room) cut << QStringLiteral("%1 | liste %2 « %3 » %4 > %5").arg(where, c->objectName(), c->currentText()).arg(need).arg(room);
            }
        };
        auto* bar = w.findChild<OptionsBar*>();
        QVERIFY(bar);
        for (const auto& group : toolGroups())
            for (const Tool t : group) {
                w.setTool(t);
                QApplication::processEvents();
                check(bar, toolName(t));
            }
        for (auto* dock : w.findChildren<ads::CDockWidget*>()) {
            if (dock->objectName().startsWith(QStringLiteral("document")) || !dock->widget()) continue;
            if (dock->isClosed()) dock->toggleView(true);
            dock->setAsCurrentTab();
            QApplication::processEvents();
            check(dock, dock->windowTitle());
        }
        QVERIFY(spins > 100 && combos > 50); // le parcours a bien vu les barres et les panneaux
        QVERIFY2(cut.isEmpty(), qPrintable(QLatin1Char('\n') + cut.join(QLatin1Char('\n'))));
    }

    // Panneau Couleur : les bornes de chaque curseur se lisent en entier, dans toutes les vues (« 255 » était coupé à « 2 »)
    void colorPanelFieldsFit()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* panel = w.findChild<ColorPanel*>();
        QVERIFY(panel);
        int seen = 0;
        for (int m = 0; m < ColorPanel::ModeCount; ++m) {
            panel->setMode(m);
            QApplication::processEvents();
            for (auto* s : panel->findChild<QWidget*>(QStringLiteral("colorBody"))->findChildren<QSpinBox*>()) {
                auto* edit = s->findChild<QLineEdit*>();
                QVERIFY(edit);
                QStyleOptionFrame option;
                option.initFrom(edit);
                // QLineEdit garde 2 pixels de chaque côté du texte
                const int room = edit->style()->subElementRect(QStyle::SE_LineEditContents, &option, edit).width() - 4;
                for (const int v : {s->minimum(), s->maximum()})
                    QVERIFY2(edit->fontMetrics().horizontalAdvance(QString::number(v)) <= room, qPrintable(QStringLiteral("vue %1, %2 : %3").arg(m).arg(v).arg(room)));
                ++seen;
            }
        }
        QVERIFY(seen > 10);
    }

    // Panneau Couleur : vues, curseurs par modèle, rampe, alertes, carré modifié
    void colorPanelModes()
    {
        QSettings().remove(QStringLiteral("colorPanel"));
        ToolState tools;
        tools.foreground = QColor(200, 100, 50);
        tools.background = QColor(10, 20, 30);
        ColorPanel panel(&tools);
        panel.resize(300, 220);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        const auto spin = [&](int i) { return panel.findChild<QWidget*>(QStringLiteral("colorBody"))->findChild<QSpinBox*>(QStringLiteral("colorChannel%1").arg(i)); };
        const QString out = qEnvironmentVariable("IMAGINE_CAPTURES");
        const auto capture = [&](const char* name) {
            if (!out.isEmpty()) panel.grab().save(out + QStringLiteral("/couleur-%1.png").arg(QLatin1String(name)));
        };
        QCOMPARE(panel.mode(), ColorPanel::HueCube);
        capture("cube");
        // Chaque vue rend la couleur telle quelle ; ses valeurs y ramènent
        for (int m = 0; m < ColorPanel::ModeCount; ++m) {
            panel.setMode(m);
            QCOMPARE(tools.foreground, QColor(200, 100, 50));
            QApplication::processEvents();
            QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            capture(qPrintable(QString::number(m)));
        }
        panel.setMode(ColorPanel::GrayscaleSlider);
        QCOMPARE(spin(0)->value(), 51); // 1 − (0,299 R + 0,587 V + 0,114 B)
        panel.setChannel(0, 25);
        QCOMPARE(tools.foreground, QColor(191, 191, 191));
        panel.setMode(ColorPanel::CmykSliders);
        const auto inks = img::rgbToCmyk({1, 0, 0});
        panel.setColor(QColor(255, 0, 0));
        for (int i = 0; i < 4; ++i) QCOMPARE(spin(i)->value(), int(std::lround(inks[size_t(i)] * 100)));
        // Encres gardées telles que saisies
        spin(0)->setValue(35);
        spin(3)->setValue(12);
        QCOMPARE(spin(0)->value(), 35);
        QCOMPARE(spin(3)->value(), 12);
        const auto rgb = img::cmykToRgb({0.35f, inks[1], inks[2], 0.12f});
        QCOMPARE(tools.foreground.green(), int(std::lround(rgb[1] * 255)));
        // Maj : les autres couches suivent en proportion
        panel.setMode(ColorPanel::RgbSliders);
        panel.setColor(QColor(200, 100, 50));
        const auto anchor = panel.values();
        panel.setChannel(0, 100, &anchor);
        QCOMPARE(tools.foreground, QColor(100, 50, 25));
        panel.setChannel(0, 200, &anchor);
        QCOMPARE(tools.foreground, QColor(200, 100, 50));
        // Un glisser sur la piste ; ses deux bouts sont 0 et 255
        auto* track = panel.findChild<QWidget*>(QStringLiteral("colorBody"))->findChild<QWidget*>(QStringLiteral("colorTrack2"));
        QApplication::processEvents(); // la vue vient d'être faite : sa place
        QTest::mouseClick(track, Qt::LeftButton, {}, QPoint(track->width() - 1, 5));
        QCOMPARE(tools.foreground, QColor(200, 100, 255));
        // Web : paliers de 51, et l'alerte
        panel.setMode(ColorPanel::WebSliders);
        QVERIFY(panel.webColor());
        auto* web = panel.findChild<QToolButton*>(QStringLiteral("webWarning"));
        QVERIFY(web->isVisible());
        web->click();
        QCOMPARE(tools.foreground, QColor(204, 102, 255));
        QVERIFY(!web->isVisible());
        panel.setChannel(0, 60);
        QCOMPARE(tools.foreground.red(), 51);
        // Hors impression : la couleur proche
        panel.setMode(ColorPanel::HueCube);
        panel.setColor(QColor(0, 0, 255));
        const auto near = panel.printable();
        QVERIFY(near);
        panel.findChild<QToolButton*>(QStringLiteral("gamutWarning"))->click();
        QCOMPARE(tools.foreground, *near);
        // Un gris garde la teinte du cube : le carré en bas à gauche, puis en haut à droite
        panel.setColor(QColor(0, 255, 0));
        auto* cube = panel.findChild<QWidget*>(QStringLiteral("colorCube"));
        QApplication::processEvents(); // la vue vient d'être faite : sa place
        const int side = cube->width() - 28;
        const auto drag = [cube](QPointF to) {
            QMouseEvent down(QEvent::MouseButtonPress, {5, 5}, cube->mapToGlobal(QPointF(5, 5)), Qt::LeftButton, Qt::LeftButton, {});
            QMouseEvent move(QEvent::MouseMove, to, cube->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, {});
            QMouseEvent up(QEvent::MouseButtonRelease, to, cube->mapToGlobal(to), Qt::LeftButton, Qt::NoButton, {});
            for (QMouseEvent* e : {&down, &move, &up}) QApplication::sendEvent(cube, e);
        };
        drag({-3, -3});
        QCOMPARE(tools.foreground, QColor(255, 255, 255));
        drag({side - 1.0, -3});
        QCOMPARE(tools.foreground, QColor(0, 255, 0));
        // Roue : rouge à droite de l'anneau
        panel.setMode(ColorPanel::Wheel);
        auto* wheel = panel.findChild<QWidget*>(QStringLiteral("colorWheel"));
        QApplication::processEvents(); // la vue vient d'être faite : sa place
        const QPointF mid = QRectF(wheel->rect()).center();
        QTest::mouseClick(wheel, Qt::LeftButton, {}, (mid + QPointF(std::min(wheel->width(), wheel->height()) / 2.0 - 6, 0)).toPoint());
        QCOMPARE(tools.foreground, QColor(255, 0, 0));
        // Rampe : blanc en haut du spectre, gris, bouts des couleurs actuelles ; Alt prend pour l'autre carré
        panel.setMode(ColorPanel::RgbSliders);
        QCOMPARE(panel.rampColor(0.3, 0), QColor(255, 255, 255));
        QCOMPARE(panel.rampColor(0, 0.5), QColor(255, 0, 0));
        panel.setRamp(ColorPanel::CmykSpectrum);
        QVERIFY(!img::printableWarning({float(panel.rampColor(0.66, 0.5).redF()), float(panel.rampColor(0.66, 0.5).greenF()), float(panel.rampColor(0.66, 0.5).blueF())}, nullptr)
                || panel.rampColor(0.66, 0.5) != QColor::fromHsvF(0.66f, 1, 1));
        panel.setRamp(ColorPanel::CurrentColors);
        QCOMPARE(panel.rampColor(0, 0), QColor(255, 0, 0));
        QCOMPARE(panel.rampColor(1, 0), QColor(10, 20, 30));
        panel.setRamp(ColorPanel::GrayscaleRamp);
        panel.pickRamp(1, 0, true);
        QCOMPARE(tools.background, QColor(0, 0, 0));
        panel.setWebSafeRamp(true);
        QCOMPARE(panel.rampColor(0.49, 0).red() % 51, 0);
        panel.setWebSafeRamp(false);
        auto* ramp = panel.findChild<QWidget*>(QStringLiteral("colorRamp"));
        QApplication::processEvents(); // la vue vient d'être faite : sa place
        QTest::mouseClick(ramp, Qt::LeftButton, Qt::ShiftModifier, QPoint(3, 3));
        QCOMPARE(panel.ramp(), ColorPanel::CurrentColors);
        // Un clic sur le carré d'arrière-plan le donne à modifier
        auto* well = panel.findChild<ColorWell*>();
        QTest::mouseClick(well, Qt::LeftButton, {}, QPoint(36, 36));
        QVERIFY(panel.editsBackground());
        panel.setChannel(1, 90);
        QCOMPARE(tools.background, QColor(0, 90, 0));
        QCOMPARE(tools.foreground, QColor(255, 0, 0));
        panel.editBackground(false);
        // Couche alpha ciblée : le curseur N et la rampe de gris, sans changer les réglages
        panel.setDocument(nullptr, true);
        QCOMPARE(panel.mode(), ColorPanel::GrayscaleSlider);
        QCOMPARE(panel.ramp(), ColorPanel::GrayscaleRamp);
        panel.setDocument(nullptr, false);
        QCOMPARE(panel.mode(), ColorPanel::RgbSliders);
        // Profil du document : d'autres encres pour la même couleur
        panel.setMode(ColorPanel::CmykSliders);
        panel.setColor(QColor(0, 0, 0));
        const auto coated = panel.values();
        panel.setDocument(img::cmykSpaceFor(img::IccProfile::builtin("coated-fogra39")), false);
        QVERIFY(panel.values() != coated);
        QSettings().remove(QStringLiteral("colorPanel"));
    }

    void panelContextMenus()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        Session* s = canvas->session();
        s->addLayer();
        s->addLayer();
        QCOMPARE(s->history().count(), 3);
        // Historique : Supprimer l'état 1 retire aussi le suivant, le document revient à l'ouverture
        auto* history = w.findChild<HistoryPanel*>();
        QVERIFY(history);
        auto* hlist = history->findChild<QListWidget*>();
        QTRY_COMPARE(hlist->count(), 4); // l'instantané d'ouverture, puis les trois états
        const auto rightClick = [](QListWidget* list, int row) {
            const QPoint at = list->visualItemRect(list->item(row)).center();
            QContextMenuEvent ev(QContextMenuEvent::Mouse, at, list->viewport()->mapToGlobal(at));
            QApplication::sendEvent(list->viewport(), &ev);
        };
        history->contextChoice_ = 5; // Avancer, Reculer, ---, Nouveau document, Nouvel instantané, Supprimer
        rightClick(hlist, history->stateRow(1));
        QCOMPARE(s->history().count(), 1);
        QCOMPARE(s->doc().layerCount(), 1);
        // Couches : Nouvelle couche, puis Supprimer la couche
        ChannelsPanel* channels = nullptr; // le panneau peut flotter hors de la fenêtre
        for (QWidget* x : QApplication::allWidgets())
            if (x->objectName() == QStringLiteral("channelsPanel")) channels = qobject_cast<ChannelsPanel*>(x);
        QVERIFY(channels);
        auto* clist = channels->findChild<QListWidget*>(QStringLiteral("channelList"));
        QTRY_VERIFY(clist->count() >= 4);
        channels->contextChoice_ = 3; // Dupliquer, Supprimer, ---, Nouvelle couche… (sa boîte d'options)
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("newChannelOptions"));
            dlg->accept();
        });
        rightClick(clist, 0);
        QCOMPARE(s->doc().channels.size(), size_t(1));
        QTRY_VERIFY(clist->count() >= 5);
        channels->contextChoice_ = 1; // Supprimer la couche
        rightClick(clist, clist->count() - 1);
        QCOMPARE(s->doc().channels.size(), size_t(0));
    }

    void editTextByDoubleClick()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        Session* s = canvas->session();
        img::TextContent t;
        t.text = "Bonjour";
        t.size = 48;
        t.m = {1, 0, 0, 1, 40, 100};
        const int layer = s->newTextLayer(t);
        s->commit(QStringLiteral("Texte"));
        s->setActiveLayer(0);
        // Vignette du panneau : outil Texte, tout le texte sélectionné
        w.setTool(Tool::Move);
        QVERIFY(canvas->editTextLayer(layer));
        QVERIFY(canvas->isEditingText());
        canvas->commitText();
        // Outil Déplacement : double-clic sur le texte dans l'image
        w.setTool(Tool::Move);
        QVERIFY(!canvas->isEditingText());
        QPointF on;
        for (int y = 60; y < 110 && on.isNull(); ++y)
            for (int x = 40; x < 200 && on.isNull(); ++x)
                if (canvas->textLayerUnder({x + 0.5, y + 0.5}) == layer) on = {x + 0.5, y + 0.5};
        QVERIFY(!on.isNull());
        QTest::mouseDClick(canvas, Qt::LeftButton, {}, canvas->fromDoc(on).toPoint());
        QTRY_VERIFY(canvas->isEditingText());
        QCOMPARE(w.tools().tool, Tool::Type);
        QCOMPARE(s->doc().active(), layer);
    }

    void layerStyleCheckboxClick()
    {
        // Cocher un effet dans la liste de la boîte Style de calque, à la souris (plantait : la ligne cliquée était
        // détruite pendant le clic)
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(120, 80, true);
        Session* s = canvas->session();
        s->addLayer();
        const int layer = s->doc().active();
        bool done = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            auto* list = dlg->findChild<QTreeWidget*>(QStringLiteral("styleList"));
            QVERIFY(list);
            QTRY_VERIFY(list->isVisible());
            for (const QString& name : {QStringLiteral("Ombre portée"), QStringLiteral("Contour"), QStringLiteral("Lueur externe")}) {
                const auto items = list->findItems(name, Qt::MatchExactly | Qt::MatchRecursive);
                QVERIFY(!items.isEmpty());
                QTreeWidgetItem* it = items.first();
                QStyleOptionViewItem opt;
                opt.initFrom(list->viewport());
                opt.rect = list->visualItemRect(it);
                opt.features |= QStyleOptionViewItem::HasCheckIndicator;
                const QRect box = list->style()->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &opt, list);
                QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, box.center());
                QApplication::processEvents();
                const auto again = list->findItems(name, Qt::MatchExactly | Qt::MatchRecursive);
                QVERIFY(!again.isEmpty());
                QCOMPARE(again.first()->checkState(0), Qt::Checked);
            }
            dlg->accept();
            done = true;
        });
        w.command(QStringLiteral("layer.layerStyle.blendingOptions"))->trigger();
        QVERIFY(done);
        QVERIFY(s->doc().layer(layer).style);
        QCOMPARE(s->doc().layer(layer).style->items.size(), size_t(3));
    }

    // Le champ Nom de Style de calque : seul, l'étape Renommer le calque ; avec un style, une seule étape (PhotoCraft #14852)
    void layerStyleName()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, false)->session();
        s->renameLayer(0, QStringLiteral("Départ"));
        const auto run = [&](const QString& typed, bool stroke, bool ok) {
            QTimer::singleShot(0, &w, [=] {
                auto* dlg = qobject_cast<LayerStyleDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* name = dlg->findChild<QLineEdit*>(QStringLiteral("layerStyleName"));
                QVERIFY(name && name->isVisible());
                name->setText(typed);
                if (stroke) dlg->showEffect(img::FxKind::Stroke, true);
                if (ok) dlg->accept();
            });
            w.command(QStringLiteral("layer.layerStyle.blendingOptions"))->trigger();
        };
        const auto named = [&] { return QString::fromStdString(s->doc().layer(0).name); };
        const auto label = [&] { return s->history().label(s->history().index()); };
        const int before = s->history().index();
        run(QStringLiteral("Refusé"), false, false);
        run(QStringLiteral("  "), false, true);
        run(QStringLiteral("Départ"), false, true);
        QCOMPARE(named(), QStringLiteral("Départ"));
        QCOMPARE(s->history().index(), before);
        run(QStringLiteral("Titre"), false, true);
        QCOMPARE(named(), QStringLiteral("Titre"));
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(label(), QStringLiteral("Renommer le calque"));
        run(QStringLiteral("Bordé"), true, true);
        QCOMPARE(named(), QStringLiteral("Bordé"));
        QVERIFY(s->doc().layer(0).style);
        QCOMPARE(s->history().index(), before + 2);
        QCOMPARE(label(), QStringLiteral("Style de calque"));
        s->undo();
        QCOMPARE(named(), QStringLiteral("Titre"));
        s->setUnsaved(false);
    }

    void gradientStrokeOptions()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(120, 100, false)->session();
        s->doc().layer(0).pixels.fillRect({20, 20, 80, 60}, {200, 80, 0, 255});
        s->pixelsChanged(QRect(0, 0, 120, 100));
        s->commit(QStringLiteral("Remplir"));
        const int before = s->history().index();
        const auto open = [&](int pass) {
            QTimer::singleShot(0, &w, [&, pass] {
                auto* dlg = qobject_cast<LayerStyleDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* fill = dlg->findChild<QComboBox*>(QStringLiteral("strokeFill"));
                auto* style = dlg->findChild<QComboBox*>(QStringLiteral("strokeGradientStyle"));
                auto* dither = dlg->findChild<QCheckBox*>(QStringLiteral("strokeDither"));
                auto* method = dlg->findChild<QComboBox*>(QStringLiteral("strokeGradientMethod"));
                QVERIFY(fill && style && dither && method);
                if (pass == 0) {
                    QVERIFY(!method->isVisible() && !dither->isVisible());
                    fill->setCurrentIndex(1);
                    QVERIFY(!dither->isChecked());
                    QCOMPARE(method->currentText(), QStringLiteral("Classique"));
                    QCOMPARE(method->count(), 4);
                    dither->click();
                    method->setCurrentIndex(1);
                    style->setCurrentIndex(5);
                    fill->setCurrentIndex(2);
                    QVERIFY(!method->isVisible() && !dither->isVisible());
                    fill->setCurrentIndex(1);
                }
                QVERIFY(method->isVisible() && dither->isVisible());
                QCOMPARE(style->currentText(), QStringLiteral("Forme éclatée"));
                QCOMPARE(method->currentText(), QStringLiteral("Linéaire"));
                QVERIFY(dither->isChecked());
                if (pass == 0) dlg->accept();
                else {
                    method->setCurrentIndex(0);
                    dither->click();
                }
            });
            w.command(QStringLiteral("layer.layerStyle.stroke"))->trigger();
        };
        open(0);
        open(1); // Annuler rend Simuler et Méthode.
        QCOMPARE(s->history().index(), before + 1);
        const auto check = [](const img::Document& doc) {
            QVERIFY(doc.layer(0).style);
            const auto& stroke = doc.layer(0).style->items.front();
            QCOMPARE(stroke.kind, img::FxKind::Stroke);
            QCOMPARE(stroke.fill, img::FxFill::Gradient);
            QVERIFY(stroke.shapeBurst && stroke.gradient.dither);
            QCOMPARE(stroke.gradient.method, img::GradientMethod::Linear);
        };
        check(s->doc());
        QTemporaryDir dir;
        QString error;
        for (bool psd : {false, true}) {
            const QString file = dir.filePath(psd ? QStringLiteral("trait.psd") : QStringLiteral("trait.imagine"));
            img::Document back;
            QVERIFY2(psd ? psdfiles::write(file, s->doc(), error, nullptr, true) : s->writeNative(file, error), qPrintable(error));
            QVERIFY2(psd ? psdfiles::read(file, back, error) : Session::readNative(file, back, error), qPrintable(error));
            QCOMPARE(back.layerCount(), 1);
            check(back);
        }
    }

    void blendIfGestures()
    {
        img::BlendRange last;
        BlendIfSlider bar(QStringLiteral("Ce calque"), [&](const img::BlendRange& r) { last = r; });
        bar.resize(523, 40); // deux pixels par niveau
        bar.show();
        QVERIFY(QTest::qWaitForWindowExposed(&bar));
        bar.activateWindow();
        const auto handles = bar.findChildren<QSlider*>();
        QCOMPARE(handles.size(), 4);
        for (auto* handle : handles) {
            QVERIFY(handle->accessibleName().contains(QStringLiteral("Ce calque")));
            QCOMPARE(handle->minimum(), 0);
            QCOMPARE(handle->maximum(), 255);
        }
        const auto point = [](int v, int side = 0) { return QPoint(6 + 2 * v + side, 31); };
        const auto drag = [&](int v, int side, int to, Qt::KeyboardModifiers mods = {}, bool cancel = false) {
            QTest::mousePress(&bar, Qt::LeftButton, mods, point(v, side));
            const QPoint end = point(to);
            QMouseEvent move(QEvent::MouseMove, end, bar.mapToGlobal(end), Qt::NoButton, Qt::LeftButton, mods);
            QApplication::sendEvent(&bar, &move);
            if (cancel && bar.focusWidget()) QTest::keyClick(bar.focusWidget(), Qt::Key_Escape);
            QTest::mouseRelease(&bar, Qt::LeftButton, mods, end);
        };
        drag(0, 1, 150);
        drag(255, -1, 150);
        QVERIFY(last == (img::BlendRange{{150, 150}, {150, 150}}));
        drag(150, 2, 60); // à droite, le blanc passe sous le noir
        QVERIFY(last == (img::BlendRange{{150, 150}, {60, 60}}));
        drag(150, 2, 180, Qt::AltModifier);
        drag(60, -2, 20, Qt::AltModifier);
        QVERIFY(last == (img::BlendRange{{150, 180}, {20, 60}}));
        drag(150, 0, 250);
        QVERIFY(last == (img::BlendRange{{225, 255}, {20, 60}}));
        drag(60, 0, 130, {}, true);
        QVERIFY(last == (img::BlendRange{{225, 255}, {20, 60}}));
        handles[0]->setFocus();
        QTRY_VERIFY(handles[0]->hasFocus());
        QTest::keyClick(handles[0], Qt::Key_Home);
        QVERIFY(last == (img::BlendRange{{0, 30}, {20, 60}}));
        QTest::keyClick(handles[0], Qt::Key_Tab);
        QTRY_VERIFY(handles[1]->hasFocus());
        QTest::keyClick(handles[1], Qt::Key_Right, Qt::AltModifier | Qt::ShiftModifier);
        QVERIFY(last == (img::BlendRange{{0, 40}, {20, 60}}));
        QTest::keyClick(handles[1], Qt::Key_PageUp);
        QVERIFY(last == (img::BlendRange{{10, 50}, {20, 60}}));
        QWheelEvent wheel(point(50), bar.mapToGlobal(point(50)), {}, {0, 120}, Qt::NoButton, Qt::AltModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(&bar, &wheel);
        QVERIFY(last == (img::BlendRange{{10, 51}, {20, 60}}));
        handles[2]->setValue(235); // modification accessible, écart préservé en butée
        QVERIFY(last == (img::BlendRange{{10, 51}, {215, 255}}));
        QCOMPARE(handles[2]->value(), 215);
    }

    void blendIfPairs()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(50, 25, true)->session();
        s->addLayer();
        const int i = s->doc().active();
        auto& layer = s->doc().layer(i);
        layer.opacity = 143;
        layer.fillOpacity = 174;
        layer.pixels.fillRect(s->doc().bounds(), {128, 128, 128, 255});
        s->commit(QStringLiteral("Remplir"));
        const int before = s->history().index();
        const img::BlendRange crossing{{180, 218}, {32, 90}};
        const img::BlendRange under{{114, 198}, {72, 152}};
        const auto open = [&](int pass) {
            QTimer::singleShot(0, &w, [&, pass] {
                auto* dlg = qobject_cast<LayerStyleDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* self = dlg->findChild<BlendIfSlider*>(QStringLiteral("styleBlendIfThis"));
                auto* below = dlg->findChild<BlendIfSlider*>(QStringLiteral("styleBlendIfUnder"));
                auto* channel = dlg->findChild<QComboBox*>(QStringLiteral("styleBlendIfChannel"));
                QVERIFY(self && below && channel);
                if (pass == 0) {
                    self->dragHalf(2, 90, false);
                    self->dragHalf(2, 32, true);
                    self->dragHalf(0, 180, false);
                    self->dragHalf(1, 218, true);
                    below->dragHalf(0, 114, false);
                    below->dragHalf(1, 198, true);
                    below->dragHalf(3, 152, false);
                    below->dragHalf(2, 72, true);
                }
                QVERIFY(self->range() == crossing);
                QVERIFY(below->range() == under);
                channel->setCurrentIndex(1);
                QVERIFY(self->range().full() && below->range().full());
                channel->setCurrentIndex(0);
                QVERIFY(self->range() == crossing && below->range() == under);
                if (pass == 2) {
                    below->dragHalf(2, 230, true);
                    QVERIFY(below->range() == (img::BlendRange{{114, 198}, {230, 230}}));
                    dlg->reject();
                } else dlg->accept();
            });
            w.command(QStringLiteral("layer.layerStyle.blendingOptions"))->trigger();
        };
        for (int pass = 0; pass <= 2; ++pass) {
            open(pass);
            QCOMPARE(s->history().index(), before + 1);
            const auto& l = s->doc().layer(i);
            QVERIFY(l.advanced.blendIf[0][0] == crossing);
            QVERIFY(l.advanced.blendIf[0][1] == under);
            QCOMPARE(l.opacity, 143);
            QCOMPARE(l.fillOpacity, 174);
        }
        s->undo();
        QVERIFY(s->doc().layer(i).advanced.isDefault());
        s->redo();
        QVERIFY(s->doc().layer(i).advanced.blendIf[0][1] == under);

        QTemporaryDir dir;
        QString error;
        for (bool psd : {false, true}) {
            const QString file = dir.filePath(psd ? QStringLiteral("croise.psd") : QStringLiteral("croise.imagine"));
            img::Document back;
            QVERIFY2(psd ? psdfiles::write(file, s->doc(), error, nullptr, true) : s->writeNative(file, error), qPrintable(error));
            QVERIFY2(psd ? psdfiles::read(file, back, error) : Session::readNative(file, back, error), qPrintable(error));
            QCOMPARE(back.layerCount(), 2);
            QVERIFY(back.layer(i).advanced.blendIf[0][0] == crossing);
            QVERIFY(back.layer(i).advanced.blendIf[0][1] == under);
        }

        // L'aperçu déverrouille le fond. Annuler ou ramener le curseur à son départ le rétablit.
        s->setActiveLayer(0);
        const auto name = s->doc().layer(0).name;
        const int history = s->history().index();
        for (bool revert : {false, true}) {
            QTimer::singleShot(0, &w, [&, revert] {
                auto* dlg = qobject_cast<LayerStyleDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* self = dlg->findChild<BlendIfSlider*>(QStringLiteral("styleBlendIfThis"));
                QVERIFY(self);
                self->dragHalf(0, 40, false);
                QVERIFY(!s->doc().layer(0).background);
                if (revert) {
                    self->dragHalf(0, 0, false);
                    QVERIFY(s->doc().layer(0).background);
                    dlg->accept();
                }
            });
            w.command(QStringLiteral("layer.layerStyle.blendingOptions"))->trigger();
            QVERIFY(s->doc().layer(0).background);
            QCOMPARE(s->doc().layer(0).name, name);
            QVERIFY(s->doc().layer(0).advanced.isDefault());
            QCOMPARE(s->history().index(), history);
        }
    }

    void advancedBlending()
    {
        // Style de calque › Options de fusion : couches, Fusion si (curseur du calque sous-jacent), calques écrêtés
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 20, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 20, 20}, {100, 100, 100, 255});
        s->addLayer();
        const int layer = d.active();
        d.layer(layer).pixels.fillRect({0, 0, 40, 20}, {255, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 40, 20));
        s->commit(QStringLiteral("Remplir"));
        bool done = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* green = dlg->findChild<QCheckBox*>(QStringLiteral("styleChannel1"));
            QVERIFY(green && green->isEnabled() && green->isChecked());
            green->setChecked(false); // le vert de dessous est gardé
            auto* knock = dlg->findChild<QComboBox*>(QStringLiteral("styleKnockout"));
            QVERIFY(knock && knock->isEnabled());
            knock->setCurrentIndex(2);
            knock->setCurrentIndex(0);
            auto* clipped = dlg->findChild<QCheckBox*>(QStringLiteral("styleAdvanced1"));
            QVERIFY(clipped && clipped->isEnabled() && clipped->isChecked());
            for (int k = 0; k < 5; ++k) QVERIFY(dlg->findChild<QCheckBox*>(QStringLiteral("styleAdvanced%1").arg(k))->isEnabled());
            auto* under = dlg->findChild<BlendIfSlider*>(QStringLiteral("styleBlendIfUnder"));
            QVERIFY(under);
            under->dragHalf(0, 150, false); // point noir à 150 : caché sur le gris 100
            QCOMPARE(int(under->range().black[0]), 150);
            QCOMPARE(int(under->range().black[1]), 150);
            under->dragHalf(1, 170, true); // Alt : la moitié haute seule
            QCOMPARE(int(under->range().black[0]), 150);
            QCOMPARE(int(under->range().black[1]), 170);
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) dlg->grab().save(dir + QStringLiteral("/options-fusion.png"));
            dlg->accept();
            done = true;
        });
        w.command(QStringLiteral("layer.layerStyle.blendingOptions"))->trigger();
        QVERIFY(done);
        const img::AdvancedBlending& a = d.layer(layer).advanced;
        QCOMPARE(int(a.excluded), 2);
        QCOMPARE(int(a.blendIf[0][1].black[1]), 170);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Style de calque"));
        const QImage shown = s->render();
        QCOMPARE(shown.pixelColor(5, 5), QColor(100, 100, 100)); // gris 100 sous le point noir : calque caché
        QCOMPARE(shown.pixelColor(30, 5), QColor(255, 255, 0));  // sur du blanc : rouge, vert de dessous
    }

    void blendCurves_data()
    {
        QTest::addColumn<QString>("mode");
        for (const char* mode : {"rgb", "gray", "cmyk", "lab"}) QTest::newRow(mode) << QString::fromLatin1(mode);
    }
    void blendCurves()
    {
        // Style de calque › Options de fusion › Courbes de fusion : en direct, réinitialisées, un seul état d'historique
        QFETCH(QString, mode);
        MainWindow w;
        w.resize(1500, 950);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(40, 20, true)->session();
        const img::ColorMode to = mode == "rgb" ? img::ColorMode::Rgb : mode == "gray" ? img::ColorMode::Grayscale : mode == "cmyk" ? img::ColorMode::Cmyk : img::ColorMode::Lab;
        s->editLayers([&](img::Document& d) {
            const int i = d.addLayer("Forme");
            d.layer(i).pixels.fillRect({0, 0, 20, 20}, {0, 0, 0, 255});
            d.layer(i).pixels.fillRect({20, 0, 20, 20}, {255, 255, 255, 255});
            d.layer(0).pixels.fillRect({0, 0, 40, 20}, {90, 90, 90, 255});
            return to == img::ColorMode::Rgb || img::convertMode(d, to, false, "f");
        }, QStringLiteral("Test"));
        const auto gray = [&](int x) { return s->render().pixelColor(x, 5).green(); };
        const int states = s->history().count();
        const auto open = [&](const std::function<void(QDialog*, CurveEditor*)>& use, bool accept) {
            bool done = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                auto* editor = static_cast<CurveEditor*>(dlg->findChild<QWidget*>(QStringLiteral("styleCurveEditor")));
                QVERIFY(editor);
                use(dlg, editor);
                if (accept) dlg->accept();
                else dlg->reject();
                done = true;
            });
            w.command(QStringLiteral("layer.layerStyle.blendingOptions"))->trigger();
            QVERIFY(done);
        };
        // Une extrémité (in : 0 ou 1), en haut, glissée jusqu'à la sortie out
        const auto drag = [](CurveEditor* e, double in, double out) {
            const QPoint from(1 + qRound(in * (e->width() - 2)), 1), at(from.x(), 1 + qRound((1 - out) * (e->height() - 2)));
            QTest::mousePress(e, Qt::LeftButton, {}, from);
            QMouseEvent move(QEvent::MouseMove, at, e->mapToGlobal(at), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(e, &move);
            QTest::mouseRelease(e, Qt::LeftButton, {}, at);
        };
        QTRY_VERIFY(gray(5) < 10 && gray(30) > 245);
        const auto combo = [](QDialog* dlg, const char* name) { return dlg->findChild<QComboBox*>(QLatin1String(name)); };
        const auto button = [](QDialog* dlg, const char* name) { return dlg->findChild<QPushButton*>(QLatin1String(name)); };
        const int channels = to == img::ColorMode::Grayscale ? 1 : to == img::ColorMode::Cmyk ? 5 : 4;
        // Le noir du calque s'efface : montré tout de suite, puis rendu par Annuler
        open([&](QDialog* dlg, CurveEditor* e) {
            QCOMPARE(combo(dlg, "styleCurveChannel")->count(), channels);
            QCOMPARE(combo(dlg, "styleCurveSource")->count(), 2);
            QVERIFY(!button(dlg, "styleCurveReset")->isEnabled() && !button(dlg, "styleCurveResetAll")->isEnabled());
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) dlg->grab().save(dir + QStringLiteral("/courbes-fusion-%1.png").arg(mode));
            drag(e, 0, 0);
            QCOMPARE(e->points().front().second, 0.f);
            QTRY_VERIFY2(gray(5) > 60 && gray(30) > 245, qPrintable(QStringLiteral("%1 %2").arg(gray(5)).arg(gray(30))));
            QVERIFY(button(dlg, "styleCurveReset")->isEnabled() && button(dlg, "styleCurveResetAll")->isEnabled());
            QCOMPARE(s->history().count(), states);
        }, false);
        QTRY_VERIFY(gray(5) < 10);
        QVERIFY(!s->doc().activeLayer()->advanced.curves);
        QCOMPARE(s->history().count(), states);
        // Réinitialiser l'une, puis tout ; les lignes droites ; ce qui est dessous ; OK fait un seul état
        open([&](QDialog* dlg, CurveEditor* e) {
            auto* lines = dlg->findChild<QCheckBox*>(QStringLiteral("styleCurveLines"));
            auto* source = combo(dlg, "styleCurveSource");
            drag(e, 0, 0);
            source->setCurrentIndex(1);
            QCOMPARE(e->points().front().second, 1.f); // l'autre courbe est neutre
            drag(e, 1, .5);
            QVERIFY(!lines->isChecked());
            lines->setChecked(true);
            source->setCurrentIndex(0);
            QVERIFY(!lines->isChecked() && e->points().front().second == 0.f);
            button(dlg, "styleCurveReset")->click();
            QTRY_VERIFY(gray(5) < 90);
            source->setCurrentIndex(1);
            QVERIFY(lines->isChecked() && e->points().back().second < .51f);
            button(dlg, "styleCurveResetAll")->click();
            QVERIFY(e->points().back().second == 1.f && !lines->isChecked() && !button(dlg, "styleCurveResetAll")->isEnabled());
            // Dessous est un gris moyen : la moitié de la courbe
            lines->setChecked(true);
            drag(e, 0, .5);
            drag(e, 1, .5);
            if (channels > 1) { // et la dernière couche, neutre d'abord
                auto* channel = combo(dlg, "styleCurveChannel");
                channel->setCurrentIndex(channels - 1);
                QVERIFY(e->points().front().second == 1.f && e->points().back().second == 1.f);
                drag(e, 0, .5);
            }
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) dlg->grab().save(dir + QStringLiteral("/courbes-fusion-reglees-%1.png").arg(mode));
        }, true);
        const img::BlendCurves& curves = s->doc().activeLayer()->advanced.curves;
        QVERIFY(curves && curves.set().mode == to);
        const auto& below = curves.set().curves[0][1];
        QVERIFY(below.linear && below.points.size() == 2 && std::abs(below.points[0].second - .5f) < .01f);
        QCOMPARE(curves.channels(to), channels > 1);
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Style de calque"));
        QTRY_VERIFY(gray(5) > 25 && gray(5) < 90);
        // Copier le style vers un document d'un autre mode n'emporte que la courbe de l'ensemble
        w.command(QStringLiteral("layer.layerStyle.copyLayerStyle"))->trigger();
        Session* other = w.newDocument(40, 20, true)->session();
        other->editLayers([&](img::Document& d) {
            d.layer(d.addLayer("Autre")).pixels.fillRect({0, 0, 40, 20}, {0, 0, 0, 255});
            return true;
        }, QStringLiteral("Test"));
        w.command(QStringLiteral("layer.layerStyle.pasteLayerStyle"))->trigger();
        const img::BlendCurves& pasted = other->doc().activeLayer()->advanced.curves;
        QVERIFY(pasted && pasted.set().curves[0] == curves.set().curves[0]);
        QCOMPARE(pasted.channels(img::ColorMode::Rgb), to == img::ColorMode::Rgb);
        s->undo(); // Copier le style, une étape sans effet sur l'image (PhotoCraft #30535)
        QVERIFY(bool(s->doc().activeLayer()->advanced.curves));
        s->undo();
        QVERIFY(!s->doc().activeLayer()->advanced.curves);
    }

    void patternOverlayLinkKeepsPlace()
    {
        // PhotoCraft (#14963) : décocher puis recocher « Lier au calque » ne déplace pas le motif
        MainWindow w;
        Session* s = w.newDocument(60, 50, true)->session();
        img::Effect e = img::defaultEffect(img::FxKind::PatternOverlay);
        e.phaseX = 5, e.phaseY = 3;
        e.pattern = {"Coin", 8, 8, std::vector<uint8_t>(8 * 8 * 4, 255)};
        for (int k : {0, 1, 2}) e.pattern.rgba[static_cast<size_t>(k)] = 0;
        s->editLayers([&](img::Document& d) {
            const int i = d.addLayer("Forme");
            d.layer(i).pixels.fillRect({13, 9, 30, 25}, {255, 128, 0, 255});
            d.layer(i).style = std::make_shared<const img::LayerStyle>(img::LayerStyle{true, {e}});
            return true;
        }, QStringLiteral("Test"));
        const auto effect = [&] { return s->doc().activeLayer()->style->items[0]; };
        const QImage before = s->render();
        const auto toggle = [&](int times) {
            QTimer::singleShot(0, &w, [times] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                for (int k = 0; k < times; ++k) dlg->findChild<QCheckBox*>(QStringLiteral("overlayLink"))->toggle();
                dlg->accept();
            });
            w.command(QStringLiteral("layer.layerStyle.patternOverlay"))->trigger();
        };
        toggle(1);
        QVERIFY(!effect().link);
        QCOMPARE(effect().phaseX, 18.f);
        QCOMPARE(effect().phaseY, 12.f);
        QCOMPARE(s->render(), before);
        toggle(3);
        QVERIFY(effect().link);
        QCOMPARE(effect().phaseX, 5.f);
        QCOMPARE(s->render(), before);
    }

    void patternOverlayDrag()
    {
        // PhotoCraft (#14966) : avec l'outil Main, un glisser sur l'image ajoute son trajet à la phase, motif lié ou non
        MainWindow w;
        w.resize(1100, 800);
        w.show();
        CanvasWidget* canvas = w.newDocument(60, 50, true);
        Session* s = canvas->session();
        img::Effect e = img::defaultEffect(img::FxKind::PatternOverlay);
        e.phaseX = 5, e.phaseY = 3;
        e.pattern = {"Coin", 8, 8, std::vector<uint8_t>(8 * 8 * 4, 255)};
        s->editLayers([&](img::Document& d) {
            const int i = d.addLayer("Forme");
            d.layer(i).pixels.fillRect({13, 9, 30, 25}, {255, 128, 0, 255});
            d.layer(i).style = std::make_shared<const img::LayerStyle>(img::LayerStyle{true, {e}});
            return true;
        }, QStringLiteral("Test"));
        const auto phase = [&] {
            const auto& fx = s->doc().activeLayer()->style->items[0];
            return QPointF(fx.phaseX, fx.phaseY);
        };
        const auto global = [&](QPointF p) { return canvas->mapToGlobal(canvas->fromDoc(p).toPoint()); };
        const auto drag = [&](Tool tool, bool accept, bool shadow) {
            w.setTool(tool);
            bool seen = false;
            QTimer::singleShot(20, &w, [&] {
                auto* dlg = qobject_cast<LayerStyleDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                if (shadow) dlg->showEffect(img::FxKind::DropShadow, false);
                imagepick::dragAt(dlg, global({20, 20}), global({30, 26}));
                accept ? dlg->accept() : dlg->reject();
                seen = true;
            });
            w.command(QStringLiteral("layer.layerStyle.patternOverlay"))->trigger();
            QVERIFY(seen);
        };
        const auto near = [&](QPointF p) { return std::abs(phase().x() - p.x()) < 0.7 && std::abs(phase().y() - p.y()) < 0.7; };
        drag(Tool::Hand, false, false);
        QCOMPARE(phase(), QPointF(5, 3)); // Annuler rend l'ancienne phase
        drag(Tool::Brush, true, false);
        QCOMPARE(phase(), QPointF(5, 3)); // un autre outil ne déplace rien
        drag(Tool::Hand, true, true);
        QCOMPARE(phase(), QPointF(5, 3)); // ni une autre page
        drag(Tool::Hand, true, false);
        QVERIFY2(near({15, 9}), qPrintable(QStringLiteral("%1 %2").arg(phase().x()).arg(phase().y())));
        s->editLayers([&](img::Document& d) {
            e.link = false;
            d.activeLayer()->style = std::make_shared<const img::LayerStyle>(img::LayerStyle{true, {e}});
            return true;
        }, QStringLiteral("Test"));
        drag(Tool::Hand, true, false);
        QVERIFY(near({15, 9}));
    }

    void layerStyleDialogFreesWidgets()
    {
        // Construire puis détruire la boîte ne laisse aucun widget orphelin (la page des lueurs en laissait un)
        const qsizetype before = QApplication::allWidgets().size();
        {
            LayerStyleDialog dlg(nullptr, LayerStyleDialog::State{}, img::FxKind::OuterGlow, [](const LayerStyleDialog::State&) {});
            auto* jitter = dlg.findChild<QDoubleSpinBox*>(QStringLiteral("glowJitter")); // Variation d'une lueur externe
            QVERIFY(jitter && jitter->isEnabled());
        }
        QCOMPARE(QApplication::allWidgets().size(), before);
    }

    void layerStylePreviewKeepsProperties()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(120, 80, true)->session();
        auto* panel = w.propertiesPanel();
        auto* scroll = panel->findChild<QScrollArea*>();
        QVERIFY(scroll);
        scroll->setFixedHeight(120); // le panneau doit défiler, même sur un grand écran
        for (const bool shadow : {true, false}) {
            if (shadow) {
                s->addLayer();
                s->doc().activeLayer()->pixels.fillRect({20, 10, 40, 30}, {180, 90, 30, 255});
                s->commit(QStringLiteral("Peinture"));
            } else s->setActiveLayer(0); // l'aperçu déverrouille temporairement l'arrière-plan
            const int before = s->history().count();
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { dlg->reject(); });
                const auto prefix = shadow ? QStringLiteral("shadow") : QStringLiteral("glow");
                auto* spreadTrack = dlg->findChild<QSlider*>(prefix + QStringLiteral("SpreadSlider"));
                auto* sizeTrack = dlg->findChild<QSlider*>(prefix + QStringLiteral("SizeSlider"));
                QVERIFY(spreadTrack && sizeTrack);
                spreadTrack->setValue(47);
                sizeTrack->setValue(40);
                QCoreApplication::processEvents();
                const QPointer<QDoubleSpinBox> width = panel->field(QStringLiteral("width"));
                QVERIFY(width);
                auto* bar = scroll->verticalScrollBar();
                QTRY_VERIFY(bar->maximum() > 0);
                bar->setValue(bar->maximum());
                const int position = bar->value();
                QSignalSpy pixels(s, &Session::pixelsChanged);
                QSignalSpy layers(s, &Session::layersChanged);
                for (auto* track : {spreadTrack, sizeTrack}) {
                    const int y = track->height() / 2;
                    QTest::mousePress(track, Qt::LeftButton, {}, QPoint(track->width() / 4, y));
                    for (int step : {4, 5, 6}) {
                        QTest::mouseMove(track, QPoint(track->width() * step / 10, y));
                        QCoreApplication::processEvents();
                        QVERIFY(width && panel->field(QStringLiteral("width")) == width);
                        QCOMPARE(bar->value(), position);
                    }
                    QTest::mouseRelease(track, Qt::LeftButton, {}, QPoint(track->width() * 6 / 10, y));
                }
                QVERIFY(pixels.count() >= 4);
                QCOMPARE(layers.count(), 0);
                const auto& effect = s->doc().activeLayer()->style->items.front();
                QVERIFY(effect.spread > 0.5f && effect.size > 120);
                QCOMPARE(s->history().count(), before);
            });
            w.command(shadow ? QStringLiteral("layer.layerStyle.dropShadow") : QStringLiteral("layer.layerStyle.outerGlow"))->trigger();
            QCOMPARE(s->doc().activeLayer()->background, !shadow);
            QVERIFY(!s->doc().activeLayer()->style);
            QCOMPARE(s->history().count(), before);
        }
    }

    void layerStyleDefaults()
    {
        const auto key = QStringLiteral("styles/defaults/%1").arg(int(img::FxKind::Stroke));
        QSettings settings;
        const auto saved = settings.value(key);
        settings.remove(key);
        const auto restore = qScopeGuard([&] {
            if (saved.isValid()) settings.setValue(key, saved);
            else settings.remove(key);
        });
        const auto open = [] {
            return std::make_unique<LayerStyleDialog>(nullptr, LayerStyleDialog::State{}, img::FxKind::Stroke,
                                                      [](const LayerStyleDialog::State&) {});
        };
        const auto button = [](LayerStyleDialog* dlg, const QString& name) -> QPushButton* {
            for (auto* b : dlg->findChildren<QPushButton*>(name))
                if (b->isVisibleTo(dlg)) return b;
            return nullptr;
        };
        {
            auto dlg = open();
            auto* size = dlg->findChild<QDoubleSpinBox*>("strokeSize");
            auto* set = button(dlg.get(), QStringLiteral("styleMakeDefault"));
            auto* reset = button(dlg.get(), QStringLiteral("styleResetDefault"));
            QVERIFY(size && set && reset);
            size->setValue(37.);
            set->click();
            size->setValue(18.);
            reset->click();
            QCOMPARE(size->value(), 37.);
            dlg->reject();
        }
        settings.sync();
        const auto bytes = settings.value(key).toByteArray();
        const auto stored = img::decodeStyle(reinterpret_cast<const uint8_t*>(bytes.constData()), size_t(bytes.size()));
        QVERIFY(stored && stored->items.size() == 1 && stored->items.front().kind == img::FxKind::Stroke);
        QCOMPARE(stored->items.front().size, 37.f);
        // Une autre boîte relit les préférences. Une entrée absente, tronquée ou d'un autre type est ignorée.
        const auto readSize = [&] { return open()->findChild<QDoubleSpinBox*>("strokeSize")->value(); };
        QCOMPARE(readSize(), 37.);
        const auto factory = double(img::defaultEffect(img::FxKind::Stroke).size);
        settings.remove(key);
        QCOMPARE(readSize(), factory);
        settings.setValue(key, bytes.left(9));
        QCOMPARE(readSize(), factory);
        const auto other = img::encodeStyle({true, {img::defaultEffect(img::FxKind::InnerGlow)}});
        settings.setValue(key, QByteArray(reinterpret_cast<const char*>(other.data()), qsizetype(other.size())));
        QCOMPARE(readSize(), factory);
        settings.setValue(key, bytes);
        QCOMPARE(readSize(), 37.);
    }

    // Un nouvel effet part du dernier OK, pas d'une annulation (#14945, #25681, #25702, #14932)
    void layerStyleLastEffects()
    {
        const auto forget = qScopeGuard([] {
            LayerStyleDialog::forgetLastEffects();
            QSettings().remove(QStringLiteral("styles/last"));
        });
        QSettings().remove(QStringLiteral("styles/last"));
        const auto open = [](img::FxKind kind) {
            return std::make_unique<LayerStyleDialog>(nullptr, LayerStyleDialog::State{}, kind, [](const LayerStyleDialog::State&) {});
        };
        using K = img::FxKind;
        for (const K kind : {K::DropShadow, K::InnerShadow, K::OuterGlow, K::InnerGlow, K::Stroke, K::ColorOverlay, K::GradientOverlay, K::Satin, K::BevelEmboss}) {
            auto dlg = open(kind);
            dlg->showEffect(kind, true);
            QVERIFY(dlg->current() && dlg->current()->kind == kind);
            dlg->current()->opacity = .25f;
            dlg->accept();
            dlg = open(kind);
            QCOMPARE(dlg->current()->opacity, .25f);
            dlg->showEffect(kind, true);
            dlg->current()->opacity = .75f;
            dlg->reject();
            QCOMPARE(open(kind)->current()->opacity, .25f);
        }
        // Après un redémarrage : les ombres, la lueur interne et les incrustations couleur et dégradé restent (#14899)
        LayerStyleDialog::forgetLastEffects();
        for (const K kind : {K::DropShadow, K::InnerShadow, K::InnerGlow, K::ColorOverlay, K::GradientOverlay}) QCOMPARE(open(kind)->current()->opacity, .25f);
        for (const K kind : {K::OuterGlow, K::Stroke, K::Satin, K::BevelEmboss}) QCOMPARE(open(kind)->current()->opacity, img::defaultEffect(kind).opacity);
        // « Définir par défaut » efface le dernier OK de l'incrustation couleur, aussi celui gardé dans les préférences
        {
            const auto key = QStringLiteral("styles/defaults/%1").arg(int(K::ColorOverlay));
            const auto clean = qScopeGuard([&] { QSettings().remove(key); });
            auto dlg = open(K::ColorOverlay);
            dlg->showEffect(K::ColorOverlay, true);
            dlg->current()->opacity = .5f;
            for (auto* b : dlg->findChildren<QPushButton*>(QStringLiteral("styleMakeDefault")))
                if (b->isVisibleTo(dlg.get())) b->click();
            dlg->reject();
            LayerStyleDialog::forgetLastEffects();
            QCOMPARE(open(K::ColorOverlay)->current()->opacity, .5f);
            dlg = open(K::OuterGlow);
            dlg->showEffect(K::OuterGlow, true);
            dlg->current()->opacity = .25f;
            dlg->accept();
        }
        // Rouverte sur un effet laissé tel quel : le dernier OK reste
        LayerStyleDialog::State same;
        same.style.items = {img::defaultEffect(K::OuterGlow)};
        LayerStyleDialog(nullptr, same, K::OuterGlow, [](const LayerStyleDialog::State&) {}).accept();
        QCOMPARE(open(K::OuterGlow)->current()->opacity, .25f);
        // La préférence de lueur externe ne sert qu'à Rétablir après un redémarrage
        QSettings settings;
        const auto key = QStringLiteral("styles/defaults/%1").arg(int(K::OuterGlow));
        const auto saved = settings.value(key);
        const auto restore = qScopeGuard([&] { saved.isValid() ? settings.setValue(key, saved) : settings.remove(key); });
        auto mine = img::defaultEffect(K::OuterGlow);
        const float factory = mine.opacity;
        mine.opacity = .5f;
        const auto bytes = img::encodeStyle({true, {mine}});
        settings.setValue(key, QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size())));
        LayerStyleDialog::forgetLastEffects();
        QCOMPARE(open(K::OuterGlow)->current()->opacity, factory);
    }

    void layerStyles()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(120, 80, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        // Un carré rouge sur un calque, au-dessus de l'arrière-plan blanc
        s->addLayer();
        const int layer = d.active();
        s->combineSelection(img::Mask::rect(d.width(), d.height(), {40, 20, 30, 30}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        img::FillOptions fo;
        QVERIFY(s->fill({255, 0, 0, 255}, fo, QStringLiteral("Remplir")));
        s->deselect();
        const QColor white(255, 255, 255);
        QCOMPARE(s->render().pixelColor(55, 60), white);
        // Calque › Style de calque › Ombre portée… : la boîte s'ouvre sur l'ombre, cochée ; OK l'applique
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* distance = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("shadowDistance"));
            QVERIFY(distance);
            distance->setValue(8);
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("shadowSize"))->setValue(5);
            dlg->accept();
        });
        w.command(QStringLiteral("layer.layerStyle.dropShadow"))->trigger();
        QVERIFY(d.layer(layer).style);
        QCOMPARE(d.layer(layer).style->items.size(), size_t(1));
        QCOMPARE(d.layer(layer).style->items[0].kind, img::FxKind::DropShadow);
        QCOMPARE(d.layer(layer).style->items[0].distance, 8.f);
        {
            // Une nouvelle ombre portée part du dernier OK
            LayerStyleDialog again(nullptr, LayerStyleDialog::State{}, img::FxKind::DropShadow, [](const LayerStyleDialog::State&) {});
            QCOMPARE(again.findChild<QDoubleSpinBox*>(QStringLiteral("shadowDistance"))->value(), 8.0);
        }
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Style de calque"));
        // L'ombre (angle 120° : vers le bas à droite) assombrit le blanc sous le carré
        QVERIFY(s->render().pixelColor(55, 54).red() < 200);
        QCOMPARE(s->render().pixelColor(5, 5), white);
        // Annuler la boîte rend le style d'avant
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("strokeSize"))->setValue(4);
            dlg->reject();
        });
        w.command(QStringLiteral("layer.layerStyle.stroke"))->trigger();
        QCOMPARE(d.layer(layer).style->items.size(), size_t(1));
        // Contour en plus : deux effets
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("strokeSize"))->setValue(3);
            dlg->findChild<QComboBox*>(QStringLiteral("strokePosition"))->setCurrentIndex(int(img::StrokePosition::Outside));
            dlg->accept();
        });
        w.command(QStringLiteral("layer.layerStyle.stroke"))->trigger();
        QCOMPARE(d.layer(layer).style->items.size(), size_t(2));
        QCOMPARE(s->render().pixelColor(38, 35), QColor(0, 0, 0)); // contour noir de 3 px à l'extérieur
        // Copier, coller sur un autre calque (avec les Options de fusion : mode, opacité, fusion avancée), effacer
        d.layer(layer).blend = img::BlendMode::Multiply;
        d.layer(layer).advanced.knockout = 1;
        w.command(QStringLiteral("layer.layerStyle.copyLayerStyle"))->trigger();
        d.layer(layer).blend = img::BlendMode::Normal;
        d.layer(layer).advanced = {};
        s->addLayer();
        const int other = d.active();
        QVERIFY(w.command(QStringLiteral("layer.layerStyle.pasteLayerStyle"))->isEnabled());
        w.command(QStringLiteral("layer.layerStyle.pasteLayerStyle"))->trigger();
        QVERIFY(d.layer(other).style);
        QCOMPARE(d.layer(other).style->items.size(), size_t(2));
        QCOMPARE(d.layer(other).blend, img::BlendMode::Multiply);
        QCOMPARE(int(d.layer(other).advanced.knockout), 1);
        // Effacer rend aussi les options de fusion, même d'un calque sélectionné qui n'a qu'elles, mais pas celles d'un groupe
        // (PhotoCraft #30517)
        {
            const int at = s->history().index();
            d.layer(other).fillOpacity = 153;
            d.layer(other).advanced.excluded = 2;
            d.layer(other).advanced.blendIf[0][1].black[1] = 128;
            s->commit(QStringLiteral("essai"));
            const int plain = d.addLayer("Fusion seule");
            d.layer(plain).opacity = 102;
            s->newGroup(QStringLiteral("Groupe"));
            const int group = d.active();
            d.layer(group).opacity = 128;
            d.layer(group).style = d.layer(other).style;
            s->commit(QStringLiteral("essai"));
            const std::vector<img::Layer> before = d.layers();
            d.setActive(other);
            for (const int i : {group, plain}) d.layer(i).selected = true;
            emit s->layersChanged();
            QTRY_VERIFY(w.command(QStringLiteral("layer.layerStyle.clear"))->isEnabled());
            const int steps = s->history().index();
            w.command(QStringLiteral("layer.layerStyle.clear"))->trigger();
            QCOMPARE(s->history().index(), steps + 1);
            QCOMPARE(QString::fromStdString(s->history().label(steps + 1)), QStringLiteral("Effacer le style de calque"));
            for (const int i : {other, plain}) {
                const img::Layer& l = d.layer(i);
                QVERIFY(!l.style && l.blend == img::BlendMode::Normal && l.opacity == 255 && l.fillOpacity == 255 && l.advanced.isDefault());
            }
            QVERIFY(!d.layer(group).style && d.layer(group).opacity == 128 && d.layer(group).blend == img::BlendMode::PassThrough);
            s->undo();
            QVERIFY(d.layer(other).advanced == before[size_t(other)].advanced && d.layer(other).blend == img::BlendMode::Multiply && d.layer(plain).opacity == 102);
            while (s->history().index() > at) s->undo();
            s->setActiveLayer(other);
        }
        w.command(QStringLiteral("layer.layerStyle.clear"))->trigger();
        QVERIFY(!d.layer(other).style);
        s->undo();
        QVERIFY(d.layer(other).style);
        s->undo();
        QVERIFY(!d.layer(other).style);
        // Masquer tous les effets : le blanc sous le carré revient ; l'annuler les rend
        s->setActiveLayer(layer);
        w.command(QStringLiteral("layer.layerStyle.hideAllEffects"))->trigger();
        QCOMPARE(s->render().pixelColor(55, 54), white);
        QCOMPARE(w.command(QStringLiteral("layer.layerStyle.hideAllEffects"))->text(), QStringLiteral("Afficher tous les effets"));
        s->undo();
        QVERIFY(s->render().pixelColor(55, 54).red() < 200);
        s->setActiveLayer(layer);
        // Éclairage global : l'ombre suit l'angle (0° : à gauche du carré)
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("lightAngle"))->setValue(0);
            dlg->accept();
        });
        w.command(QStringLiteral("layer.layerStyle.globalLight"))->trigger();
        QCOMPARE(d.light.angle, 0.f);
        // « Aperçu » garde son dernier état d'une ouverture à l'autre, même après Annuler, chaque boîte le sien (PhotoCraft #14674)
        for (const bool on : {true, false}) {
            QTimer::singleShot(0, &w, [on] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { dlg->reject(); });
                auto* preview = dlg->findChild<QCheckBox*>(QStringLiteral("lightPreview"));
                QVERIFY(preview);
                QCOMPARE(preview->isChecked(), on);
                preview->setChecked(!on);
            });
            w.command(QStringLiteral("layer.layerStyle.globalLight"))->trigger();
            QCOMPARE(d.light.angle, 0.f);
        }
        {
            // Sans document : l'éclairage des prochains nouveaux documents (PhotoCraft 1ebb6513be)
            MainWindow empty;
            QAction* light = empty.command(QStringLiteral("layer.layerStyle.globalLight"));
            QTRY_VERIFY(light->isEnabled());
            QTimer::singleShot(0, &empty, [] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                dlg->findChild<QDoubleSpinBox*>(QStringLiteral("lightAngle"))->setValue(75);
                QVERIFY(!dlg->findChild<QCheckBox*>(QStringLiteral("lightPreview"))->isVisible());
                dlg->accept();
            });
            light->trigger();
            QCOMPARE(empty.newDocument(10, 10, true)->session()->doc().light.angle, 75.f);
            QTRY_VERIFY(!light->isEnabled()); // l'arrière-plan seul n'a pas de style
            QSettings().remove(QStringLiteral("layerStyle"));
            empty.currentSession()->markSaved(QString());
        }
        QVERIFY(s->render().pixelColor(34, 35).red() < 200);
        QCOMPARE(s->render().pixelColor(55, 59), white);
        // Pixelliser le style : les effets passent dans les pixels, le style disparaît, l'image ne change pas
        const QImage before = s->render();
        s->setActiveLayer(layer); // l'annulation a rendu le calque actif d'avant
        QVERIFY(w.command(QStringLiteral("layer.rasterize.layerStyle"))->isEnabled());
        w.command(QStringLiteral("layer.rasterize.layerStyle"))->trigger();
        QVERIFY(!d.layer(layer).style);
        {
            const QImage after = s->render();
            int worst = 0;
            for (int y = 0; y < after.height(); ++y)
                for (int x = 0; x < after.width(); ++x) {
                    const QColor a = after.pixelColor(x, y), b = before.pixelColor(x, y);
                    worst = std::max({worst, std::abs(a.red() - b.red()), std::abs(a.green() - b.green()), std::abs(a.blue() - b.blue())});
                }
            QVERIFY(worst <= 1); // arrondis du passage par des pixels prémultipliés
        }
        s->undo();
        QVERIFY(d.layer(layer).style);
        // Fichier › Scripts › Aplatir tous les effets de calque : même résultat, en un état d'historique
        w.command(QStringLiteral("file.scripts.flattenAllLayerEffects"))->trigger();
        QVERIFY(!d.layer(layer).style);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Aplatir tous les effets de calque"));
        {
            const QImage after = s->render();
            int worst = 0;
            for (int y = 0; y < after.height(); ++y)
                for (int x = 0; x < after.width(); ++x) {
                    const QColor a = after.pixelColor(x, y), b = before.pixelColor(x, y);
                    worst = std::max({worst, std::abs(a.red() - b.red()), std::abs(a.green() - b.green()), std::abs(a.blue() - b.blue())});
                }
            QVERIFY(worst <= 1);
        }
        s->undo();
        QVERIFY(d.layer(layer).style);
        // Créer un calque : l'ombre portée sous le calque, le contour (extérieur) aussi ; le calque n'a plus de style
        {
            const int count = d.layerCount();
            const QImage ref = s->render();
            w.command(QStringLiteral("layer.layerStyle.createLayer"))->trigger();
            QCOMPARE(d.layerCount(), count + 2);
            QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Créer des calques"));
            QVERIFY(!d.activeLayer()->style);
            QCOMPARE(QString::fromStdString(d.layer(d.active() - 1).name), QStringLiteral("Contour de Calque 1"));
            QCOMPARE(s->render().pixelColor(38, 35), ref.pixelColor(38, 35));
            s->undo();
            QCOMPARE(d.layerCount(), count);
            QVERIFY(d.layer(layer).style);
        }
        // L'Arrière-plan ne prend pas de style ; devenu « Calque 0 », si
        s->setActiveLayer(0);
        QVERIFY(d.layer(0).background);
        QTRY_VERIFY(!w.command(QStringLiteral("layer.layerStyle.colorOverlay"))->isEnabled());
        s->layerFromBackground(QStringLiteral("Calque 0"));
        QTRY_VERIFY(w.command(QStringLiteral("layer.layerStyle.colorOverlay"))->isEnabled());
        QTimer::singleShot(0, &w, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
        });
        w.command(QStringLiteral("layer.layerStyle.colorOverlay"))->trigger();
        QVERIFY(!d.layer(0).background);
        QCOMPARE(QString::fromStdString(d.layer(0).name), QStringLiteral("Calque 0"));
        QCOMPARE(s->render().pixelColor(5, 5), QColor(255, 0, 0));
        // Panneau Calques : « fx » et les lignes des effets ; l'œil d'un effet le masque
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QTRY_VERIFY(list->count() > 4);
        int effectRow = -1;
        for (int r = 0; r < list->count(); ++r)
            if (list->item(r)->text() == QStringLiteral("Incrustation couleur")) effectRow = r;
        QVERIFY(effectRow >= 0);
        list->item(effectRow)->setData(Qt::UserRole + 1, false);
        QCOMPARE(s->render().pixelColor(5, 5), white);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Masquer l'effet de calque"));
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            w.grab().save(dir + QStringLiteral("/styles.png"));
            QTimer::singleShot(0, &w, [dir] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                QTest::qWait(50);
                dlg->grab().save(dir + QStringLiteral("/style-dialog.png"));
                dlg->reject();
            });
            w.command(QStringLiteral("layer.layerStyle.bevelEmboss"))->trigger();
        }
    }

    // Plusieurs calques renommés d'un coup, numérotés du haut vers le bas (PhotoCraft 99a5ca095a, 8cb949b576) ; un fichier
    // s'ouvre avec ses listes d'effets fermées (13189b3fd9)
    void renameLayersAndClosedLists()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, true)->session();
        img::Document& d = s->doc();
        s->addLayer();
        s->addLayer();
        s->addLayer();
        const int n = d.layerCount();
        s->setActiveLayer(n - 2);
        s->toggleLayerSelected(n - 3);
        QCOMPARE(int(d.selectedLayers().size()), 2);
        const QString top = QString::fromStdString(d.layer(n - 1).name);
        const int states = s->history().count();
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->windowTitle() == QStringLiteral("Renommer les calques"));
            dlg->findChild<QLineEdit*>()->setText(QStringLiteral("Image"));
            const QList<QSpinBox*> spins = dlg->findChildren<QSpinBox*>();
            QVERIFY(spins.size() == 2 && !spins[0]->isEnabled() && spins[0]->value() == 1 && spins[1]->value() == 3);
            dlg->findChild<QCheckBox*>()->setChecked(true);
            QVERIFY(spins[0]->isEnabled());
            dlg->accept();
        });
        w.command(QStringLiteral("layer.renameLayer"))->trigger();
        QCOMPARE(QString::fromStdString(d.layer(n - 2).name), QStringLiteral("Image 001"));
        QCOMPARE(QString::fromStdString(d.layer(n - 3).name), QStringLiteral("Image 002"));
        QCOMPARE(QString::fromStdString(d.layer(n - 1).name), top);
        QCOMPARE(s->history().count(), states + 1);

        img::LayerStyle st;
        st.items.push_back(img::defaultEffect(img::FxKind::DropShadow));
        d.layer(n - 1).style = std::make_shared<const img::LayerStyle>(st);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("a.imagine"));
        QString error;
        QVERIFY2(s->writeNative(path, error), qPrintable(error));
        QVERIFY(w.openFile(path));
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), n); // aucune ligne d'effet
    }

    void stylesPanel()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(80, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        StylePicker* panel = nullptr; // panneau flottant : hors de la fenêtre
        for (QWidget* x : QApplication::allWidgets())
            if (x->objectName() == QStringLiteral("stylesPanel")) panel = qobject_cast<StylePicker*>(x);
        QVERIFY(panel);
        // Fenêtre › Styles : le panneau, fermé par défaut, s'ouvre
        QAction* show = w.command(QStringLiteral("window.panel.styles"));
        QVERIFY(show && !show->isChecked());
        show->trigger();
        QVERIFY(show->isChecked());
        // L'arrière-plan seul refuse le style ; devenu « Calque 0 », il prend Bases › Ombre portée
        const int refused = s->history().index();
        panel->choose(0, 1, false);
        QVERIFY(d.layer(0).background && !d.layer(0).style);
        QCOMPARE(s->history().index(), refused);
        s->layerFromBackground(QStringLiteral("Calque 0"));
        panel->choose(0, 1, false);
        QVERIFY(!d.layer(0).background);
        QVERIFY(d.layer(0).style && d.layer(0).style->items.size() == 1);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Appliquer le style"));
        // Dans une action : l'étape garde le nom du style et le prend dans la bibliothèque, sur les calques choisis (PhotoCraft #32111)
        {
            auto* actions = w.findChild<ActionsPanel*>();
            actions->setSets({img::ActionSet{"Essai", {img::Action{.name = "Décor"}}}});
            actions->select({0, 0, -1});
            actions->startRecording();
            panel->choose(0, 1, false);
            actions->stop();
            const auto& steps = actions->sets()[0].actions[0].steps;
            QCOMPARE(steps.size(), size_t(1));
            const auto op = img::atn::op(steps[0].values);
            const std::string name = StyleLibrary::instance().groups()[0].items[1].name;
            QVERIFY(op && op->kind == img::atn::Op::Kind::StylePreset && op->text == name && op->v[0] == 0);
            QVERIFY(!steps[0].details.empty() && steps[0].details[0].find(name) != std::string::npos);
            const int at = s->history().index();
            s->addLayer();
            d.setLayerSelected(0, true);
            d.layer(0).style.reset();
            QVERIFY(actions->playAction(0, 0));
            QVERIFY(d.layer(0).style && d.layer(1).style && d.layer(1).style->items.size() == 1);
            QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Appliquer le style"));
            s->jumpTo(at);
        }
        // Maj + clic : ajouté (Contour noir) ; clic : remplacé (Évidé, fond à 0)
        panel->choose(0, 3, true);
        QCOMPARE(d.layer(0).style->items.size(), size_t(2));
        panel->choose(1, 6, false);
        QCOMPARE(d.layer(0).style->items.size(), size_t(1));
        QCOMPARE(int(d.layer(0).fillOpacity), 0);
        // Effacer le style
        panel->findChild<QToolButton*>(QStringLiteral("clearStyle"))->click();
        QVERIFY(!d.layer(0).style);
        s->undo();
        QVERIFY(d.layer(0).style);
        // Créer un style : la boîte « Nouveau style », puis le style après les groupes
        const size_t before = StyleLibrary::instance().groups().size();
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QLineEdit*>(QStringLiteral("styleName"))->setText(QStringLiteral("Mon évidé"));
            dlg->accept();
        });
        panel->findChild<QToolButton*>(QStringLiteral("newStyle"))->click();
        const auto& groups = StyleLibrary::instance().groups();
        QCOMPARE(groups.size(), before + (before == 3 ? 1 : 0));
        QCOMPARE(QString::fromStdString(groups.back().items.back().name), QStringLiteral("Mon évidé"));
        QCOMPARE(int(groups.back().items.back().fill.value_or(255)), 0);
        // Le nouveau style s'applique à un autre calque
        s->addLayer();
        panel->choose(static_cast<int>(groups.size()) - 1, static_cast<int>(groups.back().items.size()) - 1, false);
        QVERIFY(d.activeLayer()->style);
        QCOMPARE(int(d.activeLayer()->fillOpacity), 0);
        StyleLibrary::instance().remove(static_cast<int>(groups.size()) - 1, static_cast<int>(groups.back().items.size()) - 1);
        // Boîte Style de calque, ligne « Styles » : un style de la liste remplace les effets en cours
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* picker = dlg->findChild<StylePicker*>(QStringLiteral("dialogStyles"));
            QVERIFY(picker);
            picker->choose(0, 6, false); // Lueur externe
            dlg->accept();
        });
        w.command(QStringLiteral("layer.layerStyle.blendingOptions"))->trigger();
        QCOMPARE(d.activeLayer()->style->items.size(), size_t(1));
        QCOMPARE(d.activeLayer()->style->items[0].kind, img::FxKind::OuterGlow);
        QCOMPARE(int(d.activeLayer()->fillOpacity), 0); // ce style ne règle pas le Fond : le calque garde le sien (PhotoCraft #32108)
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            panel->window()->resize(260, 520);
            panel->window()->grab().save(dir + QStringLiteral("/styles-panel.png"));
        }
    }

    void channelShortcuts()
    {
        QSettings settings;
        settings.clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        settings.setValue(QStringLiteral("shortcuts/channel.load.slot6"), QStringLiteral("F21"));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(60, 40, true);
        auto* s = canvas->session();
        auto& d = s->doc();
        w.activateWindow();
        canvas->setFocus();
        QTRY_VERIFY(w.isActiveWindow());
        auto* load = w.command(QStringLiteral("channel.load.slot6"));
        auto* mask = w.command(QStringLiteral("channel.target.layerMask"));
        QVERIFY(load && mask);
        QTRY_VERIFY(!load->isEnabled() && !mask->isEnabled());
        QCOMPARE(w.command(QStringLiteral("channel.load.slot3"))->shortcut(), QKeySequence(QStringLiteral("Ctrl+Alt+3"))); // PhotoCraft #27554
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        s->setEditingMask(false);
        QTRY_VERIFY(mask->isEnabled());
        QTest::keyClick(canvas, Qt::Key_Backslash, Qt::ControlModifier);
        QTRY_VERIFY(s->editingMask());
        QTest::keyClick(canvas, Qt::Key_5, Qt::ControlModifier);
        QTRY_VERIFY(!s->editingMask() && s->colorTarget() == 4);
        QTest::keyClick(canvas, Qt::Key_2, Qt::ControlModifier | Qt::AltModifier);
        QTRY_COMPARE(int(d.selection().at(5, 5)), 255);
        QCOMPARE(int(s->colorTarget()), 4);
        s->deselect();
        QVERIFY(s->newChannel(QStringLiteral("Noir")));
        QTRY_VERIFY(load->isEnabled());
        QTest::keyClick(canvas, Qt::Key_2, Qt::ControlModifier);
        QTRY_VERIFY(s->allColorsTargeted());
        const int before = s->history().count();
        bool warned = false;
        QTimer::singleShot(0, &w, [&] {
            auto* msg = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(msg);
            warned = msg->text().contains(QStringLiteral("50 %")) && s->history().count() == before + 1;
            msg->accept();
        });
        QTest::keyClick(canvas, Qt::Key_F21);
        QVERIFY(warned && !d.hasSelection());
        w.activateWindow();
        canvas->setFocus();
        QTRY_VERIFY(w.isActiveWindow());
        QCOMPARE(s->alphaTarget(), -1);
        QTest::keyClick(canvas, Qt::Key_6, Qt::ControlModifier);
        QTRY_COMPARE(s->alphaTarget(), 0);
        QTest::keyClick(canvas, Qt::Key_Backslash, Qt::ControlModifier);
        QTRY_VERIFY(s->editingMask() && s->alphaTarget() == -1);
    }

    void legacyChannelShortcuts()
    {
        QSettings settings;
        settings.clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        const auto pref = QStringLiteral("prefs/useLegacyChannelShortcuts");
        const auto change = [&](MainWindow& w, bool accept) {
            const bool before = settings.value(pref).toBool();
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* box = dlg->findChild<QCheckBox*>(QStringLiteral("legacyChannelShortcuts"));
                QVERIFY(box && box->isChecked() == before);
                box->click();
                QCOMPARE(settings.value(pref).toBool(), before);
                if (accept) dlg->accept();
            });
            w.command(QStringLiteral("edit.keyboardShortcuts"))->trigger();
            QCOMPARE(settings.value(pref).toBool(), before != accept);
        };
        {
            MainWindow w;
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            auto* canvas = w.newDocument(60, 40, true);
            auto* s = canvas->session();
            auto& doc = s->doc();
            auto* zoom = w.command(QStringLiteral("view.actualPixels"));
            auto* red = w.command(QStringLiteral("channel.target.slot3"));
            QVERIFY(zoom && red);
            ChannelsPanel* panel = nullptr;
            for (QWidget* x : QApplication::allWidgets())
                if (x->objectName() == QStringLiteral("channelsPanel")) panel = qobject_cast<ChannelsPanel*>(x);
            QVERIFY(panel);
            auto* list = panel->findChild<QListWidget*>(QStringLiteral("channelList"));
            QVERIFY(list);
            const auto shortcut = [&](int row) { return list->item(row)->data(Qt::UserRole + 2).toString(); };
            QTRY_COMPARE(list->count(), 4);
            change(w, false);
            QCOMPARE(shortcut(0), QStringLiteral("Ctrl+2"));
            // La ligne du masque montre la touche de sa surimpression, les autres gardent les leurs (PhotoCraft #29107)
            QVERIFY(s->addMask(Session::MaskKind::RevealAll));
            QTRY_COMPARE(list->count(), 5);
            QCOMPARE(shortcut(4), QStringLiteral("\\"));
            QCOMPARE(shortcut(3), QStringLiteral("Ctrl+5"));
            s->undo();
            QTRY_COMPARE(list->count(), 4);
            change(w, true);
            QTRY_COMPARE(shortcut(0), QStringLiteral("Ctrl+~"));
            QCOMPARE(shortcut(1), QStringLiteral("Ctrl+1"));
            QCOMPARE(zoom->shortcuts(), QList<QKeySequence>{QKeySequence(QStringLiteral("Ctrl+Alt+0"))});
            QVERIFY(zoom->text().contains(QStringLiteral("Ctrl+1")));
            w.activateWindow();
            canvas->setFocus();
            QTRY_VERIFY(w.isActiveWindow());
            QTest::keyClick(canvas, Qt::Key_1, Qt::ControlModifier);
            QTRY_COMPARE(int(s->colorTarget()), 1);
            QTest::keyClick(canvas, Qt::Key_3, Qt::ControlModifier | Qt::AltModifier);
            QTRY_COMPARE(int(doc.selection().at(10, 10)), 255);
            QCOMPARE(int(s->colorTarget()), 1);
            QTest::keyClick(canvas, Qt::Key_QuoteLeft, Qt::ControlModifier);
            QTRY_VERIFY(s->allColorsTargeted());
            doc.channels.resize(6);
            s->layersChanged();
            QTRY_COMPARE(list->count(), 10);
            QCOMPARE(shortcut(9), QStringLiteral("Ctrl+9"));
            QTest::keyClick(canvas, Qt::Key_9, Qt::ControlModifier);
            QTRY_COMPARE(s->alphaTarget(), 5);
            QTest::keyClick(canvas, Qt::Key_QuoteLeft, Qt::ControlModifier);
            QTRY_COMPARE(s->alphaTarget(), -1);
            // Les touches dépendent du document, de la profondeur et de la cible (#18436).
            doc.color.format.mode = img::ColorMode::Grayscale;
            s->layersChanged();
            QTRY_COMPARE(list->count(), 7);
            QTRY_COMPARE(shortcut(0), QStringLiteral("Ctrl+1"));
            QCOMPARE(shortcut(1), QStringLiteral("Ctrl+2"));
            QTest::keyClick(canvas, Qt::Key_2, Qt::ControlModifier);
            QTRY_COMPARE(s->alphaTarget(), 0);
            QTest::keyClick(canvas, Qt::Key_1, Qt::ControlModifier);
            QTRY_COMPARE(s->alphaTarget(), -1);
            QVERIFY(s->addMask(Session::MaskKind::RevealAll));
            s->setEditingMask(true);
            QTRY_COMPARE(shortcut(0), QStringLiteral("Ctrl+2"));
            QCOMPARE(zoom->shortcut(), QKeySequence(QStringLiteral("Ctrl+1")));
            s->setEditingMask(false);
            QTRY_COMPARE(shortcut(0), QStringLiteral("Ctrl+1"));
            doc.color.format.sample = img::SampleType::U16;
            s->layersChanged();
            QTRY_COMPARE(red->shortcut(), QKeySequence(QStringLiteral("Ctrl+3")));
            w.newDocument(20, 20, true);
            QTRY_COMPARE(red->shortcut(), QKeySequence(QStringLiteral("Ctrl+1")));
            change(w, true);
            QTRY_COMPARE(red->shortcut(), QKeySequence(QStringLiteral("Ctrl+3")));
            QCOMPARE(zoom->shortcut(), QKeySequence(QStringLiteral("Ctrl+1")));
            QVERIFY(!settings.contains(QStringLiteral("shortcuts/channel.target.slot3")));
        }
        // Une touche attribuée ailleurs, même secondaire, et une touche supprimée restent prioritaires.
        settings.setValue(pref, true);
        settings.setValue(QStringLiteral("alternateShortcuts/view.rulers"), QStringList{QStringLiteral("Ctrl+1")});
        settings.setValue(QStringLiteral("shortcuts/channel.target.slot4"), QString());
        settings.setValue(QStringLiteral("shortcuts/channel.target.slot5"), QStringLiteral("F20"));
        MainWindow w;
        w.newDocument(20, 20, true);
        QTRY_VERIFY(w.command(QStringLiteral("channel.target.slot3"))->shortcuts().isEmpty());
        QVERIFY(w.command(QStringLiteral("channel.target.slot4"))->shortcuts().isEmpty());
        QCOMPARE(w.command(QStringLiteral("channel.target.slot5"))->shortcuts(),
                 (QList<QKeySequence>{QKeySequence(QStringLiteral("F20")), QKeySequence(QStringLiteral("Ctrl+3"))}));
    }

    // Sans sélection, Soustraire et Intersection chargent les valeurs de la couche, inversion comprise (#19599).
    void loadSelectionWithoutSelection()
    {
        using Op = img::Mask::Op;
        using Source = Session::SelectionSource;
        MainWindow w;
        Session* s = w.newDocument(8, 4, true)->session();
        auto& d = s->doc();
        s->addLayer();
        d.activeLayer()->pixels.fillRect({2, 0, 4, 4}, {0, 0, 0, 128});
        const auto half = img::Mask::rect(8, 4, {0, 0, 4, 4});
        d.activeLayer()->mask = img::maskFromSelection(half, true);
        s->selectMask(half, QStringLiteral("Rectangle"));
        QVERIFY(s->saveSelection(-1, QStringLiteral("Moitié"), Op::Replace));
        s->deselect();
        auto* load = w.command(QStringLiteral("select.loadSelection"));
        QTRY_VERIFY(load->isEnabled());
        for (const int op : {2, 3}) {
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* group = dlg->findChild<QButtonGroup*>();
                QVERIFY(group && group->checkedId() == 0 && group->button(op)->isEnabled());
                group->button(op)->click();
                dlg->findChild<QCheckBox*>(QStringLiteral("invert"))->setChecked(op == 3);
                dlg->accept();
            });
            load->trigger();
            QCOMPARE(d.selection().bounds(), (img::Rect{op == 3 ? 4 : 0, 0, 4, 4}));
            s->undo();
            QVERIFY(!d.hasSelection());
        }
        for (const auto& [source, index] : {std::pair{Source::Channel, 0}, std::pair{Source::Color, -1}, std::pair{Source::Color, 0},
                                           std::pair{Source::LayerMask, -1}, std::pair{Source::Transparency, -1}}) {
            QVERIFY(s->loadSelection(source, index, false, Op::Replace));
            const auto expected = d.selection();
            QVERIFY(!expected.empty());
            s->undo();
            for (const Op op : {Op::Subtract, Op::Intersect}) {
                QVERIFY(!d.hasSelection());
                QVERIFY(s->loadSelection(source, index, false, op));
                QVERIFY(d.selection() == expected);
                s->undo();
            }
        }
        using Step = img::atn::Op;
        const Step step{.kind = Step::Kind::LoadChannel, .v = {Step::Subtract, Step::Channel}, .text = "Moitié"};
        auto* actions = w.findChild<ActionsPanel*>();
        actions->askContinue = [](const QString&) { return false; };
        QVERIFY(actions->playSteps({img::ActionStep{.command = img::kActionPhotoshopStep, .values = {img::atn::value(step)}}}));
        QVERIFY(d.selection() == half);
    }

    void loadSelectionThumbnails()
    {
        using Op = img::Mask::Op;
        for (const auto depth : {img::SampleType::U8, img::SampleType::U16, img::SampleType::F32}) {
            img::Document doc(8, 4);
            doc.color.format.sample = depth;
            const int layer = doc.addLayer("Source");
            doc.layer(layer).pixels.fillRect({2, 0, 4, 4}, {0, 0, 0, 128});
            doc.layer(layer).mask = img::LayerMask(0);
            doc.layer(layer).mask->pixels.fillRect({2, 0, 4, 4}, {128, 128, 128, 255});
            doc.layer(layer).vmask = img::VectorMask{.path = img::rectShape(2, 0, 4, 4)};
            const int active = doc.addLayer("Cible");
            Session s(std::move(doc), QStringLiteral("Ouvrir"));
            const auto& d = s.doc();
            const int before = s.history().index();
            for (const Op op : {Op::Subtract, Op::Intersect}) {
                for (const bool mask : {false, true}) {
                    s.selectFromLayer(layer, mask, op);
                    QCOMPARE(d.active(), active);
                    QCOMPARE(d.selection().bounds(), (img::Rect{2, 0, 4, 4}));
                    QCOMPARE(d.selection().at(3, 1), 128);
                    QCOMPARE(s.history().index(), before + 1);
                    QCOMPARE(s.history().label(before + 1), QStringLiteral("Récupérer la sélection"));
                    s.undo();
                    QVERIFY(!d.hasSelection());
                    s.redo();
                    QCOMPARE(d.selection().at(3, 1), 128);
                    s.undo();
                }
                s.selectFromVectorMask(layer, op);
                QCOMPARE(d.selection().bounds(), (img::Rect{2, 0, 4, 4}));
                s.undo();
                s.selectFromLayer(active, false, op); // vignette vide : une étape, aucune sélection
                QVERIFY(!d.hasSelection());
                QCOMPARE(s.history().index(), before + 1);
                s.undo();
            }
            // Une sélection déjà présente garde l'arithmétique des couches, y compris après Tout sélectionner.
            const uint8_t row[]{160, 160, 160, 160, 0, 0, 0, 0};
            s.selectMask(img::Mask::fromBytes(8, 4, row, 0), QStringLiteral("Sélection"));
            for (const bool mask : {false, true}) {
                for (const Op op : {Op::Add, Op::Subtract, Op::Intersect}) {
                    s.selectFromLayer(layer, mask, op);
                    QCOMPARE(d.selection().at(1, 1), op == Op::Intersect ? 0 : 160);
                    QCOMPARE(d.selection().at(3, 1), op == Op::Add ? 208 : 80);
                    QCOMPARE(d.selection().at(5, 1), op == Op::Add ? 128 : 0);
                    s.undo();
                }
            }
            s.selectMask(img::Mask::all(8, 4), QStringLiteral("Tout sélectionner"));
            s.selectFromLayer(layer, false, Op::Subtract);
            QCOMPARE(d.selection().at(1, 1), 255);
            QCOMPARE(d.selection().at(3, 1), 127);
        }
    }

    // Une vignette de masque composé désigne son propre masque, y compris au rejeu sur un calque non actif.
    void loadSelectionComposedMaskAction()
    {
        QSettings().remove(QStringLiteral("layers/thumbnailSize"));
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(80, 40, false)->session();
        const auto& d = s->doc();
        const auto left = img::Mask::rect(80, 40, {0, 0, 20, 40}), right = img::Mask::rect(80, 40, {40, 0, 40, 40});
        s->selectMask(left, QStringLiteral("Gauche"));
        QVERIFY(s->addMask(Session::MaskKind::RevealSelection));
        s->selectMask(right, QStringLiteral("Droite"));
        QVERIFY(s->addExtraMask());
        QCOMPARE(d.chosenMaskIndex(), 1);
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        auto* actions = w.actionsPanel();
        const auto saved = actions->sets();
        const auto restore = qScopeGuard([&] { actions->stop(); actions->setSets(saved); });
        actions->askContinue = [](const QString&) { return false; };
        for (const bool other : {false, true}) {
            // Le premier du calque actif alors que le deuxième est choisi, puis le deuxième d'un autre calque.
            if (other) s->addLayer();
            const int active = d.active(), before = s->history().index();
            const auto& expected = other ? right : left;
            QTRY_COMPARE(list->count(), other ? 3 : 2);
            actions->setSets({img::ActionSet{"Essai", {img::Action{.name = "Masque"}}}});
            actions->select({0, 0, -1});
            actions->startRecording();
            const QRect row = list->visualItemRect(list->item(other ? 2 : 0));
            QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::ControlModifier | Qt::AltModifier, QPoint(row.left() + (other ? 65 : 114), row.center().y()));
            QTRY_COMPARE(s->history().index(), before + 1);
            actions->stop();
            QVERIFY(d.selection() == expected);
            QCOMPARE(d.active(), active);
            img::atn::Report out, in;
            const auto back = img::atn::read(img::atn::write(actions->sets(), out), in);
            QCOMPARE(out.own.size(), size_t(1)); // le rang d'un masque composé est propre à Imagine
            QVERIFY(back.size() == 1 && back[0].actions.size() == 1);
            const auto& steps = back[0].actions[0].steps;
            QCOMPARE(steps.size(), size_t(1));
            s->undo();
            QVERIFY(!d.hasSelection());
            QVERIFY(actions->playSteps(steps));
            QVERIFY(d.selection() == expected);
            QCOMPARE(d.active(), active);
            QCOMPARE(s->history().index(), before + 1);
            s->undo();
            if (other) {
                s->doc().layer(0).mask->more.clear();
                QVERIFY(!actions->playSteps(steps)); // le deuxième a disparu, ne pas charger le premier
                QVERIFY(!d.hasSelection());
                QCOMPARE(s->history().index(), before);
            }
        }
    }

    // Ctrl + clic sur le contenu ou sur le masque, puis la même action relue depuis un .atn.
    void loadSelectionAdjustmentAndFill()
    {
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(80, 40, true)->session();
        const auto& d = s->doc();
        const img::Mask all = img::Mask::all(80, 40), left = img::Mask::rect(80, 40, {0, 0, 20, 40}), right = img::Mask::rect(80, 40, {40, 0, 40, 40});
        s->selectMask(left, QStringLiteral("Gauche"));
        s->newAdjustmentLayer({.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif"), QStringLiteral("Négatif"));
        s->selectMask(right, QStringLiteral("Droite"));
        const int fill = s->newFillLayer({}, QStringLiteral("Uni"), QStringLiteral("Couleur"));
        QVERIFY(!d.hasSelection());
        auto* layers = w.findChild<LayersPanel*>();
        auto* list = layers->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 3);
        QSignalSpy warning(layers, &LayersPanel::blankVideoEmpty);
        auto* actions = w.actionsPanel();
        const auto saved = actions->sets();
        const auto restore = qScopeGuard([&] { actions->stop(); actions->setSets(saved); });
        actions->setSets({img::ActionSet{"Essai", {img::Action{.name = "Vignettes"}}}});
        actions->select({0, 0, -1});
        actions->startRecording();
        const int before = s->history().index();
        const img::Mask expected[]{all, left, all, right};
        for (int k = 0; k < 4; ++k) {
            const QRect row = list->visualItemRect(list->item(k < 2 ? 1 : 0));
            QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::ControlModifier, QPoint(row.left() + (k % 2 ? 114 : 58), row.center().y()));
            QTRY_COMPARE(s->history().index(), before + k + 1);
            QVERIFY(d.selection() == expected[k]);
            QCOMPARE(d.active(), fill); // le réglage est nommé dans l'action, le remplissage est la cible
        }
        actions->stop();
        img::atn::Report out, in;
        const auto back = img::atn::read(img::atn::write(actions->sets(), out), in);
        QVERIFY(back.size() == 1 && back[0].actions.size() == 1);
        const auto& steps = back[0].actions[0].steps;
        QCOMPARE(steps.size(), size_t(4));
        for (int k = 0; k < 4; ++k) s->undo();
        QVERIFY(!d.hasSelection());
        actions->askContinue = [](const QString&) { return false; };
        for (size_t k = 0; k < steps.size(); ++k) {
            QVERIFY(actions->playSteps({steps[k]}));
            QVERIFY(d.selection() == expected[k]);
            QCOMPARE(d.active(), fill);
        }
        QCOMPARE(s->history().index(), before + 4);
        // Une forme se distingue d'un remplissage ordinaire. Le groupe, lui, laisse la sélection intacte.
        const int shape = s->newShapeLayer(img::rectShape(10, 5, 30, 20), {255, 0, 0, 255}, QStringLiteral("Rectangle"));
        QVERIFY(actions->playSteps({steps[2]}));
        QCOMPARE(d.selection().bounds(), (img::Rect{10, 5, 30, 20}));
        QVERIFY(d.layer(shape).shape && d.layer(shape).fill && d.layer(shape).vmask);
        s->newGroup(QStringLiteral("Groupe"));
        const int grouped = s->history().index();
        QVERIFY(actions->playSteps({steps[2]}));
        QCOMPARE(s->history().index(), grouped);
        QCOMPARE(d.selection().bounds(), (img::Rect{10, 5, 30, 20}));
        QCOMPARE(warning.count(), 0);
    }

    void channels()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        // Ce que montre la vue (couches montrées dans le panneau Couches)
        const auto view = [&](int x, int y) {
            uint8_t p[4];
            img::compositeView(d, {x, y, 1, 1}, p, 4);
            return QColor(p[0], p[1], p[2]);
        };
        ChannelsPanel* panel = nullptr; // le panneau peut flotter hors de la fenêtre
        for (QWidget* x : QApplication::allWidgets())
            if (x->objectName() == QStringLiteral("channelsPanel")) panel = qobject_cast<ChannelsPanel*>(x);
        QVERIFY(panel);
        auto* list = panel->findChild<QListWidget*>(QStringLiteral("channelList"));
        QTRY_COMPARE(list->count(), 4); // RVB, Rouge, Vert, Bleu
        QCOMPARE(list->item(1)->text(), QStringLiteral("Rouge"));
        // Sans sélection, Mémoriser la sélection est grisé
        QVERIFY(!w.command(QStringLiteral("select.saveSelection"))->isEnabled());
        s->combineSelection(img::Mask::rect(60, 40, {10, 10, 20, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(w.command(QStringLiteral("select.saveSelection"))->isEnabled());
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            QCOMPARE(dlg->findChild<QLineEdit*>(QStringLiteral("channelName"))->text(), QStringLiteral("Alpha 1"));
            dlg->accept();
        });
        w.command(QStringLiteral("select.saveSelection"))->trigger();
        QCOMPARE(d.channels.size(), size_t(1));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Mémoriser la sélection"));
        QTRY_COMPARE(list->count(), 5);
        QCOMPARE(list->item(4)->text(), QStringLiteral("Alpha 1"));
        {
            // Les forces partielles se mêlent comme les couches ; le nom tapé reste tel quel (PhotoCraft #31815, #31820)
            using Op = img::Mask::Op;
            Session t(img::Document(60, 40), QStringLiteral("Ouvrir"));
            const auto half = [&t] {
                const std::vector<uint8_t> v(60 * 40, 128);
                t.selectMask(img::Mask::fromBytes(60, 40, v.data(), 60), QStringLiteral("x"));
            };
            half();
            QVERIFY(t.saveSelection(-1, QStringLiteral(" Zone "), Op::Replace) && t.saveSelection(-1, QStringLiteral("   "), Op::Replace));
            QVERIFY(t.saveSelection(-1, QString(300, QLatin1Char('a')), Op::Replace));
            QCOMPARE(t.doc().channels[0].name, std::string(" Zone "));
            QCOMPARE(t.doc().channels[1].name, std::string("Alpha 1"));
            QCOMPARE(t.doc().channels[2].name.size(), size_t(255));
            const auto near = [](int got, int want) { return std::abs(got - want) <= 1; };
            QVERIFY(t.saveSelection(0, QString(), Op::Add) && near(t.doc().channels[0].plane.value(5, 5), 192));
            QVERIFY(t.saveSelection(1, QString(), Op::Intersect) && near(t.doc().channels[1].plane.value(5, 5), 64));
            QVERIFY(t.loadSelection(Session::SelectionSource::Channel, 2, false, Op::Intersect));
            QVERIFY(near(t.doc().selection().at(5, 5), 64));
        }
        // Récupérer la sélection, inversée
        s->deselect();
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QCheckBox*>(QStringLiteral("invert"))->setChecked(true);
            dlg->accept();
        });
        w.command(QStringLiteral("select.loadSelection"))->trigger();
        QCOMPARE(int(d.selection().at(15, 15)), 0);
        QCOMPARE(int(d.selection().at(2, 2)), 255);
        s->deselect();
        // Clic sur Alpha 1 : la couche seule, en gris ; l'onglet le dit
        panel->click(4, {});
        QCOMPARE(s->alphaTarget(), 0);
        QCOMPARE(view(15, 15), QColor(255, 255, 255));
        QCOMPARE(view(2, 2), QColor(0, 0, 0));
        // Peinture sur la couche : Remplir avec du noir, dans un carré
        s->combineSelection(img::Mask::rect(60, 40, {12, 12, 4, 4}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        img::FillOptions fo;
        QVERIFY(s->fill({0, 0, 0, 255}, fo, QStringLiteral("Remplir")));
        s->deselect();
        QCOMPARE(view(13, 13), QColor(0, 0, 0));
        QCOMPARE(view(20, 15), QColor(255, 255, 255));
        QCOMPARE(d.layer(0).pixelAt(13, 13).r, uint8_t(255)); // le calque n'a pas bougé
        // Ctrl+2 : l'image ; la couche est cachée
        w.activateWindow(); // les boîtes de dialogue avaient pris le clavier
        QVERIFY(QTest::qWaitForWindowActive(&w));
        QTest::keyClick(&w, Qt::Key_2, Qt::ControlModifier);
        QCOMPARE(s->alphaTarget(), -1);
        QCOMPARE(view(13, 13), QColor(255, 255, 255));
        // L'œil d'Alpha 1 avec l'image : surimpression rouge sur les zones masquées
        s->setChannelVisible(3, true);
        QCOMPARE(view(2, 2), QColor(255, 127, 127));
        QCOMPARE(view(20, 15), QColor(255, 255, 255));
        s->setChannelVisible(3, false);
        // Ctrl+3 : Rouge seul ; remplir en bleu ne change que le rouge (le blanc devient cyan)
        QTest::keyClick(&w, Qt::Key_3, Qt::ControlModifier);
        QCOMPARE(int(s->colorTarget()), 1);
        QVERIFY(s->fill({0, 0, 255, 255}, fo, QStringLiteral("Remplir")));
        QCOMPARE(view(5, 5), QColor(0, 0, 0)); // la couche Rouge en gris
        QTest::keyClick(&w, Qt::Key_2, Qt::ControlModifier);
        QCOMPARE(view(5, 5), QColor(0, 255, 255));
        s->undo();
        QCOMPARE(view(5, 5), QColor(255, 255, 255));
        // Options de couche, enregistrement, suppression
        img::AlphaChannel o = d.channels[0];
        o.name = "Masque";
        o.opacity = 0.8f;
        QVERIFY(s->setChannelOptions(0, o, QStringLiteral("Options de couche")));
        QTRY_COMPARE(list->item(4)->text(), QStringLiteral("Masque"));
        const std::vector<uint8_t> bytes = img::encodeDocument(d);
        img::Document e(1, 1);
        std::string error;
        QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), e, error));
        QCOMPARE(e.channels.size(), size_t(1));
        QCOMPARE(QString::fromStdString(e.channels[0].name), QStringLiteral("Masque"));
        panel->click(4, {});
        QTRY_VERIFY(panel->findChild<QToolButton*>(QStringLiteral("deleteChannel"))->isEnabled());
        panel->findChild<QToolButton*>(QStringLiteral("deleteChannel"))->click();
        QVERIFY(d.channels.empty());
        QCOMPARE(s->alphaTarget(), -1);
        s->undo();
        QCOMPARE(d.channels.size(), size_t(1));
        // Ctrl + clic sur la couche : sélection d'après elle
        panel->click(4, Qt::ControlModifier);
        QCOMPARE(int(d.selection().at(20, 15)), 255);
        QCOMPARE(int(d.selection().at(13, 13)), 0);
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            s->setChannelVisible(3, true);
            if (auto* dock = w.findChild<ads::CDockWidget*>(QStringLiteral("channels"))) dock->setAsCurrentTab();
            QTest::qWait(50);
            w.grab().save(dir + QStringLiteral("/couches.png"));
            ChannelsPanel alone; // le panneau seul, à sa taille habituelle
            alone.setSession(s);
            alone.resize(330, 300);
            alone.show();
            QVERIFY(QTest::qWaitForWindowExposed(&alone));
            QTest::qWait(50);
            alone.grab().save(dir + QStringLiteral("/couches-panneau.png"));
        }
    }

    // Panneau Couches : Nouvelle couche… et Alt + clic sur « Créer une couche » (la boîte), glisser une couche alpha pour
    // changer l'ordre ou sur un bouton du bas (PhotoCraft channels_panel, #11451)
    void channelsReorderAndNew()
    {
        const QString kept = QStringLiteral("channels/newChannel"); // les derniers réglages validés
        const auto restore = qScopeGuard([&] { QSettings().remove(kept); });
        QSettings().remove(kept);
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        ChannelsPanel* panel = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (x->objectName() == QStringLiteral("channelsPanel")) panel = qobject_cast<ChannelsPanel*>(x);
        QVERIFY(panel);
        // Le panneau est dans la colonne d'icônes : son dock s'ouvre par l'action de la fenêtre
        if (!panel->isVisible()) w.command(QStringLiteral("window.panel.channels"))->trigger();
        if (!panel->isVisible())
            if (auto* dock = qobject_cast<ads::CDockWidget*>(panel->parentWidget())) dock->toggleView(true);
        QTRY_VERIFY(panel->isVisible());
        auto* list = panel->findChild<QListWidget*>(QStringLiteral("channelList"));
        QTRY_VERIFY(list->isVisible());
        auto* add = panel->findChild<QToolButton*>(QStringLiteral("newChannel"));
        // Alt + clic : la boîte Nouvelle couche (nom proposé, zones sélectionnées, opacité), pas de ton direct
        auto* poll = new QTimer(&w);
        poll->start(10);
        connect(poll, &QTimer::timeout, &w, [poll] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            poll->deleteLater();
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            QCOMPARE(dlg->objectName(), QStringLiteral("newChannelOptions"));
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Nouvelle couche"));
            QCOMPARE(dlg->findChild<QLineEdit*>(QStringLiteral("channelName"))->text(), QStringLiteral("Alpha 1"));
            QVERIFY(!dlg->findChild<QRadioButton*>(QStringLiteral("spotColor"))->isVisible());
            dlg->findChild<QRadioButton*>(QStringLiteral("selectedAreas"))->setChecked(true);
            dlg->findChild<QSpinBox*>(QStringLiteral("channelOpacity"))->setValue(70);
            dlg->accept();
        });
        QTest::mouseClick(add, Qt::LeftButton, Qt::AltModifier);
        QTRY_COMPARE(d.channels.size(), size_t(1));
        QVERIFY(d.channels[0].selectedAreas && std::abs(d.channels[0].opacity - 0.7f) < 1e-3f);
        QCOMPARE(int(d.channels[0].plane.value(5, 5)), 255); // zones sélectionnées, rien de sélectionné : blanche (PhotoCraft #17641)
        QVERIFY(img::selectionFromChannel(d.channels[0], d.width(), d.height()).empty());
        {
            // Y mémoriser une sélection la rend noire ; passer aux zones masquées inverse le gris, et la même sélection se récupère
            const int step = s->history().index();
            s->combineSelection(img::Mask::rect(d.width(), d.height(), {2, 2, 6, 6}), img::Mask::Op::Replace, QStringLiteral("Sélection"));
            QVERIFY(s->saveSelection(0, {}, img::Mask::Op::Replace));
            QCOMPARE(int(d.channels[0].plane.value(5, 5)), 0);
            QCOMPARE(int(d.channels[0].plane.value(10, 10)), 255);
            for (const bool selected : {false, true}) {
                img::AlphaChannel options = d.channels[0];
                options.selectedAreas = selected;
                QVERIFY(s->setChannelOptions(0, options, QStringLiteral("Options de couche")));
                QCOMPARE(int(d.channels[0].plane.value(5, 5)), selected ? 0 : 255);
                s->deselect();
                QVERIFY(s->loadSelection(Session::SelectionSource::Channel, 0, false, img::Mask::Op::Replace));
                QCOMPARE(int(d.selection().at(5, 5)), 255);
                QCOMPARE(int(d.selection().at(10, 10)), 0);
            }
            s->jumpTo(step);
        }
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Nouvelle couche"));
        // Un clic simple : tout de suite, sans boîte
        add->click();
        add->click();
        QCOMPARE(d.channels.size(), size_t(3));
        QCOMPARE(QString::fromStdString(d.channels[2].name), QStringLiteral("Alpha 3"));
        QCOMPARE(s->alphaTarget(), 2);
        // Il reprend les réglages validés dans la boîte (PhotoCraft #27561)
        for (size_t k = 1; k < 3; ++k) QVERIFY(d.channels[k].selectedAreas && std::abs(d.channels[k].opacity - 0.7f) < 1e-3f);
        QTRY_COMPARE(list->count(), 7);
        const auto rowCenter = [&](int row) { return list->visualItemRect(list->item(row)).center(); };
        const auto drag = [&](int row, QPoint to) {
            QWidget* vp = list->viewport();
            QTest::mousePress(vp, Qt::LeftButton, {}, rowCenter(row));
            QTest::mouseMove(vp, rowCenter(row) + QPoint(0, 6));
            QTest::mouseMove(vp, to);
            QTest::mouseRelease(vp, Qt::LeftButton, {}, to);
            QCoreApplication::processEvents();
        };
        // Alpha 3 (ligne 6) au-dessus d'Alpha 1 (ligne 4) : Alpha 3, Alpha 1, Alpha 2 ; la cible suit
        drag(6, list->visualItemRect(list->item(4)).topLeft() + QPoint(60, 3));
        QCOMPARE(QString::fromStdString(d.channels[0].name), QStringLiteral("Alpha 3"));
        QCOMPARE(QString::fromStdString(d.channels[1].name), QStringLiteral("Alpha 1"));
        QCOMPARE(s->alphaTarget(), 0);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Réorganiser les couches"));
        s->undo();
        QCOMPARE(QString::fromStdString(d.channels[0].name), QStringLiteral("Alpha 1"));
        s->redo();
        QTRY_COMPARE(list->item(4)->text(), QStringLiteral("Alpha 3"));
        // Alpha 3 (ligne 4) sous Alpha 2 (ligne 6)
        drag(4, list->visualItemRect(list->item(6)).bottomLeft() + QPoint(60, -3));
        QCOMPARE(QString::fromStdString(d.channels[2].name), QStringLiteral("Alpha 3"));
        QTRY_COMPARE(list->item(6)->text(), QStringLiteral("Alpha 3"));
        // Sur « Créer une couche » : une copie ; sur la corbeille : supprimée
        const auto onButton = [&](const char* name) {
            auto* b = panel->findChild<QToolButton*>(QLatin1String(name));
            return list->viewport()->mapFromGlobal(b->mapToGlobal(b->rect().center()));
        };
        drag(4, onButton("newChannel"));
        QCOMPARE(d.channels.size(), size_t(4));
        QCOMPARE(QString::fromStdString(d.channels[3].name), QStringLiteral("Alpha 1 copie"));
        QTRY_COMPARE(list->count(), 8);
        drag(7, onButton("deleteChannel"));
        QCOMPARE(d.channels.size(), size_t(3));
        // Une couleur ne se glisse pas
        const int states = s->history().count();
        drag(1, list->visualItemRect(list->item(5)).center());
        QCOMPARE(s->history().count(), states);
    }

    void moveSelectedPixels()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        w.command(QStringLiteral("view.snap"))->trigger(); // sans magnétisme
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint a, QPoint b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, a);
            for (int i = 1; i <= 6; ++i) {
                const QPointF p = QPointF(a) + QPointF(b - a) * i / 6;
                QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, b);
        };
        // Un calque avec un carré rouge ; la sélection autour du carré
        s->addLayer();
        s->combineSelection(img::Mask::rect(100, 60, {10, 10, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        img::FillOptions fo;
        QVERIFY(s->fill({255, 0, 0, 255}, fo, QStringLiteral("Remplir")));
        w.setTool(Tool::Move);
        // Glisser : le carré part de 30 px à droite, le trou est transparent, la sélection suit
        drag(at(20, 20), at(50, 20));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Déplacement"));
        QCOMPARE(d.layer(1).pixelAt(45, 20).r, uint8_t(255));
        QCOMPARE(d.layer(1).pixelAt(15, 20).a, uint8_t(0));
        QCOMPARE(int(d.selection().at(45, 20)), 255);
        QCOMPARE(int(d.selection().at(15, 20)), 0);
        // Alt : dupliqués ; l'original reste
        drag(at(45, 20), at(45, 45), Qt::AltModifier);
        QCOMPARE(d.layer(1).pixelAt(45, 20).r, uint8_t(255));
        QCOMPARE(d.layer(1).pixelAt(45, 45).r, uint8_t(255));
        s->undo();
        QCOMPARE(d.layer(1).pixelAt(45, 45).a, uint8_t(0));
        // Flèches : un pixel
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Right);
        QCOMPARE(d.layer(1).pixelAt(60, 20).r, uint8_t(255));
        QCOMPARE(d.layer(1).pixelAt(40, 20).a, uint8_t(0));
        QCOMPARE(int(d.selection().at(60, 20)), 255);
        // Un simple clic ne change rien
        const int states = s->history().count();
        drag(at(50, 20), at(50, 20));
        QCOMPARE(s->history().count(), states);
        // Sans sélection, Alt + glisser duplique le calque ; un seul état « Déplacement »
        s->deselect();
        const int layers = d.layerCount(), before = s->history().count();
        drag(at(60, 20), at(60, 40), Qt::AltModifier);
        QCOMPARE(d.layerCount(), layers + 1);
        QCOMPARE(s->history().count(), before + 1);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Déplacement"));
        QCOMPARE(d.layer(d.active()).pixelAt(60, 40).r, uint8_t(255));
        QCOMPARE(d.layer(d.active() - 1).pixelAt(60, 20).r, uint8_t(255));
        s->undo();
        QCOMPARE(d.layerCount(), layers);
        // Sélection automatique : Maj + clic ajoute le calque touché à la sélection de calques
        s->addLayer();
        s->combineSelection(img::Mask::rect(100, 60, {80, 5, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(s->fill({0, 255, 0, 255}, fo, QStringLiteral("Remplir")));
        s->deselect();
        const int green = d.active();
        s->setActiveLayer(1);
        w.tools().move.autoSelect = true;
        drag(at(85, 10), at(85, 10), Qt::ShiftModifier);
        QVERIFY(d.isSelected(1));
        QVERIFY(d.isSelected(green));
        w.tools().move.autoSelect = false;
        // Sur l'arrière-plan : le trou prend la couleur d'arrière-plan
        s->setActiveLayer(0);
        s->combineSelection(img::Mask::rect(100, 60, {70, 40, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(s->fill({0, 0, 255, 255}, fo, QStringLiteral("Remplir")));
        w.tools().background = QColor(0, 255, 0);
        drag(at(75, 45), at(85, 45));
        QCOMPARE(d.layer(0).pixelAt(72, 45), (img::Rgba8{0, 255, 0, 255}));
        QCOMPARE(d.layer(0).pixelAt(85, 45), (img::Rgba8{0, 0, 255, 255}));
        QVERIFY(d.layer(0).background);
    }

    // Outil Déplacement avec une sélection : dedans, l'appui garde le calque actif et tire ses pixels ; dehors, il choisit un
    // calque, et le glisser déplace les calques entiers et la sélection (PhotoCraft #27053)
    void moveToolAroundSelection()
    {
        QSettings().clear();
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.command(QStringLiteral("view.snap"))->trigger(); // sans magnétisme
        const img::Rect RED{20, 20, 80, 80}, BLUE{160, 20, 80, 80}, GREEN{70, 70, 20, 20}, HALF{20, 20, 40, 80};
        const QPointF ON_BLUE(200, 80), ON_GREEN(80, 80), EMPTY(140, 170);
        CanvasWidget* c = nullptr;
        Session* s = nullptr;
        img::Document* d = nullptr;
        enum { Background, Red, Blue, Green };
        const auto fresh = [&](bool autoSelect, img::Rect selected) { // le rouge, le bleu à côté et un petit vert sur le rouge ; le rouge actif
            c = w.newDocument(300, 200, true);
            c->zoomTo(2, QPointF(c->rect().center()));
            s = c->session();
            d = &s->doc();
            for (const auto& [r, color] : {std::pair{RED, img::Rgba8{255, 0, 0, 255}}, {BLUE, {0, 0, 255, 255}}, {GREEN, {0, 255, 0, 255}}}) {
                s->addLayer();
                d->activeLayer()->pixels.fillRect(r, color);
            }
            s->setActiveLayer(Red);
            s->notifyPixels(s->docRect());
            s->commit(QStringLiteral("Calques"));
            s->combineSelection(img::Mask::rect(300, 200, selected), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
            w.setTool(Tool::Move);
            w.tools().move.autoSelect = autoSelect;
            w.tools().move.transformControls = false;
        };
        const auto drag = [&](QPointF from, QPointF by, Qt::KeyboardModifiers mods) {
            QTest::mousePress(c, Qt::LeftButton, mods, c->fromDoc(from).toPoint());
            for (int i = 1; i <= 2 && !by.isNull(); ++i) {
                const QPointF p = c->fromDoc(from).toPoint() + (c->fromDoc(from + by) - c->fromDoc(from)) * i / 2;
                QMouseEvent move(QEvent::MouseMove, p, c->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(c, &move);
            }
            QTest::mouseRelease(c, Qt::LeftButton, mods, c->fromDoc(from + by).toPoint());
            QTest::keyRelease(c, Qt::Key_Control); // la touche ne reste pas tenue
        };
        const QPointF BY(30, 40);
        const auto moved = [](img::Rect r) { return r.translated(30, 40); };
        const auto bounds = [&](int k) { return img::contentBounds(d->layer(k)); };
        const auto chosen = [&] { return d->selectedLayers(); };
        const auto selection = [&] { return d->selection().bounds(); };
        using Ids = std::vector<int>;
        // Les deux façons de choisir : Sélection auto, ou Ctrl quand elle est éteinte
        for (const auto& [picks, mods] : {std::pair{false, Qt::KeyboardModifiers(Qt::ControlModifier)}, {true, Qt::KeyboardModifiers()}}) {
            fresh(picks, RED);
            const int states = s->history().count();
            drag(ON_BLUE, {}, mods);
            QVERIFY(chosen() == Ids{Blue} && selection() == RED);
            s->setActiveLayer(Red);
            drag(ON_GREEN, {}, mods); // dedans, rien n'est choisi
            QVERIFY(chosen() == Ids{Red} && selection() == RED);
            s->setLayerSelection({Red, Blue}, Red);
            drag(ON_GREEN, {}, mods);
            QVERIFY((chosen() == Ids{Red, Blue}));
            s->setLayerSelection({Red}, Red);
            drag(ON_BLUE, {}, mods ^ Qt::ControlModifier); // sans choisir
            QVERIFY(chosen() == Ids{Red});
            QCOMPARE(s->history().count(), states);

            // Sans calque actif, l'appui dans la sélection en choisit un, dont les pixels sélectionnés partent
            s->deselectLayers();
            drag(ON_GREEN, BY, mods);
            QVERIFY(chosen() == Ids{Green} && bounds(Green) == moved(GREEN) && bounds(Red) == RED);

            fresh(picks, HALF);
            drag({40, 40}, BY, mods); // dedans : la moitié choisie
            QVERIFY(chosen() == Ids{Red} && selection() == moved(HALF));
            QCOMPARE(bounds(Red), (img::Rect{50, 20, 50, 120}));

            const img::Rect wide{20, 20, 160, 80}; // sur une partie du bleu, qui n'est pas coupée
            fresh(picks, wide);
            const int before = s->history().count();
            drag(ON_BLUE, BY, mods);
            QVERIFY(chosen() == Ids{Blue} && selection() == moved(wide));
            QVERIFY(bounds(Blue) == moved(BLUE) && bounds(Red) == RED);
            QCOMPARE(s->history().count(), before + 1);
            s->undo();
            QVERIFY(selection() == wide && bounds(Blue) == BLUE);
        }
        // Un clic dehors sur rien ne désélectionne que les calques
        fresh(true, RED);
        drag(EMPTY, {}, {});
        QVERIFY(chosen().empty() && selection() == RED);
        // Sans choisir : le calque actif entier, même ses pixels verrouillés ; l'outil lui-même, et Ctrl avec le pinceau
        for (const Tool tool : {Tool::Move, Tool::Brush}) {
            fresh(false, HALF);
            d->layer(Red).locks = img::LockPixels;
            w.setTool(tool);
            drag(ON_BLUE, BY, tool == Tool::Move ? Qt::NoModifier : Qt::ControlModifier);
            QVERIFY(bounds(Red) == moved(RED) && bounds(Blue) == BLUE && selection() == moved(HALF));
        }
        // Alt : le calque entier copié, en un état
        fresh(true, RED);
        int states = s->history().count();
        drag(ON_BLUE, BY, Qt::AltModifier);
        QVERIFY(d->layerCount() == 5 && s->history().count() == states + 1);
        QVERIFY(bounds(d->active()) == moved(BLUE) && bounds(Blue) == BLUE && selection() == moved(RED));
        // L'arrière-plan tiré de dehors est refusé
        fresh(false, RED);
        s->setActiveLayer(Background);
        states = s->history().count();
        drag(EMPTY, BY, Qt::ShiftModifier);
        QVERIFY(s->history().count() == states && selection() == RED);
        // La pièce qui flotte compte où elle se voit ; un appui ailleurs la pose
        fresh(true, RED);
        drag({30, 30}, {100, 0}, {});
        QVERIFY(s->hasFloatingPixels());
        drag({170, 80}, {}, {});
        QVERIFY(chosen() == Ids{Red} && s->hasFloatingPixels());
        drag(ON_GREEN, {}, {});
        QVERIFY(chosen() == Ids{Green} && selection() == RED.translated(100, 0) && !s->hasFloatingPixels());
        // Dedans, plusieurs calques ou une forme partent entiers, et la sélection avec eux ; pas avec les flèches
        fresh(false, HALF);
        s->setLayerSelection({Red, Blue}, Red);
        drag({40, 40}, BY, {});
        QVERIFY(bounds(Red) == moved(RED) && bounds(Blue) == moved(BLUE) && selection() == moved(HALF));
        c->setFocus();
        QTest::keyClick(c, Qt::Key_Right);
        QVERIFY(bounds(Red) == RED.translated(31, 40) && selection() == moved(HALF));

        // Enregistré puis rejoué : les calques entiers et la sélection, avec leur copie ou non
        for (const auto mods : {Qt::NoModifier, Qt::AltModifier}) {
            fresh(false, HALF);
            auto* panel = w.findChild<ActionsPanel*>();
            panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Calque"}}}});
            panel->select({0, 0, -1});
            panel->startRecording();
            drag(ON_BLUE, BY, mods);
            panel->stop();
            const QImage expected = s->render();
            const int layers = d->layerCount();
            // L'étape traverse un fichier .atn sans devenir un déplacement de pixels
            img::atn::Report out, in;
            const auto back = img::atn::read(img::atn::write(panel->sets(), out), in);
            QVERIFY(back.size() == 1 && back[0].actions[0].steps[0].values == panel->sets()[0].actions[0].steps[0].values);
            fresh(false, HALF);
            QVERIFY(panel->playAction(0, 0));
            QVERIFY(s->render() == expected && d->layerCount() == layers && selection() == moved(HALF));
        }
        for (int k = 0; k < w.documentArea()->tabs()->count(); ++k)
            if (auto* one = qobject_cast<CanvasWidget*>(w.documentArea()->tabs()->widget(k))) one->session()->setUnsaved(false);
    }

    // Les pixels déplacés flottent jusqu'à la désélection ou au changement d'outil (PhotoCraft float_cmds.rs)
    void floatingPixels_data()
    {
        QTest::addColumn<int>("depth");
        QTest::newRow("8 bits") << 8;
        QTest::newRow("16 bits") << 16;
    }

    void floatingPixels()
    {
        QFETCH(int, depth);
        using Kind = img::atn::Op::Kind;
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        // Un fond rayé, et un carré dégradé à déplacer par-dessus
        const auto fresh = [&] {
            CanvasWidget* c = w.newDocument(100, 60, true);
            Session* s = c->session();
            if (depth == 16) w.command(QStringLiteral("image.mode.bits16"))->trigger();
            s->addLayer();
            for (int x = 0; x < 100; ++x) s->doc().layer(1).pixels.fillRect({x, 0, 1, 60}, {static_cast<uint8_t>(2 * x), 90, static_cast<uint8_t>(x % 2 ? 200 : 20), 255});
            s->notifyPixels(QRect(0, 0, 100, 60));
            s->commit(QStringLiteral("Rayures"));
            s->combineSelection(img::Mask::rect(100, 60, {10, 10, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
            return c;
        };
        CanvasWidget* canvas = fresh();
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.command(QStringLiteral("view.snap"))->trigger();
        w.tools().move.autoSelect = false;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, from);
            for (int i = 1; i <= 4; ++i) {
                const QPointF p = QPointF(from) + QPointF(to - from) * i / 4;
                QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, to);
        };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const QImage start = s->render();
        const auto hole = [&](const QImage& i) { return i.pixelColor(15, 15).alpha() == 0 || i.pixelColor(15, 15) == QColor(Qt::white); };
        const auto moved = [&](int dx, int dy) { // le calque d'origine, le trou, et la pièce entière à sa place
            QImage out = start;
            for (int y = 10; y < 30; ++y)
                for (int x = 10; x < 30; ++x) out.setPixelColor(x, y, Qt::white);
            for (int y = 10; y < 30; ++y)
                for (int x = 10; x < 30; ++x)
                    if (out.rect().contains(x + dx, y + dy)) out.setPixelColor(x + dx, y + dy, start.pixelColor(x, y));
            return out;
        };
        w.setTool(Tool::Move);
        const int states = s->history().count();
        // Un premier déplacement, puis un deuxième : le fond recouvert revient, un seul état
        drag(at(20, 20), at(50, 25));
        QCOMPARE(s->render(), moved(30, 5));
        QVERIFY(hole(s->render()));
        QVERIFY(s->hasFloatingPixels());
        drag(at(50, 25), at(70, 30));
        QCOMPARE(s->render(), moved(50, 10));
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(label(), QStringLiteral("Déplacement"));
        // À moitié puis tout à fait hors du document : la pièce revient entière
        drag(at(70, 30), at(90, 30));
        QCOMPARE(s->render(), moved(70, 10));
        QCOMPARE(s->doc().selection().bounds().w, 20);
        canvas->setFocus();
        for (int i = 0; i < 3; ++i) QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
        QCOMPARE(s->render(), moved(100, 10));
        QVERIFY(!s->doc().hasSelection() && s->hasFloatingPixels());
        for (int i = 0; i < 8; ++i) QTest::keyClick(canvas, Qt::Key_Left, Qt::ShiftModifier);
        QCOMPARE(s->render(), moved(20, 10));
        QCOMPARE(s->doc().selection().bounds().w, 20);
        QCOMPARE(s->history().count(), states + 1);
        // Revenue à sa place : les pixels d'origine
        drag(at(40, 30), at(20, 20));
        QCOMPARE(s->render(), start);
        drag(at(20, 20), at(40, 30));
        QCOMPARE(s->render(), moved(20, 10));
        // Annuler la remet où elle a été coupée ; rétablir ne la fait plus flotter
        s->undo();
        QCOMPARE(s->render(), start);
        QCOMPARE(s->doc().selection().bounds().x, 10);
        s->redo();
        QCOMPARE(s->render(), moved(20, 10));
        QVERIFY(!s->hasFloatingPixels());
        s->undo();

        // Changer d'outil la pose : le déplacement suivant recoupe, dans un nouvel état
        drag(at(20, 20), at(60, 20));
        w.setTool(Tool::RectMarquee);
        QVERIFY(!s->hasFloatingPixels());
        w.setTool(Tool::Move);
        drag(at(60, 20), at(80, 20));
        QCOMPARE(s->history().count(), states + 2);
        QVERIFY(s->render() != moved(60, 0));
        QCOMPARE(s->render().pixelColor(55, 20), QColor(Qt::white)); // un trou où elle avait été posée
        s->undo();
        s->undo();
        QCOMPARE(s->render(), start);
        // Entrée, l'enregistrement, une peinture, une désélection la posent aussi
        const std::vector<std::function<void()>> drops{
            [&] { QTest::keyClick(canvas, Qt::Key_Return); }, [&] { s->markSaved(QStringLiteral("/tmp/essai.png")); },
            [&] {
                img::FillOptions fo;
                s->fill({255, 0, 0, 255}, fo, QStringLiteral("Remplir"));
            },
            [&] { s->deselect(); }};
        for (const auto& drop : drops) {
            const int from = s->history().index();
            drag(at(20, 20), at(60, 20));
            QVERIFY(s->hasFloatingPixels());
            drop();
            QVERIFY(!s->hasFloatingPixels());
            while (s->history().index() > from) s->undo();
            QCOMPARE(s->render(), start);
        }

        // Alt : la copie flotte à son tour, l'original reste ; un état de plus pour elle
        auto* panel = w.findChild<ActionsPanel*>();
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Pièce"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        const auto& steps = panel->sets()[0].actions[0].steps;
        const int from = s->history().count();
        drag(at(20, 20), at(40, 40), Qt::AltModifier);
        drag(at(40, 40), at(60, 40));
        const QImage copied = s->render();
        QCOMPARE(copied.copy(10, 10, 20, 20), start.copy(10, 10, 20, 20));
        QCOMPARE(copied.copy(50, 30, 20, 20), start.copy(10, 10, 20, 20));
        QCOMPARE(copied.copy(30, 30, 20, 20), start.copy(30, 30, 20, 20));
        QVERIFY(s->history().index() <= from);
        // L'action : une étape par pièce, du décalage total ; une pièce recoupée ouvre la sienne
        QCOMPARE(steps.size(), size_t(1));
        QCOMPARE(int(img::atn::op(steps[0].values)->kind), int(Kind::CopySelected));
        QCOMPARE(img::atn::op(steps[0].values)->v[0], 40.0);
        w.setTool(Tool::RectMarquee);
        w.setTool(Tool::Move);
        drag(at(60, 40), at(70, 20));
        QTest::keyClick(canvas, Qt::Key_Right);
        QTest::keyClick(canvas, Qt::Key_Right);
        QCOMPARE(steps.size(), size_t(2));
        QCOMPARE(img::atn::op(steps[1].values)->v[3], 12.0);
        QCOMPARE(img::atn::op(steps[1].values)->v[4], -20.0);
        w.setTool(Tool::RectMarquee);
        w.setTool(Tool::Move);
        QTest::keyClick(canvas, Qt::Key_Right);
        QCOMPARE(steps.size(), size_t(3));
        panel->stop();
        const QImage expected = s->render();
        CanvasWidget* other = fresh();
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(other->session()->render(), expected);
        QCOMPARE(other->session()->doc().selection().bounds(), s->doc().selection().bounds());
        for (CanvasWidget* c : {canvas, other}) c->session()->setUnsaved(false);
    }

    // Calque par Copier sur une forme avec une sélection : la forme entière, encore modifiable (PhotoCraft #27743)
    void shapeLayerViaCopy()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(64, 64, true)->session();
        img::Document& d = s->doc();
        const int shape = s->newShapeLayer(img::rectShape(10, 10, 40, 40), {255, 0, 0, 255}, QStringLiteral("Carré"));
        s->commit(QStringLiteral("Forme"));
        const std::string name = d.layer(shape).name;
        const img::Mask selection = img::Mask::rect(64, 64, {15, 15, 10, 10});
        s->combineSelection(selection, img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        const auto labels = [&](Tool tool) {
            w.setTool(tool);
            QStringList out;
            for (const auto& it : w.canvasContextItems({20, 20}))
                if (it.id.startsWith(QStringLiteral("layer.new.layerVia"))) out << (it.label.isEmpty() ? w.command(it.id)->text() : it.label);
            return out;
        };
        const QStringList plain{QStringLiteral("Calque par Copier"), QStringLiteral("Calque par Couper")};
        const QStringList named{QStringLiteral("Calque de forme par Copier"), QStringLiteral("Calque de forme par Couper")};
        for (Tool t : {Tool::RectMarquee, Tool::EllipseMarquee, Tool::SingleRowMarquee, Tool::SingleColumnMarquee}) QCOMPARE(labels(t), named);
        QCOMPARE(labels(Tool::Lasso), plain);
        d.layer(shape).locks = img::LockPosition;
        const int before = s->history().index();
        w.command(QStringLiteral("layer.new.layerViaCopy"))->trigger();
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(QString::fromStdString(s->history().label(before + 1)), named[0]);
        QCOMPARE(d.active(), shape + 1);
        QVERIFY(d.activeLayer()->shape && d.activeLayer()->name == name + " copie" && !d.activeLayer()->locks);
        QVERIFY(d.activeLayer()->bounds() == d.layer(shape).bounds());
        QVERIFY(d.hasSelection() && d.selection().bounds() == selection.bounds());
        // Plusieurs calques choisis : les pixels du calque actif, et les noms ordinaires
        s->setLayerSelection({shape, shape + 1}, shape + 1);
        QCOMPARE(labels(Tool::RectMarquee), plain);
        s->setLayerSelection({shape}, shape);
        // L'étape d'une action qui nomme les pixels sélectionnés les prend aussi à la forme
        QVERIFY(w.findChild<ActionsPanel*>()->playSteps({img::ActionStep{.command = "layer.new.layerViaCopy", .values = {img::atn::kSelectedPixels}}}));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), plain[0]);
        QVERIFY(!d.activeLayer()->shape && !d.hasSelection());
        QCOMPARE(d.activeLayer()->pixels.pixel(20 - d.activeLayer()->x, 20 - d.activeLayer()->y), (img::Rgba8{255, 0, 0, 255}));
        QCOMPARE(d.activeLayer()->pixels.pixel(30 - d.activeLayer()->x, 30 - d.activeLayer()->y).a, 0);
        // Le nom, l'opacité, le mode et la couleur que l'étape donne au calque, par Copier comme par Couper
        for (const bool cut : {false, true}) {
            s->setActiveLayer(0);
            s->combineSelection(selection, img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
            const int steps = s->history().index();
            const std::string look = img::atn::value(img::atn::Op{.kind = img::atn::Op::Kind::NewLayer, .v = {double(img::BlendMode::Multiply), 40, 0, 0, 3}, .text = "Extrait"});
            QVERIFY(w.findChild<ActionsPanel*>()->playSteps({img::ActionStep{.command = cut ? "layer.new.layerViaCut" : "layer.new.layerViaCopy", .values = {img::atn::kSelectedPixels, look}}}));
            QCOMPARE(s->history().index(), steps + 1);
            const img::Layer& l = *d.activeLayer();
            QCOMPARE(l.name, std::string("Extrait"));
            QVERIFY(l.opacity == 102 && l.blend == img::BlendMode::Multiply && l.color == 3 && !d.hasSelection());
            QCOMPARE(l.pixels.pixel(20 - l.x, 20 - l.y), (img::Rgba8{255, 255, 255, 255}));
            s->undo();
        }
    }

    void moveSelectionOutline()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        w.command(QStringLiteral("view.snap"))->trigger();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint a, QPoint b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, a);
            for (int i = 1; i <= 6; ++i) {
                const QPointF p = QPointF(a) + QPointF(b - a) * i / 6;
                QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, b);
        };
        w.setTool(Tool::RectMarquee);
        drag(at(10, 10), at(30, 30));
        QVERIFY(d.selection().at(20, 20) > 0);
        // Glisser à l'intérieur : seul le contour bouge, les pixels restent
        const img::Rgba8 before = d.layer(0).pixelAt(20, 20);
        drag(at(20, 20), at(50, 20));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Déplacer la sélection"));
        QCOMPARE(int(d.selection().at(15, 20)), 0);
        QCOMPARE(int(d.selection().at(45, 20)), 255);
        QCOMPARE(d.layer(0).pixelAt(20, 20), before);
        // Flèches : un pixel
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Down);
        QCOMPARE(int(d.selection().at(45, 10)), 0);
        QCOMPARE(int(d.selection().at(45, 30)), 255);
        // Maj (ajouter) à l'intérieur : une nouvelle forme, pas de déplacement
        drag(at(45, 20), at(60, 50), Qt::ShiftModifier);
        QCOMPARE(int(d.selection().at(45, 15)), 255);
        QCOMPARE(int(d.selection().at(58, 48)), 255);
        // Dehors : une nouvelle sélection
        drag(at(80, 5), at(90, 15));
        QCOMPARE(int(d.selection().at(45, 20)), 0);
        QCOMPARE(int(d.selection().at(85, 10)), 255);
        s->undo();
        s->undo();
        s->undo();
        QCOMPARE(int(d.selection().at(45, 20)), 255);
        QCOMPARE(int(d.selection().at(45, 10)), 255);
        // Barre d'espace pendant le tracé : le rectangle se déplace
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(5, 40));
        const auto moveTo = [&](QPoint p) {
            QMouseEvent move(QEvent::MouseMove, QPointF(p), canvas->mapToGlobal(QPointF(p)), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(canvas, &move);
        };
        moveTo(at(10, 45));
        moveTo(at(15, 50));
        QTest::keyPress(canvas, Qt::Key_Space);
        moveTo(at(40, 50));
        QTest::keyRelease(canvas, Qt::Key_Space);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(40, 50));
        QCOMPARE(int(d.selection().at(7, 45)), 0);
        QCOMPARE(int(d.selection().at(35, 45)), 255);
        // Lasso : Alt au relâchement passe au lasso polygonal ; relâcher Alt ferme la sélection
        s->deselect();
        w.setTool(Tool::Lasso);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(10, 10));
        moveTo(at(30, 10));
        moveTo(at(50, 10));
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::AltModifier, at(50, 10));
        QVERIFY(!d.hasSelection());
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(50, 50));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(10, 50));
        QVERIFY(!d.hasSelection());
        QTest::keyRelease(canvas, Qt::Key_Alt);
        QCOMPARE(int(d.selection().at(30, 30)), 255);
        QCOMPARE(int(d.selection().at(70, 30)), 0);
    }

    void newLayerDialogAndColors()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        s->addLayer(); // Calque 1, le calque à écrêter
        const auto whenDialog = [](const QString& title, std::function<void(QDialog*)> act) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, [timer, title, act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg || dlg->windowTitle() != title) return;
                timer->stop();
                timer->deleteLater();
                act(dlg);
            });
            timer->start(10);
        };
        // Calque › Nouveau › Calque… : nom proposé, écrêtage, couleur, mode Incrustation, gris neutre ; un seul état
        QString proposed, neutralText;
        bool neutralEnabledNormal = true;
        const int states = s->history().count();
        whenDialog(QStringLiteral("Nouveau calque"), [&](QDialog* dlg) {
            proposed = dlg->findChild<QLineEdit*>(QStringLiteral("layerName"))->text();
            auto* neutral = dlg->findChild<QCheckBox*>(QStringLiteral("fillNeutral"));
            neutralEnabledNormal = neutral->isEnabled(); // mode Normal : pas de couleur neutre
            dlg->findChild<QCheckBox*>(QStringLiteral("clipPrevious"))->setChecked(true);
            dlg->findChild<QComboBox*>(QStringLiteral("layerColor"))->setCurrentIndex(6); // Bleu
            selectBlendMode(dlg->findChild<QComboBox*>(QStringLiteral("layerMode")), img::BlendMode::Overlay);
            dlg->findChild<QSpinBox*>(QStringLiteral("layerOpacity"))->setValue(60);
            neutral->setChecked(true);
            neutralText = neutral->text();
            dlg->accept();
        });
        w.command(QStringLiteral("layer.new.layer"))->trigger();
        QCOMPARE(proposed, QStringLiteral("Calque 2"));
        QVERIFY(!neutralEnabledNormal);
        QVERIFY(neutralText.contains(QStringLiteral("gris à 50 %")));
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Nouveau calque"));
        const img::Layer& l = d.layer(d.active());
        QCOMPARE(QString::fromStdString(l.name), QStringLiteral("Calque 2"));
        QVERIFY(l.clipped);
        QCOMPARE(int(l.color), 6);
        QCOMPARE(l.blend, img::BlendMode::Overlay);
        QCOMPARE(int(l.opacity), 153);
        QCOMPARE(l.pixelAt(20, 15), (img::Rgba8{128, 128, 128, 255}));
        // Le prochain calque ordinaire prend le numéro suivant
        s->addLayer();
        QCOMPARE(QString::fromStdString(d.layer(d.active()).name), QStringLiteral("Calque 3"));
        // Couleur des calques sélectionnés (clic droit sur l'œil) : « Propriétés du calque »
        s->toggleLayerSelected(1);
        s->setLayerColor(2);
        QCOMPARE(int(d.layer(1).color), 2);
        QCOMPARE(int(d.layer(d.active()).color), 2);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Propriétés du calque"));
        s->undo();
        QCOMPARE(int(d.layer(1).color), 0);
        // Image › Ton automatique : un état « Ton automatique »
        {
            const int at = s->history().index();
            s->setActiveLayer(0);
            w.command(QStringLiteral("image.autoTone"))->trigger();
            w.command(QStringLiteral("image.autoContrast"))->trigger();
            w.command(QStringLiteral("image.autoColor"))->trigger();
            QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Couleur automatique"));
            QCOMPARE(QString::fromStdString(s->history().label(at + 1)), QStringLiteral("Ton automatique"));
            s->jumpTo(at);
        }
        // Sélection › Tous les calques : tous sauf l'arrière-plan
        w.command(QStringLiteral("select.allLayers"))->trigger();
        QVERIFY(!d.isSelected(0));
        for (int i = 1; i < d.layerCount(); ++i) QVERIFY(d.isSelected(i));
        // Calque › Lier les calques : les calques liés se déplacent ensemble, Délier les sépare
        {
            QAction* link = w.command(QStringLiteral("layer.linkLayers"));
            s->selectAllLayers();
            const int top = d.layerCount() - 1;
            const int x0 = d.layer(top).x, y0 = d.layer(1).y;
            QTRY_VERIFY(link->isEnabled());
            link->trigger();
            QVERIFY(d.layer(1).link != 0 && d.layer(1).link == d.layer(top).link);
            QTRY_COMPARE(link->text(), QStringLiteral("Délier les calques"));
            s->setActiveLayer(top);
            s->moveActiveLayerBy(3, 2);
            s->commit(QStringLiteral("Déplacement"));
            QCOMPARE(d.layer(top).x, x0 + 3);
            QCOMPARE(d.layer(1).y, y0 + 2); // le calque lié suit
            s->setActiveLayer(top);
            w.command(QStringLiteral("layer.selectLinkedLayers"))->trigger();
            QVERIFY(d.isSelected(1));
            link->trigger();
            QCOMPARE(d.layer(1).link, 0u);
            s->undo();
            s->undo();
            s->undo();
            s->selectAllLayers();
        }
        // Calque › Disposition › Inverser : les calques sélectionnés échangent leurs places
        {
            s->selectAllLayers();
            const int top = d.layerCount() - 1;
            const std::string topName = d.layer(top).name, lowName = d.layer(1).name;
            QTRY_VERIFY(w.command(QStringLiteral("layer.arrange.reverse"))->isEnabled());
            w.command(QStringLiteral("layer.arrange.reverse"))->trigger();
            QCOMPARE(d.layer(1).name, topName);
            QCOMPARE(d.layer(top).name, lowName);
            QVERIFY(d.layer(0).background);
            s->undo();
            s->selectAllLayers();
        }
        // Calque › Supprimer › Calques masqués (après confirmation)
        {
            const int n = d.layerCount(), at = s->history().index();
            s->addLayer();
            s->setLayerVisible(d.active(), false);
            QTRY_VERIFY(w.command(QStringLiteral("layer.delete.hiddenLayers"))->isEnabled());
            QTimer::singleShot(50, &w, [] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->button(QMessageBox::Yes)->click();
            });
            w.command(QStringLiteral("layer.delete.hiddenLayers"))->trigger();
            QCOMPARE(d.layerCount(), n);
            QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Supprimer les calques masqués"));
            s->jumpTo(at);
            QCOMPARE(d.layerCount(), n);
            s->selectAllLayers();
        }
        // Calque › Masquer les calques, puis Afficher les calques
        {
            QAction* hide = w.command(QStringLiteral("layer.hideLayers"));
            hide->trigger();
            for (int i = 1; i < d.layerCount(); ++i) QVERIFY(!d.layer(i).visible);
            QVERIFY(d.layer(0).visible);
            QTRY_COMPARE(hide->text(), QStringLiteral("Afficher les calques"));
            // Montrer ou masquer, un calque ou plusieurs : la même étape (PhotoCraft #30570)
            const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
            QCOMPARE(label(), QStringLiteral("Visibilité du calque"));
            hide->trigger();
            for (int i = 1; i < d.layerCount(); ++i) QVERIFY(d.layer(i).visible);
            QCOMPARE(label(), QStringLiteral("Visibilité du calque"));
            for (const bool on : {false, true}) {
                s->setLayerVisible(0, on);
                QCOMPARE(label(), QStringLiteral("Visibilité du calque"));
            }
            s->undo();
            s->undo();
            s->undo();
            s->undo();
        }
        // Calque › Fusionner les calques visibles : un état, un calque de moins par calque visible
        s->setActiveLayer(d.layerCount() - 1);
        s->setLayerVisible(1, false);
        const int count = d.layerCount();
        w.command(QStringLiteral("layer.mergeVisible"))->trigger();
        QCOMPARE(d.layerCount(), 2); // l'arrière-plan fusionné et le calque masqué
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Fusionner les calques visibles"));
        s->undo();
        QCOMPARE(d.layerCount(), count);
        s->undo(); // la visibilité
        {
            // Un seul calque visible : une étape, et rien ne change (PhotoCraft #30583)
            const int start = s->history().index();
            const std::vector<img::Layer> was = d.layers();
            for (int i = 0; i + 1 < d.layerCount(); ++i) s->setLayerVisible(i, false);
            const int steps = s->history().index();
            QVERIFY(w.command(QStringLiteral("layer.mergeVisible"))->isEnabled());
            w.command(QStringLiteral("layer.mergeVisible"))->trigger();
            QCOMPARE(s->history().index(), steps + 1);
            QCOMPARE(QString::fromStdString(s->history().label(steps + 1)), QStringLiteral("Fusionner les calques visibles"));
            QCOMPARE(d.layerCount(), count);
            QCOMPARE(d.layer(count - 1).name, was.back().name);
            while (s->history().index() > start) s->undo();
        }
        // Nouveau groupe : la couleur choisie, sans état de plus
        const int before = s->history().index();
        whenDialog(QStringLiteral("Nouveau groupe"), [&](QDialog* dlg) {
            dlg->findChild<QComboBox*>(QStringLiteral("layerColor"))->setCurrentIndex(4);
            dlg->accept();
        });
        w.command(QStringLiteral("layer.new.group"))->trigger();
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(s->history().count(), before + 2);
        QVERIFY(d.layer(d.active()).group);
        QCOMPARE(int(d.layer(d.active()).color), 4);
        s->undo();
        s->redo();
        QCOMPARE(int(d.layer(d.active()).color), 4);
    }

    // Unités et règles : Largeur et Gouttière ont chacune leur unité, la valeur reste en points (PhotoCraft #26005) ; deux
    // colonnes et boutons de Taille Point/Pica (PhotoCraft #26003)
    void columnSizeUnits()
    {
        const auto initial = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(initial); });
        Preferences start = initial;
        start.columnWidth = 180;
        start.columnGutter = 11.99927;
        start.columnWidthUnit = start.columnGutterUnit = 4;
        start.traditionalPoints = false;
        start.save();
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto edit = [&](const std::function<void(QDialog*)>& change) {
            QTimer::singleShot(40, &w, [change] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
                change(d);
            });
            w.command(QStringLiteral("edit.preferences.unitsAndRulers"))->trigger();
        };
        const auto find = [](QDialog* d) {
            struct Page {
                QDoubleSpinBox *width, *gap, *print;
                QComboBox *widthUnit, *gapUnit;
                QRadioButton *postScript, *traditional;
            };
            return Page{d->findChild<QDoubleSpinBox*>("columnWidth"), d->findChild<QDoubleSpinBox*>("columnGutter"), d->findChild<QDoubleSpinBox*>("printResolution"),
                        d->findChild<QComboBox*>("columnWidthUnit"), d->findChild<QComboBox*>("columnGutterUnit"),
                        d->findChild<QRadioButton*>("pointSizePostScript"), d->findChild<QRadioButton*>("pointSizeTraditional")};
        };
        edit([&](QDialog* d) {
            const auto p = find(d);
            QVERIFY(p.width && p.gap && p.print && p.widthUnit && p.gapUnit && p.postScript && p.traditional);
            // Unités et Taille des colonnes à gauche, Résolutions et Taille Point/Pica à droite
            const auto box = [d](QWidget* of) {
                while (!qobject_cast<QGroupBox*>(of)) of = of->parentWidget();
                return QRect(of->mapTo(d, QPoint()), of->size());
            };
            const QRect units = box(d->findChild<QComboBox*>("typeUnit")), columns = box(p.width), resolutions = box(p.print), points = box(p.postScript);
            QVERIFY(units.bottom() < columns.top() && resolutions.bottom() < points.top());
            QVERIFY(units.right() < resolutions.left() && columns.right() < points.left());
            QCOMPARE(units.top(), resolutions.top());
            QVERIFY(p.postScript->isChecked() && !p.traditional->isChecked());
            QCOMPARE(p.width->text(), QStringLiteral("180")); // sans zéros de fin
            QCOMPARE(p.widthUnit->count(), 5);
            // Chaque champ change seul, le nombre arrondi à son unité
            p.widthUnit->setCurrentIndex(1);
            QCOMPARE(p.width->value(), 6.35);
            QCOMPARE(p.gapUnit->currentIndex(), 3);
            p.gapUnit->setCurrentIndex(1);
            QCOMPARE(p.gap->value(), 0.42);
            d->accept();
        });
        QCOMPARE(Preferences::load().columnWidthUnit, 2);
        QCOMPARE(Preferences::load().columnGutterUnit, 2);
        QVERIFY(std::abs(Preferences::load().columnWidth - 180) < 1e-9);
        QVERIFY(std::abs(Preferences::load().columnGutter - 11.906) < 0.001); // 0,42 cm, pas les 11,99927 points de départ
        edit([&](QDialog* d) {
            const auto p = find(d);
            QCOMPARE(p.width->value(), 6.35);
            p.widthUnit->setCurrentIndex(3);
            p.width->setValue(100);
            p.widthUnit->setCurrentIndex(0);
            QCOMPARE(p.width->value(), 1.389);
            // Chaque unité a ses propres bornes : 600 points dépassent 8 pouces, et 8 pouces 20 cm
            p.widthUnit->setCurrentIndex(3);
            p.width->setValue(600);
            for (const auto& [unit, high] : {std::pair{3, 600.}, {0, 8.}, {1, 20.}, {2, 200.}, {4, 47.24}}) {
                p.widthUnit->setCurrentIndex(unit);
                QCOMPARE(p.width->value(), high);
            }
            for (const auto& [unit, high] : {std::pair{4, 50.}, {2, 200.}, {1, 20.}, {0, 8.}}) {
                p.widthUnit->setCurrentIndex(unit);
                QCOMPARE(p.width->maximum(), high);
            }
            // 8 pouces à 72,27 points par pouce ne tiennent plus dans 8 pouces à 72
            p.traditional->setChecked(true);
            p.width->setValue(8);
            p.postScript->setChecked(true);
            QCOMPARE(p.width->value(), 8.);
            d->accept();
        });
        QVERIFY(std::abs(Preferences::load().columnWidth - 576) < 0.001);
        // La taille du point change les mesures en points et en picas, pas celles en pouces
        QCOMPARE(Preferences::unitPixels(4, 100, 144), 2.);
        edit([&](QDialog* d) {
            find(d).traditional->setChecked(true);
            d->reject();
        });
        QCOMPARE(Preferences::pointsPerInch(), 72.);
        edit([&](QDialog* d) {
            find(d).traditional->setChecked(true);
            d->accept();
        });
        QCOMPARE(Preferences::pointsPerInch(), 72.27);
        QCOMPARE(Preferences::unitPixels(4, 100, 72.27), 1.);
        QCOMPARE(Preferences::unitPixels(5, 100, 72.27), 12.);
        QCOMPARE(Preferences::unitPixels(1, 100, 144), 144.);
        QCOMPARE(pixelsToUnit(72.27, 4, 72.27), 72.27);
    }

    void documentResolutionPreferences()
    {
        const auto initial = Preferences::load();
        const auto restore = qScopeGuard([&] {
            restorePreferences(initial);
            QSettings().remove(QStringLiteral("new"));
            QApplication::clipboard()->clear();
        });
        QSettings().remove(QStringLiteral("new"));
        QSettings().setValue(QStringLiteral("prefs/printResolution"), -5);
        QSettings().setValue(QStringLiteral("prefs/screenResolution"), 11000);
        QCOMPARE(Preferences::load().printResolution, 300.);
        QCOMPARE(Preferences::load().screenResolution, 72.);
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(2400, 1800, false);
        auto* session = canvas->session();
        const auto edit = [&](bool accept) {
            QTimer::singleShot(40, &w, [accept] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
                auto* print = d->findChild<QDoubleSpinBox*>("printResolution");
                auto* screen = d->findChild<QDoubleSpinBox*>("screenResolution");
                QVERIFY(print && print->isVisible() && screen && screen->isVisible());
                QCOMPARE(print->minimum(), 1.);
                QCOMPARE(screen->maximum(), 10000.);
                auto* width = d->findChild<QDoubleSpinBox*>("columnWidth");
                auto* gap = d->findChild<QDoubleSpinBox*>("columnGutter");
                QVERIFY(width && gap && width->minimum() > 0 && gap->minimum() == 0);
                width->setValue(155.5);
                gap->setValue(0);
                print->setValue(200);
                screen->setValue(96.75);
                if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
                    d->grab().save(dir + QStringLiteral("/preferences-resolutions.png"));
                if (accept) d->accept();
            });
            w.command(QStringLiteral("edit.preferences.unitsAndRulers"))->trigger();
        };
        edit(false);
        QCOMPARE(Preferences::load().columnWidth, initial.columnWidth);
        QCOMPARE(Preferences::load().screenResolution, 72.);
        edit(true);
        QCOMPARE(Preferences::load().columnWidth, 155.5);
        QCOMPARE(Preferences::load().columnGutter, 0.);
        QCOMPARE(Preferences::load().printResolution, 200.);
        QCOMPARE(Preferences::load().screenResolution, 96.75);
        session->doc().resolution = 144.5;
        const int before = session->history().count();
        const auto center = QRectF(canvas->rect()).center();
        canvas->zoomTo(1., center); // image défilable aux deux zooms, sans recentrage automatique
        const auto at = canvas->toDoc(center);
        w.command(QStringLiteral("view.printSize"))->trigger();
        QCOMPARE(canvas->zoom(), 96. / 144.5);
        QVERIFY(QLineF(at, canvas->toDoc(center)).length() < 1e-6);
        w.command(QStringLiteral("view.actualSize"))->trigger();
        const auto* screen = canvas->screen();
        if (screen && screen->physicalSize().width() > 0) {
            const double dots = screen->geometry().width() * screen->devicePixelRatio();
            const auto ppi = std::floor(dots * 25.4 / screen->physicalSize().width());
            QCOMPARE(canvas->zoom(), ppi / canvas->devicePixelRatioF() / 144.5);
        }
        QCOMPARE(session->history().count(), before);
        QImage clip(60, 40, QImage::Format_RGB32);
        clip.fill(Qt::white);
        QApplication::clipboard()->setImage(clip);
        QTimer::singleShot(40, &w, [] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
            auto* tabs = d->findChild<QTabBar*>("newDocCategories");
            auto* list = d->findChild<QListWidget*>("newDocPresets");
            auto* width = d->findChild<QDoubleSpinBox*>("newDocWidth");
            auto* height = d->findChild<QDoubleSpinBox*>("newDocHeight");
            auto* unit = d->findChild<QComboBox*>("newDocUnit");
            auto* res = d->findChild<QDoubleSpinBox*>("newDocResolution");
            QCOMPARE(width->value(), 60.);
            QCOMPARE(res->value(), 96.75);
            tabs->setCurrentIndex(5);
            list->setCurrentRow(0);
            QCOMPARE(width->value(), 1366.);
            QCOMPARE(res->value(), 96.75);
            tabs->setCurrentIndex(4);
            list->setCurrentRow(0);
            QCOMPARE(width->value(), 1000.);
            QCOMPARE(res->value(), 200.);
            list->setCurrentRow(3);
            QCOMPARE(unit->currentIndex(), 1);
            QCOMPARE(width->value(), 4.);
            QCOMPARE(height->value(), 6.);
            unit->setCurrentIndex(0);
            QCOMPARE(width->value(), 800.);
            QCOMPARE(height->value(), 1200.);
            d->findChild<QPushButton*>("newDocCreate")->click();
        });
        w.command(QStringLiteral("file.new"))->trigger();
        QVERIFY(w.currentCanvas() != canvas);
        const auto& d = w.currentCanvas()->session()->doc();
        QCOMPARE(d.width(), 800);
        QCOMPARE(d.height(), 1200);
        QCOMPARE(d.resolution, 200.);
    }

    void legacyNewDocument()
    {
        const auto clean = qScopeGuard([] {
            QSettings().remove(QStringLiteral("new"));
            for (const char* k : {"legacyNewDocument", "printResolution", "printResolutionPerCm", "rulerUnit"}) QSettings().remove(QStringLiteral("prefs/") + QLatin1String(k));
        });
        QSettings().remove(QStringLiteral("new"));
        QSettings().setValue(QStringLiteral("prefs/legacyNewDocument"), true);
        QSettings().setValue(QStringLiteral("prefs/printResolution"), 100); // 254 ppp
        QSettings().setValue(QStringLiteral("prefs/printResolutionPerCm"), true);
        QApplication::clipboard()->clear();
        bool met = false;
        const auto inDialog = [&](MainWindow& w, const std::function<void(QDialog*)>& body) {
            met = false;
            QTimer::singleShot(40, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
                QCOMPARE(d->objectName(), QStringLiteral("legacyNewDialog"));
                body(d);
                met = true;
            });
            w.command(QStringLiteral("file.new"))->trigger();
        };
        MainWindow w;
        inDialog(w, [](QDialog* d) {
            const auto number = [&](const char* n) { return d->findChild<QDoubleSpinBox*>(QLatin1String(n)); };
            const auto list = [&](const char* n) { return d->findChild<QComboBox*>(QLatin1String(n)); };
            auto* type = list("legacyNewType");
            auto* size = list("legacyNewSize");
            // 16 × 12 cm à la résolution d'impression, montrée par centimètre
            QCOMPARE(type->currentText(), QStringLiteral("Taille par défaut d'Imagine"));
            QCOMPARE(number("legacyNewWidth")->value(), 16.);
            QCOMPARE(number("legacyNewHeight")->value(), 12.);
            QCOMPARE(number("legacyNewResolution")->value(), 100.);
            QCOMPARE(list("legacyNewResolutionUnit")->currentIndex(), 1);
            QVERIFY(!size->isEnabled());
            type->setCurrentIndex(type->findText(QStringLiteral("Papier international")));
            QCOMPARE(size->currentText(), QStringLiteral("A4"));
            list("legacyNewWidthUnit")->setCurrentIndex(3);
            QCOMPARE(number("legacyNewWidth")->value(), 210.);
            QCOMPARE(size->currentText(), QStringLiteral("A4")); // une unité ne change pas le document
            list("legacyNewHeightUnit")->setCurrentIndex(0);
            QCOMPARE(number("legacyNewHeight")->value(), 2970.);
            // La largeur garde sa longueur, la hauteur ses pixels ; le type devient Personnalisé
            number("legacyNewResolution")->setValue(50);
            QCOMPARE(number("legacyNewWidth")->value(), 210.);
            QCOMPARE(number("legacyNewHeight")->value(), 2970.);
            list("legacyNewWidthUnit")->setCurrentIndex(0);
            QCOMPARE(number("legacyNewWidth")->value(), 1050.);
            QCOMPARE(type->currentText(), QStringLiteral("Personnalisé"));
            QCOMPARE(size->currentIndex(), -1);
            // Une icône est un plan de travail à pixels carrés ; changer sa taille le garde
            type->setCurrentIndex(type->findText(QStringLiteral("Iconographie")));
            QCOMPARE(size->count(), 14);
            size->setCurrentIndex(10);
            QCOMPARE(number("legacyNewWidth")->value(), 16.);
            QVERIFY(list("legacyNewAspect")->isHidden());
            number("legacyNewHeight")->setValue(24);
            QCOMPARE(type->currentText(), QStringLiteral("Plan de travail"));
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) d->grab().save(dir + QStringLiteral("/nouveau-ancien.png"));
            d->findChild<QLineEdit*>(QStringLiteral("legacyNewName"))->setText(QStringLiteral("Icône"));
            d->findChild<QPushButton*>(QStringLiteral("legacyNewOk"))->click();
        });
        QVERIFY(met);
        const Session* s = w.currentSession();
        QVERIFY(s);
        QCOMPARE(QSize(s->doc().width(), s->doc().height()), QSize(16, 24));
        QCOMPARE(s->title(), QStringLiteral("Icône"));
        QVERIFY(std::ranges::any_of(std::views::iota(0, s->doc().layerCount()), [&](int i) { return s->doc().layer(i).artboard.has_value(); }));
        // La fois suivante reprend ce document
        inDialog(w, [](QDialog* d) {
            QCOMPARE(d->findChild<QComboBox*>(QStringLiteral("legacyNewType"))->currentText(), QStringLiteral("Plan de travail"));
            QCOMPARE(d->findChild<QDoubleSpinBox*>(QStringLiteral("legacyNewHeight"))->value(), 24.);
        });
        QVERIFY(met);
    }

    void newDocumentFormats()
    {
        QSettings().remove(QStringLiteral("new"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("new")); });
        QTimer::singleShot(40, [] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
            auto* tabs = d->findChild<QTabBar*>("newDocCategories");
            auto* list = d->findChild<QListWidget*>("newDocPresets");
            auto* width = d->findChild<QDoubleSpinBox*>("newDocWidth");
            auto* height = d->findChild<QDoubleSpinBox*>("newDocHeight");
            auto* res = d->findChild<QDoubleSpinBox*>("newDocResolution");
            auto* unit = d->findChild<QComboBox*>("newDocUnit");
            QCOMPARE(tabs->currentIndex(), 0);
            QCOMPARE(list->count(), 1); // la seule taille par défaut (PhotoCraft #14038)
            QCOMPARE(width->value(), 1920.);
            QCOMPARE(height->value(), 1080.);
            QCOMPARE(res->value(), 72.);
            const int counts[] = {9, 14, 6, 5, 5, 5};
            for (int tab = 2; tab < 8; ++tab) {
                tabs->setCurrentIndex(tab);
                QCOMPARE(list->count(), counts[tab - 2]);
            }
            tabs->setCurrentIndex(6);
            list->setCurrentRow(1);
            QVERIFY(list->currentItem()->text().startsWith("iPhone 16 Pro Max"));
            QCOMPARE(width->value(), 1320.);
            QCOMPARE(height->value(), 2868.);
            tabs->setCurrentIndex(4);
            list->setCurrentRow(0);
            QCOMPARE(width->value(), 1000.);
            QCOMPARE(height->value(), 1000.);
            QCOMPARE(res->value(), 300.);
            QCOMPARE(unit->currentIndex(), 0);
            tabs->setCurrentIndex(2);
            list->setCurrentRow(2);
            QCOMPARE(unit->currentIndex(), 1);
            QCOMPARE(width->value(), 6.);
            QCOMPARE(height->value(), 4.);
            unit->setCurrentIndex(3);
            tabs->setCurrentIndex(3);
            list->setCurrentRow(13);
            QCOMPARE(width->value(), 110.);
            QCOMPARE(height->value(), 220.);
            list->setCurrentRow(3);
            QCOMPARE(width->value(), 210.);
            QCOMPARE(height->value(), 297.);
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
                d->grab().save(dir + QStringLiteral("/nouveau-impression.png"));
            for (int ppi : {72, 254, 150, 600, 300}) {
                res->setValue(ppi);
                QCOMPARE(width->value(), 210.);
                QCOMPARE(height->value(), 297.);
            }
            unit->setCurrentIndex(0);
            QCOMPARE(width->value(), 2480.);
            QCOMPARE(height->value(), 3508.);
            unit->setCurrentIndex(3);
            d->findChild<QToolButton*>("newDocLandscape")->click();
            res->setValue(254.);
            QCOMPARE(width->value(), 297.);
            QCOMPARE(height->value(), 210.);
            d->findChild<QPushButton*>("newDocCreate")->click();
        });
        auto spec = askNewDocument(nullptr, "A4", Qt::white, std::nullopt);
        QVERIFY(spec);
        QCOMPARE(spec->width, 2970);
        QCOMPARE(spec->height, 2100);
        QCOMPARE(spec->resolution, 254.);
    }

    void newDocumentArtboards()
    {
        QSettings settings;
        const QString custom = QStringLiteral("view/pixelAspects");
        const auto previous = settings.value(custom);
        const auto clean = qScopeGuard([&] {
            settings.remove(QStringLiteral("new"));
            if (previous.isValid()) settings.setValue(custom, previous);
            else settings.remove(custom);
        });
        QApplication::clipboard()->clear();
        settings.remove(QStringLiteral("new"));
        settings.setValue(custom, QVariantMap{{"Cinéma", 1.7}});
        MainWindow w;
        w.resize(1350, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.tools().background = QColor(72, 120, 132);
        const auto create = [&](int pass) {
            QTimer::singleShot(40, &w, [&, pass] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
                auto* tabs = d->findChild<QTabBar*>("newDocCategories");
                auto* list = d->findChild<QListWidget*>("newDocPresets");
                auto* board = d->findChild<QCheckBox*>("newDocArtboards");
                auto* aspect = d->findChild<QComboBox*>("newDocAspect");
                QVERIFY(tabs && list && board && aspect);
                d->findChild<QToolButton*>("newDocAdvanced")->click();
                QVERIFY(board->isEnabled() && aspect->isEnabled());
                auto* bg = d->findChild<QComboBox*>("newDocBackground");
                if (!pass) {
                    QVERIFY(!board->isChecked());
                    QCOMPARE(aspect->currentIndex(), 0);
                    tabs->setCurrentIndex(5);
                    list->setCurrentRow(0);
                    QVERIFY(board->isChecked());
                    tabs->setCurrentIndex(2);
                    list->setCurrentRow(0);
                    QVERIFY(!board->isChecked());
                    board->click();
                    tabs->setCurrentIndex(6);
                    list->setCurrentRow(0);
                    tabs->setCurrentIndex(7);
                    list->setCurrentRow(0);
                    QVERIFY(board->isChecked()); // le choix manuel reste
                    aspect->setCurrentIndex(aspect->findText(QStringLiteral("Cinéma")));
                    QVERIFY(aspect->currentIndex() > 0);
                    bg->setCurrentIndex(2);
                } else if (pass == 1) {
                    QVERIFY(board->isChecked());
                    QCOMPARE(aspect->currentText(), QStringLiteral("Cinéma"));
                    list->setCurrentRow(0); // Les récents ne gardent ni le format des pixels, ni le plan.
                    QVERIFY(!board->isChecked());
                    QCOMPARE(aspect->currentIndex(), 0);
                    board->click();
                    aspect->setCurrentIndex(aspect->findData(QStringLiteral("view.pixelAspectRatio.anamorphic2To1")));
                    bg->setCurrentIndex(3);
                } else {
                    QCOMPARE(aspect->currentData().toString(), QStringLiteral("view.pixelAspectRatio.anamorphic2To1"));
                    aspect->setCurrentIndex(0);
                    bg->setCurrentIndex(1);
                }
                d->findChild<QDoubleSpinBox*>("newDocWidth")->setValue(pass == 1 ? 1200 : 120);
                d->findChild<QDoubleSpinBox*>("newDocHeight")->setValue(80);
                if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty() && !pass)
                    d->grab().save(dir + QStringLiteral("/nouveau-plan.png"));
                d->findChild<QPushButton*>("newDocCreate")->click();
            });
            w.command(QStringLiteral("file.new"))->trigger();
        };
        for (int pass = 0; pass < 3; ++pass) {
            create(pass);
            auto* canvas = w.currentCanvas();
            QVERIFY(canvas);
            QCOMPARE(canvas->pixelAspect(), pass == 0 ? 1.7 : pass == 1 ? 2. : 1.);
            auto* s = canvas->session();
            const auto& d = s->doc();
            QCOMPARE(s->history().count(), 1);
            QCOMPARE(d.layerCount(), 2);
            QVERIFY(d.layer(1).group && d.layer(1).artboard);
            QCOMPARE(d.layer(1).name, std::string("Plan de travail 1"));
            QCOMPARE(d.layer(1).artboard->rect, (img::Rect{0, 0, pass == 1 ? 1200 : 120, 80}));
            if (pass == 1) {
                QTRY_VERIFY(canvas->width() > 100);
                QCOMPARE(canvas->viewStretch(), 2.);
                canvas->fitToWindow();
                QCOMPARE(canvas->zoom(), (canvas->openArea().width() - 22) / 2400.);
                canvas->fitArtboardToWindow();
                QCOMPARE(canvas->zoom(), (canvas->openArea().width() - 60) / 2400.);
            }
            QCOMPARE(d.layer(0).depth, 1);
            QVERIFY(!d.layer(0).background);
            QCOMPARE(d.layer(0).pixelAt(20, 20).a, 0);
            std::array<uint8_t, 4> px{};
            d.composite({20, 20, 1, 1}, px.data(), 4);
            using Pixel = std::array<uint8_t, 4>;
            QCOMPARE(px, (pass == 0 ? Pixel{72, 120, 132, 255} : pass == 1 ? Pixel{} : Pixel{0, 0, 0, 255}));
        }
    }

    void savedDocumentPresets()
    {
        QSettings settings;
        settings.remove(QStringLiteral("new"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("new")); });
        settings.setValue(QStringLiteral("new/recents"), QStringList{"640 360 72", "illisible"});
        const auto run = [](const std::function<void(QDialog*, QTabBar*, QListWidget*)>& check) {
            QTimer::singleShot(50, [check] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
                auto* tabs = d->findChild<QTabBar*>("newDocCategories");
                auto* list = d->findChild<QListWidget*>("newDocPresets");
                QVERIFY(tabs && list);
                QTRY_VERIFY(d->isActiveWindow()); // Échap ne passe par le raccourci que dans la fenêtre active
                check(d, tabs, list);
            });
            return askNewDocument(nullptr, QStringLiteral("Mon image"), Qt::green, std::nullopt);
        };
        auto result = run([](QDialog* d, QTabBar* tabs, QListWidget* list) {
            QCOMPARE(tabs->currentIndex(), 0);
            QVERIFY(list->item(0)->text().startsWith("640 x 360"));
            auto* create = d->findChild<QPushButton*>("newDocCreate");
            tabs->setCurrentIndex(1);
            QVERIFY(!create->isEnabled());
            QTest::keyClick(d, Qt::Key_Return);
            QVERIFY(d->isVisible());
            tabs->setCurrentIndex(2);
            QVERIFY(create->isEnabled());
            tabs->setCurrentIndex(1);
            d->findChild<QDoubleSpinBox*>("newDocWidth")->setValue(1200);
            d->findChild<QDoubleSpinBox*>("newDocHeight")->setValue(850);
            d->findChild<QDoubleSpinBox*>("newDocResolution")->setValue(254);
            d->findChild<QComboBox*>("newDocUnit")->setCurrentIndex(3);
            d->findChild<QComboBox*>("newDocResolutionUnit")->setCurrentIndex(1);
            d->findChild<QComboBox*>("newDocMode")->setCurrentIndex(1);
            d->findChild<QComboBox*>("newDocDepth")->setCurrentIndex(1);
            d->findChild<QComboBox*>("newDocProfile")->setCurrentIndex(1);
            d->findChild<QComboBox*>("newDocBackground")->setCurrentIndex(3);
            auto* save = d->findChild<QToolButton*>("newDocSave");
            auto* field = d->findChild<QLineEdit*>("newDocPresetName");
            auto* ok = d->findChild<QPushButton*>("newDocSavePreset");
            save->click();
            QCOMPARE(field->selectedText(), QStringLiteral("Enregistré 1"));
            field->setText(QStringLiteral("   "));
            ok->click();
            QVERIFY(!d->findChild<QLabel*>("newDocPresetError")->text().isEmpty());
            field->setText(QStringLiteral("  Gravure  "));
            QTest::keyClick(field, Qt::Key_Return);
            QVERIFY(d->isVisible() && create->isEnabled());
            QCOMPARE(list->count(), 1);
            QCOMPARE(list->currentRow(), 0);
            QVERIFY(list->item(0)->text().startsWith("Gravure\n"));
            save->click();
            field->setText(QStringLiteral("GRAVURE"));
            ok->click();
            QVERIFY(field->isVisible());
            QCOMPARE(list->count(), 1);
            QTest::keyClick(field, Qt::Key_Escape);
            QVERIFY(d->isVisible() && save->isVisible());
            list->setFocus();
            QTest::keyClick(list, Qt::Key_F2);
            QVERIFY(field->isVisible());
            field->setText(QStringLiteral("Estampe"));
            ok->click();
            QVERIFY(list->item(0)->text().startsWith("Estampe\n"));
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
                d->grab().save(dir + QStringLiteral("/nouveau-enregistres.png"));
        });
        QVERIFY(!result);
        QVERIFY(!settings.contains(QStringLiteral("new/width")));
        QCOMPARE(settings.value(QStringLiteral("new/presets")).toList().size(), 1);
        result = run([](QDialog* d, QTabBar* tabs, QListWidget* list) {
            tabs->setCurrentIndex(1);
            QCOMPARE(list->count(), 1);
            list->setCurrentRow(0);
            QCOMPARE(d->findChild<QDoubleSpinBox*>("newDocResolution")->value(), 100.);
            QCOMPARE(d->findChild<QDoubleSpinBox*>("newDocWidth")->value(), 120.);
            QCOMPARE(d->findChild<QDoubleSpinBox*>("newDocHeight")->value(), 85.);
            QCOMPARE(d->findChild<QComboBox*>("newDocProfile")->currentIndex(), 1);
            d->findChild<QPushButton*>("newDocCreate")->click();
        });
        QVERIFY(result);
        QCOMPARE(result->name, QStringLiteral("Mon image"));
        QCOMPARE(result->width, 1200);
        QCOMPARE(result->height, 850);
        QCOMPARE(result->resolution, 254.);
        QCOMPARE(result->mode, img::ColorMode::Grayscale);
        QCOMPARE(result->depth, img::SampleType::U16);
        QVERIFY(!result->background && result->profile.isEmpty());
        result = run([](QDialog* d, QTabBar* tabs, QListWidget* list) {
            QCOMPARE(tabs->currentIndex(), 0);
            QVERIFY(list->item(1)->text().startsWith("640 x 360"));
            d->findChild<QComboBox*>("newDocMode")->setCurrentIndex(2);
            d->findChild<QComboBox*>("newDocBackground")->setCurrentIndex(0);
            list->setCurrentRow(0);
            QCOMPARE(d->findChild<QComboBox*>("newDocMode")->currentIndex(), 1);
            QCOMPARE(d->findChild<QComboBox*>("newDocBackground")->currentIndex(), 3);
            tabs->setCurrentIndex(1);
            d->findChild<QToolButton*>("newDocSave")->click();
            d->findChild<QPushButton*>("newDocSavePreset")->click();
            QCOMPARE(list->count(), 2);
            list->itemWidget(list->item(0))->findChild<QToolButton*>("newDocDeletePreset")->click();
            QCOMPARE(list->count(), 1);
            QVERIFY(list->item(0)->text().startsWith(QStringLiteral("Enregistré 1")));
            list->setCurrentRow(0);
            list->setFocus();
            QTest::keyClick(list, Qt::Key_Delete);
            QCOMPARE(list->count(), 0);
            QVERIFY(!d->findChild<QPushButton*>("newDocCreate")->isEnabled());
        });
        QVERIFY(!result);
        QVERIFY(settings.value(QStringLiteral("new/presets")).toList().isEmpty());
    }

    void newDocumentDialog()
    {
        // Conversions des unités : A4 à 300 ppp, 2480 px = 209,97 mm ; 8,5 pouces à 300 ppp = 2550 px
        QVERIFY(std::abs(pixelsToUnit(2480, 3, 300) - 209.97) < 0.01);
        QCOMPARE(unitToPixels(8.5, 1, 300), 2550);
        QCOMPARE(unitToPixels(72, 4, 144), 144); // 72 points = 1 pouce
        QSettings().remove(QStringLiteral("new"));
        QApplication::clipboard()->clear();
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        // Film et vidéo › UHD 4K, contenu Noir, un nom
        QTimer::singleShot(50, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->windowTitle() == QStringLiteral("Nouveau document"));
            auto* tabs = dlg->findChild<QTabBar*>(QStringLiteral("newDocCategories"));
            QCOMPARE(tabs->tabText(7), QStringLiteral("Film et vidéo"));
            QVERIFY(tabs->isTabEnabled(1));
            tabs->setCurrentIndex(7);
            auto* list = dlg->findChild<QListWidget*>(QStringLiteral("newDocPresets"));
            list->setCurrentRow(2);
            QVERIFY(list->currentItem()->text().startsWith(QStringLiteral("UHD 4K")));
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("newDocWidth"))->value(), 3840.0);
            // Orientation portrait : la largeur et la hauteur s'échangent
            dlg->findChild<QToolButton*>(QStringLiteral("newDocPortrait"))->click();
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("newDocWidth"))->value(), 2160.0);
            dlg->findChild<QToolButton*>(QStringLiteral("newDocLandscape"))->click();
            // En pouces à 72 ppp : 3840 px = 53,33 pouces
            auto* unit = dlg->findChild<QComboBox*>(QStringLiteral("newDocUnit"));
            unit->setCurrentIndex(1);
            QVERIFY(std::abs(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("newDocWidth"))->value() - 53.33) < 0.01);
            unit->setCurrentIndex(0);
            dlg->findChild<QComboBox*>(QStringLiteral("newDocBackground"))->setCurrentIndex(1);
            dlg->findChild<QLineEdit*>(QStringLiteral("newDocName"))->setText(QStringLiteral("Affiche"));
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) dlg->grab().save(dir + QStringLiteral("/nouveau-document.png"));
            dlg->findChild<QPushButton*>(QStringLiteral("newDocCreate"))->click();
        });
        w.command(QStringLiteral("file.new"))->trigger();
        CanvasWidget* canvas = w.currentCanvas();
        QVERIFY(canvas);
        const img::Document& d = canvas->session()->doc();
        QCOMPARE(d.width(), 3840);
        QCOMPARE(d.height(), 2160);
        QCOMPARE(d.resolution, 72.0);
        QCOMPARE(d.layerCount(), 1);
        QVERIFY(d.layer(0).background);
        QCOMPARE(d.layer(0).pixelAt(100, 100), (img::Rgba8{0, 0, 0, 255}));
        QVERIFY(canvas->session()->title().startsWith(QStringLiteral("Affiche")));
        // La taille rejoint les récents, ouverts d'office la fois suivante ; Transparent donne « Calque 1 »
        QTimer::singleShot(50, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            QCOMPARE(dlg->findChild<QTabBar*>(QStringLiteral("newDocCategories"))->currentIndex(), 0);
            QVERIFY(dlg->findChild<QListWidget*>(QStringLiteral("newDocPresets"))->item(0)->text().startsWith(QStringLiteral("3840 x 2160")));
            dlg->findChild<QComboBox*>(QStringLiteral("newDocBackground"))->setCurrentIndex(3);
            dlg->findChild<QPushButton*>(QStringLiteral("newDocCreate"))->click();
        });
        w.command(QStringLiteral("file.new"))->trigger();
        QCOMPARE(w.currentCanvas()->session()->doc().layer(0).background, false);
        QCOMPARE(QString::fromStdString(w.currentCanvas()->session()->doc().layer(0).name), QStringLiteral("Calque 1"));
        // La résolution est enregistrée dans le fichier et suit l'historique
        img::Document doc(4, 4);
        doc.addLayer("Calque");
        doc.resolution = 300;
        const auto bytes = img::encodeDocument(doc);
        img::Document back(1, 1);
        std::string error;
        QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), back, error));
        QCOMPARE(back.resolution, 300.0);
        QSettings().remove(QStringLiteral("new"));
    }

    void quickMaskOptions()
    {
        MainWindow w;
        w.resize(1600, 1000);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* button = w.toolBox()->quickMaskButton();
        QVERIFY(!button->isEnabled());
        auto* action = w.command(QStringLiteral("select.editInQuickMaskMode"));
        Session* s = w.newDocument(120, 80, true)->session();
        const auto channel = [s]() -> const img::AlphaChannel& { return s->doc().channels.back(); };
        QVERIFY(button->toolTip().contains(QStringLiteral("(Q)")));
        QVERIFY(button->toolTip().contains(QLatin1Char('\n')));
        const auto tip = button->toolTip();
        action->setShortcut(QKeySequence(Qt::Key_F7));
        QVERIFY(button->toolTip().contains(QStringLiteral("(F7)")));
        action->setShortcut({});
        QVERIFY(!button->toolTip().contains(QLatin1Char('(')));
        action->setShortcut(QKeySequence(Qt::Key_Q));
        QCOMPARE(button->toolTip(), tip);
        QTest::mouseClick(button, Qt::LeftButton);
        QVERIFY(s->inQuickMask());
        QVERIFY(button->toolTip() != tip);
        QCOMPARE(button->toolTip().section(QLatin1Char('\n'), 1), tip.section(QLatin1Char('\n'), 1));
        QVERIFY(!QApplication::activeModalWidget());
        button->click();
        QVERIFY(!s->inQuickMask());
        QCOMPARE(button->toolTip(), tip);
        {
            // Suppr dans le masque, sans aucun calque choisi (PhotoCraft)
            button->click();
            s->deselectLayers();
            QVERIFY(!s->doc().activeLayer());
            s->combineSelection(img::Mask::rect(120, 80, {10, 10, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Sélection"));
            const auto value = [&] { return channel().plane.value(15, 15); };
            w.tools().foreground = Qt::white;
            w.tools().background = Qt::black;
            const auto was = value();
            w.command(QStringLiteral("edit.clear"))->trigger();
            QVERIFY(was != value());
            QVERIFY(!QApplication::activeModalWidget());
            s->deselect();
            s->setActiveLayer(0);
            button->click();
            QVERIFY(!s->inQuickMask());
        }

        // Geste complet : le premier clic bascule le mode, le second le laisse actif et ouvre la boîte.
        const auto open = [&](bool apply) {
            bool opened = false;
            QTest::mouseClick(button, Qt::LeftButton);
            QTest::mouseDClick(button, Qt::LeftButton);
            QTest::mouseRelease(button, Qt::LeftButton);
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                QCOMPARE(dlg->objectName(), QStringLiteral("quickMaskOptions"));
                QVERIFY(!dlg->findChild<QLineEdit*>(QStringLiteral("channelName")));
                QVERIFY(!dlg->findChild<QRadioButton*>(QStringLiteral("spotColor"))->isVisible());
                auto* opacity = dlg->findChild<QSpinBox*>(QStringLiteral("channelOpacity"));
                auto* selected = dlg->findChild<QRadioButton*>(QStringLiteral("selectedAreas"));
                QVERIFY(opacity && selected && s->inQuickMask());
                QCOMPARE(opacity->value(), apply ? 50 : 72);
                QCOMPARE(selected->isChecked(), !apply);
                opacity->setValue(apply ? 72 : 10);
                selected->click();
                opened = true;
                if (apply) dlg->accept();
                else dlg->reject();
            });
            QApplication::processEvents();
            QVERIFY(opened);
            QVERIFY(s->inQuickMask());
            QVERIFY(channel().selectedAreas);
            QCOMPARE(channel().opacity, 0.72f);
            QCOMPARE(w.tools().quickMaskOptions.opacity, .72f);
        };
        s->combineSelection(img::Mask::rect(120, 80, {5, 5, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Sélection"));
        open(true);
        s->undo();
        QVERIFY(s->inQuickMask() && !channel().selectedAreas);
        s->redo();
        open(false);
        button->click();
        QCOMPARE(int(s->doc().selection().at(10, 10)), 255);
        QCOMPARE(int(s->doc().selection().at(30, 30)), 0);
        s->deselect();
        button->click();
        QVERIFY(channel().selectedAreas);
        QVERIFY(img::selectionFromChannel(channel(), 120, 80).empty());
        auto masked = channel();
        masked.selectedAreas = false;
        QVERIFY(s->setChannelOptions(0, masked, QStringLiteral("Inverser")));
        QCOMPARE(int(img::selectionFromChannel(channel(), 120, 80).at(5, 5)), 255);
        button->click();
        QVERIFY(!s->doc().hasSelection());
        s->markSaved({});
    }

    // PhotoCraft #17492 et #19852 : avertir seulement en perdant toute une sélection.
    void quickMaskExitWarning()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(60, 40, true);
        auto* s = c->session();
        const auto& d = s->doc();
        auto* action = w.command(QStringLiteral("select.editInQuickMaskMode"));
        const auto alert = [&] { return w.findChild<QMessageBox*>(QStringLiteral("quickMaskNoPixels")); };
        const auto enter = [&](bool selection, bool black) {
            if (selection) s->combineSelection(img::Mask::rect(60, 40, {5, 6, 12, 14}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
            else s->deselect();
            action->trigger();
            QVERIFY(s->inQuickMask());
            if (black) QVERIFY(s->fill({0, 0, 0, 255}, {}, QStringLiteral("Remplir")));
        };
        enter(false, true);
        action->trigger();
        QVERIFY(!alert() && !d.hasSelection());
        enter(true, false);
        action->trigger();
        QVERIFY(!alert() && d.hasSelection());
        enter(true, true);
        const int before = s->history().index();
        c->setFocus();
        QTest::keyClick(&w, Qt::Key_Q);
        QVERIFY(!s->inQuickMask() && !d.hasSelection());
        QCOMPARE(s->history().index(), before + 1);
        QVERIFY(alert() && alert()->isVisible());
        QCOMPARE(alert()->text(), QStringLiteral("Aucun pixel n'est sélectionné."));
        QVERIFY(alert()->checkBox() && !alert()->checkBox()->isChecked());
        alert()->button(QMessageBox::Ok)->click();
        QTRY_VERIFY(!alert());
        QCOMPARE(s->history().index(), before + 1);
        s->undo();
        QVERIFY(s->inQuickMask());
        w.toolBox()->quickMaskButton()->click();
        QVERIFY(!s->inQuickMask() && alert());
        alert()->checkBox()->setChecked(true);
        alert()->button(QMessageBox::Ok)->click();
        QTRY_VERIFY(!alert());
        enter(true, true);
        action->trigger();
        QVERIFY(!alert() && !d.hasSelection());
        QVERIFY(!QSettings().value(QStringLiteral("magicWand/skipNoPixels")).toBool());
        resetWarningDialogs();
        enter(true, true);
        action->trigger();
        QVERIFY(alert());
        alert()->button(QMessageBox::Ok)->click();
        QTRY_VERIFY(!alert());
    }

    // Couche alpha et mode Masque suivent toute l'image, et reviennent avec Annuler
    void channelsFollowImage()
    {
        Session s(img::Document(120, 80), QStringLiteral("Nouveau"));
        const auto rect = [&](const QRect& r) { s.combineSelection(img::Mask::rect(120, 80, {r.x(), r.y(), r.width(), r.height()}), img::Mask::Op::Replace, QStringLiteral("Rectangle")); };
        rect({10, 5, 30, 20});
        QVERIFY(s.saveSelection(-1, QStringLiteral("Zone"), img::Mask::Op::Replace));
        rect({70, 40, 20, 30});
        s.toggleQuickMask();
        QVERIFY(s.inQuickMask());
        const auto at = [&](size_t k) { return toQRect(img::selectionFromChannel(s.doc().channels[k], s.doc().width(), s.doc().height()).bounds()); };
        const auto places = [&](const QRect& zone, const QRect& veil) { return s.doc().channels.size() == 2 && at(0) == zone && at(1) == veil; };
        QVERIFY(places({10, 5, 30, 20}, {70, 40, 20, 30}));
        s.turn(img::Turn::FlipHorizontal);
        QTRY_VERIFY(places({80, 5, 30, 20}, {30, 40, 20, 30}));
        s.undo();
        QTRY_VERIFY(places({10, 5, 30, 20}, {70, 40, 20, 30}));
        s.resizeImage(240, 160, img::Resample::Nearest);
        QTRY_COMPARE(s.doc().width(), 240);
        QVERIFY(at(0).contains(QRect(22, 12, 56, 36)) && QRect(18, 8, 64, 44).contains(at(0)));
        s.undo();
        QTRY_COMPARE(s.doc().width(), 120);
        s.crop({5, 5, 100, 70}, true, QStringLiteral("Recadrage"));
        QVERIFY(places({5, 0, 30, 20}, {65, 35, 20, 30}));
        s.undo();
        QVERIFY(places({10, 5, 30, 20}, {70, 40, 20, 30}));
        s.turn(img::Turn::Rotate180);
        QTRY_VERIFY(places({80, 55, 30, 20}, {30, 10, 20, 30}));
        s.toggleQuickMask(); // la sélection rendue est celle qui a tourné
        QCOMPARE(toQRect(s.doc().selection().bounds()), QRect(30, 10, 20, 30));
    }

    void quickMaskChannelTrash()
    {
        MainWindow w;
        w.resize(1500, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, true)->session();
        auto* action = w.command(QStringLiteral("select.editInQuickMaskMode"));
        ChannelsPanel* panel = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (x->objectName() == QStringLiteral("channelsPanel")) panel = qobject_cast<ChannelsPanel*>(x);
        QVERIFY(panel);
        if (!panel->isVisible()) w.command(QStringLiteral("window.panel.channels"))->trigger();
        if (!panel->isVisible())
            if (auto* dock = qobject_cast<ads::CDockWidget*>(panel->parentWidget())) dock->toggleView(true);
        QTRY_VERIFY(panel->isVisible());
        auto* list = panel->findChild<QListWidget*>(QStringLiteral("channelList"));
        auto* trash = panel->findChild<QToolButton*>(QStringLiteral("deleteChannel"));
        s->combineSelection(img::Mask::rect(60, 40, {4, 8, 24, 15}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        action->trigger();
        QTRY_VERIFY(trash->isEnabled());
        QTRY_COMPARE(list->count(), 5);
        const auto dragTo = [&](QToolButton* button) {
            auto* vp = list->viewport();
            const auto from = list->visualItemRect(list->item(list->count() - 1)).center();
            const auto to = vp->mapFromGlobal(button->mapToGlobal(button->rect().center()));
            QTest::mousePress(vp, Qt::LeftButton, {}, from);
            QTest::mouseMove(vp, from + QPoint(0, 6));
            QTest::mouseMove(vp, to);
            QTest::mouseRelease(vp, Qt::LeftButton, {}, to);
            QApplication::processEvents();
        };
        // Une copie devient une couche alpha permanente, le masque seul reste temporaire.
        dragTo(panel->findChild<QToolButton*>(QStringLiteral("newChannel")));
        QCOMPARE(s->doc().channels.size(), size_t(2));
        QVERIFY(!s->doc().channels.front().quickMask && s->doc().channels.back().quickMask);
        QCOMPARE(s->alphaTarget(), 1);
        trash->click();
        QVERIFY(!s->inQuickMask());
        QCOMPARE(s->doc().channels.size(), size_t(1));
        QCOMPARE(s->doc().selection().bounds(), (img::Rect{4, 8, 24, 15}));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Quitter le mode Masque"));
        action->trigger();
        QVERIFY(s->fill({0, 0, 0, 255}, {}, QStringLiteral("Remplir")));
        QTRY_COMPARE(list->count(), 6);
        dragTo(trash);
        QVERIFY(!s->inQuickMask() && !s->doc().hasSelection());
        auto* box = w.findChild<QMessageBox*>(QStringLiteral("quickMaskNoPixels"));
        QVERIFY(box);
        box->button(QMessageBox::Ok)->click();
        s->undo();
        QVERIFY(s->inQuickMask());
        QCOMPARE(s->alphaTarget(), 1);
        QVERIFY(s->newChannel(QStringLiteral("Alpha")));
        QCOMPARE(s->alphaTarget(), 1);
        QVERIFY(s->doc().channels.back().quickMask);
        QCOMPARE(s->doc().channels.size(), size_t(3));
    }

    void quickMask()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        QAction* q = w.command(QStringLiteral("select.editInQuickMaskMode"));
        QVERIFY(q->isEnabled());
        // Avec une sélection : elle devient la couche « Masque », cible des outils ; en sortant, elle revient
        s->combineSelection(img::Mask::rect(100, 60, {10, 10, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        q->trigger();
        QVERIFY(s->inQuickMask() && q->isChecked());
        QVERIFY(!d.hasSelection());
        QCOMPARE(d.channels.size(), size_t(1));
        QCOMPARE(QString::fromStdString(d.channels[0].name), QStringLiteral("Masque"));
        QCOMPARE(s->alphaTarget(), 0);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Mode Masque"));
        // Le voile rouge sur ce qui n'est pas sélectionné ; l'image reste visible dessous
        std::array<uint8_t, 4> px{};
        img::compositeView(d, {50, 50, 1, 1}, px.data(), 4);
        QVERIFY(px[0] > 200 && px[1] < 200);
        img::compositeView(d, {15, 15, 1, 1}, px.data(), 4);
        QCOMPARE(int(px[1]), 255);
        q->trigger();
        QVERIFY(!s->inQuickMask() && !q->isChecked());
        QVERIFY(d.channels.empty());
        QCOMPARE(int(d.selection().at(15, 15)), 255);
        QCOMPARE(int(d.selection().at(50, 50)), 0);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Quitter le mode Masque"));
        QCOMPARE(s->alphaTarget(), -1);
        // Sans sélection : la couche est blanche ; sortir sans rien peindre ne sélectionne rien
        s->deselect();
        q->trigger();
        q->trigger();
        QVERIFY(!d.hasSelection());
        // Peindre en noir masque : en sortant, tout sauf la zone peinte
        q->trigger();
        s->combineSelection(img::Mask::rect(100, 60, {0, 0, 50, 60}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(s->fill({0, 0, 0, 255}, {}, QStringLiteral("Remplir")));
        s->deselect();
        q->trigger();
        QCOMPARE(int(d.selection().at(20, 20)), 0);
        QCOMPARE(int(d.selection().at(80, 20)), 255);
        // Annuler la sortie : le mode Masque revient, sa couche est de nouveau la cible
        s->undo();
        QVERIFY(s->inQuickMask());
        QCOMPARE(s->alphaTarget(), 0);
        // La barre d'outils suit
        QTRY_VERIFY(w.findChild<QToolButton*>(QStringLiteral("quickMask"))->isChecked());
    }

    // En mode Masque, une couche alpha ciblée se montre seule, et l'œil du masque revient quand elle n'est plus la cible
    // (PhotoCraft #28367)
    void quickMaskEyeAndAlphaTarget()
    {
        Session s(img::Document(20, 10), QStringLiteral("Nouveau"));
        QVERIFY(s.newChannel(QStringLiteral("Alpha 1")) && s.newChannel(QStringLiteral("Alpha 2")));
        img::AlphaChannel ink;
        ink.name = "Encre";
        QVERIFY(s.newSpotChannel(ink));
        s.selectChannel(-1, false);
        s.toggleQuickMask();
        const auto row = [&](const char* name) {
            for (size_t k = 0; k < s.doc().channels.size(); ++k)
                if (s.doc().channels[k].name == name) return 3 + static_cast<int>(k);
            return 3 + static_cast<int>(s.doc().channels.size()) - 1; // le masque, en dernier
        };
        const auto shown = [&] {
            QStringList out;
            for (size_t k = 0; k < 3; ++k)
                if (s.doc().colorShown[k]) out << QStringLiteral("RVB").mid(static_cast<int>(k), 1);
            for (const img::AlphaChannel& c : s.doc().channels)
                if (c.visible) out << (c.quickMask ? QStringLiteral("*") : QString::fromStdString(c.name));
            return out.join(QLatin1Char(' '));
        };
        const QString whole = QStringLiteral("R V B *");
        s.selectChannel(row("Alpha 1"), false);
        QCOMPARE(shown(), QStringLiteral("Alpha 1"));
        s.selectChannel(row("Alpha 2"), false);
        QCOMPARE(shown(), QStringLiteral("Alpha 2"));
        s.selectChannel(row("*"), false);
        QCOMPARE(shown(), whole);
        QVERIFY(s.quickMaskTargeted());
        // Une couleur, un ton direct : l'œil du masque reste
        s.selectChannel(row("Alpha 1"), false);
        s.selectChannel(0, false);
        QCOMPARE(shown(), QStringLiteral("R *"));
        s.selectChannel(row("Encre"), false);
        QCOMPARE(shown(), QStringLiteral("Encre *"));
        // Masqué à la main, avant ou pendant, il le reste
        s.setChannelVisible(row("*"), false);
        s.selectChannel(row("Alpha 1"), false);
        s.selectChannel(0, false);
        QCOMPARE(shown(), QStringLiteral("R"));
        s.setChannelVisible(row("*"), true);
        s.selectChannel(row("Alpha 1"), false);
        s.setChannelVisible(row("*"), true);
        s.setChannelVisible(row("*"), false);
        s.selectChannel(0, false);
        QCOMPARE(shown(), QStringLiteral("R"));
        s.setChannelVisible(row("*"), true);
        // Supprimer la couche montrée ; annuler la remontre seule, rétablir aussi l'inverse
        s.selectChannel(row("Alpha 1"), false);
        QVERIFY(s.deleteChannel(row("Alpha 2") - 3));
        QCOMPARE(shown(), QStringLiteral("Alpha 1"));
        QVERIFY(s.deleteChannel(row("Alpha 1") - 3));
        QCOMPARE(shown(), whole);
        QVERIFY(s.quickMaskTargeted());
        s.undo();
        QCOMPARE(shown(), QStringLiteral("Alpha 1"));
        s.redo();
        QCOMPARE(shown(), whole);
        s.undo();
        // Quitter le mode Masque puis l'annuler
        s.toggleQuickMask();
        QCOMPARE(s.alphaTarget(), row("Alpha 1") - 3);
        s.undo();
        QCOMPARE(s.alphaTarget(), row("Alpha 1") - 3);
        QCOMPARE(shown(), QStringLiteral("Alpha 1"));
        s.selectChannel(row("*"), false);
        QCOMPARE(shown(), whole);
        // Annuler l'étape qui a fait la couche ciblée
        QVERIFY(s.duplicateChannel(row("Alpha 1"), QStringLiteral("copie")));
        s.selectChannel(row("copie"), false);
        QCOMPARE(shown(), QStringLiteral("copie"));
        s.undo();
        QCOMPARE(shown(), whole);
        QVERIFY(s.quickMaskTargeted());
        QVERIFY(s.newChannel(QStringLiteral("Alpha 3")));
        QCOMPARE(shown(), QStringLiteral("Alpha 3"));
        s.undo();
        QCOMPARE(shown(), whole);
        s.redo();
        QCOMPARE(shown(), QStringLiteral("Alpha 3"));
        // Devenue un ton direct, elle ne masque plus l'œil
        img::AlphaChannel spot = s.doc().channels[static_cast<size_t>(s.alphaTarget())];
        spot.spot = true;
        QVERIFY(s.setChannelOptions(s.alphaTarget(), spot, QStringLiteral("Options de couche")));
        QCOMPARE(shown(), QStringLiteral("Alpha 3 *"));
    }

    void fadeMasksAndChannels()
    {
        for (const auto depth : {img::SampleType::U8, img::SampleType::U16, img::SampleType::F32}) {
            MainWindow w;
            Session* s = w.newDocument(60, 40, false)->session();
            auto& d = s->doc();
            if (depth != img::SampleType::U8)
                w.command(depth == img::SampleType::U16 ? QStringLiteral("image.mode.bits16") : QStringLiteral("image.mode.bits32"))->trigger();
            QCOMPARE(d.color.format.sample, depth);
            const float eps = depth == img::SampleType::U8 ? 0.51f / 255 : depth == img::SampleType::U16 ? 2.f / 65535 : 1e-6f;
            s->newGroup(QStringLiteral("Dossier"));
            QVERIFY(s->addMask(Session::MaskKind::RevealAll));
            s->setEditingMask(true);
            const auto value = [&]() {
                const auto& mask = s->alphaTarget() < 0 ? *d.activeLayer()->mask : d.channels[static_cast<size_t>(s->alphaTarget())].plane;
                float v;
                img::readMaskRow(mask, 5, 6, 1, &v);
                return v;
            };
            for (int target = 0; target < 3; ++target) {
                if (target == 1) QVERIFY(s->newChannel(QStringLiteral("Alpha")));
                if (target == 2) s->toggleQuickMask();
                const float before = value();
                auto* invert = w.command(QStringLiteral("image.adjustments.invert"));
                QTRY_VERIFY(invert->isEnabled());
                invert->trigger();
                QCOMPARE(value(), 1.f - before);
                QVERIFY(s->fadeable());
                s->fadePreview(25, img::BlendMode::Normal);
                s->endFade(true);
                QVERIFY(std::abs(value() - (.5f * before + .25f)) <= eps);
                s->undo();
                s->undo();
                QCOMPARE(value(), before);
                const uint8_t gray = before == 0 ? 255 : 0;
                QVERIFY(s->fill({gray, gray, gray, 255}, {}, QStringLiteral("Remplir")));
                const float after = value();
                QVERIFY(std::abs(after - before) > .99f);
                QCOMPARE(s->fadeable(), std::optional<QString>(QStringLiteral("Remplir")));
                const int step = s->history().index();
                s->fadePreview(25, img::BlendMode::Normal);
                QVERIFY(std::abs(value() - (.75f * before + .25f * after)) <= eps);
                s->endFade(false);
                QCOMPARE(value(), after);
                QCOMPARE(s->history().index(), step);
                s->fadePreview(40, img::BlendMode::Normal);
                s->endFade(true);
                QVERIFY(std::abs(value() - (.6f * before + .4f * after)) <= eps);
                QCOMPARE(s->history().index(), step + 1);
                s->fadePreview(70, img::BlendMode::Normal);
                s->endFade(true);
                QVERIFY(std::abs(value() - (.3f * before + .7f * after)) <= eps);
                QCOMPARE(s->history().index(), step + 1);
                QCOMPARE(s->history().label(step + 1), QStringLiteral("Atténuer Remplir"));
                s->undo();
                QCOMPARE(value(), after);
                QVERIFY(s->fadeable());
                s->redo();
                QVERIFY(std::abs(value() - (.3f * before + .7f * after)) <= eps);
                QVERIFY(d.activeLayer()->group && d.activeLayer()->mask);
                QCOMPARE(d.channels.size(), static_cast<size_t>(target));
            }
        }
    }

    void fadeInvertMask()
    {
        for (const auto depth : {img::SampleType::U8, img::SampleType::U16, img::SampleType::F32}) {
            MainWindow w;
            Session* s = w.newDocument(60, 40, false)->session();
            if (depth != img::SampleType::U8)
                w.command(depth == img::SampleType::U16 ? QStringLiteral("image.mode.bits16") : QStringLiteral("image.mode.bits32"))->trigger();
            QVERIFY(s->addMask(Session::MaskKind::RevealAll));
            s->setEditingMask(true);
            const auto coverage = [&] {
                float v;
                img::readMaskRow(*s->doc().activeLayer()->mask, 5, 6, 1, &v);
                return v;
            };
            auto* invert = w.command(QStringLiteral("image.adjustments.invert"));
            auto* fade = w.command(QStringLiteral("edit.fade"));
            QTRY_VERIFY(invert->isEnabled());
            invert->trigger();
            QCOMPARE(coverage(), 0.f);
            QTRY_VERIFY(fade->isEnabled());
            QCOMPARE(fade->text(), QStringLiteral("Atténuer Négatif…"));
            const int step = s->history().index();
            const float eps = depth == img::SampleType::U8 ? .51f / 255 : depth == img::SampleType::U16 ? 2.f / 65535 : 1e-6f;
            for (bool accept : {true, false}) {
                QTimer::singleShot(40, &w, [&] {
                    auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    QVERIFY(dlg);
                    QTimer::singleShot(1000, dlg, &QDialog::reject);
                    auto* opacity = dlg->findChild<QSpinBox*>(QStringLiteral("fadeOpacity"));
                    auto* preview = dlg->findChild<QCheckBox*>();
                    QVERIFY(opacity && preview);
                    opacity->setValue(accept ? 50 : 25);
                    const float expected = accept ? .5f : .75f;
                    QVERIFY(std::abs(coverage() - expected) <= eps);
                    preview->setChecked(false);
                    QCOMPARE(coverage(), 0.f);
                    preview->setChecked(true);
                    QVERIFY(std::abs(coverage() - expected) <= eps);
                    if (accept) dlg->accept();
                    else dlg->reject();
                });
                fade->trigger();
                QCOMPARE(s->history().index(), step + 1);
                QVERIFY(std::abs(coverage() - .5f) <= eps);
            }
            s->setEditingMask(false);
            QTRY_VERIFY(!fade->isEnabled());
        }
    }

    void fadeEligibility()
    {
        MainWindow w;
        Session* s = w.newDocument(60, 40, true)->session();
        s->addLayer();
        QVERIFY(s->fill({255, 0, 0, 255}, {}, QStringLiteral("Remplir")));
        QVERIFY(s->fadeable());
        s->setLayerVisible(0, false);
        QVERIFY(s->fadeable());
        s->setLayerVisible(1, false);
        QVERIFY(!s->fadeable());
        s->setLayerVisible(1, true);
        QVERIFY(!s->fadeable());
        auto& d = s->doc();
        d.activeLayer()->x += 2;
        s->commit(QStringLiteral("Déplacement"));
        QVERIFY(!s->fadeable());
        d.activeLayer()->pixels.fillRect({1, 1, 3, 5}, {0, 60, 0, 255});
        s->commit(QStringLiteral("Remplir")); // le libellé seul ne détermine pas le type de l'opération
        QVERIFY(!s->fadeable());
        w.command(QStringLiteral("image.adjustments.invert"))->trigger();
        QVERIFY(s->fadeable());
        s->setActiveLayer(0);
        QVERIFY(!s->fadeable());
    }

    void fade()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(20, 20, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        QAction* fade = w.command(QStringLiteral("edit.fade"));
        s->addLayer();
        QTRY_VERIFY(!fade->isEnabled()); // un nouveau calque ne s'atténue pas
        QVERIFY(s->fill({255, 0, 0, 255}, {}, QStringLiteral("Remplir")));
        QTRY_VERIFY(fade->isEnabled());
        QCOMPARE(fade->text(), QStringLiteral("Atténuer Remplir…"));
        // Annuler : rien ne change
        QTimer::singleShot(50, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->windowTitle() == QStringLiteral("Atténuer"));
            dlg->findChild<QSpinBox*>(QStringLiteral("fadeOpacity"))->setValue(20);
            dlg->reject();
        });
        fade->trigger();
        QCOMPARE(d.layer(1).pixelAt(5, 5), (img::Rgba8{255, 0, 0, 255}));
        // 50 % en Normal : le remplissage à moitié sur le calque vide d'avant
        QTimer::singleShot(50, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QSpinBox*>(QStringLiteral("fadeOpacity"))->setValue(50);
            dlg->accept();
        });
        fade->trigger();
        const img::Rgba8 half = d.layer(1).pixelAt(5, 5);
        QVERIFY(half.r >= 127 && half.r <= 128 && half.a >= 127 && half.a <= 128);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Atténuer Remplir"));
        // Atténuer une atténuation la remplace, à partir du résultat de l'opération (PhotoCraft)
        QTRY_VERIFY(fade->isEnabled());
        QCOMPARE(fade->text(), QStringLiteral("Atténuer Remplir…"));
        const int states = s->history().count();
        QTimer::singleShot(50, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            QCOMPARE(dlg->findChild<QSpinBox*>(QStringLiteral("fadeOpacity"))->value(), 50); // la dernière validée
            dlg->findChild<QSpinBox*>(QStringLiteral("fadeOpacity"))->setValue(80);
            dlg->accept();
        });
        fade->trigger();
        QCOMPARE(d.layer(1).pixelAt(5, 5).a, uint8_t(204));
        QCOMPARE(s->history().count(), states);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Atténuer Remplir"));
        s->undo();
        QCOMPARE(d.layer(1).pixelAt(5, 5), (img::Rgba8{255, 0, 0, 255}));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Remplir"));
    }

    void fadeReset()
    {
        MainWindow w;
        Session* s = w.newDocument(60, 40, true)->session();
        const auto invert = [&] { w.command(QStringLiteral("image.adjustments.invert"))->trigger(); };
        auto* fade = w.command(QStringLiteral("edit.fade"));
        using Mode = img::BlendMode;
        invert();
        QTRY_VERIFY(fade->isEnabled());
        QTimer::singleShot(40, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QSpinBox*>(QStringLiteral("fadeOpacity"))->setValue(20);
            selectBlendMode(dlg->findChild<QComboBox*>(QStringLiteral("fadeMode")), Mode::Screen);
            dlg->accept();
        });
        fade->trigger();
        invert();
        QTRY_VERIFY(fade->isEnabled());
        const int steps = s->history().count();
        const auto pixel = [&] { return s->doc().activeLayer()->pixelAt(5, 5); };
        const auto original = pixel();
        for (int pass = 0; pass < 2; ++pass) {
            QTimer::singleShot(40, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                QTimer::singleShot(3000, dlg, &QDialog::reject);
                auto* opacity = dlg->findChild<QSpinBox*>(QStringLiteral("fadeOpacity"));
                auto* mode = dlg->findChild<QComboBox*>(QStringLiteral("fadeMode"));
                auto* cancel = dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Cancel);
                QCOMPARE(opacity->value(), 20);
                QCOMPARE(blendModeOf(mode), Mode::Screen);
                const auto initial = pixel();
                const auto reset = [&](int expected, Mode m) {
                    const QSize size = dlg->size();
                    QTest::keyPress(opacity, Qt::Key_Alt);
                    QCOMPARE(cancel->text(), QStringLiteral("Réinitialiser"));
                    QTest::mouseClick(cancel, Qt::LeftButton, Qt::AltModifier);
                    QTest::keyRelease(opacity, Qt::Key_Alt);
                    QVERIFY(dlg->isVisible());
                    QCOMPARE(dlg->size(), size);
                    QCOMPARE(opacity->value(), expected);
                    QCOMPARE(dlg->findChild<QSlider*>()->value(), expected);
                    QCOMPARE(blendModeOf(mode), m);
                    QCOMPARE(s->history().count(), steps);
                };
                selectBlendMode(mode, Mode::Multiply);
                if (pass == 0) {
                    opacity->setValue(60);
                    reset(20, Mode::Screen);
                    QCOMPARE(pixel(), initial);
                    opacity->setValue(45);
                    reset(20, Mode::Screen);
                    selectBlendMode(mode, Mode::Normal);
                    opacity->setValue(100); // saisi, même si les valeurs coïncident avec les valeurs par défaut
                    reset(20, Mode::Screen);
                    opacity->setValue(70);
                    cancel->click();
                } else {
                    reset(100, Mode::Normal); // seul le mode a changé
                    reset(100, Mode::Normal);
                    QCOMPARE(pixel(), original);
                    dlg->accept();
                }
            });
            fade->trigger();
            QCOMPARE(pixel(), original);
            QCOMPARE(s->history().count(), steps + pass);
        }
    }

    void strokeDialog()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 40, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto whenDialog = [](const QString& title, std::function<void(QDialog*)> act) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, [timer, title, act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg || dlg->windowTitle() != title) return;
                timer->stop();
                timer->deleteLater();
                act(dlg);
            });
            timer->start(10);
        };
        QAction* stroke = w.command(QStringLiteral("edit.stroke"));
        s->addLayer();
        s->combineSelection(img::Mask::rect(40, 40, {10, 10, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QTRY_VERIFY(stroke->isEnabled());
        whenDialog(QStringLiteral("Contour"), [](QDialog* dlg) {
            dlg->findChild<QSpinBox*>(QStringLiteral("strokeWidth"))->setValue(2);
            dlg->findChild<QRadioButton*>(QStringLiteral("strokePosition0"))->setChecked(true);
            dlg->accept();
        });
        stroke->trigger();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Contour"));
        QCOMPARE(int(d.layer(1).pixelAt(10, 20).a), 255);
        QCOMPARE(int(d.layer(1).pixelAt(11, 20).a), 255);
        QCOMPARE(int(d.layer(1).pixelAt(12, 20).a), 0);
        QCOMPARE(int(d.layer(1).pixelAt(9, 20).a), 0);
        // Sans sélection : le bord opaque du calque, à l'extérieur
        s->deselect();
        w.tools().foreground = QColor(12, 200, 34); // la boîte s'ouvre toujours sur la couleur de premier plan
        whenDialog(QStringLiteral("Contour"), [](QDialog* dlg) {
            QVERIFY(dlg->findChild<QPushButton*>(QStringLiteral("strokeColor"))->styleSheet().contains(QStringLiteral("#0cc822")));
            // Alt + Annuler : les réglages de départ, sans fermer la boîte
            auto* cancel = dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Cancel);
            QCOMPARE(dlg->findChild<QSpinBox*>(QStringLiteral("strokeWidth"))->value(), 2);
            QTest::mouseClick(cancel, Qt::LeftButton, Qt::AltModifier);
            QVERIFY(dlg->isVisible());
            QCOMPARE(dlg->findChild<QSpinBox*>(QStringLiteral("strokeWidth"))->value(), 1);
            QVERIFY(dlg->findChild<QRadioButton*>(QStringLiteral("strokePosition1"))->isChecked());
            dlg->findChild<QSpinBox*>(QStringLiteral("strokeWidth"))->setValue(1);
            dlg->findChild<QRadioButton*>(QStringLiteral("strokePosition2"))->setChecked(true);
            dlg->accept();
        });
        stroke->trigger();
        QCOMPARE(int(d.layer(1).pixelAt(9, 20).a), 255);
        QCOMPARE(int(d.layer(1).pixelAt(8, 20).a), 0);
        // Calque › Cache : un état par commande ; grisées sur l'arrière-plan
        QTRY_VERIFY(w.command(QStringLiteral("layer.matting.removeBlackMatte"))->isEnabled());
        // Avec l'arrière-plan parmi les calques choisis, retirer un cache est refusé ; Supprimer la frange suit le calque actif
        // (PhotoCraft #30604)
        QVERIFY(d.layer(0).background);
        s->setActiveLayer(0);
        s->toggleLayerSelected(1);
        QCOMPARE(d.selectedLayers().size(), size_t(2));
        QCOMPARE(d.active(), 1);
        QTRY_VERIFY(!w.command(QStringLiteral("layer.matting.removeBlackMatte"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("layer.matting.removeWhiteMatte"))->isEnabled() && !s->removeMatte(true));
        QVERIFY(w.command(QStringLiteral("layer.matting.defringe"))->isEnabled());
        s->setActiveLayer(0);
        s->setActiveLayer(1); // seul choisi
        QTRY_VERIFY(w.command(QStringLiteral("layer.matting.removeBlackMatte"))->isEnabled());
        w.command(QStringLiteral("layer.matting.removeBlackMatte"))->trigger();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Retirer le cache noir"));
        for (int i = 0; i < 2; ++i) { // toujours à 1 (PhotoCraft #30573)
            whenDialog(QStringLiteral("Supprimer la frange"), [](QDialog* dlg) {
                const auto close = qScopeGuard([dlg] { dlg->accept(); });
                QCOMPARE(qobject_cast<QInputDialog*>(dlg)->intValue(), 1);
                qobject_cast<QInputDialog*>(dlg)->setIntValue(3);
            });
            w.command(QStringLiteral("layer.matting.defringe"))->trigger();
        }
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Supprimer la frange"));
        s->setActiveLayer(0);
        QTRY_VERIFY(!w.command(QStringLiteral("layer.matting.removeWhiteMatte"))->isEnabled());
        // Image › Dupliquer… : un nouvel onglet « … copie », calques fusionnés sur demande
        {
            const int layers = d.layerCount();
            QTest::mouseClick(w.statusBar(), Qt::LeftButton); // relâche l'Alt des clics du Contour : Alt duplique sans boîte (PhotoCraft #14588)
            whenDialog(QStringLiteral("Dupliquer l'image"), [](QDialog* dlg) { dlg->accept(); });
            w.command(QStringLiteral("image.duplicate"))->trigger();
            QTRY_VERIFY(w.currentSession() != s);
            QCOMPARE(w.currentSession()->doc().layerCount(), layers);
            QVERIFY(w.currentSession()->title().endsWith(QStringLiteral(" copie")));
            QVERIFY(w.currentSession()->isModified()); // jamais enregistré (PhotoCraft #29212)
            whenDialog(QStringLiteral("Dupliquer l'image"), [](QDialog* dlg) {
                dlg->findChild<QCheckBox*>(QStringLiteral("duplicateMerged"))->setChecked(true);
                dlg->accept();
            });
            Session* first = w.currentSession();
            w.command(QStringLiteral("image.duplicate"))->trigger();
            QTRY_VERIFY(w.currentSession() != first);
            QCOMPARE(w.currentSession()->doc().layerCount(), 1);
            QTabWidget* tabs = w.findChild<QTabWidget*>(QStringLiteral("documentTabs"));
            QVERIFY(tabs);
            tabs->setCurrentIndex(w.documentArea()->indexOf(canvas));
            QTRY_COMPARE(w.currentSession(), s);
        }
        // Image › Appliquer une image… : le calque d'arrière-plan sur lui-même en Produit, avec aperçu
        {
            s->setActiveLayer(1);
            const int at = s->history().index();
            whenDialog(QStringLiteral("Appliquer une image"), [](QDialog* dlg) {
                dlg->findChild<QComboBox*>(QStringLiteral("applyLayer"))->setCurrentIndex(0); // Fusionné
                dlg->findChild<QSpinBox*>(QStringLiteral("applyOpacity"))->setValue(60);
                dlg->findChild<QCheckBox*>(QStringLiteral("applyInvert"))->setChecked(true);
                auto* source = dlg->findChild<QComboBox*>(QStringLiteral("applySource"));
                QVERIFY(source->count() > 1);
                source->setCurrentIndex(source->count() - 1);
                dlg->accept();
            });
            QTRY_VERIFY(w.command(QStringLiteral("image.applyImage"))->isEnabled());
            w.command(QStringLiteral("image.applyImage"))->trigger();
            QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Appliquer une image"));
            QCOMPARE(s->history().index(), at + 1);
            s->undo();
            // Rouverte : les valeurs du dernier OK et son document source ; Annuler ne retient rien
            for (int k = 0; k < 2; ++k) {
                whenDialog(QStringLiteral("Appliquer une image"), [](QDialog* dlg) {
                    auto* source = dlg->findChild<QComboBox*>(QStringLiteral("applySource"));
                    QCOMPARE(source->currentIndex(), source->count() - 1);
                    QCOMPARE(dlg->findChild<QSpinBox*>(QStringLiteral("applyOpacity"))->value(), 60);
                    QVERIFY(dlg->findChild<QCheckBox*>(QStringLiteral("applyInvert"))->isChecked());
                    dlg->findChild<QSpinBox*>(QStringLiteral("applyOpacity"))->setValue(10);
                    dlg->reject();
                });
                w.command(QStringLiteral("image.applyImage"))->trigger();
            }
            QCOMPARE(s->history().index(), at);
        }
        // Le masque de fusion comme cible, dosé par « Masque… » (la moitié gauche du document en couche alpha)
        {
            s->setActiveLayer(1);
            const int at = s->history().index();
            s->addMask(Session::MaskKind::RevealAll);
            s->setEditingMask(true);
            img::Mask half = img::Mask::rect(d.width(), d.height(), {0, 0, d.width() / 2, d.height()});
            d.channels.push_back({});
            d.channels.back().name = "Moitié";
            d.channels.back().plane = img::channelFromSelection(half);
            whenDialog(QStringLiteral("Appliquer une image"), [](QDialog* dlg) {
                dlg->findChild<QSpinBox*>(QStringLiteral("applyOpacity"))->setValue(100); // 60 repris du dernier OK
                dlg->findChild<QCheckBox*>(QStringLiteral("applyInvert"))->setChecked(true);
                dlg->findChild<QComboBox*>(QStringLiteral("applyChannel"))->setCurrentIndex(0); // le blanc de l'arrière-plan, inversé : noir
                dlg->findChild<QCheckBox*>(QStringLiteral("channelMask"))->setChecked(true);
                auto* channel = dlg->findChild<QComboBox*>(QStringLiteral("channelMaskChannel"));
                channel->setCurrentIndex(channel->findText(QStringLiteral("Moitié")));
                dlg->accept();
            });
            QTRY_VERIFY(w.command(QStringLiteral("image.applyImage"))->isEnabled());
            w.command(QStringLiteral("image.applyImage"))->trigger();
            QCOMPARE(int(d.layer(1).mask->pixelAt(2, 20).r), 0);
            QCOMPARE(int(d.layer(1).mask->pixelAt(d.width() - 2, 20).r), 255);
            while (s->history().index() > at) s->undo();
            if (!d.channels.empty() && d.channels.back().name == "Moitié") d.channels.pop_back();
        }
        // Image › Opérations… : Gris en Produit sur lui-même, en nouvelle couche puis en sélection
        {
            const size_t channels = d.channels.size();
            whenDialog(QStringLiteral("Opérations"), [](QDialog* dlg) { dlg->accept(); });
            w.command(QStringLiteral("image.calculations"))->trigger();
            QCOMPARE(d.channels.size(), channels + 1);
            QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Opérations"));
            QCOMPARE(s->alphaTarget(), static_cast<int>(channels)); // la nouvelle couche est ciblée (#14514)
            s->selectChannel(-1, false);
            whenDialog(QStringLiteral("Opérations"), [](QDialog* dlg) {
                dlg->findChild<QComboBox*>(QStringLiteral("calcResult"))->setCurrentIndex(2);
                dlg->accept();
            });
            w.command(QStringLiteral("image.calculations"))->trigger();
            QVERIFY(d.hasSelection());
            s->undo();
            s->undo();
            // Nouveau document : jamais enregistré (PhotoCraft #29212)
            whenDialog(QStringLiteral("Opérations"), [](QDialog* dlg) {
                dlg->findChild<QComboBox*>(QStringLiteral("calcResult"))->setCurrentIndex(0);
                dlg->accept();
            });
            w.command(QStringLiteral("image.calculations"))->trigger();
            QVERIFY(w.currentSession() != s && w.currentSession()->isModified());
            w.currentSession()->setUnsaved(false);
            w.findChild<QTabWidget*>(QStringLiteral("documentTabs"))->setCurrentIndex(w.documentArea()->indexOf(canvas));
            QTRY_COMPARE(w.currentSession(), s);
            QCOMPARE(d.channels.size(), channels);
        }
        // Sélection › Plage de couleurs… : Tons clairs sur un document blanc → tout est sélectionné
        {
            s->deselect();
            s->setActiveLayer(0);
            whenDialog(QStringLiteral("Plage de couleurs"), [](QDialog* dlg) {
                auto* select = dlg->findChild<QComboBox*>(QStringLiteral("rangeSelect"));
                if (qEnvironmentVariableIsSet("IMAGINE_CAPTURES"))
                    dlg->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/plage-de-couleurs.png"));
                select->setCurrentIndex(select->findText(QStringLiteral("Tons clairs")));
                dlg->accept();
            });
            w.command(QStringLiteral("select.colorRange"))->trigger();
            QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Plage de couleurs"));
            QCOMPARE(int(d.selection().at(39, 39)), 255);
            s->deselect();
        }
        // Calque › Renommer le calque… : le nom passe en édition dans le panneau Calques
        s->setActiveLayer(1);
        w.command(QStringLiteral("layer.renameLayer"))->trigger();
        QListWidget* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QTRY_VERIFY(list->isPersistentEditorOpen(list->currentItem()) || list->findChild<QLineEdit*>());
    }

    // Le nom tapé est gardé quand un clic sur un autre onglet cache le panneau Calques (PhotoCraft #28439)
    void typedLayerNameKeptByPanelTab()
    {
        MainWindow w;
        w.resize(1500, 950);
        w.show();
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        Session* s = w.newDocument(64, 64, true)->session();
        s->addLayer();
        ads::CDockWidget* dock = w.findChild<ads::CDockWidget*>(QStringLiteral("layers"));
        QVERIFY(dock && dock->dockAreaWidget() && dock->dockAreaWidget()->openDockWidgetsCount() > 1);
        dock->setAsCurrentTab();
        ads::CDockWidget* other = nullptr;
        for (ads::CDockWidget* one : dock->dockAreaWidget()->openedDockWidgets())
            if (one != dock) other = one;
        QApplication::processEvents();
        w.command(QStringLiteral("layer.renameLayer"))->trigger();
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QTRY_VERIFY(list->findChild<QLineEdit*>());
        auto* field = list->findChild<QLineEdit*>();
        QTRY_VERIFY(field->isVisible() && field->hasFocus());
        field->selectAll();
        QTest::keyClicks(field, QStringLiteral("Fond du ciel"));
        QTest::mouseClick(other->tabWidget(), Qt::LeftButton);
        QTRY_VERIFY(other->isCurrentTab());
        QTRY_COMPARE(s->doc().activeLayer()->name, std::string("Fond du ciel"));
    }

    void viewCommands()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        Session* s = canvas->session();
        // Taille d'impression : 72 ppp à l'écran pour un document à 144 ppp → 50 %
        s->doc().resolution = 144;
        w.command(QStringLiteral("view.printSize"))->trigger();
        QCOMPARE(canvas->zoom(), 0.5);
        w.command(QStringLiteral("view.actualSize"))->trigger();
        QVERIFY(canvas->zoom() > 0);
        // Ajuster le ou les calques à l'écran : un calque de 10 × 10 remplit la vue
        s->addLayer();
        s->combineSelection(img::Mask::rect(200, 100, {20, 20, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(s->fill({255, 0, 0, 255}, {}, QStringLiteral("Remplir")));
        s->deselect();
        w.command(QStringLiteral("view.fitLayersOnScreen"))->trigger();
        QVERIFY(canvas->zoom() > 10);
        // Grisé sans calque choisi (PhotoCraft #32389)
        {
            const int layer = s->doc().active();
            s->deselectLayers();
            QTRY_VERIFY(!w.command(QStringLiteral("view.fitLayersOnScreen"))->isEnabled());
            s->setActiveLayer(layer);
            QTRY_VERIFY(w.command(QStringLiteral("view.fitLayersOnScreen"))->isEnabled());
        }
        // Afficher › Grille de pixels, Contours de la sélection, Contours du calque : des cases à cocher
        for (const char* id : {"view.show.pixelGrid", "view.show.selectionEdges", "view.show.layerEdges"}) {
            QAction* a = w.command(QLatin1String(id));
            const bool edges = QLatin1String(id) == QLatin1String("view.show.selectionEdges"); // grisés sans sélection (PhotoCraft #18528)
            QCOMPARE(a->isEnabled(), !edges || canvas->session()->doc().hasSelection());
            QVERIFY(a->isCheckable());
        }
        QVERIFY(w.command(QStringLiteral("view.show.pixelGrid"))->isChecked());
        QVERIFY(!w.command(QStringLiteral("view.show.layerEdges"))->isChecked());
        // Grille de pixels et Aperçu de la forme : sans ligne de menu dans PhotoCraft, la commande et son raccourci restent
        for (const char* id : {"view.show.pixelGrid", "view.show.brushPreview", "type.convertToPointText", "type.replaceAllMissingFonts"}) {
            QAction* a = w.command(QLatin1String(id));
            QVERIFY(a && w.actions().contains(a));
            for (QObject* o : a->associatedObjects()) QVERIFY(!qobject_cast<QMenu*>(o));
        }
        // Afficher › Aucun : tous les extras masqués, grille de pixels comprise (PhotoCraft #18527) ; l'état enregistré est
        // remis ensuite pour les autres tests
        QHash<QAction*, bool> shown;
        for (const char* id : {"view.show.layerEdges", "view.show.selectionEdges", "view.show.targetPath", "view.show.grid", "view.show.guides", "view.show.canvasGuides", "view.show.artboardGuides", "view.show.artboardNames", "view.show.count", "view.show.smartGuides", "view.show.slices", "view.show.notes", "view.show.patternPreviewTileBounds", "view.show.mesh", "view.show.editPins", "view.show.all", "view.show.none", "view.show.showExtrasOptions", "view.show.pixelGrid", "view.show.brushPreview"})
            if (QAction* a = w.command(QLatin1String(id)); a && a->isCheckable()) shown.insert(a, a->isChecked());
        w.command(QStringLiteral("view.show.all"))->trigger();
        QVERIFY(w.command(QStringLiteral("view.show.grid"))->isChecked() && !w.command(QStringLiteral("view.show.slices"))->isChecked());
        // Tout n'a plus rien à afficher : grisé ; un élément masqué le rend (PhotoCraft #25186)
        QVERIFY(!w.command(QStringLiteral("view.show.all"))->isEnabled() && w.command(QStringLiteral("view.show.none"))->isEnabled());
        w.command(QStringLiteral("view.show.grid"))->trigger();
        QVERIFY(w.command(QStringLiteral("view.show.all"))->isEnabled());
        w.command(QStringLiteral("view.show.none"))->trigger();
        QVERIFY(!w.command(QStringLiteral("view.show.none"))->isEnabled() && w.command(QStringLiteral("view.show.all"))->isEnabled());
        for (const char* id : {"view.show.grid", "view.show.guides", "view.show.pixelGrid", "view.show.selectionEdges", "view.show.notes"})
            QVERIFY2(!w.command(QLatin1String(id))->isChecked(), id);
        for (auto it = shown.cbegin(); it != shown.cend(); ++it)
            if (it.key()->isChecked() != it.value()) it.key()->setChecked(it.value()); // même grisé
        w.command(QStringLiteral("view.show.layerEdges"))->trigger();
        canvas->repaint(); // dessine le contour du calque et la grille de pixels sans erreur
    }

    void patternPreview()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, false);
        Session* s = canvas->session();
        s->addLayer();
        img::Layer& l = *s->doc().activeLayer();
        l.pixels.fillRect({-l.x, -l.y, 10, 10}, {255, 0, 0, 255});
        emit s->pixelsChanged(QRect(0, 0, 100, 60));
        QAction* pattern = w.command(QStringLiteral("view.patternPreview"));
        QVERIFY(pattern->isEnabled() && !pattern->isChecked());
        // Point de la vue d'un point du document
        const auto toView = [&](QPointF doc) {
            const QPointF o = canvas->toDoc(QPointF(0, 0)), one = canvas->toDoc(QPointF(1, 0));
            const double zoom = 1 / (one.x() - o.x());
            return ((doc - o) * zoom).toPoint();
        };
        const auto colourAt = [&](QPointF doc) {
            QApplication::processEvents();
            const QImage img = canvasView(canvas);
            const QPoint p = toView(doc);
            return QRect(QPoint(0, 0), img.size()).contains(p) ? img.pixelColor(p) : QColor();
        };
        QVERIFY(colourAt({105, 5}) != QColor(255, 0, 0)); // hors du document : le fond
        pattern->trigger();
        QVERIFY(pattern->isChecked());
        QCOMPARE(colourAt({105, 5}), QColor(255, 0, 0)); // la copie de droite montre le coin rouge
        QCOMPARE(colourAt({5, 65}), QColor(255, 0, 0));  // et celle du dessous
        // Limites des carreaux : le cadre bleu d'un pixel d'écran sur la première colonne du document, par document ;
        // Afficher › Aucun et Tout le masquent et le montrent (PhotoCraft)
        QAction* tiles = w.command(QStringLiteral("view.show.patternPreviewTileBounds"));
        QVERIFY(tiles->isEnabled() && tiles->isChecked());
        const QColor tileBlue(85, 142, 240); // bleu clair de Photoshop (PhotoCraft #18315)
        QCOMPARE(colourAt({0, 30}), tileBlue);
        QVERIFY(colourAt({50, 30}) != tileBlue);
        tiles->trigger();
        QVERIFY(!tiles->isChecked());
        QVERIFY(colourAt({0, 30}) != tileBlue);
        w.command(QStringLiteral("view.show.all"))->trigger();
        QApplication::processEvents();
        QVERIFY(tiles->isChecked());
        QCOMPARE(colourAt({0, 30}), tileBlue);
        // Aucun décoche aussi des réglages retenus dans les préférences (Modifier les épingles…) : remis ensuite
        std::vector<std::pair<QAction*, bool>> shown;
        for (QAction* a : w.findChildren<QAction*>())
            if (a->isCheckable() && a != tiles) shown.emplace_back(a, a->isChecked());
        w.command(QStringLiteral("view.show.none"))->trigger();
        QApplication::processEvents();
        QVERIFY(!tiles->isChecked());
        // Aucun reste offert tant que le cadre des carreaux est montré, même seul (PhotoCraft)
        QVERIFY(!w.command(QStringLiteral("view.show.none"))->isEnabled());
        tiles->trigger();
        QVERIFY(tiles->isChecked());
        QTRY_VERIFY(w.command(QStringLiteral("view.show.none"))->isEnabled());
        w.command(QStringLiteral("view.show.none"))->trigger();
        QVERIFY(!tiles->isChecked());
        for (const auto& [a, on] : shown)
            if (a->isChecked() != on) a->setChecked(on);
        tiles->trigger();
        QVERIFY(tiles->isChecked() && w.command(QStringLiteral("view.extras"))->isChecked());
        // Un déplacement fait revenir les pixels par le bord opposé ; le calque garde sa position
        QVERIFY(s->wrapMoves());
        s->moveActiveLayerBy(-5, 0);
        QCOMPARE(s->doc().activeLayer()->pixelAt(97, 5).r, uint8_t(255));
        QCOMPARE(s->doc().activeLayer()->pixelAt(2, 5).r, uint8_t(255));
        QCOMPARE(s->doc().activeLayer()->x, l.x);
        // Un nouveau document hérite du réglage ; le décocher arrête la répétition
        CanvasWidget* other = w.newDocument(40, 40, true);
        QVERIFY(other->patternPreview() && other->session()->wrapMoves());
        QApplication::processEvents();
        QVERIFY(tiles->isChecked()); // le choix d'un document neuf
        pattern->trigger();
        QVERIFY(!other->patternPreview() && !other->session()->wrapMoves());
        QApplication::processEvents();
        QVERIFY(!tiles->isEnabled()); // rien à montrer sans l'Aperçu du motif
        // Chaque document garde le sien, retrouvé avec son onglet (PhotoCraft #32397)
        QVERIFY(canvas->patternPreview() && s->wrapMoves());
        w.command(QStringLiteral("window.previousDocument"))->trigger();
        QCOMPARE(w.currentCanvas(), canvas);
        QTRY_VERIFY(pattern->isChecked() && tiles->isEnabled());
        w.command(QStringLiteral("window.nextDocument"))->trigger();
        QCOMPARE(w.currentCanvas(), other);
        QTRY_VERIFY(!pattern->isChecked());

        // Grisé devant des plans de travail ; déjà en marche, il s'éteint encore (PhotoCraft #32399)
        Session* boards = other->session();
        QVERIFY(boards->makeArtboard({0, 0, 40, 40}, QStringLiteral("Plan")) >= 0);
        QTRY_VERIFY(!pattern->isEnabled());
        boards->undo();
        QTRY_VERIFY(pattern->isEnabled());
        pattern->trigger();
        boards->redo();
        QCoreApplication::processEvents();
        QVERIFY(pattern->isEnabled() && pattern->isChecked());
        pattern->trigger();
        QTRY_VERIFY(!pattern->isEnabled());
        QVERIFY(!other->patternPreview());
    }

    // Masquer les calques : grisé sur un Arrière-plan seul et visible (PhotoCraft #30569)
    void hideLoneBackground()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(40, 40, true)->session();
        QAction* hide = w.command(QStringLiteral("layer.hideLayers"));
        QTRY_VERIFY(!hide->isEnabled());
        s->setLayerVisible(0, false);
        QTRY_VERIFY(hide->isEnabled());
        QCOMPARE(hide->text(), QStringLiteral("Afficher les calques"));
        s->setLayerVisible(0, true);
        QTRY_VERIFY(!hide->isEnabled());
        s->addLayer();
        QTRY_VERIFY(hide->isEnabled());
        s->undo();
        s->layerFromBackground(QStringLiteral("Calque 0"));
        QTRY_VERIFY(hide->isEnabled()); // un calque ordinaire seul se masque
    }

    // Pages de Paramètres de forme utiles à l'outil, cadres polygonaux pleins, Seuil rétabli
    void toolSpecificPages()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, false);
        Session* s = canvas->session();
        // La Gomme : deux pages grisées en Pinceau, trois en Crayon, toutes en Carré ; les réglages restent
        w.setTool(Tool::Eraser);
        w.tools().eraser.wetEdges = w.tools().eraser.buildUp = true;
        auto* panel = w.findChild<BrushSettingsPanel*>();
        auto* sections = panel->findChild<QListWidget*>(QStringLiteral("brushSettingsSections"));
        auto* pages = panel->findChild<QStackedWidget*>(QStringLiteral("brushSettingsPages"));
        const auto live = [&](int i) { return bool(sections->item(i)->flags() & Qt::ItemIsEnabled); };
        const auto checked = [&](int i) { return sections->item(i)->checkState() == Qt::Checked; };
        const auto mode = [&](EraserMode m) {
            w.tools().eraserMode = m;
            panel->refresh();
        };
        mode(EraserMode::Brush);
        QVERIFY(live(0) && !live(5) && !live(9) && live(10) && checked(9) && checked(10) && pages->isEnabled());
        panel->showSection(5);
        mode(EraserMode::Pencil);
        QVERIFY(live(0) && live(1) && !live(5) && !live(9) && !live(10));
        QVERIFY(checked(9) && !checked(10) && !pages->isEnabled());
        panel->showSection(0);
        QVERIFY(pages->isEnabled());
        mode(EraserMode::Block);
        for (int i = 0; i < sections->count(); ++i) QVERIFY(!live(i));
        QVERIFY(!checked(9) && !checked(10) && !pages->isEnabled());
        QVERIFY(w.tools().eraser.wetEdges && w.tools().eraser.buildUp);
        // En Carré, la taille et le pas des deux pointes n'ont pas de valeur ; ils reviennent avec les autres modes
        w.tools().eraser.size = 37;
        w.tools().eraser.spacing = 0.4f;
        w.tools().eraser.dualBrush.size = 23;
        w.tools().eraser.dualBrush.spacing = 0.6f;
        const std::pair<const char*, QString> fields[] = {
            {"tipSize", QStringLiteral("37 px")}, {"tipSpacing", QStringLiteral("40 %")}, {"dualSize", QStringLiteral("23 px")}, {"dualSpacing", QStringLiteral("60 %")}};
        for (const EraserMode m : {EraserMode::Brush, EraserMode::Block, EraserMode::Pencil}) {
            mode(m);
            for (const auto& [name, text] : fields) {
                const auto* field = panel->findChild<QSpinBox*>(QLatin1String(name));
                const auto* track = field->parentWidget()->findChild<ScaledSlider*>();
                QCOMPARE(field->text().trimmed(), m == EraserMode::Block ? QString() : text);
                QCOMPARE(track->blank(), m == EraserMode::Block);
            }
        }
        QVERIFY(w.tools().eraser.size == 37 && w.tools().eraser.spacing == 0.4f && w.tools().eraser.dualBrush.size == 23);
        mode(EraserMode::Block);
        w.setTool(Tool::Brush);
        QVERIFY(!panel->findChild<QSpinBox*>(QStringLiteral("tipSize"))->text().trimmed().isEmpty());
        w.setTool(Tool::Eraser);
        // Mode corde tendue : les deux rattrapages sont grisés et gardent leur coche ; sans lissage, les quatre options le sont
        w.setTool(Tool::Brush);
        auto& smoothing = w.tools().brush.smoothing;
        smoothing = {.enabled = true, .amount = 0.5f, .pulledString = false, .catchUp = true, .catchUpOnEnd = false};
        w.setTool(Tool::Pencil);
        w.setTool(Tool::Brush);
        QToolButton* gear = nullptr;
        for (auto* b : w.findChildren<QToolButton*>(QStringLiteral("smoothingOptions")))
            if (b->isVisible()) gear = b;
        QVERIFY(gear && gear->menu()->actions().size() == 4);
        const auto rows = gear->menu()->actions();
        for (const bool pulled : {true, false}) {
            rows[0]->trigger();
            QCOMPARE(smoothing.pulledString, pulled);
            QVERIFY(rows[0]->isEnabled() && rows[1]->isEnabled() != pulled && rows[2]->isEnabled() != pulled && rows[3]->isEnabled());
            QVERIFY(rows[1]->isChecked() && !rows[2]->isChecked() && smoothing.catchUp && !smoothing.catchUpOnEnd);
        }
        gear->parentWidget()->findChild<QSpinBox*>(QStringLiteral("smoothing"))->setValue(0);
        for (const QAction* a : rows) QVERIFY(!a->isEnabled());
        smoothing = {};
        w.setTool(Tool::Eraser);
        mode(EraserMode::Brush);
        QVERIFY(!live(9) && checked(9) && checked(10) && pages->isEnabled());
        w.setTool(Tool::MixerBrush);
        panel->refresh();
        QVERIFY(live(1) && live(10) && !live(5) && !live(8) && !live(9));
        // Un cadre triangulaire ou polygonal remplit sa boîte
        for (int sides : {3, 5, 6}) {
            w.tools().frame.s.sides = sides;
            w.tools().frame.s.starIndent = 0;
            w.tools().frame.radius = 0;
            const auto box = ToolState::shapePath(Tool::Polygon, w.tools().frameShapeSettings(), 10, 20, 200, 120).controlBounds();
            QVERIFY(box);
            QVERIFY(std::abs((*box)[0] - 10) < 1e-6 && std::abs((*box)[1] - 20) < 1e-6 && std::abs((*box)[2] - 210) < 1e-6 && std::abs((*box)[3] - 140) < 1e-6);
        }
        // Seuil et Isohélie : « état précédent » se grise après Rétablir, puis revient au changement suivant
        for (const auto kind : {img::Adjustment::Kind::Threshold, img::Adjustment::Kind::Posterize}) {
            img::Adjustment a{.kind = kind};
            const img::Adjustment neutral = a;
            int img::Adjustment::*const value = kind == img::Adjustment::Kind::Threshold ? &img::Adjustment::threshold : &img::Adjustment::levels;
            a.*value = 60;
            s->newAdjustmentLayer(a, QStringLiteral("Réglage 1"), QStringLiteral("Réglage"));
            const int layer = s->doc().active();
            const auto enabled = [&](const char* name) {
                auto* b = w.findChild<QToolButton*>(QLatin1String(name));
                return b && b->isEnabled();
            };
            QTRY_VERIFY(w.findChild<QToolButton*>(QStringLiteral("adjustReset")));
            QTRY_VERIFY(!enabled("adjustPrevious") && enabled("adjustReset"));
            w.findChild<QToolButton*>(QStringLiteral("adjustReset"))->click();
            QCOMPARE((*s->doc().layer(layer).adjustment).*value, neutral.*value);
            QTRY_VERIFY(!enabled("adjustReset"));
            QVERIFY(!enabled("adjustPrevious"));
            img::Adjustment b = neutral;
            b.*value = 200;
            s->setLayerAdjustment(layer, b);
            s->commit(QStringLiteral("Réglage"));
            QTRY_VERIFY(enabled("adjustPrevious") && enabled("adjustReset"));
        }
    }

    // Boîtes de réglage : choix retenus et niveaux 16 bits ; arrière-plan déplacé en Couleurs indexées ; BMP à 0 plan
    void rememberedAdjustments()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true); // Correction sélective refuse un calque vide
        Session* s = canvas->session();
        const auto withDialog = [&](const char* id, std::function<void(QDialog*)> act) {
            bool seen = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                seen = true;
                act(dlg);
            });
            w.command(QLatin1String(id))->trigger();
            QVERIFY(seen);
        };
        const char* selective = "image.adjustments.selectiveColor";
        withDialog(selective, [](QDialog* d) {
            QVERIFY(!d->findChild<QRadioButton*>(QStringLiteral("absolute"))->isChecked());
            QVERIFY(d->findChild<QCheckBox*>(QStringLiteral("preview"))->isChecked());
            d->findChild<QRadioButton*>(QStringLiteral("absolute"))->setChecked(true);
            d->reject(); // Annuler ne retient pas la méthode
        });
        withDialog(selective, [](QDialog* d) {
            QVERIFY(!d->findChild<QRadioButton*>(QStringLiteral("absolute"))->isChecked());
            d->findChild<QRadioButton*>(QStringLiteral("absolute"))->setChecked(true);
            d->findChild<QCheckBox*>(QStringLiteral("preview"))->setChecked(false);
            d->findChild<QComboBox*>(QStringLiteral("colors"))->setCurrentIndex(3);
            d->accept();
        });
        withDialog(selective, [](QDialog* d) {
            QVERIFY(d->findChild<QRadioButton*>(QStringLiteral("absolute"))->isChecked());
            QCOMPARE(d->findChild<QComboBox*>(QStringLiteral("colors"))->currentIndex(), 0); // toujours les Rouges
            auto* preview = d->findChild<QCheckBox*>(QStringLiteral("preview"));
            QVERIFY(!preview->isChecked());
            preview->setChecked(true);
            for (auto* r : d->findChildren<QRadioButton*>())
                if (r->objectName() != QLatin1String("absolute")) r->setChecked(true);
            d->accept();
        });
        // Correspondance de la couleur : les cases de sélection du dernier OK, pas celles d'une annulation
        {
            const char* match = "image.adjustments.matchColor";
            const auto box = [](QDialog* d, const char* name) { return d->findChild<QCheckBox*>(QLatin1String(name)); };
            s->doc().setSelection(img::Mask::rect(60, 40, {0, 0, 20, 20}));
            const auto pick = [](QDialog* d, int i) { d->findChild<QComboBox*>(QStringLiteral("source"))->setCurrentIndex(i); };
            const auto shows = [&](QDialog* d, bool enabled, bool source, bool target) {
                return box(d, "matchSourceSelection")->isEnabled() == enabled && box(d, "matchTargetSelection")->isEnabled() == enabled &&
                       box(d, "matchSourceSelection")->isChecked() == source && box(d, "matchTargetSelection")->isChecked() == target;
            };
            // Source et cible sélectionnées : cochées d'office ; sans source, grisées mais cochées
            withDialog(match, [&](QDialog* d) {
                QVERIFY(shows(d, false, true, true));
                pick(d, 1);
                QVERIFY(shows(d, true, true, true));
                box(d, "matchTargetSelection")->setChecked(false);
                pick(d, 0);
                pick(d, 1);
                QVERIFY(shows(d, true, true, false)); // une case touchée garde son choix
                d->accept();
            });
            QVERIFY(QSettings().value(QStringLiteral("dialogs/matchSourceSelection")).toBool());
            QVERIFY(!QSettings().value(QStringLiteral("dialogs/matchTargetSelection")).toBool());
            QSettings().setValue(QStringLiteral("dialogs/matchSourceSelection"), false);
            // Cible sans sélection, un autre document sélectionné : le choix du dernier OK, pas celui d'une annulation
            w.newDocument(20, 20, false);
            for (const bool ok : {false, true}) {
                withDialog(match, [&](QDialog* d) {
                    QVERIFY(shows(d, false, false, false));
                    pick(d, 1);
                    QVERIFY(shows(d, true, false, false));
                    box(d, "matchTargetSelection")->setChecked(true);
                    ok ? d->accept() : d->reject();
                });
            }
            withDialog(match, [&](QDialog* d) {
                pick(d, 1);
                QVERIFY(shows(d, true, false, true));
                box(d, "matchTargetSelection")->setChecked(false);
                d->accept();
            });
            s->deselect();
            withDialog(match, [&](QDialog* d) {
                pick(d, 1);
                QVERIFY(shows(d, false, false, false)); // aucune sélection nulle part
                d->reject();
            });
            w.findChild<QTabWidget*>()->setCurrentIndex(0);
            QCOMPARE(w.currentSession(), s);
        }
        // Courbes : 0 à 255 en 8 bits, 0 à 32768 en 16 bits
        const auto levels = [&] {
            int top = 0;
            withDialog("image.adjustments.curves", [&](QDialog* d) {
                top = d->findChild<QSpinBox*>(QStringLiteral("curveInput"))->maximum();
                QCOMPARE(d->findChild<QSpinBox*>(QStringLiteral("curveOutput"))->maximum(), top);
                d->reject();
            });
            return top;
        };
        QCOMPARE(levels(), 255);
        {
            img::Document deep(40, 30);
            deep.color.format.sample = img::SampleType::U16;
            deep.addLayer("Fond");
            deep.layer(0).pixels.fillRect(deep.bounds(), {54, 94, 139, 255});
            s->replaceColors(std::move(deep), QStringLiteral("Mode"));
        }
        QCOMPARE(levels(), 32768);
        // Arrière-plan : il se déplace en Couleurs indexées et découvre du blanc ; en RVB il reste en place
        for (const auto mode : {img::ColorMode::Rgb, img::ColorMode::Indexed}) {
            img::Document doc(40, 30);
            doc.color.format = {mode, img::SampleType::U8};
            doc.addLayer("Arrière-plan");
            doc.layer(0).background = true;
            doc.layer(0).pixels.fillRect(doc.bounds(), {0, 0, 0, 255});
            Session moved(std::move(doc), QStringLiteral("Ouvrir"));
            const bool free = mode == img::ColorMode::Indexed;
            QCOMPARE(moved.doc().moveLocked(0), !free);
            QCOMPARE(moved.layerAt({5, 5}, false, Session::LayerPick::Movable), free ? 0 : -1);
            moved.moveActiveLayerBy(10, 0);
            if (free) moved.commitMove(QStringLiteral("Déplacement"));
            QCOMPARE(moved.render().pixelColor(3, 3), QColor(free ? Qt::white : Qt::black));
            QCOMPARE(moved.render().pixelColor(20, 3), QColor(Qt::black));
            moved.doc().layer(0).locks |= img::LockAll;
            QVERIFY(moved.doc().moveLocked(0));
        }
        // BMP dont l'en-tête annonce 0 plan
        QTemporaryDir dir;
        QByteArray bytes;
        {
            QBuffer out(&bytes);
            out.open(QIODevice::WriteOnly);
            QImage red(6, 4, QImage::Format_RGB32);
            red.fill(QColor(200, 10, 20));
            QVERIFY(red.save(&out, "BMP"));
        }
        QCOMPARE(int(bytes[26]), 1);
        bytes[26] = 0;
        const QString path = dir.filePath(QStringLiteral("plan.bmp"));
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size());
        }
        QVERIFY(w.openFile(path));
        QCOMPARE(w.currentSession()->render().pixelColor(2, 2), QColor(200, 10, 20));
    }

    // Propriétés suit la boîte d'une Transformation manuelle ouverte sur un seul calque de pixels ou objet dynamique, glissement
    // compris ; valeurs mesurées par PhotoCraft (#17888)
    void propertiesFollowTheTransform()
    {
        MainWindow w;
        w.resize(1600, 1000);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(800, 600, true);
        QTRY_VERIFY(c->width() > 50);
        Session* s = c->session();
        w.setTool(Tool::Move);
        const auto layer = [&](QRect r) {
            s->addLayer();
            s->doc().activeLayer()->pixels.fillRect({r.x(), r.y(), r.width(), r.height()}, {200, 100, 70, 255});
            s->notifyPixels(r);
            s->commit(QStringLiteral("Remplir"));
        };
        const auto values = [&] {
            QList<double> v;
            for (const char* name : {"width", "height", "x", "y"}) {
                const auto* f = w.propertiesPanel()->field(QLatin1String(name));
                v << (f ? f->value() : -1);
            }
            return v;
        };
        const auto change = [&](const std::function<void(TransformState&)>& f) {
            f(w.tools().transform);
            emit c->transformChanged();
        };
        const QList<double> before{200, 150, 100, 100}, turned{316, 299, 67, 50};
        layer({100, 100, 200, 150});
        QTRY_COMPARE(values(), before);
        QVERIFY(c->beginTransform());
        QCOMPARE(values(), before);
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        QTest::mousePress(c, Qt::LeftButton, Qt::ShiftModifier, at(300, 250));
        for (const QPoint p : {at(320, 270), at(350, 300)}) {
            QMouseEvent move(QEvent::MouseMove, p, c->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
            QApplication::sendEvent(c, &move);
        }
        const auto live = values();
        for (int i = 0; i < 4; ++i) QVERIFY2(std::abs(live[i] - QList<double>{250, 200, 100, 100}[i]) <= 1, qPrintable(QString::number(live[i]))); // au pixel d'écran près
        QTest::mouseRelease(c, Qt::LeftButton, Qt::ShiftModifier, at(350, 300));
        QCOMPARE(values(), live);
        QVERIFY(!w.propertiesPanel()->field(QStringLiteral("width"))->isEnabled());
        change([](TransformState& t) { t.x = 225, t.y = 200, t.scaleX = 1.25, t.scaleY = 200. / 150, t.angle = 30; });
        QCOMPARE(values(), turned);
        c->cancelTransform();
        QTRY_COMPARE(values(), before);
        QVERIFY(c->beginTransform());
        change([](TransformState& t) { t.scaleX = t.scaleY = 1.25; });
        QCOMPARE(values(), (QList<double>{250, 188, 75, 81}));
        change([](TransformState& t) { t.angle = 30; });
        QCOMPARE(values(), (QList<double>{310, 288, 45, 31}));
        c->commitTransform();
        QTRY_VERIFY(!c->isTransforming());
        const img::Rect done = img::contentBounds(*s->doc().activeLayer());
        QTRY_COMPARE(values(), (QList<double>{double(done.w), double(done.h), double(done.x), double(done.y)}));
        s->undo();
        // Un masque qui cache la moitié droite : la boîte encadre aussi ce qu'il cache (PhotoCraft #28490), comme les valeurs
        img::LayerMask half(0);
        half.pixels.fillRect({0, 0, 200, 600}, {255, 255, 255, 255});
        s->doc().activeLayer()->mask = half;
        s->commit(QStringLiteral("Masque"));
        s->setEditingMask(false);
        QVERIFY(c->beginTransform());
        QCOMPARE(w.tools().transform.box, QRectF(100, 100, 200, 150));
        change([](TransformState& t) { t.x = 225, t.y = 200, t.scaleX = 1.25, t.scaleY = 200. / 150, t.angle = 30; });
        QCOMPARE(values(), turned);
        QVERIFY(w.tools().transform.makeWarp());
        change([](TransformState& t) { t.warp->mesh->points[5][0] += 40; });
        QCOMPARE(values(), turned);
        c->cancelTransform();
        QTRY_COMPARE(values(), before);
        // Quatre coins libres ; des pixels sélectionnés gardent les valeurs du calque
        layer({100, 350, 100, 100});
        QVERIFY(c->beginTransform());
        change([](TransformState& t) {
            t.makeQuad();
            (*t.quad)[2] = {250, 480};
        });
        QCOMPARE(values(), (QList<double>{150, 130, 100, 350}));
        c->cancelTransform();
        s->combineSelection(img::Mask::rect(800, 600, {120, 360, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(c->beginTransform());
        change([](TransformState& t) { t.scaleX = t.scaleY = 5; });
        QCOMPARE(values(), (QList<double>{100, 100, 100, 350}));
        c->cancelTransform();
        // Un objet dynamique bouge en entier, même avec une sélection
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        QVERIFY(c->beginTransform());
        change([](TransformState& t) { t.scaleX = t.scaleY = 2; });
        QCOMPARE(values(), (QList<double>{200, 200, 50, 300}));
        c->cancelTransform();
        // Plusieurs calques dans une boîte modifiée : le cadre des calques tels que la boîte les place, en pixels entiers,
        // glissement compris (PhotoCraft #19064)
        s->deselect();
        layer({100, 100, 100, 50});
        const int low = s->doc().active();
        layer({400, 300, 100, 100});
        const int high = s->doc().active();
        s->setLayerSelection({low, high}, high);
        const QList<double> both{400, 300, 100, 100};
        QTRY_COMPARE(values(), both);
        QVERIFY(c->beginTransform());
        QVERIFY(s->transformingMany());
        QCOMPARE(w.tools().transform.box, QRectF(100, 100, 400, 300));
        change([](TransformState& t) { t.scaleX = t.scaleY = 0.5; });
        QCOMPARE(values(), (QList<double>{200, 150, 200, 175}));
        // Un coin de la boîte qui ne porte aucun calque ne compte pas
        change([](TransformState& t) {
            t.scaleX = t.scaleY = 1;
            t.makeQuad();
            (*t.quad)[1] = {600, 0};
        });
        {
            const auto map = w.tools().transform.homography();
            QVERIFY(map);
            double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
            for (const QRectF r : {QRectF(100, 100, 100, 50), QRectF(400, 300, 100, 100)})
                for (const QPointF q : {r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()}) {
                    const auto [x, y] = map->apply(q.x(), q.y());
                    x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
                }
            QCOMPARE(values(), (QList<double>{std::round(x1) - std::round(x0), std::round(y1) - std::round(y0), std::round(x0), std::round(y0)}));
            QVERIFY(values() != (QList<double>{500, 400, 100, 0})); // le cadre de la boîte elle-même
            QVERIFY(values()[0] < 500 && values()[3] > 0);
        }
        // Une boîte retournée envoie des coins derrière son horizon : le cadre de la boîte
        change([](TransformState& t) { *t.quad = {QPointF(100, 100), QPointF(500, 100), QPointF(200, 150), QPointF(100, 450)}; });
        QCOMPARE(values(), (QList<double>{400, 350, 100, 100}));
        c->cancelTransform();
        QTRY_COMPARE(values(), both);
        QVERIFY(c->beginTransform());
        QTest::mousePress(c, Qt::LeftButton, Qt::ShiftModifier, at(500, 400));
        for (const QPoint p : {at(520, 420), at(550, 450)}) {
            QMouseEvent move(QEvent::MouseMove, p, c->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
            QApplication::sendEvent(c, &move);
        }
        const auto dragged = values();
        for (int i = 0; i < 4; ++i) QVERIFY2(std::abs(dragged[i] - QList<double>{450, 350, 100, 100}[i]) <= 1, qPrintable(QString::number(dragged[i])));
        QTest::mouseRelease(c, Qt::LeftButton, Qt::ShiftModifier, at(550, 450));
        QCOMPARE(values(), dragged);
        c->cancelTransform();
        // Un groupe montre le cadre de ses calques ; une sélection de pixels ne les limite pas
        QVERIFY(s->groupSelected(QStringLiteral("Groupe")));
        QVERIFY(s->doc().activeLayer()->group);
        for (const bool selection : {false, true}) {
            if (selection) s->combineSelection(img::Mask::rect(800, 600, {120, 110, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
            QTRY_COMPARE(values(), both);
            QVERIFY(c->beginTransform());
            QVERIFY(s->transformingMany());
            change([](TransformState& t) { t.scaleX = t.scaleY = 0.5; });
            QCOMPARE(values(), (QList<double>{200, 150, 200, 175}));
            c->cancelTransform();
        }
        // Les mêmes calques choisis eux-mêmes sont limités à la sélection : seul le premier y a des pixels, et la boîte entoure
        // les deux calques entiers (PhotoCraft #25373)
        s->setLayerSelection({low, high}, high);
        QVERIFY(c->beginTransform());
        QCOMPARE(w.tools().transform.box, QRectF(100, 100, 400, 300));
        change([](TransformState& t) { t.scaleX = t.scaleY = 2; });
        QCOMPARE(values(), (QList<double>{40, 40, -60, -30}));
        c->cancelTransform();
    }

    // Plusieurs calques choisis et une sélection de pixels : la boîte entoure les calques entiers (PhotoCraft #25373), seuls les pixels choisis de
    // chacun bougent, et la sélection les suit une fois ; un texte et un groupe bougent entiers
    // (PhotoCraft multi_tests.rs, transform_undo_tests.rs)
    void severalLayersFollowTheSelection()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(200, 200, true);
        QTRY_VERIFY(c->width() > 50);
        Session* s = c->session();
        img::Document& d = s->doc();
        TransformState& t = w.tools().transform;
        const auto layer = [&](img::Rect r, img::Rgba8 color) {
            s->addLayer();
            d.activeLayer()->pixels.fillRect(r, color);
            s->notifyPixels(QRect(0, 0, 200, 200));
            s->commit(QStringLiteral("Remplir"));
            return d.active();
        };
        const int red = layer({10, 10, 40, 20}, {255, 0, 0, 255});
        const int blue = layer({10, 40, 40, 20}, {0, 0, 255, 255});
        // Un masque lié tout blanc sauf un carré : sa partie choisie suit
        img::LayerMask mask(255);
        mask.pixels.fillRect({12, 42, 4, 4}, {0, 0, 0, 255});
        d.layer(blue).mask = mask;
        s->commit(QStringLiteral("Masque"));
        s->setEditingMask(false);
        s->combineSelection(img::Mask::rect(200, 200, {0, 0, 30, 200}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        s->setLayerSelection({red, blue}, blue);
        const auto alpha = [&](const img::Document& doc, int i, int x, int y) { return int(doc.layer(i).pixelAt(x, y).a); };
        const auto moved = [&](const img::Document& doc) {
            return img::contentBounds(doc.layer(red)) == img::Rect{10, 10, 40, 120} && alpha(doc, red, 20, 15) == 0 && alpha(doc, red, 40, 15) == 255 &&
                   alpha(doc, red, 20, 115) == 255 && alpha(doc, red, 40, 115) == 0 && alpha(doc, blue, 20, 45) == 0 && alpha(doc, blue, 40, 45) == 255 &&
                   alpha(doc, blue, 20, 145) == 255 && doc.layer(blue).mask->value(13, 143) == 0 && doc.layer(blue).mask->value(13, 43) == 255;
        };
        const int before = s->history().index();
        const QImage start = s->render();
        QVERIFY(c->beginTransform());
        QCOMPARE(t.box, QRectF(10, 10, 40, 50));
        QVERIFY(s->transformingSelection());
        t.y += 100;
        emit c->transformChanged();
        QVERIFY(moved(s->maskedTransformPreview(img::homographyOf(t.matrix()), t.method, nullptr)));
        c->commitTransform();
        QVERIFY(moved(d));
        QCOMPARE(s->history().index(), before + 1);
        QVERIFY(d.selection().bounds() == (img::Rect{0, 100, 30, 100}));
        s->undo();
        QCOMPARE(s->render(), start);
        QVERIFY(d.selection().bounds() == (img::Rect{0, 0, 30, 200}));
        s->setLayerSelection({red, blue}, blue); // annuler ne rend que le calque actif
        // Annulée, rien ne change ; en quatre coins libres, la même partie
        QVERIFY(c->beginTransform());
        t.y += 100;
        c->cancelTransform();
        QCOMPARE(s->render(), start);
        QCOMPARE(s->history().index(), before);
        QVERIFY(c->beginTransform());
        t.makeQuad();
        for (QPointF& p : *t.quad) p.ry() += 100;
        (*t.quad)[2].rx() += 0.001;
        emit c->transformChanged();
        c->commitTransform();
        QCOMPARE((QList<int>{alpha(d, red, 20, 15), alpha(d, red, 40, 15), alpha(d, red, 20, 115), alpha(d, red, 40, 115)}), (QList<int>{0, 255, 255, 0}));
        s->undo();
        s->setLayerSelection({red, blue}, blue);
        // Une symétrie, autour du centre de la sélection
        s->turnLayer(img::Turn::FlipVertical);
        QVERIFY(alpha(d, red, 20, 15) == 0 && alpha(d, red, 40, 15) == 255 && alpha(d, red, 20, 185) == 255 && alpha(d, red, 20, 169) == 0);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Symétrie axe vertical"));
        QVERIFY(d.selection().bounds() == (img::Rect{0, 0, 30, 200}));
        s->undo();
        s->setLayerSelection({red, blue}, blue);
        // Une sélection hors des calques n'a rien à transformer
        s->combineSelection(img::Mask::rect(200, 200, {100, 100, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(!s->beginTransform());
        // Un objet dynamique avec un calque de pixels : lui bouge entier
        s->setLayerSelection({blue}, blue);
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        const int object = d.active();
        s->combineSelection(img::Mask::rect(200, 200, {0, 0, 30, 200}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        s->setLayerSelection({red, object}, object);
        QVERIFY(s->limitedBySelection(red) && !s->limitedBySelection(object));
        QVERIFY(c->beginTransform());
        QCOMPARE(t.box, QRectF(10, 10, 40, 50));
        t.x += 100;
        emit c->transformChanged();
        c->commitTransform();
        QVERIFY(img::contentBounds(d.layer(object)).x == 110 && alpha(d, red, 40, 15) == 255 && alpha(d, red, 115, 15) == 255 && alpha(d, red, 20, 15) == 0);
        s->undo();
        // Dans un groupe choisi, les calques bougent entiers et la sélection reste
        s->setLayerSelection({red, object}, object);
        QVERIFY(s->groupSelected(QStringLiteral("Groupe")));
        QVERIFY(c->beginTransform());
        QVERIFY(!s->transformingSelection());
        t.x += 100;
        emit c->transformChanged();
        c->commitTransform();
        QVERIFY(d.selection().bounds() == (img::Rect{0, 0, 30, 200}));
        QVERIFY(img::contentBounds(d.layer(red)) == (img::Rect{110, 10, 40, 20}));
    }

    // Multicouche : l'image est dans les encres, l'arrière-plan se déplace avec elles (PhotoCraft #25413)
    void multichannelBackgroundMove()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({20, 10, 10, 10}, {0, 0, 0, 255});
        img::convertToMultichannel(d, {"Cyan", "Magenta", "Jaune", "Noir", "Alpha"}, "Arrière-plan");
        img::AlphaChannel alpha;
        alpha.name = "Alpha 1";
        alpha.plane = img::LayerMask(255); // blanche : sans encre
        alpha.plane.pixels.fillRect({0, 0, 5, 5}, {0, 0, 0, 255});
        d.channels.push_back(alpha);
        s->notifyPixels(QRect(0, 0, 60, 40));
        s->commit(QStringLiteral("Multicouche"));
        QCOMPARE(d.channels.size(), size_t(4));
        // L'onglet nomme la première encre, « … » pour les autres (PhotoCraft #28473)
        {
            const auto* tabs = w.findChild<QTabWidget*>(QStringLiteral("documentTabs"));
            QTRY_VERIFY2(tabs->tabText(tabs->currentIndex()).contains(QStringLiteral("Cyan/8…")), qPrintable(tabs->tabText(tabs->currentIndex())));
        }
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = false;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF from, QPointF to, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(from.x(), from.y()));
            for (const double t : {0.5, 1.0}) {
                const QPointF p = at(from.x() + (to.x() - from.x()) * t, from.y() + (to.y() - from.y()) * t);
                QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(to.x(), to.y()));
        };
        const auto dark = [&](int x, int y) { return s->render().pixelColor(x, y).lightness() < 120; };
        const auto label = [&] { return s->history().label(s->history().index()); };
        QVERIFY(dark(22, 12) && !dark(40, 22));
        const int states = s->history().count();
        drag({5.5, 30.5}, {23.5, 40.5});
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(label(), QStringLiteral("Déplacement"));
        QVERIFY(dark(38, 20) && dark(47, 29) && !dark(37, 20) && !dark(48, 29) && !dark(22, 12) && dark(2, 2));
        QCOMPARE(int(d.channels[3].plane.value(2, 2)), 0); // la couche alpha reste
        s->undo();
        QVERIFY(dark(22, 12) && !dark(40, 22));
        // Alt copierait l'arrière-plan vide ; une encre, la couche alpha ou le Masque ciblé le garde en place
        QSignalSpy refused(canvas, &CanvasWidget::message);
        const auto stays = [&](Qt::KeyboardModifiers mods = {}) {
            refused.clear();
            const int at0 = s->history().index();
            drag({5.5, 30.5}, {23.5, 40.5}, mods);
            return refused.size() == 1 && s->history().index() == at0 && d.layerCount() == 1 && !dark(40, 22);
        };
        QVERIFY(stays(Qt::AltModifier));
        for (const int channel : {0, 3}) {
            s->selectChannel(img::alphaBase(d) + channel, true);
            QVERIFY(stays());
            s->moveActiveLayerBy(5, 0);
            QCOMPARE(int(d.channels[0].plane.value(22, 12)), 255);
        }
        s->selectChannel(-1, false);
        s->toggleQuickMask();
        QVERIFY(s->moveLocked(0));
        s->toggleQuickMask();
        QVERIFY(!s->moveLocked(0));
        // La sélection automatique prend l'arrière-plan partout sur l'image ; Tout verrouiller le retient
        QVERIFY(s->layerAt({3, 3}, false, Session::LayerPick::Movable) == 0 && s->layerAt({70, 3}, false, Session::LayerPick::Movable) == -1);
        w.tools().move.autoSelect = true;
        drag({5.5, 30.5}, {23.5, 30.5});
        QVERIFY(dark(40, 12) && !dark(22, 12));
        s->undo();
        d.layer(0).locks |= img::LockAll;
        QVERIFY(s->moveLocked(0) && s->layerAt({3, 3}, false, Session::LayerPick::Movable) == -1);
        d.layer(0).locks &= uint8_t(~img::LockAll);
        // Une encre pleine jusqu'au-delà de l'image découvre du papier, dans les deux sens ; en boucle, rien ne se perd
        d.channels[0].plane = img::LayerMask(255);
        s->moveActiveLayerBy(10, 0);
        QVERIFY(d.channels[0].plane.value(3, 5) == 0 && d.channels[0].plane.value(30, 5) == 255);
        s->moveActiveLayerBy(-10, 0);
        QVERIFY(d.channels[0].plane.value(3, 5) == 255 && d.channels[0].plane.value(59, 5) == 255);
        QCOMPARE(int(d.channels[1].plane.value(22, 12)), 255);
        QVERIFY(d.moveLayerWrapped(0, 45, 0));
        QVERIFY(d.channels[1].plane.value(7, 12) == 255 && d.channels[1].plane.value(22, 12) == 0);
    }

    // Dupliquer le calque est grisé en Couleurs indexées, Bitmap et Multicouche, des modes sans calques ; la boîte dit
    // pourquoi au lieu de s'ouvrir, et Alt + glisser avec l'outil Déplacement ne déplace pas l'original (PhotoCraft #27888)
    void duplicateRefusedWithoutLayers()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        QAction* duplicate = w.command(QStringLiteral("layer.duplicate"));
        auto* panel = w.findChild<LayersPanel*>();
        QTRY_VERIFY(duplicate->isEnabled());
        QVERIFY(s->duplicateRefusal().isEmpty());
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = false;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF from, QPointF to, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(from.x(), from.y()));
            for (const double t : {0.5, 1.0}) {
                const QPointF p = at(from.x() + (to.x() - from.x()) * t, from.y() + (to.y() - from.y()) * t);
                QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(to.x(), to.y()));
        };
        const auto black = [&](int x, int y) { return d.layer(0).pixelAt(x, y).r == 0; };
        QSignalSpy refused(canvas, &CanvasWidget::message);
        struct Mode {
            img::ColorMode mode;
            QString why;
        };
        for (const Mode& m : {Mode{img::ColorMode::Indexed, QStringLiteral("Non disponible en mode Couleurs indexées.")},
                              Mode{img::ColorMode::Bitmap, QStringLiteral("Non disponible en mode Bitmap.")}}) {
            d.color = img::DocumentColor{.format = {m.mode, img::SampleType::U8}};
            if (m.mode == img::ColorMode::Indexed) {
                img::ColorTable table;
                table.colors = {{255, 255, 255}, {0, 0, 0}};
                d.color.table = std::make_shared<const img::ColorTable>(table);
            }
            d.layer(0).pixels.fillRect({0, 0, 60, 40}, {255, 255, 255, 255});
            d.layer(0).pixels.fillRect({20, 10, 10, 10}, {0, 0, 0, 255});
            s->notifyPixels(s->docRect());
            s->commit(QStringLiteral("Mode"));
            QTRY_VERIFY(!duplicate->isEnabled());
            QCOMPARE(s->duplicateRefusal(), m.why);
            QVERIFY(!s->duplicateLayer());
            // Le menu du panneau n'a pas l'état grisé du menu Calque : la raison est dite, la boîte ne s'ouvre pas
            bool opened = false;
            QTimer::singleShot(0, &w, [&opened] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    opened = true;
                    dlg->reject();
                }
            });
            emit panel->duplicateDialogRequested();
            QApplication::processEvents();
            QVERIFY(!opened);
            QCOMPARE(w.statusBar()->currentMessage(), m.why);
            // Alt + glisser : refusé, rien n'est enregistré, pas de copie, l'arrière-plan reste en place
            refused.clear();
            const int index = s->history().index();
            drag({25.5, 15.5}, {35.5, 15.5}, Qt::AltModifier);
            QCOMPARE(refused.size(), 1);
            QCOMPARE(s->history().index(), index);
            QCOMPARE(d.layerCount(), 1);
            QVERIFY(black(22, 12) && !black(38, 12));
            // Sans Alt, l'arrière-plan de ces modes se déplace
            drag({25.5, 15.5}, {35.5, 15.5});
            QCOMPARE(s->history().index(), index + 1);
            QVERIFY(black(38, 12) && !black(22, 12));
            s->undo();
        }
        img::convertToMultichannel(d, {"Cyan", "Magenta", "Jaune", "Noir", "Alpha"}, "Arrière-plan");
        s->notifyPixels(s->docRect());
        s->commit(QStringLiteral("Multicouche"));
        QCOMPARE(d.color.format.mode, img::ColorMode::Multichannel);
        QTRY_VERIFY(!duplicate->isEnabled());
        QCOMPARE(s->duplicateRefusal(), QStringLiteral("Non disponible en mode Multicouche."));
        s->setUnsaved(false);
    }

    // Calque › Nouveau hors des modes : Arrière-plan d'après un calque avec plusieurs calques (#17306), Groupe d'après des
    // calques avec l'arrière-plan (#14709) ou un plan de travail (#18190), Cadre d'après un seul texte, forme ou groupe (#17327)
    void newLayerMenuBySelection()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto build = [&](bool background) {
            img::Document doc(60, 40);
            for (const char* name : {"Fond", "Dessin", "Texte", "Forme", "Réglage"}) {
                const int i = doc.addLayer(name);
                doc.layer(i).pixels.fillRect({5, 5, 20, 20}, {200, 30, 30, 255});
            }
            doc.layer(0).background = background;
            doc.layer(2).text = std::make_shared<img::TextContent>();
            doc.layer(3).shape = true;
            doc.layer(4).adjustment = std::make_shared<img::Adjustment>();
            doc.setActive(doc.addGroup("Groupe"));
            img::Layer board;
            board.name = "Plan";
            board.group = true;
            board.artboard = img::Artboard{};
            board.artboard->rect = {0, 0, 30, 30};
            std::vector<img::Layer> layers = doc.layers();
            layers.push_back(board);
            doc.restore(std::move(layers), 1, {});
            s->replaceColors(std::move(doc), QStringLiteral("Essai"));
        };
        enum { Back, Pixels, Text, Shape, Adjust, Group, Board };
        const auto on = [&](const char* id, std::vector<int> picked) {
            s->setLayerSelection(picked, picked.back());
            QApplication::processEvents();
            return w.command(QLatin1String(id))->isEnabled();
        };
        build(false);
        QCOMPARE(d.layerCount(), 7);
        const char* const background = "layer.new.backgroundFromLayer";
        QVERIFY(on(background, {Pixels}) && on(background, {Back}) && on(background, {Text}));
        QVERIFY(!on(background, {Back, Pixels}) && !on(background, {Group}) && !on(background, {Adjust}));
        build(true);
        QVERIFY(!on(background, {Pixels}));
        const char* const group = "layer.new.groupFromLayers";
        QVERIFY(on(group, {Pixels}) && on(group, {Pixels, Text}) && on(group, {Group}));
        QVERIFY(!on(group, {Back}) && !on(group, {Back, Pixels}) && !on(group, {Board}) && !on(group, {Pixels, Board}));
        // Associer les calques ne change pas ; un Groupe d'après des calques rejoué refuse aussi l'arrière-plan
        QVERIFY(on("layer.groupLayers", {Back, Pixels}));
        const int before = s->history().index();
        QVERIFY(!s->groupSelected(QStringLiteral("Refusé"), img::BlendMode::PassThrough, 100, true));
        QVERIFY(s->history().index() == before && d.layerCount() == 7);
        const char* const frame = "layer.new.frameFromLayers";
        QVERIFY(on(frame, {Back}) && on(frame, {Pixels}) && on(frame, {Adjust}));
        QVERIFY(!on(frame, {Text}) && !on(frame, {Shape}) && !on(frame, {Group}));
        QVERIFY(on(frame, {Text, Shape}) && on(frame, {Pixels, Group}));
        QVERIFY(on("layer.frame.convert", {Text}) && on("layer.frame.convert", {Shape}) && !on("layer.frame.convert", {Pixels}));
        s->setUnsaved(false);
    }

    // Bouton « Créer un groupe » du panneau (PhotoCraft, layers_events.rs) : plusieurs calques choisis, ou Maj, s'associent ;
    // un seul, un groupe vide au-dessus de lui, au-dessous avec Ctrl ; Alt ouvre la boîte (#14717)
    void newGroupButtonGroupsSelection()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, true)->session();
        img::Document& d = s->doc();
        auto* button = w.findChild<LayersPanel*>()->findChild<QToolButton*>(QStringLiteral("newGroupButton"));
        s->addLayer();
        s->addLayer();
        s->addLayer(); // 0 : l'arrière-plan ; 1, 2, 3
        const auto click = [&](std::vector<int> picked, Qt::KeyboardModifiers mods = {}) {
            s->setLayerSelection(picked, picked.back());
            QApplication::processEvents();
            QTest::mouseClick(button, Qt::LeftButton, mods);
        };
        const auto label = [&] { return s->history().label(s->history().index()); };
        // Un calque : un groupe vide au-dessus de lui
        click({2});
        QVERIFY(d.layer(3).group && d.active() == 3 && d.subtreeStart(3) == 3);
        s->undo();
        // Maj : le calque entre dans le groupe
        click({2}, Qt::ShiftModifier);
        QVERIFY(d.layer(3).group && d.parentOf(2) == 3);
        QCOMPARE(label(), QStringLiteral("Créer un groupe d'après des calques")); // le bouton du panneau (PhotoCraft #32089)
        s->undo();
        // Plusieurs calques : un groupe fermé qui les prend
        click({1, 2});
        QCOMPARE(d.layerCount(), 5);
        QVERIFY(d.layer(3).group && d.parentOf(1) == 3 && d.parentOf(2) == 3 && !d.layer(3).expanded);
        QCOMPARE(label(), QStringLiteral("Créer un groupe d'après des calques"));
        s->undo();
        // Ctrl : un groupe vide sous le calque actif, même avec plusieurs calques ; jamais sous l'arrière-plan
        click({3, 2}, Qt::ControlModifier);
        QVERIFY(d.layer(2).group && d.active() == 2 && d.subtreeStart(2) == 2 && d.layer(2).depth == 0);
        QCOMPARE(label(), QStringLiteral("Nouveau groupe"));
        s->undo();
        click({0}, Qt::ControlModifier);
        QVERIFY(d.layer(0).background && d.layer(1).group);
        s->undo();
        // Alt : la boîte, d'après les calques sauf pour l'arrière-plan seul
        const auto title = [&](std::vector<int> picked) {
            QString seen;
            s->setLayerSelection(picked, picked.back());
            QApplication::processEvents();
            QTimer::singleShot(0, &w, [&seen] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    seen = dlg->windowTitle();
                    dlg->reject();
                }
            });
            QTest::mouseClick(button, Qt::LeftButton, Qt::AltModifier);
            return seen;
        };
        const QString fresh = title({0}), from = title({2});
        QVERIFY2(!fresh.isEmpty() && !from.isEmpty() && fresh != from, qPrintable(fresh + QLatin1Char('/') + from));
        QCOMPARE(title({1, 2}), from);
        QCOMPARE(d.layerCount(), 4);
        s->setUnsaved(false);
    }

    // Ctrl + clic sur « Créer un groupe » et la suppression d'un groupe dans une action : le groupe rejoué va au-dessous, et le
    // choix « avec son contenu » ou « seul » passe par un fichier .atn
    void groupStepsInActions()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, true)->session();
        img::Document& d = s->doc();
        s->addLayer();
        s->addLayer(); // 0 : l'arrière-plan ; 1, 2
        auto* panel = w.findChild<ActionsPanel*>();
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Groupe"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        QTest::mouseClick(w.findChild<LayersPanel*>()->findChild<QToolButton*>(QStringLiteral("newGroupButton")), Qt::LeftButton, Qt::ControlModifier);
        panel->stop();
        QVERIFY(d.layer(2).group && d.active() == 2);
        const auto& steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(steps.size(), size_t(1));
        QCOMPARE(steps[0].command, std::string("layer.new.group"));
        QVERIFY(steps[0].values == std::vector<std::string>{img::atn::kGroupBelow});
        s->undo();
        const auto through = [](const std::vector<img::ActionStep>& in) { // par un fichier
            img::atn::Report report;
            return img::atn::read(img::atn::write({img::ActionSet{"Essai", {img::Action{.name = "Fichier", .steps = in}}}}, report), report);
        };
        for (const bool file : {false, true}) {
            if (file) panel->setSets(through(std::vector(steps)));
            s->setActiveLayer(2);
            panel->select({0, 0, -1});
            panel->play();
            QCOMPARE(d.layerCount(), 4);
            QVERIFY(d.layer(2).group && d.active() == 2 && d.subtreeStart(2) == 2);
            s->undo();
        }
        // Supprimer un groupe : avec son contenu, ou seul ; un fichier d'avant, sans la précision, prend tout
        s->setLayerSelection({1, 2}, 2);
        QVERIFY(s->groupSelected(QStringLiteral("Groupe")));
        QCOMPARE(d.layerCount(), 4);
        const std::vector<std::string> all{img::atn::kGroupAndContents}, alone{img::atn::kGroupOnly};
        for (const auto& values : {all, alone, std::vector<std::string>{}}) {
            img::ActionStep step;
            step.command = "layer.delete";
            step.label = "Supprimer";
            step.values = values;
            panel->setSets(through({step}));
            QVERIFY(panel->sets()[0].actions[0].steps[0].values == values);
            s->setActiveLayer(3);
            panel->select({0, 0, -1});
            panel->play();
            QCOMPARE(d.layerCount(), values == alone ? 3 : 1);
            s->undo();
            QCOMPARE(d.layerCount(), 4);
        }
        s->setUnsaved(false);
    }

    // Calque › Nouveau et les boutons du panneau par mode, ligne par ligne comme PhotoCraft (#16762, #17370, #18163, #20028, #24475)
    void newLayerMenuByMode()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        Session* s = canvas->session();
        auto* panel = w.findChild<LayersPanel*>();
        auto* add = panel->findChild<QToolButton*>(QStringLiteral("newLayerButton"));
        auto* addGroup = panel->findChild<QToolButton*>(QStringLiteral("newGroupButton"));
        QVERIFY(add && addGroup);
        const QStringList rows{"layer.new.layer", "layer.new.layerFromBackground", "layer.new.backgroundFromLayer", "layer.new.group",
                               "layer.new.groupFromLayers", "layer.new.artboard", "layer.new.artboardFromGroup", "layer.new.artboardFromLayers",
                               "layer.new.frameFromLayers", "layer.new.layerViaCopy", "layer.new.layerViaCut", "layer.groupLayers"};
        // Les lignes actives ; trois documents : l'Arrière-plan, un calque ordinaire, un groupe
        enum Kind { Background, Plain, Group };
        const auto set = [&](img::ColorMode mode, Kind kind) {
            img::Document doc(60, 40);
            doc.addLayer("Dessin");
            doc.layer(0).pixels.fillRect({0, 0, 60, 40}, {255, 255, 255, 255});
            if (kind == Background) doc.layer(0).background = true;
            if (kind == Group) doc.addGroup("Groupe");
            doc.color.format = {mode, img::SampleType::U8};
            if (mode == img::ColorMode::Indexed) {
                img::ColorTable table;
                table.colors = {{255, 255, 255}, {0, 0, 0}};
                doc.color.table = std::make_shared<const img::ColorTable>(table);
            }
            s->replaceColors(std::move(doc), QStringLiteral("Mode"));
            QApplication::processEvents();
            QSet<QString> on;
            for (const QString& id : rows)
                if (w.command(id)->isEnabled()) on << id;
            return on;
        };
        const QSet<QString> modeFree{"layer.new.artboardFromGroup", "layer.new.artboardFromLayers"};
        const QSet<QString> refusedInAll{"layer.new.layerFromBackground", "layer.new.group", "layer.new.artboard",
                                         "layer.new.frameFromLayers", "layer.new.layerViaCopy", "layer.new.layerViaCut"};
        for (const Kind kind : {Background, Plain, Group}) {
            const QSet<QString> rgb = set(img::ColorMode::Rgb, kind);
            QVERIFY(rgb.contains("layer.new.layer") && rgb.contains("layer.new.group") && rgb.contains("layer.new.layerViaCopy"));
            QCOMPARE(rgb.contains("layer.new.layerFromBackground"), kind == Background);
            QCOMPARE(rgb.contains("layer.new.backgroundFromLayer"), kind == Plain);
            QVERIFY(add->isEnabled() && addGroup->isEnabled());
            for (const img::ColorMode mode : {img::ColorMode::Grayscale, img::ColorMode::Cmyk, img::ColorMode::Lab, img::ColorMode::Duotone}) QCOMPARE(set(mode, kind), rgb);
            QCOMPARE(set(img::ColorMode::Indexed, kind), rgb & modeFree);
            QVERIFY(!add->isEnabled() && !addGroup->isEnabled());
            for (const img::ColorMode mode : {img::ColorMode::Bitmap, img::ColorMode::Multichannel}) {
                QCOMPARE(set(mode, kind), rgb - refusedInAll);
                QVERIFY(add->isEnabled() && !addGroup->isEnabled());
            }
        }
        // Nouveau calque, actif en Bitmap et Multicouche, dit pourquoi il refuse ; le bouton du panneau aussi
        for (const auto& [mode, why] : {std::pair{img::ColorMode::Bitmap, QStringLiteral("Non disponible en mode Bitmap.")},
                                        std::pair{img::ColorMode::Multichannel, QStringLiteral("Non disponible en mode Multicouche.")}}) {
            set(mode, Background);
            const int index = s->history().index();
            bool opened = false;
            QTimer::singleShot(0, &w, [&opened] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    opened = true;
                    dlg->reject();
                }
            });
            w.statusBar()->clearMessage();
            w.command(QStringLiteral("layer.new.layer"))->trigger();
            QCOMPARE(w.statusBar()->currentMessage(), why);
            w.statusBar()->clearMessage();
            add->click();
            QCOMPARE(w.statusBar()->currentMessage(), why);
            QApplication::processEvents();
            QVERIFY(!opened);
            QCOMPARE(s->doc().layerCount(), 1);
            QCOMPARE(s->history().index(), index);
        }
        s->setUnsaved(false);
    }

    // Règle de gauche : ses nombres, écrits de haut en bas, tiennent entre deux graduations (PhotoCraft #26874)
    void leftRulerRoom()
    {
        MainWindow w;
        w.resize(1200, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(64, 30000, true);
        ViewExtras extras = canvas->extras();
        extras.rulers = true;
        extras.prefs.rulerUnit = 0;
        canvas->setExtras(extras);
        for (const double zoom : {0.1, 0.45, 0.9, 1.0, 4.5}) {
            canvas->zoomTo(zoom, QPointF(canvas->rect().center()));
            QApplication::processEvents();
            const QImage shot = canvas->grab().toImage();
            const double ratio = shot.devicePixelRatio();
            // Une graduation chiffrée va jusqu'au bord de la vue : sa ligne en éclaire la première colonne, moins que le trait du
            // pointeur
            std::vector<int> at;
            for (int y = 17; y < canvas->height() - 17; ++y)
                if (const int light = shot.pixelColor(0, qRound(y * ratio)).lightness(); light > 110 && light < 200) at.push_back(y);
            QVERIFY(at.size() > 2);
            for (size_t i = 1; i < at.size(); ++i) QVERIFY2(at[i] - at[i - 1] >= 48, qPrintable(QStringLiteral("%1 : %2").arg(zoom).arg(at[i] - at[i - 1])));
        }
    }

    void pixelArtPreview()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(64, 64, true);
        Session* s = canvas->session();
        // Règles (PhotoCraft #26013) : à 100 % et 300 ppp, 50 px, 1 po, 1 cm, 5 mm, 12 pt et 1 pica
        {
            const std::array<std::pair<double, int>, 6> want{{{50, 10}, {1, 10}, {1, 10}, {5, 10}, {12, 6}, {1, 6}}};
            for (int unit = 0; unit < 6; ++unit) {
                const RulerTicks t = rulerTicks(unit, Preferences::unitPixels(unit, 100, 300));
                QCOMPARE(t.step, want[static_cast<size_t>(unit)].first);
                QCOMPARE(t.parts, want[static_cast<size_t>(unit)].second);
            }
            QCOMPARE(rulerTicks(0, 64).step, 1.0);  // jamais de fraction de pixel
            QCOMPARE(rulerTicks(1, 400).step, 0.1); // un pouce de plus de 320 pixels d'écran se divise
            QCOMPARE(rulerTicks(4, 0.2).step, 288.0);
        }
        // Damier d'un pixel : à 150 %, l'interpolation mélange les cases ; l'aperçu pixel art les garde nettes
        img::Layer& l = *s->doc().activeLayer();
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x)
                if ((x + y) & 1) l.pixels.fillRect({x - l.x, y - l.y, 1, 1}, {0, 0, 0, 255});
        emit s->pixelsChanged(QRect(0, 0, 64, 64));
        canvas->zoomTo(1.5, QPointF(canvas->width() / 2.0, canvas->height() / 2.0));
        const auto greys = [&] {
            QApplication::processEvents();
            const QImage img = canvas->grab().toImage();
            const QPoint c = canvas->fromDoc(QPointF(32, 32)).toPoint();
            int mid = 0;
            for (int y = c.y() - 10; y < c.y() + 10; ++y)
                for (int x = c.x() - 10; x < c.x() + 10; ++x) {
                    const int v = qGray(img.pixel(x, y));
                    if (v > 40 && v < 215) ++mid;
                }
            return mid;
        };
        QVERIFY(greys() > 0);
        QAction* a = w.command(QStringLiteral("view.pixelArtPreview"));
        a->trigger();
        QVERIFY(a->isChecked() && canvas->pixelArtPreview());
        QCOMPARE(greys(), 0);
        a->trigger();
        QVERIFY(!canvas->pixelArtPreview());
    }

    void closedCanvasLifetime()
    {
        QPointer<CanvasWidget> tab, floating;
        {
            MainWindow w;
            tab = w.newDocument(60, 40, true);
            floating = w.newDocument(80, 50, true);
            w.documentArea()->floatDocument(floating);
            QVERIFY(w.closeDocumentView(floating));
            QVERIFY(w.closeDocumentView(tab));
            QCOMPARE(w.documentArea()->count(), 0);
            QVERIFY(w.findChildren<CanvasWidget*>().isEmpty());
            // Aucun tour de boucle entre la fermeture des documents et la destruction de la fenêtre.
        }
        QVERIFY(tab.isNull());
        QVERIFY(floating.isNull());
    }

    // Une fenêtre de document supplémentaire est une toile entière (PhotoCraft #16897) : saisie, Échap, Entrée, menus et
    // sélecteurs dans la vue cliquée
    void documentWindowInput()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* first = w.newDocument(200, 150, true);
        Session* s = first->session();
        img::Document& d = s->doc();
        w.command(QStringLiteral("window.arrange.newWindowForDocument"))->trigger();
        CanvasWidget* second = w.currentCanvas();
        auto* area = w.documentArea();
        area->floatDocument(second);
        QTRY_VERIFY(second->isVisible() && second->width() > 100);
        area->tabs()->setCurrentIndex(area->indexOf(first));
        QCOMPARE(w.currentCanvas(), first);
        const auto at = [](CanvasWidget* c, double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        // La saisie commence dans la fenêtre cliquée, avec le clavier ; l'autre vue n'a pas d'éditeur
        w.setTool(Tool::Type);
        w.tools().textPrefs.placeholder = false;
        QTest::mouseClick(second, Qt::LeftButton, {}, at(second, 20, 60));
        QCOMPARE(w.currentCanvas(), second);
        QVERIFY(second->isEditingText() && !first->isEditingText());
        QTRY_VERIFY(second->hasFocus());
        QTest::keyClicks(second, QStringLiteral("abc"));
        QCOMPARE(second->editedText(), QStringLiteral("abc"));
        const int layers = d.layerCount();
        // Un clic dans l'autre vue y emmène la saisie : un seul éditeur, le même texte, aucune étape de plus
        const int steps = s->history().index();
        QTest::mouseClick(first, Qt::LeftButton, {}, at(first, 24, 57));
        QCOMPARE(w.currentCanvas(), first);
        QVERIFY(first->isEditingText() && !second->isEditingText());
        QCOMPARE(first->editedText(), QStringLiteral("abc"));
        QCOMPARE(s->history().index(), steps);
        QTRY_VERIFY(first->hasFocus());
        QTest::keyClick(first, Qt::Key_End);
        QTest::keyClicks(first, QStringLiteral("d"));
        // Revenue par son onglet ; Entrée du pavé numérique valide
        area->tabs()->setCurrentIndex(area->indexOf(second));
        QCOMPARE(second->editedText(), QStringLiteral("abcd"));
        QTRY_VERIFY(second->hasFocus());
        QTest::keyClick(second, Qt::Key_Enter, Qt::KeypadModifier);
        QVERIFY(!first->isEditingText() && !second->isEditingText());
        QCOMPARE(d.layerCount(), layers);
        QCOMPARE(d.activeLayer()->text->text, std::string("abcd"));
        // Le contour se voit dans l'autre vue pendant un masque de texte
        w.setTool(Tool::HorizontalTypeMask);
        const QColor plain = first->grab().toImage().pixelColor(at(first, 180, 10));
        QTest::mouseClick(second, Qt::LeftButton, {}, at(second, 20, 120));
        QTest::keyClicks(second, QStringLiteral("x"));
        QTRY_VERIFY(first->grab().toImage().pixelColor(at(first, 180, 10)) != plain);
        QTest::keyClick(second, Qt::Key_Period, Qt::ControlModifier); // annule
        QCOMPARE(first->grab().toImage().pixelColor(at(first, 180, 10)), plain);
        // Échap au repos : redresse la vue de sa fenêtre seulement, puis désélectionne
        w.setTool(Tool::Eyedropper); // le Lasso et les rectangles de sélection gardent la sélection (PhotoCraft #33060, #34073)
        s->selectMask(img::Mask::rect(200, 150, {10, 10, 50, 50}), QStringLiteral("Sélection"));
        first->setViewAngle(20);
        second->setViewAngle(30);
        second->setFocus();
        QTest::keyClick(second, Qt::Key_Escape);
        QCOMPARE(second->viewAngle(), 0.0);
        QCOMPARE(first->viewAngle(), 20.0);
        QVERIFY(d.hasSelection());
        QTest::keyClick(second, Qt::Key_Escape);
        QVERIFY(!d.hasSelection());
        first->setViewAngle(0);
        // Clic droit : la vue cliquée devient active, et le menu ou le sélecteur s'ouvre une fois, à son pointeur
        const auto rightClick = [&](CanvasWidget* c, double x, double y) {
            const QPoint p = at(c, x, y);
            QTest::mousePress(c, Qt::RightButton, {}, p);
            QContextMenuEvent e(QContextMenuEvent::Mouse, p, c->mapToGlobal(p));
            QApplication::sendEvent(c, &e);
            QTest::mouseRelease(c, Qt::RightButton, {}, p);
        };
        for (CanvasWidget* c : {first, second}) {
            for (Tool tool : {Tool::RectMarquee, Tool::Brush, Tool::CustomShape}) {
                w.setTool(tool);
                int opened = 0;
                QTimer closer;
                connect(&closer, &QTimer::timeout, &w, [&] {
                    if (QWidget* popup = QApplication::activePopupWidget()) ++opened, popup->close();
                });
                closer.start(20);
                rightClick(c, 100, 100);
                QTest::qWait(80);
                QCOMPARE(w.currentCanvas(), c);
                QCOMPARE(opened, 1);
            }
        }
    }

    void newWindowForDocument()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* first = w.newDocument(80, 50, true);
        Session* s = first->session();
        QAction* cmd = w.command(QStringLiteral("window.arrange.newWindowForDocument"));
        QVERIFY(cmd->isEnabled());
        cmd->trigger();
        CanvasWidget* second = w.currentCanvas();
        QVERIFY(second && second != first);
        QCOMPARE(second->session(), s); // le même document
        QVERIFY(w.canvasAt(0) == first && w.canvasAt(1) == second);
        // Les vues sont numérotées dans les onglets et le titre, dans leur ordre d'ouverture, tant qu'il y en a deux
        {
            auto* tabs = w.documentArea()->tabs();
            const QString name = s->title();
            const auto starts = [&](int tab, const QString& with) { return tabs->tabText(tab).startsWith(name + with + QLatin1String(" @")); };
            QVERIFY(starts(0, QStringLiteral(":1")) && starts(1, QStringLiteral(":2")));
            QCOMPARE(w.windowTitle(), name + QStringLiteral(":2"));
            tabs->tabBar()->moveTab(1, 0);
            second->zoomTo(2, {});
            QVERIFY(starts(0, QStringLiteral(":2")) && starts(1, QStringLiteral(":1")));
            tabs->tabBar()->moveTab(1, 0);
            tabs->setCurrentIndex(1);
            cmd->trigger();
            QVERIFY(starts(2, QStringLiteral(":3")));
            QVERIFY(w.closeDocumentView(first));
            QVERIFY(starts(0, QStringLiteral(":1")) && starts(1, QStringLiteral(":2")));
            QVERIFY(w.closeDocumentView(second));
            QVERIFY(starts(0, QString()));
            QCOMPARE(w.windowTitle(), name);
            first = w.currentCanvas();
            cmd->trigger();
            second = w.currentCanvas();
        }
        // Juste après la première, à 100 %, la première garde son zoom ; un onglet de la même fenêtre si la première flotte
        // (PhotoCraft #28420)
        {
            CanvasWidget* other = w.newDocument(60, 40, true);
            auto* area = w.findChild<DocumentArea*>();
            area->tabs()->setCurrentIndex(0);
            first->zoomTo(3, {});
            cmd->trigger();
            CanvasWidget* third = w.currentCanvas();
            QVERIFY(w.canvasAt(1) == third && w.canvasAt(2) == second && w.canvasAt(3) == other);
            QTRY_COMPARE(third->zoom(), 1.0);
            QCOMPARE(first->zoom(), 3.0);
            w.command(QStringLiteral("window.arrange.floatInWindow"))->trigger();
            QCOMPARE(third->size(), QSize(256, 160) + third->chromeSize()); // 80 × 50 agrandi au minimum
            third->zoomTo(3, {});
            third->setViewAngle(20);
            QWidget* frame = area->floatingFrame(third);
            const QRect before = frame->geometry();
            const QSize canvas = third->size();
            cmd->trigger();
            CanvasWidget* fourth = w.currentCanvas();
            QVERIFY(fourth != third && w.canvasAt(2) == fourth);
            QCOMPARE(area->floatingFrame(fourth), frame);
            QCOMPARE(area->floatingFrame(third), frame);
            QCOMPARE(frame->findChild<QTabWidget*>(QStringLiteral("floatingTabs"))->count(), 2);
            QTRY_VERIFY(fourth->isVisible() && !third->isVisible());
            QTRY_COMPARE(fourth->zoom(), 1.0);
            QCOMPARE(third->zoom(), 3.0);
            QCOMPARE(fourth->viewAngle(), 0.0);
            QVERIFY((fourth->toDoc(QPointF(fourth->rect().center()) - QPointF(8, 8)) - QPointF(40, 25)).manhattanLength() < 12); // centrée
            // La fenêtre reste en place et s'agrandit de sa rangée d'onglets : l'image garde sa place
            QCOMPARE(frame->pos(), before.topLeft());
            QCOMPARE(frame->width(), before.width());
            QVERIFY(frame->height() > before.height());
            QTRY_COMPARE(fourth->size(), canvas);
            QVERIFY(w.closeDocumentView(fourth) && w.closeDocumentView(third) && w.closeDocumentView(other));
            area->tabs()->setCurrentIndex(1);
        }
        QCOMPARE(DocumentArea::imageFrameSize({500, 300}, {1000, 700}), QSize(500, 300));
        QCOMPARE(DocumentArea::imageFrameSize({4000, 1000}, {1000, 700}), QSize(1000, 250));
        QCOMPARE(DocumentArea::imageFrameSize({100, 4000}, {1000, 700}), QSize(240, 700));
        // Une modification se voit dans les deux vues
        s->addLayer();
        img::Layer& l = *s->doc().activeLayer();
        l.pixels.fillRect({-l.x, -l.y, 80, 50}, {0, 0, 255, 255});
        emit s->pixelsChanged(QRect(0, 0, 80, 50));
        QVERIFY(s->isModified());
        for (CanvasWidget* c : {first, second}) {
            QApplication::processEvents();
            const QImage img = c->grab().toImage();
            QCOMPARE(img.pixelColor(c->fromDoc(QPointF(40, 25)).toPoint()), QColor(0, 0, 255));
        }
        // Fermer la première vue : pas de question, le document reste ouvert dans l'autre
        QPointer<Session> alive(s);
        QVERIFY(w.closeDocumentView(first));
        QVERIFY(alive);
        QCOMPARE(w.currentCanvas(), second);
        QCOMPARE(second->session(), s);
        s->addLayer(); // la session vit toujours
        QVERIFY(alive);
    }

    void proofSetup()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        Session* s = canvas->session();
        img::Layer& l = *s->doc().activeLayer();
        l.pixels.fillRect({-l.x, -l.y, 100, 60}, {255, 0, 0, 255});
        emit s->pixelsChanged(QRect(0, 0, 100, 60));
        const auto centre = [&] {
            QApplication::processEvents();
            const QImage img = canvas->grab().toImage();
            return img.pixelColor(img.width() / 2, img.height() / 2);
        };
        QCOMPARE(centre(), QColor(255, 0, 0));
        QAction* on = w.command(QStringLiteral("view.proofColors"));
        QCOMPARE(on->shortcut(), QKeySequence(QStringLiteral("Ctrl+Y")));
        QVERIFY(!on->isChecked());
        // Plaque magenta : le rouge est plein de magenta, la plaque s'imprime presque en noir (profil CMJN de travail)
        w.command(QStringLiteral("view.proofSetup.workingMagentaPlate"))->trigger();
        QVERIFY(on->isChecked() && w.command(QStringLiteral("view.proofSetup.workingMagentaPlate"))->isChecked());
        QVERIFY(centre().red() < 60 && std::abs(centre().red() - centre().green()) < 3 && std::abs(centre().green() - centre().blue()) < 3);
        // Ctrl+Y éteint l'épreuve, le choix reste
        on->trigger();
        QVERIFY(!on->isChecked() && w.command(QStringLiteral("view.proofSetup.workingMagentaPlate"))->isChecked());
        QCOMPARE(centre(), QColor(255, 0, 0));
        // Protanopie : le rouge vire au brun-jaune
        w.command(QStringLiteral("view.proofSetup.colorBlindnessProtanopia"))->trigger();
        const QColor p = centre();
        QVERIFY(std::abs(p.red() - p.green()) < 60);
        // Personnalisé… : un profil au choix, coché ensuite
        QAction* custom = w.command(QStringLiteral("view.proofSetup.custom"));
        QVERIFY(custom->isEnabled() && !custom->isChecked());
        QTimer::singleShot(50, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* profile = dlg->findChild<QComboBox*>(QStringLiteral("profile"));
            profile->setCurrentIndex(profile->findData(QStringLiteral("sgray")));
            dlg->accept();
        });
        custom->trigger();
        QVERIFY(custom->isChecked() && on->isChecked());
        const QColor gray = centre();
        QVERIFY(std::abs(gray.red() - gray.green()) < 3 && std::abs(gray.green() - gray.blue()) < 3);
        on->trigger();
        // Couleurs non imprimables : le rouge pur sort de l'encre, la couleur des Préférences le couvre
        QAction* gamut = w.command(QStringLiteral("view.gamutWarning"));
        gamut->trigger();
        QVERIFY(gamut->isChecked());
        QCOMPARE(centre(), QColor(0x99, 0x99, 0x99)); // PhotoCraft #25992
        gamut->trigger();
        QCOMPARE(centre(), QColor(255, 0, 0));
        // L'épreuve est propre à la fenêtre
        CanvasWidget* other = w.newDocument(50, 50, true);
        QVERIFY(!other->proofColors());
        QTRY_VERIFY(!on->isChecked());
    }

    // Image › Mode : coches, grisage, questions, une étape d'historique par commande, titre et état
    void colorModes()
    {
        QSettings().remove(QStringLiteral("color"));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        Session* s = canvas->session();
        const auto cmd = [&](const char* id) { return w.command(QStringLiteral("image.mode.") + QLatin1String(id)); };
        const auto mode = [&] { return s->doc().color.format.mode; };
        // Répond à la boîte qui s'ouvre, en pressant le bouton de ce texte
        int asked = 0;
        const auto answer = [&](std::initializer_list<const char*> buttons) {
            int wait = 60;
            for (const char* b : buttons) {
                QTimer::singleShot(wait, &w, [&asked, text = QString::fromUtf8(b)] {
                    auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                    QVERIFY(box);
                    for (QAbstractButton* a : box->buttons())
                        if (a->text().remove(QLatin1Char('&')) == text) {
                            ++asked;
                            a->click();
                            return;
                        }
                    QWARN(qPrintable(text));
                    box->reject();
                });
                wait += 150;
            }
        };
        QVERIFY(cmd("rgb")->isChecked() && cmd("bits8")->isChecked() && !cmd("cmyk")->isChecked());
        QVERIFY(!cmd("bitmap")->isEnabled() && !cmd("duotone")->isEnabled() && !cmd("colorTable")->isEnabled());
        s->addLayer();
        img::Layer& l = *s->doc().activeLayer();
        l.pixels.fillRect({-l.x, -l.y, 60, 40}, {20, 200, 240, 255});
        s->commit(QStringLiteral("x"));
        const int steps = s->history().count();
        // 16 bits : pas de question
        cmd("bits16")->trigger();
        QCOMPARE(s->doc().color.format.sample, img::SampleType::U16);
        QCOMPARE(s->history().count(), steps + 1);
        auto* tabs = w.findChild<QTabBar*>(QStringLiteral("canvasTabs"));
        if (tabs) QVERIFY(tabs->tabText(tabs->currentIndex()).contains(QStringLiteral("RVB/16")));
        // Gris : deux calques, donc deux questions ; Annuler à la seconde ne change rien
        answer({"Ne pas aplatir", "Cancel"});
        cmd("grayscale")->trigger();
        QCOMPARE(asked, 2);
        QCOMPARE(mode(), img::ColorMode::Rgb);
        answer({"Ne pas aplatir", "Supprimer"});
        cmd("grayscale")->trigger();
        QCOMPARE(asked, 4);
        QCOMPARE(mode(), img::ColorMode::Grayscale);
        QCOMPARE(s->doc().layerCount(), 2);
        QCOMPARE(s->history().count(), steps + 2);
        // En gris 16 bits, Bitmap et Bichromie restent grisés ; en 8 bits, ils servent (PhotoCraft #25416)
        QVERIFY(cmd("grayscale")->isChecked() && !cmd("bitmap")->isEnabled() && !cmd("duotone")->isEnabled());
        cmd("bits8")->trigger();
        QVERIFY(cmd("bitmap")->isEnabled() && cmd("duotone")->isEnabled());
        s->undo();
        s->undo();
        QCOMPARE(mode(), img::ColorMode::Rgb);
        QVERIFY(cmd("rgb")->isChecked()); // le menu suit l'historique
        cmd("bits8")->trigger();
        for (const char* m : {"cmyk", "lab", "multichannel"}) {
            cmd(m)->trigger();
            QVERIFY(cmd(m)->isChecked());
            s->undo();
        }
        // CMJN : la couleur posée est celle que l'encre imprime, dès le trait
        cmd("cmyk")->trigger();
        const img::Rgba8 want{0, 255, 0, 255}, ink = s->docColor(want);
        QVERIFY(ink.r > 20 && ink.g < 240);
        s->fill(s->docColor(want), {}, QStringLiteral("Remplir"));
        const img::Rgba8 put = s->doc().activeLayer()->pixelAt(10, 10);
        QVERIFY(std::abs(put.r - ink.r) <= 1 && std::abs(put.g - ink.g) <= 1 && std::abs(put.b - ink.b) <= 1);
        QVERIFY(!w.command(QStringLiteral("edit.convertToProfile"))->isCheckable());
        cmd("lab")->trigger();
        QVERIFY(!w.command(QStringLiteral("edit.assignProfile"))->isEnabled() && w.command(QStringLiteral("edit.convertToProfile"))->isEnabled());
        // Changement de mode conditionnel : rien si le mode n'est pas une source, sans question sinon
        const auto conditional = [&](int source) {
            QTimer::singleShot(60, &w, [source] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                for (int i = 0; i < 8; ++i) dlg->findChild<QCheckBox*>(QStringLiteral("source%1").arg(i))->setChecked(source < 0 || i == source);
                auto* to = dlg->findChild<QComboBox*>(QStringLiteral("target"));
                to->setCurrentIndex(to->findData(static_cast<int>(img::ColorMode::Grayscale)));
                dlg->accept();
            });
            w.command(QStringLiteral("file.automate.conditionalModeChange"))->trigger();
        };
        conditional(0);
        QCOMPARE(mode(), img::ColorMode::Lab);
        conditional(-1);
        QCOMPARE(mode(), img::ColorMode::Grayscale);
        QCOMPARE(asked, 4);
    }

    // Vibrance ne passe pas en 32 bits : OK le supprime, Annuler ne change rien ; aperçu 32 bits ; fichiers de table
    void depthQuestions()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(40, 30, true)->session();
        img::Adjustment vibrance;
        vibrance.kind = img::Adjustment::Kind::Vibrance;
        s->newAdjustmentLayer(vibrance, QStringLiteral("Vibrance 1"), QStringLiteral("Vibrance"));
        const int layers = s->doc().layerCount();
        const auto press = [&](QMessageBox::StandardButton b) {
            QTimer::singleShot(60, &w, [b] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                box->button(b)->click();
            });
            w.command(QStringLiteral("image.mode.bits32"))->trigger();
        };
        QAction* preview = w.command(QStringLiteral("view.thirtyTwoBitPreviewOptions"));
        QVERIFY(!preview->isEnabled());
        press(QMessageBox::Cancel);
        QCOMPARE(s->doc().color.format.sample, img::SampleType::U8);
        press(QMessageBox::Ok);
        QCOMPARE(s->doc().color.format.sample, img::SampleType::F32);
        QCOMPARE(s->doc().layerCount(), layers - 1);
        QVERIFY(!s->doc().activeLayer()); // aucun calque actif : le calque actif est parti (PhotoCraft #28451)
        s->setActiveLayer(0);
        // L'aperçu est propre à la vue : l'image ne change pas
        s->fill({100, 100, 100, 255}, {}, QStringLiteral("Remplir"));
        QVERIFY(preview->isEnabled());
        const auto centre = [&] {
            QApplication::processEvents();
            const QImage im = w.currentCanvas()->grab().toImage();
            return im.pixelColor(im.width() / 2, im.height() / 2).red();
        };
        QVERIFY(std::abs(centre() - 100) <= 1);
        QTimer::singleShot(60, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("exposure"))->setValue(1);
            dlg->accept();
        });
        preview->trigger();
        QVERIFY(std::abs(centre() - 137) <= 2); // un diaphragme de plus en lumière linéaire
        img::ColorTable table;
        for (int i = 0; i < 5; ++i) table.colors.push_back({static_cast<uint8_t>(i * 40), 7, 200});
        table.transparent = 2;
        const auto back = colorui::readTable(colorui::writeAct(table), QStringLiteral("act"));
        QVERIFY(back && *back == table);
        QVERIFY(!colorui::readTable("xx", QStringLiteral("act")));
    }

    // Un document 16 bits, CMJN, gris ou 32 bits se calcule dans ses valeurs, et prend les refus de PhotoCraft
    void exactPrecision()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        Session* s = canvas->session();
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        const auto put = [&](const std::vector<float>& px) {
            std::vector<float> all;
            for (int i = 0; i < 60 * 40; ++i) {
                all.insert(all.end(), px.begin(), px.end());
                all[all.size() - px.size()] += static_cast<float>(i % 60) * .0003f;
            }
            img::Layer& l = *s->doc().activeLayer();
            img::writeNative(l.pixels, s->doc().color, {-l.x, -l.y, 60, 40}, all.data());
            s->commit(QStringLiteral("x"));
            emit s->pixelsChanged(s->docRect());
        };
        const auto first = [&](int x) {
            float px[5] = {};
            const img::Layer& l = *s->doc().activeLayer();
            img::readNative(l.pixels, s->doc().color, {x - l.x, 20 - l.y, 1, 1}, px);
            return px[0];
        };
        cmd("image.mode.bits16")->trigger();
        put({.5f, .25f, .1f, 1});
        // Une suite de commandes : la rampe de moins d'un niveau de 8 bits reste une rampe
        cmd("filter.blur.blurMore")->trigger();
        QVERIFY(std::abs(first(30) - (.5f + 30 * .0003f)) < 2e-5f);
        cmd("image.adjustments.invert")->trigger();
        QVERIFY(std::abs(first(30) - (.5f - 30 * .0003f)) < 2e-5f);
        cmd("edit.transform.flipHorizontal")->trigger();
        QVERIFY(std::abs(first(30) - (.5f - 29 * .0003f)) < 4e-5f);
        s->fill({255, 0, 0, 255}, {.5f, img::BlendMode::Normal, false}, QStringLiteral("Remplir"));
        QVERIFY(std::abs(first(30) - (1.5f - 29 * .0003f) / 2) < 4e-5f);
        cmd("layer.flattenImage")->trigger();
        QVERIFY(std::abs(first(30) - (1.5f - 29 * .0003f) / 2) < 4e-5f);
        // Les pixels d'une sélection, copiés ou transformés, et un style pixellisé gardent leurs valeurs
        const float kept = first(30);
        const auto select = [&] {
            s->doc().setSelection(img::Mask::rect(60, 40, {20, 10, 20, 20}));
        };
        select();
        cmd("layer.new.layerViaCopy")->trigger();
        QCOMPARE(s->doc().layerCount(), 2);
        QVERIFY(std::abs(first(30) - kept) < 2e-5f);
        select();
        QVERIFY(s->beginTransform());
        const img::Affine left{1, 0, 0, 1, -5, 0};
        s->endTransform(&left, img::Resample::Bicubic);
        QVERIFY(std::abs(first(25) - kept) < 2e-5f);
        s->undo();
        select();
        cmd("layer.new.layerViaCut")->trigger();
        QCOMPARE(s->doc().layerCount(), 3);
        QVERIFY(std::abs(first(30) - kept) < 2e-5f);
        auto style = std::make_shared<img::LayerStyle>();
        style->items.emplace_back().kind = img::FxKind::DropShadow;
        s->doc().activeLayer()->style = style;
        QVERIFY(s->rasterizeStyle());
        QVERIFY(std::abs(first(30) - kept) < 2e-5f);
        for (int i = 0; i < 2; ++i) s->undo();
        cmd("layer.flattenImage")->trigger();
        // Réglages et modes refusés
        QVERIFY(cmd("image.adjustments.hueSaturation")->isEnabled() && cmd("image.adjustments.colorLookup")->isEnabled() && cmd("image.adjustments.hdrToning")->isEnabled());
        cmd("image.mode.cmyk")->trigger();
        QVERIFY(cmd("image.adjustments.channelMixer")->isEnabled() && !cmd("image.adjustments.colorLookup")->isEnabled() && !cmd("image.adjustments.hdrToning")->isEnabled());
        s->undo();
        cmd("image.mode.lab")->trigger();
        QVERIFY(!cmd("image.adjustments.channelMixer")->isEnabled() && cmd("image.adjustments.hueSaturation")->isEnabled());
        QVERIFY(!cmd("image.adjustments.exposure")->isEnabled()); // Exposition refusée en Lab (#14630)
        QVERIFY(cmd("layer.newAdjustmentLayer.threshold")->isEnabled());
        s->undo();
        QVERIFY(cmd("image.adjustments.exposure")->isEnabled());
        const auto layerModes = [&](const char* id, const char* name, std::initializer_list<img::BlendMode> off, img::BlendMode on) {
            bool seen = false;
            QTimer::singleShot(60, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                seen = true;
                auto* mode = dlg->findChild<QComboBox*>(QLatin1String(name));
                QVERIFY(mode);
                auto* model = qobject_cast<QStandardItemModel*>(mode->model());
                for (const img::BlendMode m : off) QVERIFY(!model->item(mode->findData(static_cast<int>(m)))->isEnabled());
                QVERIFY(model->item(mode->findData(static_cast<int>(on)))->isEnabled());
                dlg->reject();
            });
            cmd(id)->trigger();
            QVERIFY(seen);
        };
        layerModes("layer.new.layer", "layerMode", {}, img::BlendMode::Screen);
        cmd("image.mode.bits32")->trigger();
        QCOMPARE(s->doc().color.format.sample, img::SampleType::F32);
        layerModes("layer.new.layer", "layerMode", {img::BlendMode::Screen, img::BlendMode::HardMix}, img::BlendMode::Multiply);
        // Aperçu 32 bits : un ton de 4 se voit blanc, puis gris quand l'exposition baisse
        put({4, 4, 4, 1});
        const auto centre = [&] {
            QApplication::processEvents();
            const QImage im = canvas->grab().toImage();
            return im.pixelColor(im.width() / 2, im.height() / 2).green();
        };
        QCOMPARE(centre(), 255);
        img::ViewColor view;
        view.hdr.exposure = -3;
        canvas->setViewColor(view);
        QVERIFY(std::abs(centre() - 188) <= 1);
        canvas->setViewColor({});
        // Barre d'état › Exposition 32 bits : le même réglage, par un curseur qu'un double-clic remet à zéro ; aucun état
        {
            const int states = s->history().count();
            w.setStatusInfo(MainWindow::StatusInfo::Exposure32);
            auto* slider = w.findChild<QSlider*>(QStringLiteral("statusExposure"));
            QVERIFY(slider && slider->isVisibleTo(&w) && slider->isEnabled() && slider->value() == 0);
            QCOMPARE(w.statusInfoText(), QStringLiteral("Exposition : 0,00"));
            slider->setValue(-300);
            QCOMPARE(canvas->viewColor().hdr.exposure, -3.f);
            QCOMPARE(w.statusInfoText(), QStringLiteral("Exposition : -3,00"));
            QVERIFY(std::abs(centre() - 188) <= 1);
            QTest::mouseDClick(slider, Qt::LeftButton);
            QCOMPARE(canvas->viewColor().hdr.exposure, 0.f);
            QCOMPARE(s->history().count(), states);
            view.hdr = {};
            view.hdr.highlights = true;
            canvas->setViewColor(view);
            w.setStatusInfo(MainWindow::StatusInfo::Exposure32);
            QVERIFY(!slider->isEnabled());
            QCOMPARE(w.statusInfoText(), QStringLiteral("Compression des hautes lumières"));
            canvas->setViewColor({});
            int back = 0; // de retour avant le passage en 32 bits : rien à régler
            for (; s->doc().color.format.sample == img::SampleType::F32 && back < 50; ++back) s->undo();
            w.setStatusInfo(MainWindow::StatusInfo::Exposure32);
            QVERIFY(!slider->isVisibleTo(&w));
            QCOMPARE(w.statusInfoText(), QStringLiteral("L'exposition n'agit qu'en 32 bits"));
            while (back-- > 0) s->redo();
            w.setStatusInfo(MainWindow::StatusInfo::DocumentSizes);
            QVERIFY(!slider->isVisibleTo(&w));
        }
        // Outils : refusés, avec la raison
        QSignalSpy spoken(canvas, &CanvasWidget::refused);
        disconnect(canvas, &CanvasWidget::refused, &w, nullptr); // pas de boîte
        const auto press = [&](Tool t) {
            w.tools().tool = t;
            const qsizetype was = spoken.count();
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->rect().center());
            return spoken.count() > was;
        };
        QVERIFY(press(Tool::BackgroundEraser) && press(Tool::ColorReplacement));
        QVERIFY(spoken.last().first().toString().contains(QStringLiteral("32 bits")));
        s->undo();
        s->undo();
        QCOMPARE(s->doc().color.format.sample, img::SampleType::U16);
        QVERIFY(!press(Tool::BackgroundEraser));
        s->undo();
        const auto accept = [&](const char* id) {
            QTimer::singleShot(60, &w, [] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->defaultButton() ? box->defaultButton()->click() : box->accept();
                else if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
            });
            cmd(id)->trigger();
        };
        accept("image.mode.grayscale");
        QCOMPARE(s->doc().color.format.mode, img::ColorMode::Grayscale);
        QVERIFY(!cmd("image.adjustments.hueSaturation")->isEnabled() && !cmd("image.adjustments.channelMixer")->isEnabled() && cmd("image.adjustments.levels")->isEnabled());
        QVERIFY(press(Tool::RedEye) && press(Tool::ColorReplacement));
        if (s->doc().color.format.sample != img::SampleType::U8) cmd("image.mode.bits8")->trigger();
        accept("image.mode.bitmap");
        QCOMPARE(s->doc().color.format.mode, img::ColorMode::Bitmap);
        QVERIFY(!cmd("filter.blur.gaussianBlur")->isEnabled() && !cmd("image.adjustments.levels")->isEnabled() && cmd("image.adjustments.invert")->isEnabled());
        w.tools().gradient.classic = true; // le Dégradé classique refuse dès l'appui ; le mode Dégradé, au relâchement d'un tracé
        QVERIFY(press(Tool::Gradient) && press(Tool::PaintBucket) && press(Tool::MagicEraser));
    }

    // Boîtes : Couleurs indexées, Table des couleurs, Bitmap, Bichromie, profils ; l'aperçu ne laisse rien derrière lui
    void colorModeDialogs()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        Session* s = canvas->session();
        for (int x = 0; x < 60; ++x) s->doc().layer(0).pixels.fillRect({x, 0, 1, 40}, {static_cast<uint8_t>(x * 4), 90, static_cast<uint8_t>(255 - x * 4), 255});
        s->commit(QStringLiteral("x"));
        const QString captures = qEnvironmentVariable("IMAGINE_CAPTURES");
        const auto run = [&](const QString& id, const std::function<void(QDialog*)>& set, bool ok = true) {
            bool seen = false;
            QTimer::singleShot(60, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                seen = true;
                if (set) set(dlg);
                QTest::qWait(200); // l'aperçu
                if (!captures.isEmpty()) dlg->grab().save(captures + QLatin1Char('/') + id + QStringLiteral(".png"));
                ok ? dlg->accept() : dlg->reject();
            });
            w.command(id)->trigger();
            QVERIFY(seen);
        };
        const img::Document before = s->doc();
        const int steps = s->history().count();
        run(QStringLiteral("image.mode.indexedColor"), [](QDialog* d) {
            // Ordre, noms et traits des listes (PhotoCraft #29025) ; une action garde les rangs sans les traits
            const auto list = [d](const char* name) {
                QStringList out;
                auto* box = d->findChild<QComboBox*>(QLatin1String(name));
                for (int i = 0; i < box->count(); ++i) out << (box->itemData(i, Qt::AccessibleDescriptionRole).toString() == QLatin1String("separator") ? QStringLiteral("-") : box->itemText(i));
                return out.join(QLatin1Char('|'));
            };
            QCOMPARE(list("palette"), QStringLiteral("Exacte|Système (Mac OS)|Système (Windows)|Web|Uniforme|-|Locale (perceptive)|Locale (sélective)|Locale (adaptative)"));
            QCOMPARE(list("forced"), QStringLiteral("Aucune|-|Noir et blanc|Primaires|Web"));
            QCOMPARE(list("matte"), QStringLiteral("Aucun|-|Couleur de premier plan|Couleur d'arrière-plan|Blanc|Noir|Gris 50 %|Gris Netscape|-|Personnalisé…"));
            QCOMPARE(list("dither"), QStringLiteral("Aucun|-|Diffusion|Motif|Bruit"));
            QCOMPARE(d->findChild<QComboBox*>(QStringLiteral("palette"))->currentText(), QStringLiteral("Locale (sélective)"));
            std::vector<std::string> values, details;
            ActionsPanel::captureDialog(d, values, details);
            QVERIFY(std::ranges::find(values, "c:6") != values.end());
        }, false);
        QVERIFY(s->doc().color == before.color && s->history().count() == steps && !s->doc().color.table);
        run(QStringLiteral("image.mode.indexedColor"), [](QDialog* d) { d->findChild<QSpinBox*>(QStringLiteral("colors"))->setValue(8); });
        QCOMPARE(s->doc().color.format.mode, img::ColorMode::Indexed);
        QVERIFY(s->doc().color.table && s->doc().color.table->colors.size() <= 8);
        QCOMPARE(s->history().count(), steps + 1);
        // Aucun filtre sur l'image ; une couche alpha en prend encore (PhotoCraft #27244)
        QTRY_VERIFY(!w.command(QStringLiteral("filter.blur.boxBlur"))->isEnabled() && !w.command(QStringLiteral("filter.lastFilter"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("image.adjustments.invert"))->isEnabled());
        {
            // Calque Luminosité/Contraste refusé en Couleurs indexées : commande et bouton grisés, rien ne change ;
            // Correction sélective reste (PhotoCraft #25580)
            QVERIFY(!w.command(QStringLiteral("layer.newAdjustmentLayer.brightnessContrast"))->isEnabled());
            QVERIFY(w.command(QStringLiteral("layer.newAdjustmentLayer.selectiveColor"))->isEnabled());
            auto* button = w.panel(QStringLiteral("adjustments"))->findChild<QToolButton*>(QStringLiteral("adjust-%1").arg(static_cast<int>(img::Adjustment::Kind::BrightnessContrast)));
            QVERIFY(button && !button->isEnabled());
            const int layers = s->doc().layerCount();
            QMetaObject::invokeMethod(&w, [&] { w.command(QStringLiteral("layer.newAdjustmentLayer.brightnessContrast"))->activate(QAction::Trigger); });
            QApplication::processEvents();
            QCOMPARE(s->doc().layerCount(), layers);
            QCOMPARE(s->history().count(), steps + 1);
        }
        {
            // Gomme sur l'arrière-plan indexé (PhotoCraft #17683) : sous 50 % d'opacité, rien ; à 50 % et plus, un disque
            // net de l'entrée la plus proche de l'arrière-plan, même avec une forme floue
            w.setTool(Tool::Eraser);
            w.tools().background = Qt::black;
            w.tools().eraser.size = 20;
            w.tools().eraser.hardness = 0;
            w.tools().eraser.opacity = 0.4f;
            const img::Document plain = s->doc();
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({30.5, 20.5}).toPoint());
            for (int x = 20; x < 40; ++x) QVERIFY(s->doc().layer(0).pixels.pixel(x, 20) == plain.layer(0).pixels.pixel(x, 20));
            w.tools().eraser.opacity = 0.6f;
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({30.5, 20.5}).toPoint());
            const img::Rgba8 centre = s->doc().layer(0).pixels.pixel(30, 20);
            QVERIFY(s->doc().layer(0).pixels.pixel(38, 20) == centre && s->doc().layer(0).pixels.pixel(30, 12) == centre);
            QVERIFY(s->doc().layer(0).pixels.pixel(45, 20) == plain.layer(0).pixels.pixel(45, 20));
            s->undo();
            if (s->history().count() > steps + 1) s->undo();
            w.tools().eraser = penBrush(13, 1, 0);
            w.tools().background = Qt::white;
            // Densité − et +, Éponge et Goutte d'eau : pointeur interdit en couleurs indexées, pas en RVB (#12817)
            for (const Tool t : {Tool::Dodge, Tool::Burn, Tool::Sponge, Tool::Blur, Tool::Sharpen}) {
                w.setTool(t);
                QCOMPARE(canvas->cursor().shape() == Qt::ForbiddenCursor, t != Tool::Sharpen);
            }
            {
                // Retirer aussi, avec l'alerte à l'appui ; une couche alpha reste permise (PhotoCraft #32973)
                w.setTool(Tool::Remove);
                QCOMPARE(canvas->cursor().shape(), Qt::ForbiddenCursor);
                const int at = s->history().index();
                QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({30.5, 20.5}).toPoint());
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                QCOMPARE(box->text(), QStringLiteral("Impossible d'utiliser l'outil Retirer, car il ne fonctionne pas avec les images en couleurs indexées (convertissez l'image en couleurs RVB)."));
                box->accept();
                QCOMPARE(s->history().index(), at);
                QCOMPARE(canvas->removeWaiting(), 0);
            }
            // Crayon : l'opacité est un interrupteur à 50 % en couleurs indexées, jamais un mélange (#25530)
            w.setTool(Tool::Pencil);
            const auto pencil = w.tools().pencil;
            w.tools().pencil = penBrush(9, 1, 0);
            w.tools().foreground = Qt::black;
            w.tools().pencil.opacity = 0.49f;
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({30.5, 20.5}).toPoint());
            for (int x = 20; x < 40; ++x) QVERIFY(s->doc().layer(0).pixels.pixel(x, 20) == plain.layer(0).pixels.pixel(x, 20));
            w.tools().pencil.opacity = 0.5f;
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({30.5, 20.5}).toPoint());
            {
                const img::Document half = s->doc();
                while (s->history().count() > steps + 1 && s->history().index() > steps) s->undo();
                w.tools().pencil.opacity = 1;
                QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({30.5, 20.5}).toPoint());
                for (int x = 20; x < 40; ++x) QVERIFY(s->doc().layer(0).pixels.pixel(x, 20) == half.layer(0).pixels.pixel(x, 20));
                QVERIFY(half.layer(0).pixels.pixel(30, 20) != plain.layer(0).pixels.pixel(30, 20));
                s->undo();
            }
            w.tools().pencil = pencil;
            // Pot de peinture en couleurs indexées (#17747, #17748).
            w.setTool(Tool::PaintBucket);
            auto* mode = w.findChild<QComboBox*>("bucketMode");
            auto* aa = w.findChild<QCheckBox*>("bucketAntialias");
            QVERIFY(mode && aa && !aa->isEnabled());
            auto* model = qobject_cast<QStandardItemModel*>(mode->model());
            QVERIFY(model);
            QCOMPARE(mode->itemText(mode->findData(int(img::BlendMode::Normal))), QStringLiteral("Seuil"));
            for (int i = 0; i < mode->count(); ++i) {
                if (!mode->itemData(i).isValid()) continue;
                const auto m = static_cast<img::BlendMode>(mode->itemData(i).toInt());
                QCOMPARE(model->item(i)->isEnabled(), m == img::BlendMode::Normal || m == img::BlendMode::Dissolve);
            }
            const img::Document start = s->doc();
            const int index = s->history().index();
            QSignalSpy refused(canvas, &CanvasWidget::refused);
            disconnect(canvas, &CanvasWidget::refused, &w, nullptr);
            w.tools().bucket.mode = img::BlendMode::Clear;
            for (bool pattern : {true, false}) {
                w.tools().bucket.usePattern = pattern;
                QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({5.5, 5.5}).toPoint());
                QCOMPARE(refused.count(), 1);
                const auto alert = refused.takeFirst().first().toString();
                QVERIFY(alert.contains(QStringLiteral("indexées")) && alert.contains(QStringLiteral("RVB")));
                QCOMPARE(s->history().index(), index);
                QCOMPARE(s->doc().layer(0).pixels.revision(), start.layer(0).pixels.revision());
            }
            w.tools().bucket.mode = img::BlendMode::Normal;
            QVERIFY(!s->bucketFill(QPoint(5, 5), {0, 0, 0, 255}, 255, false, false, false, {.mode = img::BlendMode::Clear}));
            QCOMPARE(s->history().index(), index);
            QVERIFY(!s->bucketFill(QPoint(5, 5), {0, 0, 0, 255}, 255, false, false, false, {.opacity = 0.49f}));
            QCOMPARE(s->history().index(), index + 1);
            QCOMPARE(s->history().label(index + 1), QStringLiteral("Pot de peinture"));
            QCOMPARE(s->doc().layer(0).pixels.pixel(5, 5), start.layer(0).pixels.pixel(5, 5));
            s->undo();
            QCOMPARE(s->history().index(), index);
            QVERIFY(s->bucketFill(QPoint(5, 5), {0, 0, 0, 255}, 255, false, false, false, {.opacity = 1}));
            const img::Rgba8 normal = s->doc().layer(0).pixels.pixel(5, 5), normalFar = s->doc().layer(0).pixels.pixel(50, 30);
            s->undo();
            QVERIFY(s->bucketFill(QPoint(5, 5), {0, 0, 0, 255}, 255, false, true, false, {.opacity = 0.5f, .mode = img::BlendMode::Multiply}));
            const img::Rgba8 a = s->doc().layer(0).pixels.pixel(5, 5), b = s->doc().layer(0).pixels.pixel(50, 30);
            QVERIFY(a == normal && b == normalFar);
            s->undo();
            QVERIFY(s->doc().layer(0).pixels.pixel(5, 5) == start.layer(0).pixels.pixel(5, 5));
        }
        QVERIFY(w.command(QStringLiteral("image.mode.colorTable"))->isEnabled());
        run(QStringLiteral("image.mode.colorTable"), [](QDialog* d) {
            auto* t = d->findChild<QComboBox*>(QStringLiteral("table"));
            t->setCurrentIndex(t->count() - 1);
        });
        QCOMPARE(s->history().count(), steps + 2);
        QSettings().setValue(QStringLiteral("color/skipDiscard"), true);
        w.command(QStringLiteral("image.mode.grayscale"))->trigger();
        QCOMPARE(s->doc().color.format.mode, img::ColorMode::Grayscale);
        // État nommé comme la ligne du menu (PhotoCraft #15245)
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Niveaux de gris"));
        w.command(QStringLiteral("image.mode.bits16"))->trigger();
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("16 bits/couche"));
        // Gris 16 bits : ni Bitmap, ni Bichromie, ni Couleurs indexées (PhotoCraft #25416)
        for (const char* id : {"bitmap", "duotone", "indexedColor"}) QVERIFY2(!w.command(QStringLiteral("image.mode.") + QLatin1String(id))->isEnabled(), id);
        s->undo();
        for (const char* id : {"bitmap", "duotone", "indexedColor"}) QVERIFY2(w.command(QStringLiteral("image.mode.") + QLatin1String(id))->isEnabled(), id);
        // Bichromie : le document se montre à travers ses encres, ses pixels restent en gris
        run(QStringLiteral("image.mode.duotone"), [](QDialog* d) { d->findChild<QComboBox*>(QStringLiteral("type"))->setCurrentIndex(1); });
        QCOMPARE(s->doc().color.format.mode, img::ColorMode::Duotone);
        QCOMPARE(s->doc().color.duotone->inks.size(), size_t(2));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Bichromie"));
        // Changer les encres d'un document déjà en bichromie est une autre étape (PhotoCraft #29021)
        run(QStringLiteral("image.mode.duotone"), [](QDialog* d) { d->findChild<QComboBox*>(QStringLiteral("type"))->setCurrentIndex(2); });
        QCOMPARE(s->doc().color.duotone->inks.size(), size_t(3));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Options de bichromie"));
        w.command(QStringLiteral("image.mode.grayscale"))->trigger();
        {
            // Résolution de sortie : chaque pixel est celui du dessous, avant le seuil (PhotoCraft #28980)
            struct Case { int w, h; double ppi; int nw, nh; };
            for (const Case& k : {Case{192, 128, 36, 96, 64}, {192, 128, 100, 267, 178}, {192, 128, 144, 384, 256}, {122, 80, 100, 169, 111}}) {
                CanvasWidget* view = w.newDocument(k.w, k.h, true);
                Session* t = view->session();
                t->doc().resolution = 72;
                const auto light = [](int x, int y) { return (x * 7 + y * 5 + x * y) % 3 != 0; };
                for (int y = 0; y < k.h; ++y)
                    for (int x = 0; x < k.w; ++x)
                        if (!light(x, y)) t->doc().layer(0).pixels.fillRect({x, y, 1, 1}, {0, 0, 0, 255});
                t->commit(QStringLiteral("essai"));
                w.command(QStringLiteral("image.mode.grayscale"))->trigger();
                run(QStringLiteral("image.mode.bitmap"), [&](QDialog* d) {
                    d->findChild<QDoubleSpinBox*>(QStringLiteral("resolution"))->setValue(k.ppi);
                    d->findChild<QComboBox*>(QStringLiteral("method"))->setCurrentIndex(0);
                });
                QCOMPARE(t->doc().color.format.mode, img::ColorMode::Bitmap);
                QCOMPARE(QSize(t->doc().width(), t->doc().height()), QSize(k.nw, k.nh));
                int wrong = 0;
                for (int y = 0; y < k.nh; ++y)
                    for (int x = 0; x < k.nw; ++x) wrong += (t->doc().layer(0).pixelAt(x, y).r > 127) != light((2 * x + 1) * k.w / (2 * k.nw), (2 * y + 1) * k.h / (2 * k.nh));
                QCOMPARE(wrong, 0);
                t->setUnsaved(false);
                QVERIFY(w.closeDocumentView(view));
            }
            QCOMPARE(w.currentSession(), s);
        }
        {
            // La méthode choisie reste même quand la boîte est annulée, la Sortie seulement après OK (PhotoCraft #28997)
            QSettings().remove(QStringLiteral("dialogs/bitmapMethod"));
            QSettings().remove(QStringLiteral("dialogs/bitmapOutput"));
            CanvasWidget* view = w.newDocument(8, 8, true);
            view->session()->doc().resolution = 72;
            w.command(QStringLiteral("image.mode.grayscale"))->trigger();
            // Ce que montre la boîte, puis ce qu'on y règle ; fermée par OK, Annuler ou Échap
            const auto visit = [&](int method, double output, const std::function<void(QDialog*)>& close) {
                std::pair<int, double> shown{-1, 0};
                QTimer::singleShot(0, &w, [&] {
                    auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    if (!d) return;
                    auto* use = d->findChild<QComboBox*>(QStringLiteral("method"));
                    auto* out = d->findChild<QDoubleSpinBox*>(QStringLiteral("resolution"));
                    shown = {use->currentIndex(), out->value()};
                    use->setCurrentIndex(method);
                    out->setValue(output);
                    close(d);
                });
                w.command(QStringLiteral("image.mode.bitmap"))->trigger();
                return shown;
            };
            using Shown = std::pair<int, double>;
            QCOMPARE(visit(3, 150, [](QDialog* d) { d->reject(); }), (Shown{2, 72}));
            QCOMPARE(visit(1, 144, [](QDialog* d) { d->accept(); }), (Shown{3, 72}));
            view->session()->undo();
            QCOMPARE(visit(0, 150, [](QDialog* d) { QTest::keyClick(d, Qt::Key_Escape); }), (Shown{1, 144}));
            QCOMPARE(visit(0, 72, [](QDialog* d) { d->reject(); }), (Shown{0, 144}));
            view->session()->setUnsaved(false);
            QVERIFY(w.closeDocumentView(view));
            QSettings().remove(QStringLiteral("dialogs/bitmapOutput"));
            QCOMPARE(w.currentSession(), s);
        }
        {
            // Motif personnalisé : toujours là, grisé ailleurs, et il part du motif courant (PhotoCraft #29013)
            const img::Pattern first = w.tools().pattern;
            const auto& groups = PatternLibrary::instance().groups();
            const img::Pattern other = groups.back().items.back();
            QVERIFY(!(other.rgba == first.rgba && other.name == first.name));
            w.tools().pattern = other;
            const int before = s->history().count();
            QTimer::singleShot(0, &w, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                const auto closed = qScopeGuard([d] { d->reject(); });
                auto* list = d->findChild<PatternPicker*>(QStringLiteral("bitmapPatterns"));
                QVERIFY(list && list->isVisible() && !list->isEnabled());
                QVERIFY(list->currentItem());
                QCOMPARE(list->currentItem()->text(0), QString::fromStdString(other.name));
                d->findChild<QComboBox*>(QStringLiteral("method"))->setCurrentIndex(4);
                QVERIFY(list->isEnabled());
                if (!captures.isEmpty()) d->grab().save(captures + QStringLiteral("/bitmap-motif.png"));
            });
            w.command(QStringLiteral("image.mode.bitmap"))->trigger();
            QCOMPARE(s->history().count(), before);
            w.tools().pattern = first;
        }
        run(QStringLiteral("image.mode.bitmap"), {});
        QCOMPARE(s->doc().color.format.mode, img::ColorMode::Bitmap);
        QVERIFY(!w.command(QStringLiteral("layer.newAdjustmentLayer.brightnessContrast"))->isEnabled()); // PhotoCraft #25580
        {
            // Mode Masque refusé en Bitmap : l'alerte, pas de couche, rien de coché (PhotoCraft #25432)
            const size_t channels = s->doc().channels.size();
            const int before = s->history().count();
            bool alerted = false;
            QTimer::singleShot(0, [&] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()); box && box->objectName() == QStringLiteral("quickMaskBitmap")) {
                    alerted = true;
                    box->accept();
                }
            });
            w.command(QStringLiteral("select.editInQuickMaskMode"))->trigger();
            QVERIFY(alerted);
            QVERIFY(!s->inQuickMask() && s->doc().channels.size() == channels && s->history().count() == before);
            QVERIFY(!w.command(QStringLiteral("select.editInQuickMaskMode"))->isChecked());
        }
        QVERIFY(!w.command(QStringLiteral("edit.convertToProfile"))->isEnabled());
        for (int x = 0; x < 60; x += 7) {
            const img::Rgba8 c = s->doc().layer(0).pixels.pixel(x, 11);
            QVERIFY(c.r == 0 || c.r == 255);
        }
        // Profils : attribuer garde les valeurs, convertir garde l'aspect
        CanvasWidget* other = w.newDocument(60, 40, true);
        Session* o = other->session();
        o->doc().layer(0).pixels.fillRect({0, 0, 60, 40}, {200, 60, 40, 255});
        o->commit(QStringLiteral("x"));
        const auto shown = [&] {
            QApplication::processEvents();
            const QImage im = other->grab().toImage();
            return im.pixelColor(im.width() / 2, im.height() / 2);
        };
        QCOMPARE(shown(), QColor(200, 60, 40));
        const auto pick = [](QDialog* d) {
            if (auto* named = d->findChild<QRadioButton*>(QStringLiteral("named"))) named->setChecked(true);
            auto* p = d->findChild<QComboBox*>(QStringLiteral("profile"));
            p->setCurrentIndex(p->findData(QStringLiteral("display-p3")));
        };
        run(QStringLiteral("edit.convertToProfile"), pick);
        QVERIFY(o->doc().color.profile && o->doc().color.profile->description() == "Display P3");
        QVERIFY(o->doc().layer(0).pixels.pixel(5, 5).r < 195);
        const QColor kept = shown();
        QVERIFY(std::abs(kept.red() - 200) < 4 && std::abs(kept.green() - 60) < 4 && std::abs(kept.blue() - 40) < 4);
        // La vignette (Navigation) passe par la même conversion
        const QColor thumb = o->thumbnail(30).pixelColor(10, 10);
        QVERIFY(std::abs(thumb.red() - kept.red()) < 3);
        o->undo();
        run(QStringLiteral("edit.assignProfile"), pick);
        QCOMPARE(o->doc().layer(0).pixels.pixel(5, 5), (img::Rgba8{200, 60, 40, 255}));
        QVERIFY(shown().red() > 205); // plus vif sur l'écran sRVB
        QSettings().remove(QStringLiteral("color"));
    }

    // Convertir en profil demande s'il faut pixelliser les objets dynamiques (PhotoCraft #14265) : une seule étape ; l'action, elle, ne demande rien
    void convertProfileFlattensSmartObjects()
    {
        MainWindow w;
        CanvasWidget* c = w.newDocument(40, 30, true);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 40, 30}, {200, 60, 40, 255});
        s->commit(QStringLiteral("x"));
        int asked = 0;
        // answer : le bouton de la question ; vide, Échap
        const auto open = [&](const QString& answer, bool flat = false) {
            asked = 0;
            QTimer::singleShot(60, &w, [&, answer, flat] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                QVERIFY(!dlg->findChild<QCheckBox*>(QStringLiteral("rasterizePlaced")));
                dlg->findChild<QCheckBox*>(QStringLiteral("flatten"))->setChecked(flat);
                auto* p = dlg->findChild<QComboBox*>(QStringLiteral("profile"));
                p->setCurrentIndex(p->findData(QStringLiteral("display-p3")));
                QTimer::singleShot(60, &w, [&, answer] {
                    auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                    if (!box) return;
                    QCOMPARE(box->objectName(), QStringLiteral("convertSmartPrompt"));
                    QVERIFY(box->text().contains(QStringLiteral("autre profil")));
                    ++asked;
                    if (answer.isEmpty()) box->reject();
                    else box->findChild<QPushButton*>(answer)->click();
                });
                dlg->accept();
            });
            w.command(QStringLiteral("edit.convertToProfile"))->trigger();
        };
        open({}); // aucun objet dynamique : pas de question
        QTest::qWait(100);
        QCOMPARE(asked, 0);
        QVERIFY(s->doc().color.profile && s->doc().color.profile->description() == "Display P3");
        s->undo();
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        QVERIFY(s->doc().layer(0).smart);
        const img::Rgba8 before = s->doc().layer(0).pixels.pixel(5, 5);
        const int steps = s->history().index();
        open({}); // Annuler : rien ne se fait
        QCOMPARE(asked, 1);
        QCOMPARE(s->history().index(), steps);
        open(QStringLiteral("dontRasterize"));
        QCOMPARE(asked, 1);
        QVERIFY(s->doc().layer(0).smart && s->doc().color.profile->description() == "Display P3");
        const img::Rgba8 converted = s->doc().layer(0).pixels.pixel(5, 5);
        s->undo();
        open(QStringLiteral("rasterize"));
        QCOMPARE(asked, 1);
        QVERIFY(!s->doc().layer(0).smart && s->doc().color.profile->description() == "Display P3");
        QCOMPARE(s->doc().layer(0).pixels.pixel(5, 5), converted);
        s->undo(); // une étape
        QVERIFY(s->doc().layer(0).smart);
        QCOMPARE(s->doc().layer(0).pixels.pixel(5, 5), before);
        // L'étape d'une action
        using Op = img::atn::Op;
        img::ActionStep step{.command = img::kActionPhotoshopStep};
        step.values = {img::atn::value(Op{.kind = Op::Kind::ConvertProfile, .v = {1, 1, 0, 0, 1}, .text = "display-p3"})};
        w.findChild<ActionsPanel*>()->playSteps({step});
        QTRY_VERIFY(!s->doc().layer(0).smart);
        QCOMPARE(s->doc().layer(0).pixels.pixel(5, 5), converted);
    }

    // « Demander lors du collage » : deux profils RVB, convertir ou garder les valeurs, avec et sans sélection (série 372)
    void pasteProfileQuestion()
    {
        const img::ColorSettings was = img::colorSettings();
        const auto back = qScopeGuard([&] { img::colorSettings() = was; });
        img::colorSettings().askPaste = true;
        MainWindow w;
        const auto add = [&](const char* profile, img::Rgba8 color, img::SampleType depth = img::SampleType::U8) {
            img::Document d(20, 20);
            d.color.format.sample = depth;
            d.color.setProfile(img::IccProfile::builtin(profile));
            d.addLayer("a");
            img::fillColor(d.layer(0), d.bounds(), color, {}, {});
            Session* s = w.newDocument(20, 20, true)->session();
            s->doc() = std::move(d);
            s->commit(QStringLiteral("p"));
            return s;
        };
        const img::Rgba8 red{200, 60, 40, 255};
        int asked = 0;
        const auto paste = [&](const char* button) {
            asked = 0;
            QTimer timer;
            QObject::connect(&timer, &QTimer::timeout, &w, [&, button] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg || dlg->objectName() != QStringLiteral("pasteProfileDialog")) return;
                ++asked;
                if (!button) return dlg->reject();
                dlg->findChild<QRadioButton*>(QLatin1String(button))->setChecked(true);
                dlg->accept();
            });
            timer.start(20);
            w.command(QStringLiteral("edit.paste"))->trigger();
        };
        for (const auto depth : {img::SampleType::U8, img::SampleType::U16})
            for (const bool selected : {false, true}) {
                Session* from = add("adobe-rgb-compat", red, depth);
                if (selected) from->selectAll();
                w.command(QStringLiteral("edit.copy"))->trigger();
                Session* to = add("srgb", {255, 255, 255, 255}, depth);
                const auto top = [&] {
                    const img::Layer& l = *to->doc().activeLayer();
                    return l.pixels.pixel(10 - l.x, 10 - l.y);
                };
                paste(nullptr); // Annuler : rien
                QCOMPARE(asked, 1);
                QCOMPARE(to->doc().layerCount(), 1);
                paste("pasteKeep");
                QCOMPARE(asked, 1);
                QCOMPARE(to->doc().layerCount(), 2);
                QCOMPARE(top(), red);
                paste("pasteConvert");
                QCOMPARE(to->doc().layerCount(), 3);
                QVERIFY2(top().r > 210, qPrintable(QString::number(top().r))); // même apparence : plus de rouge en sRVB
                // Décochée, ou la règle RVB désactivée : pas de question
                img::colorSettings().askPaste = false;
                paste("pasteKeep");
                QCOMPARE(asked, 0);
                img::colorSettings().askPaste = true;
                img::colorSettings().policyRgb = img::ColorPolicy::Off;
                paste("pasteKeep");
                QCOMPARE(asked, 0);
                img::colorSettings().policyRgb = was.policyRgb;
                QCOMPARE(to->doc().layerCount(), 5);
                // Le même profil : pas de question
                add("adobe-rgb-compat", red, depth);
                paste("pasteKeep");
                QCOMPARE(asked, 0);
            }
        // Les trois règles désactivées grisent Collage et Profils manquants (PhotoCraft #14245)
        QTimer::singleShot(60, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto on = [&](const char* name) { return dlg->findChild<QCheckBox*>(QLatin1String(name))->isEnabled(); };
            for (const char* name : {"policyRgb", "policyCmyk", "policyGray"}) {
                QVERIFY(on("askPaste") && on("askMissing"));
                dlg->findChild<QComboBox*>(QLatin1String(name))->setCurrentIndex(0);
            }
            QVERIFY(!on("askPaste") && !on("askMissing") && on("askMismatch"));
            QVERIFY(dlg->findChild<QCheckBox*>(QStringLiteral("askPaste"))->isChecked());
            dlg->reject();
        });
        img::colorSettings().policyCmyk = img::colorSettings().policyGray = img::colorSettings().policyRgb = img::ColorPolicy::Preserve;
        w.command(QStringLiteral("edit.colorSettings"))->trigger();
    }

    // Edition › Couleurs… : réglages gardés, questions à l'ouverture ; Nouveau document dans un autre mode
    void colorSettingsAndNew()
    {
        const img::ColorSettings was = img::colorSettings();
        QSettings().remove(QStringLiteral("new"));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTimer::singleShot(60, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* rgb = dlg->findChild<QComboBox*>(QStringLiteral("workingRgb"));
            rgb->setCurrentIndex(rgb->findData(QStringLiteral("display-p3")));
            dlg->findChild<QCheckBox*>(QStringLiteral("askMissing"))->setChecked(true);
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) dlg->grab().save(dir + QStringLiteral("/couleurs.png"));
            dlg->accept();
        });
        w.command(QStringLiteral("edit.colorSettings"))->trigger();
        QCOMPARE(img::colorSettings().rgb, std::string("display-p3"));
        img::colorSettings() = was;
        colorui::loadSettings();
        QCOMPARE(img::colorSettings().rgb, std::string("display-p3"));
        QVERIFY(img::colorSettings().askMissing);
        // Ouvrir un fichier sans profil : la question ; Annuler n'ouvre rien, « Attribuer » pose l'espace de travail
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("a.png"));
        QImage im(8, 8, QImage::Format_RGB32);
        im.fill(Qt::red);
        im.setColorSpace(QColorSpace());
        QVERIFY(im.save(path));
        bool seen = false;
        const auto open = [&](bool accept, img::OpenAction action = img::OpenAction::AssignWorking) {
            seen = false;
            QTimer::singleShot(60, &w, [&, accept, action] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                seen = true;
                dlg->findChild<QRadioButton*>(QStringLiteral("open%1").arg(static_cast<int>(action)))->setChecked(true);
                accept ? dlg->accept() : dlg->reject();
            });
            return w.openFile(path);
        };
        const auto unsaved = [&] { return w.currentCanvas()->session()->isModified(); };
        QVERIFY(!open(false) && seen);
        QVERIFY(open(true) && seen);
        QVERIFY(w.currentCanvas()->session()->doc().color.profile);
        // Une réponse qui change le document le laisse à enregistrer (PhotoCraft #30907) : attribuer l'espace de travail, ou
        // convertir quand la règle est de garder les profils
        QVERIFY(unsaved());
        w.currentCanvas()->session()->setUnsaved(false);
        w.command(QStringLiteral("file.close"))->trigger();
        QVERIFY(open(true, img::OpenAction::Preserve) && seen && !unsaved());
        w.command(QStringLiteral("file.close"))->trigger();
        im.setColorSpace(QColorSpace(QColorSpace::AdobeRgb));
        QVERIFY(im.save(path));
        img::colorSettings().askMismatch = true;
        for (const auto policy : {img::ColorPolicy::Preserve, img::ColorPolicy::Convert}) {
            img::colorSettings().policyRgb = policy;
            for (const auto action : {img::OpenAction::Preserve, img::OpenAction::Convert, img::OpenAction::Discard}) {
                QVERIFY(open(true, action) && seen);
                QCOMPARE(unsaved(), action == img::OpenAction::Convert && policy == img::ColorPolicy::Preserve);
                w.currentCanvas()->session()->setUnsaved(false);
                w.command(QStringLiteral("file.close"))->trigger();
            }
        }
        img::colorSettings() = was;
        colorui::saveSettings();
        // Nouveau document : CMJN 16 bits, fond de la couleur imprimable ; Bitmap : 1 bit, pas de transparence
        const auto create = [&](int mode, int depth, const QString& profile) {
            QTimer::singleShot(60, &w, [=] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                auto* background = dlg->findChild<QComboBox*>(QStringLiteral("newDocBackground"));
                background->setCurrentIndex(3);
                dlg->findChild<QDoubleSpinBox*>(QStringLiteral("newDocWidth"))->setValue(0.2);
                dlg->findChild<QDoubleSpinBox*>(QStringLiteral("newDocHeight"))->setValue(0.2);
                dlg->findChild<QComboBox*>(QStringLiteral("newDocMode"))->setCurrentIndex(mode);
                auto* d = dlg->findChild<QComboBox*>(QStringLiteral("newDocDepth"));
                QCOMPARE(d->count(), mode == 0 ? 1 : 3);
                if (mode == 0) QCOMPARE(background->currentIndex(), 0);
                else background->setCurrentIndex(1);
                d->setCurrentIndex(depth);
                auto* p = dlg->findChild<QComboBox*>(QStringLiteral("newDocProfile"));
                if (!profile.isEmpty()) p->setCurrentIndex(p->findData(profile));
                dlg->findChild<QPushButton*>(QStringLiteral("newDocCreate"))->click();
            });
            w.command(QStringLiteral("file.new"))->trigger();
            return &w.currentCanvas()->session()->doc();
        };
        const img::Document* d = create(3, 1, {});
        QVERIFY((d->color.format == img::PixelFormat{img::ColorMode::Cmyk, img::SampleType::U16}) && !d->color.profile);
        QVERIFY(d->layer(0).pixels.pixel(2, 2).r < 60);
        d = create(0, 0, {});
        QVERIFY(d->color.format.mode == img::ColorMode::Bitmap && d->layer(0).background);
        d = create(2, 0, QStringLiteral("adobe-rgb-compat"));
        QVERIFY(d->color.profile && d->color.format.plainRgb8());
        QSettings().remove(QStringLiteral("new"));
        QSettings().remove(QStringLiteral("color"));
    }

    // Couleurs › « Fondre le texte avec un gamma » : coché à 1,45 ; une valeur saisie coche la case, le réglage est gardé
    // et la vue se redessine
    void textGammaSetting()
    {
        const img::ColorSettings was = img::colorSettings();
        QSettings().remove(QStringLiteral("color"));
        colorui::loadSettings();
        QVERIFY(img::colorSettings().textGammaOn);
        QCOMPARE(img::colorSettings().textGamma, 1.45f);
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        Session* s = canvas->session();
        s->fill(img::ToolColor{129, 129, 129, 255}, {}, QStringLiteral("Gris"), nullptr);
        img::TextContent t;
        t.text = "HHHH";
        t.size = 30;
        t.color = {0, 0.2f, 0.6f};
        t.m = {1, 0, 0, 1, 2, 32};
        s->newTextLayer(t);
        s->commit(QStringLiteral("Texte"));
        const auto shown = [&] {
            std::vector<uint8_t> px(60 * 40 * 4);
            s->doc().composite({0, 0, 60, 40}, px.data(), 60 * 4);
            return px;
        };
        const auto change = [&](const std::function<void(QCheckBox*, QDoubleSpinBox*)>& edit) {
            QTimer::singleShot(60, &w, [edit] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                auto* on = dlg->findChild<QCheckBox*>(QStringLiteral("textGammaOn"));
                auto* value = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("textGamma"));
                QVERIFY(on && value);
                edit(on, value);
                dlg->accept();
            });
            w.command(QStringLiteral("edit.colorSettings"))->trigger();
        };
        const auto blended = shown();
        change([](QCheckBox* on, QDoubleSpinBox* value) {
            QVERIFY(on->isChecked());
            QCOMPARE(value->value(), 1.45);
            on->setChecked(false);
            QVERIFY(value->isEnabled()); // la valeur reste, prête à resservir
        });
        QVERIFY(!img::colorSettings().textGammaOn);
        QCOMPARE(img::colorSettings().textGamma, 1.45f);
        const auto plain = shown();
        QVERIFY(plain != blended);
        change([](QCheckBox* on, QDoubleSpinBox* value) {
            QVERIFY(!on->isChecked());
            value->setValue(2.2);
            QVERIFY(on->isChecked());
        });
        QVERIFY(img::colorSettings().textGammaOn);
        QVERIFY(shown() != plain && shown() != blended);
        img::colorSettings() = was;
        colorui::loadSettings();
        QCOMPARE(img::colorSettings().textGamma, 2.2f);
        QSettings().setValue(QStringLiteral("color/textGamma"), 9); // hors de la plage
        colorui::loadSettings();
        QCOMPARE(img::colorSettings().textGamma, 1.45f);
        s->setUnsaved(false);
        QSettings().remove(QStringLiteral("color"));
        img::colorSettings() = was;
    }

    void selectionToShape()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(120, 80, true);
        Session* s = canvas->session();
        QAction* convert = w.command(QStringLiteral("select.convertToShape"));
        QVERIFY(!convert->isEnabled()); // sans sélection
        w.command(QStringLiteral("select.all"))->trigger();
        s->deselect();
        s->doc().setSelection(img::Mask::rect(120, 80, {20, 10, 40, 30}));
        emit s->selectionChanged();
        QTRY_VERIFY(convert->isEnabled());
        const int layers = s->doc().layerCount();
        // La boîte demande la tolérance (PhotoCraft #214) ; Annuler ne fait rien
        const auto answer = [&](bool accept) {
            QTimer watch;
            bool seen = false;
            QObject::connect(&watch, &QTimer::timeout, &watch, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                auto* tolerance = d ? d->findChild<QDoubleSpinBox*>(QStringLiteral("pathTolerance")) : nullptr;
                if (!tolerance) return;
                seen = d->windowTitle() == QLatin1String("Convertir en forme") && tolerance->value() == 2;
                accept ? d->accept() : d->reject();
            });
            watch.start(20);
            convert->trigger();
            return seen;
        };
        QVERIFY(answer(false));
        QCOMPARE(s->doc().layerCount(), layers);
        QVERIFY(answer(true));
        QCOMPARE(s->doc().layerCount(), layers + 1);
        const img::Layer& l = *s->doc().activeLayer();
        QVERIFY(l.shape && l.vmask);
        QCOMPARE(QString::fromStdString(l.name), QStringLiteral("Forme 1"));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Convertir en forme"));
        // La forme couvre le rectangle sélectionné
        std::vector<uint8_t> px(120 * 80 * 4);
        s->doc().composite({0, 0, 120, 80}, px.data(), 120 * 4);
        const auto rgb = [&](int x, int y) { return std::array<int, 3>{px[(y * 120 + x) * 4], px[(y * 120 + x) * 4 + 1], px[(y * 120 + x) * 4 + 2]}; };
        QVERIFY(rgb(40, 25) == (std::array<int, 3>{0, 0, 0})); // premier plan noir par défaut
        QVERIFY(rgb(5, 5) == (std::array<int, 3>{255, 255, 255}));
    }

    void selectSky()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(120, 80, true);
        Session* s = canvas->session();
        // Ciel bleu en haut, sol sombre en bas
        img::Layer& l = *s->doc().activeLayer();
        l.pixels.fillRect({-l.x, -l.y, 120, 40}, {90, 150, 240, 255});
        l.pixels.fillRect({-l.x, 40 - l.y, 120, 40}, {50, 70, 25, 255});
        QVERIFY(w.command(QStringLiteral("select.sky"))->isEnabled());
        w.command(QStringLiteral("select.sky"))->trigger();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Ciel"));
        QCOMPARE(int(s->doc().selection().at(60, 10)), 255);
        QCOMPARE(int(s->doc().selection().at(60, 70)), 0);
        // Sans ciel : rien ne change, un message dans la barre d'état
        s->deselect();
        l.pixels.fillRect({-l.x, -l.y, 120, 40}, {50, 70, 25, 255});
        const int states = s->history().index();
        w.command(QStringLiteral("select.sky"))->trigger();
        QCOMPARE(s->history().index(), states);
        QVERIFY(s->doc().selection().empty());
    }

    void focusArea()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(160, 100, true);
        Session* s = canvas->session();
        s->addLayer();
        // Moitié gauche nette (damier fin), moitié droite lisse
        img::Layer& l = *s->doc().activeLayer();
        for (int y = 0; y < 100; ++y)
            for (int x = 0; x < 160; ++x) {
                const uint8_t v = x < 80 ? (((x / 2) + (y / 2)) % 2 ? 230 : 25) : static_cast<uint8_t>(80 + y);
                l.pixels.fillRect({x - l.x, y - l.y, 1, 1}, {v, v, v, 255});
            }
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        QVERIFY(w.command(QStringLiteral("select.focusArea"))->isEnabled());
        const auto run = [&](int output, bool accept) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, timer, [timer, output, accept, s] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!d || d->objectName() != QLatin1String("focusAreaDialog")) return;
                timer->stop();
                timer->deleteLater();
                const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
                // Aperçu : la zone est déjà montrée en sélection
                QVERIFY(s->doc().selection().at(30, 50) == 255);
                QVERIFY(s->doc().selection().at(130, 50) == 0);
                auto* range = d->findChild<QDoubleSpinBox*>("focusAreaRange");
                auto* automatic = d->findChild<QCheckBox*>("focusAreaRangeAuto");
                auto* noise = d->findChild<QDoubleSpinBox*>("focusAreaNoise");
                auto* noiseAuto = d->findChild<QCheckBox*>("focusAreaNoiseAuto");
                QVERIFY(range && automatic && noise && noiseAuto);
                QVERIFY(automatic->isChecked() && noiseAuto->isChecked());
                const double suggested = range->value();
                QVERIFY(suggested > 4 && suggested < 7.5);
                automatic->setChecked(false);
                QCOMPARE(range->value(), suggested);
                range->setValue(0);
                QCOMPARE(s->doc().selection().at(130, 50), 255);
                noiseAuto->setChecked(false);
                noise->setValue(.8);
                QCOMPARE(s->doc().selection().at(130, 50), 255);
                automatic->setChecked(true);
                QCOMPARE(s->doc().selection().at(130, 50), 0);
                noiseAuto->setChecked(true);
                QCOMPARE(noise->value(), 0.);
                QCOMPARE(range->value(), suggested);
                d->findChild<QComboBox*>(QStringLiteral("focusAreaOutput"))->setCurrentIndex(output);
                if (const char* dir = std::getenv("IMAGINE_CAPTURES"); dir && output == 0) d->grab().save(QStringLiteral("%1/zone-mise-au-point.png").arg(QLatin1String(dir)));
                accept ? d->accept() : d->reject();
            });
            timer->start(10);
            w.command(QStringLiteral("select.focusArea"))->trigger();
        };
        const int states = s->history().index();
        run(0, false); // Annuler : ni sélection ni état
        QVERIFY(s->doc().selection().empty());
        QCOMPARE(s->history().index(), states);
        run(0, true);
        QCOMPARE(label(), QStringLiteral("Zone de mise au point"));
        QCOMPARE(int(s->doc().selection().at(30, 50)), 255);
        QCOMPARE(int(s->doc().selection().at(130, 50)), 0);
        s->deselect();
        // Masque de fusion : le calque reçoit un masque qui laisse voir la zone, sans sélection
        run(1, true);
        QVERIFY(s->doc().activeLayer()->mask.has_value());
        QCOMPARE(int(s->doc().activeLayer()->mask->value(30, 50)), 255);
        QCOMPARE(int(s->doc().activeLayer()->mask->value(130, 50)), 0);
        QVERIFY(s->doc().selection().empty());
        s->deleteMask();
        // Nouveau calque : la zone copiée dans un calque au-dessus
        const int layers = s->doc().layerCount();
        run(2, true);
        QCOMPARE(s->doc().layerCount(), layers + 1);
        QVERIFY(s->doc().activeLayer()->pixelAt(30, 50).a == 255 && s->doc().activeLayer()->pixelAt(130, 50).a == 0);
        // Nouveau document
        const int docs = w.findChildren<CanvasWidget*>().size();
        run(4, true);
        QTRY_COMPARE(w.findChildren<CanvasWidget*>().size(), docs + 1);
    }

    // Lot 86 : couper, coller et supprimer (PhotoCraft #29616, #29308, #29687, #30495, #30496, #32055, #30544)
    void layerEditsOfPhotoCraft286()
    {
        const auto make = [] {
            img::Document doc(32, 32);
            img::Layer back, red;
            back.name = "Arrière-plan";
            back.background = true;
            back.pixels.fillRect({0, 0, 32, 32}, {255, 255, 255, 255});
            red.name = "rouge";
            red.pixels.fillRect({0, 0, 32, 32}, {255, 0, 0, 255});
            doc.restore({back, red}, 1);
            return doc;
        };
        const auto rect = [](Session& s, int x, int y, int w, int h) {
            std::vector<uint8_t> m(size_t(s.doc().width()) * s.doc().height());
            for (int j = y; j < y + h; ++j)
                for (int i = x; i < x + w; ++i) m[size_t(j) * s.doc().width() + i] = 255;
            s.selectMask(img::Mask::fromBytes(s.doc().width(), s.doc().height(), m.data(), s.doc().width()), QStringLiteral("Rectangle"));
        };
        const auto label = [](Session& s) { return QString::fromStdString(s.history().label(s.history().index())); };
        const img::ToolColor blue{0, 0, 255, 255};
        for (const int active : {1, 0}) { // un calque, puis l'arrière-plan : la sélection part dans la même étape
            Session s(make(), QStringLiteral("Ouvrir"));
            s.setActiveLayer(active);
            rect(s, 4, 4, 8, 8);
            const int states = s.history().count();
            QVERIFY(s.clearSelected(QStringLiteral("Couper"), blue, true));
            QVERIFY(!s.doc().hasSelection());
            QCOMPARE(s.history().count(), states + 1);
            s.undo();
            QVERIFY(s.doc().hasSelection() && s.doc().layer(active).pixelAt(6, 6).a == 255);
            QVERIFY(s.clearSelected(QStringLiteral("Effacer"), blue)); // Effacer la garde
            QVERIFY(s.doc().hasSelection());
        }
        {
            Session s(make(), QStringLiteral("Ouvrir")); // un masque ciblé la garde aussi
            s.addMask(Session::MaskKind::RevealAll);
            s.setEditingMask(true);
            rect(s, 4, 4, 8, 8);
            QVERIFY(s.clearSelected(QStringLiteral("Couper"), {0, 0, 0, 255}, true));
            QVERIFY(s.doc().hasSelection());
            // Une copie d'ailleurs, encre au coin d'une grande marge : posée au centre de la sélection
            QImage clip(20, 20, QImage::Format_RGBA8888_Premultiplied);
            clip.fill(Qt::transparent);
            for (int j = 0; j < 4; ++j)
                for (int i = 0; i < 4; ++i) clip.setPixelColor(i, j, Qt::black);
            rect(s, 20, 20, 8, 8);
            s.pasteImage(clip, {{}, QPoint(0, 0), false, false});
            QCOMPARE(s.doc().selection().bounds(), (img::Rect{22, 22, 4, 4}));
            QCOMPARE(int(s.doc().activeLayer()->mask->value(23, 23)), 0);
            QCOMPARE(int(s.doc().activeLayer()->mask->value(21, 21)), 255);
        }
        {
            Session s(make(), QStringLiteral("Ouvrir")); // Coller dedans : un calque affiché, sauf vers un masque
            QVERIFY(!s.canPasteInto());
            rect(s, 4, 4, 8, 8);
            QVERIFY(s.canPasteInto());
            s.doc().layer(1).visible = false;
            QVERIFY(!s.canPasteInto());
        }
        {
            Session s(make(), QStringLiteral("Ouvrir")); // Calque par Copier, par Couper : l'aspect du calque d'origine
            const auto style = [] {
                img::LayerStyle fx;
                fx.items.push_back({});
                return std::make_shared<const img::LayerStyle>(fx);
            }();
            s.doc().layer(1).opacity = 204;
            s.doc().layer(1).blend = img::BlendMode::Multiply;
            s.doc().layer(1).style = style;
            s.commit(QStringLiteral("Aspect"));
            for (const bool cut : {false, true}) {
                rect(s, 0, 0, 16, 32);
                QVERIFY(s.layerVia(cut, blue));
                const img::Layer& l = *s.doc().activeLayer();
                QVERIFY(l.opacity == 204 && l.blend == img::BlendMode::Multiply && bool(l.style) == !cut);
                s.undo();
                s.undo();
            }
            QVERIFY(!s.doc().hasSelection());
            // Tout verrouiller refuse la copie de pixels sélectionnés, pas celle du calque entier (PhotoCraft #30556)
            s.doc().layer(1).locks = img::LockAll;
            QVERIFY(s.layerVia(false, blue) && s.doc().activeLayer()->locks == 0);
            s.undo();
            rect(s, 0, 0, 16, 32);
            s.doc().layer(1).locks = img::LockAll; // Annuler l'a rendu à l'état commis
            QVERIFY(!s.layerVia(false, blue) && s.viaLocked(false));
            s.doc().layer(1).locks = 0;
            s.deselect();
            // Le nom de l'état : plusieurs calques et un groupe se dupliquent (PhotoCraft #30551)
            const auto label = [&] { return s.history().label(s.history().index()); };
            QVERIFY(s.layerVia(false, blue));
            QCOMPARE(label(), QStringLiteral("Calque par Copier"));
            s.undo();
            s.setLayerSelection({0, 1}, 1);
            QVERIFY(s.layerVia(false, blue));
            QCOMPARE(label(), QStringLiteral("Dupliquer le calque")); // PhotoCraft #14611
            s.undo();
            s.setLayerSelection({1}, 1);
            QVERIFY(s.groupSelected(QStringLiteral("Groupe")));
            QVERIFY(s.doc().activeLayer()->group && s.layerVia(false, blue));
            QCOMPARE(label(), QStringLiteral("Dupliquer le calque"));
            s.undo();
            s.undo();
            s.setLayerSelection({1}, 1);
            QVERIFY(s.layerVia(true, blue));
            QVERIFY(s.doc().activeLayer()->opacity == 255 && s.doc().activeLayer()->blend == img::BlendMode::Normal);
        }
        // Suppression : la ligne sous la plus haute supprimée, dans les deux ordres de sélection
        const auto named = [](const char* name, bool group = false, int depth = 0) {
            img::Layer l;
            l.name = name;
            l.group = group;
            l.depth = depth;
            return l;
        };
        for (const bool group : {false, true}) {
            img::Document doc = make();
            doc.restore({named("A"), named("B"), named("C"), named("D", group)}, 3);
            Session s(std::move(doc), QStringLiteral("Ouvrir"));
            s.setActiveLayer(1);
            s.toggleLayerSelected(3);
            s.removeLayer();
            QCOMPARE(QString::fromStdString(s.doc().activeLayer()->name), QStringLiteral("C"));
            QCOMPARE(label(s), QStringLiteral("Supprimer le calque"));
        }
        {
            img::Document doc = make();
            doc.restore({named("A"), named("B"), named("C", false, 1), named("G", true)}, 2);
            Session s(std::move(doc), QStringLiteral("Ouvrir"));
            s.removeLayer(); // seul de son groupe : le groupe devient actif
            QCOMPARE(QString::fromStdString(s.doc().activeLayer()->name), QStringLiteral("G"));
            s.removeLayer();
            QCOMPARE(QString::fromStdString(s.doc().activeLayer()->name), QStringLiteral("B"));
            QCOMPARE(label(s), QStringLiteral("Supprimer le groupe"));
            s.setActiveLayer(0);
            s.removeLayer(); // rien dessous : celui du dessus
            QCOMPARE(QString::fromStdString(s.doc().activeLayer()->name), QStringLiteral("B"));
        }
    }

    // Lot 86 : Correction automatique sur ce que le panneau Couches cible (PhotoCraft #30420)
    void autoAdjustTargets()
    {
        using A = img::AutoLevels;
        const uint8_t bands[4][3] = {{60, 50, 40}, {100, 85, 70}, {140, 120, 100}, {180, 160, 140}};
        const auto make = [&] {
            img::Document doc(40, 10);
            img::Layer l;
            for (int k = 0; k < 4; ++k) l.pixels.fillRect({k * 10, 0, 10, 10}, {bands[k][0], bands[k][1], bands[k][2], 255});
            doc.restore({l}, 0);
            return doc;
        };
        const auto shown = [](Session& s, int k) {
            const img::Rgba8 c = s.doc().layer(0).pixelAt(k * 10 + 5, 5);
            return QList<int>{c.r, c.g, c.b};
        };
        {
            Session s(make(), QStringLiteral("Ouvrir")); // le rouge seul : les autres couches restent
            s.selectChannel(0, false);
            QVERIFY(s.canAutoAdjust(A::Tone) && s.canAutoAdjust(A::Contrast) && !s.canAutoAdjust(A::Color));
            QVERIFY(s.autoAdjust(A::Tone));
            // Calque masqué, aux pixels verrouillés ou à plusieurs : refusés tous les trois (PhotoCraft #30439)
            Session t(make(), QStringLiteral("Ouvrir"));
            const auto offered = [&t] { return int(t.canAutoAdjust(A::Tone)) + int(t.canAutoAdjust(A::Contrast)) + int(t.canAutoAdjust(A::Color)); };
            QCOMPARE(offered(), 3);
            t.setLayerVisible(0, false);
            QCOMPARE(offered(), 0);
            QVERIFY(!t.autoAdjust(A::Tone));
            t.setLayerVisible(0, true);
            t.setLayerLocks(0, img::LockPixels);
            QCOMPARE(offered(), 0);
            t.setLayerLocks(0, img::LockTransparency);
            QCOMPARE(offered(), 3);
            t.doc().addLayer("autre");
            t.setActiveLayer(0);
            QCOMPARE(offered(), 3);
            t.toggleLayerSelected(1);
            QCOMPARE(int(t.doc().selectedLayers().size()), 2);
            QCOMPARE(offered(), 0);
            QCOMPARE(shown(s, 0), (QList<int>{0, 50, 40}));
            QCOMPARE(shown(s, 1), (QList<int>{85, 85, 70}));
            QCOMPARE(shown(s, 2), (QList<int>{170, 120, 100}));
            QCOMPARE(shown(s, 3), (QList<int>{255, 160, 140}));
        }
        for (const auto& [kind, first, last] : {std::tuple{A::Tone, QList<int>{60, 0, 0}, QList<int>{180, 255, 255}},
                                                std::tuple{A::Contrast, QList<int>{60, 21, 0}, QList<int>{180, 255, 213}}}) {
            Session s(make(), QStringLiteral("Ouvrir")); // le vert et le bleu
            s.selectChannel(1, false);
            s.selectChannel(2, true);
            QCOMPARE(int(s.colorTarget()), 6);
            QVERIFY(s.autoAdjust(kind));
            QCOMPARE(shown(s, 0), first);
            QCOMPARE(shown(s, 3), last);
        }
        // Une couche alpha, puis un masque : 80 et 160 vont aux deux bouts, l'image reste
        for (const bool mask : {false, true}) {
            Session s(make(), QStringLiteral("Ouvrir"));
            std::vector<uint8_t> plane(400);
            for (size_t i = 0; i < plane.size(); ++i) plane[i] = i % 40 < 20 ? 80 : 160;
            const img::Mask values = img::Mask::fromBytes(40, 10, plane.data(), 40);
            if (mask) {
                QVERIFY(s.addMask(Session::MaskKind::RevealAll));
                s.doc().layer(0).mask->pixels.fillRect({0, 0, 20, 10}, {80, 80, 80, 255});
                s.doc().layer(0).mask->pixels.fillRect({20, 0, 20, 10}, {160, 160, 160, 255});
                s.setEditingMask(true);
            } else {
                s.selectMask(values, QStringLiteral("x"));
                QVERIFY(s.saveSelection(-1, QStringLiteral("a"), img::Mask::Op::Replace));
                s.deselect();
                s.selectChannel(3, false);
            }
            QVERIFY(s.canAutoAdjust(A::Tone) && !s.canAutoAdjust(A::Color));
            QVERIFY(s.autoAdjust(A::Tone));
            const auto at = [&](int x) { return mask ? int(s.doc().layer(0).mask->value(x, 5)) : int(s.doc().channels[0].plane.value(x, 5)); };
            QCOMPARE(at(5), 0);
            QCOMPARE(at(30), 255);
            QCOMPARE(shown(s, 1), (QList<int>{100, 85, 70}));
        }
    }

    // Lot 86 : panneau Couches et historique (PhotoCraft #29057, #29065, #29289, #29522, #31478)
    void channelsOfPhotoCraft286()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 50, true);
        Session* s = canvas->session();
        const auto rect = [&](int l, int t, int r, int b) { s->selectMask(img::Mask::rect(60, 50, {l, t, r - l, b - t}), QStringLiteral("Rectangle")); };
        rect(10, 10, 30, 30);
        QVERIFY(s->saveSelection(-1, QStringLiteral("zone"), img::Mask::Op::Replace));
        s->selectChannel(3, false);
        ChannelsPanel* panel = nullptr; // fermé, il n'est pas un enfant de la fenêtre
        for (QWidget* x : QApplication::allWidgets())
            if (x->objectName() == QStringLiteral("channelsPanel")) panel = qobject_cast<ChannelsPanel*>(x);
        QVERIFY(panel);
        if (!panel->isVisible()) w.command(QStringLiteral("window.panel.channels"))->trigger();
        if (!panel->isVisible())
            if (auto* dock = qobject_cast<ads::CDockWidget*>(panel->parentWidget())) dock->toggleView(true);
        QTRY_VERIFY(panel->isVisible());
        auto* load = panel->findChild<QToolButton*>(QStringLiteral("loadChannel"));
        auto* keep = panel->findChild<QToolButton*>(QStringLiteral("saveChannel"));
        QVERIFY(load && keep);
        const auto click = [&](QToolButton* b, Qt::KeyboardModifiers mods) {
            QCoreApplication::processEvents();
            QVERIFY2(b->isEnabled() && b->isVisible() && s->alphaTarget() == 0, qPrintable(QStringLiteral("%1 %2 %3").arg(b->isEnabled()).arg(b->isVisible()).arg(s->alphaTarget())));
            QTest::mouseClick(b, Qt::LeftButton, mods);
            QCoreApplication::processEvents();
        };
        // Charger : Maj ajoute, Alt soustrait, les deux intersectent
        for (const auto& [mods, inside] : {std::pair<Qt::KeyboardModifiers, QList<int>>{Qt::NoModifier, {1, 1, 0}},
                                           std::pair<Qt::KeyboardModifiers, QList<int>>{Qt::ShiftModifier, {1, 1, 1}},
                                           std::pair<Qt::KeyboardModifiers, QList<int>>{Qt::AltModifier, {0, 0, 1}},
                                           std::pair<Qt::KeyboardModifiers, QList<int>>{Qt::ShiftModifier | Qt::AltModifier, {0, 1, 0}}}) {
            rect(20, 15, 45, 35);
            click(load, mods);
            const img::Mask& m = s->doc().selection();
            QCOMPARE((QList<int>{m.at(12, 12) > 127, m.at(25, 20) > 127, m.at(40, 32) > 127}), inside);
        }
        // Copies d'une couche : « zone copie », puis « zone copie 2 »
        QCOMPARE(QString::fromStdString(s->doc().channelCopyName("zone", Session::copySuffix())), QStringLiteral("zone copie"));
        s->doc().channels.push_back(s->doc().channels[0]);
        s->doc().channels.back().name = "zone copie";
        QCOMPARE(QString::fromStdString(s->doc().channelCopyName("zone", Session::copySuffix())), QStringLiteral("zone copie 2"));
        QCOMPARE(QString::fromStdString(s->doc().channelCopyName("zone copie", Session::copySuffix())), QStringLiteral("zone copie 2"));
        s->doc().channels.pop_back();
        // La touche à gauche du 1 : les couleurs reviennent, ou partent quand une autre couche se montre
        s->setChannelVisible(-1, false);
        s->setChannelVisible(3, true);
        QVERIFY(!img::allColorsShown(s->doc()));
        s->toggleColorChannels();
        QVERIFY(img::allColorsShown(s->doc()) && s->doc().channels[0].visible);
        s->toggleColorChannels();
        QVERIFY(!s->doc().colorShown[0] && !s->doc().colorShown[1] && s->doc().channels[0].visible);
        s->toggleColorChannels();
        // Nouvelle couche : Annuler rend la cible d'avant, Rétablir la nouvelle couche
        s->selectChannel(-1, false);
        s->deselect();
        QVERIFY(s->newChannel(QStringLiteral("Alpha neuve")));
        QCOMPARE(s->alphaTarget(), 1);
        s->undo();
        QCOMPARE(s->alphaTarget(), -1);
        s->redo();
        QCOMPARE(s->alphaTarget(), 1);
        s->selectChannel(-1, false);
        // Ajouter un masque : Rétablir le cible de nouveau
        s->addLayer();
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        QVERIFY(s->editingMask());
        s->undo();
        QVERIFY(!s->editingMask());
        s->redo();
        QVERIFY(s->editingMask());
    }

    // Lot 86 : commandes grisées et valeurs montrées (PhotoCraft #27147, #27155, #28417, #30483, #31405, #31406, #31697, #32061)
    void greyedCommandsOfPhotoCraft286()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(60, 50, true);
        Session* s = canvas->session();
        const auto on = [&](const char* id) {
            QCoreApplication::processEvents();
            emit s->layersChanged();
            QCoreApplication::processEvents();
            return w.command(QLatin1String(id))->isEnabled();
        };
        QVERIFY(!on("layer.groupLayers")); // l'arrière-plan seul ne se groupe pas
        QVERIFY(on("select.colorRange"));
        s->addLayer();
        QVERIFY(on("layer.groupLayers"));
        s->toggleQuickMask();
        for (const char* id : {"select.colorRange", "select.focusArea", "select.subject", "image.mode.cmyk", "image.autoColor", "image.adjustments.hueSaturation", "edit.copyMerged"})
            QVERIFY2(!on(id), id);
        QVERIFY(on("image.adjustments.invert"));
        s->toggleQuickMask();
        for (const char* id : {"select.colorRange", "select.focusArea", "image.mode.cmyk"}) QVERIFY2(on(id), id);
        // Trois calques avec un contenu, sans l'arrière-plan, se répartissent
        const auto paint = [&](int x) {
            s->doc().activeLayer()->pixels.fillRect({x, 5, 5, 5}, {255, 0, 0, 255});
            s->commit(QStringLiteral("x"));
        };
        paint(5);
        s->addLayer();
        paint(20);
        s->setLayerSelection({0, 1, 2}, 2);
        QVERIFY(!s->canDistribute());
        s->addLayer();
        paint(45);
        s->setLayerSelection({1, 2, 3}, 3);
        QVERIFY(s->canDistribute());
        QVERIFY(s->distributeLayers(4));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Répartir les centres horizontaux"));
        // Déjà répartis : une étape quand même (PhotoCraft #30488)
        const int spread = s->history().index();
        QVERIFY(s->distributeLayers(4));
        QCOMPARE(s->history().index(), spread + 1);
        // Plusieurs calques : les valeurs du plus haut, quel que soit le dernier cliqué
        s->doc().layer(1).opacity = 51;
        s->doc().layer(3).opacity = 204;
        auto* panel = w.findChild<LayersPanel*>();
        QVERIFY(panel);
        for (const int active : {1, 3}) {
            s->setLayerSelection({1, 3}, active);
            QCoreApplication::processEvents();
            bool shown = false;
            for (const auto* box : panel->findChildren<QSpinBox*>()) shown = shown || box->value() == 80;
            QVERIFY(shown);
        }
        // Rapprocher plusieurs calques, puis Inverser
        s->setLayerSelection({1, 2}, 2);
        const uint64_t top = s->doc().layer(3).uid;
        s->arrangeLayers(1, QStringLiteral("Rapprocher"));
        QCOMPARE(s->doc().layer(1).uid, top);
        s->undo();
        QCOMPARE(s->doc().layer(3).uid, top);
    }

    // Lot 86 : Proportions fixes au bord de l'image (PhotoCraft #27082)
    void fixedRatioAtTheEdge()
    {
        const QRect image(0, 0, 800, 600);
        for (const auto& [rw, rh] : {std::pair{1., 1.}, std::pair{16., 9.}, std::pair{2., 3.}})
            for (const auto& [from, to] : {std::pair{QPointF(700, 100), QPointF(900, 300)}, std::pair{QPointF(700, 500), QPointF(900, 700)},
                                           std::pair{QPointF(-60, 100), QPointF(200, 320)}, std::pair{QPointF(850, 650), QPointF(500, 300)}}) {
                const QRect got = CanvasWidget::ratioRectInside(from, to, rw, rh, image);
                QVERIFY(got.width() > 1 && got.height() > 1 && image.contains(got));
                QVERIFY(std::abs(got.width() - got.height() * rw / rh) <= std::max(rw / rh, 1.));
            }
        QCOMPARE(CanvasWidget::ratioRectInside({100, 100}, {150, 120}, 2, 1, image), QRect(100, 100, 40, 20)); // loin du bord : ce qui tient dans le tracé (#18142)
    }

    // Lot 86 : la touche Suppr sur un masque, l'aplatissement et le rognage (PhotoCraft #28363, #26687)
    void deletedMaskAndTrim()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(60, 50, true);
        Session* s = canvas->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({5, 5, 10, 10}, {255, 0, 0, 255});
        s->commit(QStringLiteral("x"));
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        s->setEditingMask(true);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        canvas->setFocus();
        QCoreApplication::processEvents();
        QTest::keyClick(canvas, Qt::Key_Delete);
        QCOMPARE(s->doc().layerCount(), 2);
        QVERIFY(!s->doc().layer(1).mask);
        QCoreApplication::processEvents();
        QTest::keyClick(canvas, Qt::Key_Delete);
        QCOMPARE(s->doc().layerCount(), 1);
    }

    // Lot 86 : questions, refus et Pipette tenue (PhotoCraft #26687, #27174, #27175, #29093, #30524, #30584, #32063)
    void askedAndRefusedOfPhotoCraft286()
    {
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        // Rogner : Pixels transparents est grisé sous un arrière-plan affiché, et la commande le refuse
        const auto trim = [&] {
            bool offered = false;
            QTimer::singleShot(60, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                offered = dlg->findChild<QRadioButton*>(QStringLiteral("trimTransparent"))->isEnabled();
                dlg->reject();
            });
            w.command(QStringLiteral("image.trim"))->trigger();
            return offered;
        };
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({5, 5, 10, 10}, {255, 0, 0, 255});
        s->commit(QStringLiteral("x"));
        QVERIFY(!trim());
        QVERIFY(!s->trim(img::TrimBasis::Transparent, {}));
        QCOMPARE(s->doc().width(), 200);
        s->setLayerVisible(0, false);
        QVERIFY(trim());
        // Aplatir demande avant de perdre un calque masqué
        const auto flatten = [&](QMessageBox::StandardButton b) {
            QTimer::singleShot(60, &w, [b] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box && box->objectName() == QStringLiteral("flattenHiddenAsk"));
                box->button(b)->click();
            });
            w.command(QStringLiteral("layer.flattenImage"))->trigger();
        };
        flatten(QMessageBox::Cancel);
        QCOMPARE(s->doc().layerCount(), 2);
        flatten(QMessageBox::Ok);
        QCOMPARE(s->doc().layerCount(), 1);
        s->undo();
        s->setLayerVisible(0, true);
        // Appliquer le masque : le verrou des pixels ne l'empêche pas, Tout verrouiller si
        s->setActiveLayer(1);
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        s->setLayerLocks(1, img::LockAll);
        QVERIFY(!s->canApplyMask());
        s->setLayerLocks(1, img::LockPixels);
        QVERIFY(s->canApplyMask());
        s->applyMask();
        QVERIFY(!s->doc().layer(1).mask);
        s->setLayerLocks(1, 0);
        // Sans calque actif, un nouveau calque entre dans le groupe ouvert du dessus
        QVERIFY(s->groupSelected(QStringLiteral("G")));
        s->setGroupExpanded(2, true);
        s->deselectLayers();
        s->addLayer();
        QCOMPARE(s->doc().parentOf(s->doc().active()), 3);
        s->undo();
        s->setGroupExpanded(2, false);
        s->deselectLayers();
        s->addLayer();
        QCOMPARE(s->doc().parentOf(s->doc().active()), -1);
        // La Pipette tenue : pas de couleurs, et X et Y restent hors de la vue
        w.setTool(Tool::Eyedropper);
        auto* info = w.findChild<InfoPanel*>();
        QVERIFY(info);
        const auto move = [&](QPoint at, Qt::MouseButtons held) {
            QMouseEvent e(QEvent::MouseMove, QPointF(at), canvas->mapToGlobal(QPointF(at)), Qt::NoButton, held, {});
            QApplication::sendEvent(canvas, &e);
        };
        const QPoint in = canvas->fromDoc({100.5, 50.5}).toPoint();
        move(in, Qt::NoButton);
        QVERIFY2(info->text().contains(QStringLiteral("R : 255")), qPrintable(info->text()));
        const QString place = QRegularExpression(QStringLiteral("X : \\d+ Y : \\d+")).match(info->text()).captured();
        QVERIFY(!place.isEmpty());
        QTest::mousePress(canvas, Qt::LeftButton, {}, in);
        QVERIFY2(info->text().contains(QStringLiteral("R : –")) && info->text().contains(place), qPrintable(info->text()));
        move({-40, -40}, Qt::LeftButton);
        QVERIFY2(info->text().contains(place), qPrintable(info->text()));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, in);
        QVERIFY2(info->text().contains(QStringLiteral("R : 255")), qPrintable(info->text()));
    }

    // Lot 86 : un calque que le filtre du panneau Calques masque ne reste pas sélectionné (PhotoCraft #27780)
    void layerFilterDeselects()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(60, 50, true);
        Session* s = canvas->session();
        const auto add = [&](const char* name, int x) {
            s->addLayer();
            s->doc().activeLayer()->name = name;
            s->doc().activeLayer()->pixels.fillRect({x, 5, 10, 10}, {255, 0, 0, 255});
            s->commit(QStringLiteral("x"));
        };
        add("rouge un", 5);
        add("autre", 20);
        add("rouge deux", 35);
        auto* panel = w.findChild<LayersPanel*>();
        QVERIFY(panel);
        panel->setFilter(LayersPanel::Filter::Name);
        panel->nameFilter()->setText(QStringLiteral("rouge"));
        QCoreApplication::processEvents();
        const int states = s->history().count();
        s->addLayer(); // « Calque 4 » n'est pas listé : il se crée, puis se désélectionne, sans étape de plus
        QTRY_VERIFY(s->doc().selectedLayers().empty());
        QCOMPARE(s->history().count(), states + 1);
        // Les pas suivent les lignes listées, dans les deux sens, et font le tour
        s->setActiveLayer(3);
        QCoreApplication::processEvents();
        panel->navigate(LayersPanel::Step::Below);
        QCOMPARE(s->doc().activeOrNone(), 1);
        panel->navigate(LayersPanel::Step::Below);
        QCOMPARE(s->doc().activeOrNone(), 3);
        panel->navigate(LayersPanel::Step::Above);
        QCOMPARE(s->doc().activeOrNone(), 1);
        // Un clic dans l'image sur un calque masqué par le filtre ne garde rien
        s->setActiveLayer(2);
        QString said;
        connect(s, &Session::refused, s, [&](const QString& why) { said = why; });
        QVERIFY(panel->refuseHiddenPick());
        QVERIFY(s->doc().selectedLayers().empty() && !said.isEmpty());
        // Un nouveau nom retire le calque de la liste
        s->setActiveLayer(1);
        QCoreApplication::processEvents();
        s->renameLayer(1, QStringLiteral("bleu"));
        QTRY_VERIFY(s->doc().selectedLayers().empty());
        // Filtre éteint : rien ne se désélectionne
        panel->setFilterOn(false);
        s->addLayer();
        QCoreApplication::processEvents();
        QCOMPARE(s->doc().selectedLayers().size(), size_t(1));
    }

    // Lot 86 : le champ du nom et le menu du panneau Calques (PhotoCraft #28443, #28445, #28448, #31439)
    void layersPanelNameAndMenu()
    {
        QSettings().setValue(QStringLiteral("prefs/simplifiedLayerMenus"), false); // les menus complets
        const auto forget = qScopeGuard([] { QSettings().remove(QStringLiteral("prefs/simplifiedLayerMenus")); });
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 50, true);
        Session* s = canvas->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({5, 5, 10, 10}, {255, 0, 0, 255});
        s->commit(QStringLiteral("x"));
        QCoreApplication::processEvents();
        const auto ids = [&] {
            QStringList list;
            for (const auto& item : w.layersPanelItems()) list << item.id;
            return list;
        };
        QStringList items = ids();
        for (const char* id : {"layer.delete", "layer.layerStyle.blendingOptions", "layer.new.artboardFromLayers", "layer.new.frameFromLayers",
                               "layer.smartObjects.convertToSmartObject", "layer.maskAllObjects", "layer.copyCSS", "layer.copySvg"})
            QVERIFY2(items.contains(QLatin1String(id)), id);
        for (const char* id : {"layer.delete.hiddenLayers", "layer.layerStyle.clear", "layer.rasterize.layerStyle"})
            QVERIFY2(!items.contains(QLatin1String(id)), id);
        s->setLayerLocks(1, img::LockAll);
        QCoreApplication::processEvents();
        items = ids();
        for (const char* id : {"layer.delete", "layer.layerStyle.blendingOptions", "layer.smartObjects.convertToSmartObject"}) QVERIFY2(!items.contains(QLatin1String(id)), id);
        s->setLayerLocks(1, 0);
        // Le calque dans un groupe fermé : Renommer l'ouvre
        QVERIFY(s->groupSelected(QStringLiteral("G")));
        s->setActiveLayer(1);
        s->setGroupExpanded(2, false);
        QCoreApplication::processEvents();
        auto* panel = w.findChild<LayersPanel*>();
        // Tab dans une liste du filtre passe au contrôle suivant et laisse les panneaux (PhotoCraft #27802)
        auto* kinds = panel->findChild<QComboBox*>(QStringLiteral("layerFilterKind"));
        QVERIFY(kinds && kinds->isVisible());
        w.activateWindow();
        kinds->setFocus();
        QTRY_COMPARE(QApplication::focusWidget(), kinds);
        QTest::keyClick(kinds, Qt::Key_Tab);
        QVERIFY(panel->isVisible());
        QVERIFY(QApplication::focusWidget() != kinds);
        canvas->setFocus();
        auto* list = panel->findChild<QListWidget*>();
        panel->editActiveName();
        QVERIFY(s->doc().layer(2).expanded);
        const auto field = [&] { return list->findChild<QLineEdit*>(); };
        QTRY_VERIFY(field());
        QCoreApplication::processEvents(); // les rafraîchissements en attente rendent au champ le nom du calque
        QVERIFY(field());
        const int states = s->history().count();
        field()->setText(QStringLiteral(" Nouveau "));
        QTest::keyClick(field(), Qt::Key_Return, Qt::ShiftModifier);
        QTest::keyClick(field(), Qt::Key_Return, Qt::ControlModifier);
        QTest::keyClick(field(), Qt::Key_Down);
        QVERIFY(field() && field()->isVisible());
        QCOMPARE(s->history().count(), states);
        QCOMPARE(s->doc().activeOrNone(), 1);
        QTest::keyClick(field(), Qt::Key_Return);
        QTRY_COMPARE(QString::fromStdString(s->doc().layer(1).name), QStringLiteral(" Nouveau ")); // les espaces restent (#28440)
    }

    // Lot 86 : panneau Infos, barre d'état et titre d'onglet (PhotoCraft #18003, #27842, #28561, #29181)
    void sizesAndTitleOfPhotoCraft286()
    {
        {
            img::Document doc(600, 50); // l'étendue d'un calque se compte par tuiles, comme dans PhotoCraft
            doc.addLayer("Arrière-plan");
            doc.layer(0).background = true;
            Session s(std::move(doc), QStringLiteral("Ouvrir"));
            s.doc().layer(0).pixels.fillRect({0, 0, 600, 50}, {1, 2, 3, 255});
            QCOMPARE(s.documentSizes(), (std::pair<qint64, qint64>{600 * 50 * 3, 0}));
            s.addLayer();
            s.doc().activeLayer()->pixels.fillRect({10, 10, 20, 10}, {255, 0, 0, 255});
            QCOMPARE(s.documentSizes().second, qint64(img::kTile * 50 * 4));
        }
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        Session* s = canvas->session();
        s->addLayer();
        w.setStatusInfo(MainWindow::StatusInfo::DocumentSizes);
        QCOMPARE(w.statusInfoText(), QStringLiteral("Doc : 23,4K/0 octet"));
        s->selectChannel(0, false);
        s->selectChannel(1, true);
        QCoreApplication::processEvents();
        bool titled = false;
        for (const auto* bar : w.findChildren<QTabBar*>())
            for (int i = 0; i < bar->count(); ++i) titled = titled || bar->tabText(i).contains(QStringLiteral("Rouge/8…"));
        QVERIFY(titled);
        InfoPanel info;
        info.setUnit(6, QSizeF(200, 100), 72);
        info.setAreaSize(QSizeF(50, 50));
        QStringList texts;
        for (const auto* l : info.findChildren<QLabel*>()) texts << l->text();
        QVERIFY(texts.contains(QStringLiteral("25.0%")) && texts.contains(QStringLiteral("50.0%")));
    }

    // Les pixels du calque actif décident, même masqué ; un groupe n'ajoute que l'étape (PhotoCraft #27012)
    void focusAreaOfActiveLayer()
    {
        img::Document doc(160, 100);
        const auto half = [](bool left) {
            img::Layer l;
            for (int y = 0; y < 100; ++y)
                for (int x = 0; x < 160; ++x) {
                    const uint8_t v = (x < 80) == left ? (((x / 2) + (y / 2)) % 2 ? 230 : 25) : static_cast<uint8_t>(80 + y);
                    l.pixels.fillRect({x, y, 1, 1}, {v, v, v, 255});
                }
            return l;
        };
        img::Layer group;
        group.group = true;
        doc.restore({half(true), half(false), group}, 0);
        Session s(std::move(doc), QStringLiteral("Ouvrir"));
        QVERIFY(!s.focusAreaMerged());
        auto zone = s.focusAreaMask(0.5f, 0, false);
        QVERIFY(zone && zone->at(30, 50) == 255 && zone->at(130, 50) == 0); // pas l'image fusionnée, où la droite est nette
        s.doc().layer(1).visible = false;
        s.setActiveLayer(1);
        zone = s.focusAreaMask(0.5f, 0, false);
        QVERIFY(zone && zone->at(30, 50) == 0 && zone->at(130, 50) == 255); // calque masqué lu quand même
        s.setActiveLayer(2);
        QVERIFY(s.focusAreaSelectsNothing());
        QVERIFY(!s.focusAreaMask(0.5f, 0, false));
        s.focusAreaOfGroup();
        QCOMPARE(QString::fromStdString(s.history().label(s.history().index())), QStringLiteral("Zone de mise au point"));
        s.selectMask(img::Mask::all(160, 100), QStringLiteral("x"));
        QVERIFY(!s.focusAreaSelectsNothing()); // avec une sélection : l'image fusionnée comme avant
        s.addLayer();
        QVERIFY(s.focusAreaMerged()); // calque vide et sélection
        s.deselect();
        QVERIFY(!s.focusAreaMerged());
    }

    void focusAreaBrushes()
    {
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(180, 100, true);
        w.command(QStringLiteral("window.panel.contextualTaskBar"))->setChecked(false); // ne pas couvrir les pixels mesurés
        QTRY_VERIFY(canvas->isVisible() && canvas->width() > 200 && canvas->height() > 120);
        auto* s = canvas->session();
        auto& doc = s->doc();
        doc.layer(0).pixels.fillRect(doc.bounds(), {0, 0, 255, 255});
        s->addLayer();
        doc.activeLayer()->pixels.fillRect(doc.bounds(), {0, 255, 0, 255});
        s->pixelsChanged(QRect(0, 0, 180, 100));
        s->selectMask(img::Mask::rect(180, 100, {4, 4, 20, 20}), QStringLiteral("Rectangle"));
        s->commit(QStringLiteral("Vert sur bleu"));
        const auto initial = doc.selection();
        const int before = s->history().index();
        canvas->fitToWindow();
        const auto at = [&](int x) { return canvas->fromDoc({double(x), 50.}).toPoint(); };
        const auto shown = [&](int x) { return canvas->grab().toImage().pixelColor(at(x)); };
        QCOMPARE(shown(130), QColor(Qt::green));
        const auto run = [&](bool accept) {
            QTimer::singleShot(40, &w, [&, accept] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                // Le minuteur peut expirer pendant le calcul, avant l'exposition de la boîte.
                QVERIFY(QTest::qWaitForWindowExposed(dlg));
                dlg->activateWindow();
                QTRY_COMPARE(QApplication::activeWindow(), static_cast<QWidget*>(dlg));
                // Le scénario précédent peut avoir mémorisé une sortie vers un nouveau document.
                auto* output = dlg->findChild<QComboBox*>("focusAreaOutput");
                QVERIFY(output);
                output->setCurrentIndex(0);
                auto* view = dlg->findChild<QComboBox*>("focusAreaView");
                auto* add = dlg->findChild<QToolButton*>("focusAreaAdd");
                auto* remove = dlg->findChild<QToolButton*>("focusAreaSubtract");
                auto* size = dlg->findChild<QSpinBox*>("focusAreaSize");
                auto* undo = dlg->findChild<QToolButton*>("focusAreaUndo");
                auto* clear = dlg->findChild<QPushButton*>("focusAreaClear");
                auto* preview = dlg->findChild<QCheckBox*>("focusAreaPreview");
                QVERIFY(view && add && remove && size && undo && clear && preview);
                QVERIFY(add->isChecked() && !undo->isEnabled() && !clear->isEnabled());
                QVERIFY(dlg->findChild<QWidget*>("canvasDrag"));
                QCOMPARE(view->count(), 7);
                for (int i = 0; i < view->count(); ++i)
                    QVERIFY(view->model()->flags(view->model()->index(i, 0)) & Qt::ItemIsEnabled);
                const auto drag = [&](int x0, int x1, Qt::KeyboardModifiers mods = {}) {
                    imagepick::dragAt(dlg, canvas->mapToGlobal(at(x0)), canvas->mapToGlobal(at(x1)), mods);
                };
                size->setValue(16);
                drag(30, 90);
                QCOMPARE(doc.selection().at(60, 50), 255);
                QVERIFY(undo->isEnabled() && clear->isEnabled());
                remove->click();
                QVERIFY(remove->isChecked() && !add->isChecked());
                drag(55, 65);
                QCOMPARE(doc.selection().at(60, 50), 0);
                undo->click();
                QCOMPARE(doc.selection().at(60, 50), 255);
                clear->click();
                QVERIFY(doc.selection().empty() && !undo->isEnabled());
                add->click();
                drag(30, 90);
                drag(55, 65, Qt::AltModifier);
                QVERIFY(add->isChecked());
                dlg->findChild<QCheckBox*>("focusAreaRangeAuto")->setChecked(false);
                dlg->findChild<QDoubleSpinBox*>("focusAreaRange")->setValue(3.0);
                dlg->findChild<QCheckBox*>("focusAreaNoiseAuto")->setChecked(false);
                dlg->findChild<QDoubleSpinBox*>("focusAreaNoise")->setValue(0.1);
                QCOMPARE(doc.selection().at(35, 50), 255);
                QCOMPARE(doc.selection().at(60, 50), 0);
                QCOMPARE(doc.selection().at(85, 50), 255);
                QTest::keyClick(dlg, Qt::Key_K);
                QTRY_COMPARE(view->currentIndex(), 5);
                QCOMPARE(shown(35), QColor(Qt::white));
                QCOMPARE(shown(60), QColor(Qt::black));
                view->setCurrentIndex(2);
                const auto red = shown(130);
                QVERIFY(red.red() >= 126 && red.green() <= 129 && red.blue() == 0);
                view->setCurrentIndex(3);
                QCOMPARE(shown(130), QColor(Qt::black));
                view->setCurrentIndex(4);
                QCOMPARE(shown(130), QColor(Qt::white));
                view->setCurrentIndex(6);
                QCOMPARE(shown(35), QColor(Qt::green));
                QCOMPARE(shown(130), QColor(Qt::blue));
                view->setCurrentIndex(0);
                const auto film = shown(130);
                QVERIFY(film.red() > 0 && film.blue() > 0 && film.green() > film.red());
                preview->setChecked(false);
                QVERIFY(!add->isEnabled() && !remove->isEnabled());
                QCOMPARE(shown(130), QColor(Qt::green));
                QVERIFY(doc.selection() == initial);
                preview->setChecked(true);
                view->setCurrentIndex(1);
                QCOMPARE(doc.selection().at(60, 50), 0);
                QCOMPARE(doc.selection().at(35, 50), 255);
                QCOMPARE(s->history().index(), before);
                view->setCurrentIndex(2);
                if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
                    dlg->grab().save(dir + QStringLiteral("/zone-pinceaux.png"));
                if (accept) dlg->accept();
            });
            w.command(QStringLiteral("select.focusArea"))->trigger();
        };
        run(false);
        QCOMPARE(s->history().index(), before);
        QVERIFY(doc.selection() == initial);
        QCOMPARE(shown(130), QColor(Qt::green));
        run(true);
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(doc.selection().at(60, 50), 0);
        QCOMPARE(doc.selection().at(35, 50), 255);
        QVERIFY(!doc.activeLayer()->mask);
        s->undo();
        QVERIFY(doc.selection() == initial);
    }

    void extrasOptions()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(100, 60, true);
        QAction* pixelGrid = w.command(QStringLiteral("view.show.pixelGrid"));
        QAction* layerEdges = w.command(QStringLiteral("view.show.layerEdges"));
        const bool gridBefore = pixelGrid->isChecked(), edgesBefore = layerEdges->isChecked();
        bool seen = false;
        const auto answer = [&](bool accept) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, timer, [&, timer, accept] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!d || d->objectName() != QLatin1String("extrasOptionsDialog")) return;
                timer->stop();
                timer->deleteLater();
                const auto close = qScopeGuard([d] { if (d->isVisible()) d->reject(); });
                auto* grid = d->findChild<QCheckBox*>(QStringLiteral("extras_pixelGrid"));
                auto* edges = d->findChild<QCheckBox*>(QStringLiteral("extras_layerEdges"));
                QVERIFY(grid && edges);
                QCOMPARE(grid->isChecked(), gridBefore);
                QVERIFY(d->findChild<QCheckBox*>(QStringLiteral("extras_mesh"))->isEnabled()); // Filet : fait
                QVERIFY(!d->findChild<QCheckBox*>(QStringLiteral("extras_brushPreview"))->isEnabled()); // pas encore fait
                if (!accept) {
                    // Un clic déplace le focus : Espace agit sur la case cliquée, Tab passe à la suivante (#31973).
                    auto* selection = d->findChild<QCheckBox*>(QStringLiteral("extras_selectionEdges"));
                    auto* path = d->findChild<QCheckBox*>(QStringLiteral("extras_targetPath"));
                    auto* notes = d->findChild<QCheckBox*>(QStringLiteral("extras_notes"));
                    QVERIFY(selection && path && notes);
                    const bool selectionBefore = selection->isChecked(), pathBefore = path->isChecked();
                    selection->setFocus();
                    QCOMPARE(d->focusWidget(), selection);
                    QTest::mouseClick(path, Qt::LeftButton, {}, QPoint(8, path->height() / 2));
                    QCOMPARE(d->focusWidget(), path);
                    QCOMPARE(path->isChecked(), !pathBefore);
                    QTest::keyClick(d->focusWidget(), Qt::Key_Space);
                    QCOMPARE(path->isChecked(), pathBefore);
                    QCOMPARE(selection->isChecked(), selectionBefore);
                    QTest::keyClick(d->focusWidget(), Qt::Key_Tab);
                    QCOMPARE(d->focusWidget(), notes);
                }
                grid->setChecked(!gridBefore);
                edges->setChecked(!edgesBefore);
                seen = true;
                accept ? d->accept() : d->reject();
            });
            timer->start(20);
            w.command(QStringLiteral("view.show.showExtrasOptions"))->trigger();
        };
        answer(false);
        QVERIFY(seen);
        QCOMPARE(pixelGrid->isChecked(), gridBefore); // Annuler ne change rien
        seen = false;
        answer(true);
        QVERIFY(seen);
        QCOMPARE(pixelGrid->isChecked(), !gridBefore);
        QCOMPARE(layerEdges->isChecked(), !edgesBefore);
    }

    void lensCorrectionBatch()
    {
        QTemporaryDir in, out;
        QVERIFY(in.isValid() && out.isValid());
        // Une grille ; « plain » sans EXIF, « wide » avec une focale de 16 mm dans un segment APP1
        QImage grid(120, 80, QImage::Format_RGB32);
        grid.fill(QColor(70, 70, 70));
        for (int y = 0; y < 80; ++y)
            for (int x = 0; x < 120; ++x)
                if (x % 12 < 2 || y % 12 < 2) grid.setPixel(x, y, qRgb(230, 230, 230));
        QVERIFY(grid.save(in.filePath(QStringLiteral("plain.png"))));
        QByteArray jpeg;
        {
            QBuffer b(&jpeg);
            b.open(QIODevice::WriteOnly);
            QVERIFY(grid.save(&b, "JPEG", 100));
        }
        QByteArray tiff("II*\0\x08\0\0\0", 8);
        const auto le16 = [&](int v) { tiff.append(char(v & 255)).append(char((v >> 8) & 255)); };
        const auto le32 = [&](quint32 v) { for (int k = 0; k < 4; ++k) tiff.append(char((v >> (8 * k)) & 255)); };
        le16(1);
        le16(0x8769); le16(4); le32(1); le32(26); // IFD0 : pointeur EXIF → 26
        le32(0);
        le16(1);
        le16(0xA405); le16(3); le32(1); le16(16); le16(0); // FocalLengthIn35mmFilm = 16
        le32(0);
        QByteArray app1("\xFF\xE1", 2);
        const int len = tiff.size() + 8;
        app1.append(char(len >> 8)).append(char(len & 255)).append("Exif\0\0", 6).append(tiff);
        jpeg.insert(2, app1);
        {
            QFile f(in.filePath(QStringLiteral("wide.jpg")));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(jpeg);
        }
        QCOMPARE(cameraInfoForFile(in.filePath(QStringLiteral("wide.jpg"))).bestFocal(), 16.0);
        const bool native = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto forget = qScopeGuard([native] {
            LensBatchSettings().save();
            QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native);
        });
        LensBatchSettings kept;
        kept.input = in.path();
        kept.format = QStringLiteral("png");
        kept.recursive = true;
        kept.autoScale = false;
        kept.save();
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QAction* cmd = w.command(QStringLiteral("file.automate.lensCorrection"));
        QVERIFY(cmd->isEnabled());
        bool seen = false;
        auto* timer = new QTimer;
        QObject::connect(timer, &QTimer::timeout, timer, [&, timer] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!d || d->objectName() != QLatin1String("lensBatchDialog")) return;
            timer->stop();
            timer->deleteLater();
            // Une vérification qui échoue ferme quand même la boîte
            struct Close {
                QDialog* d;
                ~Close() { if (d->isVisible()) d->reject(); }
            } close{d};
            auto* type = d->findChild<QComboBox*>(QStringLiteral("lensBatchFormat"));
            QCOMPARE(type->currentText(), QStringLiteral("PNG"));
            // PSD : présent, et possible
            const int psd = type->findText(QStringLiteral("PSD"));
            QVERIFY(psd >= 0 && qobject_cast<QStandardItemModel*>(type->model())->item(psd)->isEnabled());
            QVERIFY(d->findChild<QCheckBox*>(QStringLiteral("lensBatchMatchBest"))->isChecked());
            QCOMPARE(d->findChild<QLabel*>(QStringLiteral("lensBatchInputPath"))->text(), QStringLiteral("(aucun dossier)"));
            QVERIFY(!d->findChild<QCheckBox*>(QStringLiteral("lensBatchRecursive"))->isChecked());
            // Les dossiers ne sont jamais gardés : à choisir à chaque fois
            const auto choose = [d](const char* name, const QString& dir) {
                QTimer::singleShot(0, d, [dir] {
                    auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                    QVERIFY(picker);
                    QTimer::singleShot(3000, picker, &QDialog::reject);
                    picker->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))->setText(dir);
                    QMetaObject::invokeMethod(picker, "accept", Qt::QueuedConnection);
                });
                d->findChild<QPushButton*>(QLatin1String(name) + QStringLiteral("Choose"))->click();
            };
            choose("lensBatchInput", in.path());
            choose("lensBatchOutput", out.path());
            QCOMPARE(d->findChild<QLabel*>(QStringLiteral("lensBatchInputPath"))->text(), QDir::toNativeSeparators(in.path()));
            d->findChild<QCheckBox*>(QStringLiteral("lensBatchVignette"))->setChecked(true);
            seen = true;
            d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        timer->start(20);
        cmd->trigger();
        QVERIFY(seen);
        kept.load();
        QVERIFY(kept.vignette && kept.input.isEmpty() && kept.output.isEmpty()); // les réglages, sans les dossiers
        const QImage plain(out.filePath(QStringLiteral("plain.png"))), wide(out.filePath(QStringLiteral("wide.png")));
        QVERIFY(!plain.isNull() && !wide.isNull());
        QCOMPARE(plain.convertToFormat(QImage::Format_RGB32), grid); // sans focale : aucun profil, l'image est gardée
        // Avec la focale de 16 mm : le profil générique déplace la grille
        const QImage source = QImage(in.filePath(QStringLiteral("wide.jpg"))).convertToFormat(QImage::Format_RGB32);
        int moved = 0;
        for (int y = 0; y < 80; y += 4)
            for (int x = 0; x < 120; x += 4)
                if (std::abs(qGray(source.pixel(x, y)) - qGray(wide.convertToFormat(QImage::Format_RGB32).pixel(x, y))) > 60) ++moved;
        QVERIFY(moved > 10);

        // Une seule fiche de zoom, première focale sans EXIF et point mesuré à 16 mm.
        LensBatchSettings custom;
        custom.input = in.path();
        custom.output = out.path();
        custom.format = "png";
        custom.matchBest = custom.autoScale = false;
        custom.lensfunProfile = R"(<lens source="Lensfun"><maker>ABC</maker><model>Zoom</model><cropfactor>1</cropfactor>
            <calibration><distortion model="poly3" focal="8" k1="-0.09"/>
            <distortion model="poly3" focal="16" k1="0"/></calibration></lens>)";
        QStringList written, errors;
        runLensBatch(custom, written, errors);
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join(' ')));
        QCOMPARE(written.size(), 2);
        const auto converted = QImage(out.filePath("plain.png")).convertToFormat(QImage::Format_RGB32);
        QVERIFY(!converted.isNull() && converted != grid);
        QCOMPARE(QImage(out.filePath("wide.png")).convertToFormat(QImage::Format_RGB32), source);
        // Un fichier dans un mode refusé est signalé, les autres sont corrigés (PhotoCraft #30206)
        img::Document inks(16, 16);
        inks.color.format = {img::ColorMode::Cmyk, img::SampleType::U8};
        inks.addLayer("Calque");
        QString why;
        QVERIFY(Session(std::move(inks), QStringLiteral("encres")).writeNative(in.filePath(QStringLiteral("encres.imagine")), why));
        written.clear();
        runLensBatch(custom, written, errors);
        QCOMPARE(written.size(), 2);
        QVERIFY(errors.size() == 1 && errors[0].startsWith(QStringLiteral("encres.imagine")) && errors[0].contains(QStringLiteral("CMJN")));
    }

    // Filtre › Grand-angle adaptatif… (PhotoCraft) : un tracé ajoute une contrainte, Maj la rend horizontale ;
    // orientation, suppression, annulation ; OK déforme le calque, l'arrière-plan devient « Calque 0 »
    void adaptiveWideAngle()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(240, 160, true)->session();
        img::Layer& bg = *s->doc().activeLayer();
        for (int y = 0; y < 160; y += 20) bg.pixels.fillRect({0, y, 240, 10}, {40, 40, 200, 255});
        s->notifyPixels(QRect(0, 0, 240, 160));
        QAction* cmd = w.command(QStringLiteral("filter.adaptiveWideAngle"));
        QVERIFY(cmd->isEnabled());
        QCOMPARE(cmd->shortcut(), QKeySequence(QStringLiteral("Alt+Shift+Ctrl+A")));
        bool checked = false;
        auto* timer = new QTimer;
        QObject::connect(timer, &QTimer::timeout, timer, [&, timer] {
            auto* d = qobject_cast<WideAngleDialog*>(QApplication::activeModalWidget());
            if (!d) return;
            timer->stop();
            timer->deleteLater();
            struct Close {
                QDialog* d;
                ~Close() { if (d->isVisible()) d->reject(); }
            } close{d};
            QCOMPARE(currentWideAngleDialog(), d);
            QVERIFY(d->windowTitle().startsWith(QStringLiteral("Grand-angle adaptatif (Arrière-plan, ")));
            QVERIFY(d->findChild<QToolButton*>(QStringLiteral("wideConstraintTool"))->isChecked());
            QCOMPARE(d->findChild<QComboBox*>(QStringLiteral("wideModel"))->currentText(), QStringLiteral("Auto"));
            QCOMPARE(d->findChild<QDoubleSpinBox*>(QStringLiteral("wideScale"))->value(), 100.0);
            QCOMPARE(d->findChild<QGroupBox*>(QStringLiteral("wideConstraints"))->title(), QStringLiteral("Contraintes (0)"));
            // Tracé à la souris avec Maj : une contrainte horizontale
            auto* view = d->findChild<QWidget*>(QStringLiteral("wideAngleView"));
            const double scale = std::min({(view->width() - 20) / 240.0, (view->height() - 20) / 160.0, 1.0});
            const QPointF origin((view->width() - 240 * scale) / 2, (view->height() - 160 * scale) / 2);
            const auto at = [&](double x, double y) { return (origin + QPointF(x, y) * scale).toPoint(); };
            QTest::mousePress(view, Qt::LeftButton, {}, at(30, 40));
            QTest::mouseMove(view, at(120, 45));
            QTest::mouseRelease(view, Qt::LeftButton, Qt::ShiftModifier, at(210, 50));
            QCOMPARE(d->settings().constraints.size(), size_t(1));
            QVERIFY(d->settings().constraints[0].orientation == img::WideOrientation::Horizontal);
            QCOMPARE(d->findChild<QGroupBox*>(QStringLiteral("wideConstraints"))->title(), QStringLiteral("Contraintes (1)"));
            // Un tracé trop court n'ajoute rien
            QTest::mousePress(view, Qt::LeftButton, {}, at(100, 100));
            QTest::mouseRelease(view, Qt::LeftButton, {}, at(101, 100));
            QCOMPARE(d->settings().constraints.size(), size_t(1));
            // Une seconde, libre ; son orientation par la liste, puis supprimée ; annuler la fait revenir
            d->addConstraint({{40, 20}, {45, 140}, img::WideOrientation::Free});
            auto* orient = d->findChild<QComboBox*>(QStringLiteral("wideOrientation2"));
            QVERIFY(orient);
            orient->setCurrentIndex(2);
            QVERIFY(d->settings().constraints[1].orientation == img::WideOrientation::Vertical);
            d->findChild<QPushButton*>(QStringLiteral("wideDelete2"))->click();
            QCOMPARE(d->settings().constraints.size(), size_t(1));
            QVERIFY(d->undo());
            QCOMPARE(d->settings().constraints.size(), size_t(2));
            QVERIFY(d->redo());
            QCOMPARE(d->settings().constraints.size(), size_t(1));
            // Le point sur une contrainte la trouve ; la courbe corrigée est droite
            QCOMPARE(d->constraintAt(QPointF(120, 45), 6), 0);
            QCOMPARE(d->constraintAt(QPointF(120, 140), 6), -1);
            // Fisheye 8 mm et échelle 90 %
            d->findChild<QComboBox*>(QStringLiteral("wideModel"))->setCurrentIndex(1);
            auto* focal = d->findChild<QDoubleSpinBox*>(QStringLiteral("wideFocal"));
            focal->setValue(8);
            d->findChild<QDoubleSpinBox*>(QStringLiteral("wideScale"))->setValue(90);
            QVERIFY(d->settings().model == img::WideModel::Fisheye && d->settings().focalLength == 8 && d->settings().scale == 90);
            QVERIFY(d->showingCorrected());
            const auto corrected = d->curves(true)[0];
            double lo = 1e9, hi = -1e9;
            for (const QPointF& q : corrected) lo = std::min(lo, q.y()), hi = std::max(hi, q.y());
            QVERIFY(hi - lo < 3);
            d->setPreview(false);
            QVERIFY(!d->showingCorrected());
            d->setPreview(true);
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) d->grab().save(dir + QStringLiteral("/grand-angle.png"));
            checked = true;
            d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        timer->start(20);
        // Une sélection ne limite pas le redressement d'un calque (PhotoCraft #27516)
        s->combineSelection(img::Mask::rect(240, 160, {200, 120, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        cmd->trigger();
        QVERIFY(checked);
        // L'arrière-plan est devenu « Calque 0 » ; les bords sont transparents, en un état d'historique
        QCOMPARE(s->doc().layerCount(), 1);
        QVERIFY(!s->doc().layer(0).background);
        QCOMPARE(QString::fromStdString(s->doc().layer(0).name), QStringLiteral("Calque 0"));
        QCOMPARE(s->doc().layer(0).pixels.pixel(1, 1).a, uint8_t(0));
        QVERIFY(s->doc().layer(0).pixels.pixel(120, 80).a > 250);
        s->undo();
        QVERIFY(s->doc().layer(0).background);
        QCOMPARE(s->doc().layer(0).pixels.pixel(1, 1).a, uint8_t(255));
    }

    void vanishingPoint()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(240, 160, true)->session();
        img::Layer& bg = *s->doc().activeLayer();
        bg.pixels.fillRect({20, 20, 40, 40}, {220, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 240, 160));
        QAction* cmd = w.command(QStringLiteral("filter.vanishingPoint"));
        QVERIFY(cmd->isEnabled());
        QCOMPARE(cmd->shortcut(), QKeySequence(QStringLiteral("Ctrl+Alt+V")));
        QSettings().remove(QStringLiteral("vanishingPoint"));
        bool checked = false;
        auto* timer = new QTimer;
        QObject::connect(timer, &QTimer::timeout, timer, [&, timer] {
            auto* d = qobject_cast<VanishingDialog*>(QApplication::activeModalWidget());
            if (!d) return;
            timer->stop();
            timer->deleteLater();
            struct Close {
                QDialog* d;
                ~Close() { if (d->isVisible()) d->reject(); }
            } close{d};
            QCOMPARE(currentVanishingDialog(), d);
            QVERIFY(d->windowTitle().startsWith(QStringLiteral("Point de fuite (Arrière-plan, ")));
            QVERIFY(d->findChild<QToolButton*>(QStringLiteral("vpCreatePlaneTool"))->isChecked());
            QCOMPARE(d->findChild<QDoubleSpinBox*>(QStringLiteral("vpGridSize"))->value(), 100.0);
            QCOMPARE(d->findChild<QDoubleSpinBox*>(QStringLiteral("vpDiameter"))->value(), 40.0);
            QVERIFY(d->findChild<QCheckBox*>(QStringLiteral("vpAligned"))->isChecked());
            // Création de plan : quatre clics, dans le désordre ; puis l'outil Modification de plan
            auto* view = d->findChild<QWidget*>(QStringLiteral("vanishingView"));
            const double scale = std::min({(view->width() - 20) / 240.0, (view->height() - 20) / 160.0, 1.0});
            const QPointF origin((view->width() - 240 * scale) / 2, (view->height() - 160 * scale) / 2);
            const auto at = [&](double x, double y) { return (origin + QPointF(x, y) * scale).toPoint(); };
            for (const QPointF& c : {QPointF(220, 140), QPointF(220, 20), QPointF(20, 20), QPointF(20, 140)}) QTest::mouseClick(view, Qt::LeftButton, {}, at(c.x(), c.y()));
            QCOMPARE(d->state().planes.size(), size_t(1));
            QVERIFY(d->tool() == VanishingDialog::Tool::EditPlane);
            QCOMPARE(d->selectedPlane(), 0);
            const auto& c0 = *d->state().planes[0].corners;
            QVERIFY(std::abs(c0[0][0] - 20 * 1.0) < 1.5 / scale && std::abs(c0[0][1] - 20) < 1.5 / scale); // haut gauche d'abord
            // Un plan en nœud papillon est refusé
            QVERIFY(!d->addPlane({{{10, 10}, {110, 110}, {110, 10}, {10, 110}}}));
            QVERIFY(!d->status().isEmpty());
            // Plan détaché du bord gauche, puis supprimé ; annuler le fait revenir
            QVERIFY(d->tearOff(0, img::VpEdge::Left).has_value());
            QCOMPARE(d->state().planes.size(), size_t(2));
            d->deletePlane(1);
            QCOMPARE(d->state().planes.size(), size_t(1));
            QVERIFY(d->undo());
            QCOMPARE(d->state().planes.size(), size_t(2));
            d->deletePlane(0); // le plan détaché part avec son parent
            QVERIFY(d->state().planes.empty());
            QVERIFY(d->undo());
            QVERIFY(d->undo());
            QCOMPARE(d->state().planes.size(), size_t(1));
            // Tampon : peindre sans source le demande ; Alt-clic pose la source, puis un tracé
            d->findChild<QToolButton*>(QStringLiteral("vpStampTool"))->click();
            QVERIFY(d->tool() == VanishingDialog::Tool::Stamp);
            d->findChild<QDoubleSpinBox*>(QStringLiteral("vpDiameter"))->setValue(12);
            QVERIFY(!d->stamp({{200, 125}}));
            QVERIFY(d->status().contains(QStringLiteral("Alt-clic")));
            QTest::mouseClick(view, Qt::LeftButton, Qt::AltModifier, at(40, 40));
            QVERIFY(d->state().source.has_value());
            QTest::mousePress(view, Qt::LeftButton, {}, at(200, 125));
            QTest::mouseRelease(view, Qt::LeftButton, {}, at(202, 125));
            QCOMPARE(d->state().strokes.size(), size_t(1));
            QVERIFY(d->image().pixelColor(200, 125).red() > 180 && d->image().pixelColor(200, 125).green() < 40);
            // Coller : une image verte sur le plan, Nouveau calque
            QImage green(20, 10, QImage::Format_RGBA8888);
            green.fill(QColor(0, 200, 0));
            d->setPasteImage(green);
            d->setPaste(true);
            d->setNewLayer(true);
            const auto pq = d->pasteQuad();
            QVERIFY(pq.has_value());
            QVERIFY(std::abs((*pq)[0][0] - 70) < 2 && std::abs((*pq)[0][1] - 50) < 2 && std::abs((*pq)[2][0] - 170) < 2);
            QVERIFY(d->image().pixelColor(120, 75).green() > 180);
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) d->grab().save(dir + QStringLiteral("/point-de-fuite.png"));
            checked = true;
            d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        timer->start(20);
        cmd->trigger();
        QVERIFY(checked);
        // Un calque « Point de fuite » au-dessus de l'arrière-plan, intact ; un seul état d'historique
        QCOMPARE(s->doc().layerCount(), 2);
        const img::Layer& vp = *s->doc().activeLayer();
        QCOMPARE(QString::fromStdString(vp.name), QStringLiteral("Point de fuite"));
        QVERIFY(vp.pixels.pixel(120, 75).a > 250 && vp.pixels.pixel(120, 75).g > 180);
        QVERIFY(vp.pixels.pixel(200, 125).a > 200 && vp.pixels.pixel(200, 125).r > 150);
        QCOMPARE(vp.pixels.pixel(5, 5).a, uint8_t(0));
        QCOMPARE(s->doc().layer(0).pixels.pixel(200, 125).r, uint8_t(255));
        QVERIFY(QSettings().value(QStringLiteral("vanishingPoint/newLayer")).toBool());
        s->undo();
        QCOMPARE(s->doc().layerCount(), 1);
        QSettings().remove(QStringLiteral("vanishingPoint"));
        // Avec une sélection, l'aperçu et OK ne changent que ses pixels (PhotoCraft #32370)
        s->doc().setSelection(img::Mask::rect(240, 160, {100, 0, 140, 160}));
        checked = false;
        QTimer::singleShot(0, [&] {
            auto* d = qobject_cast<VanishingDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            QVERIFY(d->addPlane({{{20, 20}, {220, 20}, {220, 140}, {20, 140}}}));
            QImage green(20, 10, QImage::Format_RGBA8888);
            green.fill(QColor(0, 200, 0));
            d->setPasteImage(green);
            d->setPaste(true);
            d->setNewLayer(false);
            checked = d->image().pixelColor(120, 75).red() < 60 && d->image().pixelColor(85, 75).red() == 255;
            d->accept();
        });
        cmd->trigger();
        QVERIFY(checked);
        const img::TileBuffer& result = s->doc().activeLayer()->pixels;
        QVERIFY(result.pixel(120, 75).r < 60 && result.pixel(85, 75).r == 255);
        // Collée seule sur un nouveau calque, l'image se voit comme OK la compose : sous le calque du dessus
        s->doc().clearSelection();
        const int base = s->doc().active();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({110, 65, 20, 20}, {0, 0, 220, 255});
        s->doc().setActive(base);
        s->commit(QStringLiteral("Essai"));
        checked = false;
        QImage before;
        QTimer::singleShot(0, [&] {
            auto* d = qobject_cast<VanishingDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            QVERIFY(d->addPlane({{{20, 20}, {220, 20}, {220, 140}, {20, 140}}}));
            QImage red(20, 10, QImage::Format_RGBA8888);
            red.fill(QColor(200, 0, 0));
            d->setPasteImage(red);
            d->setPaste(true);
            d->setNewLayer(true);
            before = d->image();
            checked = before.pixelColor(120, 75).blue() > 200 && before.pixelColor(90, 75).red() > 180 && before.pixelColor(90, 75).green() < 40;
            d->accept();
        });
        cmd->trigger();
        QVERIFY(checked);
        QImage after(before.size(), before.format());
        s->doc().composite(s->doc().bounds(), after.bits(), after.bytesPerLine());
        for (const QPoint p : {QPoint(120, 75), QPoint(90, 75), QPoint(150, 75), QPoint(5, 5)}) QCOMPARE(before.pixel(p), after.pixel(p));
        QSettings().remove(QStringLiteral("vanishingPoint"));
    }

    void blendIntoScene()
    {
        // Règle de PhotoCraft : un calque de pixels visible qui ne couvre pas toute la zone de travail ; sans service
        // d'IA, la commande le dit et ne change rien
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(100, 80, true)->session();
        QAction* cmd = w.command(QStringLiteral("layer.blendIntoScene"));
        QVERIFY(!cmd->isEnabled()); // l'arrière-plan
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({10, 10, 20, 20}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 100, 80));
        s->commit(QStringLiteral("Essai"));
        QVERIFY(cmd->isEnabled());
        s->doc().activeLayer()->pixels.fillRect({0, 0, 100, 80}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Essai"));
        QVERIFY(!cmd->isEnabled()); // toute la zone de travail
        s->doc().activeLayer()->pixels.clear();
        s->doc().activeLayer()->pixels.fillRect({10, 10, 20, 20}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Essai"));
        QVERIFY(cmd->isEnabled());
        const int states = s->history().count();
        bool told = false;
        QTimer::singleShot(50, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                told = box->text().contains(QStringLiteral("image.harmonize"));
                box->accept();
            }
        });
        cmd->trigger();
        QVERIFY(told);
        QCOMPARE(s->history().count(), states);
    }

    void importedBlendModes()
    {
        using B = img::BlendMode;
        MainWindow w;
        auto* s = w.newDocument(8, 8, true)->session();
        auto* panel = w.findChild<LayersPanel*>();
        QVERIFY(panel);
        auto* blend = panel->findChild<QComboBox*>(QStringLiteral("layerBlendMode"));
        QVERIFY(blend);
        const int standard = blend->count();
        for (B mode : {B::Reflect, B::Glow, B::Negation, B::Xor, B::PaintNetColorBurn, B::PaintNetColorDodge}) {
            s->setLayerBlend(0, mode);
            QTRY_COMPARE(blendModeOf(blend), mode);
            QCOMPARE(blend->count(), standard + 1);
            QVERIFY(!blend->currentText().isEmpty());
        }
        s->setLayerBlend(0, B::Multiply);
        QTRY_COMPARE(blendModeOf(blend), B::Multiply);
        QCOMPARE(blend->count(), standard);
        s->undo();
        QTRY_COMPARE(blendModeOf(blend), B::PaintNetColorDodge);
        QCOMPARE(blend->count(), standard + 1);
    }
};

static const UiTestsIn<UiTest05> registered;

#include "test_05.moc"

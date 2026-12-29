#include "common.h"

// Règles reprises de PhotoCraft : curseurs des poignées sur un affichage tourné, menus des onglets et des icônes de panneaux, fin du mode
// d'ajout des plans de travail, proportion d'un outil prédéfini, touches de fermeture et du plein écran, calque pris dans l'image
class UiTest425ObjetsB : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.resize(1200, 900);
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }

    static ads::CDockWidget* dockOf(MainWindow& w, const char* id) { return w.findChild<ads::CDockManager*>()->findDockWidget(QLatin1String(id)); }

    // Le curseur au-dessus d'un point du document
    static Qt::CursorShape cursorAt(CanvasWidget* c, QPointF doc)
    {
        const QPoint at = c->viewRotation().map(c->fromDoc(doc)).toPoint();
        QTest::mouseMove(c, at + QPoint(3, 3));
        QTest::mouseMove(c, at);
        return c->cursor().shape();
    }

    // Les lignes du menu ouvert par un clic droit sur target ; la ligne pick est lancée, sinon le menu se ferme
    static QStringList menuRows(QWidget* target, QPoint at, const QString& pick = {}, QStringList* checked = nullptr, QString* name = nullptr)
    {
        QStringList rows;
        QTimer::singleShot(0, target, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if (!menu) return;
            if (name) *name = menu->objectName();
            QAction* run = nullptr;
            for (QAction* a : menu->actions()) {
                if (a->isSeparator()) continue;
                rows << a->text();
                if (checked && a->isChecked()) *checked << a->text();
                if (a->text() == pick) run = a;
            }
            menu->close();
            if (run) run->trigger();
        });
        QContextMenuEvent e(QContextMenuEvent::Mouse, at, target->mapToGlobal(at));
        QApplication::sendEvent(target, &e);
        return rows;
    }

private slots:
    // Les flèches des poignées suivent l'affichage tourné ou en miroir (PhotoCraft #5188)
    void resizeCursorsFollowView()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        Session* s = c->session();
        s->selectSlices({s->addSlice(QRect(60, 60, 120, 80), QStringLiteral("Tranche"))});
        w.setTool(Tool::SliceSelect);
        const auto corner = [&] { return cursorAt(c, {60, 60}); };
        const auto side = [&] { return cursorAt(c, {180, 100}); };
        QCOMPARE(corner(), Qt::SizeFDiagCursor);
        QCOMPARE(side(), Qt::SizeHorCursor);
        c->setViewAngle(90);
        QCOMPARE(corner(), Qt::SizeBDiagCursor);
        QCOMPARE(side(), Qt::SizeVerCursor);
        c->setViewAngle(45);
        QCOMPARE(corner(), Qt::SizeVerCursor);
        QCOMPARE(side(), Qt::SizeFDiagCursor);
        c->setViewAngle(0);
        c->setViewFlipped(true);
        QCOMPARE(corner(), Qt::SizeBDiagCursor);
        QCOMPARE(side(), Qt::SizeHorCursor);
        c->setViewAngle(45);
        QCOMPARE(side(), Qt::SizeBDiagCursor);
        c->setViewFlipped(false);
        // Le cadre de recadrage, puis la boîte de transformation
        w.setTool(Tool::Crop); // l'affichage revient droit
        c->setViewAngle(90);
        QCOMPARE(cursorAt(c, {0, 0}), Qt::SizeBDiagCursor);
        QCOMPARE(cursorAt(c, {300, 100}), Qt::SizeVerCursor);
        w.setTool(Tool::Move);
        s->addLayer();
        s->doc().layer(1).pixels.fillRect({50, 50, 100, 60}, {255, 0, 0, 255});
        QVERIFY(c->beginTransform());
        QCOMPARE(cursorAt(c, {50, 50}), Qt::SizeBDiagCursor);
        QCOMPARE(cursorAt(c, {150, 80}), Qt::SizeVerCursor);
        c->cancelTransform();
        // Un repère vertical se déplace de haut en bas
        s->addGuide(img::Guide{.vertical = true, .position = 200}, QStringLiteral("Nouveau repère"));
        QCOMPARE(cursorAt(c, {200, 20}), Qt::SplitVCursor);
        c->setViewAngle(0);
        QCOMPARE(cursorAt(c, {200, 20}), Qt::SplitHCursor);
        s->setUnsaved(false);
    }

    // Clic droit sur l'onglet d'un panneau : le menu court, sans « Réduire en icônes » hors d'une colonne (PhotoCraft #11405, #28301)
    void panelTabMenu()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(100, 80, true);
        const QString collapse = QStringLiteral("Réduire en icônes"), autoCollapse = QStringLiteral("Réduire automatiquement les panneaux d'icônes");
        QStringList rows{QStringLiteral("Fermer"), QStringLiteral("Fermer le groupe d'onglets"), QStringLiteral("Réduire"), collapse, autoCollapse,
                         QStringLiteral("Afficher automatiquement les panneaux masqués"), QStringLiteral("Options d'interface…")};
        ads::CDockWidget* layers = dockOf(w, "layers");
        const auto open = [&](const char* id, const QString& pick = {}, QStringList* checked = nullptr) {
            return menuRows(dockOf(w, id)->tabWidget(), {5, 5}, pick, checked);
        };
        QCOMPARE(open("layers"), rows);
        // Les deux réglages suivent les Préférences et les changent
        const auto restore = qScopeGuard([before = Preferences::load().autoCollapseIconPanels] {
            Preferences p = Preferences::load();
            p.autoCollapseIconPanels = before;
            p.save();
        });
        QStringList checked;
        open("layers", autoCollapse, &checked);
        const bool was = checked.contains(autoCollapse);
        checked.clear();
        open("channels", autoCollapse, &checked);
        QCOMPARE(checked.contains(autoCollapse), !was);
        // Sous les documents : pas de colonne à réduire
        auto* manager = w.findChild<ads::CDockManager*>();
        ads::CDockWidget* channels = dockOf(w, "channels");
        manager->addDockWidget(ads::BottomDockWidgetArea, channels, manager->centralWidget()->dockAreaWidget());
        QTRY_VERIFY(channels->isVisible());
        rows.removeAll(collapse);
        QCOMPARE(open("channels"), rows);
        // Fermer un onglet, puis son groupe
        open("channels", QStringLiteral("Fermer"));
        QTRY_VERIFY(channels->isClosed());
        QVERIFY(!layers->isClosed());
        const QList<ads::CDockWidget*> group = layers->dockAreaWidget()->openedDockWidgets();
        QVERIFY(group.size() > 1);
        open("layers", QStringLiteral("Fermer le groupe d'onglets"));
        QTRY_VERIFY(std::ranges::all_of(group, [](const ads::CDockWidget* d) { return d->isClosed(); }));
        // Réduire la colonne qui reste
        QVERIFY(!dockOf(w, "properties")->isClosed());
        open("properties", collapse);
        QTRY_VERIFY(w.iconColumn(1)->isVisible());
        QVERIFY(w.iconColumn(1)->contains(QStringLiteral("properties")));
    }

    // Clic droit sur l'icône d'un panneau réduit (PhotoCraft #11405)
    void panelIconMenu()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(100, 80, true);
        PanelIcons* icons = w.panelIcons();
        QTRY_VERIFY(icons->isVisible());
        const auto buttonOf = [](PanelIcons* column, const QString& id) -> QToolButton* {
            for (auto* b : column->findChildren<QToolButton*>())
                if (b->accessibleName() == column->title(id) && !b->isHidden()) return b;
            return nullptr;
        };
        const auto open = [&](PanelIcons* column, const QString& id, const QString& pick = {}) {
            QToolButton* b = buttonOf(column, id);
            return b ? menuRows(b, b->rect().center(), pick) : QStringList{QStringLiteral("pas d'icône")};
        };
        const QString close = QStringLiteral("Fermer"), all = QStringLiteral("Fermer le groupe d'onglets"), expand = QStringLiteral("Développer les panneaux");
        QStringList pair;
        for (const QStringList& g : icons->groups())
            if (g.size() > 1 && pair.isEmpty() && icons->isRevealed(g[0]) && icons->isRevealed(g[1])) pair = g;
        QVERIFY(!pair.isEmpty());
        QCOMPARE(open(icons, pair[0]), (QStringList{close, all, expand, QStringLiteral("Réduire automatiquement les panneaux d'icônes"),
                                                   QStringLiteral("Afficher automatiquement les panneaux masqués"), QStringLiteral("Options d'interface…")}));
        // Fermer : cette icône seule ; le menu Fenêtre la ramène
        open(icons, pair[0], close);
        QVERIFY(!icons->isRevealed(pair[0]));
        QVERIFY(icons->isRevealed(pair[1]));
        w.command(QStringLiteral("window.panel.") + pair[0])->trigger();
        QVERIFY(icons->isRevealed(pair[0]));
        // Fermer le groupe : toutes ses icônes ; il revient entier
        open(icons, pair[1], all);
        QVERIFY(!icons->isRevealed(pair[0]) && !icons->isRevealed(pair[1]));
        w.command(QStringLiteral("window.panel.") + pair[1])->trigger();
        QVERIFY(icons->isRevealed(pair[0]) && icons->isRevealed(pair[1]));
        // La dernière icône fermée emmène la colonne
        for (const QStringList& g : icons->groups())
            if (icons->isRevealed(g[0])) open(icons, g[0], all);
        QVERIFY(icons->shown().isEmpty());
        QVERIFY(!icons->isVisible());
        w.command(QStringLiteral("window.panel.") + pair[0])->trigger();
        QVERIFY(icons->isVisible());
        open(icons, pair[0], expand);
        QTRY_VERIFY(!icons->isVisible());
        QVERIFY(!dockOf(w, qPrintable(pair[0]))->isClosed());
    }

    // « Ajouter un plan de travail » finit avec l'outil (PhotoCraft #11386)
    void artboardPlacingEndsWithTool()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(300, 200, true);
        w.setTool(Tool::Artboard);
        w.tools().artboard.adding = true;
        w.setTool(Tool::Artboard);
        QVERIFY(w.tools().artboard.adding);
        w.setTool(Tool::Move);
        QVERIFY(!w.tools().artboard.adding);
        w.setTool(Tool::Artboard);
        QVERIFY(!w.tools().artboard.adding);
    }

    // Un outil prédéfini du Recadrage donne sa proportion au cadre affiché (PhotoCraft #7143)
    void cropPresetRefitsFrame()
    {
        QSettings().remove(QStringLiteral("toolPresets"));
        auto& lib = ToolPresetLibrary::instance();
        QString error;
        QVERIFY(lib.resetSet(ToolPresetLibrary::Mode::Replace, error));
        const auto restore = qScopeGuard([&] { lib.resetSet(ToolPresetLibrary::Mode::Replace, error); });
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        w.setTool(Tool::Crop);
        auto& crop = w.tools().crop;
        crop.ratio = CropSettings::Sides;
        crop.sideWidth = crop.sideHeight = 1;
        ToolPreset p;
        p.name = QStringLiteral("Carré");
        p.tool = Tool::Crop;
        p.options = captureToolOptions(w.tools(), Tool::Crop);
        lib.add(p);
        const int index = static_cast<int>(lib.presets().size()) - 1;
        crop.clear();
        c->refitCrop();
        // Un cadre en attente, large
        const QPoint from = c->fromDoc({300, 100}).toPoint();
        QTest::mousePress(c, Qt::LeftButton, {}, from);
        QTest::mouseMove(c, from - QPoint(20, 0));
        QTest::mouseMove(c, from - QPoint(40, 0));
        QTest::mouseRelease(c, Qt::LeftButton, {}, from - QPoint(40, 0));
        QVERIFY(c->cropPending());
        const auto ratio = [&] {
            const img::CropFrame f = c->cropFrame();
            return (f.x1 - f.x0) / (f.y1 - f.y0);
        };
        QVERIFY(ratio() > 1.05);
        w.chooseToolPreset(index);
        QVERIFY(qAbs(ratio() - 1) < 0.01);
        QVERIFY(c->cropPending());
        c->cancelCrop();
        c->session()->setUnsaved(false);
    }

    // Ctrl+D répond « Ne pas enregistrer » à la question de fermeture, sans désélectionner ailleurs (PhotoCraft #533)
    void closeQuestionTakesCtrlD()
    {
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([previous] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* kept = w.newDocument(40, 40, true);
        kept->session()->selectAll();
        CanvasWidget* closed = w.newDocument(40, 40, true);
        closed->session()->addLayer();
        int asked = 0;
        QTimer watch;
        connect(&watch, &QTimer::timeout, &w, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box || !box->isActiveWindow()) return;
            if (++asked == 1) QTest::keyClick(box, Qt::Key_D, Qt::ControlModifier);
            else box->reject();
        });
        watch.start(20);
        w.command(QStringLiteral("file.close"))->trigger();
        watch.stop();
        QCOMPARE(asked, 1);
        QCOMPARE(w.documentArea()->count(), 1);
        QVERIFY(kept->session()->doc().hasSelection());
        kept->session()->setUnsaved(false);
    }

    // Échap quitte le plein écran quand le Recadrage ne montre que son cadre de départ (PhotoCraft #7315)
    void escLeavesFullScreenFromCrop()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        w.setTool(Tool::Crop);
        const auto mode = [&](const char* id) { w.command(QStringLiteral("view.screenMode.") + QLatin1String(id))->trigger(); };
        const QString told = QStringLiteral("dialogs/fullScreenSkip");
        const auto forget = qScopeGuard([told] { QSettings().remove(told); });
        QSettings().setValue(told, true);
        mode("fullScreen");
        QCOMPARE(w.screenMode(), 2);
        // Redresser d'abord
        w.tools().crop.straighten = true;
        QTest::keyClick(c, Qt::Key_Escape);
        QVERIFY(!w.tools().crop.straighten);
        QCOMPARE(w.screenMode(), 2);
        QTest::keyClick(c, Qt::Key_Escape);
        QCOMPARE(w.screenMode(), 0);
        // Avec la barre des menus, le mode reste
        mode("fullScreenWithMenuBar");
        QTest::keyClick(c, Qt::Key_Escape);
        QCOMPARE(w.screenMode(), 1);
        mode("standard");
    }

    // Un calque pris dans l'image se montre dans le panneau, même déjà actif ; Alt + clic droit suit « Développer le groupe de calques
    // au clic » (PhotoCraft 7c4ea9af34, 843480624e)
    void pickedLayerIsRevealed()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(100, 80, true);
        Session* s = c->session();
        s->addLayer();
        s->doc().layer(1).pixels.fillRect({0, 0, 100, 80}, {255, 0, 0, 255});
        const auto indexOf = [&](const std::string& name) {
            for (int i = 0; i < s->doc().layerCount(); ++i)
                if (s->doc().layer(i).name == name) return i;
            return -1;
        };
        // Le calque rouge entre dans le groupe, sous trente calques vides
        const int red = 1;
        const std::string redName = s->doc().layer(red).name;
        s->setLayerSelection({red}, red);
        QVERIFY(s->groupSelected(QStringLiteral("Dossier")));
        const int group = s->doc().parentOf(indexOf(redName));
        QVERIFY(group >= 0);
        const std::string groupName = s->doc().layer(group).name;
        s->setActiveLayer(group);
        for (int i = 0; i < 30; ++i) s->addLayer();
        s->setActiveLayer(indexOf(redName));
        s->setGroupExpanded(indexOf(groupName), false);
        auto* list = w.panel("layers")->findChild<QListWidget*>();
        const auto visibleRow = [&] {
            for (int row = 0; row < list->count(); ++row)
                if (list->item(row)->text() == QString::fromStdString(redName)) return list->viewport()->rect().intersects(list->visualItemRect(list->item(row)));
            return false;
        };
        const auto open = [&] { return s->doc().layer(indexOf(groupName)).expanded; };
        list->scrollToTop();
        QVERIFY(!open() && !visibleRow());
        w.setTool(Tool::Move);
        const auto altPick = [&] {
            const QPoint at = c->fromDoc({50, 40}).toPoint();
            QContextMenuEvent e(QContextMenuEvent::Mouse, at, c->mapToGlobal(at), Qt::AltModifier);
            QApplication::sendEvent(c, &e);
        };
        w.tools().move.expandGroup = false;
        altPick();
        QCOMPARE(s->doc().activeOrNone(), indexOf(redName));
        QVERIFY(!open());
        w.tools().move.expandGroup = true;
        altPick();
        QVERIFY(open());
        QVERIFY(visibleRow());
        // Le menu des calques sous le pointeur, sur le calque déjà actif
        s->setGroupExpanded(indexOf(groupName), false);
        list->scrollToTop();
        for (const auto& item : w.layerPickItems({50, 40}))
            if (item.label.trimmed() == QString::fromStdString(redName)) item.run();
        QVERIFY(open());
        QVERIFY(visibleRow());
        s->setUnsaved(false);
    }

    // Les infobulles de la page Document disent ce que font les commandes (PhotoCraft dd790daef5)
    void documentPageTooltips()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(100, 80, true);
        c->session()->deselectLayers();
        QWidget* p = w.panel("properties");
        const auto tip = [&](const char* name) {
            auto* f = p->findChild<QWidget*>(QLatin1String(name));
            return f ? f->toolTip() : QString();
        };
        QTRY_COMPARE(tip("canvasPortrait"), QStringLiteral("Passer la zone de travail en orientation portrait"));
        QCOMPARE(tip("canvasLandscape"), QStringLiteral("Passer la zone de travail en orientation paysage"));
        QCOMPARE(tip("docDepth"), QStringLiteral("Profondeur des couches du document"));
        QCOMPARE(tip("canvasFill"), QStringLiteral("Couleur du calque d'arrière-plan du document"));
        QCOMPARE(tip("propertiesRulerUnit"), QStringLiteral("Unités des règles"));
        c->session()->setUnsaved(false);
    }
};
static const UiTestsIn<UiTest425ObjetsB> registered;
#include "test_425_objetsb.moc"

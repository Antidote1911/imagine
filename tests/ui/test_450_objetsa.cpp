#include "common.h"

#include "actionspanel.h"
#include "panelicons.h"
#include "patternpicker.h"
#include "preferences.h"
#include "stylepicker.h"

#include <DockAreaTitleBar.h>
#include <FloatingDockContainer.h>

class UiTest450ObjetsA : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.resize(1500, 1000);
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }

    static ads::CDockWidget* dockOf(MainWindow& w, const char* id) { return w.findChild<ads::CDockManager*>()->findDockWidget(QLatin1String(id)); }

    // Le clic droit sur target, et la ligne pick du menu qu'il ouvre
    static QStringList menuRows(QWidget* target, QPoint at, const QString& pick = {})
    {
        QStringList rows;
        QTimer::singleShot(0, target, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if (!menu) return;
            for (QAction* a : menu->actions()) {
                if (a->isSeparator()) continue;
                rows << a->text();
                if (rows.last() == pick) menu->setActiveAction(a);
            }
            QTest::keyClick(menu, pick.isEmpty() ? Qt::Key_Escape : Qt::Key_Return);
            if (QApplication::activePopupWidget() == menu) menu->close();
        });
        QContextMenuEvent e(QContextMenuEvent::Mouse, at, target->mapToGlobal(at));
        QApplication::sendEvent(target, &e);
        QCoreApplication::processEvents();
        return rows;
    }

    static QToolButton* iconOf(PanelIcons* column, const char* id)
    {
        for (auto* b : column->findChildren<QToolButton*>())
            if (b->accessibleName() == column->title(QLatin1String(id)) && !b->isHidden()) return b;
        return nullptr;
    }

    static QStringList titles(const QTreeWidget& list)
    {
        QStringList out;
        for (int i = 0; i < list.topLevelItemCount(); ++i) out << list.topLevelItem(i)->text(0);
        return out;
    }

private slots:
    // Panneau Motifs : « Créer un groupe » en fait un, vide, que garde la bibliothèque ; il se renomme, reçoit un motif et se
    // supprime, et un groupe vidé reste (PhotoCraft #10656)
    void patternGroups450()
    {
        auto& lib = PatternLibrary::instance();
        lib.reset();
        const auto restore = qScopeGuard([&] { lib.reset(); });
        QSignalSpy errors(&lib, &PatternLibrary::storageError);
        MainWindow w;
        QVERIFY(shown(w));
        w.showPanel(QStringLiteral("patterns"));
        auto* list = dockOf(w, "patterns")->findChild<PatternPicker*>();
        QVERIFY(list);
        auto* create = dockOf(w, "patterns")->findChild<QToolButton*>(QStringLiteral("presetNewGroup"));
        QVERIFY(create && create->toolTip() == QStringLiteral("Créer un groupe"));
        const QStringList before = titles(*list);
        create->click();
        create->click();
        QCOMPARE(titles(*list), before + (QStringList{QStringLiteral("Groupe"), QStringLiteral("Groupe 1")}));
        const int last = int(before.size()) + 1;
        QCOMPARE(list->selectedGroup(), last);
        lib.reload();
        QCOMPARE(titles(*list).mid(before.size()), (QStringList{QStringLiteral("Groupe"), QStringLiteral("Groupe 1")}));

        // Un nom déjà pris est numéroté ; un motif ajouté va dans le groupe donné
        QVERIFY(lib.renameGroup(last, QStringLiteral("Étoffes")));
        QVERIFY(lib.renameGroup(last - 1, QStringLiteral("Étoffes")));
        QCOMPARE(titles(*list).mid(before.size()), (QStringList{QStringLiteral("Étoffes 2"), QStringLiteral("Étoffes")}));
        QVERIFY(!lib.add({"Lin", 1, 1, {50, 20, 10, 255}}, {}, last).empty());
        QCOMPARE(lib.groups().back().items.size(), size_t(1));
        lib.reload();
        QCOMPARE(lib.groups().back().name, std::string("Étoffes"));
        QCOMPARE(lib.groups().back().items.front().name, std::string("Lin"));
        QVERIFY(lib.groups()[size_t(last) - 1].items.empty());
        // Sans groupe donné : « Mes motifs »
        lib.add({"Laine", 1, 1, {50, 20, 10, 255}});
        QCOMPARE(lib.groups().back().name, std::string("Mes motifs"));

        // Le motif ôté, son groupe reste
        lib.remove(int(lib.names().indexOf(QStringLiteral("Lin"))));
        lib.reload();
        QVERIFY(titles(*list).contains(QStringLiteral("Étoffes")));
        // Suppr sur un groupe vide l'ôte sans question
        const int groups = list->topLevelItemCount();
        list->setCurrentItem(list->topLevelItem(last));
        QCOMPARE(list->selectedGroup(), last);
        list->deleteSelected();
        QCOMPARE(list->topLevelItemCount(), groups - 1);
        QVERIFY(!titles(*list).contains(QStringLiteral("Étoffes")));
        // Plein, il demande
        list->setCurrentItem(list->topLevelItem(0));
        QString asked;
        for (const bool yes : {false, true}) {
            QTimer::singleShot(0, this, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                asked = box->text();
                box->button(yes ? QMessageBox::Yes : QMessageBox::No)->click();
            });
            list->deleteSelected();
            QCOMPARE(list->topLevelItemCount(), groups - 1 - int(yes));
        }
        QCOMPARE(asked, QStringLiteral("Supprimer le groupe « %1 » et ses motifs ?").arg(before.front()));
        QCOMPARE(errors.count(), 0);
    }

    // Panneau Styles : les dossiers se glissent d'une place à l'autre, ceux d'Imagine compris, et l'ordre est retenu
    // (PhotoCraft #3658)
    void styleFolderOrder450()
    {
        auto& lib = StyleLibrary::instance();
        lib.resetForTests();
        const auto restore = qScopeGuard([&] { lib.resetForTests(); });
        const auto saved = [] { return QSettings().contains(QStringLiteral("styles/order")); };
        QVERIFY(!saved());
        StylePicker picker;
        auto* list = picker.findChild<QTreeWidget*>();
        QVERIFY(list);
        const auto drop = [&](int from, int onto, int row) {
            const std::unique_ptr<QMimeData> data(list->model()->mimeData({list->model()->index(from, 0)}));
            const QModelIndex parent = onto < 0 ? QModelIndex() : list->model()->index(onto, 0);
            return data && list->model()->dropMimeData(data.get(), Qt::CopyAction, row, 0, parent);
        };
        lib.newGroup();
        const QStringList before = titles(*list);
        QVERIFY(before.size() >= 3);
        QVERIFY(!saved()); // l'ordre de départ ne s'écrit pas
        const int own = int(before.size()) - 1;
        QVERIFY(lib.isUser(own) && !lib.isUser(0));
        QVERIFY(drop(own, 0, -1)); // sur le premier : devant lui
        QStringList after = before;
        after.move(own, 0);
        QCOMPARE(titles(*list), after);
        QVERIFY(saved() && lib.isUser(0) && !lib.isUser(1));
        QVERIFY(drop(2, 1, -1)); // deux dossiers livrés
        after.move(2, 1);
        QCOMPARE(titles(*list), after);
        lib.reload();
        QCOMPARE(titles(*list), after);
        QVERIFY(lib.isUser(0) && !lib.isUser(1) && !lib.isUser(2));
        QVERIFY(!drop(0, 0, -1)); // sur lui-même
        // Revenus à leur place, le réglage s'en va
        QVERIFY(drop(2, 1, -1));
        QVERIFY(drop(0, -1, int(before.size())));
        QCOMPARE(titles(*list), before);
        QVERIFY(!saved());
        // Un style ne se glisse pas
        const std::unique_ptr<QMimeData> style(list->model()->mimeData({list->model()->index(0, 0, list->model()->index(0, 0))}));
        QVERIFY(!style);
    }

    // Fusionner les calques visibles et Aplatir l'image sont grisés sur un Arrière-plan seul ; leurs étapes d'action ne ratent pas
    // (PhotoCraft #1238)
    void loneBackgroundMerges450()
    {
        MainWindow w;
        Session* s = w.newDocument(20, 20, true)->session();
        auto* actions = w.findChild<ActionsPanel*>();
        QVERIFY(actions);
        const int steps = s->history().count();
        for (const char* id : {"layer.mergeVisible", "layer.flattenImage"}) {
            QTRY_VERIFY(!w.command(QLatin1String(id))->isEnabled());
            QVERIFY(actions->runCommand(QLatin1String(id)));
        }
        QCOMPARE(s->history().count(), steps);
        s->addLayer();
        QTRY_VERIFY(w.command(QStringLiteral("layer.mergeVisible"))->isEnabled() && w.command(QStringLiteral("layer.flattenImage"))->isEnabled());
        QVERIFY(actions->runCommand(QStringLiteral("layer.flattenImage")));
        QCOMPARE(s->doc().layerCount(), 1);
        QTRY_VERIFY(!w.command(QStringLiteral("layer.flattenImage"))->isEnabled());
        // Un seul calque qui n'est pas l'Arrière-plan s'aplatit encore
        w.newDocument(20, 20, false);
        QTRY_VERIFY(w.command(QStringLiteral("layer.flattenImage"))->isEnabled());
    }

    // Une fenêtre flottante de panneaux se réduit en icônes à sa place ; le volet l'élargit le temps d'être ouvert, et elle retrouve
    // sa taille développée (PhotoCraft #27828)
    void floatingPanelsToIcons450()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(100, 80, true);
        auto* manager = w.findChild<ads::CDockManager*>();
        ads::CDockWidget *channels = dockOf(w, "channels"), *paths = dockOf(w, "paths");
        ads::CFloatingDockContainer* window = manager->addDockWidgetFloating(channels);
        manager->addDockWidgetTabToArea(paths, channels->dockAreaWidget());
        channels->setAsCurrentTab();
        window->resize(320, 400);
        QTRY_VERIFY(channels->isVisible() && channels->isInFloatingContainer());
        const QSize size = window->size();
        const QString collapse = QStringLiteral("Réduire en icônes"), expand = QStringLiteral("Développer les panneaux");
        QVERIFY(menuRows(channels->tabWidget(), {5, 5}, collapse).contains(collapse));
        PanelIcons* icons = w.iconColumn(1);
        QTRY_VERIFY(icons->isVisible() && icons->contains(QStringLiteral("channels")));
        QCOMPARE(icons->window(), window);
        QVERIFY(channels->isClosed() && paths->isClosed());
        QCOMPARE(icons->groups(), (std::vector<QStringList>{{QStringLiteral("channels"), QStringLiteral("paths")}}));
        QTRY_VERIFY(window->width() <= icons->width() + 8 && window->height() < size.height());
        const QSize narrow = window->size();

        // Le volet à droite des icônes, dans la fenêtre élargie ; refermé, elle reprend sa taille
        iconOf(icons, "paths")->click();
        QCOMPARE(icons->openPanel(), QStringLiteral("paths"));
        QWidget* flyout = icons->flyout();
        QVERIFY(flyout && flyout->window() == window);
        QVERIFY(flyout->x() >= icons->mapTo(window, QPoint()).x() + icons->width());
        QVERIFY(flyout->width() >= 250 && window->rect().contains(flyout->geometry()));
        iconOf(icons, "paths")->click();
        QVERIFY(!icons->flyout());
        QCOMPARE(window->size(), narrow);

        // Fenêtre fermée puis le menu Fenêtre : l'icône revient, flottante
        window->close();
        QTRY_VERIFY(!icons->isVisible());
        w.showPanel(QStringLiteral("channels"));
        QTRY_VERIFY(icons->isVisible());
        QVERIFY(icons->window() != &w && icons->openPanel() == QStringLiteral("channels"));
        icons->close();

        QCOMPARE(menuRows(iconOf(icons, "channels"), {5, 5}, expand).value(2), expand);
        QTRY_VERIFY(!channels->isClosed() && !paths->isClosed());
        QVERIFY(channels->isInFloatingContainer() && channels->dockAreaWidget() == paths->dockAreaWidget());
        QVERIFY(channels->isCurrentTab());
        QTRY_COMPARE(channels->window()->size(), size);
    }

    // Une fenêtre réduite en icônes le reste d'un lancement à l'autre
    void floatingIconsReturn450()
    {
        const auto forget = [] {
            QSettings settings;
            for (const QString& key : settings.allKeys())
                if (key.startsWith(QLatin1String("window/")) || key.startsWith(QLatin1String("workspace"))) settings.remove(key);
        };
        const auto restore = qScopeGuard(forget);
        {
            MainWindow w;
            QVERIFY(shown(w));
            w.newDocument(100, 80, true)->session()->setUnsaved(false);
            auto* window = w.findChild<ads::CDockManager*>()->addDockWidgetFloating(dockOf(w, "channels"));
            QTRY_VERIFY(dockOf(w, "channels")->isVisible());
            w.collapseFloating(window);
            QTRY_VERIFY(w.iconColumn(1)->isVisible());
            w.close();
        }
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(100, 80, true)->session()->setUnsaved(false);
        QTRY_VERIFY(w.iconColumn(1)->contains(QStringLiteral("channels")));
        QTRY_VERIFY(w.iconColumn(1)->isVisible() && w.iconColumn(1)->window() != &w);
        QVERIFY(dockOf(w, "channels")->isClosed());
        QTRY_VERIFY(w.iconColumn(1)->window()->width() <= w.iconColumn(1)->width() + 8);
    }

    // Appliquer une image passe outre les verrous du calque lui-même et garde sa transparence, mais pas ceux de son groupe
    // (PhotoCraft #14474, #14476)
    void applyImageLocked450()
    {
        MainWindow w;
        Session* s = w.newDocument(20, 20, true)->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 10, 20}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Moitié"));
        const int layer = s->doc().active();
        const auto apply = [&] {
            bool opened = false;
            QTimer::singleShot(0, this, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                if (auto* source = dlg->findChild<QComboBox*>(QStringLiteral("applyLayer"))) {
                    opened = true;
                    source->setCurrentIndex(source->findData(0)); // l'arrière-plan blanc
                    auto* mode = dlg->findChild<QComboBox*>(QStringLiteral("applyMode"));
                    mode->setCurrentIndex(mode->findData(int(img::BlendMode::Normal)));
                    dlg->accept();
                } else dlg->reject();
            });
            w.command(QStringLiteral("image.applyImage"))->trigger();
            return opened;
        };
        for (const int lock : {int(img::LockPixels), int(img::LockAll)}) {
            s->setLayerLocks(layer, uint8_t(lock));
            const int steps = s->history().index();
            QVERIFY(s->targetLocked());
            QVERIFY(apply());
            QCOMPARE(s->history().index(), steps + 1);
            QCOMPARE(s->doc().layer(layer).pixelAt(5, 5), (img::Rgba8{255, 255, 255, 255}));
            QCOMPARE(s->doc().layer(layer).pixelAt(15, 5).a, 0);
            QVERIFY(s->targetLocked()); // le Pinceau reste refusé
            s->undo();
        }
        s->setLayerLocks(layer, 0);
        QVERIFY(s->groupSelected(QStringLiteral("Groupe")));
        const int group = s->doc().parentOf(0) < 0 && s->doc().layer(s->doc().layerCount() - 1).group ? s->doc().layerCount() - 1 : -1;
        QVERIFY(group > 0);
        s->setLayerLocks(group, img::LockAll);
        s->setActiveLayer(group - 1);
        QVERIFY(s->doc().activeLayer()->hasPixels() && s->doc().activeLayer()->groupLocks);
        QVERIFY(!apply());
        QCOMPARE(s->doc().activeLayer()->pixelAt(5, 5), (img::Rgba8{255, 0, 0, 255}));
    }

    // Préférences › Outils : chaque réglage s'explique au survol (PhotoCraft #19008)
    void toolsPageTooltips450()
    {
        Preferences prefs;
        QStringList bare;
        int seen = 0;
        QTimer::singleShot(0, this, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { dlg->reject(); });
            auto* one = dlg->findChild<QCheckBox*>(QStringLiteral("touchGestures"));
            QVERIFY(one);
            QWidget* page = one;
            while (page->parentWidget() && !qobject_cast<QStackedWidget*>(page->parentWidget())) page = page->parentWidget();
            for (QWidget* field : page->findChildren<QWidget*>()) {
                if (!qobject_cast<QCheckBox*>(field) && !qobject_cast<QAbstractSpinBox*>(field) && !qobject_cast<QComboBox*>(field)) continue;
                ++seen;
                const auto* box = qobject_cast<QCheckBox*>(field);
                if (field->toolTip().isEmpty()) bare << (box ? box->text() : field->objectName());
            }
        });
        askPreferences(nullptr, prefs, int(preferencePageIds().indexOf(QStringLiteral("edit.preferences.tools"))));
        QCOMPARE(bare, QStringList());
        QVERIFY(seen >= 20);
    }

    // Une vue qui n'est pas devant : tout appui, avec une touche ou du bouton droit, la met devant, et la Pipette y prélève à son
    // taux (PhotoCraft #17720, #20546)
    void eyedropperOnTheOtherView450()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* one = w.newDocument(200, 200, true);
        Session* s = one->session();
        w.command(QStringLiteral("window.arrange.newWindowForDocument"))->trigger();
        CanvasWidget* two = w.currentCanvas();
        QVERIFY(two && two != one && two->session() == s);
        w.command(QStringLiteral("window.arrange.twoUpVertical"))->trigger();
        QTRY_VERIFY(one->isVisible() && two->isVisible() && one->width() > 50 && two->width() > 50);
        w.setTool(Tool::Eyedropper);
        one->zoomTo(0.5, QPointF(20, 20));
        two->zoomTo(2, QPointF(20, 20));
        QCOMPARE(w.currentCanvas(), two);
        QTest::mousePress(one, Qt::LeftButton, Qt::ShiftModifier, one->rect().center());
        QCOMPARE(w.currentCanvas(), one);
        QTest::mouseRelease(one, Qt::LeftButton, Qt::ShiftModifier, one->rect().center());
        QTest::mouseClick(two, Qt::RightButton, {}, two->rect().center());
        QCOMPARE(w.currentCanvas(), two);
    }
};

static const UiTestsIn<UiTest450ObjetsA> registered;
#include "test_450_objetsa.moc"

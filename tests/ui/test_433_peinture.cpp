#include "common.h"

#include "mainwindow_p.h"

#include "adjustdialogs.h"
#include "brushsettingspanel.h"
#include "documentarea.h"
#include "gradientpicker.h"
#include "mergehdr.h"
#include "optionsbar.h"
#include "panelicons.h"
#include "patternpicker.h"
#include "scaledslider.h"

#include <DockAreaTitleBar.h>

// Règles reprises de PhotoCraft : menus des fenêtres flottantes, des onglets de panneaux et des colonnes d'icônes, rangées sous les documents,
// « Conserver la luminosité » retenu, barre du Pinceau de réglage
class UiTest433Peinture : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.resize(1500, 1000);
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }

    static ads::CDockWidget* dockOf(MainWindow& w, const char* id) { return w.findChild<ads::CDockManager*>()->findDockWidget(QLatin1String(id)); }

    // Les lignes du menu ouvert par un clic droit sur target ; la ligne pick est lancée une fois le menu fermé, before juste avant elle
    static QStringList menuRows(QWidget* target, QPoint at, const QString& pick = {}, const std::function<void()>& before = {})
    {
        QStringList rows;
        QTimer::singleShot(0, target, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if (!menu) return;
            for (QAction* a : menu->actions()) {
                if (a->isSeparator()) continue;
                rows << a->text().section(QLatin1Char('\t'), 0, 0);
                if (rows.last() == pick) menu->setActiveAction(a);
            }
            if (before) before();
            QTest::keyClick(menu, pick.isEmpty() ? Qt::Key_Escape : Qt::Key_Return);
            if (QApplication::activePopupWidget() == menu) menu->close();
        });
        QContextMenuEvent e(QContextMenuEvent::Mouse, at, target->mapToGlobal(at));
        QApplication::sendEvent(target, &e);
        QCoreApplication::processEvents(); // sans menu, l'attente finit ici
        return rows;
    }

    static QStringList tabRows(bool front, bool column)
    {
        QStringList rows{QStringLiteral("Fermer"), QStringLiteral("Fermer le groupe d'onglets")};
        if (front) rows << QStringLiteral("Réduire");
        if (column) rows << QStringLiteral("Réduire en icônes");
        return rows << QStringLiteral("Réduire automatiquement les panneaux d'icônes") << QStringLiteral("Afficher automatiquement les panneaux masqués")
                    << QStringLiteral("Options d'interface…");
    }

private slots:
    // Clic droit sur la barre de titre d'une fenêtre flottante : les commandes de son document, devenu actif (PhotoCraft #27778)
    void floatingTitleBarMenu()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(100, 80, true);
        CanvasWidget* one = w.currentCanvas();
        w.newDocument(60, 40, true);
        CanvasWidget* two = w.currentCanvas();
        auto* area = w.findChild<DocumentArea*>();
        area->floatAll();
        QVERIFY(one != two && w.currentCanvas() == two);
        QWidget* frame = area->floatingFrame(one);
        QVERIFY(frame && frame != area->floatingFrame(two));
        auto* bar = frame->findChild<QWidget*>(QStringLiteral("floatingTitle"));
        const QStringList rows{QStringLiteral("Dupliquer…"), QStringLiteral("Taille de l'image…"), QStringLiteral("Taille de la zone de travail…"),
                               QStringLiteral("Informations…"), QStringLiteral("Imprimer…")};
        QCOMPARE(menuRows(bar, {20, 10}), rows);
        QCOMPARE(w.currentCanvas(), one);
        QVERIFY(area->isFloating(one));
        // Le bouton Fermer n'a pas de menu
        QCOMPARE(menuRows(bar, frame->findChild<QWidget*>(QStringLiteral("floatingClose"))->geometry().center()), QStringList());
        // Une ligne agit sur ce document
        bool sized = false;
        const auto size = [&] {
            QTimer::singleShot(0, &w, [&] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    sized = true;
                    dlg->reject();
                }
            });
        };
        menuRows(bar, {20, 10}, rows[1], size);
        QVERIFY(sized);
        // Document fermé pendant que le menu est ouvert : la commande n'atteint pas l'autre
        sized = false;
        menuRows(bar, {20, 10}, rows[1], [&] {
            area->removeDocument(area->indexOf(one));
            size();
        });
        QCoreApplication::processEvents();
        QCOMPARE(w.currentCanvas(), two);
        QVERIFY(!sized);
    }

    // Onglet de panneau en arrière-plan : son menu, sans « Réduire », et le panneau de devant reste devant (PhotoCraft #27813)
    void backTabMenuKeepsTheFrontPanel()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(100, 80, true);
        ads::CDockWidget *layers = dockOf(w, "layers"), *channels = dockOf(w, "channels");
        QVERIFY(layers->isCurrentTab() && !channels->isCurrentTab());
        QCOMPARE(menuRows(channels->tabWidget(), {5, 5}), tabRows(false, true));
        QVERIFY(layers->isCurrentTab());
        menuRows(channels->tabWidget(), {5, 5}, QStringLiteral("Fermer"));
        QTRY_VERIFY(channels->isClosed());
        QVERIFY(layers->isCurrentTab() && !layers->isClosed());
    }

    // Le vide de la rangée d'onglets : le menu de l'onglet de devant ; Fermer ne ferme que lui (PhotoCraft #27814)
    void emptyTabRowMenu()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(100, 80, true);
        ads::CDockWidget *layers = dockOf(w, "layers"), *channels = dockOf(w, "channels");
        ads::CDockAreaTitleBar* row = layers->dockAreaWidget()->titleBar();
        int end = 0;
        for (ads::CDockWidget* d : layers->dockAreaWidget()->openedDockWidgets())
            end = std::max(end, d->tabWidget()->mapTo(row, QPoint(d->tabWidget()->width(), 0)).x());
        const QPoint empty(end + 6, row->height() / 2);
        QWidget* under = row->childAt(empty);
        QVERIFY(!qobject_cast<QAbstractButton*>(under));
        if (!under) under = row;
        QCOMPARE(menuRows(under, under->mapFrom(row, empty)), tabRows(true, true));
        auto* button = row->findChild<QToolButton*>(QStringLiteral("panelMenuButton"));
        QVERIFY(button && button->isVisible());
        QCOMPARE(menuRows(button, button->rect().center()), QStringList());
        menuRows(under, under->mapFrom(row, empty), QStringLiteral("Fermer"));
        QTRY_VERIFY(layers->isClosed());
        QVERIFY(!channels->isClosed());
    }

    // La poignée de chaque groupe d'une colonne d'icônes : le menu de la colonne (PhotoCraft #27822)
    void iconGroupGripMenu()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(100, 80, true);
        PanelIcons* icons = w.panelIcons();
        QTRY_VERIFY(icons->isVisible());
        QList<QLabel*> grips;
        for (auto* l : icons->findChildren<QLabel*>(QString(), Qt::FindDirectChildrenOnly))
            if (l->isVisible()) grips << l;
        QVERIFY(grips.size() > 1);
        const QString expand = QStringLiteral("Développer les panneaux");
        const QStringList rows{expand, QStringLiteral("Réduire automatiquement les panneaux d'icônes"),
                               QStringLiteral("Afficher automatiquement les panneaux masqués"), QStringLiteral("Options d'interface…")};
        for (QLabel* grip : std::as_const(grips)) QCOMPARE(menuRows(grip, grip->rect().center()), rows);
        menuRows(grips.last(), grips.last()->rect().center(), expand);
        QTRY_VERIFY(!icons->isVisible());
        QVERIFY(dockOf(w, "history")->isVisible() || !dockOf(w, "history")->isClosed());
    }

    // L'onglet d'une fenêtre flottante de panneau : le menu court des onglets ancrés (PhotoCraft #27828)
    void floatingPanelTabMenu()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(100, 80, true);
        auto* manager = w.findChild<ads::CDockManager*>();
        ads::CDockWidget* channels = dockOf(w, "channels");
        manager->addDockWidgetFloating(channels);
        QTRY_VERIFY(channels->isVisible() && channels->isInFloatingContainer());
        QCOMPARE(menuRows(channels->tabWidget(), {5, 5}), tabRows(true, true));
        ads::CDockAreaTitleBar* row = channels->dockAreaWidget()->titleBar();
        // Le vide entre l'onglet et le bouton « Menu du panneau », qui touche le bord droit
        auto* button = row->findChild<QToolButton*>(QStringLiteral("panelMenuButton"));
        QTRY_VERIFY(button && button->isVisible());
        QCOMPARE(menuRows(row, {button->x() - 3, row->height() / 2}), tabRows(true, true));
        menuRows(channels->tabWidget(), {5, 5}, QStringLiteral("Fermer"));
        QTRY_VERIFY(channels->isClosed());
    }

    // Le bord haut des rangées placées sous les documents les redimensionne toutes (PhotoCraft #28300)
    void topEdgeResizesEveryBottomRow()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(100, 80, true);
        auto* manager = w.findChild<ads::CDockManager*>();
        ads::CDockWidget *paths = dockOf(w, "paths"), *channels = dockOf(w, "channels");
        ads::CDockAreaWidget* upper = manager->addDockWidget(ads::BottomDockWidgetArea, paths, manager->centralWidget()->dockAreaWidget());
        ads::CDockAreaWidget* lower = manager->addDockWidget(ads::BottomDockWidgetArea, channels, upper);
        QTRY_VERIFY(upper->isVisible() && lower->isVisible());
        QTest::qWait(50);
        auto* split = qobject_cast<QSplitter*>(upper->parentWidget());
        QVERIFY(split && lower->parentWidget() == split);
        const auto drag = [&](QWidget* above, int by) {
            QSplitterHandle* handle = split->handle(split->indexOf(above));
            const QPoint from = handle->rect().center(), start = handle->mapToGlobal(from);
            QTest::mousePress(handle, Qt::LeftButton, {}, from);
            for (int i = 1; i <= 4; ++i) QTest::mouseMove(handle, handle->mapFromGlobal(start + QPoint(0, by * i / 4)));
            QTest::mouseRelease(handle, Qt::LeftButton, {}, handle->mapFromGlobal(start + QPoint(0, by)));
        };
        drag(upper, 2000); // au plus bas
        const int least[] = {upper->height(), lower->height()};
        drag(upper, -240);
        const int tall[] = {upper->height(), lower->height()};
        QVERIFY2(tall[0] > least[0] + 60 && tall[1] > least[1] + 60, qPrintable(QStringLiteral("%1 %2 -> %3 %4").arg(least[0]).arg(least[1]).arg(tall[0]).arg(tall[1])));
        QVERIFY(std::abs(tall[0] + tall[1] - least[0] - least[1] - 240) <= 3);
        drag(upper, 120);
        QVERIFY(upper->height() < tall[0] - 30 && lower->height() < tall[1] - 30);
        drag(upper, 2000);
        QCOMPARE(upper->height(), least[0]);
        QCOMPARE(lower->height(), least[1]);
        // La barre entre les deux rangées ne change qu'elles
        drag(upper, -240);
        const int before[] = {upper->height(), lower->height()};
        const int documents = manager->centralWidget()->dockAreaWidget()->height();
        drag(lower, 40);
        QCOMPARE(upper->height(), before[0] + 40);
        QCOMPARE(lower->height(), before[1] - 40);
        QCOMPARE(manager->centralWidget()->dockAreaWidget()->height(), documents);
    }

    // Balance des couleurs : « Conserver la luminosité » confirmé sert à la boîte et aux calques suivants, pas celui d'une boîte annulée
    void colorBalanceKeepsLuminosityChoice()
    {
        const auto forget = qScopeGuard([kept = colorBalanceKeepsLuminosity] { colorBalanceKeepsLuminosity = kept; });
        colorBalanceKeepsLuminosity.reset();
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(100, 80, true);
        Session* s = w.currentSession();
        const auto box = [&](bool keep, bool ok) {
            std::optional<bool> was;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                if (auto* check = dlg->findChild<QCheckBox*>(QStringLiteral("colorBalanceLuminosity"))) {
                    was = check->isChecked();
                    check->setChecked(keep);
                }
                ok ? dlg->accept() : dlg->reject();
            });
            w.command(QStringLiteral("image.adjustments.colorBalance"))->trigger();
            return was;
        };
        QCOMPARE(box(false, false), std::optional(true));
        QCOMPARE(box(false, true), std::optional(true)); // l'annulée n'a rien retenu
        QCOMPARE(box(false, true), std::optional(false));
        const auto add = [&] {
            w.panel(QStringLiteral("adjustments"))->findChild<QToolButton*>(QStringLiteral("adjust-%1").arg(int(img::Adjustment::Kind::ColorBalance)))->click();
            return s->doc().activeLayer()->adjustment->preserveLuminosity;
        };
        QVERIFY(!add());
        QCheckBox* keep = nullptr;
        QTRY_VERIFY((keep = w.propertiesPanel()->findChild<QCheckBox*>(QStringLiteral("colorBalanceLuminosity"))));
        QVERIFY(!keep->isChecked());
        keep->click(); // dans Propriétés
        QVERIFY(add());
        s->setUnsaved(false);
    }

    // Barre des tâches du Pinceau de réglage : « Appliquer à l'objet », en toutes lettres (PhotoCraft #17621)
    void adjustmentTaskBarNamesTheObjectButton()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(160, 80, true);
        w.setTool(Tool::AdjustmentBrush);
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("adjustmentBrush"));
        auto* object = w.taskBar()->findChild<QToolButton*>(QStringLiteral("adjustmentTaskObject"));
        QVERIFY(object);
        QCOMPARE(object->text(), QStringLiteral("Appliquer à l'objet"));
        QVERIFY(object->toolButtonStyle() != Qt::ToolButtonIconOnly && object->width() > 60);
        object->click();
        QVERIFY(w.tools().adjustmentBrush.chooseObject);
        QVERIFY(w.findChild<QToolButton*>(QStringLiteral("adjustmentBrushChooseObject"))->isChecked());
    }

    // Un bouton du stylet tenu sans toucher la tablette : la position du stylet laisse la souris bouger, et Alt redimensionne la
    // forme (PhotoCraft #24831)
    void penHoverWithAButtonLeavesTheMouse()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(200, 160, true);
        w.setTool(Tool::Brush);
        CanvasWidget* canvas = w.currentCanvas();
        const QPointF at = canvas->fromDoc({60, 60});
        const auto taken = [&](Qt::MouseButtons buttons) {
            QTabletEvent e(QEvent::TabletMove, QPointingDevice::primaryPointingDevice(), at, canvas->mapToGlobal(at), 0, 0, 0, 0, 0, 0, Qt::AltModifier, Qt::NoButton, buttons);
            QApplication::sendEvent(canvas, &e);
            return e.isAccepted();
        };
        QVERIFY(!taken(Qt::RightButton));
        QVERIFY(!w.currentSession()->isModified());
    }

    // Fusion HDR Pro : Gamma va jusqu'à 9 en Exposition et gamma, 9,99 en Adaptation locale (PhotoCraft #14016)
    void hdrGammaRangeFollowsTheMethod()
    {
        mergehdr::Settings start;
        start.tone.method = img::HdrToning::Method::LocalAdaptation;
        MergeHdrSettingsDialog set(nullptr, start);
        auto* gamma = set.findChild<QDoubleSpinBox*>(QStringLiteral("hdrGamma"));
        auto* method = set.findChild<QComboBox*>(QStringLiteral("hdrMethod"));
        const auto pick = [&](img::HdrToning::Method m) {
            for (int i = 0; i < method->count(); ++i) {
                method->setCurrentIndex(i);
                if (set.settings().tone.method == m) return true;
            }
            return false;
        };
        QVERIFY(pick(img::HdrToning::Method::LocalAdaptation));
        QCOMPARE(gamma->maximum(), 9.99);
        QVERIFY(pick(img::HdrToning::Method::ExposureGamma)); // sa propre valeur
        gamma->setValue(9.99);
        QCOMPARE(gamma->value(), 9.0);
    }

    // Remplir s'ouvre sur Contenu pris en compte ; sans sélection, sur Couleur de premier plan, sans perdre ce choix ; Alt +
    // Annuler rend les réglages de la première ouverture (PhotoCraft #14642, #17461)
    void fillOpensOnContentAware()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(100, 80, true);
        Session* s = w.currentSession();
        const auto look = [&](const std::function<void(QDialog*, QComboBox*)>& act) {
            bool seen = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                seen = true;
                act(dlg, dlg->findChild<QComboBox*>());
                if (dlg->isVisible()) dlg->reject();
            });
            w.command(QStringLiteral("edit.fill"))->trigger();
            return seen;
        };
        QVERIFY(look([](QDialog*, QComboBox* c) { QCOMPARE(c->currentText(), QStringLiteral("Couleur de premier plan")); }));
        s->combineSelection(img::Mask::rect(100, 80, {20, 20, 30, 30}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        QVERIFY(look([](QDialog* dlg, QComboBox* c) {
            QCOMPARE(c->currentText(), QStringLiteral("Contenu pris en compte"));
            c->setCurrentText(QStringLiteral("Noir"));
            auto* mode = dlg->findChild<QComboBox*>(QStringLiteral("fillMode"));
            const int normal = mode->currentIndex();
            mode->setCurrentIndex(mode->findText(QStringLiteral("Produit")));
            auto* cancel = dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Cancel);
            QTest::keyPress(dlg, Qt::Key_Alt, Qt::AltModifier);
            QTest::mouseClick(cancel, Qt::LeftButton, Qt::AltModifier);
            QTest::keyRelease(dlg, Qt::Key_Alt);
            QVERIFY(dlg->isVisible());
            QCOMPARE(c->currentText(), QStringLiteral("Contenu pris en compte"));
            QCOMPARE(mode->currentIndex(), normal);
        }));
        s->setUnsaved(false);
    }

    // Teinte/Saturation : les rails montrent les teintes, du gris à la teinte réglée, du noir au blanc (PhotoCraft #1863, #6539)
    void hueSaturationTracksAreColored()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(100, 80, true);
        bool seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            const auto done = qScopeGuard([dlg] { dlg->reject(); });
            const auto track = [dlg](const QString& name) {
                QStringList out;
                for (auto* s : dlg->findChildren<ScaledSlider*>())
                    if (s->accessibleName() == name)
                        for (const QColor& c : s->property("trackColors").value<QList<QColor>>()) out << c.name();
                return out;
            };
            const auto field = [dlg](const QString& name) {
                for (auto* f : dlg->findChildren<QDoubleSpinBox*>())
                    if (f->accessibleName() == name) return f;
                return static_cast<QDoubleSpinBox*>(nullptr);
            };
            const QString saturation = QStringLiteral("Saturation :"), hue = QStringLiteral("Teinte :");
            const QStringList hues = track(hue);
            QCOMPARE(hues.size(), 7);
            QCOMPARE(hues[3], QStringLiteral("#ff0000")); // 0, au milieu
            QCOMPARE(track(saturation), (QStringList{QStringLiteral("#808080"), QStringLiteral("#ff0000")}));
            field(hue)->setValue(120);
            QCOMPARE(track(saturation).last(), QStringLiteral("#00ff00"));
            QCOMPARE(track(QStringLiteral("Luminosité :")), (QStringList{QStringLiteral("#000000"), QStringLiteral("#808080"), QStringLiteral("#ffffff")}));
            seen = true;
        });
        w.command(QStringLiteral("image.adjustments.hueSaturation"))->trigger();
        QVERIFY(seen);
        w.currentSession()->setUnsaved(false);
    }

    // Un filtre dynamique Noir et blanc rouvert : Auto lit les couleurs d'avant lui (PhotoCraft #9301)
    void reopenedBlackWhiteFilterReadsItsInput()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(60, 40, true);
        Session* s = w.currentSession();
        s->combineSelection(img::Mask::rect(60, 40, {0, 0, 40, 40}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        s->fill({100, 0, 0, 255}, {}, QStringLiteral("Remplir"));
        s->combineSelection(img::Mask::rect(60, 40, {40, 0, 20, 40}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        s->fill({0, 0, 200, 255}, {}, QStringLiteral("Remplir"));
        s->deselect();
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        const auto automatic = [&](const std::function<void()>& open, bool ok) {
            std::vector<double> out;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                for (auto* b : dlg->findChildren<QPushButton*>())
                    if (b->text() == QStringLiteral("Auto")) b->click();
                for (auto* f : dlg->findChildren<QDoubleSpinBox*>()) out.push_back(f->value());
                ok ? dlg->accept() : dlg->reject();
            });
            open();
            return out;
        };
        const auto first = automatic([&] { w.command(QStringLiteral("image.adjustments.blackWhite"))->trigger(); }, true);
        QVERIFY(first.size() >= 6);
        // Les deux couleurs donnent le même gris avec les réglages de départ : Auto les sépare
        const auto start = img::Adjustment{}.bwWeights;
        QVERIFY(!std::equal(start.begin(), start.end(), first.begin()));
        const int layer = s->doc().active();
        QCOMPARE(s->doc().layer(layer).smart->filters.size(), size_t(1));
        QCOMPARE(automatic([&] { w.editSmartFilter(layer, 0); }, false), first);
        s->setUnsaved(false);
    }

    // Panneaux Dégradés et Motifs : un dossier glissé change de place, et l'ordre est gardé (PhotoCraft #3658)
    void presetFoldersMoveByDrag()
    {
        const auto drop = [](QTreeWidget& list, int from, int onto, int row) {
            const std::unique_ptr<QMimeData> data(list.model()->mimeData({list.model()->index(from, 0)}));
            const QModelIndex parent = onto < 0 ? QModelIndex() : list.model()->index(onto, 0);
            return data && list.model()->canDropMimeData(data.get(), Qt::CopyAction, row, 0, parent) &&
                   list.model()->dropMimeData(data.get(), Qt::CopyAction, row, 0, parent);
        };
        const auto names = [](const QTreeWidget& list) {
            QStringList out;
            for (int i = 0; i < list.topLevelItemCount(); ++i) out << list.topLevelItem(i)->text(0);
            return out;
        };
        const auto check = [&](QTreeWidget& list, const std::function<void()>& reload) {
            const QStringList before = names(list);
            QVERIFY(before.size() >= 2);
            QVERIFY(list.model()->index(0, 0).flags() & Qt::ItemIsDragEnabled);
            QVERIFY(drop(list, 0, -1, 2)); // sous le deuxième
            QStringList after = before;
            after.move(0, 1);
            QCOMPARE(names(list), after);
            QCOMPARE(list.currentItem()->text(0), before[0]);
            reload();
            QCOMPARE(names(list), after);
            QVERIFY(drop(list, 1, 0, -1)); // sur le premier : devant lui
            QCOMPARE(names(list), before);
            QVERIFY(!drop(list, 0, 0, -1)); // sur lui-même
        };
        GradientPicker gradients;
        gradients.enablePanelActions();
        PatternPicker patterns;
        patterns.enableLibraryActions();
        check(gradients, [] { GradientStore::instance().reload(); });
        check(patterns, [] { PatternLibrary::instance().reload(); });
        // Un dossier de motifs ne tombe pas parmi les dégradés, un dégradé ne tombe dans aucun dossier
        const std::unique_ptr<QMimeData> folder(patterns.model()->mimeData({patterns.model()->index(0, 0)}));
        QVERIFY(!gradients.model()->canDropMimeData(folder.get(), Qt::CopyAction, 0, 0, {}));
        const std::unique_ptr<QMimeData> preset(gradients.model()->mimeData({gradients.model()->index(0, 0, gradients.model()->index(0, 0))}));
        QVERIFY(GradientPicker::presetFromMime(preset.get()) && !gradients.model()->canDropMimeData(preset.get(), Qt::CopyAction, 0, 0, {}));
    }

    // Le bouton de la forme, dans la barre d'options, montre la pointe : ronde ou nette, tournée, échantillonnée (PhotoCraft #8936)
    void brushButtonShowsItsTip()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(100, 80, true);
        w.setTool(Tool::Brush);
        auto* options = w.findChild<OptionsBar*>();
        const auto icon = [&] {
            options->refresh();
            for (auto* b : options->findChildren<QToolButton*>(QStringLiteral("brushPresetButton")))
                if (b->isVisible()) return b->icon().pixmap(22, 22).toImage();
            return QImage();
        };
        img::BrushSettings& b = w.tools().brush;
        b.tip.reset();
        b.size = 60;
        b.hardness = 1;
        b.angle = 0;
        b.roundness = 1;
        const QImage hard = icon();
        QVERIFY(!hard.isNull() && hard.pixelColor(11, 11).alpha() == 255);
        b.hardness = 0;
        const QImage soft = icon();
        QVERIFY(soft.pixelColor(11, 4).alpha() < hard.pixelColor(11, 4).alpha());
        b.hardness = 1;
        b.roundness = 0.2f;
        const QImage flat = icon();
        QVERIFY(flat.pixelColor(11, 4).alpha() == 0 && flat.pixelColor(4, 11).alpha() > 200);
        b.angle = 90;
        QVERIFY(icon().pixelColor(11, 4).alpha() > 200);
        w.currentSession()->setUnsaved(false);
    }

    // Paramètres de forme : toute la ligne de Bruit coche la case et laisse les réglages montrés (PhotoCraft #4463) ; les curseurs
    // ont un nom pour les lecteurs d'écran (#5224)
    void switchRowsToggleAndKeepThePage()
    {
        ToolState tools;
        tools.tool = Tool::Brush;
        BrushSettingsPanel panel(&tools);
        panel.resize(420, 620);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        panel.showSection(2);
        auto* list = panel.findChild<QListWidget*>(QStringLiteral("brushSettingsSections"));
        auto* pages = panel.findChild<QStackedWidget*>(QStringLiteral("brushSettingsPages"));
        tools.brush.noise = false;
        panel.refresh();
        auto* row = list->item(8);
        list->scrollToItem(row);
        const QPoint name = list->visualItemRect(row).center();
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, name);
        QVERIFY(tools.brush.noise && row->checkState() == Qt::Checked);
        QCOMPARE(pages->currentIndex(), 2);
        QCOMPARE(list->currentRow(), 2);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, name);
        QVERIFY(!tools.brush.noise);
        const auto* spacing = panel.findChild<QSpinBox*>(QStringLiteral("tipSpacing"));
        QCOMPARE(spacing->accessibleName(), spacing->parentWidget()->findChild<ScaledSlider*>()->accessibleName());
        QVERIFY(!spacing->accessibleName().isEmpty());
    }

    // Correspondance de couleurs : la molette parcourt les tables sans jamais ouvrir « Charger 3D LUT… » (PhotoCraft #3304)
    void wheelOverTheLutListOpensNoFile()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(100, 80, true);
        bool asked = false, seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            auto* luts = dlg->findChild<QComboBox*>(QStringLiteral("luts"));
            const QString none = luts->currentText();
            const auto turn = [&](int delta) {
                QTimer::singleShot(0, dlg, [&, dlg] {
                    auto* top = QApplication::activeModalWidget();
                    if (!top || top == dlg) return;
                    asked = true;
                    static_cast<QDialog*>(top)->reject();
                });
                const QPointF at = luts->rect().center();
                QWheelEvent e(at, luts->mapToGlobal(at), {}, {0, delta}, Qt::NoButton, {}, Qt::NoScrollPhase, false);
                QApplication::sendEvent(luts, &e);
                QCoreApplication::processEvents();
            };
            turn(120);
            QCOMPARE(luts->currentText(), none);
            turn(-120);
            QVERIFY(luts->currentText() != none);
            seen = true;
            dlg->reject();
        });
        w.command(QStringLiteral("image.adjustments.colorLookup"))->trigger();
        QVERIFY(seen && !asked);
        w.currentSession()->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest433Peinture> registered;
#include "test_433_peinture.moc"

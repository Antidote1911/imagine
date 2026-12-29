#include "common.h"

#include <QFormLayout>

// Règles reprises de PhotoCraft : fin du recadrage dans la barre d'options et depuis le panneau Calques, largeurs du journal des
// mesures, fraction laissée par Alt sur un libellé, Sélection d'objet sans résultat, Pipette au bord de la vue, bulle de l'opacité,
// tailles hors limites des formes à créer, molette sur la liste des styles de police
class UiTest427ObjetsB : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.resize(1200, 900);
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }

    // La prochaine boîte de ce titre reçoit act, dès qu'elle est ouverte
    static void whenDialog(QObject* owner, const QString& title, std::function<void(QDialog*)> act)
    {
        auto* watch = new QTimer(owner);
        QObject::connect(watch, &QTimer::timeout, watch, [watch, title, act] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg || dlg->windowTitle() != title) return;
            watch->stop();
            watch->deleteLater();
            act(dlg);
        });
        watch->start(5);
    }

    static QPoint at(CanvasWidget* c, QPointF doc) { return c->viewRotation().map(c->fromDoc(doc)).toPoint(); }

    static void slide(QWidget* w, QPointF p, Qt::KeyboardModifiers mods = {})
    {
        QMouseEvent e(QEvent::MouseMove, p, w->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, mods);
        QApplication::sendEvent(w, &e);
    }

    static void move(CanvasWidget* c, QPointF doc, Qt::KeyboardModifiers mods = {}) { slide(c, at(c, doc), mods); }

    static void drag(CanvasWidget* c, QPointF from, QPointF to)
    {
        QTest::mousePress(c, Qt::LeftButton, {}, at(c, from));
        for (const double t : {0.3, 0.7, 1.0}) move(c, from + (to - from) * t);
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(c, to));
    }

    static QString label(Session* s) { return QString::fromStdString(s->history().label(s->history().index())); }

    // Un document de trois calques, « Haut » actif, et un cadre de recadrage en cours
    static CanvasWidget* cropping(MainWindow& w)
    {
        CanvasWidget* c = w.newDocument(400, 300, true);
        Session* s = c->session();
        for (const char* name : {"Milieu", "Haut"}) {
            s->addLayer();
            s->doc().activeLayer()->name = name;
        }
        s->commit(QStringLiteral("Calques"));
        w.setTool(Tool::Crop);
        w.tools().crop.classic = false;
        drag(c, {40, 30}, {240, 180});
        return c;
    }

private slots:
    // Recadrage : Annuler et Valider ne se montrent que pour un cadre changé, ou quand valider le cadre de départ supprimerait des pixels
    void cropEndsShowWithAFrame()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        Session* s = c->session();
        w.setTool(Tool::Crop);
        w.tools().cropDelete = true;
        auto* cancel = w.findChild<QToolButton*>(QStringLiteral("cropCancel"));
        auto* commit = w.findChild<QToolButton*>(QStringLiteral("cropCommit"));
        QVERIFY(cancel && commit);
        QTRY_VERIFY(cancel->isHidden() && commit->isHidden());
        drag(c, {60, 40}, {200, 150});
        QVERIFY(c->cropPending());
        QTRY_VERIFY(!cancel->isHidden() && !commit->isHidden());
        cancel->click();
        QTRY_VERIFY(cancel->isHidden() && commit->isHidden());
        // Des pixels hors du document : le cadre de départ les supprimerait
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({-40, 10, 80, 40}, {200, 0, 0, 255});
        s->commit(QStringLiteral("Peint"));
        w.setTool(Tool::Brush);
        w.setTool(Tool::Crop);
        QVERIFY(!c->cropPending());
        QTRY_VERIFY(!commit->isHidden());
        s->undo(); // le calque redevient vide
        QTRY_VERIFY(commit->isHidden());
        s->redo();
        QTRY_VERIFY(!commit->isHidden());
        commit->click();
        QCOMPARE(img::contentBounds(*s->doc().activeLayer()).x, 0);
        QTRY_VERIFY(commit->isHidden());
        s->setUnsaved(false);
    }

    // Recadrage : Réinitialiser est grisé tant que rien n'est à défaire
    void cropResetGreyedUntilEdited()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        w.setTool(Tool::Crop);
        auto* reset = w.findChild<QToolButton*>(QStringLiteral("cropReset"));
        QVERIFY(reset);
        QTRY_VERIFY(!reset->isEnabled());
        drag(c, {60, 40}, {200, 150});
        QTRY_VERIFY(reset->isEnabled());
        reset->click();
        QVERIFY(!c->cropPending());
        QTRY_VERIFY(!reset->isEnabled());
        c->session()->setUnsaved(false);
    }

    // Un appui dans le panneau Calques valide d'abord le recadrage, puis agit sur la ligne du document recadré
    void layersPanelPressCommitsCrop()
    {
        MainWindow w;
        QVERIFY(shown(w));
        auto* panel = w.findChild<LayersPanel*>();
        auto* rows = panel->findChild<QListWidget*>(QStringLiteral("cropPreviewRows"));
        QVERIFY(rows);
        const auto committed = [&](CanvasWidget* c, int states, int after) {
            Session* s = c->session();
            QCOMPARE(s->history().index(), states + 1 + after);
            QCOMPARE(QString::fromStdString(s->history().label(states + 1)), QStringLiteral("Recadrer"));
            QVERIFY(s->doc().width() < 400);
            QVERIFY(!c->cropPending());
        };
        const auto second = [&] { return rows->visualItemRect(rows->item(1)); };
        { // clic gauche : la deuxième ligne est celle de « Milieu »
            CanvasWidget* c = cropping(w);
            Session* s = c->session();
            QTRY_VERIFY(rows->isVisible() && rows->count() == 2);
            const int before = s->history().index();
            QTest::mouseClick(rows->viewport(), Qt::LeftButton, {}, second().center());
            committed(c, before, 0);
            QTRY_COMPARE(s->doc().activeLayer()->name, std::string("Milieu"));
            s->setUnsaved(false);
        }
        { // clic droit : la ligne est choisie, sans menu
            CanvasWidget* c = cropping(w);
            Session* s = c->session();
            QTRY_VERIFY(rows->isVisible() && rows->count() == 2);
            const int before = s->history().index();
            QSignalSpy menu(panel, &LayersPanel::contextMenuRequested);
            const QPoint p = second().center();
            QTest::mousePress(rows->viewport(), Qt::RightButton, {}, p);
            auto* list = panel->findChild<QListWidget*>();
            QWidget* under = list->viewport();
            QContextMenuEvent ask(QContextMenuEvent::Mouse, p, under->mapToGlobal(p));
            QApplication::sendEvent(under, &ask);
            QTest::mouseRelease(under, Qt::RightButton, {}, p);
            committed(c, before, 0);
            QCOMPARE(s->doc().activeLayer()->name, std::string("Milieu"));
            QCOMPARE(menu.count(), 0);
            QTest::mousePress(under, Qt::RightButton, {}, p); // le clic droit suivant l'ouvre
            QTimer closer; // la boucle du menu
            connect(&closer, &QTimer::timeout, &closer, [] {
                if (QWidget* open = QApplication::activePopupWidget()) open->close();
            });
            closer.start(20);
            QContextMenuEvent again(QContextMenuEvent::Mouse, p, under->mapToGlobal(p));
            QApplication::sendEvent(under, &again);
            QCOMPARE(menu.count(), 1);
            QTest::mouseRelease(under, Qt::RightButton, {}, p);
            s->setUnsaved(false);
        }
        { // l'œil : le calque se masque, dans un état à lui
            CanvasWidget* c = cropping(w);
            Session* s = c->session();
            QTRY_VERIFY(rows->isVisible() && rows->count() == 2);
            const int before = s->history().index();
            QTest::mouseClick(rows->viewport(), Qt::LeftButton, {}, QPoint(second().left() + 8, second().center().y()));
            QTRY_VERIFY(!s->doc().layer(1).visible);
            committed(c, before, 1);
            s->setUnsaved(false);
        }
        { // le champ Opacité aussi ; l'onglet Couches, non
            CanvasWidget* c = cropping(w);
            Session* s = c->session();
            QTRY_VERIFY(rows->isVisible());
            const int before = s->history().index();
            ads::CDockWidget* own = nullptr;
            for (QWidget* up = panel; up && !own; up = up->parentWidget()) own = qobject_cast<ads::CDockWidget*>(up);
            QVERIFY(own);
            for (const char* tab : {"channels", "layers"}) {
                for (ads::CDockWidget* d : own->dockAreaWidget()->dockWidgets())
                    if (d->objectName() == QLatin1String(tab)) d->setAsCurrentTab();
                QCOMPARE(panel->isVisible(), qstrcmp(tab, "layers") == 0);
                QVERIFY(c->cropPending());
            }
            auto* opacity = panel->findChild<QSpinBox*>(QStringLiteral("panelOpacity"));
            QTRY_VERIFY(opacity->isVisible());
            QTest::mouseClick(opacity->findChild<QLineEdit*>(), Qt::LeftButton);
            committed(c, before, 0);
            s->setUnsaved(false);
        }
        { // sans cadre en cours, un clic choisit seulement
            CanvasWidget* c = cropping(w);
            Session* s = c->session();
            c->cancelCrop();
            QTRY_VERIFY(!rows->isVisible());
            const int before = s->history().index();
            auto* list = panel->findChild<QListWidget*>();
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualItemRect(list->item(1)).center());
            QTRY_COMPARE(s->doc().activeLayer()->name, std::string("Milieu"));
            QCOMPARE(s->history().index(), before);
            QCOMPARE(s->doc().width(), 400);
            s->setUnsaved(false);
        }
    }

    // Journal des mesures : une colonne tirée garde sa largeur, jusqu'à la fermeture du panneau
    void measurementLogWidthsLastUntilClosed()
    {
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(200, 150, true)->session();
        s->combineSelection(img::Mask::rect(200, 150, {10, 10, 50, 40}), img::Mask::Op::Replace, QStringLiteral("Sélection"));
        QVERIFY(w.recordMeasurements());
        QTableWidget* table = w.measurementLogPanel()->table();
        QVERIFY(table->columnCount() > 2);
        QTRY_VERIFY(table->isVisible());
        const int start = table->columnWidth(0), other = table->columnWidth(1);
        QWidget* header = table->horizontalHeader()->viewport();
        const QPoint edge(table->horizontalHeader()->sectionViewportPosition(0) + start - 1, header->height() / 2);
        QTest::mousePress(header, Qt::LeftButton, {}, edge);
        slide(header, edge + QPoint(30, 0));
        slide(header, edge + QPoint(60, 0));
        QTest::mouseRelease(header, Qt::LeftButton, {}, edge + QPoint(60, 0));
        const int wide = table->columnWidth(0);
        QVERIFY(wide > start + 40);
        QVERIFY(w.recordMeasurements());
        QCOMPARE(table->columnWidth(0), wide);
        QCOMPARE(table->columnWidth(1), other);
        const int rows = table->rowCount();
        QAction* panel = w.command(QStringLiteral("window.panel.measurementLog"));
        panel->trigger();
        QTRY_VERIFY(!table->isVisible());
        panel->trigger();
        QTRY_VERIFY(table->isVisible());
        QCOMPARE(table->columnWidth(0), start);
        QCOMPARE(table->rowCount(), rows);
        s->setUnsaved(false);
    }

    // Libellé glissé avec Alt : la fraction restante est abandonnée, pas arrondie au-dessus
    void altScrubDropsTheFraction()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(100, 80, true);
        QWidget page;
        auto* form = new QFormLayout(&page);
        auto* field = new QSpinBox;
        field->setRange(0, 100);
        auto* name = new QLabel(QStringLiteral("Opacité :"));
        name->setBuddy(field);
        form->addRow(name, field);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        const auto scrub = [&](std::initializer_list<std::pair<int, Qt::KeyboardModifiers>> steps) {
            field->setValue(20);
            QPointF p(5, 5);
            QTest::mousePress(name, Qt::LeftButton, {}, p.toPoint());
            for (const auto& [by, mods] : steps) slide(name, p += QPointF(by, 0), mods);
            QTest::mouseRelease(name, Qt::LeftButton, {}, p.toPoint());
            return field->value();
        };
        const Qt::KeyboardModifiers none, alt = Qt::AltModifier, shift = Qt::ShiftModifier;
        QCOMPARE(scrub({{5, none}}), 25);
        QCOMPARE(scrub({{5, alt}}), 20);
        QCOMPARE(scrub({{15, alt}, {1, none}}), 22);
        QCOMPARE(scrub({{30, alt}}), 23);
        QCOMPARE(scrub({{10, none}, {20, alt}}), 32);
        QCOMPARE(scrub({{5, none}, {2, shift}}), 45);
    }

    // Sélection d'objet : un cadre qui ne trouve rien ouvre une alerte ; là où le calque est vide, il garde un état. Un clic reste muet
    void objectNotFoundAlerts()
    {
        const QString key = QStringLiteral("dialogs/objectNotFoundSkip");
        QSettings().remove(key);
        const auto restore = qScopeGuard([key] { QSettings().remove(key); });
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({40, 40, 160, 120}, {220, 30, 30, 255});
        s->commit(QStringLiteral("Peint"));
        w.setTool(Tool::ObjectSelection);
        w.tools().object.finder = true;
        w.tools().object.allLayers = false;
        w.tools().object.lasso = false;
        QSignalSpy said(c, &CanvasWidget::message);
        const auto alert = [&] { return c->findChild<QMessageBox*>(QStringLiteral("objectNotFound")); };
        const auto close = [&](bool skip) {
            QMessageBox* box = alert();
            box->checkBox()->setChecked(skip);
            box->button(QMessageBox::Ok)->click();
            QTRY_VERIFY(!alert());
        };
        int before = s->history().index();
        drag(c, {70, 70}, {150, 130}); // dans la couleur unie
        QVERIFY(alert());
        QVERIFY(!s->doc().hasSelection());
        QCOMPARE(s->history().index(), before);
        close(false);
        drag(c, {260, 40}, {360, 120}); // le calque est vide ici
        QVERIFY(alert());
        QVERIFY(!s->doc().hasSelection());
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(label(s), QStringLiteral("Sélection d'objet"));
        close(true);
        drag(c, {260, 40}, {360, 120});
        QVERIFY(!alert());
        QCOMPARE(s->history().index(), before + 2); // l'état reste, sans l'alerte
        QCOMPARE(said.count(), 0);
        QSettings().remove(key);
        before = s->history().index();
        w.tools().object.allLayers = true;
        QTest::mouseClick(c, Qt::LeftButton, {}, at(c, {390, 290}));
        QVERIFY(!alert());
        s->setUnsaved(false);
    }

    // Pipette : les barres de défilement sont hors de l'image, et le relâchement dehors fait défiler un dernier pas
    void eyedropperScrollsOverTheBars()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(4000, 3000, true);
        c->zoomTo(1, {0, 0});
        w.setTool(Tool::Eyedropper);
        auto* bar = c->findChild<QScrollBar*>(QStringLiteral("canvasVScroll"));
        QVERIFY(bar && bar->isVisible());
        const auto left = [&] { return c->toDoc({0, 0}).x(); };
        const double edge = c->width() - bar->width(), y = c->height() / 2.;
        QTest::mousePress(c, Qt::LeftButton, {}, QPoint(c->width() / 2, int(y)));
        double from = left();
        slide(c, {edge - 20, y});
        QCOMPARE(left(), from);
        slide(c, {edge + 4, y});
        QVERIFY(left() > from);
        from = left();
        QTest::qWait(60); // sans minuterie
        QCOMPARE(left(), from);
        QTest::mouseRelease(c, Qt::LeftButton, {}, QPoint(int(edge) + 4, int(y)));
        QVERIFY(left() > from);
        from = left();
        QMouseEvent hover(QEvent::MouseMove, QPointF(edge + 5, y), c->mapToGlobal(QPointF(edge + 5, y)), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(c, &hover);
        QCOMPARE(left(), from);
        c->session()->setUnsaved(false);
    }

    // Nouveau calque : le champ Opacité et son curseur donnent leur plage en pour cent
    void newLayerOpacityTip()
    {
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(60, 40, true)->session();
        QString field, slider;
        whenDialog(&w, QStringLiteral("Nouveau calque"), [&](QDialog* dlg) {
            const auto close = qScopeGuard([dlg] { dlg->reject(); });
            auto* opacity = dlg->findChild<QSpinBox*>(QStringLiteral("layerOpacity"));
            field = opacity->toolTip();
            opacity->findChild<QAction*>(QStringLiteral("sliderArrow"))->trigger();
            if (auto* knob = opacity->findChild<QSlider*>(QStringLiteral("popupSlider"))) slider = knob->toolTip();
            if (QWidget* menu = QApplication::activePopupWidget()) menu->close();
        });
        w.command(QStringLiteral("layer.new.layer"))->trigger();
        QCOMPARE(field, QStringLiteral("Minimum : 0 %, maximum : 100 %"));
        QCOMPARE(slider, field);
        s->setUnsaved(false);
    }

    // Boîtes Créer : une taille tapée hors des limites prend la plus proche et le dit, une fois ; Créer une ellipse y met son titre
    void createShapeRangeAlerts()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        const auto run = [&](Tool tool, const QString& title, const QString& typed, bool high, const QString& alertTitle) {
            w.setTool(tool);
            QString seen, text;
            double kept = -1;
            int count = 0;
            whenDialog(&w, title, [&](QDialog* dlg) {
                const auto close = qScopeGuard([dlg] { dlg->reject(); });
                auto* width = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("shapeWidth"));
                width->setFocus();
                width->selectAll();
                QTest::keyClicks(width, typed);
                QFocusEvent out(QEvent::FocusOut, Qt::TabFocusReason);
                QApplication::sendEvent(width, &out);
                const auto box = [dlg] { return dlg->findChild<QMessageBox*>(QStringLiteral("emptiedFieldAlert")); };
                if (!QTest::qWaitFor([&] { return box() != nullptr; }, 2000)) return;
                kept = width->value();
                QVERIFY(high ? kept == width->maximum() : kept == width->minimum());
                seen = box()->windowTitle();
                text = box()->text();
                box()->button(QMessageBox::Ok)->click();
                QTest::qWait(60);
                count = 1 + (box() != nullptr);
            });
            emit c->shapeDialogRequested(QPointF(50, 50));
            QCOMPARE(seen, alertTitle);
            QCOMPARE(count, 1);
            QVERIFY(text.contains(QStringLiteral("La valeur la plus proche a été insérée")));
        };
        const QString own = QStringLiteral("Imagine");
        run(Tool::EllipseShape, QStringLiteral("Créer une ellipse"), QStringLiteral("0"), false, QStringLiteral("Créer une ellipse"));
        run(Tool::EllipseShape, QStringLiteral("Créer une ellipse"), QStringLiteral("400000"), true, QStringLiteral("Créer une ellipse"));
        run(Tool::Rectangle, QStringLiteral("Créer un rectangle"), QStringLiteral("400000"), true, own);
        run(Tool::Polygon, QStringLiteral("Créer un polygone"), QStringLiteral("400000"), true, own);
        c->session()->setUnsaved(false);
    }

    // Texte : la molette ne change plus le style de police d'une liste déjà cliquée ; au simple survol, si
    void wheelLeavesClickedFontStyle()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(300, 200, true);
        w.setTool(Tool::Type);
        QComboBox* list = nullptr;
        for (QComboBox* b : w.findChildren<QComboBox*>(QStringLiteral("textStyle")))
            if (b->isVisible()) list = b;
        QVERIFY(list);
        const QSignalBlocker quiet(list); // les styles d'essai n'existent dans aucune police
        list->clear();
        list->addItems({QStringLiteral("Maigre"), QStringLiteral("Normal"), QStringLiteral("Gras")});
        list->setCurrentIndex(1);
        const auto wheel = [&](int notch) {
            const QPointF p = list->rect().center();
            QEnterEvent in(p, p, list->mapToGlobal(p));
            QApplication::sendEvent(list, &in);
            QWheelEvent e(p, list->mapToGlobal(p), {}, {0, 120 * notch}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(list, &e);
        };
        w.currentCanvas()->setFocus();
        QVERIFY(!list->hasFocus());
        wheel(-1);
        QCOMPARE(list->currentIndex(), 2);
        QVERIFY(!list->hasFocus());
        list->setFocus(Qt::MouseFocusReason); // ce que fait un clic
        QTRY_VERIFY(list->hasFocus());
        for (const int notch : {1, 1, -1}) wheel(notch);
        QCOMPARE(list->currentIndex(), 2);
        w.currentSession()->setUnsaved(false);
    }

    // Une icône fermée seule le reste dans un espace de travail gardé, et y revient avec lui
    void closedPanelIconStaysInWorkspace()
    {
        MainWindow w;
        QVERIFY(shown(w));
        PanelIcons* icons = w.panelIcons();
        QStringList pair;
        for (const QStringList& g : icons->groups())
            if (g.size() > 1 && pair.isEmpty() && icons->isRevealed(g[0]) && icons->isRevealed(g[1])) pair = g;
        QVERIFY(!pair.isEmpty());
        icons->closePanels({pair[0]});
        w.newWorkspace(QStringLiteral("Sans icône"));
        w.selectWorkspace(QStringLiteral("essentials"));
        w.resetWorkspace();
        QVERIFY(w.panelIcons()->isRevealed(pair[0]));
        w.selectWorkspace(QStringLiteral("custom:Sans icône"));
        QVERIFY(!w.panelIcons()->isRevealed(pair[0]));
        QVERIFY(w.panelIcons()->isRevealed(pair[1]));
        // Ramenée puis Réinitialiser : l'espace gardé l'emporte
        w.command(QStringLiteral("window.panel.") + pair[0])->trigger();
        QVERIFY(w.panelIcons()->isRevealed(pair[0]));
        w.resetWorkspace();
        QVERIFY(!w.panelIcons()->isRevealed(pair[0]));
        w.selectWorkspace(QStringLiteral("essentials"));
        QVERIFY(w.deleteWorkspace(QStringLiteral("Sans icône")));
    }

    // Recadrage de perspective : un autre outil choisi bouton tenu abandonne le glisser (PhotoCraft #9223)
    void toolChangeDropsPerspectiveDrag()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        Session* s = c->session();
        const int states = s->history().count();
        // Un cadre neuf disparaît
        w.setTool(Tool::PerspectiveCrop);
        QTest::mousePress(c, Qt::LeftButton, {}, at(c, {60, 40}));
        move(c, {120, 90});
        move(c, {200, 150});
        QVERIFY(c->perspectiveQuad());
        w.setTool(Tool::Brush);
        move(c, {250, 170});
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(c, {250, 170}));
        QVERIFY(!c->perspectiveQuad());
        QCOMPARE(s->docRect().size(), QSize(300, 200));
        QCOMPARE(s->history().count(), states);
        // Un quadrilatère déjà posé reprend ses coins d'avant le glisser
        w.setTool(Tool::PerspectiveCrop);
        drag(c, {60, 40}, {200, 150});
        QVERIFY(c->perspectiveQuad());
        const img::Quad before = *c->perspectiveQuad();
        QTest::mousePress(c, Qt::LeftButton, {}, at(c, {60, 40}));
        move(c, {80, 60});
        move(c, {100, 70});
        QVERIFY(*c->perspectiveQuad() != before);
        c->cancelToolGesture(); // ce que fait le changement d'outil avant tout
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(c, {100, 70}));
        QVERIFY(c->perspectiveQuad() && *c->perspectiveQuad() == before);
        QCOMPARE(s->docRect().size(), QSize(300, 200));
        QCOMPARE(s->history().count(), states);
        s->setUnsaved(false);
    }
};
static const UiTestsIn<UiTest427ObjetsB> registered;
#include "test_427_objetsb.moc"

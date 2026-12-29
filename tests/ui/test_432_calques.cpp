#include "common.h"

// Suppr dans les panneaux, métadonnées signalées en TIFF et PSD, lot 432
class UiTest432Calques : public UiTests {
    Q_OBJECT

    static void showPanel(MainWindow& w, const char* id)
    {
        QAction* a = w.command(QLatin1String(id));
        QVERIFY(a);
        const QString dock = QString::fromLatin1(id).section(u'.', -1);
        for (QWidget* x : QApplication::allWidgets())
            if (auto* d = qobject_cast<ads::CDockWidget*>(x); d && d->objectName() == dock) {
                if (d->isClosed()) a->trigger();
                if (d->isInFloatingContainer()) d->dockManager()->addDockWidget(ads::LeftDockWidgetArea, d); // une fenêtre flottante ne prend pas le clavier ici
                d->setAsCurrentTab();
            }
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
    }
    template <class W> static W* anywhere(const char* name) // un panneau derrière un autre n'est plus un enfant de la fenêtre
    {
        for (QWidget* x : QApplication::allWidgets())
            if (auto* f = qobject_cast<W*>(x); f && f->objectName() == QLatin1String(name)) return f;
        return nullptr;
    }
    static void clickRow(QListWidget* list, int row)
    {
        const QRect r = list->visualItemRect(list->item(row));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, {r.left() + 90, r.center().y()});
        QTest::qWait(20);
        list->setFocus();
    }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // Couches : la couche alpha choisie part, même avec une sélection ; ni une couche de couleur, ni le calque. La ligne du mode
    // Masque laisse la touche à l'image (PhotoCraft #28364)
    void deleteInChannels()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(80, 60, true)->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 80, 60}, {200, 40, 30, 255});
        s->commit(QStringLiteral("Remplir"));
        QVERIFY(s->newChannel(QStringLiteral("A")) && s->newChannel(QStringLiteral("B")) && s->newChannel(QStringLiteral("C")));
        showPanel(w, "window.panel.channels");
        auto* list = anywhere<QListWidget>("channelList");
        QVERIFY(list);
        QTRY_COMPARE(list->count(), 7);
        const auto names = [&] {
            QString out;
            for (const auto& c : s->doc().channels) out += QString::fromStdString(c.name);
            return out;
        };
        clickRow(list, 4);
        QCOMPARE(s->alphaTarget(), 0);
        QTest::keyClick(list, Qt::Key_Delete);
        QCOMPARE(names(), QStringLiteral("BC"));
        QTRY_COMPARE(list->count(), 6);
        s->selectAll();
        clickRow(list, 5);
        QTest::keyClick(list, Qt::Key_Delete);
        QCOMPARE(names(), QStringLiteral("B"));
        QTRY_COMPARE(list->count(), 5);
        s->deselect();
        for (const int row : {0, 1}) {
            clickRow(list, row);
            const int step = s->history().index();
            QTest::keyClick(list, Qt::Key_Delete);
            QTest::keyClick(list, Qt::Key_Backspace);
            QVERIFY(s->history().index() == step && names() == QStringLiteral("B") && s->doc().layerCount() == 2);
        }
        clickRow(list, 0);
        s->toggleQuickMask();
        QTRY_COMPARE(list->count(), 6);
        clickRow(list, 5);
        QVERIFY(s->quickMaskTargeted());
        QTest::keyClick(list, Qt::Key_Backspace);
        QVERIFY(s->inQuickMask() && names().startsWith(u'B'));
        QCOMPARE(s->doc().layerCount(), 1); // comme dans l'image (PhotoCraft #28363)
        w.dropDocuments();
    }

    // Tracés : le tracé visé, avec un outil de tracé ; avec un autre, le tracé de travail seul, et jamais le calque
    void deleteInPaths()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(80, 60, true)->session();
        s->addLayer();
        for (int i = 0; i < 2; ++i) {
            s->selectMask(img::Mask::rect(80, 60, {10 + i, 10, 30, 20}), QStringLiteral("Sélection"));
            showPanel(w, "window.panel.paths");
            anywhere<QToolButton>("pathFromSelection")->click();
            s->deselect();
        }
        QCOMPARE(s->paths().size(), size_t(1));
        auto* list = anywhere<QListWidget>("pathsList");
        QVERIFY(list);
        QTRY_COMPARE(list->count(), 1);
        w.setTool(Tool::Brush);
        for (const Qt::Key key : {Qt::Key_Delete, Qt::Key_Backspace}) {
            clickRow(list, 0);
            QCOMPARE(s->chosenPath(), 0);
            QTest::keyClick(list, key);
            QVERIFY(s->paths().empty() && s->doc().layerCount() == 2);
            s->undo();
            QTRY_COMPARE(list->count(), 1);
        }
        s->savePath(0, QStringLiteral("Contour"));
        QTRY_COMPARE(list->count(), 1);
        clickRow(list, 0);
        for (const Qt::Key key : {Qt::Key_Delete, Qt::Key_Backspace}) QTest::keyClick(list, key);
        QCOMPARE(s->paths().size(), size_t(1));
        QCOMPARE(s->doc().layerCount(), 2);
        for (const Tool tool : {Tool::PathSelection, Tool::DirectSelection}) {
            w.setTool(tool);
            list->setFocus();
            QTest::keyClick(list, tool == Tool::DirectSelection ? Qt::Key_Backspace : Qt::Key_Delete);
            QVERIFY(s->paths().empty() && s->doc().layerCount() == 2);
            QTest::keyClick(list, Qt::Key_Delete); // plus de tracé : toujours pas le calque
            QCOMPARE(s->doc().layerCount(), 2);
            s->undo();
            QTRY_COMPARE(list->count(), 1);
            clickRow(list, 0);
        }
        w.dropDocuments();
    }

    // Actions : l'action ou l'étape choisie, pas l'ensemble
    void deleteInActions()
    {
        ActionsPanel box;
        img::ActionStep step;
        step.command = "select.all";
        img::Action action;
        action.steps = {step, step};
        img::ActionSet one, two;
        one.name = "Un";
        two.name = "Deux";
        two.actions = {action, action};
        box.setSets({one, two});
        box.show();
        box.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&box));
        auto* tree = box.findChild<QTreeWidget*>(QStringLiteral("actionsTree"));
        tree->setFocus();
        const size_t sets = box.sets().size(), mine = sets - 1, actions = box.sets()[mine].actions.size();
        QVERIFY(actions >= 2);
        box.select({int(mine), 0, 0});
        const size_t steps = box.sets()[mine].actions[0].steps.size();
        QTest::keyClick(tree, Qt::Key_Delete);
        QCOMPARE(box.sets()[mine].actions[0].steps.size(), steps - 1);
        box.select({int(mine), 0, -1});
        QTest::keyClick(tree, Qt::Key_Backspace);
        QCOMPARE(box.sets()[mine].actions.size(), actions - 1);
        box.select({int(mine), -1, -1});
        QTest::keyClick(tree, Qt::Key_Delete);
        QVERIFY(box.sets().size() == sets && box.sets()[mine].actions.size() == actions - 1);
    }

    // Styles de caractères : Retour arrière aussi, et Suppr même avec une sélection, que la touche ne vide pas
    void deleteInTextStyles()
    {
        QSettings().setValue(QStringLiteral("dialogs/characterStyleDeleteSkip"), true);
        MainWindow w;
        w.show();
        Session* s = w.newDocument(80, 60, true)->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 80, 60}, {200, 40, 30, 255});
        s->commit(QStringLiteral("Remplir"));
        for (const char* name : {"Fort", "Doux"}) s->editTextStyleList([&](img::Document& d) { return img::createTextStyle(d, false, name, std::nullopt); });
        showPanel(w, "window.panel.characterStyles");
        auto* list = anywhere<QListWidget>("characterStylesList");
        QVERIFY(list);
        QTRY_COMPARE(list->count(), 3);
        QVERIFY(list->isVisible());
        s->selectAll();
        for (const Qt::Key key : {Qt::Key_Delete, Qt::Key_Backspace}) {
            const size_t before = s->doc().textStyles.character.size();
            list->setFocus();
            list->setCurrentRow(1, QItemSelectionModel::ClearAndSelect);
            QTest::keyClick(list, key);
            QCOMPARE(s->doc().textStyles.character.size(), before - 1);
            QTRY_COMPARE(list->count(), int(before));
            QCOMPARE(int(s->doc().activeLayer()->pixelAt(5, 5).a), 255);
        }
        w.dropDocuments();
    }

    // Styles de calque : comme la corbeille, un style livré reste
    void deleteInStyles()
    {
        auto& library = StyleLibrary::instance();
        library.resetForTests();
        const auto restore = qScopeGuard([&] { library.resetForTests(); });
        auto preset = library.groups().front().items.front();
        preset.name = "Ciel de nuit";
        library.add(preset);
        const auto count = [&] {
            size_t n = 0;
            for (const auto& g : library.groups()) n += g.items.size();
            return n;
        };
        StylePicker picker;
        picker.show();
        picker.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&picker));
        auto* tree = picker.findChild<QTreeWidget*>();
        tree->setFocus();
        const size_t all = count();
        tree->setCurrentItem(tree->topLevelItem(0)->child(0));
        QTest::keyClick(tree, Qt::Key_Delete);
        QCOMPARE(count(), all);
        QTreeWidgetItem* mine = nullptr;
        for (QTreeWidgetItemIterator it(tree); *it; ++it)
            if ((*it)->text(0) == QStringLiteral("Ciel de nuit")) mine = *it;
        QVERIFY(mine);
        tree->setCurrentItem(mine);
        QTest::keyClick(tree, Qt::Key_Backspace);
        QCOMPARE(count(), all - 1);
    }

    // Nuancier : Suppr ôte la nuance, sans vider la sélection de l'image
    void deleteInSwatches()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(80, 60, true)->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 80, 60}, {200, 40, 30, 255});
        s->commit(QStringLiteral("Remplir"));
        s->selectAll();
        showPanel(w, "window.panel.swatches");
        auto* grid = anywhere<QWidget>("swatchGrid");
        QVERIFY(grid);
        const auto count = [] { return SwatchStore::instance().groups().front().entries.size(); };
        const auto kept = SwatchStore::instance().groups().front().entries.front();
        const size_t before = count();
        QTest::mouseClick(grid, Qt::LeftButton, {}, QPoint(4 + 9, 4 + 22 + 9));
        grid->setFocus();
        QTest::keyClick(grid, Qt::Key_Delete);
        const auto back = qScopeGuard([&] { SwatchStore::instance().reset(); });
        QCOMPARE(count(), before - 1);
        QCOMPARE(int(s->doc().activeLayer()->pixelAt(5, 5).a), 255);
        w.dropDocuments();
    }

    // Rétablir une conversion en Multicouche, ou sa sortie : la cible et les yeux qu'elle avait laissés
    void redoneMultichannelKeepsItsTarget()
    {
        MainWindow w;
        Session* s = w.newDocument(40, 30, true)->session();
        const img::Document& d = s->doc();
        QVERIFY(s->newChannel(QStringLiteral("A")));
        s->selectChannel(img::alphaBase(d), false);
        w.command(QStringLiteral("image.mode.multichannel"))->trigger();
        w.command(QStringLiteral("image.mode.rgb"))->trigger();
        QCOMPARE(s->alphaTarget(), 0);
        s->undo();
        QCOMPARE(s->alphaTarget(), 3);
        s->selectChannel(img::alphaBase(d) + 1, false); // une autre cible entre-temps n'y change rien
        s->redo();
        QCOMPARE(d.color.format.mode, img::ColorMode::Rgb);
        QCOMPARE(s->alphaTarget(), 0);
        QVERIFY(!s->allColorsTargeted() && d.channels[0].visible);
        s->undo();
        s->undo();
        s->selectChannel(2, false);
        s->redo();
        QCOMPARE(s->alphaTarget(), 3);
        w.dropDocuments();
    }

    // Sélection d'objet sur un calque vide au-dessus de la photo : le clic ne prend rien, le cadre non plus (PhotoCraft #5246)
    void objectSelectionOnAnEmptyLayer()
    {
        MainWindow w;
        Session* s = w.newDocument(120, 90, true)->session();
        s->doc().layer(0).pixels.fillRect({40, 30, 40, 30}, {200, 30, 30, 255});
        s->commit(QStringLiteral("Remplir"));
        s->addLayer();
        const int step = s->history().index();
        QVERIFY(!s->objectSelectionAt({60, 45}, false, img::Mask::Op::Replace, true, nullptr));
        QVERIFY(!s->doc().hasSelection() && s->history().index() == step);
        QVERIFY(!s->objectSelection({30, 20, 60, 50}, {}, false, img::Mask::Op::Replace, false, true));
        QVERIFY(!s->doc().hasSelection());
        QVERIFY(s->objectSelectionAt({60, 45}, true, img::Mask::Op::Replace, true, nullptr) && s->doc().hasSelection());
        w.dropDocuments();
    }

    // Un contour en cours cache la sélection qu'il remplacera, pas celle qu'il complète ; Échap la remontre
    void newOutlineHidesTheSelection()
    {
        MainWindow w;
        w.resize(900, 700);
        w.show();
        CanvasWidget* c = w.newDocument(200, 150, true);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 200, 150}, {90, 140, 200, 255});
        s->commit(QStringLiteral("Remplir"));
        c->zoomActual();
        s->selectMask(img::Mask::rect(200, 150, {20, 20, 40, 40}), QStringLiteral("Sélection"));
        const auto ants = [&] { // des points noirs ou blancs sur le bord gauche
            const QImage image = c->grab().toImage();
            const QPoint a = c->fromDoc(QPointF(20, 25)).toPoint();
            int n = 0;
            for (int y = 0; y < 30; ++y)
                for (int x = -2; x <= 2; ++x) {
                    const QColor p = image.pixelColor((a + QPoint(x, y)) * image.devicePixelRatio());
                    n += p.lightness() < 40 || p.lightness() > 220;
                }
            return n;
        };
        QVERIFY(ants() > 10);
        const auto at = [&](int x, int y) { return c->fromDoc(QPointF(x, y)).toPoint(); };
        for (const Tool tool : {Tool::PolygonLasso, Tool::MagneticLasso}) {
            w.setTool(tool);
            for (const auto mods : {Qt::NoModifier, Qt::ShiftModifier}) {
                QTest::mouseClick(c, Qt::LeftButton, mods, at(100, 60));
                QTest::mouseClick(c, Qt::LeftButton, Qt::NoModifier, at(150, 60));
                QCOMPARE(ants() > 10, mods != Qt::NoModifier);
                QTest::keyClick(c, Qt::Key_Escape);
                QVERIFY(ants() > 10);
            }
        }
        for (const Tool tool : {Tool::Patch, Tool::ContentAwareMove}) {
            w.setTool(tool);
            QTest::mousePress(c, Qt::LeftButton, Qt::NoModifier, at(100, 60));
            QTest::mouseMove(c, at(130, 60));
            QTest::mouseMove(c, at(130, 90));
            QCOMPARE(ants(), 0);
            QTest::keyClick(c, Qt::Key_Escape);
            QTest::mouseRelease(c, Qt::LeftButton, Qt::NoModifier, at(130, 90));
            s->selectMask(img::Mask::rect(200, 150, {20, 20, 40, 40}), QStringLiteral("Sélection"));
            QVERIFY(ants() > 10);
        }
        w.dropDocuments();
    }

    // Supprimer et remplir la sélection sur un calque vide : le remplissage vient de l'image visible, dans le calque vide
    void deleteAndFillOnAnEmptyLayer()
    {
        MainWindow w;
        Session* s = w.newDocument(80, 60, true)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 80, 60}, {40, 160, 90, 255});
        s->doc().layer(0).pixels.fillRect({34, 24, 12, 12}, {220, 30, 30, 255});
        s->commit(QStringLiteral("Remplir"));
        s->addLayer();
        s->selectMask(img::Mask::rect(80, 60, {30, 20, 20, 20}), QStringLiteral("Sélection"));
        QString error;
        QVERIFY2(s->deleteAndFillSelection(&error), qPrintable(error));
        QCOMPARE(s->render().pixelColor(40, 30), QColor(40, 160, 90));
        QCOMPARE(s->doc().layer(1).pixels.pixel(40, 30).a, uint8_t(255));
        QCOMPARE(s->doc().layer(1).pixels.pixel(10, 10).a, uint8_t(0));
        QCOMPARE(s->doc().layer(0).pixels.pixel(40, 30).r, uint8_t(220));
        w.dropDocuments();
    }

    // L'œil d'un effet est sous la vignette du calque, pas dans la colonne des yeux des calques
    void effectEyesAreIndented()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(80, 60, true)->session();
        s->addLayer();
        s->editLayers([](img::Document& d) {
            d.activeLayer()->style = std::make_shared<const img::LayerStyle>(img::LayerStyle{true, {img::defaultEffect(img::FxKind::ColorOverlay)}});
            return true;
        }, QStringLiteral("Style"));
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        const auto row = [&](const QString& text) {
            for (int i = 0; i < list->count(); ++i)
                if (list->item(i)->text() == text) return i;
            return -1;
        };
        QTRY_VERIFY(row(QStringLiteral("Incrustation couleur")) > 0);
        // Les pixels clairs de l'œil, de la gauche de la ligne à son nom
        const auto eye = [&](int i) {
            const QRect r = list->visualItemRect(list->item(i));
            const QImage image = list->viewport()->grab(r).toImage().convertToFormat(QImage::Format_RGB32);
            for (int x = 0; x < image.width(); ++x)
                for (int y = 2; y < image.height() - 2; ++y)
                    if (qGray(image.pixel(x, y)) > 120) return int(x / image.devicePixelRatio());
            return -1;
        };
        const int header = row(QStringLiteral("Effets")), item = row(QStringLiteral("Incrustation couleur"));
        const int first = eye(header), second = eye(item);
        QVERIFY2(first >= 36 && second >= first + 12, qPrintable(QStringLiteral("%1 %2").arg(first).arg(second)));
        const auto shown = [&] { return s->doc().activeLayer()->style->items[0].enabled; };
        const QRect r = list->visualItemRect(list->item(item));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, {r.left() + second + 5, r.center().y()});
        QTRY_VERIFY(!shown());
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, {r.left() + second + 5, r.center().y()});
        QTRY_VERIFY(shown());
        w.dropDocuments();
    }

    // Un paquet XMP mal formé remplacé se dit aussi en TIFF et en PSD, sans faire passer l'enregistrement pour une copie
    void lostMetadataIsToldInLayeredFiles()
    {
        img::Document doc(8, 6);
        doc.addLayer("Fond");
        doc.layer(0).pixels.fillRect({0, 0, 8, 6}, {20, 90, 160, 255});
        QTemporaryDir dir;
        for (const bool broken : {false, true}) {
            doc.info.title = "Titre";
            doc.xmp = broken ? "<x:xmpmeta><rdf:RDF><mine:note>perdu</mine:note>" : "";
            for (const char* suffix : {"tif", "psd", "psb"}) {
                MainWindow w;
                Session* s = w.addDocument(doc, {}, QStringLiteral("a"))->session();
                s->addLayer();
                const QString path = dir.filePath(QStringLiteral("a.") + QLatin1String(suffix));
                QString error;
                QVERIFY2(w.writeFile(w.currentCanvas(), path, false, &error), qPrintable(error));
                QCOMPARE(w.statusBar()->currentMessage().contains(QStringLiteral("XMP")), broken);
                QCOMPARE(s->path(), path); // le document lui-même, pas une copie
                QVERIFY(!s->isModified());
                w.dropDocuments();
            }
        }
    }
};

static const UiTestsIn<UiTest432Calques> registered;
#include "test_432_calques.moc"

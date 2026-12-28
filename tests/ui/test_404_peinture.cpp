#include "common.h"

#include "brushespanel.h"
#include "colorpicker.h"
#include "patternpicker.h"
#include "shortcutsdialog.h"
#include "toolsettings.h"

#include <QClipboard>

class UiTest404Peinture : public UiTests {
    Q_OBJECT

    static QToolButton* brushButton(MainWindow& w)
    {
        for (auto* b : w.findChild<OptionsBar*>()->findChildren<QToolButton*>(QStringLiteral("brushPresetButton")))
            if (b->isVisible()) return b;
        return nullptr;
    }
    static QList<QToolButton*> recentTiles(MainWindow& w)
    {
        QList<QToolButton*> out;
        for (auto* t : brushButton(w)->menu()->findChildren<QToolButton*>(QStringLiteral("brushRecent")))
            if (t->isVisible()) out << t;
        return out;
    }
    // Referme l'alerte d'un champ et rend son texte ; vide s'il n'y en a pas
    static QString alertText()
    {
        QString text;
        for (int i = 0; i < 20 && text.isEmpty(); ++i) {
            QTest::qWait(10);
            for (QWidget* top : QApplication::topLevelWidgets())
                if (auto* box = qobject_cast<QMessageBox*>(top); box && box->isVisible() && box->objectName() == QStringLiteral("emptiedFieldAlert")) {
                    text = box->text();
                    box->close();
                }
        }
        return text;
    }
    static QString typeIn(QSpinBox* box, const QString& text)
    {
        box->setFocus();
        box->selectAll();
        QTest::keyClicks(box, text);
        QTest::keyClick(box, Qt::Key_Return);
        return alertText();
    }
    static void openMenu(MainWindow& w)
    {
        QToolButton* b = brushButton(w);
        b->menu()->popup(b->mapToGlobal(QPoint(0, b->height())));
        QTRY_VERIFY(b->menu()->isVisible());
    }

private slots:
    void cleanup()
    {
        QSettings s;
        s.remove(QStringLiteral("brushes/pickerSearch"));
        s.remove(QStringLiteral("brushes/pickerRecents"));
    }

    // Le Pot de peinture remplit au relâchement, au point d'appui ; Échap l'abandonne (PhotoCraft #17744)
    void bucketFillsOnRelease()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true);
        QTRY_VERIFY(canvas->width() > 300);
        Session* s = canvas->session();
        s->addLayer();
        w.setTool(Tool::PaintBucket);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto alpha = [&] { return s->doc().activeLayer()->pixels.pixel(50, 50).a; };
        const int before = s->history().index();
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(50, 50));
        QTest::mouseMove(canvas, at(70, 70));
        QCOMPARE(s->history().index(), before);
        QCOMPARE(int(alpha()), 0);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(70, 70));
        QCOMPARE(s->history().index(), before);
        QTest::qWait(QApplication::doubleClickInterval() + 20);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(50, 50));
        QTest::mouseMove(canvas, at(-20, 50));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(-20, 50)); // hors de l'image
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(int(alpha()), 255);
    }

    // Couleurs indexées et Bitmap : la première ligne des modes se lit « Seuil » (PhotoCraft #11815, #18509)
    void thresholdNamesNormal()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(40, 40, true);
        auto* art = w.findChild<QComboBox*>(QStringLiteral("artHistoryMode"));
        QVERIFY(art);
        auto* stack = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>();
        const auto first = [&](Tool tool) { // la première ligne du menu Mode de l'outil
            w.setTool(tool);
            for (auto* box : stack->currentWidget()->findChildren<QComboBox*>())
                if (box->findText(QStringLiteral("Fondu")) == 1) return box->itemText(0);
            return QString();
        };
        const auto brush = [&] { return first(Tool::Brush); };
        const auto clone = [&] { return first(Tool::CloneStamp); };
        const auto setMode = [&](img::ColorMode mode) {
            canvas->session()->doc().color.format.mode = mode;
            emit canvas->session()->layersChanged();
            w.setTool(Tool::ArtHistoryBrush);
        };
        const auto enabled = [&] {
            QStringList out;
            for (int i = 0; i < art->count(); ++i)
                if (qobject_cast<QStandardItemModel*>(art->model())->item(i)->isEnabled()) out << art->itemText(i);
            return out;
        };
        w.setTool(Tool::ArtHistoryBrush);
        QCOMPARE(art->itemText(0), QStringLiteral("Normal"));
        QCOMPARE(brush(), QStringLiteral("Normal"));
        setMode(img::ColorMode::Indexed);
        QCOMPARE(enabled(), QStringList{QStringLiteral("Seuil")});
        QCOMPARE(brush(), QStringLiteral("Seuil"));
        QCOMPARE(clone(), QStringLiteral("Seuil"));
        setMode(img::ColorMode::Bitmap);
        QCOMPARE(enabled(), (QStringList{QStringLiteral("Seuil"), QStringLiteral("Obscurcir"), QStringLiteral("Éclaircir")}));
        QCOMPARE(clone(), QStringLiteral("Normal"));
    }

    // Lab de 8 et 16 bits : le sélecteur s'ouvre sur L, garde les nombres du pixel, et les rend rouvert (PhotoCraft #19716,
    // #19720, #25355) ; ailleurs, le code hexadécimal est choisi. Le clic droit sur l'image ouvre le menu de la Pipette (#19715)
    void pickerInLab_data()
    {
        QTest::addColumn<int>("mode");
        QTest::addColumn<int>("sample");
        QTest::addColumn<bool>("lab");
        QTest::newRow("RVB 8") << int(img::ColorMode::Rgb) << int(img::SampleType::U8) << false;
        QTest::newRow("Lab 8") << int(img::ColorMode::Lab) << int(img::SampleType::U8) << true;
        QTest::newRow("Lab 16") << int(img::ColorMode::Lab) << int(img::SampleType::U16) << true;
    }
    void pickerInLab()
    {
        QFETCH(int, mode);
        QFETCH(int, sample);
        QFETCH(bool, lab);
        MainWindow w;
        w.resize(1300, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(80, 60, true);
        QTRY_VERIFY(canvas->width() > 300);
        Session* s = canvas->session();
        s->fill({255, 128, 0, 255}, {}, QStringLiteral("Remplir"));
        s->editLayers([&](img::Document& d) {
            if (static_cast<img::ColorMode>(mode) != d.color.format.mode && !img::convertMode(d, static_cast<img::ColorMode>(mode), false, "f")) return false;
            if (static_cast<img::SampleType>(sample) != d.color.format.sample) img::convertDepth(d, static_cast<img::SampleType>(sample), false, "f", "g");
            return true;
        }, QStringLiteral("Test"));
        QCOMPARE(int(s->doc().color.format.mode), mode);
        QCOMPARE(int(s->doc().color.format.sample), sample);
        auto* well = w.findChild<ToolBox*>()->colorWell();
        const auto stored = s->pickLab({20, 20}, 1);
        QCOMPARE(stored.has_value(), lab);
        const auto open = [&](const std::function<void(ColorPickerDialog*)>& act) {
            bool ran = false;
            QTimer::singleShot(200, &w, [&] {
                auto* dlg = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                ran = true;
                act(dlg);
                if (dlg->isVisible()) dlg->accept();
            });
            QTest::mouseClick(well, Qt::LeftButton, {}, QPoint(6, 6));
            return ran;
        };
        const auto spin = [](ColorPickerDialog* d, const char* name) { return d->findChild<QSpinBox*>(QLatin1String(name)); };
        QVERIFY(open([&](ColorPickerDialog* d) {
            auto* hex = d->findChild<QLineEdit*>(QStringLiteral("pickerHex"));
            if (lab) {
                QCOMPARE(d->focusWidget(), spin(d, "pickerLabL"));
                QVERIFY(spin(d, "pickerLabL")->findChild<QLineEdit*>()->hasSelectedText());
                QTest::keyClick(d->focusWidget(), Qt::Key_Tab);
                QCOMPARE(d->focusWidget(), spin(d, "pickerLabA"));
                spin(d, "pickerLabL")->setFocus();
            } else {
                QCOMPARE(d->focusWidget(), hex);
                QCOMPARE(hex->selectedText().size(), 6);
            }
            auto* pick = d->findChild<QWidget*>(QStringLiteral("canvasPick"));
            QVERIFY(pick);
            QTRY_VERIFY(pick->isVisible());
            const auto click = [&](Qt::MouseButton button) {
                const QPoint global = canvas->mapToGlobal(canvas->fromDoc({20.5, 20.5}).toPoint());
                QTest::mouseClick(pick, button, {}, pick->mapFromGlobal(global));
            };
            const QColor before = d->color();
            w.lastContextLabels_.clear();
            w.contextChoice_ = QStringLiteral("Copier le code hexadécimal de la couleur");
            QApplication::clipboard()->clear();
            click(Qt::RightButton);
            QCOMPARE(d->color(), before);
            QVERIFY(d->isVisible());
            QCOMPARE(w.lastContextLabels_.size(), 10);
            QCOMPARE(QApplication::clipboard()->text(), s->pickColor({20, 20}, 1)->name().mid(1));
            w.contextChoice_ = QStringLiteral("Moyenne 5 × 5");
            click(Qt::RightButton);
            QCOMPARE(w.tools().eyedropperSize, 5);
            click(Qt::LeftButton);
            QVERIFY(d->color() != before);
            QCOMPARE(d->pickedLab().has_value(), lab);
            if (lab) {
                for (size_t k = 0; k < 3; ++k) QVERIFY(std::abs((*d->pickedLab())[k] - (*stored)[k]) < 0.01);
                QCOMPARE(spin(d, "pickerLabL")->value(), qRound((*stored)[0])); // même le champ qui a le clavier
            }
        }));
        if (!lab) return;
        QVERIFY(open([&](ColorPickerDialog* d) {
            QVERIFY(d->pickedLab());
            for (size_t k = 0; k < 3; ++k) QVERIFY(std::abs((*d->pickedLab())[k] - (*stored)[k]) < 0.01);
        }));
    }

    // La Pipette a son menu contextuel (PhotoCraft #11747)
    void eyedropperMenu()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(40, 40, true);
        canvas->session()->fill({255, 128, 0, 255}, {}, QStringLiteral("Remplir"));
        w.setTool(Tool::Eyedropper);
        w.contextChoice_ = QStringLiteral("Copier la couleur en HTML");
        emit canvas->contextMenuRequested({5, 5}, {});
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("color=\"#ff8000\""));
    }

    // Raccourcis clavier › Outils : l'ordre de la barre d'outils, avec les icônes, puis les autres touches (PhotoCraft #25168)
    void shortcutToolsOrder()
    {
        MainWindow w;
        bool ran = false;
        QTimer::singleShot(100, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            ran = true;
            const auto done = qScopeGuard([dlg] { dlg->reject(); });
            auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("shortcutsTree"));
            QVERIFY(tree);
            dlg->findChild<QComboBox*>(QStringLiteral("shortcutsKind"))->setCurrentIndex(2);
            const auto rows = [&] {
                QList<QTreeWidgetItem*> out;
                for (int i = 0; i < tree->topLevelItemCount(); ++i)
                    if (!tree->topLevelItem(i)->isHidden()) out << tree->topLevelItem(i);
                return out;
            };
            QStringList tools;
            for (const auto& group : toolGroups())
                for (const Tool t : group) tools << toolName(t);
            const auto shown = rows();
            QVERIFY(shown.size() > tools.size());
            for (qsizetype i = 0; i < shown.size(); ++i) {
                if (i < tools.size()) QCOMPARE(shown[i]->text(0), tools[i]);
                QCOMPARE(shown[i]->icon(0).isNull(), i >= tools.size());
            }
            dlg->findChild<QLineEdit*>(QStringLiteral("shortcutsSearch"))->setText(shown.back()->text(0));
            QVERIFY(rows().contains(shown.back()));
        });
        w.command(QStringLiteral("edit.keyboardShortcuts"))->trigger();
        QVERIFY(ran);
    }

    // Formes récentes : la dernière d'abord, par forme et par outil, avec sa taille ; un clic y revient (PhotoCraft #11884, #25077)
    void recentBrushes()
    {
        MainWindow w;
        w.resize(1300, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(100, 100, true);
        auto* bar = w.findChild<OptionsBar*>();
        ToolState& t = w.tools();
        const BrushLibrary& lib = BrushLibrary::instance();
        w.setTool(Tool::Brush);
        t.brushPresets.clear();
        t.recentBrushes.clear();
        openMenu(w);
        QVERIFY(recentTiles(w).isEmpty()); // rien n'a encore servi
        brushButton(w)->menu()->close();
        emit bar->brushPresetChosen(0);
        emit bar->brushPresetChosen(1);
        t.brush.size = 77;
        w.setTool(Tool::Eraser);
        emit bar->brushPresetChosen(1);
        w.setTool(Tool::Brush);
        openMenu(w);
        auto tiles = recentTiles(w);
        QCOMPARE(tiles.size(), 3); // la même forme avec un autre outil compte à part
        QCOMPARE(tiles[0]->toolTip(), QStringLiteral("%1 (%2)").arg(QString::fromStdString(lib.at(1)->name), toolName(Tool::Brush)));
        QCOMPARE(tiles[0]->text(), QStringLiteral("77"));
        QCOMPARE(tiles[1]->toolTip(), QStringLiteral("%1 (%2)").arg(QString::fromStdString(lib.at(1)->name), toolName(Tool::Eraser)));
        // Le pointeur sur la rangée en fige l'ordre
        QWidget* row = tiles[0]->parentWidget();
        QEnterEvent enter({5, 5}, {5, 5}, row->mapToGlobal(QPointF(5, 5)));
        QApplication::sendEvent(row, &enter);
        tiles[2]->click();
        QCOMPARE(t.brushPreset(), lib.at(0)->name);
        QCOMPARE(recentTiles(w)[2]->toolTip(), tiles[2]->toolTip());
        QVERIFY(brushButton(w)->menu()->isVisible());
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(row, &leave);
        QVERIFY(recentTiles(w)[0]->toolTip().startsWith(QString::fromStdString(lib.at(0)->name)));
        // Échap garde la forme récente choisie
        QTest::keyClick(brushButton(w)->menu(), Qt::Key_Escape);
        QCOMPARE(t.brushPreset(), lib.at(0)->name);
        openMenu(w);
        tiles = recentTiles(w);
        QCOMPARE(tiles[1]->text(), QStringLiteral("77"));
        tiles[1]->click();
        QCOMPARE(t.brush.size, 77.f);
        // Celle de la Gomme : l'outil change, le sélecteur reste ouvert
        tiles = recentTiles(w);
        const auto eraser = std::ranges::find_if(tiles, [](QToolButton* b) { return b->toolTip().contains(toolName(Tool::Eraser)); });
        QVERIFY(eraser != tiles.end());
        (*eraser)->click();
        QCOMPARE(t.tool, Tool::Eraser);
        QTRY_VERIFY(brushButton(w)->menu()->isVisible());
        // Les deux cases de l'engrenage, gardées d'une ouverture à l'autre
        auto* gear = brushButton(w)->menu()->findChild<QToolButton*>(QStringLiteral("brushPresetGear"));
        QMetaObject::invokeMethod(gear->menu(), "aboutToShow");
        gear->menu()->findChild<QAction*>(QStringLiteral("brushesShowRecents"))->trigger();
        gear->menu()->findChild<QAction*>(QStringLiteral("brushesShowSearch"))->trigger();
        QVERIFY(brushButton(w)->menu()->isVisible());
        QVERIFY(recentTiles(w).isEmpty());
        brushButton(w)->menu()->close();
        w.setTool(Tool::Brush);
        openMenu(w);
        QVERIFY(recentTiles(w).isEmpty());
        QVERIFY(!brushButton(w)->menu()->findChild<QLineEdit*>(QStringLiteral("brushPresetSearch"))->isVisible());
        brushButton(w)->menu()->close();
    }

    // Sept formes au plus ; une forme renommée ou supprimée est suivie (PhotoCraft #25077)
    void recentBrushesFollowLibrary()
    {
        MainWindow w;
        auto* bar = w.findChild<OptionsBar*>();
        BrushLibrary& lib = BrushLibrary::instance();
        const auto restore = qScopeGuard([&] { lib.reset(); });
        w.setTool(Tool::Brush);
        for (int i = 0; i < 9; ++i) emit bar->brushPresetChosen(i);
        ToolState& t = w.tools();
        QCOMPARE(t.recentBrushes.size(), size_t(7));
        QCOMPARE(t.recentBrushes[0].name, lib.at(8)->name);
        const std::string second = t.recentBrushes[1].name;
        lib.remove({8});
        QCOMPARE(t.recentBrushes[0].name, second);
        QCOMPARE(t.recentBrushes.size(), size_t(6));
        lib.rename(7, QStringLiteral("Autre nom"));
        QCOMPARE(t.recentBrushes[0].name, std::string("Autre nom"));
    }

    // Une valeur tapée hors de la plage prend la plus proche, et une alerte le dit (PhotoCraft #16809, #11938, #11965, #12607,
    // #11930, #11909, #12019, #12533, #12650, #12669)
    void paintingFieldsAlert()
    {
        MainWindow w;
        w.resize(1800, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(100, 100, true);
        const auto message = [](int low, int high) {
            return QStringLiteral("Un entier compris entre %1 et %2 est requis. La valeur la plus proche a été insérée.").arg(low).arg(high);
        };
        auto* stack = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>();
        const std::pair<Tool, int> pages[] = {{Tool::Brush, 3}, {Tool::Pencil, 2}, {Tool::Eraser, 3}, {Tool::CloneStamp, 2}, {Tool::ColorReplacement, 1}, {Tool::BackgroundEraser, 1},
                                              {Tool::MagicEraser, 1}, {Tool::PaintBucket, 1}, {Tool::Blur, 1}, {Tool::Smudge, 1}, {Tool::Dodge, 1}, {Tool::Sponge, 1},
                                              {Tool::MixerBrush, 5}};
        for (const auto& [tool, count] : pages) {
            w.setTool(tool);
            int found = 0;
            for (auto* box : stack->currentWidget()->findChildren<QSpinBox*>()) {
                if (!box->isVisible() || !box->isEnabled() || box->suffix() != QStringLiteral(" %") || box->maximum() != 100) continue;
                ++found;
                QCOMPARE(typeIn(box, QStringLiteral("250")), message(box->minimum(), 100));
                QCOMPARE(box->value(), 100);
                QCOMPARE(typeIn(box, QStringLiteral("40")), QString());
                QCOMPARE(box->value(), 40);
            }
            QVERIFY2(found >= count, qPrintable(QStringLiteral("%1 : %2").arg(toolName(tool)).arg(found)));
        }
        for (const Tool tool : {Tool::MagicEraser, Tool::PaintBucket}) {
            w.setTool(tool);
            QSpinBox* tolerance = nullptr;
            for (auto* box : stack->currentWidget()->findChildren<QSpinBox*>())
                if (box->maximum() == 255) tolerance = box;
            QVERIFY(tolerance);
            QCOMPARE(typeIn(tolerance, QStringLiteral("300")), message(0, 255));
            QCOMPARE(tolerance->value(), 255);
            const QString half = QStringLiteral("12") + tolerance->locale().decimalPoint() + QStringLiteral("6");
            QCOMPARE(typeIn(tolerance, half), tool == Tool::PaintBucket ? message(0, 255) : QString());
            QCOMPARE(tolerance->value(), 13);
        }
    }

    // La flèche d'un champ de pourcentage ouvre un curseur : Échap rend la valeur d'avant, Entrée garde (PhotoCraft #16810,
    // #12669, #17741, #18643)
    void percentSliderArrow()
    {
        MainWindow w;
        w.resize(1800, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(100, 100, true);
        auto* stack = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>();
        const std::pair<Tool, int> pages[] = {{Tool::Brush, 3}, {Tool::Pencil, 2}, {Tool::Eraser, 3}, {Tool::MixerBrush, 5}, {Tool::PaintBucket, 1}, {Tool::Dodge, 1}, {Tool::Sponge, 1}};
        for (const auto& [tool, count] : pages) {
            w.setTool(tool);
            int found = 0;
            for (auto* box : stack->currentWidget()->findChildren<QSpinBox*>()) {
                auto* arrow = box->findChild<QAction*>(QStringLiteral("sliderArrow"));
                if (!arrow || !box->isVisible()) continue;
                ++found;
                // Le plus long nombre tient à côté de la flèche
                box->setValue(100);
                auto* line = box->findChild<QLineEdit*>();
                QVERIFY2(line->fontMetrics().horizontalAdvance(QStringLiteral("100 %")) <= line->width() - 22, qPrintable(QStringLiteral("%1 %2").arg(toolName(tool)).arg(line->width())));
                box->setValue(30);
                const auto open = [&] {
                    arrow->trigger();
                    return QApplication::activePopupWidget() ? QApplication::activePopupWidget()->findChild<QSlider*>(QStringLiteral("popupSlider")) : nullptr;
                };
                QPointer<QSlider> slider = open();
                QVERIFY(slider);
                slider->setValue(70);
                QCOMPARE(box->value(), 70);
                QTest::keyClick(slider, Qt::Key_Escape);
                QCOMPARE(box->value(), 30);
                QTRY_VERIFY(!slider);
                slider = open();
                QVERIFY(slider);
                slider->setValue(60);
                QTest::keyClick(slider, Qt::Key_Return);
                QCOMPARE(box->value(), 60);
                QTRY_VERIFY(!slider);
            }
            QVERIFY2(found >= count, qPrintable(QStringLiteral("%1 : %2").arg(toolName(tool)).arg(found)));
        }
    }

    // Réinitialiser un espace intégré remet la barre d'outils sur une colonne (PhotoCraft #13045)
    void resetWorkspaceColumns()
    {
        MainWindow w;
        w.selectWorkspace(QStringLiteral("essentials"));
        auto* columns = w.findChild<QToolButton*>(QStringLiteral("toolbarColumns"));
        const auto now = [] { return QSettings().value(QStringLiteral("toolbar/columns"), 1).toInt(); };
        if (now() == 1) columns->click();
        QCOMPARE(now(), 2);
        w.resetWorkspace();
        QCOMPARE(now(), 1);
    }

    // Double-clic sur l'outil Rotation de l'affichage : la vue redevient droite (PhotoCraft #18744)
    void doubleClickRotateView()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(100, 100, true);
        canvas->setViewAngle(30);
        emit w.findChild<ToolBox*>()->toolDoubleClicked(Tool::RotateView);
        QCOMPARE(canvas->viewAngle(), 0.);
    }

    // Le motif choisi l'est encore au démarrage suivant (PhotoCraft #17753)
    void chosenPatternIsKept()
    {
        const auto& items = PatternLibrary::instance().groups().front().items;
        QVERIFY(items.size() > 2);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("outils.ini"));
        ToolState t;
        t.pattern = items[2];
        {
            QSettings s(path, QSettings::IniFormat);
            saveToolSettings(s, t);
        }
        ToolState back;
        QSettings s(path, QSettings::IniFormat);
        loadToolSettings(s, back);
        QCOMPARE(back.pattern.id, items[2].id);
        s.setValue(QStringLiteral("tools/pattern"), QStringLiteral("disparu"));
        ToolState other;
        loadToolSettings(s, other);
        QCOMPARE(other.pattern.id, ToolState().pattern.id);
    }
};

static const UiTestsIn<UiTest404Peinture> registered;
#include "test_404_peinture.moc"

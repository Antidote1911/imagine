#include "common.h"

#include "toolsettings.h"

class UiTest405Peinture : public UiTests {
    Q_OBJECT

    static CanvasWidget* open(MainWindow& w)
    {
        w.resize(1400, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        return QTest::qWaitFor([&] { return canvas->width() > 300; }) ? canvas : nullptr;
    }
    static void rightClick(CanvasWidget* canvas, Qt::KeyboardModifiers mods)
    {
        const QPoint at = canvas->fromDoc({200, 150}).toPoint();
        QContextMenuEvent e(QContextMenuEvent::Mouse, at, canvas->mapToGlobal(at), mods);
        QApplication::sendEvent(canvas, &e);
    }
    static QStringList rows(const QMenu* menu)
    {
        QStringList out;
        for (const QAction* a : menu->actions())
            if (!a->isSeparator()) out << a->text();
        return out;
    }
    static QMenu* modeMenu()
    {
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        return menu && menu->objectName() == QStringLiteral("paintModeMenu") ? menu : nullptr;
    }
    static QAction* row(QMenu* menu, const QString& text)
    {
        for (QAction* a : menu->actions())
            if (a->text() == text) return a;
        return nullptr;
    }
    static void close(QMenu* menu)
    {
        QPointer<QMenu> p(menu);
        menu->close();
        QTRY_VERIFY(!p);
    }
    static void drag(CanvasWidget* canvas, QPointF by)
    {
        const QPointF c = canvas->fromDoc({200, 150});
        const auto send = [&](QEvent::Type type, QPointF at) {
            QMouseEvent e(type, at, canvas->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::RightButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::RightButton, Qt::AltModifier);
            QApplication::sendEvent(canvas, &e);
        };
        send(QEvent::MouseButtonPress, c);
        send(QEvent::MouseMove, c + by);
        shown_ = canvas->resizeText();
        picture_ = canvas->grab().toImage();
        send(QEvent::MouseButtonRelease, c + by);
    }
    static inline QString shown_;
    static inline QImage picture_;

private slots:
    // Gomme en Carré : le clic droit montre ses trois modes ; ses autres modes gardent le sélecteur de formes (PhotoCraft #11937)
    void blockEraserMenu()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        w.setTool(Tool::Eraser);
        auto* bar = w.findChild<OptionsBar*>();
        w.tools().eraserMode = EraserMode::Block;
        bar->refresh();
        const int step = canvas->session()->history().index();
        rightClick(canvas, {});
        QMenu* menu = modeMenu();
        QVERIFY(menu);
        QCOMPARE(rows(menu), (QStringList{QStringLiteral("Pinceau"), QStringLiteral("Crayon"), QStringLiteral("Carré")}));
        QVERIFY(row(menu, QStringLiteral("Carré"))->isChecked());
        row(menu, QStringLiteral("Crayon"))->trigger();
        QCOMPARE(w.tools().eraserMode, EraserMode::Pencil);
        QCOMPARE(canvas->session()->history().index(), step);
        close(menu);
        rightClick(canvas, {});
        QVERIFY(QApplication::activePopupWidget() && !modeMenu());
        QApplication::activePopupWidget()->close();
    }

    // Maj + clic droit : « Modifier la forme… », puis le réglage de l'outil (PhotoCraft 28185d6dc3)
    void shiftRightClickModes()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        canvas->session()->addLayer();
        const QString edit = QStringLiteral("Modifier la forme…");
        const auto listed = [&](Tool t) {
            w.setTool(t);
            rightClick(canvas, Qt::ShiftModifier);
            QMenu* menu = modeMenu();
            const QStringList out = menu ? rows(menu) : QStringList();
            if (menu) close(menu);
            return out;
        };
        const QStringList brush = listed(Tool::Brush);
        QCOMPARE(brush.mid(0, 5), (QStringList{edit, QStringLiteral("Normal"), QStringLiteral("Fondu"), QStringLiteral("Derrière"), QStringLiteral("Effacer")}));
        QVERIFY(brush.contains(QStringLiteral("Luminosité")));
        const QStringList clone = listed(Tool::CloneStamp);
        QVERIFY(clone.contains(QStringLiteral("Derrière")) && !clone.contains(QStringLiteral("Effacer")));
        QCOMPARE(listed(Tool::Blur), QStringList{edit});
        QCOMPARE(listed(Tool::MixerBrush), QStringList{edit});
        QCOMPARE(listed(Tool::Dodge).size(), 4);
        QCOMPARE(listed(Tool::Sponge).size(), 3);
        QCOMPARE(listed(Tool::Eraser).size(), 3);
        QVERIFY(listed(Tool::PaintBucket).value(0) != edit && listed(Tool::PaintBucket).contains(QStringLiteral("Produit")));
        QVERIFY(listed(Tool::Healing).value(0) != edit);
        w.setTool(Tool::RectMarquee);
        QVERIFY(!w.findChild<OptionsBar*>()->popupPaintModes({}));
        // Choisir un mode règle l'outil ; « Modifier la forme… » ouvre le sélecteur
        w.setTool(Tool::Brush);
        rightClick(canvas, Qt::ShiftModifier);
        QMenu* menu = modeMenu();
        QVERIFY(menu && row(menu, QStringLiteral("Normal"))->isChecked());
        row(menu, QStringLiteral("Produit"))->trigger();
        QCOMPARE(w.tools().brush.mode, img::BlendMode::Multiply);
        close(menu);
        rightClick(canvas, Qt::ShiftModifier);
        menu = modeMenu();
        QVERIFY(menu && row(menu, QStringLiteral("Produit"))->isChecked());
        QTest::mouseClick(menu, Qt::LeftButton, {}, menu->actionGeometry(row(menu, edit)).center());
        QTRY_VERIFY(QApplication::activePopupWidget() && !modeMenu());
        QApplication::activePopupWidget()->close();
    }

    // Forme d'historique en Couleurs indexées et en Bitmap : modes grisés, choix gardé, trait refusé (PhotoCraft #12849)
    void historyBrushFlatModes()
    {
        for (const bool bitmap : {false, true}) {
            MainWindow w;
            CanvasWidget* canvas = open(w);
            QVERIFY(canvas);
            Session* s = canvas->session();
            img::Document& d = s->doc();
            d.activeLayer()->pixels.fillRect(d.bounds(), {255, 255, 255, 255});
            if (bitmap) {
                QVERIFY(img::convertMode(d, img::ColorMode::Grayscale, false, "Fond"));
                img::convertToBitmap(d, img::BitmapScreen{}, "Fond");
            } else {
                QVERIFY(img::convertToIndexed(d, img::IndexedOptions{}, "Index", "Fond"));
            }
            s->commit(QStringLiteral("Mode"));
            QVERIFY(s->setHistorySource(s->history().index()));
            emit s->layersChanged();
            w.setTool(Tool::HistoryBrush);
            const auto enabled = [&](const QString& name) {
                rightClick(canvas, Qt::ShiftModifier);
                QMenu* menu = modeMenu();
                QAction* a = menu ? row(menu, name) : nullptr;
                const bool on = a && a->isEnabled();
                if (menu) close(menu);
                return on;
            };
            QVERIFY(!enabled(QStringLiteral("Produit")) && !enabled(QStringLiteral("Derrière")));
            QVERIFY(enabled(QStringLiteral("Seuil")) && enabled(QStringLiteral("Fondu")));
            QCOMPARE(enabled(QStringLiteral("Obscurcir")), bitmap);
            const auto refusal = [&] {
                QSignalSpy refused(canvas, &CanvasWidget::refused);
                const QPoint at = canvas->fromDoc({200, 150}).toPoint();
                QTest::mouseClick(canvas, Qt::LeftButton, {}, at);
                for (QWidget* top : QApplication::topLevelWidgets())
                    if (auto* box = qobject_cast<QMessageBox*>(top)) box->close();
                QTest::qWait(QApplication::doubleClickInterval() + 20);
                return refused.isEmpty() ? QString() : refused.front().front().toString();
            };
            const int step = s->history().index();
            w.tools().historyBrush.mode = img::BlendMode::Multiply;
            w.findChild<OptionsBar*>()->refresh();
            QVERIFY(refusal().contains(QStringLiteral("mode de fusion")));
            QCOMPARE(w.tools().historyBrush.mode, img::BlendMode::Multiply);
            QCOMPARE(s->history().index(), step);
            w.tools().historyBrush.mode = img::BlendMode::Normal;
            QCOMPARE(refusal(), QString());
            s->setUnsaved(false);
            s->markSaved(QStringLiteral("/tmp/historique.imagine"));
        }
    }

    // Alt + clic droit glissé verticalement : dureté, opacité ou rien, selon Préférences › Outils (PhotoCraft #17760, #25341) ;
    // le diamètre garde sa fraction (PhotoCraft #16793)
    void brushDragPreferences()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        w.setTool(Tool::Brush);
        ToolState& t = w.tools();
        const auto reset = [&](img::BrushSettings& b) {
            b.size = 200;
            b.hardness = 0;
            b.opacity = 0.5f;
        };
        const auto red = [&] { // près du bord du disque
            const double r = 0.9 * t.activeBrush().size / 2 * canvas->zoom();
            const QColor c = picture_.pixelColor((canvas->fromDoc({200, 150}) + QPointF(r, 0)).toPoint() * picture_.devicePixelRatio());
            return c.red() - c.green();
        };
        QVERIFY(t.hudVariesHardness && !t.hudKeepsOpacity);
        reset(t.brush);
        drag(canvas, {0, 40});
        QCOMPARE(t.brush.hardness, 0.1f);
        QCOMPARE(t.brush.opacity, 0.5f);
        QVERIFY(shown_.contains(QStringLiteral("Dureté")) && shown_.contains(QStringLiteral("Opacité : 50 %")));
        const int soft = red();
        t.hudVariesHardness = false;
        reset(t.brush);
        drag(canvas, {0, 40});
        QCOMPARE(t.brush.hardness, 0.f);
        QCOMPARE(t.brush.opacity, 0.6f);
        QVERIFY(!shown_.contains(QStringLiteral("Dureté")) && shown_.contains(QStringLiteral("Opacité : 60 %")));
        QVERIFY2(red() > soft + 40, qPrintable(QStringLiteral("%1 %2").arg(red()).arg(soft))); // plein jusqu'au bord
        t.hudKeepsOpacity = true;
        reset(t.brush);
        drag(canvas, {0, 40});
        QVERIFY(t.brush.hardness == 0.f && t.brush.opacity == 0.5f);
        // Remplacement de couleur : la tolérance
        w.setTool(Tool::ColorReplacement);
        reset(t.activeBrush());
        t.retouchSettings(Tool::ColorReplacement).retouch.tolerance = 0.3f;
        drag(canvas, {0, 40});
        QCOMPARE(t.retouchSettings(Tool::ColorReplacement).retouch.tolerance, 0.4f);
        QCOMPARE(t.activeBrush().opacity, 0.5f);
        QVERIFY(shown_.contains(QStringLiteral("Opacité : 40 %")));
        // Un outil sans opacité ne change que de taille
        w.setTool(Tool::Blur);
        t.hudKeepsOpacity = false;
        reset(t.activeBrush());
        drag(canvas, {0, 40});
        QVERIFY(t.activeBrush().hardness == 0.f && t.activeBrush().opacity == 0.5f);
        // Fraction du diamètre
        w.setTool(Tool::Pencil);
        canvas->zoomTo(0.52, canvas->rect().center());
        t.pencil.size = 100;
        drag(canvas, {50, 0});
        QVERIFY2(std::abs(t.pencil.size - (100 + 100 / canvas->zoom())) < 0.01, qPrintable(QString::number(t.pencil.size)));
        // Les cases de la page Outils
        Preferences prefs;
        QTimer::singleShot(0, this, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            auto* vary = dlg->findChild<QCheckBox*>(QStringLiteral("hudVariesHardness"));
            auto* keep = dlg->findChild<QCheckBox*>(QStringLiteral("hudKeepsOpacity"));
            if (vary && vary->isChecked()) vary->setChecked(false);
            if (keep && !keep->isChecked()) keep->setChecked(true);
            dlg->accept();
        });
        QVERIFY(askPreferences(nullptr, prefs, int(preferencePageIds().indexOf(QStringLiteral("edit.preferences.tools")))));
        QVERIFY(!prefs.hudVariesHardness && prefs.hudKeepsOpacity);
    }

    // Un réglage de la barre d'options n'arrondit pas ceux qu'on n'a pas touchés (PhotoCraft #16806)
    void optionsKeepFractions()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        w.setTool(Tool::Brush);
        img::BrushSettings& b = w.tools().brush;
        b.size = 20.4f;
        b.hardness = 0.333f;
        b.opacity = 0.555f;
        b.flow = 0.37f;
        auto* bar = w.findChild<OptionsBar*>();
        bar->refresh();
        QSpinBox* flow = nullptr;
        for (auto* box : bar->findChild<QStackedWidget*>()->currentWidget()->findChildren<QSpinBox*>())
            if (box->value() == 37) flow = box;
        QVERIFY(flow);
        flow->setValue(42);
        QCOMPARE(b.flow, 0.42f);
        QCOMPARE(b.size, 20.4f);
        QCOMPARE(b.hardness, 0.333f);
        QCOMPARE(b.opacity, 0.555f);
    }

    // « … » : un clic prend le dernier outil supplémentaire et le montre ; le clic droit ouvre aussi la liste ; sans outil
    // supplémentaire, le clic ouvre Modifier la barre d'outils (PhotoCraft #14620)
    void extrasSlot()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto restore = qScopeGuard([&] { w.setToolbarLayout(ToolbarLayout::defaults()); });
        ToolBox* bar = w.toolBox();
        QToolButton* more = bar->extrasButton();
        bool dialog = false;
        QTimer::singleShot(0, &w, [&] {
            if (auto* d = qobject_cast<ToolbarDialog*>(QApplication::activeModalWidget())) dialog = true, d->reject();
        });
        more->click();
        QVERIFY(dialog);
        auto l = ToolbarLayout::defaults();
        for (auto& g : l.groups) std::erase_if(g, [](Tool t) { return t == Tool::Frame || t == Tool::Count; });
        std::erase_if(l.groups, [](const auto& g) { return g.empty(); });
        l.extras = {Tool::Frame, Tool::Count};
        w.setToolbarLayout(l);
        w.setTool(Tool::Brush);
        bool front = true;
        QVERIFY(bar->buttonOf(Tool::Brush, front)->isChecked() && !more->isCheckable());
        more->click();
        QCOMPARE(w.tools().tool, Tool::Frame);
        QVERIFY(more->isChecked() && !bar->buttonOf(Tool::Brush, front)->isChecked());
        QVERIFY(bar->buttonOf(Tool::Frame, front) == more && front);
        QVERIFY(more->toolTip().contains(toolName(Tool::Frame)));
        more->click(); // il reste enfoncé
        QVERIFY(more->isChecked());
        w.setTool(Tool::Count);
        w.setTool(Tool::Brush);
        QVERIFY(!more->isChecked() && bar->buttonOf(Tool::Brush, front)->isChecked());
        more->click();
        QCOMPARE(w.tools().tool, Tool::Count); // le dernier employé
        w.setTool(Tool::Brush);
        bool listed = false;
        QTimer::singleShot(0, bar, [&] {
            QWidget* list = QApplication::activePopupWidget();
            listed = list == more->menu();
            if (list) list->close();
        });
        emit more->customContextMenuRequested({});
        QVERIFY(listed);
        QCOMPARE(w.tools().tool, Tool::Count);
    }

    // Alt + clic sur une case : l'outil suivant du groupe, en boucle ; deux clics rapides en passent deux (PhotoCraft #10301)
    void altClickCyclesTheSlot()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        ToolBox* bar = w.toolBox();
        w.setTool(Tool::Lasso);
        bool front = false;
        QToolButton* slot = bar->buttonOf(Tool::Lasso, front);
        QTest::mouseClick(slot, Qt::LeftButton);
        QCOMPARE(w.tools().tool, Tool::Lasso);
        const Tool order[] = {Tool::PolygonLasso, Tool::MagneticLasso, Tool::SelectionBrush, Tool::Lasso};
        for (Tool t : order) {
            QTest::mouseClick(slot, Qt::LeftButton, Qt::AltModifier);
            QCOMPARE(w.tools().tool, t);
        }
        // Main puis Rotation de l'affichage, sans le double-clic de la Main
        QToolButton* hand = bar->buttonOf(Tool::Hand, front);
        QSignalSpy twice(bar, &ToolBox::toolDoubleClicked);
        w.setTool(Tool::Hand);
        QTest::mouseClick(hand, Qt::LeftButton, Qt::AltModifier);
        const Tool after = w.tools().tool;
        QVERIFY(after != Tool::Hand);
        QTest::mouseDClick(hand, Qt::LeftButton, Qt::AltModifier);
        QCOMPARE(twice.count(), 0);
    }

    // Chaque case de la barre retrouve son dernier outil au lancement suivant (PhotoCraft #3569)
    void slotsKeepTheirTool()
    {
        const auto off = qScopeGuard([] {
            MainWindow::keepToolSettings = false;
            QSettings().remove(QStringLiteral("tools"));
        });
        QSettings().remove(QStringLiteral("tools"));
        MainWindow::keepToolSettings = true;
        {
            MainWindow w;
            w.show();
            for (Tool t : {Tool::Pencil, Tool::PolygonLasso, Tool::Sharpen, Tool::Move}) w.setTool(t);
            w.close();
        }
        MainWindow w;
        QCOMPARE(w.tools().tool, Tool::Move);
        for (Tool t : {Tool::Pencil, Tool::PolygonLasso, Tool::Sharpen}) {
            bool front = false;
            QVERIFY(w.toolBox()->buttonOf(t, front) && front);
        }
        w.toolBox()->selectByKey('B', false);
        QCOMPARE(w.tools().tool, Tool::Pencil);
    }

    // Affichage › Afficher : une ligne sans rien à montrer est grisée et garde sa case (PhotoCraft #18528)
    void showRowsNeedSomething()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        Session* s = canvas->session();
        const auto on = [&](const char* id) { return w.command(QLatin1String("view.show.") + QLatin1String(id))->isEnabled(); };
        for (const char* id : {"selectionEdges", "guides", "canvasGuides", "artboardGuides", "count", "notes"}) QVERIFY2(!on(id), id);
        QVERIFY(on("grid") && on("layerEdges") && on("slices") && on("smartGuides"));
        QVERIFY(w.command(QStringLiteral("view.show.notes"))->isChecked());
        s->selectAll();
        QVERIFY(on("selectionEdges"));
        s->deselect();
        QVERIFY(!on("selectionEdges"));
        s->addGuide({.vertical = true, .position = 40}, QStringLiteral("Repère"));
        QVERIFY(on("guides") && on("canvasGuides") && !on("artboardGuides"));
        s->addCount({20, 20});
        QVERIFY(on("count"));
        s->undo();
        QVERIFY(!on("count") && on("guides"));
        s->undo();
        QVERIFY(!on("guides"));
    }

    // Fenêtre › Réorganiser : une icône de disposition sur les dix premières lignes (PhotoCraft #16889)
    void arrangeIcons()
    {
        MainWindow w;
        for (const char* id : {"tileAllVertically", "tileAllHorizontally", "twoUpHorizontal", "twoUpVertical", "threeUpHorizontal", "threeUpVertical",
                               "threeUpStacked", "fourUp", "sixUp", "consolidateAllToTabs"}) {
            const QIcon icon = w.command(QLatin1String("window.arrange.") + QLatin1String(id))->icon();
            QVERIFY2(!icon.isNull() && !icon.pixmap(16, 16).toImage().isNull(), id);
        }
        QVERIFY(w.command(QStringLiteral("window.arrange.cascade"))->icon().isNull());
    }

    // La Pièce remplie d'un motif porte le nom de l'autre pièce dans l'historique (PhotoCraft #12117)
    void patternPatchStep()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        Session* s = canvas->session();
        s->doc().activeLayer()->pixels.fillRect(s->doc().bounds(), {200, 40, 40, 255});
        s->combineSelection(img::Mask::rect(400, 300, {100, 100, 40, 40}), img::Mask::Op::Replace, QStringLiteral("Sélection"));
        QVERIFY(s->patchWithPattern(w.tools().pattern));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Sélection de la pièce"));
    }
};

static const UiTestsIn<UiTest405Peinture> registered;
#include "test_405_peinture.moc"

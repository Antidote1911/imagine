#include "common.h"

// PhotoCraft du 29 au 30 décembre 2026 : boîtes de filtre
class UiTest481Peinture : public UiTests {
    Q_OBJECT

    static bool dialog(MainWindow& w, const char* command, const std::function<void(QDialog*)>& act)
    {
        bool seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->accept(); });
            seen = true;
            act(dlg);
        });
        w.command(QLatin1String(command))->trigger();
        return seen;
    }

private slots:
    // Flou de surface : l'alerte du Seuil donne ses limites sans unité, celle du Rayon avec la sienne (PhotoCraft #32142)
    void surfaceBlurLimits481()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(40, 30, true);
        QStringList messages;
        std::vector<double> held;
        QVERIFY(dialog(w, "filter.blur.surfaceBlur", [&](QDialog* d) {
            const auto close = qScopeGuard([d] { d->reject(); });
            const auto fields = d->findChildren<QDoubleSpinBox*>();
            QVERIFY(fields.size() >= 2);
            QVERIFY(fields[1]->suffix().contains(QStringLiteral("niveaux")));
            for (QDoubleSpinBox* f : {fields[1], fields[0]}) {
                d->activateWindow();
                f->setFocus();
                QTRY_VERIFY(f->hasFocus());
                f->selectAll();
                QTest::keyClicks(f, QStringLiteral("300"));
                QTest::keyClick(f, Qt::Key_Tab);
                QPointer<QMessageBox> box;
                QTRY_VERIFY((box = d->findChild<QMessageBox*>(QStringLiteral("rangeAlert"))));
                messages << box->text();
                held.push_back(f->value());
                box->close();
                QTRY_VERIFY(!box);
            }
        }));
        QCOMPARE(int(messages.size()), 2);
        QCOMPARE(held[0], 255.0);
        QVERIFY2(messages[0].contains(QStringLiteral("entre 2 et 255 ")) && !messages[0].contains(QStringLiteral("niveaux")), qPrintable(messages[0]));
        QVERIFY2(messages[1].contains(QStringLiteral("pixels")), qPrintable(messages[1]));
    }

    // Contraction : Alt et la première lettre de Quantité amènent au champ (PhotoCraft dac1866159)
    void pinchAmountKey481()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(40, 30, true);
        bool named = false;
        QVERIFY(dialog(w, "filter.distort.pinch", [&](QDialog* d) {
            for (const QLabel* l : d->findChildren<QLabel*>())
                named = named || (l->text().startsWith(QLatin1Char('&')) && l->buddy() && l->buddy()->property("rangeAlert").toString() == QStringLiteral("Contraction"));
            d->reject();
        }));
        QVERIFY(named);
    }

    // Maj + clic du Pinceau : l'arrière-plan devenu calque garde le départ de la ligne ; un calque neuf devenu arrière-plan
    // ne l'a pas, même s'il reprend un ancien identifiant (PhotoCraft 6c4bf633af, 87e6d5f7c9)
    void lineThroughBackground481()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::Brush);
        w.tools().foreground = Qt::black;
        w.tools().brush = {.size = 10, .hardness = 1};
        const auto click = [&](double x, double y, Qt::KeyboardModifiers mods) { QTest::mouseClick(canvas, Qt::LeftButton, mods, canvas->fromDoc({x, y}).toPoint()); };
        const auto red = [&](int x, int y) { return int(s->doc().activeLayer()->pixelAt(x, y).r); };
        QVERIFY(s->doc().activeLayer()->background);
        click(30.5, 20.5, {});
        s->layerFromBackground(QStringLiteral("Calque 0"), img::BlendMode::Normal, 100);
        QVERIFY(!s->doc().activeLayer()->background);
        click(90.5, 20.5, Qt::ShiftModifier);
        QCOMPARE(red(60, 20), 0);
        s->newLayer(QStringLiteral("Neuf"), 0, img::BlendMode::Normal, 100, false, std::nullopt);
        QVERIFY(s->backgroundFromLayer({255, 255, 255, 255}));
        QVERIFY(s->doc().activeLayer()->background);
        click(150.5, 60.5, Qt::ShiftModifier);
        QCOMPARE(red(150, 60), 0);
        QCOMPARE(red(120, 40), 255);
        s->setUnsaved(false);
    }

    // Pinceau de réglage sur un masque : la couleur d'un outil prédéfini passe avant son mode Ajouter ou Soustraire ; sans
    // couleur, le mode est rendu (PhotoCraft 39cd306cdb)
    void adjustmentBrushPresetColor481()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        w.setTool(Tool::AdjustmentBrush);
        QVERIFY(canvas->addAdjustmentBrushLayer(15));
        auto& t = w.tools();
        QCOMPARE(t.colorPair, ToolState::ColorPair::Mask);
        auto& lib = ToolPresetLibrary::instance();
        const QColor gray(128, 128, 128);
        const auto choose = [&](std::optional<QColor> color, bool subtract) {
            t.adjustmentBrush.subtract = subtract;
            lib.add(ToolPreset{QStringLiteral("Essai 481"), Tool::AdjustmentBrush, captureToolOptions(t, Tool::AdjustmentBrush), color});
            t.adjustmentBrush.subtract = false;
            const auto it = std::ranges::find(lib.presets(), QStringLiteral("Essai 481"), &ToolPreset::name);
            const int index = static_cast<int>(it - lib.presets().begin());
            w.chooseToolPreset(index);
            lib.remove(index);
        };
        choose(gray, true);
        QCOMPARE(t.foreground, gray);
        QVERIFY(t.adjustmentBrush.ownColor && !t.adjustmentBrush.subtract);
        choose(std::nullopt, true);
        QCOMPARE(t.foreground, QColor(Qt::black));
        QVERIFY(t.adjustmentBrush.subtract);
        choose(QColor(Qt::black), false);
        QVERIFY(t.adjustmentBrush.subtract);
        canvas->session()->setUnsaved(false);
    }

    // Paramètres de forme : une forme reprise pendant que la grille est cachée se montre ; un outil sans forme prédéfinie
    // garde le défilement (PhotoCraft 76b010be7a, 0c30a21af5)
    void tipGridKeepsHandScroll481()
    {
        BrushLibrary& lib = BrushLibrary::instance();
        const auto clean = qScopeGuard([&] {
            while (lib.count() && QString::fromStdString(lib.at(lib.count() - 1)->name).startsWith(QStringLiteral("Essai "))) lib.remove(lib.count() - 1);
        });
        for (int k = 0; k < 80; ++k) {
            img::BrushPreset p = *lib.at(0);
            p.name = "Essai " + std::to_string(k);
            p.brush.tip.reset();
            p.brush.size = float(300 + k);
            lib.add(p);
        }
        ToolState tools;
        tools.tool = Tool::Brush;
        BrushSettingsPanel panel(&tools);
        panel.resize(620, 500);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* grid = panel.findChild<QListWidget*>(QStringLiteral("brushTips"));
        QVERIFY(grid && grid->verticalScrollBar()->maximum() > 0);
        const auto pick = [&](int back) {
            tools.brush = lib.at(lib.count() - back)->brush;
            tools.brushPresets[tools.tool] = lib.at(lib.count() - back)->name;
            panel.refresh();
        };
        QScrollBar* bar = grid->verticalScrollBar();
        pick(1);
        QTRY_VERIFY(bar->value() > 0);
        bar->setValue(0);
        // Un outil sans forme prédéfinie, puis retour
        for (const Tool t : {Tool::Eraser, Tool::Pencil}) {
            tools.tool = t;
            tools.brushPresets.erase(t);
            panel.refresh();
            QCOMPARE(bar->value(), 0);
            tools.tool = Tool::Brush;
            panel.refresh();
            QCOMPARE(bar->value(), 0);
        }
        // Une autre forme puis la même, grille cachée
        panel.hide();
        pick(2);
        pick(1);
        panel.show();
        QTRY_VERIFY(bar->value() > 0);
    }
};

static const UiTestsIn<UiTest481Peinture> registered;
#include "test_481_peinture.moc"

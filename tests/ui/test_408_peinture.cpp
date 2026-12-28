#include "common.h"

#include "gradienteditor.h"
#include "layerstyledialog.h"
#include "savewebdialog.h"

class UiTest408Peinture : public UiTests {
    Q_OBJECT

    static CanvasWidget* open(MainWindow& w)
    {
        w.resize(1400, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        return QTest::qWaitFor([&] { return canvas->width() > 300; }) ? canvas : nullptr;
    }
    // Lance open, qui ouvre un sélecteur de couleurs, et y essaie color ; during est appelé avec la couleur montrée, puis
    // la boîte est validée ou annulée
    static bool pick(const std::function<void()>& open, const QColor& color, bool accept, const std::function<void()>& during = {})
    {
        bool seen = false;
        QTimer::singleShot(0, qApp, [&] {
            auto* dlg = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
            if (!dlg) {
                if (QWidget* other = QApplication::activeModalWidget()) other->close();
                return;
            }
            seen = true;
            dlg->setColor(color);
            if (during) during();
            accept ? dlg->accept() : dlg->reject();
        });
        open();
        return seen;
    }
    // Clic sur l'image : le texte du refus, vide sans alerte
    static QString refusal(CanvasWidget* canvas, QPoint to = {260, 150})
    {
        QSignalSpy refused(canvas, &CanvasWidget::refused);
        QTest::mousePress(canvas, Qt::LeftButton, {}, canvas->fromDoc({200, 150}).toPoint());
        if (refused.isEmpty()) QTest::mouseMove(canvas, canvas->fromDoc(to).toPoint());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->fromDoc(to).toPoint());
        for (QWidget* top : QApplication::topLevelWidgets())
            if (auto* box = qobject_cast<QMessageBox*>(top)) box->close();
        QTest::qWait(QApplication::doubleClickInterval() + 20);
        return refused.isEmpty() ? QString() : refused.front().front().toString();
    }

private slots:
    // Code hexadécimal collé, avec ou sans #, dans un champ déjà plein (PhotoCraft #5398)
    void hexCodeIsPasted()
    {
        ColorPickerDialog dlg(Qt::red, nullptr, QStringLiteral("Essai"));
        auto* hex = dlg.findChild<QLineEdit*>(QStringLiteral("pickerHex"));
        QVERIFY(hex);
        const auto paste = [&](const char* text, int at) {
            QApplication::clipboard()->setText(QLatin1String(text));
            hex->setCursorPosition(at);
            hex->paste();
            return hex->text().toUpper();
        };
        QCOMPARE(paste("#1a2b3c", 6), QStringLiteral("1A2B3C"));
        QCOMPARE(paste("445566", 6), QStringLiteral("445566"));
        QCOMPARE(paste("#778899", 0), QStringLiteral("778899"));
        QCOMPARE(paste(" #ABCDEF ", 3), QStringLiteral("ABCDEF"));
        hex->selectAll();
        QCOMPARE(paste("#010203", 6), QStringLiteral("010203"));
        // La frappe reste limitée à six chiffres ; un texte quelconque est refusé
        QTest::keyClicks(hex, QStringLiteral("7#g"));
        QCOMPARE(hex->text(), QStringLiteral("010203"));
        QCOMPARE(paste("bonjour", 6), QStringLiteral("010203"));
        emit hex->editingFinished();
        QCOMPARE(dlg.color().rgb(), QColor(1, 2, 3).rgb());
        QApplication::clipboard()->clear();
    }

    // La pastille d'une boîte montre la couleur du sélecteur ouvert ; Annuler rend celle d'avant (PhotoCraft #9886)
    void pickerShowsItsColourInTheDialog()
    {
        int calls = 0;
        ColorSwatch quiet(Qt::red, [&] { ++calls; }), live(Qt::red, [&] { ++calls; });
        live.setLive();
        QVERIFY(pick([&] { quiet.click(); }, Qt::blue, false, [&] {
            QCOMPARE(quiet.color(), QColor(Qt::blue));
            QCOMPARE(calls, 0);
        }));
        QCOMPARE(quiet.color(), QColor(Qt::red));
        QCOMPARE(calls, 0);
        QVERIFY(pick([&] { quiet.click(); }, Qt::blue, true));
        QCOMPARE(quiet.color().rgb(), QColor(Qt::blue).rgb());
        QCOMPARE(calls, 1);
        calls = 0;
        QVERIFY(pick([&] { live.click(); }, Qt::green, false, [&] {
            QCOMPARE(live.color().rgb(), QColor(Qt::green).rgb());
            QCOMPARE(calls, 1);
        }));
        QCOMPARE(live.color(), QColor(Qt::red));
        QCOMPARE(calls, 2);

        // Style de calque : le calque suit, puis retrouve sa couleur exacte
        LayerStyleDialog::State start, now;
        now = start;
        LayerStyleDialog dlg(nullptr, start, img::FxKind::Stroke, [&](const LayerStyleDialog::State& s) { now = s; });
        auto* button = dlg.findChild<QToolButton*>(QStringLiteral("strokeColor"));
        QVERIFY(button);
        const auto colour = [&] {
            for (const img::Effect& e : now.style.items)
                if (e.kind == img::FxKind::Stroke) return e.color;
            return std::array<float, 3>{-1, -1, -1};
        };
        QVERIFY(pick([&] { button->click(); }, QColor(10, 200, 30), true));
        const auto kept = colour();
        QVERIFY(std::abs(kept[1] - 200 / 255.f) < 1e-3f);
        QVERIFY(pick([&] { button->click(); }, Qt::blue, false, [&] { QCOMPARE(colour()[2], 1.f); }));
        QVERIFY(colour() == kept);
    }

    // Arrêt d'un dégradé : la barre suit le sélecteur ; annulé, l'arrêt garde sa source, ici la couleur de premier plan
    void pickerTriesAGradientStop()
    {
        img::GradientPreset g;
        g.colors = {{0, img::GradientPreset::Source::Foreground, {}}, {1, img::GradientPreset::Source::Background, {}}};
        g.opacity = {{0.f, 1.f}, {1.f, 1.f}};
        img::GradientPreset shown = g;
        bool ran = false;
        QTimer::singleShot(0, qApp, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { dlg->reject(); });
            auto* swatch = dynamic_cast<ColorSwatch*>(dlg->findChild<QPushButton*>(QStringLiteral("stopColor")));
            auto* bar = dlg->findChild<GradientBar*>();
            QVERIFY(swatch && bar && swatch->isEnabled());
            QVERIFY(pick([&] { swatch->click(); }, Qt::blue, false, [&] {
                QCOMPARE(bar->color().source, img::GradientPreset::Source::Rgb);
                QCOMPARE(shown.colors.front().rgb[2], 1.f);
            }));
            QCOMPARE(bar->color().source, img::GradientPreset::Source::Foreground);
            QVERIFY(pick([&] { swatch->click(); }, Qt::green, true));
            QCOMPARE(bar->color().source, img::GradientPreset::Source::Rgb);
            QCOMPARE(bar->color().rgb[1], 1.f);
            ran = true;
        });
        editGradient(nullptr, g, Qt::red, Qt::white, img::GradientMethod::Classic, [&](const img::GradientPreset& now) { shown = now; });
        QVERIFY(ran);
    }

    // Masque de recadrage : la couleur s'essaie dans l'image, « identique à la zone de travail » revient à l'annulation
    void pickerTriesTheCropShield()
    {
        MainWindow w;
        QVERIFY(open(w));
        w.setTool(Tool::Crop);
        w.tools().crop.shield = true;
        w.tools().crop.shieldColor = QColor();
        auto* gear = w.findChild<QToolButton*>(QStringLiteral("cropGear"));
        QVERIFY(gear && gear->menu());
        const auto choose = [&](bool accept) {
            emit gear->menu()->aboutToShow();
            QAction* own = nullptr;
            for (QAction* a : gear->menu()->actions())
                if (a->text() == QStringLiteral("Couleur personnalisée…")) own = a;
            return own && pick([own] { own->trigger(); }, Qt::blue, accept, [&] { QCOMPARE(w.tools().crop.shieldColor.rgb(), QColor(Qt::blue).rgb()); });
        };
        QVERIFY(choose(false));
        QVERIFY(!w.tools().crop.shieldColor.isValid());
        QVERIFY(choose(true));
        QCOMPARE(w.tools().crop.shieldColor.rgb(), QColor(Qt::blue).rgb());
        w.tools() = ToolState();
    }

    // Enregistrer pour le Web : le sélecteur d'Imagine, et non celui du système
    void webMatteUsesOurPicker()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        SaveForWebDialog d(&w, canvas->session());
        auto* matte = d.findChild<QToolButton*>(QStringLiteral("webMatte"));
        QVERIFY(matte);
        QVERIFY(pick([&] { matte->click(); }, QColor(0, 0, 255), true));
        QVERIFY(d.settings().matte && (*d.settings().matte)[2] == 255 && (*d.settings().matte)[0] == 0);
    }

    // Une image importée devient une pointe à son nom, choisie aussitôt (PhotoCraft #3279)
    void imageBecomesABrush()
    {
        BrushLibrary& lib = BrushLibrary::instance();
        const auto done = qScopeGuard([&] { lib.reset(); });
        MainWindow w;
        QVERIFY(open(w));
        w.setTool(Tool::Brush);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("Tampon.png"));
        QImage image(60, 50, QImage::Format_ARGB32);
        image.fill(Qt::white);
        for (int y = 10; y < 40; ++y)
            for (int x = 20; x < 32; ++x) image.setPixelColor(x, y, x < 26 ? QColor(Qt::black) : QColor(0, 0, 0, 128));
        QVERIFY(image.save(path));
        const int before = lib.count();
        QVERIFY(lib.importImage);
        QCOMPARE(lib.importImage(path), QString());
        QCOMPARE(lib.count(), before + 1);
        const img::BrushPreset preset = *lib.at(before);
        QCOMPARE(QString::fromStdString(preset.name), QStringLiteral("Tampon"));
        QVERIFY(preset.brush.tip);
        QCOMPARE(preset.brush.tip->width, 12);
        QCOMPARE(preset.brush.tip->height, 30);
        QCOMPARE(preset.brush.size, 30.f);
        QCOMPARE(preset.brush.spacing, .25f);
        QCOMPARE(QString::fromStdString(w.tools().brushPreset()), QStringLiteral("Tampon"));
        QCOMPARE(lib.importImage(path), QString()); // le nom est pris
        QCOMPARE(QString::fromStdString(lib.at(before + 1)->name), QStringLiteral("Tampon 2"));
        image.fill(Qt::white);
        QVERIFY(image.save(path));
        QVERIFY(lib.importImage(path).contains(QStringLiteral("aucune peinture")));
        QVERIFY(!lib.importImage(dir.filePath(QStringLiteral("absente.png"))).isEmpty());
        QCOMPARE(lib.count(), before + 2);
        w.tools() = ToolState();
    }

    // Les touches des formes sont des commandes que Raccourcis clavier change (PhotoCraft #626)
    void brushKeysCanBeChanged()
    {
        const auto clean = qScopeGuard([] {
            QSettings s;
            s.remove(QStringLiteral("shortcuts"));
            s.remove(QStringLiteral("alternateShortcuts"));
        });
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        w.setTool(Tool::Brush);
        w.activateWindow();
        canvas->setFocus();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        w.tools().activeBrush().size = 40;
        w.tools().activeBrush().hardness = .5f;
        QTest::keyClick(canvas, Qt::Key_BracketRight);
        QCOMPARE(w.tools().activeBrush().size, 45.f);
        QTest::keyClick(canvas, Qt::Key_BracketLeft);
        QCOMPARE(w.tools().activeBrush().size, 40.f);
        QTest::keyClick(canvas, Qt::Key_BraceRight);
        QCOMPARE(w.tools().activeBrush().hardness, .75f);
        QAction* larger = w.command(QStringLiteral("tools.increaseBrushSize"));
        QVERIFY(larger);
        bool seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { dlg->accept(); });
            auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("shortcutsTree"));
            dlg->findChild<QComboBox*>(QStringLiteral("shortcutsKind"))->setCurrentIndex(2); // Outils
            QTreeWidgetItem* row = nullptr;
            for (int k = 0; k < tree->topLevelItemCount(); ++k)
                if (tree->topLevelItem(k)->text(0) == QStringLiteral("Augmenter la taille de la forme")) row = tree->topLevelItem(k);
            QVERIFY(row && !row->isHidden());
            QCOMPARE(row->text(1), QStringLiteral("]"));
            row->setText(1, QStringLiteral("Ctrl+F6"));
            seen = true;
        });
        w.command(QStringLiteral("edit.keyboardShortcuts"))->trigger();
        QVERIFY(seen);
        QCOMPARE(larger->shortcut(), QKeySequence(QStringLiteral("Ctrl+F6")));
        w.activateWindow();
        canvas->setFocus();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        QTest::keyClick(canvas, Qt::Key_BracketRight);
        QCOMPARE(w.tools().activeBrush().size, 40.f);
        QTest::keyClick(canvas, Qt::Key_F6, Qt::ControlModifier);
        QCOMPARE(w.tools().activeBrush().size, 45.f);
        w.tools() = ToolState();
    }

    // Gomme d'arrière-plan : une ou deux couches de couleur ne couvrent pas l'image (PhotoCraft #18096)
    void backgroundEraserNeedsTheComposite()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        Session* s = canvas->session();
        w.setTool(Tool::BackgroundEraser);
        const int steps = s->history().count();
        s->selectChannel(0, false);
        s->selectChannel(1, true);
        QVERIFY(!s->allColorsTargeted() && !s->grayTarget());
        QString text = refusal(canvas);
        QVERIFY2(text.contains(QStringLiteral("composite")), qPrintable(text));
        QVERIFY(s->addMask(Session::MaskKind::RevealAll) && s->editingMask());
        text = refusal(canvas);
        QVERIFY2(text.contains(QStringLiteral("composite")), qPrintable(text));
        QCOMPARE(s->history().count(), steps + 1); // le masque ajouté
        s->setEditingMask(false);
        s->selectChannel(-1, false);
        QVERIFY(s->allColorsTargeted() && !s->grayTarget());
        text = refusal(canvas);
        QVERIFY2(text.isEmpty(), qPrintable(text));
        QCOMPARE(s->history().count(), steps + 2);
        w.tools() = ToolState();
    }

    // Dégradé dynamique sur le masque de fusion d'un calque de pixels masqué ou verrouillé : une alerte (PhotoCraft #18637)
    void gradientAlertsOnAHeldMask()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        Session* s = canvas->session();
        s->addLayer();
        QVERIFY(s->addMask(Session::MaskKind::RevealAll) && s->editingMask());
        w.setTool(Tool::Gradient);
        w.tools().gradient.classic = false;
        img::Layer& layer = s->doc().layer(s->doc().active());
        layer.visible = false;
        QString text = refusal(canvas);
        QVERIFY2(text.contains(QStringLiteral("le masque de fusion cible est masqué")), qPrintable(text));
        layer.visible = true;
        layer.locks |= img::LockAll;
        text = refusal(canvas);
        QVERIFY2(text.contains(QStringLiteral("le calque est verrouillé")), qPrintable(text));
        layer.locks = {};
        const int steps = s->history().count();
        QVERIFY(refusal(canvas).isEmpty());
        QCOMPARE(s->history().count(), steps + 1);
        w.tools() = ToolState();
    }

    // Panneau Outils prédéfinis : colonnes de largeur fixe dès que deux tiennent, et trois affichages (PhotoCraft #19844)
    void toolPresetsFlowIntoColumns()
    {
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("toolPresets/view")); });
        ToolState tools;
        ToolPresetList panel(&tools, false);
        panel.currentOnly()->setChecked(false);
        QListWidget* list = panel.list();
        QVERIFY(list->count() > 8);
        panel.resize(330, 200);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        const auto rect = [&](int i) { return list->visualItemRect(list->item(i)); };
        const auto heads = [&] {
            int n = 0;
            for (int i = 0; i < list->count(); ++i) n += rect(i).top() == rect(0).top();
            return n;
        };
        QCOMPARE(heads(), 1);
        QVERIFY(rect(0).width() > 300);
        panel.resize(430, 200);
        QTRY_VERIFY(heads() > 1);
        QCOMPARE(rect(0).left(), 0);
        QVERIFY(rect(0).width() <= 192);
        int second = 1;
        while (rect(second).top() != rect(0).top()) ++second;
        QCOMPARE(rect(second).left(), 192);
        QVERIFY(rect(second - 1).bottom() <= list->viewport()->height());
        list->setFocus();
        list->setCurrentRow(second - 1);
        QTest::keyClick(list, Qt::Key_Down);
        QCOMPARE(list->currentRow(), second);
        QMenu menu;
        panel.fillMenu(menu);
        auto* large = menu.findChild<QAction*>(QStringLiteral("toolPresetView2"));
        QVERIFY(large && !large->isChecked());
        large->trigger();
        QCOMPARE(list->iconSize(), QSize(32, 32));
        QCOMPARE(heads(), 1); // deux cellules de 245 ne tiennent plus
        panel.resize(530, 200);
        QTRY_VERIFY(heads() > 1);
        QMenu again;
        panel.fillMenu(again);
        again.findChild<QAction*>(QStringLiteral("toolPresetView0"))->trigger();
        QVERIFY(list->item(0)->icon().isNull());
    }
};

static const UiTestsIn<UiTest408Peinture> registered;

#include "test_408_peinture.moc"

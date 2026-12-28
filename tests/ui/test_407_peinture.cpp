#include "common.h"

#include "core/colormanage.h"

class UiTest407Peinture : public UiTests {
    Q_OBJECT

    static CanvasWidget* open(MainWindow& w)
    {
        w.resize(1400, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        return QTest::qWaitFor([&] { return canvas->width() > 300; }) ? canvas : nullptr;
    }
    static void hover(CanvasWidget* canvas, QPointF at, Qt::KeyboardModifiers mods = {})
    {
        QMouseEvent e(QEvent::MouseMove, at, canvas->mapToGlobal(at), Qt::NoButton, Qt::NoButton, mods);
        QApplication::sendEvent(canvas, &e);
    }
    template <class T> static T* shown(MainWindow& w, const QString& name)
    {
        for (auto* one : w.findChild<OptionsBar*>()->findChildren<T*>(name))
            if (one->isVisible()) return one;
        return nullptr;
    }
    // La liste Mode montrée dans la barre
    static QComboBox* modes(MainWindow& w)
    {
        for (auto* box : w.findChild<OptionsBar*>()->findChildren<QComboBox*>())
            if (box->isVisible() && box->findData(int(img::BlendMode::Dissolve)) >= 0 && box->count() > 10) return box;
        return nullptr;
    }
    static QTreeWidgetItem* row(QTreeWidget* list, const char* name)
    {
        return list->findItems(QString::fromUtf8(name), Qt::MatchExactly | Qt::MatchRecursive).value(0);
    }
    // Dépose les lignes choisies de list sur la ligne on : au-dessus (-1), dessus (0) ou au-dessous (1)
    static void drop(QTreeWidget* list, QTreeWidgetItem* on, int where)
    {
        const QRect r = list->visualItemRect(on);
        const QPoint at(r.center().x(), where < 0 ? r.top() + 1 : where > 0 ? r.bottom() - 1 : r.center().y());
        const std::unique_ptr<QMimeData> data(list->model()->mimeData(list->selectionModel()->selectedIndexes()));
        QDragEnterEvent enter(at, Qt::CopyAction, data.get(), Qt::LeftButton, {});
        QApplication::sendEvent(list->viewport(), &enter);
        QDragMoveEvent move(at, Qt::CopyAction, data.get(), Qt::LeftButton, {});
        QApplication::sendEvent(list->viewport(), &move);
        QDropEvent end(at, Qt::CopyAction, data.get(), Qt::LeftButton, {});
        QApplication::sendEvent(list->viewport(), &end);
        QTest::qWait(20);
    }

private slots:
    // Dégradé classique en Couleurs indexées : Seuil et Fondu seuls (PhotoCraft #17537)
    void indexedGradientModes()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        w.setTool(Tool::Gradient);
        w.tools().gradient.classic = true;
        w.findChild<OptionsBar*>()->refresh();
        QComboBox* mode = modes(w);
        QVERIFY(mode);
        const auto enabled = [&] {
            QStringList names;
            for (int i = 0; i < mode->count(); ++i)
                if (mode->itemData(i).isValid() && mode->model()->flags(mode->model()->index(i, 0)) & Qt::ItemIsEnabled) names << mode->itemText(i);
            return names;
        };
        QVERIFY(enabled().size() > 10);
        QCOMPARE(mode->itemText(0), QStringLiteral("Normal"));
        Session* s = canvas->session();
        QVERIFY(img::convertToIndexed(s->doc(), img::IndexedOptions{}, "Index", "Fond"));
        s->commit(QStringLiteral("Mode"));
        emit s->layersChanged();
        QCOMPARE(enabled(), (QStringList{QStringLiteral("Seuil"), QStringLiteral("Fondu")}));
        w.tools() = ToolState();
    }

    // Le signe d'angle devant le champ règle l'angle en glissant, un degré par pixel (PhotoCraft #18226, #21520)
    void angleSignScrubs()
    {
        MainWindow w;
        QVERIFY(open(w));
        for (Tool t : {Tool::Brush, Tool::Pencil, Tool::Eraser, Tool::Healing, Tool::PatternStamp, Tool::MixerBrush}) {
            w.setTool(t);
            auto* sign = shown<QLabel>(w, QStringLiteral("brushAngleSign"));
            QVERIFY2(sign && !sign->pixmap().isNull(), qPrintable(toolName(t)));
            QCOMPARE(ValueScrub::fieldOf(sign), static_cast<QWidget*>(shown<QSpinBox>(w, QStringLiteral("brushAngle"))));
        }
        w.setTool(Tool::Brush);
        auto* sign = shown<QLabel>(w, QStringLiteral("brushAngleSign"));
        w.tools().brush.angle = 10;
        w.findChild<OptionsBar*>()->refresh();
        const QPoint from = sign->rect().center();
        QTest::mousePress(sign, Qt::LeftButton, {}, from);
        for (int dx : {10, 25}) {
            const QPointF to = from + QPoint(dx, 0);
            QMouseEvent move(QEvent::MouseMove, to, sign->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(sign, &move);
        }
        QTest::mouseRelease(sign, Qt::LeftButton, {}, from + QPoint(25, 0));
        QCOMPARE(w.tools().brush.angle, 35.f);
        w.tools() = ToolState();
    }

    // Tampon de motif : le calque masqué se dit avant le mode de l'image (PhotoCraft #12886)
    void patternStampSaysHiddenFirst()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        Session* s = canvas->session();
        QVERIFY(img::convertToIndexed(s->doc(), img::IndexedOptions{}, "Index", "Fond"));
        s->commit(QStringLiteral("Mode"));
        emit s->layersChanged();
        const auto refusal = [&] {
            QSignalSpy refused(canvas, &CanvasWidget::refused);
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({200, 150}).toPoint());
            for (QWidget* top : QApplication::topLevelWidgets())
                if (auto* box = qobject_cast<QMessageBox*>(top)) box->close();
            QTest::qWait(QApplication::doubleClickInterval() + 20);
            return refused.isEmpty() ? QString() : refused.front().front().toString();
        };
        w.setTool(Tool::PatternStamp);
        const QString format = refusal();
        QVERIFY2(format.contains(QStringLiteral("indexées")), qPrintable(format));
        s->doc().layer(0).visible = false;
        emit s->layersChanged();
        const QString hidden = refusal();
        QVERIFY2(!hidden.isEmpty() && hidden != format, qPrintable(hidden));
        w.tools() = ToolState();
    }

    // Définir une forme prédéfinie : le gris d'un document RVB vient de son espace, pas du sRVB (PhotoCraft #21125)
    void definedBrushFollowsTheProfile()
    {
        const img::ColorSettings kept = img::colorSettings();
        const auto restore = qScopeGuard([&] { img::colorSettings() = kept; });
        img::colorSettings() = {};
        BrushLibrary& lib = BrushLibrary::instance();
        const auto done = qScopeGuard([&] { lib.reset(); });
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        Session* s = canvas->session();
        w.setTool(Tool::Brush);
        // Un carré noir et un vert : la peinture du vert, rapportée au noir
        s->doc().layer(0).pixels.fillRect({50, 50, 20, 20}, {0, 0, 0, 255});
        s->doc().layer(0).pixels.fillRect({70, 50, 20, 20}, {0, 255, 0, 255});
        s->notifyPixels(QRect(0, 0, 400, 300));
        const auto green = [&](const QString& name) {
            w.defineBrushName_ = name;
            w.command(QStringLiteral("edit.defineBrushPreset"))->trigger();
            const auto tip = w.tools().brush.tip;
            return tip && tip->width == 40 ? long(tip->byte(static_cast<size_t>(tip->width) * 10 + 30)) : -1L;
        };
        const auto expected = [&] {
            const auto t = img::ColorTransform::make(img::compositeProfile(s->doc().color), img::workingProfile(img::ColorMode::Grayscale));
            const float rgb[] = {0, 1, 0};
            float gray[4] = {};
            t->exact(rgb, gray);
            return std::lround(255 * (1 - gray[0]));
        };
        s->doc().color.profile = img::IccProfile::builtin("srgb");
        const long plain = green(QStringLiteral("Vert sRVB"));
        s->doc().color.profile = img::IccProfile::builtin("rec2020");
        const long wide = green(QStringLiteral("Vert large"));
        QVERIFY(plain > 0 && wide > 0);
        QVERIFY2(plain != wide && std::abs(wide - expected()) <= 1, qPrintable(QStringLiteral("%1 %2 %3").arg(plain).arg(wide).arg(expected())));
        w.tools() = ToolState();
    }

    // La touche à gauche du 1, tenue : le Pinceau et le Crayon effacent, Mode le montre (PhotoCraft #3439, #12049)
    void heldKeyErases()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        Session* s = canvas->session();
        const auto pixel = [&](int x) {
            const auto c = s->doc().layer(0).pixels.pixel(x, 150);
            return QColor(c.r, c.g, c.b);
        };
        const auto dab = [&](int x) { QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({double(x), 150}).toPoint()); };
        int x = 40;
        for (const auto& [tool, key] : {std::pair{Tool::Brush, Qt::Key_twosuperior}, {Tool::Pencil, Qt::Key_QuoteLeft}, {Tool::Brush, Qt::Key_AsciiTilde}}) {
            w.setTool(tool);
            w.tools().foreground = Qt::black;
            w.tools().background = QColor(255, 0, 0);
            w.tools().activeBrush().size = 20;
            w.tools().activeBrush().hardness = 1;
            canvas->toolChanged();
            canvas->setFocus();
            QComboBox* mode = modes(w);
            QVERIFY(mode);
            const QString before = mode->currentText();
            QTest::keyPress(canvas, key);
            QVERIFY(w.tools().erasesByKey());
            QVERIFY(mode->currentText() != before);
            QCOMPARE(w.tools().activeBrush().mode, img::BlendMode::Normal);
            dab(x);
            QCOMPARE(pixel(x), QColor(255, 0, 0)); // l'arrière-plan prend sa couleur
            const QString label = QString::fromStdString(s->history().label(s->history().index()));
            QVERIFY2(!label.contains(QStringLiteral("Gomme")), qPrintable(label));
            QTest::keyRelease(canvas, key);
            QVERIFY(!w.tools().erasesByKey());
            QCOMPARE(mode->currentText(), before);
            dab(x + 40);
            QCOMPARE(pixel(x + 40), QColor(Qt::black));
            QCOMPARE(w.tools().tool, tool);
            x += 100;
        }
        // Relâchée pendant le trait, elle ne le change pas ; la perte du clavier la relâche
        QTest::keyPress(canvas, Qt::Key_QuoteLeft);
        const QPoint at = canvas->fromDoc({350, 150}).toPoint();
        QTest::mousePress(canvas, Qt::LeftButton, {}, at);
        QTest::keyRelease(canvas, Qt::Key_QuoteLeft);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at);
        QCOMPARE(pixel(350), QColor(255, 0, 0));
        QVERIFY(!w.tools().heldErase);
        QTest::keyPress(canvas, Qt::Key_QuoteLeft);
        QVERIFY(w.tools().heldErase);
        canvas->clearFocus();
        QVERIFY(!w.tools().heldErase);
        // Un autre outil l'ignore
        w.setTool(Tool::CloneStamp);
        canvas->setFocus();
        QTest::keyPress(canvas, Qt::Key_QuoteLeft);
        QVERIFY(!w.tools().heldErase);
        QTest::keyRelease(canvas, Qt::Key_QuoteLeft);
        w.tools() = ToolState();
    }

    // Pot de peinture : Maj hors de l'image remet le curseur du pot sur un calque verrouillé (PhotoCraft #12534)
    void bucketCursorOnPasteboard()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        Session* s = canvas->session();
        canvas->zoomTo(0.5, QRectF(canvas->rect()).center());
        s->doc().layer(0).locks = img::LockAll;
        emit s->layersChanged();
        w.setTool(Tool::PaintBucket);
        canvas->setFocus();
        const QPoint outside(40, 40);
        hover(canvas, outside);
        QCOMPARE(canvas->cursor().shape(), Qt::ForbiddenCursor);
        QTest::keyPress(canvas, Qt::Key_Shift, Qt::ShiftModifier);
        hover(canvas, outside, Qt::ShiftModifier);
        QVERIFY(canvas->cursor().shape() != Qt::ForbiddenCursor);
        hover(canvas, canvas->fromDoc({200, 150}), Qt::ShiftModifier);
        QCOMPARE(canvas->cursor().shape(), Qt::ForbiddenCursor);
        hover(canvas, outside, Qt::ShiftModifier);
        QTest::keyRelease(canvas, Qt::Key_Shift);
        hover(canvas, outside);
        QCOMPARE(canvas->cursor().shape(), Qt::ForbiddenCursor);
        w.tools() = ToolState();
    }

    // « Couleurs Web uniquement » est gardé ; OK sans rien changer rend la couleur d'avant ; aplats (PhotoCraft #4995, #4138)
    void webColoursAreKept()
    {
        const QString key = QStringLiteral("colorPicker/webOnly");
        QSettings().remove(key);
        const auto clean = qScopeGuard([key] { QSettings().remove(key); });
        const QColor odd(100, 30, 240);
        const auto webOnly = [](QColor c) { return c.red() % 51 == 0 && c.green() % 51 == 0 && c.blue() % 51 == 0; };
        {
            ColorPickerDialog dlg(odd, nullptr, {});
            dlg.show();
            QVERIFY(!dlg.findChild<QCheckBox*>(QStringLiteral("pickerWeb"))->isChecked());
            QVERIFY(!webOnly(dlg.banded(QColor(100, 30, 240))));
            dlg.findChild<QCheckBox*>(QStringLiteral("pickerWeb"))->click();
            QCOMPARE(dlg.color(), QColor(102, 51, 255));
        }
        ColorPickerDialog dlg(odd, nullptr, {});
        dlg.show();
        auto* web = dlg.findChild<QCheckBox*>(QStringLiteral("pickerWeb"));
        QVERIFY(web->isChecked());
        QCOMPARE(dlg.color(), odd);
        for (double x : {0.1, 0.35, 0.8})
            for (double y : {0.1, 0.45, 0.9}) QVERIFY(webOnly(dlg.banded(dlg.colorAtField(x, y))));
        dlg.pickField(0.3, 0.3);
        QVERIFY(webOnly(dlg.color()));
        web->click();
        QVERIFY(!QSettings().value(key).toBool());
    }

    // Correcteur localisé, Alt + clic : rien n'est corrigé, un message le dit une fois (PhotoCraft #12563)
    void spotHealingHasNoSource()
    {
        const QString key = QStringLiteral("dialogs/spotHealingSourceSkip");
        QSettings().remove(key);
        const auto clean = qScopeGuard([key] { QSettings().remove(key); });
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        w.setTool(Tool::SpotHealing);
        const int step = canvas->session()->history().index();
        const auto alerted = [&](bool skip, QMessageBox::StandardButton answer) {
            bool seen = false;
            QTimer::singleShot(100, &w, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                seen = box->objectName() == QStringLiteral("spotHealingSource");
                box->checkBox()->setChecked(skip);
                box->button(answer)->click();
            });
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, canvas->fromDoc({200, 150}).toPoint());
            QTest::qWait(QApplication::doubleClickInterval() + 120);
            return seen;
        };
        QVERIFY(alerted(true, QMessageBox::Cancel)); // Annuler ne retient pas la case
        QVERIFY(alerted(false, QMessageBox::Ok));
        QVERIFY(alerted(true, QMessageBox::Ok));
        QVERIFY(!alerted(false, QMessageBox::Ok));
        QCOMPARE(canvas->session()->history().index(), step);
        w.tools() = ToolState();
    }

    // Panneau Formes : glisser range les formes et les dossiers (PhotoCraft #17658, #2014, #5862)
    void brushesAreDragged()
    {
        BrushLibrary& lib = BrushLibrary::instance();
        lib.reset();
        const auto done = qScopeGuard([&] { lib.reset(); });
        const auto make = [](const char* name) {
            img::BrushPreset p;
            p.name = name;
            return p;
        };
        lib.addConverted({make("Aube"), make("Brume"), make("Crue")}, QStringLiteral("Rives"));
        lib.addConverted({make("Dune"), make("Erg")}, QStringLiteral("Sables"));
        ToolState tools;
        tools.tool = Tool::Brush;
        BrushesPanel panel(&tools);
        panel.resize(500, 900);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        QTreeWidget* list = panel.list();
        const auto names = [&](const char* folder) {
            QStringList all;
            for (int i = 0; i < lib.count(); ++i)
                if (lib.at(i)->group == folder) all << QString::fromStdString(lib.at(i)->name);
            return all.join(' ');
        };
        const auto take = [&](std::initializer_list<const char*> rows) {
            for (const char* f : {"Rives", "Sables"})
                if (auto* r = row(list, f)) r->setExpanded(true);
            list->clearSelection();
            for (const char* name : rows) {
                list->setCurrentItem(row(list, name), 0, QItemSelectionModel::Select);
                list->scrollToItem(row(list, name));
            }
        };
        const int total = lib.count();
        take({"Aube"});
        drop(list, row(list, "Crue"), 1);
        QCOMPARE(names("Rives"), QStringLiteral("Brume Crue Aube"));
        take({"Aube"});
        drop(list, row(list, "Brume"), -1);
        QCOMPARE(names("Rives"), QStringLiteral("Aube Brume Crue"));
        take({"Aube", "Crue"}); // ensemble, dans leur ordre
        drop(list, row(list, "Dune"), 1);
        QCOMPARE(names("Rives"), QStringLiteral("Brume"));
        QCOMPARE(names("Sables"), QStringLiteral("Dune Aube Crue Erg"));
        take({"Crue"});
        drop(list, row(list, "Rives"), 0); // la première du dossier
        QCOMPARE(names("Rives"), QStringLiteral("Crue Brume"));
        // Un dossier passe devant l'autre, puis dedans
        take({"Sables"});
        drop(list, row(list, "Rives"), -1);
        const auto first = [&](const char* folder) {
            const QSet<int> all = lib.under({QString::fromUtf8(folder)});
            return *std::ranges::min_element(all);
        };
        QVERIFY(first("Sables") < first("Rives"));
        take({"Rives"});
        drop(list, row(list, "Sables"), 0);
        QCOMPARE(lib.under({QStringLiteral("Sables"), QStringLiteral("Rives")}).size(), 2);
        QCOMPARE(lib.under({QStringLiteral("Sables")}).size(), 5);
        QCOMPARE(lib.count(), total);
        // En lui-même, ou à côté d'un dossier de même nom : refusé
        QVERIFY(!lib.place(lib.under({QStringLiteral("Sables")}), {QStringLiteral("Sables"), QStringLiteral("Rives")}, -1, {QStringLiteral("Sables")}));
        lib.addConverted({make("Flot")}, QStringLiteral("Rives"));
        QVERIFY(!lib.place(lib.under({QStringLiteral("Rives")}), {QStringLiteral("Sables")}, -1, {QStringLiteral("Rives")}));
        take({"Sables"});
        list->clearSelection();
        for (int i = 0; i < list->topLevelItemCount(); ++i)
            if (list->topLevelItem(i)->text(0) == QStringLiteral("Rives")) list->setCurrentItem(list->topLevelItem(i));
        bool warned = false;
        QTimer::singleShot(10, &panel, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) warned = true, box->accept();
        });
        drop(list, row(list, "Sables"), 0);
        QVERIFY(warned);
        QCOMPARE(lib.under({QStringLiteral("Rives")}).size(), 1);
    }

    // « Pas » décoché : le champ et la réglette sont vides et grisés, la valeur reste (PhotoCraft #28357)
    void uncheckedSpacingIsBlank()
    {
        MainWindow w;
        QVERIFY(open(w));
        w.setTool(Tool::Brush);
        auto* panel = w.findChild<BrushSettingsPanel*>();
        auto* spacing = panel->findChild<QSpinBox*>(QStringLiteral("tipSpacing"));
        QVERIFY(spacing);
        w.tools().brush.spacing = 0.4f;
        for (bool on : {true, false, true}) {
            w.tools().brush.spacingEnabled = on;
            panel->refresh();
            QCOMPARE(spacing->isEnabled(), on);
            QCOMPARE(spacing->text().trimmed().isEmpty(), !on);
            QCOMPARE(w.tools().brush.spacing, 0.4f);
        }
        QCOMPARE(spacing->value(), 40);
        w.tools() = ToolState();
    }

    // Double-clic sur une case de la barre d'outils : sa liste, l'outil coché (PhotoCraft #17745)
    void doubleClickOpensTheSlot()
    {
        MainWindow w;
        QVERIFY(open(w));
        ToolBox* bar = w.toolBox();
        w.setTool(Tool::PolygonLasso);
        bool front = false;
        QToolButton* slot = bar->buttonOf(Tool::PolygonLasso, front);
        QTest::mouseClick(slot, Qt::LeftButton);
        QTest::mouseDClick(slot, Qt::LeftButton);
        QMenu* menu = slot->menu();
        QTRY_VERIFY(menu && menu->isVisible());
        QStringList checked;
        for (QAction* a : menu->actions())
            if (a->isChecked()) checked << a->text();
        QCOMPARE(checked.size(), 1);
        QVERIFY(checked.front().startsWith(toolName(Tool::PolygonLasso)));
        menu->close();
        QCOMPARE(w.tools().tool, Tool::PolygonLasso);
        // La Main garde son double-clic
        QToolButton* hand = bar->buttonOf(Tool::Hand, front);
        QTest::mouseClick(hand, Qt::LeftButton);
        QTest::mouseDClick(hand, Qt::LeftButton);
        QTest::qWait(20);
        QVERIFY(!hand->menu() || !hand->menu()->isVisible());
        w.tools() = ToolState();
    }

    // Sélecteur d'outils prédéfinis : un clic applique et le laisse ouvert, le double-clic ferme ; flèches, Entrée, lettres et
    // clic droit (PhotoCraft #16796, #19790, #19787)
    void toolPresetPickerKeys()
    {
        auto& lib = ToolPresetLibrary::instance();
        const auto count = [&] { return static_cast<int>(lib.presets().size()); };
        const int base = count();
        const auto clean = qScopeGuard([&] {
            while (count() > base) lib.remove(count() - 1);
        });
        for (const char* name : {"Essai A", "Essai B", "Essai C"}) lib.add({QString::fromLatin1(name), Tool::Pencil, {}, std::nullopt});
        MainWindow w;
        QVERIFY(open(w));
        w.setTool(Tool::Pencil);
        auto* picker = w.findChild<QToolButton*>(QStringLiteral("toolPresetPicker"));
        QMenu* menu = picker->menu();
        auto* presets = menu->findChild<ToolPresetList*>();
        QVERIFY(presets);
        QListWidget* list = presets->list();
        const auto openMenu = [&] {
            menu->popup(w.mapToGlobal(QPoint(40, 80)));
            return QTest::qWaitFor([&] { return menu->isVisible() && list->hasFocus(); });
        };
        const auto at = [&](const char* name) { return list->visualItemRect(list->findItems(QString::fromLatin1(name), Qt::MatchExactly).value(0)).center(); };
        QVERIFY(openMenu());
        QVERIFY(list->count() >= 3);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, at("Essai B"));
        QCOMPARE(w.tools().toolPreset, QStringLiteral("Essai B"));
        QVERIFY(menu->isVisible());
        QTest::keyClick(list, Qt::Key_Down);
        QCOMPARE(w.tools().toolPreset, QStringLiteral("Essai C"));
        QTest::keyClick(list, Qt::Key_Down); // sans boucler
        QCOMPARE(w.tools().toolPreset, QStringLiteral("Essai C"));
        for (int key : {int(Qt::Key_Home), int(Qt::Key_Space), int(Qt::Key_5), int(Qt::Key_PageUp)}) QTest::keyClick(list, Qt::Key(key));
        QCOMPARE(w.tools().toolPreset, QStringLiteral("Essai C"));
        QTest::keyClick(list, Qt::Key_Up);
        QCOMPARE(w.tools().toolPreset, QStringLiteral("Essai B"));
        // Clic droit : la ligne s'applique, son menu s'ouvre par-dessus
        emit list->customContextMenuRequested(at("Essai A"));
        QCOMPARE(w.tools().toolPreset, QStringLiteral("Essai A"));
        auto* rows = presets->findChild<QMenu*>(QStringLiteral("toolPresetRowMenu"));
        QVERIFY(rows && rows->isVisible() && menu->isVisible());
        QVERIFY(rows->actions().size() >= 3);
        rows->close();
        QVERIFY(menu->isVisible());
        QTest::keyClick(list, Qt::Key_Return);
        QVERIFY(!menu->isVisible());
        QVERIFY(openMenu());
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, at("Essai B"));
        QTest::mouseDClick(list->viewport(), Qt::LeftButton, {}, at("Essai B"));
        QTRY_VERIFY(!menu->isVisible());
        // Une lettre ferme et prend son outil
        QVERIFY(openMenu());
        QTest::keyClick(list, Qt::Key_G);
        QVERIFY(!menu->isVisible());
        QVERIFY(w.tools().tool != Tool::Pencil);
        w.tools() = ToolState();
    }
    // Tampon de duplication en Couleurs indexées : Échantillon grisé sur Calque actif, le choix reste (PhotoCraft #12613)
    void indexedCloneSample()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        w.setTool(Tool::CloneStamp);
        w.tools().clone.sample = CloneSample::All;
        auto* bar = w.findChild<OptionsBar*>();
        bar->refresh();
        QComboBox* sample = nullptr;
        for (auto* box : bar->findChildren<QComboBox*>())
            if (box->isVisible() && box->count() == 3 && box->itemText(0) == QStringLiteral("Calque actif")) sample = box;
        QVERIFY(sample && sample->isEnabled());
        QCOMPARE(sample->currentIndex(), 2);
        Session* s = canvas->session();
        QVERIFY(img::convertToIndexed(s->doc(), img::IndexedOptions{}, "Index", "Fond"));
        s->commit(QStringLiteral("Mode"));
        emit s->layersChanged();
        QVERIFY(!sample->isEnabled());
        QCOMPARE(sample->currentIndex(), 0);
        bar->refresh();
        shown<QSpinBox>(w, {})->setValue(50); // un autre réglage ne prend pas ce Calque actif
        QCOMPARE(w.tools().clone.sample, CloneSample::All);
        w.newDocument(50, 50, true);
        QVERIFY(sample->isEnabled());
        QCOMPARE(sample->currentIndex(), 2);
        w.tools() = ToolState();
    }

    // Forme d'historique artistique : une source d'avant « Calque d'après l'arrière-plan » a encore ce calque (PhotoCraft #21217) ;
    // la Forme d'historique le refuse toujours (#12621)
    void artHistoryFindsTheFormerBackground()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        Session* s = canvas->session();
        s->addLayer();
        s->setActiveLayer(0);
        QVERIFY(s->setHistorySource(s->history().index()));
        s->layerFromBackground(QStringLiteral("Calque 0"), img::BlendMode::Normal, 100);
        QVERIFY(!s->historyPaintSource(false));
        QVERIFY(s->historyPaintSource(false, true));
        const int step = s->history().index();
        w.setTool(Tool::ArtHistoryBrush);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({200, 150}).toPoint());
        QCOMPARE(s->history().index(), step + 1);
        w.tools() = ToolState();
    }
};

static const UiTestsIn<UiTest407Peinture> registered;
#include "test_407_peinture.moc"

#include "common.h"

#include "tipellipse.h"

class UiTest403Peinture : public UiTests {
    Q_OBJECT

    static QToolButton* brushButton(MainWindow& w)
    {
        for (auto* b : w.findChild<OptionsBar*>()->findChildren<QToolButton*>(QStringLiteral("brushPresetButton")))
            if (b->isVisible()) return b;
        return nullptr;
    }
    // Referme l'alerte d'une saisie et rend son texte
    static QString alertText()
    {
        QString text;
        for (int i = 0; i < 40 && text.isEmpty(); ++i) {
            QTest::qWait(10);
            for (QWidget* top : QApplication::topLevelWidgets())
                if (auto* box = qobject_cast<QMessageBox*>(top); box && box->isVisible() && box->objectName() == QStringLiteral("brushEntryWarning")) {
                    text = box->text();
                    box->close();
                }
        }
        return text;
    }
    static void type(QSpinBox* box, const QString& text)
    {
        box->setFocus();
        box->selectAll();
        QTest::keyClicks(box, text);
    }

private slots:
    // Clic droit, sélecteur ouvert : il se ferme ; le suivant le rouvre (PhotoCraft #23076)
    void rightClickClosesBrushPicker()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 300, true);
        QTRY_VERIFY(canvas->width() > 300);
        w.setTool(Tool::Brush);
        QToolButton* button = brushButton(w);
        QVERIFY(button && button->menu());
        const auto rightClick = [&](QPoint at) { QTest::mouseClick(w.windowHandle(), Qt::RightButton, {}, canvas->mapTo(&w, at)); };
        const QPoint first = canvas->fromDoc({60, 60}).toPoint(), outside = canvas->fromDoc({20, 20}).toPoint();
        rightClick(first);
        QTRY_VERIFY(button->menu()->isVisible());
        QVERIFY(!button->menu()->geometry().contains(canvas->mapToGlobal(outside)));
        rightClick(outside);
        QTest::qWait(50);
        QVERIFY(!button->menu()->isVisible());
        rightClick(outside + QPoint(0, 40)); // ailleurs : au même endroit, ce serait un double-clic
        QTRY_VERIFY(button->menu()->isVisible());
        button->menu()->close();
    }

    // Panneau Formes : un groupe trouvé par son nom montre son en-tête seul, écrire retire le surlignage (PhotoCraft #17657) ; le
    // menu d'une ligne la surligne sans la prendre (#27165)
    void brushesPanelSearch()
    {
        auto& lib = BrushLibrary::instance();
        lib.reset();
        const auto done = qScopeGuard([&] { lib.reset(); });
        img::BrushPreset a, b;
        a.name = "Pointe zeste";
        b.name = "Pointe sable";
        lib.addConverted({a, b}, QStringLiteral("Rivages"));
        ToolState tools;
        tools.tool = Tool::Brush;
        tools.brushPresets[Tool::Brush] = a.name;
        BrushesPanel panel(&tools);
        panel.resize(400, 500);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        QTreeWidget* list = panel.list();
        auto* search = panel.findChild<QLineEdit*>(QStringLiteral("brushesSearch"));
        QVERIFY(search);
        panel.refresh();
        QVERIFY(list->currentItem() && list->currentItem()->text(0) == QStringLiteral("Pointe zeste"));
        const auto item = [&](const char* name) { return list->findItems(QString::fromUtf8(name), Qt::MatchExactly | Qt::MatchRecursive).value(0); };
        search->setText(QStringLiteral("rivage"));
        QVERIFY(!item("Rivages")->isHidden() && item("Rivages")->isExpanded());
        QVERIFY(item("Pointe zeste")->isHidden() && item("Pointe sable")->isHidden());
        QVERIFY(!list->currentItem() && list->selectedItems().isEmpty());
        panel.refresh();
        QVERIFY(!list->currentItem());
        QCOMPARE(tools.brushPreset(), a.name);
        search->setText(QStringLiteral("sable"));
        QVERIFY(!item("Rivages")->isHidden() && !item("Pointe sable")->isHidden() && item("Pointe zeste")->isHidden());
        lib.add({}); // la recherche tient quand la liste change
        QVERIFY(item("Pointe zeste")->isHidden() && !item("Pointe sable")->isHidden());
        search->setText(QStringLiteral("introuvable"));
        for (int i = 0; i < list->topLevelItemCount(); ++i) QVERIFY(list->topLevelItem(i)->isHidden());
        search->clear();
        QVERIFY(!item("Pointe zeste")->isHidden());

        item("Rivages")->setExpanded(true);
        list->scrollToItem(item("Pointe sable"));
        QStringList rows;
        const auto open = [&](QTreeWidgetItem* row) {
            const QPoint at = list->visualItemRect(row).center();
            QTimer::singleShot(0, [&] {
                auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
                if (!menu) return;
                for (QAction* action : menu->actions()) rows << action->text();
                menu->close();
            });
            QTest::mousePress(list->viewport(), Qt::RightButton, {}, at);
            QContextMenuEvent event(QContextMenuEvent::Mouse, at, list->viewport()->mapToGlobal(at));
            QApplication::sendEvent(list->viewport(), &event);
            QTest::mouseRelease(list->viewport(), Qt::RightButton, {}, at);
        };
        open(item("Pointe sable"));
        QCOMPARE(rows, QStringList({QStringLiteral("Renommer…"), QStringLiteral("Supprimer")}));
        QVERIFY(item("Pointe sable")->isSelected());
        QCOMPARE(tools.brushPreset(), a.name);
        rows.clear();
        list->scrollToItem(item("Rivages"));
        open(item("Rivages"));
        QCOMPARE(rows, QStringList({QStringLiteral("Renommer le groupe…"), QStringLiteral("Supprimer le groupe")}));
    }

    // Taille du panneau Formes : alerte hors de la plage (PhotoCraft #17656), vide et grisée pour un outil sans forme (#17652)
    void brushesPanelSize()
    {
        ToolState tools;
        tools.tool = Tool::Brush;
        tools.brush.size = 42;
        BrushesPanel panel(&tools);
        panel.show();
        QVERIFY(QTest::qWaitForWindowActive(&panel));
        auto* size = panel.findChild<QSpinBox*>(QStringLiteral("brushesSize"));
        panel.refresh();
        QCOMPARE(size->value(), 42);
        type(size, QStringLiteral("9000"));
        QTest::keyClick(size, Qt::Key_Return);
        QVERIFY(alertText().contains(QStringLiteral("La valeur la plus proche")));
        QCOMPARE(tools.brush.size, 5000.0f);
        type(size, QStringLiteral("8 30"));
        QTest::keyClick(size, Qt::Key_Return);
        QVERIFY(alertText().contains(QStringLiteral("Saisie numérique incorrecte")));
        QCOMPARE(tools.brush.size, 5000.0f);
        tools.tool = Tool::Move;
        panel.refresh();
        QVERIFY(!size->isEnabled() && size->text().trimmed().isEmpty());
        QCOMPARE(tools.brush.size, 5000.0f);
        tools.tool = Tool::Brush;
        panel.refresh();
        QVERIFY(size->isEnabled() && size->value() == 5000 && size->text().startsWith(QStringLiteral("5000")));
    }

    // Plusieurs formes supprimées en une fois : une confirmation (PhotoCraft #27161)
    void deleteSeveralBrushes()
    {
        auto& lib = BrushLibrary::instance();
        lib.reset();
        const auto done = qScopeGuard([&] { lib.reset(); });
        img::BrushPreset a, b;
        a.name = "Pointe zeste";
        b.name = "Pointe sable";
        lib.addConverted({a, b}, QStringLiteral("Rivages"));
        const int count = lib.count();
        ToolState tools;
        tools.tool = Tool::Brush;
        BrushesPanel panel(&tools);
        panel.show();
        QTreeWidget* list = panel.list();
        const auto remove = [&](QMessageBox::StandardButton answer) {
            list->clearSelection();
            for (const char* name : {"Pointe zeste", "Pointe sable"})
                list->findItems(QString::fromUtf8(name), Qt::MatchExactly | Qt::MatchRecursive).value(0)->setSelected(true);
            QString text;
            QTimer::singleShot(0, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                text = box->text();
                box->button(answer)->click();
            });
            panel.findChild<QToolButton*>(QStringLiteral("brushesRemove"))->click();
            return text;
        };
        QCOMPARE(remove(QMessageBox::Cancel), QStringLiteral("Supprimer les 2 formes prédéfinies sélectionnées ?"));
        QCOMPARE(lib.count(), count);
        QVERIFY(!remove(QMessageBox::Ok).isEmpty());
        QCOMPARE(lib.count(), count - 2);
    }

    // Forme d'historique artistique : l'angle s'applique pendant la frappe, hors de la plage il attend (PhotoCraft #27173) ; un
    // texte sans nombre est défait (#32244) ; la Tolérance va jusqu'à 0
    void artHistoryFields()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        w.newDocument(200, 200, true);
        w.setTool(Tool::ArtHistoryBrush);
        auto& t = w.tools();
        auto* area = w.findChild<QSpinBox*>(QStringLiteral("artArea"));
        auto* tolerance = w.findChild<QSpinBox*>(QStringLiteral("artTolerance"));
        QSpinBox* angle = nullptr;
        for (auto* s : w.findChildren<QSpinBox*>(QStringLiteral("brushAngle")))
            if (s->isVisible()) angle = s;
        QVERIFY(area && tolerance && angle);
        QCOMPARE(tolerance->value(), 0);
        tolerance->setValue(30);
        tolerance->setValue(0);
        QCOMPARE(t.artTolerance, 0);
        type(angle, QStringLiteral("45"));
        QCOMPARE(t.artHistoryBrush.angle, 45.0f);
        type(angle, QStringLiteral("200"));
        QCOMPARE(t.artHistoryBrush.angle, 20.0f); // 200 attend la validation
        QTest::keyClick(angle, Qt::Key_Return);
        QVERIFY(alertText().contains(QStringLiteral("La valeur la plus proche")));
        QCOMPARE(t.artHistoryBrush.angle, 180.0f);
        type(area, QStringLiteral("900"));
        QTest::keyClick(area, Qt::Key_Return);
        QVERIFY(alertText().contains(QStringLiteral("La valeur la plus proche")));
        QCOMPARE(t.artArea, 500);
        type(area, QStringLiteral("abc"));
        QTest::keyClick(area, Qt::Key_Return);
        QVERIFY(alertText().contains(QStringLiteral("Saisie numérique incorrecte")));
        QCOMPARE(t.artArea, 500);
        QVERIFY(area->text().startsWith(QStringLiteral("500")));
    }

    // Sélecteur d'outils prédéfinis : un clic dans le vide retire le surlignage et laisse la liste ouverte (PhotoCraft #19788)
    void toolPresetPickerBlank()
    {
        ToolState tools;
        const auto& presets = ToolPresetLibrary::instance().presets();
        QVERIFY(!presets.empty());
        tools.toolPreset = presets[0].name;
        tools.toolPresetId = presets[0].id;
        ToolPresetList picker(&tools, true);
        picker.setFixedSize(300, 1400);
        picker.show();
        QVERIFY(QTest::qWaitForWindowExposed(&picker));
        picker.refresh();
        picker.mark();
        QListWidget* list = picker.list();
        QVERIFY(list->currentItem());
        // L'engrenage a le menu du panneau, conversion comprise (PhotoCraft #16797)
        auto* gear = picker.findChild<QToolButton*>(QStringLiteral("toolPresetGear"));
        QVERIFY(gear && gear->isVisible() && gear->menu());
        emit gear->menu()->aboutToShow();
        auto* convert = gear->menu()->findChild<QAction*>(QStringLiteral("convertToolPreset"));
        QVERIFY(convert);
        QCOMPARE(convert->isEnabled(), ToolPresetLibrary::instance().canConvert(0));
        QCOMPARE(list->item(0)->toolTip(), presets[0].name);
        QSignalSpy chosen(&picker, &ToolPresetList::chosen);
        const QPoint blank(20, list->viewport()->height() - 5);
        QVERIFY(!list->itemAt(blank));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, blank);
        QVERIFY(!list->currentItem() && list->selectedItems().isEmpty() && tools.toolPreset.isEmpty());
        QVERIFY(chosen.isEmpty() && picker.isVisible());
    }

    // Angle et arrondi en haut du sélecteur (PhotoCraft #11821, #25080, #25081) ; une pointe échantillonnée n'a pas de dureté et
    // retrouve sa taille d'origine (#25078)
    void brushPickerTip()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(200, 200, true);
        w.setTool(Tool::Brush);
        auto& b = w.tools().brush;
        b.tip = nullptr;
        b.angle = 0;
        b.roundness = 1;
        b.hardness = 0.4f;
        auto* bar = w.findChild<OptionsBar*>();
        bar->refresh();
        QMenu* menu = brushButton(w)->menu();
        menu->popup(w.mapToGlobal(QPoint(100, 100)));
        QTRY_VERIFY(menu->isVisible());
        auto* tip = menu->findChild<TipEllipse*>(QStringLiteral("brushTipEllipse"));
        auto* original = menu->findChild<QToolButton*>(QStringLiteral("brushOriginalSize"));
        auto* hardness = menu->findChild<QSpinBox*>(QStringLiteral("brushPresetHardness"));
        QVERIFY(tip && tip->isVisible() && original && !original->isVisible() && hardness && hardness->isEnabled());
        const QPoint centre = tip->rect().center();
        QTest::mouseClick(tip, Qt::LeftButton, {}, centre + QPoint(19, -19)); // loin des points : la flèche
        QVERIFY2(std::abs(b.angle - 45) <= 3, qPrintable(QString::number(b.angle)));
        tip->setFocus();
        b.angle = 179;
        bar->refresh();
        QTest::keyClick(tip, Qt::Key_Up, Qt::ShiftModifier);
        QCOMPARE(b.angle, -166.0f);
        QTest::keyClick(tip, Qt::Key_Down, Qt::AltModifier);
        QCOMPARE(b.roundness, 0.99f);
        b.angle = 0;
        b.roundness = 1;
        bar->refresh();
        const auto send = [&](QEvent::Type type, QPointF at, Qt::MouseButton button, Qt::MouseButtons held) {
            QMouseEvent e(type, at, tip->mapToGlobal(at), button, held, {});
            QApplication::sendEvent(tip, &e);
        };
        const QPointF middle = QRectF(tip->rect()).center();
        send(QEvent::MouseButtonPress, middle + tip->handle(), Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseMove, middle + tip->handle() / 2, Qt::NoButton, Qt::LeftButton);
        send(QEvent::MouseButtonRelease, middle + tip->handle(), Qt::LeftButton, Qt::NoButton);
        QVERIFY(std::abs(b.roundness - 0.5f) < 0.01f && b.angle == 0);

        b.tip = img::makeBrushTip(std::vector<float>(30 * 12, 1.0f), 30, 12);
        QVERIFY(b.tip);
        b.size = 90;
        bar->refresh();
        QVERIFY(menu->isVisible());
        QVERIFY(!original->isHidden());
        QVERIFY(original->isVisible());
        QVERIFY(original->isEnabled());
        QVERIFY(!hardness->isEnabled() && hardness->text().trimmed().isEmpty());
        original->click();
        QCOMPARE(b.size, float(std::max(b.tip->width, b.tip->height)));
        QVERIFY(!original->isEnabled());
        QCOMPARE(b.hardness, 0.4f);
        b.tip = nullptr;
        bar->refresh();
        QVERIFY(hardness->isEnabled() && hardness->value() == 40);
        menu->close();
    }

    // Symétrie radiale et mandala : la boîte part toujours de 5 et de 3 segments, et ramène un nombre hors de la plage au
    // bord avec une alerte (PhotoCraft #17375)
    void symmetrySegments()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        Session* s = w.newDocument(200, 200, true)->session();
        w.setTool(Tool::Brush);
        int start = 0;
        QString alert;
        const auto ask = [&](img::SymmetryMode mode, const QString& text, bool accept) {
            QTimer::singleShot(0, [&, text, accept] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg && dlg->objectName() == QStringLiteral("symmetrySegments"));
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* count = dlg->findChild<QSpinBox*>(QStringLiteral("segments"));
                auto* buttons = dlg->findChild<QDialogButtonBox*>();
                QVERIFY(count && buttons && QTest::qWaitForWindowActive(dlg));
                start = count->value();
                if (!text.isEmpty()) type(count, text);
                if (!accept) return;
                buttons->button(QDialogButtonBox::Ok)->click();
                if (dlg->isVisible()) {
                    alert = alertText();
                    buttons->button(QDialogButtonBox::Ok)->click();
                }
            });
            w.chooseSymmetry(static_cast<int>(mode), -1, false);
        };
        ask(img::SymmetryMode::Radial, QStringLiteral("8"), true);
        QCOMPARE(start, 5);
        QVERIFY(alert.isEmpty() && s->symmetry() && s->symmetry()->axes == 8);
        ask(img::SymmetryMode::Radial, QStringLiteral("9"), false);
        QCOMPARE(start, 5);
        QCOMPARE(s->symmetry()->axes, 8);
        ask(img::SymmetryMode::Mandala, QStringLiteral("40"), true);
        QCOMPARE(start, 3);
        QVERIFY(alert.contains(QStringLiteral("La valeur la plus proche")));
        QVERIFY(s->symmetry()->mode == img::SymmetryMode::Mandala && s->symmetry()->axes == 10);
    }
};

static const UiTestsIn<UiTest403Peinture> registered;

#include "test_403_peinture.moc"

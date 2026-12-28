#include "common.h"

#include "colormenu.h"

// Fichiers, boîtes de dialogue, menus, réglages et filtres : règles de PhotoCraft, second passage
class UiTest404Fichiers : public UiTests {
    Q_OBJECT

    static void show(MainWindow& w)
    {
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
    }

    // Valide la boîte ouverte : le bouton par défaut d'un message, OK ailleurs
    static void accept()
    {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            if (QPushButton* yes = box->defaultButton() ? box->defaultButton() : qobject_cast<QPushButton*>(box->button(QMessageBox::Ok))) yes->click();
        } else if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget())) d->accept();
    }

private slots:
    // Édition › Menus : un sous-menu entier se masque et se colore (PhotoCraft #14338)
    void hiddenAndColoredSubmenus()
    {
        QSettings().remove(QStringLiteral("menus"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("menus")); });
        MainWindow w;
        show(w);
        const auto dialog = [&](const std::function<void(QDialog*, QTreeWidget*)>& fn) {
            bool seen = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { dlg->accept(); });
                fn(dlg, dlg->findChild<QTreeWidget*>(QStringLiteral("menusTree")));
                seen = true;
            });
            w.command(QStringLiteral("edit.menus"))->trigger();
            QVERIFY(seen);
        };
        const auto child = [](QTreeWidget* tree, const QString& menu, const QString& label) -> QTreeWidgetItem* {
            for (int i = 0; i < tree->topLevelItemCount(); ++i)
                if (tree->topLevelItem(i)->text(0) == menu)
                    for (int k = 0; k < tree->topLevelItem(i)->childCount(); ++k)
                        if (tree->topLevelItem(i)->child(k)->text(0) == label) return tree->topLevelItem(i)->child(k);
            return nullptr;
        };
        ColorMenu* special = nullptr;
        for (QObject* o : w.command(QStringLiteral("edit.pasteSpecial.pasteInPlace"))->associatedObjects())
            if (auto* m = qobject_cast<ColorMenu*>(o)) special = m;
        QVERIFY(special);
        auto* top = qobject_cast<ColorMenu*>(special->parentWidget());
        QVERIFY(top);
        const QString menuName = top->title().remove(QLatin1Char('&')), subName = special->title().remove(QLatin1Char('&'));
        dialog([&](QDialog* dlg, QTreeWidget* tree) {
            QTreeWidgetItem *sub = child(tree, menuName, subName), *recent = nullptr;
            QVERIFY(sub && sub->childCount() > 1);
            QVERIFY(!sub->parent()->data(1, Qt::CheckStateRole).isValid()); // un menu de la barre n'a ni case ni couleur
            for (QTreeWidgetItemIterator it(tree); *it; ++it)
                if ((*it)->childCount() && (*it)->child(0)->text(0) == w.command(QStringLiteral("file.openRecent.clear"))->text()) recent = *it;
            QVERIFY(recent && !recent->data(1, Qt::CheckStateRole).isValid()); // Effacer la liste partirait avec lui
            recent->setText(2, ColorMenu::colorNames()[1]);
            QCOMPARE(sub->checkState(1), Qt::Checked);
            sub->setText(2, ColorMenu::colorNames()[5]);
            tree->scrollToItem(sub->child(0));
            const auto opens = [&] {
                sub->setExpanded(true);
                tree->setCurrentItem(sub->child(0), 2);
                tree->editItem(sub->child(0), 2);
                return tree->viewport()->findChild<QComboBox*>(QStringLiteral("menuColorList")) != nullptr;
            };
            sub->setCheckState(1, Qt::Unchecked);
            QVERIFY(!opens()); // dans un sous-menu masqué, rien ne se règle
            QVERIFY(!sub->child(0)->toolTip(2).isEmpty());
            QCOMPARE(sub->child(0)->checkState(1), Qt::Checked);
            // Afficher tous les éléments de menu : les cases reviennent, les couleurs restent
            dlg->findChild<QPushButton*>(QStringLiteral("menusShowAll"))->click();
            QCOMPARE(sub->checkState(1), Qt::Checked);
            QCOMPARE(sub->text(2), ColorMenu::colorNames()[5]);
            QVERIFY(sub->child(0)->toolTip(2).isEmpty());
            sub->setCheckState(1, Qt::Unchecked);
        });
        QCOMPARE(QSettings().value(QStringLiteral("menus/hidden")).toStringList(), QStringList{QStringLiteral("Edit > Paste Special")});
        const QVariantMap colors = QSettings().value(QStringLiteral("menus/colors")).toMap();
        QCOMPARE(colors.value(QStringLiteral("Edit > Paste Special")).toInt(), 5);
        QCOMPARE(colors.value(QStringLiteral("File > Open Recent")).toInt(), 1);
        QCOMPARE(colors.size(), 2);
        // Une autre fenêtre le reprend ; la ligne part du menu, puis revient avec le menu entier
        {
            MainWindow other;
            bool found = false;
            for (QMenu* m : other.menuBar()->findChildren<QMenu*>())
                if (m->title().remove(QLatin1Char('&')) == subName && m->menuAction()->property(ColorMenu::kHidden).toBool()) found = true;
            QVERIFY(found);
        }
        top->popup({0, 0});
        QVERIFY(!special->menuAction()->isVisible());
        QVERIFY(top->showAllAction() && top->showAllAction()->isVisible());
        top->close();
        top->revealAll();
        QTRY_VERIFY(top->isVisible());
        QVERIFY(special->menuAction()->isVisible());
        const QColor tint = top->grab().toImage().pixelColor(top->actionGeometry(special->menuAction()).center() * top->devicePixelRatio());
        QVERIFY2(tint.blue() > tint.red() + 20, qPrintable(tint.name()));
        top->close();
    }

    // Une commande masquée, ou rangée dans un sous-menu masqué, garde son raccourci clavier
    void hiddenCommandsKeepTheirKeys()
    {
        QSettings().setValue(QStringLiteral("menus/hidden"), QStringList{QStringLiteral("select.all"), QStringLiteral("Edit > Paste Special"), QStringLiteral("edit.copy")});
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("menus")); });
        MainWindow w;
        show(w);
        Session* s = w.newDocument(40, 30, true)->session();
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        w.currentCanvas()->setFocus();
        QTest::keyClick(&w, Qt::Key_A, Qt::ControlModifier);
        QVERIFY(s->doc().hasSelection());
        QTest::keyClick(&w, Qt::Key_C, Qt::ControlModifier);
        const int layers = s->doc().layerCount();
        QTest::keyClick(&w, Qt::Key_V, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(s->doc().layerCount(), layers + 1);
    }

    // Filtre › Divers › Couleur en transparence (PhotoCraft #1576)
    void colorToAlpha()
    {
        QSettings().remove(QStringLiteral("filter"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("filter")); });
        MainWindow w;
        QAction* cmd = w.command(QStringLiteral("filter.other.colorToAlpha"));
        QVERIFY(cmd && !cmd->isEnabled());
        Session* s = w.newDocument(40, 30, true)->session();
        QVERIFY(s->doc().layer(0).background && cmd->isEnabled());
        s->doc().layer(0).pixels.fillRect({0, 0, 20, 30}, {128, 128, 128, 255});
        s->commit(QStringLiteral("Gris"));
        const auto run = [&](QAction* a, bool ok, const std::function<void(QDialog*)>& fn = {}) {
            bool seen = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { ok ? dlg->accept() : dlg->reject(); });
                if (fn) fn(dlg);
                seen = true;
            });
            a->trigger();
            QVERIFY(seen);
        };
        const int before = s->history().index();
        run(cmd, false);
        QVERIFY(s->doc().layer(0).background); // annulé : rien n'a changé
        QCOMPARE(s->history().index(), before);
        run(cmd, true);
        // Le fond devient un calque ; le blanc s'efface, le gris devient du noir à moitié transparent, le tout en un seul état
        QCOMPARE(s->history().index(), before + 1);
        QVERIFY(!s->doc().layer(0).background);
        QCOMPARE(s->doc().layer(0).pixelAt(30, 10).a, uint8_t(0));
        const auto p = s->doc().layer(0).pixelAt(5, 10);
        QVERIFY2(p.r <= 1 && p.g <= 1 && p.b <= 1 && qAbs(p.a - 127) <= 1, qPrintable(QStringLiteral("%1 %2").arg(p.r).arg(p.a)));
        s->undo();
        QVERIFY(s->doc().layer(0).background);
        // La couleur enregistrée se retrouve : le gris choisi s'efface, le blanc reste ce qu'il est
        run(cmd, true, [](QDialog* dlg) {
            auto* key = dlg->findChild<QLineEdit*>(QStringLiteral("colorToAlphaKey"));
            QVERIFY(key);
            key->setText(QStringLiteral("[0.50196078,0.50196078,0.50196078]"));
        });
        QCOMPARE(s->doc().layer(0).pixelAt(5, 10).a, uint8_t(0));
        QCOMPARE(s->doc().layer(0).pixelAt(30, 10).a, uint8_t(255));
        // Dernier filtre, sur un autre fond
        s->undo();
        w.command(QStringLiteral("filter.lastFilter"))->trigger();
        QVERIFY(!s->doc().layer(0).background);
        QCOMPARE(s->doc().layer(0).pixelAt(5, 10).a, uint8_t(0));
        // Transparence verrouillée, masque, CMJN : la commande est grisée
        s->setLayerLocks(0, img::LockTransparency);
        QVERIFY(!cmd->isEnabled());
        s->setLayerLocks(0, 0);
        QVERIFY(cmd->isEnabled());
        s->toggleQuickMask();
        QVERIFY(!cmd->isEnabled());
        s->toggleQuickMask();
        w.command(QStringLiteral("image.mode.cmyk"))->trigger();
        QVERIFY(!cmd->isEnabled());
    }

    // De même en 16 bits et en niveaux de gris, et en filtre dynamique
    void colorToAlphaElsewhere()
    {
        QSettings().remove(QStringLiteral("filter"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("filter")); });
        for (const char* mode : {"image.mode.bits16", "image.mode.grayscale", "filter.convertForSmartFilters"}) {
            MainWindow w;
            Session* s = w.newDocument(40, 30, true)->session();
            s->doc().layer(0).pixels.fillRect({0, 0, 20, 30}, {128, 128, 128, 255});
            s->commit(QStringLiteral("Gris"));
            QTimer closer;
            connect(&closer, &QTimer::timeout, &w, [] { accept(); });
            closer.start(20);
            w.command(QLatin1String(mode))->trigger();
            const bool smart = s->doc().layer(0).smart != nullptr;
            float own[5] = {}; // la valeur du document : le gris n'a pas la courbe du RVB
            img::readNative(s->doc().layer(0).pixels, s->doc().color, {5, 10, 1, 1}, own);
            QCOMPARE(smart, qstrcmp(mode, "filter.convertForSmartFilters") == 0);
            w.command(QStringLiteral("filter.other.colorToAlpha"))->trigger();
            QVERIFY(!s->isLate() || (QTest::qWait(300), true));
            QCOMPARE(s->doc().layer(0).pixelAt(30, 10).a, uint8_t(0));
            QVERIFY2(qAbs(s->doc().layer(0).pixelAt(5, 10).a - 255 * (1 - own[0])) <= 2, mode);
            if (smart) {
                QCOMPARE(int(s->doc().layer(0).smart->filters.size()), 1);
                QCOMPARE(s->doc().layer(0).smart->filters[0].command, std::string("filter.other.colorToAlpha"));
            }
        }
    }

    // Filtre › Rendu › Rééclairage (PhotoCraft #735)
    void relight()
    {
        QSettings().remove(QStringLiteral("filter"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("filter")); });
        MainWindow w;
        QAction* cmd = w.command(QStringLiteral("filter.render.relight"));
        QVERIFY(cmd && !cmd->isEnabled());
        Session* s = w.newDocument(60, 40, true, QColor(80, 80, 80))->session();
        QVERIFY(cmd->isEnabled());
        const int before = s->history().index();
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->accept();
        });
        cmd->trigger();
        QCOMPARE(s->history().index(), before + 1);
        // 0,55 + 0,4 × sin 40° : 0,807
        QVERIFY2(qAbs(s->render().pixelColor(30, 20).red() - 206) <= 1, qPrintable(s->render().pixelColor(30, 20).name()));
        QCOMPARE(w.command(QStringLiteral("filter.lastFilter"))->isEnabled(), true);
    }

    // Les deux filtres par leurs réglages nommés
    void namedNewFilters()
    {
        QTemporaryDir dir;
        QImage image(40, 30, QImage::Format_RGB32);
        image.fill(QColor(200, 40, 40));
        QVERIFY(image.save(dir.filePath(QStringLiteral("a.png"))));
        const auto play = [&](const char* id, const char* params) {
            return imagineCli(dir.path(), {QStringLiteral("run"), QStringLiteral("a.png"), QStringLiteral("--cmd"), QLatin1String(id), QStringLiteral("--params"), QString::fromUtf8(params),
                                           QStringLiteral("--out"), QStringLiteral("b.png")}, "fr");
        };
        CliRun r = play("filter.other.colorToAlpha", "{\"color\":\"#c82828\"}");
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QCOMPARE(QImage(dir.filePath(QStringLiteral("b.png"))).pixelColor(5, 5).alpha(), 0);
        r = play("filter.other.colorToAlpha", "{\"color\":[0,0,0],\"transparencyThreshold\":0.2,\"opacityThreshold\":0.5}");
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QCOMPARE(QImage(dir.filePath(QStringLiteral("b.png"))).pixelColor(5, 5), QColor(200, 40, 40));
        QVERIFY(play("filter.other.colorToAlpha", "{\"opacityThreshold\":2}").code != 0);
        r = play("filter.render.relight", "{\"elevation\":90,\"intensity\":50,\"ambient\":50,\"warmth\":0}");
        QVERIFY2(r.code == 0, qPrintable(r.err));
        const QColor lit = QImage(dir.filePath(QStringLiteral("b.png"))).pixelColor(20, 15);
        QVERIFY2(lit.red() == 255 && lit.green() > 120 && lit.green() == lit.blue(), qPrintable(lit.name())); // 40 / 0,29 de luminance
    }

    // Fichier › Nouveau à partir du Presse-papiers
    void newFromClipboard()
    {
        MainWindow w;
        show(w);
        QAction* cmd = w.command(QStringLiteral("file.newFromClipboard"));
        QVERIFY(cmd && cmd->isEnabled());
        QApplication::clipboard()->setText(QStringLiteral("texte"));
        cmd->trigger();
        QVERIFY(!w.currentSession());
        QImage image(30, 20, QImage::Format_RGB32);
        image.fill(QColor(10, 120, 200));
        QApplication::clipboard()->setImage(image);
        const auto clean = qScopeGuard([] { QApplication::clipboard()->clear(); });
        w.newDocument(50, 40, true);
        Session* first = w.currentSession();
        cmd->trigger();
        Session* s = w.currentSession();
        QVERIFY(s && s != first && s->isModified()); // un autre document, même quand il y en a un
        QCOMPARE(QSize(s->doc().width(), s->doc().height()), QSize(30, 20));
        QVERIFY(s->doc().layerCount() == 1 && !s->doc().layer(0).background);
        QCOMPARE(s->render().pixelColor(5, 5), QColor(10, 120, 200));
        // Une copie d'Imagine garde sa résolution
        s->doc().resolution = 240;
        s->selectAll();
        w.command(QStringLiteral("edit.copy"))->trigger();
        cmd->trigger();
        QVERIFY(w.currentSession() != s);
        QCOMPARE(w.currentSession()->doc().resolution, 240.0);
        for (int i = 0; i < 2; ++i) {
            w.currentSession()->setUnsaved(false);
            w.command(QStringLiteral("file.close"))->trigger();
        }
    }

    // Calque › Nouveau calque de réglage › Lumière (PhotoCraft #6543)
    void newLightLayer()
    {
        QTimer closer;
        connect(&closer, &QTimer::timeout, this, [] { accept(); });
        closer.start(20);
        using K = img::Adjustment::Kind;
        for (const auto& [mode, kind, name] : {std::tuple{"", K::Light, "Lumière 1"}, {"image.mode.bits16", K::Light, "Lumière 1"}, {"image.mode.grayscale", K::BrightnessContrast, "Luminosité/Contraste 1"},
                                               {"image.mode.cmyk", K::BrightnessContrast, "Luminosité/Contraste 1"}}) {
            MainWindow w;
            Session* s = w.newDocument(20, 20, true)->session();
            if (*mode) w.command(QLatin1String(mode))->trigger();
            QVERIFY(w.command(QStringLiteral("layer.newAdjustmentLayer.light"))->isEnabled());
            w.command(QStringLiteral("layer.newAdjustmentLayer.light"))->trigger();
            const img::Layer* l = s->doc().activeLayer();
            QVERIFY2(l && l->adjustment && l->adjustment->kind == kind, mode);
            QCOMPARE(QString::fromStdString(l->name), QString::fromUtf8(name));
        }
        // La première ligne du sous-menu
        MainWindow w;
        QMenu* menu = nullptr;
        for (QObject* o : w.command(QStringLiteral("layer.newAdjustmentLayer.light"))->associatedObjects())
            if (auto* m = qobject_cast<QMenu*>(o)) menu = m;
        QVERIFY(menu);
        QCOMPARE(menu->actions().first(), w.command(QStringLiteral("layer.newAdjustmentLayer.light")));
        w.newDocument(20, 20, true);
        w.command(QStringLiteral("image.mode.grayscale"))->trigger();
        QVERIFY(!w.command(QStringLiteral("layer.newAdjustmentLayer.vibrance"))->isEnabled());
    }

    // Calque › Filtre dynamique : Ajouter prend la place de Supprimer le masque filtrant quand il manque (PhotoCraft #30607)
    void addFilterMaskCommand()
    {
        MainWindow w;
        Session* s = w.newDocument(40, 30, true, QColor(200, 60, 20))->session();
        QAction *add = w.command(QStringLiteral("layer.smartFilter.addFilterMask")), *remove = w.command(QStringLiteral("layer.smartFilter.deleteFilterMask"));
        QVERIFY(!add->isVisible() && remove->isVisible() && !remove->isEnabled());
        QTimer closer;
        connect(&closer, &QTimer::timeout, &w, [] { accept(); });
        closer.start(20);
        w.command(QStringLiteral("filter.convertForSmartFilters"))->trigger();
        w.command(QStringLiteral("filter.stylize.solarize"))->trigger();
        QTRY_VERIFY(s->doc().activeLayer()->smart && s->doc().activeLayer()->smart->filters.size() == 1);
        closer.stop();
        QVERIFY(!add->isVisible() && remove->isVisible() && remove->isEnabled());
        remove->trigger();
        QVERIFY(add->isVisible() && add->isEnabled() && !remove->isVisible());
        const QColor whole = s->render().pixelColor(30, 10);
        // La sélection devient le masque, et part, dans le même état
        s->selectMask(img::Mask::rect(40, 30, {0, 0, 20, 30}), QStringLiteral("Sélection"));
        const int before = s->history().index();
        add->trigger();
        QCOMPARE(s->history().index(), before + 1);
        QVERIFY(s->doc().activeLayer()->smart->filterMask && !s->doc().hasSelection());
        QCOMPARE(s->render().pixelColor(10, 10), whole);
        QCOMPARE(s->render().pixelColor(30, 10), QColor(200, 60, 20));
        s->undo();
        QVERIFY(s->doc().hasSelection() && !s->doc().activeLayer()->smart->filterMask);
        // Sans sélection, il est blanc
        w.command(QStringLiteral("select.deselect"))->trigger();
        add->trigger();
        QCOMPARE(s->doc().activeLayer()->smart->filterMask->value(30, 10), uint8_t(255));
        QVERIFY(remove->isVisible());
        // Tout verrouiller le refuse
        remove->trigger();
        s->setLayerLocks(s->doc().active(), img::LockAll);
        QVERIFY(!add->isEnabled());
    }

    // Paramètres d'impression : unités, dans l'ordre de Photoshop, et échelle de 0,01 à 1500 % (PhotoCraft #14136, #14135)
    void printUnitsAndScale()
    {
        QSettings().remove(QStringLiteral("print"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("print")); });
        MainWindow w;
        Session* s = w.newDocument(720, 360, true)->session(); // 10 × 5 pouces à 72 ppp
        const auto spin = [](QDialog& d, const char* name) { return d.findChild<QDoubleSpinBox*>(QLatin1String(name)); };
        {
            PrintDialog dlg(&w, s);
            auto* units = dlg.findChild<QComboBox*>(QStringLiteral("printUnits"));
            QVERIFY(units && units->count() == 5);
            QCOMPARE(units->currentText(), QStringLiteral("Centimètres"));
            dlg.findChild<QCheckBox*>(QStringLiteral("printCenter"))->setChecked(false);
            spin(dlg, "printTop")->setValue(2.54);
            spin(dlg, "printLeft")->setValue(5.08);
            const double width[] = {10, 25.4, 254, 720, 60}, top[] = {1, 2.54, 25.4, 72, 6};
            for (int i = 0; i < 5; ++i) {
                units->setCurrentIndex(i);
                QCOMPARE(spin(dlg, "printWidth")->value(), width[i]);
                QCOMPARE(spin(dlg, "printTop")->value(), top[i]);
                QCOMPARE(dlg.options().settings.top, 1.);
                QCOMPARE(dlg.options().settings.left, 2.);
                QCOMPARE(dlg.options().settings.scale, 100.);
            }
            spin(dlg, "printHeight")->setValue(15); // en picas : la moitié de 5 pouces
            QCOMPARE(spin(dlg, "printScale")->value(), 50.);
            spin(dlg, "printLeft")->setValue(12);
            QCOMPARE(dlg.options().settings.left, 2.);
            spin(dlg, "printScale")->setValue(4000);
            QCOMPARE(spin(dlg, "printScale")->value(), 1500.);
            spin(dlg, "printScale")->setValue(0.01);
            QCOMPARE(spin(dlg, "printScale")->value(), 0.01);
            dlg.reject();
        }
        {
            PrintDialog dlg(&w, s); // Annuler n'a rien retenu
            auto* units = dlg.findChild<QComboBox*>(QStringLiteral("printUnits"));
            QCOMPARE(units->currentData().toString(), QStringLiteral("cm"));
            units->setCurrentIndex(0);
            dlg.accept();
        }
        PrintDialog dlg(&w, s);
        QCOMPARE(dlg.findChild<QComboBox*>(QStringLiteral("printUnits"))->currentText(), QStringLiteral("Pouces"));
        QCOMPARE(spin(dlg, "printWidth")->value(), 10.);
    }

    // Exporter sous : un JPG est progressif à toutes les qualités (PhotoCraft #13724)
    void exportAsProgressive()
    {
        MainWindow w;
        Session* s = w.newDocument(64, 48, true)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 30, 48}, {200, 60, 20, 255});
        s->commit(QStringLiteral("Couleur"));
        ExportAsDialog dlg(&w, s);
        auto* format = dlg.findChild<QComboBox*>(QStringLiteral("exportFormat"));
        format->setCurrentIndex(format->findData(QStringLiteral("jpg")));
        auto* quality = dlg.findChild<QSpinBox*>(QStringLiteral("exportQuality"));
        QVERIFY(quality);
        for (int q = 1; q <= 7; ++q) {
            quality->setValue(q);
            const QByteArray bytes = dlg.encoded(1);
            // Les segments jusqu'au début de l'image : SOF2, jamais SOF0
            int frame = 0;
            for (qsizetype i = 2; i + 4 <= bytes.size() && uchar(bytes[i]) == 0xff && uchar(bytes[i + 1]) != 0xda; i += 2 + (uchar(bytes[i + 2]) << 8 | uchar(bytes[i + 3])))
                if (const int m = uchar(bytes[i + 1]); m >= 0xc0 && m <= 0xc2) frame = m;
            QCOMPARE(frame, 0xc2);
        }
    }

    // Une étape Remplir en Fondu prend l'opacité en pour-cent entiers (PhotoCraft #17480)
    void dissolveFillStep()
    {
        MainWindow w;
        Session* s = w.newDocument(64, 64, true)->session();
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        panel->askContinue = [](const QString&) { return false; };
        using Op = img::atn::Op;
        const auto filled = [&](img::BlendMode mode, double opacity) {
            img::ActionStep step;
            step.command = "edit.fill";
            step.values = {img::atn::value(Op{.kind = Op::Kind::Fill, .v = {double('k'), opacity, double(mode), 0}})};
            panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "A", .steps = {step}}}}});
            const int before = s->history().index();
            panel->playAction(0, 0);
            const QImage out = s->render().copy();
            if (s->history().index() != before) s->undo();
            return out;
        };
        const QImage half = filled(img::BlendMode::Dissolve, 50), next = filled(img::BlendMode::Dissolve, 51);
        QVERIFY(half != next);
        QCOMPARE(filled(img::BlendMode::Dissolve, 50.4), half);
        QCOMPARE(filled(img::BlendMode::Dissolve, 50.6), next);
        // Les autres modes gardent la fraction
        QVERIFY(filled(img::BlendMode::Normal, 50.4) != filled(img::BlendMode::Normal, 50));
    }

    // Une étape Niveaux de gris qui aplatit agit aussi sur un document déjà en niveaux de gris (PhotoCraft #23494)
    void grayscaleStepFlattens()
    {
        MainWindow w;
        Session* s = w.newDocument(32, 32, true)->session();
        QSettings().setValue(QStringLiteral("color/skipDiscard"), true); // la question des couleurs
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("color/skipDiscard")); });
        w.command(QStringLiteral("image.mode.grayscale"))->trigger();
        QCOMPARE(s->doc().color.format.mode, img::ColorMode::Grayscale);
        s->addLayer();
        QCOMPARE(s->doc().layerCount(), 2);
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        panel->askContinue = [](const QString&) { return false; };
        img::ActionStep step;
        step.command = "image.mode.grayscale";
        step.values = {img::atn::kModeFlatten};
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "A", .steps = {step}}}}});
        const int before = s->history().index();
        panel->playAction(0, 0);
        QCOMPARE(s->doc().layerCount(), 1);
        QCOMPARE(s->history().index(), before + 1);
    }
};

static const UiTestsIn<UiTest404Fichiers> registered;

#include "test_404_fichiers.moc"

#include "common.h"

#include "adjustdialogs.h"
#include "brushsettingspanel.h"
#include "camerarawdialog.h"
#include "contentawarefilldialog.h"
#include "core/acv.h"
#include "core/alv.h"
#include "core/hdt.h"
#include "fieldcalc.h"
#include "kys.h"
#include "scaledslider.h"
#include "selectmaskdialog.h"
#include "shortcutsdialog.h"
#include "taskspacekeys.h"
#include "unitspin.h"

// Champs numériques, curseurs, sauvegardes et raccourcis : suites du lot de décembre
class UiTest440Fichiers : public UiTests {
    Q_OBJECT

    static QTreeWidgetItem* row(QTreeWidget* tree, const QStringList& path)
    {
        QTreeWidgetItem* at = tree->invisibleRootItem();
        for (const QString& name : path) {
            QTreeWidgetItem* next = nullptr;
            for (int i = 0; i < at->childCount() && !next; ++i)
                if (at->child(i)->text(0) == name && (name != path.last() || path.size() == 1 || at->child(i)->childCount() == 0)) next = at->child(i);
            if (!next) return nullptr;
            at = next;
        }
        return at;
    }
    static void inShortcuts(MainWindow& w, const std::function<void(QDialog*, QComboBox*, QTreeWidget*)>& run)
    {
        bool ran = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            run(dlg, dlg->findChild<QComboBox*>(QStringLiteral("shortcutsKind")), dlg->findChild<QTreeWidget*>(QStringLiteral("shortcutsTree")));
            ran = true;
        });
        w.command(QStringLiteral("edit.keyboardShortcuts"))->trigger();
        QVERIFY(ran);
    }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // Le premier nombre d'un calcul peut dépasser la limite du champ : la plage compte à la validation (PhotoCraft #2252)
    void calculationsStartPastTheLimit()
    {
        FieldCalc::install();
        QWidget box;
        QHBoxLayout row(&box);
        QSpinBox whole;
        whole.setRange(0, 1000);
        QDoubleSpinBox real;
        real.setRange(-100, 1000);
        real.setDecimals(2);
        UnitSpin length(2);
        length.setRange(0, 1000);
        length.setUnit(0);
        WholeFilterField filter;
        filter.setRange(1, 100);
        filter.setProperty("rangeAlert", QStringLiteral("Essai"));
        for (QWidget* f : {static_cast<QWidget*>(&whole), static_cast<QWidget*>(&real), static_cast<QWidget*>(&length), static_cast<QWidget*>(&filter)}) row.addWidget(f);
        box.show();
        QVERIFY(QTest::qWaitForWindowActive(&box));
        int alerts = 0;
        const auto typed = [&](auto& field, const char* text, Qt::Key end = Qt::Key_Return) {
            field.setLocale(QLocale(QLocale::English, QLocale::UnitedStates));
            field.setValue(7);
            field.setFocus();
            field.selectAll();
            QTest::keyClicks(&field, QString::fromLatin1(text));
            QTimer watch;
            QObject::connect(&watch, &QTimer::timeout, &box, [&] {
                if (auto* told = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    ++alerts;
                    told->accept();
                }
            });
            watch.start(10);
            QTest::keyClick(&field, end);
            QTest::qWait(40);
            return double(field.value());
        };
        QCOMPARE(typed(whole, "1920/2"), 960.0);
        QCOMPARE(typed(whole, "1920/2", Qt::Key_Tab), 960.0);
        QCOMPARE(typed(whole, "1920"), 1000.0); // seul, il prend la limite
        QCOMPARE(typed(whole, "12.5*2"), 25.0);
        QCOMPARE(typed(whole, "-5"), 5.0); // un champ sans valeur négative refuse le signe
        QCOMPARE(typed(real, "1920/2"), 960.0);
        QCOMPARE(typed(real, "-500/10"), -50.0);
        QCOMPARE(typed(real, "1.239*100"), 123.9);
        QCOMPARE(typed(length, "1920/2"), 960.0);
        QCOMPARE(typed(length, "1920"), 1000.0);
        QCOMPARE(alerts, 0);
        QCOMPARE(typed(filter, "1920/20"), 96.0);
        QCOMPARE(alerts, 0);
        QCOMPARE(typed(filter, "1920"), 100.0); // son alerte reste
        QCOMPARE(alerts, 1);
        QCOMPARE(typed(filter, "1920/2"), 100.0);
        QCOMPARE(alerts, 2);
        // La lettre d'accès d'un bouton lit la valeur du champ sans le quitter
        QPushButton ok(QStringLiteral("&OK"));
        row.addWidget(&ok);
        QTRY_VERIFY(ok.isVisible());
        box.activateWindow(); // les alertes fermées, la fenêtre n'est pas toujours rendue active
        QVERIFY(QTest::qWaitForWindowActive(&box));
        double read = 0;
        QObject::connect(&ok, &QPushButton::clicked, &box, [&] { read = whole.value(); });
        whole.setFocus();
        whole.selectAll();
        QTest::keyClicks(&whole, QStringLiteral("1920/2"));
        QCOMPARE(QApplication::focusWidget(), &whole);
        QTest::keyClick(&whole, Qt::Key_O, Qt::AltModifier);
        QTRY_COMPARE(read, 960.0);
    }

    // Maj + flèche avance de dix ; Ctrl + flèche d'un dixième, sans effet dans un champ entier (PhotoCraft #11825)
    void arrowSteps()
    {
        FieldCalc::install();
        QWidget box;
        QHBoxLayout row(&box);
        QSpinBox whole;
        whole.setRange(0, 1000);
        whole.setValue(32);
        QDoubleSpinBox real;
        real.setRange(-100, 1000);
        real.setDecimals(2);
        real.setValue(1.23);
        row.addWidget(&whole);
        row.addWidget(&real);
        box.show();
        QTest::keyClick(&whole, Qt::Key_Up, Qt::ShiftModifier);
        QCOMPARE(whole.value(), 42);
        QTest::keyClick(&whole, Qt::Key_Down, Qt::ControlModifier);
        QCOMPARE(whole.value(), 42);
        QTest::keyClick(&whole, Qt::Key_Down);
        QCOMPARE(whole.value(), 41);
        QTest::keyClick(&real, Qt::Key_Up, Qt::ControlModifier);
        QCOMPARE(real.value(), 1.3);
        QTest::keyClick(&real, Qt::Key_Down, Qt::ShiftModifier);
        QCOMPARE(real.value(), -8.7);
    }

    // Paramètres de forme : le double-clic d'un curseur remet la valeur d'une forme neuve (PhotoCraft #3099)
    void doubleClickBringsABrushSliderHome()
    {
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(40, 40, true);
        auto* panel = w.findChild<BrushSettingsPanel*>();
        QVERIFY(panel);
        auto* spin = panel->findChild<QSpinBox*>(QStringLiteral("tipRoundness"));
        QVERIFY(spin);
        QCOMPARE(spin->property("homeValue").toInt(), 100);
        QCOMPARE(panel->findChild<QSpinBox*>(QStringLiteral("dualSpacing"))->property("homeValue").toInt(), 25);
        auto* slider = spin->parentWidget()->findChild<ScaledSlider*>();
        QVERIFY(slider);
        spin->setValue(40);
        QCOMPARE(slider->value(), 40);
        QTest::mouseDClick(slider, Qt::LeftButton, {}, QPoint(2, slider->height() / 2));
        QTest::mouseRelease(slider, Qt::LeftButton, {}, QPoint(2, slider->height() / 2));
        QCOMPARE(spin->value(), 100);
    }

    // Un fichier de paramètres refusé pour sa taille dit cette taille et la limite (PhotoCraft #19829)
    void curveFilesNameTheirLimit()
    {
        QTemporaryDir dir;
        QString path;
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(20, 20, false);
        QString told;
        QTimer answers;
        connect(&answers, &QTimer::timeout, &w, [&] {
            QWidget* top = QApplication::activeModalWidget();
            if (auto* box = qobject_cast<QMessageBox*>(top)) {
                told = box->text();
                box->accept();
            } else if (auto* files = qobject_cast<QFileDialog*>(top)) {
                files->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))->setText(path);
                QMetaObject::invokeMethod(files, "accept", Qt::QueuedConnection);
            }
        });
        struct File {
            const char *command, *button, *names, *suffix;
            qint64 limit;
        };
        for (const File& f : {File{"image.adjustments.curves", "curvePresetLoad", "curvePreset", "pcrv", 1 << 20},
                              File{"image.adjustments.curves", "curvePresetLoad", "curvePreset", "acv", qint64(img::kMaxAcvBytes)},
                              File{"image.adjustments.levels", "levelsPresetLoad", "levelsPreset", "alv", qint64(img::kMaxAlvBytes)},
                              File{"image.adjustments.hdrToning", "hdrPresetLoad", "hdrPresets", "hdt", img::kMaxHdtBytes}}) {
            path = dir.filePath(QStringLiteral("Gros.") + QLatin1String(f.suffix));
            QFile big(path);
            QVERIFY(big.open(QIODevice::WriteOnly) && big.resize(f.limit + 5));
            big.close();
            told.clear();
            QTimer::singleShot(0, &w, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                const auto close = qScopeGuard([&] { dialog->reject(); });
                auto* names = dialog->findChild<QComboBox*>(QLatin1String(f.names));
                auto* load = dialog->findChild<QAction*>(QLatin1String(f.button));
                QVERIFY(names && load);
                const int chosen = names->currentIndex(), count = names->count();
                answers.start(20);
                load->trigger();
                answers.stop();
                QVERIFY(names->currentIndex() == chosen && names->count() == count);
            });
            w.command(QLatin1String(f.command))->trigger();
            QVERIFY2(told.contains(QLocale().toString(f.limit + 5)) && told.contains(QLocale().toString(f.limit)), qPrintable(told));
        }
        QString why;
        QVERIFY(!loadCameraRawXmp(QByteArray(4 * 1024 * 1024 + 1, ' '), {}, nullptr, &why));
        QVERIFY2(why.contains(QStringLiteral("4 Mio")), qPrintable(why));
    }

    // Raccourcis clavier › Espaces de travail : la touche donnée y vaut dans son espace seulement (PhotoCraft #25170)
    void taskspaceKeys()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(60, 40, true);
        inShortcuts(w, [&](QDialog* dlg, QComboBox* kind, QTreeWidget* tree) {
            auto* all = dlg->findChild<QCheckBox*>(QStringLiteral("shortcutsApplyToAll"));
            kind->setCurrentIndex(0);
            QVERIFY(all && !all->isVisible());
            kind->setCurrentIndex(3);
            QVERIFY(all->isVisible());
            auto* mask = row(tree, {"Sélectionner et masquer"});
            auto* hand = row(tree, {"Sélectionner et masquer", "Outils", "Outil Main"});
            auto* views = row(tree, {"Sélectionner et masquer", "Propriétés et options d'outil", "Noir et blanc"});
            auto* tint = row(tree, {"Remplissage d'après le contenu", "Propriétés et options d'outil", "Masquer la zone d'échantillonnage"});
            QVERIFY(mask && !mask->isHidden() && hand && views && tint);
            QCOMPARE(hand->text(1), QStringLiteral("H"));
            hand->setText(1, QStringLiteral("Ctrl+K")); // un outil ne prend qu'une lettre
            QCOMPARE(hand->text(1), QStringLiteral("H"));
            hand->setText(1, QStringLiteral("K"));
            const QString told = dlg->findChild<QLabel*>(QStringLiteral("shortcutWarning"))->text();
            QVERIFY2(told.contains(QStringLiteral("Sélectionner et masquer > Noir et blanc")) && !told.contains(QStringLiteral("Cadre")), qPrintable(told));
            dlg->findChild<QPushButton*>(QStringLiteral("shortcutAccept"))->click();
            QCOMPARE(views->text(1), QString());
            // G est au Dégradé dans la barre d'outils : libre ici, prise sans question
            row(tree, {"Remplissage d'après le contenu", "Outils", "Outil Brosse d'échantillonnage"})->setText(1, QStringLiteral("G"));
            QVERIFY(!dlg->findChild<QWidget*>(QStringLiteral("shortcutPending"))->isVisible());
            row(tree, {"Remplissage d'après le contenu", "Propriétés et options d'outil", "Mode suivant de l'outil"})->setText(1, QStringLiteral("5"));
            dlg->accept();
        });
        QCOMPARE(QSettings().value(QStringLiteral("shortcuts/selectMask.hand")).toString(), QStringLiteral("K"));
        QCOMPARE(QSettings().value(QStringLiteral("shortcuts/maskView.black_and_white"), QStringLiteral("?")).toString(), QString());
        QVERIFY(!QSettings().contains(QStringLiteral("shortcuts/fill.hand")));
        QCOMPARE(toolKey(Tool::Hand), 'H');
        QCOMPARE(taskspaces::Keymap("fill").shown("fill.hand"), QStringLiteral("H"));

        Session* s = w.currentSession();
        s->selectAll();
        SelectMaskDialog mask(nullptr, s, false);
        const auto view = mask.view();
        QTest::keyClick(&mask, Qt::Key_H);
        QVERIFY(mask.tool() != SelectMaskDialog::Tool::Hand);
        QTest::keyClick(&mask, Qt::Key_K);
        QCOMPARE(mask.tool(), SelectMaskDialog::Tool::Hand);
        QCOMPARE(mask.view(), view);
        QTest::keyClick(&mask, Qt::Key_W);
        const auto first = mask.tool();
        QTest::keyClick(&mask, Qt::Key_W, Qt::ShiftModifier);
        QVERIFY(mask.tool() != first && mask.tool() != SelectMaskDialog::Tool::Hand);
        QTest::keyClick(&mask, Qt::Key_B, Qt::ShiftModifier); // Maj sans touche à elle
        QCOMPARE(mask.tool(), SelectMaskDialog::Tool::Brush);
        ContentAwareFillDialog fill(nullptr, s);
        QTest::keyClick(&fill, Qt::Key_H);
        QCOMPARE(fill.tool(), ContentAwareFillDialog::Tool::Hand);
        QTest::keyClick(&fill, Qt::Key_B);
        QCOMPARE(fill.tool(), ContentAwareFillDialog::Tool::Hand);
        QTest::keyClick(&fill, Qt::Key_G);
        QCOMPARE(fill.tool(), ContentAwareFillDialog::Tool::Brush);
        QTest::keyClick(&fill, Qt::Key_H, Qt::ControlModifier);
        QVERIFY(fill.tintHidden());

        // Un fichier .kys ne nomme pas ces touches
        ShortcutEntry own{QStringLiteral("selectMask.hand"), QStringLiteral("a/b"), QStringLiteral("Main"), QStringLiteral("H"), QStringLiteral("K")};
        own.scope = QStringLiteral("selectMask");
        QVERIFY(!kys::write(QStringLiteral("Essai"), {own}).data.contains("selectMask"));
    }

    // « Appliquer à toutes les commandes » : la touche d'un outil va au même outil de chaque espace (PhotoCraft #25170)
    void toolKeysGoToTheTaskspaces()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto hand = [](QTreeWidget* tree) {
            for (int i = 0; i < tree->topLevelItemCount(); ++i)
                if (tree->topLevelItem(i)->text(0) == toolName(Tool::Hand)) return tree->topLevelItem(i);
            return static_cast<QTreeWidgetItem*>(nullptr);
        };
        inShortcuts(w, [&](QDialog* dlg, QComboBox* kind, QTreeWidget* tree) {
            kind->setCurrentIndex(2);
            QVERIFY(hand(tree));
            hand(tree)->setText(1, QStringLiteral("N")); // sans la case : la barre d'outils seule
            QCOMPARE(row(tree, {"Sélectionner et masquer", "Outils", "Outil Main"})->text(1), QStringLiteral("H"));
            dlg->findChild<QCheckBox*>(QStringLiteral("shortcutsApplyToAll"))->setChecked(true);
            dlg->reject();
        });
        inShortcuts(w, [&](QDialog* dlg, QComboBox* kind, QTreeWidget* tree) {
            kind->setCurrentIndex(2);
            QVERIFY(dlg->findChild<QCheckBox*>(QStringLiteral("shortcutsApplyToAll"))->isChecked()); // gardée après Annuler
            hand(tree)->setText(1, QStringLiteral("K"));
            const QString told = dlg->findChild<QLabel*>(QStringLiteral("shortcutWarning"))->text();
            QVERIFY2(told.contains(QStringLiteral("- Espaces de travail > Sélectionner et masquer > Noir et blanc")), qPrintable(told));
            dlg->findChild<QPushButton*>(QStringLiteral("shortcutAccept"))->click();
            QCOMPARE(row(tree, {"Sélectionner et masquer", "Outils", "Outil Main"})->text(1), QStringLiteral("K"));
            QCOMPARE(row(tree, {"Remplissage d'après le contenu", "Outils", "Outil Main"})->text(1), QStringLiteral("K"));
            QCOMPARE(row(tree, {"Sélectionner et masquer", "Outils", "Outil Zoom"})->text(1), QStringLiteral("Z"));
            QCOMPARE(row(tree, {"Sélectionner et masquer", "Propriétés et options d'outil", "Noir et blanc"})->text(1), QString());
            // Une seule annulation rend tout
            dlg->findChild<QPushButton*>(QStringLiteral("shortcutUndo"))->click();
            QCOMPARE(row(tree, {"Sélectionner et masquer", "Outils", "Outil Main"})->text(1), QStringLiteral("H"));
            QCOMPARE(row(tree, {"Sélectionner et masquer", "Propriétés et options d'outil", "Noir et blanc"})->text(1), QStringLiteral("K"));
            dlg->reject();
        });
    }
};

static const UiTestsIn<UiTest440Fichiers> registered;
#include "test_440_fichiers.moc"

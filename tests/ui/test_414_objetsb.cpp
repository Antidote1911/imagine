#include "common.h"

// Règles reprises de PhotoCraft : espaces de travail supprimés
class UiTest414ObjetsB : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }

private slots:
    // Un espace prédéfini supprimé : absent des menus à personnaliser, et des raccourcis sauf s'il a une touche ; son nom reste
    // pris ; il oublie sa barre d'outils et sa barre d'options, revient aussitôt, et une remise à zéro ne le rend pas
    // (PhotoCraft #26020)
    void deletedWorkspaceTraces()
    {
        const auto forget = qScopeGuard([] {
            for (const char* k : {"workspace", "menus", "shortcuts", "window/docks", "window/icons", "window/iconColumns"}) QSettings().remove(QLatin1String(k));
        });
        MainWindow w;
        QVERIFY(shown(w));
        QAction* motion = w.command(QStringLiteral("window.workspace.motion"));
        const QString name = motion->text().remove(QLatin1Char('&'));
        // Le nombre de lignes à ce nom, dans Raccourcis clavier puis dans Menus
        const auto rows = [&name](MainWindow& w) {
            std::pair<int, int> found{-1, -1};
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                const auto count = [&](QTreeWidget* tree) { return tree ? int(tree->findItems(name, Qt::MatchExactly | Qt::MatchRecursive).size()) : -1; };
                found = {count(dlg->findChild<QTreeWidget*>(QStringLiteral("shortcutsTree"))), count(dlg->findChild<QTreeWidget*>(QStringLiteral("menusTree")))};
                dlg->reject();
            });
            w.command(QStringLiteral("edit.menus"))->trigger();
            return found;
        };
        QCOMPARE(rows(w), (std::pair{1, 1}));
        QSettings s;
        s.setValue(QStringLiteral("workspace/ownToolbars"), QVariantMap{{QStringLiteral("motion"), QVariantMap{}}, {QStringLiteral("painting"), QVariantMap{}}});
        s.setValue(QStringLiteral("workspace/optionsHidden"), QStringList{QStringLiteral("motion"), QStringLiteral("painting")});
        QVERIFY(w.deleteWorkspace(QStringLiteral("motion")));
        QVERIFY(!motion->isVisible());
        QCOMPARE(s.value(QStringLiteral("workspace/ownToolbars")).toMap().keys(), QStringList{QStringLiteral("painting")});
        QCOMPARE(s.value(QStringLiteral("workspace/optionsHidden")).toStringList(), QStringList{QStringLiteral("painting")});
        QCOMPARE(rows(w), (std::pair{0, 0}));
        // Nouvel espace : ni son nom ni celui d'un autre prédéfini
        std::vector<bool> taken;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            const auto* ok = dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            for (const QString& typed : {QStringLiteral(" MOTION"), name.toUpper(), QStringLiteral("Peinture"), QStringLiteral("  "), QStringLiteral("À moi")}) {
                dlg->findChild<QLineEdit*>(QStringLiteral("workspaceName"))->setText(typed);
                taken.push_back(!ok->isEnabled());
            }
            dlg->reject();
        });
        w.command(QStringLiteral("workspace.new"))->trigger();
        QCOMPARE(taken, (std::vector<bool>{true, true, true, true, false}));
        s.setValue(QStringLiteral("filter/essai"), 1);
        resetSavedSettings(); // sans nom d'organisation, QSettings se dit en erreur
        QVERIFY(!s.contains(QStringLiteral("filter/essai")));
        QCOMPARE(s.value(QStringLiteral("workspace/deletedBuiltin")).toStringList(), QStringList{QStringLiteral("motion")});
        // Restaurer : le menu suit avant que Préférences ne se ferme
        bool back = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            auto* button = dlg ? dlg->findChild<QPushButton*>(QStringLiteral("prefsRestoreWorkspaces")) : nullptr;
            QTimer::singleShot(0, &w, [] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
            });
            if (button) button->click();
            back = motion->isVisible();
            if (dlg) dlg->reject();
        });
        w.command(QStringLiteral("edit.preferences.workspace"))->trigger();
        QVERIFY(back && motion->isEnabled());
        QCOMPARE(rows(w), (std::pair{1, 1}));
        // Au lancement suivant, avec une touche : dans Raccourcis clavier seulement
        s.setValue(QStringLiteral("shortcuts/window.workspace.motion"), QStringLiteral("Ctrl+Alt+Shift+F9"));
        QVERIFY(w.deleteWorkspace(QStringLiteral("motion")));
        MainWindow next;
        QVERIFY(shown(next));
        QCOMPARE(rows(next), (std::pair{1, 0}));
    }
};
static const UiTestsIn<UiTest414ObjetsB> registered;
#include "test_414_objetsb.moc"

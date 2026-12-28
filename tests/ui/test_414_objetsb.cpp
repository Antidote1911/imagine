#include "common.h"

// Règles reprises de PhotoCraft : espaces de travail supprimés, répartition enregistrée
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

    // Les boutons de répartition de la barre d'options passent par les commandes du menu : les actions les enregistrent, un
    // fichier .atn les garde, et elles se rejouent
    void distributeButtonsRecorded()
    {
        MainWindow w;
        w.resize(1700, 900);
        QVERIFY(shown(w));
        Session* s = w.newDocument(300, 200, false)->session();
        img::Document& d = s->doc();
        std::vector<int> made;
        for (const auto [x, y] : {std::pair{10, 10}, std::pair{40, 100}, std::pair{200, 150}}) {
            s->addLayer();
            d.activeLayer()->pixels.fillRect({x, y, 10, 10}, {200, 0, 0, 255});
            s->commit(QStringLiteral("Carré"));
            made.push_back(d.active());
        }
        s->setActiveLayer(made[0]);
        s->selectLayerRange(made[2], made);
        w.setTool(Tool::Move);
        const auto button = [&](int i) { return w.findChild<QToolButton*>(QStringLiteral("moveAlign%1").arg(6 + i)); };
        QTRY_VERIFY(button(3)->isEnabled());
        const auto middle = [&] { const img::Rect r = img::contentBounds(d.layer(made[1])); return QPoint(r.x, r.y); };
        auto* actions = w.actionsPanel();
        const auto saved = actions->sets();
        const auto restore = qScopeGuard([&] { actions->stop(); actions->setSets(saved); });
        actions->setSets({img::ActionSet{"Essai", {img::Action{.name = "Répartir"}}}});
        actions->select({0, 0, -1});
        actions->startRecording();
        for (int i = 0; i < 6; ++i) {
            button(i)->click();
            QCOMPARE(middle(), i < 3 ? QPoint(40, 80) : QPoint(105, 100));
            s->undo();
        }
        actions->stop();
        img::atn::Report out, in;
        const auto back = img::atn::read(img::atn::write(actions->sets(), out), in);
        QVERIFY(out.own.empty() && back.size() == 1 && back[0].actions.size() == 1);
        std::vector<img::ActionStep> steps;
        for (const img::ActionStep& step : back[0].actions[0].steps)
            if (step.command.starts_with("layer.distribute.")) steps.push_back(step);
        const char* names[] = {"topEdges", "verticalCenters", "bottomEdges", "leftEdges", "horizontalCenters", "rightEdges"};
        QCOMPARE(steps.size(), size_t(6));
        for (size_t i = 0; i < 6; ++i) QCOMPARE(steps[i].command, std::string("layer.distribute.") + names[i]);
        QVERIFY(actions->playSteps({steps[3]}));
        QCOMPARE(middle(), QPoint(105, 100));
    }

    // L'aperçu d'un recadrage ne porte pas le nom de l'épreuve (PhotoCraft #27962)
    void proofNameDuringCrop()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(100, 80, true);
        auto* tabs = w.findChild<QTabWidget*>();
        const auto title = [&] { return tabs->tabText(tabs->currentIndex()); };
        w.command(QStringLiteral("view.proofSetup.workingCyanPlate"))->trigger();
        QVERIFY(title().contains(QStringLiteral("/Cyan)")));
        w.setTool(Tool::Crop);
        auto& crop = w.tools().crop;
        const CropSettings kept = crop;
        const auto restore = qScopeGuard([&] { crop = kept; });
        crop.ratio = CropSettings::Size;
        crop.width = {50, 0};
        crop.height = {40, 0};
        c->refitCrop();
        QVERIFY(c->cropPending());
        QTRY_VERIFY2(!title().contains(QStringLiteral("Cyan")), qPrintable(title()));
        c->cancelCrop();
        QTRY_VERIFY(title().contains(QStringLiteral("/Cyan)")));
    }

    // Repères d'après une forme, tous déjà posés : aucun de plus, mais l'étape vient (PhotoCraft #30850)
    void shapeGuidesTwice()
    {
        MainWindow w;
        Session* s = w.newDocument(100, 100, true)->session();
        img::Path path;
        img::Subpath sub;
        sub.closed = true;
        for (const auto [x, y] : {std::pair{20., 30.}, std::pair{80., 30.}, std::pair{80., 70.}, std::pair{20., 70.}})
            sub.knots.push_back({.anchor = {x, y}, .in = {x, y}, .out = {x, y}});
        path.subpaths = {sub};
        QVERIFY(s->newShapeLayer(path, {}, QStringLiteral("Forme"), std::nullopt, QStringLiteral("Forme")) >= 0);
        QAction* guides = w.command(QStringLiteral("view.newGuidesFromShape"));
        QTRY_VERIFY(guides->isEnabled());
        const int before = s->history().count();
        for (int i = 1; i <= 2; ++i) {
            guides->trigger();
            QCOMPARE(int(s->doc().guides.size()), 4);
            QCOMPARE(s->history().count(), before + i);
        }
    }
};
static const UiTestsIn<UiTest414ObjetsB> registered;
#include "test_414_objetsb.moc"

#include "common.h"

#include "actionspanel.h"
#include "panelicons.h"
#include "patternpicker.h"
#include "preferences.h"
#include "stylepicker.h"

#include <DockAreaTitleBar.h>
#include <FloatingDockContainer.h>

class UiTest450ObjetsA : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.resize(1500, 1000);
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }

    static ads::CDockWidget* dockOf(MainWindow& w, const char* id) { return w.findChild<ads::CDockManager*>()->findDockWidget(QLatin1String(id)); }

    // Le clic droit sur target, et la ligne pick du menu qu'il ouvre
    static QStringList menuRows(QWidget* target, QPoint at, const QString& pick = {})
    {
        QStringList rows;
        QTimer::singleShot(0, target, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if (!menu) return;
            for (QAction* a : menu->actions()) {
                if (a->isSeparator()) continue;
                rows << a->text();
                if (rows.last() == pick) menu->setActiveAction(a);
            }
            QTest::keyClick(menu, pick.isEmpty() ? Qt::Key_Escape : Qt::Key_Return);
            if (QApplication::activePopupWidget() == menu) menu->close();
        });
        QContextMenuEvent e(QContextMenuEvent::Mouse, at, target->mapToGlobal(at));
        QApplication::sendEvent(target, &e);
        QCoreApplication::processEvents();
        return rows;
    }

    static QToolButton* iconOf(PanelIcons* column, const char* id)
    {
        for (auto* b : column->findChildren<QToolButton*>())
            if (b->accessibleName() == column->title(QLatin1String(id)) && !b->isHidden()) return b;
        return nullptr;
    }

    static QStringList titles(const QTreeWidget& list)
    {
        QStringList out;
        for (int i = 0; i < list.topLevelItemCount(); ++i) out << list.topLevelItem(i)->text(0);
        return out;
    }

private slots:
    // Panneau Motifs : « Créer un groupe » en fait un, vide, que garde la bibliothèque ; il se renomme, reçoit un motif et se
    // supprime, et un groupe vidé reste (PhotoCraft #10656)
    void patternGroups450()
    {
        auto& lib = PatternLibrary::instance();
        lib.reset();
        const auto restore = qScopeGuard([&] { lib.reset(); });
        QSignalSpy errors(&lib, &PatternLibrary::storageError);
        MainWindow w;
        QVERIFY(shown(w));
        w.showPanel(QStringLiteral("patterns"));
        auto* list = dockOf(w, "patterns")->findChild<PatternPicker*>();
        QVERIFY(list);
        auto* create = dockOf(w, "patterns")->findChild<QToolButton*>(QStringLiteral("presetNewGroup"));
        QVERIFY(create && create->toolTip() == QStringLiteral("Créer un groupe"));
        const QStringList before = titles(*list);
        create->click();
        create->click();
        QCOMPARE(titles(*list), before + (QStringList{QStringLiteral("Groupe"), QStringLiteral("Groupe 1")}));
        const int last = int(before.size()) + 1;
        QCOMPARE(list->selectedGroup(), last);
        lib.reload();
        QCOMPARE(titles(*list).mid(before.size()), (QStringList{QStringLiteral("Groupe"), QStringLiteral("Groupe 1")}));

        // Un nom déjà pris est numéroté ; un motif ajouté va dans le groupe donné
        QVERIFY(lib.renameGroup(last, QStringLiteral("Étoffes")));
        QVERIFY(lib.renameGroup(last - 1, QStringLiteral("Étoffes")));
        QCOMPARE(titles(*list).mid(before.size()), (QStringList{QStringLiteral("Étoffes 2"), QStringLiteral("Étoffes")}));
        QVERIFY(!lib.add({"Lin", 1, 1, {50, 20, 10, 255}}, {}, last).empty());
        QCOMPARE(lib.groups().back().items.size(), size_t(1));
        lib.reload();
        QCOMPARE(lib.groups().back().name, std::string("Étoffes"));
        QCOMPARE(lib.groups().back().items.front().name, std::string("Lin"));
        QVERIFY(lib.groups()[size_t(last) - 1].items.empty());
        // Sans groupe donné : « Mes motifs »
        lib.add({"Laine", 1, 1, {50, 20, 10, 255}});
        QCOMPARE(lib.groups().back().name, std::string("Mes motifs"));

        // Le motif ôté, son groupe reste
        lib.remove(int(lib.names().indexOf(QStringLiteral("Lin"))));
        lib.reload();
        QVERIFY(titles(*list).contains(QStringLiteral("Étoffes")));
        // Suppr sur un groupe vide l'ôte sans question
        const int groups = list->topLevelItemCount();
        list->setCurrentItem(list->topLevelItem(last));
        QCOMPARE(list->selectedGroup(), last);
        list->deleteSelected();
        QCOMPARE(list->topLevelItemCount(), groups - 1);
        QVERIFY(!titles(*list).contains(QStringLiteral("Étoffes")));
        // Plein, il demande
        list->setCurrentItem(list->topLevelItem(0));
        QString asked;
        for (const bool yes : {false, true}) {
            QTimer::singleShot(0, this, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                asked = box->text();
                box->button(yes ? QMessageBox::Yes : QMessageBox::No)->click();
            });
            list->deleteSelected();
            QCOMPARE(list->topLevelItemCount(), groups - 1 - int(yes));
        }
        QCOMPARE(asked, QStringLiteral("Supprimer le groupe « %1 » et ses motifs ?").arg(before.front()));
        QCOMPARE(errors.count(), 0);
    }
};

static const UiTestsIn<UiTest450ObjetsA> registered;
#include "test_450_objetsa.moc"

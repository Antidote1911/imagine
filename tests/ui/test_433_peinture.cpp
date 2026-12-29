#include "common.h"

#include "mainwindow_p.h"

#include "adjustdialogs.h"
#include "documentarea.h"
#include "optionsbar.h"
#include "panelicons.h"

#include <DockAreaTitleBar.h>

// Règles reprises de PhotoCraft : menus des fenêtres flottantes, des onglets de panneaux et des colonnes d'icônes, rangées sous les documents,
// « Conserver la luminosité » retenu, barre du Pinceau de réglage
class UiTest433Peinture : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.resize(1500, 1000);
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }

    static ads::CDockWidget* dockOf(MainWindow& w, const char* id) { return w.findChild<ads::CDockManager*>()->findDockWidget(QLatin1String(id)); }

    // Les lignes du menu ouvert par un clic droit sur target ; la ligne pick est lancée une fois le menu fermé, before juste avant elle
    static QStringList menuRows(QWidget* target, QPoint at, const QString& pick = {}, const std::function<void()>& before = {})
    {
        QStringList rows;
        QTimer::singleShot(0, target, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if (!menu) return;
            for (QAction* a : menu->actions()) {
                if (a->isSeparator()) continue;
                rows << a->text().section(QLatin1Char('\t'), 0, 0);
                if (rows.last() == pick) menu->setActiveAction(a);
            }
            if (before) before();
            QTest::keyClick(menu, pick.isEmpty() ? Qt::Key_Escape : Qt::Key_Return);
            if (QApplication::activePopupWidget() == menu) menu->close();
        });
        QContextMenuEvent e(QContextMenuEvent::Mouse, at, target->mapToGlobal(at));
        QApplication::sendEvent(target, &e);
        QCoreApplication::processEvents(); // sans menu, l'attente finit ici
        return rows;
    }

    static QStringList tabRows(bool front, bool column)
    {
        QStringList rows{QStringLiteral("Fermer"), QStringLiteral("Fermer le groupe d'onglets")};
        if (front) rows << QStringLiteral("Réduire");
        if (column) rows << QStringLiteral("Réduire en icônes");
        return rows << QStringLiteral("Réduire automatiquement les panneaux d'icônes") << QStringLiteral("Afficher automatiquement les panneaux masqués")
                    << QStringLiteral("Options d'interface…");
    }

private slots:
    // Balance des couleurs : « Conserver la luminosité » confirmé sert à la boîte et aux calques suivants, pas celui d'une boîte annulée
    void colorBalanceKeepsLuminosityChoice()
    {
        const auto forget = qScopeGuard([kept = colorBalanceKeepsLuminosity] { colorBalanceKeepsLuminosity = kept; });
        colorBalanceKeepsLuminosity.reset();
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(100, 80, true);
        Session* s = w.currentSession();
        const auto box = [&](bool keep, bool ok) {
            std::optional<bool> was;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                if (auto* check = dlg->findChild<QCheckBox*>(QStringLiteral("colorBalanceLuminosity"))) {
                    was = check->isChecked();
                    check->setChecked(keep);
                }
                ok ? dlg->accept() : dlg->reject();
            });
            w.command(QStringLiteral("image.adjustments.colorBalance"))->trigger();
            return was;
        };
        QCOMPARE(box(false, false), std::optional(true));
        QCOMPARE(box(false, true), std::optional(true)); // l'annulée n'a rien retenu
        QCOMPARE(box(false, true), std::optional(false));
        const auto add = [&] {
            w.panel(QStringLiteral("adjustments"))->findChild<QToolButton*>(QStringLiteral("adjust-%1").arg(int(img::Adjustment::Kind::ColorBalance)))->click();
            return s->doc().activeLayer()->adjustment->preserveLuminosity;
        };
        QVERIFY(!add());
        QCheckBox* keep = nullptr;
        QTRY_VERIFY((keep = w.propertiesPanel()->findChild<QCheckBox*>(QStringLiteral("colorBalanceLuminosity"))));
        QVERIFY(!keep->isChecked());
        keep->click(); // dans Propriétés
        QVERIFY(add());
        s->setUnsaved(false);
    }

    // Barre des tâches du Pinceau de réglage : « Appliquer à l'objet », en toutes lettres (PhotoCraft #17621)
    void adjustmentTaskBarNamesTheObjectButton()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(160, 80, true);
        w.setTool(Tool::AdjustmentBrush);
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("adjustmentBrush"));
        auto* object = w.taskBar()->findChild<QToolButton*>(QStringLiteral("adjustmentTaskObject"));
        QVERIFY(object);
        QCOMPARE(object->text(), QStringLiteral("Appliquer à l'objet"));
        QVERIFY(object->toolButtonStyle() != Qt::ToolButtonIconOnly && object->width() > 60);
        object->click();
        QVERIFY(w.tools().adjustmentBrush.chooseObject);
        QVERIFY(w.findChild<QToolButton*>(QStringLiteral("adjustmentBrushChooseObject"))->isChecked());
    }
};

static const UiTestsIn<UiTest433Peinture> registered;
#include "test_433_peinture.moc"

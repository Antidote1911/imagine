#include "common.h"

// Règles reprises de PhotoCraft : polices récentes, lignes d'alignement d'une transformation, outils vectoriels sur la grille de
// pixels, pourcentages d'une disposition de repères par plan de travail
class UiTest407ObjetsB : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }
    static void send(CanvasWidget* c, QEvent::Type type, QPointF doc, Qt::KeyboardModifiers mods = Qt::NoModifier)
    {
        const QPointF p = c->fromDoc(doc);
        QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
        QApplication::sendEvent(c, &e);
    }

private slots:
    // Un pourcentage tapé le reste, et chaque plan de travail prend la part de sa propre taille
    void guidePercentPerBoard()
    {
        const auto forget = qScopeGuard([] { QSettings().remove(QStringLiteral("dialogs/guideLayout")); });
        QSettings().remove(QStringLiteral("dialogs/guideLayout"));
        MainWindow w;
        const auto unit = qScopeGuard([&w] { w.setRulerUnit(0); });
        w.setRulerUnit(0);
        Session* s = w.newDocument(400, 200, true)->session();
        const int a = s->makeArtboard(QRect(0, 0, 80, 100), QStringLiteral("A"), {});
        const uint64_t first = s->doc().layer(a).uid;
        s->makeArtboard(QRect(200, 0, 140, 60), QStringLiteral("B"), {});
        for (int i = 0; i < s->doc().layerCount(); ++i)
            if (s->doc().layer(i).uid == first) s->doc().setLayerSelected(i, true);
        const auto open = [&](const std::function<void(QDialog*, QDoubleSpinBox*)>& act) {
            QTimer::singleShot(0, &w, [act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { dlg->accept(); });
                act(dlg, dlg->findChild<QDoubleSpinBox*>(QStringLiteral("columnsSize")));
            });
            w.command(QStringLiteral("view.newGuideLayout"))->trigger();
        };
        open([&](QDialog* dlg, QDoubleSpinBox* width) {
            dlg->findChild<QComboBox*>(QStringLiteral("guideTarget"))->setCurrentIndex(1);
            dlg->findChild<QSpinBox*>(QStringLiteral("columnsCount"))->setValue(1);
            dlg->findChild<QCheckBox*>(QStringLiteral("centerColumns"))->setChecked(true);
            auto* edit = width->findChild<QLineEdit*>();
            dlg->activateWindow();
            QVERIFY(QTest::qWaitForWindowActive(dlg));
            edit->setFocus();
            edit->selectAll();
            QTest::keyClicks(edit, QStringLiteral("50%"));
            QTest::keyClick(edit, Qt::Key_Tab);
            QCOMPARE(width->suffix(), QStringLiteral(" %"));
            QCOMPARE(QLocale().toDouble(width->cleanText()), 50.0);
        });
        std::vector<double> at;
        for (const img::Guide& g : s->doc().guides) at.push_back(g.position);
        std::ranges::sort(at);
        QCOMPARE(at, (std::vector<double>{20, 60, 235, 305}));
        s->setGuides({}, QStringLiteral("Effacer"));
        open([&](QDialog* dlg, QDoubleSpinBox* width) {
            QCOMPARE(width->suffix(), QStringLiteral(" %"));
            QCOMPARE(QLocale().toDouble(width->cleanText()), 50.0);
            dlg->findChild<QComboBox*>(QStringLiteral("guideTarget"))->setCurrentIndex(0); // la moitié de 400
            QCOMPARE(width->value(), 200.0);
            auto* edit = width->findChild<QLineEdit*>();
            dlg->activateWindow();
            QVERIFY(QTest::qWaitForWindowActive(dlg));
            edit->setFocus();
            edit->selectAll();
            QTest::keyClicks(edit, QStringLiteral("60 px"));
            QTest::keyClick(edit, Qt::Key_Tab);
            QCOMPARE(width->suffix(), QStringLiteral(" px"));
        });
        at.clear();
        for (const img::Guide& g : s->doc().guides) at.push_back(g.position);
        std::ranges::sort(at);
        QCOMPARE(at, (std::vector<double>{170, 230}));
    }

    // Une ligne de l'historique tirée sur la corbeille (PhotoCraft #5324)
    void historyRowsToTrash()
    {
        QVERIFY(!Session::historyOption(Session::HistoryOption::NonLinear));
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(60, 40, true)->session();
        HistoryPanel own;
        HistoryPanel* panel = &own;
        panel->setSession(s);
        panel->resize(260, 500);
        panel->show();
        QVERIFY(QTest::qWaitForWindowExposed(panel));
        for (int i = 0; i < 3; ++i) s->addLayer();
        s->newSnapshot(QStringLiteral("Essai"));
        QCoreApplication::processEvents();
        auto* list = panel->findChild<QListWidget*>(QStringLiteral("historyList"));
        auto* trash = panel->findChild<QToolButton*>(QStringLiteral("historyDelete"));
        const auto drag = [&](int row, bool there) {
            const QPoint from = list->visualItemRect(list->item(row)).center();
            const QPoint to = there ? list->viewport()->mapFromGlobal(trash->mapToGlobal(trash->rect().center())) : from + QPoint(0, 60);
            QTest::mousePress(list->viewport(), Qt::LeftButton, {}, from);
            QMouseEvent move(QEvent::MouseMove, to, list->viewport()->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(list->viewport(), &move);
            QTest::mouseRelease(list->viewport(), Qt::LeftButton, {}, to);
            QCoreApplication::processEvents();
        };
        const int states = s->history().count(), shots = s->history().snapshotCount();
        drag(panel->stateRow(2), false); // lâchée ailleurs : ni choisie ni supprimée
        QCOMPARE(s->history().index(), states - 1);
        drag(panel->snapshotRow(shots - 1), true);
        QCOMPARE(s->history().snapshotCount(), shots - 1);
        QCOMPARE(s->history().count(), states);
        drag(panel->stateRow(0), true); // le plus ancien reste
        QVERIFY(s->history().count() == states);
        s->jumpTo(states - 1);
        QCoreApplication::processEvents();
        drag(panel->stateRow(2), true); // lui et ce qui le suit
        QCOMPARE(s->history().count(), 2);
        QCOMPARE(s->history().index(), 1);
        // Un simple clic choisit toujours
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualItemRect(list->item(panel->stateRow(0))).center());
        QCOMPARE(s->history().index(), 0);
    }
};

static const UiTestsIn<UiTest407ObjetsB> registered;

#include "test_407_objetsb.moc"

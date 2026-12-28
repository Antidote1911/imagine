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
};

static const UiTestsIn<UiTest407ObjetsB> registered;

#include "test_407_objetsb.moc"

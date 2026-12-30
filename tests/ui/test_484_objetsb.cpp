#include "common.h"

#include "mainwindow_p.h"

class UiTest484ObjetsB : public UiTests {
    Q_OBJECT

    // Répond à la prochaine boîte ; ce que rend le minuteur vit avec lui
    static void answer(QTimer& poll, const std::function<void(QDialog*)>& with)
    {
        connect(&poll, &QTimer::timeout, &poll, [&poll, with] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            poll.stop();
            with(dlg);
        });
        poll.start(10);
    }

private slots:
    // « Définir une sélection » garde le contour progressif et le lissage pour la boîte et le bouton du panneau, d'une fenêtre à
    // l'autre ; un tracé déposé sur le bouton n'y touche pas (PhotoCraft #29272)
    void makeSelectionRemembers()
    {
        const QString feather = QStringLiteral("pathSelection/feather"), antialias = QStringLiteral("pathSelection/antialias");
        const auto forget = [&] { QSettings().remove(QStringLiteral("pathSelection")); };
        forget();
        const auto last = qScopeGuard(forget);
        for (const bool reopened : {false, true}) {
            MainWindow w;
            w.resize(1200, 850);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            Session* s = w.newDocument(200, 200, true)->session();
            s->newPath(QStringLiteral("Tracé 1"));
            s->pathAt(0)->subpaths = {img::Subpath{.closed = true, .knots = {img::Knot::corner(50, 50), img::Knot::corner(120, 50), img::Knot::corner(120, 100), img::Knot::corner(50, 100)}}};
            s->pathEdited(QStringLiteral("Tracé"));
            w.showPanel(QStringLiteral("paths"));
            auto* panel = qobject_cast<PathsPanel*>(w.panel(QStringLiteral("paths")));
            QVERIFY(panel);
            auto* button = panel->findChild<QToolButton*>(QStringLiteral("pathSelection"));
            const auto& mask = s->doc().selection();
            const auto soft = [&] { return mask.at(47, 75) > 0 && mask.at(52, 75) < 255; };
            const auto click = [&] {
                s->deselect();
                s->setActivePath(0);
                button->click();
            };
            const auto dialog = [&](std::optional<double> type) {
                s->selectAll();
                s->setActivePath(0);
                double shown = -1;
                bool smooth = false, replaces = false;
                QTimer poll;
                answer(poll, [&](QDialog* dlg) {
                    auto* radius = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("pathFeather"));
                    auto* box = dlg->findChild<QCheckBox*>();
                    shown = radius->value(), smooth = box->isChecked();
                    const auto ops = dlg->findChildren<QRadioButton*>();
                    replaces = ops.front()->isChecked();
                    if (type) {
                        radius->setValue(*type);
                        box->setChecked(false);
                        ops[3]->setChecked(true); // Intersection : elle n'est pas reproposée
                    }
                    dlg->accept();
                });
                emit panel->actionRequested(PathsPanel::Action::Selection, true);
                return std::tuple(shown, smooth, replaces);
            };
            if (!reopened) {
                click(); // la première fois : lissé, sans contour progressif
                QVERIFY(s->doc().hasSelection() && !soft());
                QCOMPARE(dialog(6.0), std::tuple(0.0, true, true));
                QVERIFY(soft());
            }
            QCOMPARE(dialog({}), std::tuple(6.0, false, true));
            QVERIFY(soft());
            click();
            QVERIFY(soft());
            // Le tracé déposé sur le bouton, et la vignette : ni contour progressif, ni changement des réglages gardés
            s->deselect();
            s->setActivePath(0);
            emit panel->actionRequested(PathsPanel::Action::Selection, false, static_cast<int>(img::Mask::Op::Replace));
            QVERIFY(s->doc().hasSelection() && !soft());
            QCOMPARE(QSettings().value(feather).toDouble(), 6.0);
            QCOMPARE(QSettings().value(antialias).toBool(), false);
            s->setUnsaved(false);
        }
    }

    // Une rangée ou une ellipse croisée avec une sélection pâle le dit, même sans contour progressif (PhotoCraft #33069)
    void faintMarqueeTells_data()
    {
        QTest::addColumn<int>("tool");
        QTest::addColumn<bool>("tells");
        QTest::newRow("rangée") << int(Tool::SingleRowMarquee) << true;
        QTest::newRow("colonne") << int(Tool::SingleColumnMarquee) << true;
        QTest::newRow("ellipse") << int(Tool::EllipseMarquee) << true;
        QTest::newRow("rectangle") << int(Tool::RectMarquee) << false;
    }
    void faintMarqueeTells()
    {
        QFETCH(const int, tool);
        QFETCH(const bool, tells);
        MainWindow w;
        w.resize(1200, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        Session* s = canvas->session();
        QTRY_VERIFY(canvas->width() > 300);
        canvas->zoomTo(1., QRectF(canvas->rect()).center());
        const std::vector<uint8_t> faint(200 * 200, 90);
        const img::Mask pale = img::Mask::fromBytes(200, 200, faint.data(), 200);
        s->combineSelection(pale, img::Mask::Op::Replace, QStringLiteral("Pâle"));
        w.setTool(Tool(tool));
        w.tools().selectionSettings().feather = 0;
        const auto at = [&](double x, double y) { return canvas->fromDoc(QPointF(x, y)).toPoint(); };
        QString said;
        QTimer poll;
        connect(&poll, &QTimer::timeout, &w, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) said = box->text(), box->accept();
        });
        poll.start(10);
        const auto both = Qt::ShiftModifier | Qt::AltModifier;
        QTest::mousePress(canvas, Qt::LeftButton, both, at(60, 60));
        drive(canvas, at(100, 100), both);
        QTest::mouseRelease(canvas, Qt::LeftButton, both, at(140, 140));
        QTest::qWait(50);
        QVERIFY(s->doc().hasSelection());
        QCOMPARE(said.contains(QStringLiteral("50 %")), tells);
        s->setUnsaved(false);
    }

private:
    static void drive(QWidget* to, QPoint at, Qt::KeyboardModifiers mods)
    {
        QMouseEvent move(QEvent::MouseMove, at, to->mapToGlobal(at), Qt::NoButton, Qt::LeftButton, mods);
        QApplication::sendEvent(to, &move);
    }
};

static const UiTestsIn<UiTest484ObjetsB> registered;
#include "test_484_objetsb.moc"

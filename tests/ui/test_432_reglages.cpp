#include "common.h"

#include "../../src/ui/curveeditor.h"
#include "../../src/ui/icons.h"

// Gestes des réglages, répartition dans Propriétés et cadre du calque glissé, lot 432
class UiTest432Reglages : public UiTests {
    Q_OBJECT

    static void wheel(QWidget* w, int angle, Qt::KeyboardModifiers mods = {})
    {
        const QPointF at(w->width() / 2., w->height() / 2.);
        QWheelEvent e(at, w->mapToGlobal(at), {}, {0, angle}, Qt::NoButton, mods, Qt::NoScrollPhase, false);
        QApplication::sendEvent(w, &e);
    }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // Teinte/Saturation : un fondu tiré emmène ses deux poignées, la pleine prise les quatre (PhotoCraft #9252)
    void hueFadesMoveTheirSide()
    {
        img::HueRange reds;
        reds.bounds = {-45, -15, 15, 45};
        const auto moved = [&](int handle, float by) {
            img::HueRange r = reds;
            r.slide(handle, by);
            return r.bounds;
        };
        QVERIFY((moved(4, -19) == decltype(reds.bounds){-64, -34, 15, 45}));
        QVERIFY((moved(5, 19) == decltype(reds.bounds){-45, -15, 34, 64}));
        QVERIFY((moved(4, 100) == decltype(reds.bounds){-15, 15, 15, 45})); // un côté s'arrête à l'autre
        QVERIFY((moved(5, -100) == decltype(reds.bounds){-45, -15, -15, 15}));
        const auto wide = moved(5, 500);
        QVERIFY(wide[3] - wide[0] <= 359.01f);

        MainWindow w;
        w.show();
        Session* s = w.newDocument(60, 40, false)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 60, 40}, {200, 60, 40, 255});
        s->commit(QStringLiteral("Remplir"));
        bool done = false;
        QTimer::singleShot(20, &w, [&] {
            auto* dlg = qobject_cast<AdjustDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            dlg->findChild<QComboBox*>(QStringLiteral("range"))->setCurrentIndex(1);
            auto* bars = dlg->findChild<QWidget*>(QStringLiteral("hueBars"));
            const auto band = [&] { return dlg->adjustment()->ranges[0].bounds; };
            const auto drag = [&](double from, double to) {
                const auto at = [&](double angle) { return QPoint(qRound((angle + 180) * bars->width() / 360), 24); };
                QTest::mousePress(bars, Qt::LeftButton, {}, at(from));
                QTest::mouseMove(bars, at(to));
                QTest::mouseRelease(bars, Qt::LeftButton, {}, at(to));
            };
            const auto start = band();
            drag((start[0] + start[1]) / 2, (start[0] + start[1]) / 2 - 20);
            auto b = band();
            QVERIFY(std::abs(b[0] - start[0] + 20) < 3 && std::abs(b[1] - b[0] - start[1] + start[0]) < 0.5f);
            QVERIFY(b[2] == start[2] && b[3] == start[3]);
            drag((b[2] + b[3]) / 2, (b[2] + b[3]) / 2 + 30);
            const auto c = band();
            QVERIFY(c[0] == b[0] && c[1] == b[1] && std::abs(c[2] - b[2] - 30) < 3 && std::abs(c[3] - b[3] - 30) < 3);
            drag(0, 12);
            const auto d = band();
            for (int i = 0; i < 4; ++i) QVERIFY(std::abs(d[i] - c[i] - 12) < 3);
            done = true;
        });
        w.command(QStringLiteral("image.adjustments.hueSaturation"))->trigger();
        QVERIFY(done);
        w.dropDocuments();
    }

    // Courbes : le tracé grandit avec la boîte, qui rouvre à sa taille, et avec la largeur du panneau (PhotoCraft #8984)
    void curvesGrowWithTheirBox()
    {
        MainWindow w;
        w.show();
        w.newDocument(60, 40, false);
        QSize size;
        for (const bool again : {false, true}) {
            bool done = false;
            QTimer::singleShot(50, &w, [&] {
                auto* dlg = qobject_cast<AdjustDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                auto* curve = dynamic_cast<CurveEditor*>(dlg->findChild<QWidget*>(QStringLiteral("curve")));
                QVERIFY(curve);
                if (again) QCOMPARE(dlg->size(), size);
                else {
                    const QSize was = curve->size();
                    dlg->resize(dlg->size() + QSize(200, 200));
                    QTRY_VERIFY(curve->width() >= was.width() + 150 && curve->height() >= was.height() + 150);
                    size = dlg->size();
                }
                // Un clic au milieu du carré y pose un point
                QTest::mouseClick(curve, Qt::LeftButton, {}, curve->rect().center());
                QCOMPARE(curve->points().size(), size_t(3));
                QVERIFY(std::abs(curve->points()[1].first - 0.5f) < 0.01f);
                if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) dlg->grab().save(dir + QStringLiteral("/courbes.png"));
                done = true;
            });
            w.command(QStringLiteral("image.adjustments.curves"))->trigger();
            QVERIFY(done);
        }
        QWidget host;
        auto* column = new QVBoxLayout(&host);
        column->setContentsMargins(0, 0, 0, 0);
        auto* curve = new CurveEditor([] {});
        curve->grow(true);
        column->addWidget(curve);
        column->addStretch(1);
        host.resize(420, 700);
        host.show();
        QTRY_COMPARE(curve->size(), QSize(420, 420));
        w.dropDocuments();
    }

    // Balance des couleurs : double-clic à zéro ; molette de 1, 10 avec Maj ; dans Propriétés elle ne change rien (PhotoCraft #1256)
    void colorBalanceSliders()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(60, 40, false)->session();
        bool done = false;
        QTimer::singleShot(20, &w, [&] {
            auto* dlg = qobject_cast<AdjustDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            auto* slider = dlg->findChild<QSlider*>(QStringLiteral("balanceSlider1"));
            auto* field = dlg->findChild<QSpinBox*>(QStringLiteral("balance1"));
            QVERIFY(slider && field);
            field->setValue(40);
            wheel(slider, 120);
            QCOMPARE(field->value(), 41);
            wheel(slider, -120, Qt::ShiftModifier);
            QCOMPARE(field->value(), 31);
            QTest::mouseDClick(slider, Qt::LeftButton, {}, {slider->width() - 12, slider->height() / 2});
            QCOMPARE(field->value(), 0);
            QCOMPARE(dlg->adjustment()->balance[1][1], 0.f);
            done = true;
        });
        w.command(QStringLiteral("image.adjustments.colorBalance"))->trigger();
        QVERIFY(done);
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::ColorBalance}, QStringLiteral("Balance"), QStringLiteral("Balance"));
        QSlider* slider = nullptr;
        QTRY_VERIFY((slider = w.findChild<QSlider*>(QStringLiteral("balanceSlider0"))));
        slider->setValue(20);
        wheel(slider, 120);
        QCOMPARE(slider->value(), 20);
        w.dropDocuments();
    }

    // Propriétés, Aligner et répartir : les deux boutons qui répartissent l'espace entre les calques (PhotoCraft #2349)
    void propertiesDistributeTheSpace()
    {
        for (const bool across : {true, false}) {
            MainWindow w;
            w.show();
            Session* s = w.newDocument(200, 200, true)->session();
            for (const int at : {10, 40, 160}) {
                s->addLayer();
                s->doc().activeLayer()->pixels.fillRect(across ? img::Rect{at, 10, 10, 10} : img::Rect{10, at, 10, 10}, {40, 90, 150, 255});
                s->commit(QStringLiteral("Remplir"));
            }
            s->selectLayerRange(1, {1, 2, 3});
            QCOMPARE(s->doc().selectedLayers().size(), size_t(3));
            auto* panel = w.findChild<PropertiesPanel*>();
            QVERIFY(panel);
            QToolButton* b = nullptr;
            QTRY_VERIFY((b = panel->findChild<QToolButton*>(across ? QStringLiteral("layer.distribute.horizontally") : QStringLiteral("layer.distribute.vertically"))) && b->isEnabled());
            QVERIFY(!b->icon().isNull());
            b->click();
            const img::Rect r = img::contentBounds(s->doc().layer(2));
            QCOMPARE(across ? r.x : r.y, 85);
            w.dropDocuments();
        }
    }

    // Préférences › Interface : un calque glissé ne montre que son cadre jusqu'au relâchement (PhotoCraft #484)
    void outlineLayerDrags()
    {
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(100, 80, true);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({10, 10, 20, 20}, {200, 40, 30, 255});
        s->commit(QStringLiteral("Remplir"));
        w.setTool(Tool::Move);
        const auto left = [&] { return img::contentBounds(*s->doc().activeLayer()).x; };
        for (const bool outline : {false, true}) {
            w.tools().outlineLayerDrags = outline;
            const int step = s->history().index(), from = left();
            const QPoint a = c->fromDoc({from + 10., 20}).toPoint(), b = c->fromDoc({from + 40., 20}).toPoint();
            QTest::mousePress(c, Qt::LeftButton, {}, a);
            QTest::mouseMove(c, (a + b) / 2);
            QTest::mouseMove(c, b);
            QCOMPARE(left() == from, outline);
            QTest::mouseRelease(c, Qt::LeftButton, {}, b);
            QCOMPARE(left(), from + 30);
            QCOMPARE(s->history().index(), step + 1);
            s->undo();
            QCOMPARE(left(), from);
        }
        Preferences p;
        p.outlineLayerDrags = true;
        p.save();
        QVERIFY(Preferences::load().outlineLayerDrags);
        w.dropDocuments();
    }

    // Sélection elliptique : une ellipse large ; Sélection rapide : un C en tirets et son pinceau (PhotoCraft #6917)
    void selectionToolIcons()
    {
        const auto box = [](Tool tool) {
            const QImage image = icons::pixmap(QString::fromLatin1(toolInfo(tool).icon), 48, Qt::black).toImage().scaled(48, 48);
            QRect r;
            for (int y = 0; y < 48; ++y)
                for (int x = 0; x < 48; ++x)
                    if (image.pixelColor(x, y).alpha() > 100) r |= QRect(x, y, 1, 1);
            return r;
        };
        const QRect ellipse = box(Tool::EllipseMarquee), quick = box(Tool::QuickSelection);
        QVERIFY(ellipse.width() > ellipse.height() + 8);
        QVERIFY(quick.width() > 30 && quick.height() > 30);
        QVERIFY(qstrcmp(toolInfo(Tool::EllipseMarquee).icon, toolInfo(Tool::QuickSelection).icon) != 0);
    }
};

static const UiTestsIn<UiTest432Reglages> registered;
#include "test_432_reglages.moc"

#include "common.h"

#include "angledial.h"
#include "imagepick.h"
#include "newbrushdialog.h"

class UiTest406Peinture : public UiTests {
    Q_OBJECT

    static CanvasWidget* open(MainWindow& w)
    {
        w.resize(1400, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        return QTest::qWaitFor([&] { return canvas->width() > 300; }) ? canvas : nullptr;
    }
    static void hover(CanvasWidget* canvas, QPointF at)
    {
        QMouseEvent e(QEvent::MouseMove, at, canvas->mapToGlobal(at), Qt::NoButton, Qt::NoButton, {});
        QApplication::sendEvent(canvas, &e);
    }
    static QSpinBox* shownSpin(MainWindow& w, const QString& name)
    {
        for (auto* box : w.findChild<OptionsBar*>()->findChildren<QSpinBox*>(name))
            if (box->isVisible()) return box;
        return nullptr;
    }

private slots:
    // Une pointe de plus de 2 000 pixels d'écran montre la croix précise, seulement dans les deux modes à anneau
    // (PhotoCraft #25361, #25589)
    void wideBrushShowsCrosshair()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        w.setTool(Tool::Brush);
        canvas->zoomTo(1, QRectF(canvas->rect()).center());
        const QPointF c = QRectF(canvas->rect()).center();
        const auto precise = [&](int painting, float size, float hardness) {
            auto e = canvas->extras();
            e.prefs.paintingCursor = painting;
            canvas->setExtras(e);
            w.tools().brush.size = size;
            w.tools().brush.hardness = hardness;
            canvas->toolChanged();
            hover(canvas, c);
            // La croix est un petit curseur du système ; un grand anneau est peint dans la vue, le curseur disparaît
            return canvas->cursor().shape() == Qt::BitmapCursor;
        };
        const int normal = static_cast<int>(img::PaintingCursor::NormalTip), full = static_cast<int>(img::PaintingCursor::FullSizeTip);
        const float ratio = static_cast<float>(canvas->devicePixelRatioF());
        QVERIFY(!precise(normal, 2000 / ratio, 1));
        QVERIFY(precise(normal, 2001 / ratio, 1));
        QVERIFY(!precise(normal, 1990 / ratio, 0)); // l'anneau d'une forme douce est plus petit, sa taille compte
        QVERIFY(precise(normal, 2001 / ratio, 0));
        QVERIFY(!precise(full, 1990 / ratio, 1));
        QVERIFY(precise(full, 2010 / ratio, 1));
        QVERIFY(!precise(full, 1200 / ratio, 0));
        QVERIFY(precise(full, 1225 / ratio, 0));
        w.tools() = ToolState();
    }

    // Entrée sur l'image avec le Pinceau : le champ Opacité, texte choisi ; Entrée rend le clavier (PhotoCraft #17611)
    void enterFocusesOpacity()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        w.setTool(Tool::Brush);
        canvas->setFocus();
        const int step = canvas->session()->history().index();
        QTest::keyClick(canvas, Qt::Key_Return);
        auto* opacity = qobject_cast<QSpinBox*>(QApplication::focusWidget());
        QVERIFY(opacity && opacity->isAncestorOf(opacity->findChild<QLineEdit*>()));
        QVERIFY(!opacity->findChild<QLineEdit*>()->selectedText().isEmpty());
        QTest::keyClicks(opacity, QStringLiteral("35"));
        QTest::keyClick(opacity, Qt::Key_Return);
        QTRY_VERIFY(canvas->hasFocus());
        QCOMPARE(std::lround(w.tools().brush.opacity * 100), 35L);
        QCOMPARE(canvas->session()->history().index(), step);
        // Rien pendant un trait
        const QPoint at = canvas->fromDoc({200, 150}).toPoint();
        QTest::mousePress(canvas, Qt::LeftButton, {}, at);
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(canvas->hasFocus());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at);
        w.tools() = ToolState();
    }

    // Champs de la barre : Échap remet la valeur d'avant, Entrée valide ; les deux rendent le clavier (PhotoCraft #16808)
    void barFieldKeys()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        w.setTool(Tool::Brush);
        QSpinBox* angle = shownSpin(w, QStringLiteral("brushAngle"));
        QVERIFY(angle);
        angle->setValue(20);
        angle->setFocus(Qt::MouseFocusReason);
        QTest::keyClick(angle, Qt::Key_Up);
        QTest::keyClick(angle, Qt::Key_Up);
        QCOMPARE(w.tools().brush.angle, 22.f);
        angle->selectAll();
        QTest::keyClicks(angle, QStringLiteral("70"));
        QCOMPARE(w.tools().brush.angle, 70.f);
        QTest::keyClick(angle, Qt::Key_Escape);
        QCOMPARE(w.tools().brush.angle, 20.f);
        QCOMPARE(angle->value(), 20);
        QVERIFY(canvas->hasFocus());
        // Une saisie refusée est oubliée, sans alerte
        angle->setFocus(Qt::MouseFocusReason);
        angle->selectAll();
        QTest::keyClicks(angle, QStringLiteral("999"));
        QTest::keyClick(angle, Qt::Key_Escape);
        QCOMPARE(angle->text(), QStringLiteral("20°"));
        QVERIFY(canvas->hasFocus());
        QTest::qWait(20);
        QVERIFY(!QApplication::activeModalWidget());
        angle->setFocus(Qt::MouseFocusReason);
        angle->selectAll();
        QTest::keyClicks(angle, QStringLiteral("45"));
        QTest::keyClick(angle, Qt::Key_Return);
        QTRY_VERIFY(canvas->hasFocus());
        QCOMPARE(w.tools().brush.angle, 45.f);
        w.tools() = ToolState();
    }

    // Forme choisie avec un outil sans forme : dernier outil de peinture, sinon Pinceau, sinon l'outil reste (PhotoCraft #17653, #28240)
    void presetPickNeedsAShownTool()
    {
        MainWindow w;
        QVERIFY(open(w));
        const ToolbarLayout before = w.toolBox()->toolbarLayout();
        const auto hide = [&](std::initializer_list<Tool> tools) {
            ToolbarLayout layout = before;
            for (auto& g : layout.groups) std::erase_if(g, [&](Tool t) { return std::ranges::find(tools, t) != tools.end(); });
            std::erase_if(layout.groups, [](const auto& g) { return g.empty(); });
            w.toolBox()->setToolbarLayout(layout);
        };
        auto* panel = w.findChild<BrushesPanel*>();
        const auto pick = [&] {
            w.setTool(Tool::Pencil);
            w.setTool(Tool::Move);
            emit panel->brushToolNeeded();
            return w.tools().tool;
        };
        QCOMPARE(pick(), Tool::Pencil);
        hide({Tool::Pencil});
        QCOMPARE(pick(), Tool::Brush);
        hide({Tool::Pencil, Tool::Brush});
        QCOMPARE(pick(), Tool::Move);
        w.toolBox()->setToolbarLayout(before);
        w.tools() = ToolState();
    }

    // Nouvel outil prédéfini avec le Pinceau : la question d'abord (PhotoCraft #17816, #19842)
    void brushToolPresetAsksFirst()
    {
        const QString key = QStringLiteral("toolPresets/skipBrushQuestion");
        QSettings().remove(key);
        const auto clean = qScopeGuard([key] { QSettings().remove(key); });
        MainWindow w;
        QVERIFY(open(w));
        const auto create = [&](QMessageBox::StandardButton answer, bool skip) {
            QStringList seen;
            const auto next = [&] {
                QWidget* dlg = QApplication::activeModalWidget();
                if (!dlg) return;
                seen << (qobject_cast<NewBrushDialog*>(dlg) ? QStringLiteral("forme") : QStringLiteral("outil"));
                static_cast<QDialog*>(dlg)->reject();
            };
            QTimer::singleShot(0, &w, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return next();
                seen << QStringLiteral("question");
                box->checkBox()->setChecked(skip);
                QTimer::singleShot(50, &w, next);
                box->button(answer)->click();
            });
            w.createToolPreset();
            QTest::qWait(60);
            return seen;
        };
        w.setTool(Tool::Brush);
        QCOMPARE(create(QMessageBox::Cancel, true), QStringList{QStringLiteral("question")});
        QCOMPARE(create(QMessageBox::Yes, true), (QStringList{QStringLiteral("question"), QStringLiteral("forme")}));
        QCOMPARE(create(QMessageBox::No, true), (QStringList{QStringLiteral("question"), QStringLiteral("outil")}));
        QCOMPARE(create(QMessageBox::No, false), QStringList{QStringLiteral("outil")});
        QSettings().remove(key);
        w.setTool(Tool::Pencil);
        QCOMPARE(create(QMessageBox::No, false), QStringList{QStringLiteral("outil")});
        w.tools() = ToolState();
    }

    // Pinceau mélangeur : aérographe, angle et pression pour la taille dans la barre (PhotoCraft #11948)
    void mixerBarControls()
    {
        MainWindow w;
        QVERIFY(open(w));
        w.setTool(Tool::MixerBrush);
        auto* bar = w.findChild<OptionsBar*>();
        QToolButton* air = nullptr;
        for (auto* b : bar->findChildren<QToolButton*>(QStringLiteral("airbrush")))
            if (!b->isHidden() && b->parentWidget() == bar->findChild<QToolButton*>(QStringLiteral("mixerPressureSize"))->parentWidget()) air = b;
        auto* pressure = bar->findChild<QToolButton*>(QStringLiteral("mixerPressureSize"));
        auto* angle = pressure->parentWidget()->findChild<QSpinBox*>(QStringLiteral("brushAngle"));
        QVERIFY(air && angle);
        air->setChecked(true);
        pressure->setChecked(true);
        angle->setValue(30);
        const img::BrushSettings& b = w.tools().mixerBrush;
        QVERIFY(b.buildUp && b.pressureSize);
        QCOMPARE(b.angle, 30.f);
        w.tools().mixerBrush.pressureSize = w.tools().mixerBrush.buildUp = false;
        bar->refresh();
        QVERIFY(!air->isChecked() && !pressure->isChecked());
        w.tools() = ToolState();
    }

    // Rotation de l'affichage : le cadran prend la direction du pointeur depuis le haut, sans cran ni étape (PhotoCraft #19013)
    void viewAngleDial()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        w.setTool(Tool::RotateView);
        auto* dial = w.findChild<AngleDial*>(QStringLiteral("viewAngleDial"));
        QVERIFY(dial && dial->isVisible());
        const int step = canvas->session()->history().index();
        const auto at = [&](QPoint d) { return QPoint(dial->width() / 2, dial->height() / 2) + d; };
        QTest::mouseClick(dial, Qt::LeftButton, {}, at({9, 0}));
        QCOMPARE(canvas->viewAngle(), 90.);
        QTest::mouseClick(dial, Qt::LeftButton, {}, at({-9, 0}));
        QCOMPARE(canvas->viewAngle(), -90.);
        // Loin du cadran et avec Maj : au degré près
        QTest::mousePress(dial, Qt::LeftButton, Qt::ShiftModifier, at({0, -9}));
        const QPointF far = QRectF(dial->rect()).center() + QPointF(100 * std::sin(0.35), -100 * std::cos(0.35));
        QMouseEvent move(QEvent::MouseMove, far, dial->mapToGlobal(far), Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
        QApplication::sendEvent(dial, &move);
        QCOMPARE(canvas->viewAngle(), 20.);
        QTest::mouseRelease(dial, Qt::LeftButton, Qt::ShiftModifier, far.toPoint());
        QCOMPARE(canvas->session()->history().index(), step);
    }

    // Dureté vide et grisée avec une pointe échantillonnée ; la valeur revient avec une pointe ronde (PhotoCraft #17600)
    void sampledTipHasNoHardness()
    {
        MainWindow w;
        QVERIFY(open(w));
        w.setTool(Tool::Brush);
        auto* panel = w.findChild<BrushSettingsPanel*>();
        auto* hardness = panel->findChild<QSpinBox*>(QStringLiteral("tipHardness"));
        QVERIFY(hardness);
        w.tools().brush.hardness = 0.4f;
        panel->refresh();
        QVERIFY(hardness->isEnabled());
        QCOMPARE(hardness->value(), 40);
        const BrushLibrary& lib = BrushLibrary::instance();
        for (int i = 0; i < lib.count() && !w.tools().brush.tip; ++i) w.tools().brush.tip = lib.at(i)->brush.tip;
        QVERIFY(w.tools().brush.tip);
        panel->refresh();
        QVERIFY(!hardness->isEnabled());
        QVERIFY(hardness->text().trimmed().isEmpty());
        QCOMPARE(w.tools().brush.hardness, 0.4f);
        w.tools().brush.tip.reset();
        panel->refresh();
        QVERIFY(hardness->isEnabled());
        QCOMPARE(hardness->value(), 40);
        w.tools() = ToolState();
    }

    // Un document qui devient actif et n'a pas le mode du Dégradé le remet à Normal, pour de bon (PhotoCraft #17543)
    void greyedGradientModeResets()
    {
        MainWindow w;
        CanvasWidget* rgb = open(w);
        QVERIFY(rgb);
        CanvasWidget* gray = w.newDocument(100, 100, true);
        QSettings().setValue(QStringLiteral("color/skipDiscard"), true);
        w.command(QStringLiteral("image.mode.grayscale"))->trigger();
        QSettings().remove(QStringLiteral("color/skipDiscard"));
        QCOMPARE(gray->session()->doc().color.format.mode, img::ColorMode::Grayscale);
        auto* tabs = w.findChild<QTabWidget*>(QStringLiteral("documentTabs"));
        tabs->setCurrentIndex(0);
        w.setTool(Tool::Gradient);
        w.tools().gradient.mode = img::BlendMode::Multiply;
        tabs->setCurrentIndex(1);
        QCOMPARE(w.tools().gradient.mode, img::BlendMode::Multiply); // permis en niveaux de gris
        tabs->setCurrentIndex(0);
        w.tools().gradient.mode = img::BlendMode::Hue;
        tabs->setCurrentIndex(1);
        QCOMPARE(w.tools().gradient.mode, img::BlendMode::Normal);
        tabs->setCurrentIndex(0);
        QCOMPARE(w.tools().gradient.mode, img::BlendMode::Normal);
        w.tools() = ToolState();
    }

    // Sélecteur de couleurs ouvert : l'appui et le glisser prélèvent aussi la zone de travail (PhotoCraft #21010)
    void pickerSamplesPasteboard()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        canvas->setPasteboard(QColor(0x52, 0x64, 0x74));
        canvas->zoomTo(0.5, QRectF(canvas->rect()).center());
        const QPoint inside = canvas->mapToGlobal(canvas->fromDoc({200, 150}).toPoint()), outside = canvas->mapToGlobal(QPoint(40, 40));
        bool done = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            const auto close = qScopeGuard([&] { dlg->reject(); });
            auto* pick = dlg->findChild<QWidget*>(QStringLiteral("canvasPick"));
            QVERIFY(pick);
            const auto send = [&](QEvent::Type type, QPoint global) {
                QMouseEvent e(type, pick->mapFromGlobal(global), global, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                              type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, {});
                QApplication::sendEvent(pick, &e);
            };
            send(QEvent::MouseButtonPress, inside);
            QCOMPARE(dlg->color().name(), QStringLiteral("#ffffff"));
            send(QEvent::MouseMove, outside);
            QCOMPARE(dlg->color().name(), QStringLiteral("#526474"));
            send(QEvent::MouseMove, inside);
            QCOMPARE(dlg->color().name(), QStringLiteral("#ffffff"));
            send(QEvent::MouseButtonRelease, inside);
            send(QEvent::MouseButtonPress, outside);
            QCOMPARE(dlg->color().name(), QStringLiteral("#526474"));
            send(QEvent::MouseButtonRelease, outside);
            done = true;
        });
        QTest::mouseClick(w.toolBox()->colorWell(), Qt::LeftButton, {}, QPoint(7, 7));
        QVERIFY(done);
        w.tools() = ToolState();
    }

    // Pot de peinture, Maj + clic hors de l'image : la couleur de premier plan devient celle de la zone de travail (PhotoCraft #12534)
    void bucketColorsThePasteboard()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        const auto reset = qScopeGuard([&] {
            w.contextChoice_ = QStringLiteral("Par défaut");
            w.setTool(Tool::Brush);
            emit canvas->contextMenuRequested(QPointF(-5, 40), canvas->mapToGlobal(QPoint(40, 40)));
            w.contextChoice_.clear();
            w.tools() = ToolState();
        });
        canvas->zoomTo(0.5, QRectF(canvas->rect()).center());
        const QPoint outside(40, 40);
        const QColor before = canvas->pasteboard(), red(200, 10, 20);
        w.setTool(Tool::PaintBucket);
        w.tools().foreground = red;
        const int step = canvas->session()->history().index();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, outside);
        QCOMPARE(canvas->pasteboard(), before);
        canvas->session()->selectAll();
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, outside);
        QCOMPARE(canvas->pasteboard(), before); // une sélection garde le remplissage ordinaire
        canvas->session()->deselect();
        const int selected = canvas->session()->history().index();
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, outside);
        QCOMPARE(canvas->pasteboard(), red);
        QCOMPARE(canvas->session()->history().index(), selected);
        QVERIFY(selected >= step);
    }
};

static const UiTestsIn<UiTest406Peinture> registered;
#include "test_406_peinture.moc"

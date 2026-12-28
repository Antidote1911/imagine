#include "common.h"

class UiTest404ObjetsA : public UiTests {
    Q_OBJECT
    static CanvasWidget* open(MainWindow& w, int width = 400, int height = 300)
    {
        w.resize(1400, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true);
        if (!QTest::qWaitFor([&] { return c->width() > 100; })) return nullptr;
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        return c;
    }
    static void drag(CanvasWidget* c, QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}, bool release = true)
    {
        const auto send = [&](QEvent::Type type, QPointF doc, Qt::MouseButton button, Qt::MouseButtons held) {
            const QPointF p = c->fromDoc(doc);
            QMouseEvent e(type, p, c->mapToGlobal(p), button, held, mods);
            QApplication::sendEvent(c, &e);
        };
        send(QEvent::MouseButtonPress, a, Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseMove, (a + b) / 2, Qt::NoButton, Qt::LeftButton);
        send(QEvent::MouseMove, b, Qt::NoButton, Qt::LeftButton);
        if (release) send(QEvent::MouseButtonRelease, b, Qt::LeftButton, Qt::NoButton);
    }
    static bool close(QPointF a, QPointF b) { return std::abs(a.x() - b.x()) < 1e-6 && std::abs(a.y() - b.y()) < 1e-6; }
    static QString label(Session* s) { return QString::fromStdString(s->history().label(s->history().index())); }

private slots:
    // La règle : un clic la garde (PhotoCraft #11980), la ligne et le sommet l'emportent entière (#11981), Maj ne l'allonge pas
    // (#11985), Échap rend celle d'avant (#11986), les flèches la déplacent, Suppr l'efface
    void rulerGestures404()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.setTool(Tool::Ruler);
        QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({30, 30}).toPoint());
        QVERIFY(!c->ruler());
        drag(c, {100, 100}, {200, 100});
        QVERIFY(c->ruler() && close(c->ruler()->start, {100, 100}) && close(c->ruler()->end, {200, 100}));
        QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({300, 200}).toPoint());
        QVERIFY(c->ruler() && close(c->ruler()->end, {200, 100}) && s->doc().ruler && s->doc().ruler->x2 == 200);
        // La ligne, à 7 pixels d'elle, puis une extrémité dans son carré
        drag(c, {150, 107}, {160, 127});
        QVERIFY(close(c->ruler()->start, {110, 120}) && close(c->ruler()->end, {210, 120}));
        QCOMPARE(s->doc().ruler->y1, 120.);
        drag(c, {217, 127}, {250, 160});
        QVERIFY(close(c->ruler()->start, {110, 120}) && close(c->ruler()->end, {250, 160}));
        // Maj : l'horizontale garde l'écart horizontal, le biais le plus petit des deux
        drag(c, {250, 160}, {210, 125}, Qt::ShiftModifier);
        QVERIFY(close(c->ruler()->end, {210, 120}));
        drag(c, {210, 120}, {160, 160}, Qt::ShiftModifier);
        QVERIFY(close(c->ruler()->end, {150, 160}));
        // Échap pendant le glisser : la règle d'avant, et la suite du geste ne change rien
        drag(c, {300, 50}, {350, 80}, {}, false);
        QVERIFY(close(c->ruler()->end, {350, 80}));
        QTest::keyClick(c, Qt::Key_Escape);
        QTest::mouseRelease(c, Qt::LeftButton, {}, c->fromDoc({360, 90}).toPoint());
        QVERIFY(close(c->ruler()->start, {110, 120}) && close(c->ruler()->end, {150, 160}));
        // Alt sur la fin : elle devient le sommet du rapporteur ; le sommet emporte tout, même avec Alt
        drag(c, {150, 160}, {250, 160}, Qt::AltModifier);
        QVERIFY(c->ruler()->protractor && close(c->ruler()->start, {150, 160}) && close(c->ruler()->end, {110, 120}) && close(*c->ruler()->protractor, {250, 160}));
        drag(c, {150, 160}, {160, 170}, Qt::AltModifier);
        QVERIFY(close(c->ruler()->start, {160, 170}) && close(c->ruler()->end, {120, 130}) && close(*c->ruler()->protractor, {260, 170}));
        // Les flèches, puis Suppr : la sélection reste
        s->selectMask(img::Mask::rect(400, 300, {20, 20, 50, 50}), QStringLiteral("Sélection"));
        const int states = s->history().count();
        QTest::keyClick(c, Qt::Key_Right);
        QTest::keyClick(c, Qt::Key_Down, Qt::ShiftModifier);
        QVERIFY(close(c->ruler()->start, {161, 180}) && close(*c->ruler()->protractor, {261, 180}));
        QTest::keyClick(c, Qt::Key_Delete);
        QVERIFY(!c->ruler() && !s->doc().ruler);
        QVERIFY(s->doc().hasSelection() && s->history().count() == states);
    }

    // La règle reste dessinée sous les autres outils, et Extras la cache (PhotoCraft #11987)
    void rulerStaysShown404()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        const auto shot = [&] {
            const double r = c->devicePixelRatioF();
            const QPointF p = c->fromDoc({100, 100}) * r;
            return c->grab().toImage().copy(QRect(p.toPoint(), QSize(static_cast<int>(100 * r), static_cast<int>(8 * r))));
        };
        w.setTool(Tool::Brush);
        const QImage bare = shot();
        w.setTool(Tool::Ruler);
        drag(c, {90, 104}, {220, 104});
        w.setTool(Tool::Brush);
        const QImage shown = shot();
        QVERIFY(shown != bare);
        w.command(QStringLiteral("view.extras"))->trigger();
        QCOMPARE(shot(), bare);
        w.command(QStringLiteral("view.extras"))->trigger();
        QCOMPARE(shot(), shown);
    }

    // Le menu de la Main n'a que les quatre tailles ; celui du Zoom garde Zoom avant et Zoom arrière (PhotoCraft #12022)
    void handMenu404()
    {
        MainWindow w;
        QVERIFY(open(w));
        const auto ids = [&](Tool t) {
            w.setTool(t);
            QStringList out;
            for (const auto& item : w.canvasContextItems({100, 100})) out << item.id;
            return out;
        };
        QCOMPARE(ids(Tool::Hand), (QStringList{QStringLiteral("view.fitOnScreen"), QStringLiteral("view.actualPixels"), QStringLiteral("view.twoHundredPercent"),
                                               QStringLiteral("view.printSize")}));
        QVERIFY(ids(Tool::Zoom).contains(QStringLiteral("view.zoomIn")) && ids(Tool::RotateView).contains(QStringLiteral("view.zoomOut")));
    }

    // Analyse : l'échelle de mesure du document est cochée (PhotoCraft #18888)
    void measurementScaleCheck404()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        QAction* standard = w.command(QStringLiteral("image.analysis.setMeasurementScale.default"));
        QAction* custom = w.command(QStringLiteral("image.analysis.setMeasurementScale.custom"));
        QVERIFY(standard->isChecked() && !custom->isChecked());
        c->session()->doc().scale = {10, 1, "mm"};
        c->session()->commit(QStringLiteral("Échelle"));
        QTRY_VERIFY(!standard->isChecked() && custom->isChecked());
        QVERIFY(w.command(QStringLiteral("image.analysis.selectDataPoints"))->isChecked());
        standard->trigger();
        QTRY_VERIFY(standard->isChecked() && !custom->isChecked());
    }

    // À 100 %, un rectangle net se prend un pixel plus à droite et plus bas ; pas à 200 %, ni une ellipse (PhotoCraft #18123)
    void rectangleHit404()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        QCOMPARE(c->zoom(), 1.0);
        w.setTool(Tool::RectMarquee);
        const auto inside = [&](double x, double y) {
            s->selectMask(img::Mask::rect(400, 300, {100, 80, 60, 40}), QStringLiteral("Sélection"));
            drag(c, {x, y}, {x + 20, y + 10});
            return s->doc().selection().bounds() == (img::Rect{120, 90, 60, 40});
        };
        QVERIFY(!inside(100.5, 100.5) && !inside(120.5, 80.5));
        QVERIFY(inside(101.5, 81.5) && inside(160.5, 120.5));
        QVERIFY(!inside(161.5, 100.5));
        // Un clic de Rangée sur la première ligne d'une sélection pleine largeur désélectionne aussi
        s->selectMask(img::Mask::rect(400, 300, {0, 80, 400, 40}), QStringLiteral("Sélection"));
        w.setTool(Tool::SingleRowMarquee);
        QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({100.25, 80.25}).toPoint());
        QVERIFY(!s->doc().hasSelection());
        w.setTool(Tool::RectMarquee);
        w.command(QStringLiteral("view.twoHundredPercent"))->trigger();
        QVERIFY(inside(100.5, 80.5) && !inside(160.5, 100.5));
    }

    // La Pièce reste entière dans l'image (PhotoCraft #12453)
    void patchStaysInside404()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 200, 150);
        QVERIFY(c);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 200, 150}, {90, 140, 90, 255});
        s->doc().layer(0).pixels.fillRect({45, 45, 12, 8}, {250, 20, 20, 255});
        s->notifyPixels(QRect(0, 0, 200, 150));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::Patch);
        w.tools().patch.contentAware = false;
        w.tools().patch.destination = true;
        s->selectMask(img::Mask::rect(200, 150, {40, 40, 30, 20}), QStringLiteral("Sélection"));
        drag(c, {55, 50}, {195, 20});
        QCOMPARE(s->doc().selection().bounds(), (img::Rect{170, 10, 30, 20}));
    }

    // Réinitialiser l'outil garde Zoom avant ou Zoom arrière (PhotoCraft #12066, #18191)
    void resetZoomKeepsDirection404()
    {
        MainWindow w;
        QVERIFY(open(w));
        w.setTool(Tool::Zoom);
        w.tools().zoomOut = true;
        w.findChild<OptionsBar*>()->resetTools(false);
        QVERIFY(w.tools().zoomOut);
    }

    // Édition › Transformation › Symétrie : l'historique dit l'axe (PhotoCraft #17898)
    void flipNames404()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({20, 20, 50, 30}, {255, 0, 0, 255});
        s->notifyPixels(QRect(20, 20, 50, 30));
        s->commit(QStringLiteral("Pinceau"));
        w.command(QStringLiteral("edit.transform.flipHorizontal"))->trigger();
        QCOMPARE(label(s), QStringLiteral("Symétrie axe horizontal"));
        w.command(QStringLiteral("edit.transform.flipVertical"))->trigger();
        QCOMPARE(label(s), QStringLiteral("Symétrie axe vertical"));
        w.command(QStringLiteral("edit.transform.rotate180"))->trigger();
        QCOMPARE(label(s), QStringLiteral("Rotation"));
    }

    // Conversion de point : Maj tient la poignée tirée d'un point à l'horizontale, à la verticale ou en biais (PhotoCraft #12739)
    void convertPointShift404()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        img::Subpath square;
        for (const auto& [x, y] : {std::pair{100., 100.}, {250., 100.}, {250., 220.}, {100., 220.}}) square.knots.push_back(img::Knot::corner(x, y));
        square.closed = true;
        s->newPath(QStringLiteral("T"));
        s->pathAt(0)->subpaths = {square};
        s->pathEdited(QStringLiteral("essai"));
        s->setActivePath(0);
        w.setTool(Tool::ConvertPoint);
        drag(c, {250, 100}, {290, 110}, Qt::ShiftModifier);
        const img::Knot& k = s->paths()[0].path.subpaths[0].knots[1];
        QCOMPARE(k.out.x, 290.);
        QCOMPARE(k.out.y, 100.);
    }

    // Annuler et Rétablir pendant la saisie : le point d'insertion va à la fin de ce qui change, un style garde la sélection
    // (PhotoCraft #16374)
    void textStepCaret404()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        w.setTool(Tool::Type);
        QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({60, 120}).toPoint());
        QVERIFY(c->isEditingText());
        QTest::keyClicks(c, QStringLiteral("abc"));
        c->setTextSelection(1, 2);
        c->toggleTextStyle(img::CharStyle::FauxBold);
        c->textUndo();
        QCOMPARE(c->textSelection(), (std::pair{1, 2}));
        QCOMPARE(c->editedText(), QStringLiteral("abc"));
        QTest::keyClicks(c, QStringLiteral("X"));
        QCOMPARE(c->editedText(), QStringLiteral("aXc"));
        c->setTextCaret(0);
        c->textUndo();
        QCOMPARE(c->editedText(), QStringLiteral("abc"));
        QCOMPARE(c->textSelection(), (std::pair{2, 2}));
        c->setTextCaret(3);
        c->textRedo();
        QCOMPARE(c->editedText(), QStringLiteral("aXc"));
        QCOMPARE(c->textSelection(), (std::pair{2, 2}));
        c->cancelText();
    }

    // Panneau Caractère : un nombre hors plage donne la borne la plus proche et une seule alerte (PhotoCraft #17864)
    void characterLimits404()
    {
        MainWindow w;
        QVERIFY(open(w));
        w.setTool(Tool::Type);
        w.showPanel(QStringLiteral("character"));
        CharacterPanel* panel = w.characterPanel();
        QVERIFY(panel);
        int alerts = 0;
        QTimer timer;
        connect(&timer, &QTimer::timeout, this, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box) return;
            QCOMPARE(box->objectName(), QStringLiteral("typeSizeWarning"));
            ++alerts;
            box->accept();
        });
        timer.start(20);
        const auto type = [&](const char* name, const char* typed) {
            alerts = 0;
            auto* spin = panel->findChild<QDoubleSpinBox*>(QLatin1String(name));
            if (!spin) return -1.;
            spin->setFocus();
            spin->selectAll();
            QTest::keyClicks(spin, QLatin1String(typed));
            QTest::keyClick(spin, Qt::Key_Return);
            QTest::qWait(80);
            return spin->value();
        };
        QCOMPARE(type("textHScale", "5000"), 1000.);
        QCOMPARE(alerts, 1);
        QCOMPARE(type("textHScale", "150"), 150.);
        QCOMPARE(alerts, 0);
        QCOMPARE(type("characterShift", "2000"), 1296.);
        QCOMPARE(alerts, 1);
        type("characterShift", "0");
        type("textHScale", "100");
    }

    // Style « Proportionnel » des rectangles de sélection : jusqu'à 999,999 (PhotoCraft #18148)
    void ratioLimit404()
    {
        MainWindow w;
        QVERIFY(open(w));
        w.setTool(Tool::RectMarquee);
        w.tools().selectionSettings().style.kind = RectStyle::FixedRatio;
        w.setTool(Tool::Move);
        w.setTool(Tool::RectMarquee);
        bool found = false;
        for (auto* spin : w.findChild<OptionsBar*>()->findChildren<QDoubleSpinBox*>())
            if (spin->isVisible() && std::abs(spin->maximum() - 999.999) < 1e-9) found = true;
        QVERIFY(found);
    }
};

static const UiTestsIn<UiTest404ObjetsA> registered;

#include "test_404_objetsa.moc"

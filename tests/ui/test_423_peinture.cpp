#include "common.h"

#include "core/colormode.h"
#include "mainwindow_p.h"

class UiTest423Peinture : public UiTests {
    Q_OBJECT

    static CanvasWidget* open(MainWindow& w, int width = 400, int height = 300, bool white = true)
    {
        w.resize(1700, 1000);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* canvas = w.newDocument(width, height, white);
        return QTest::qWaitFor([&] { return canvas->width() > 300; }) ? canvas : nullptr;
    }
    static void move(CanvasWidget* canvas, QPointF to, Qt::KeyboardModifiers mods = {})
    {
        QMouseEvent e(QEvent::MouseMove, to, canvas->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, mods);
        QApplication::sendEvent(canvas, &e);
    }
    static QMenu* modeMenu()
    {
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        return menu && menu->objectName() == QStringLiteral("paintModeMenu") ? menu : nullptr;
    }

private slots:
    // Texte de deux couleurs tout sélectionné : les trois pastilles montrent « ? » sur blanc ; une partie d'une seule couleur
    // la montre (PhotoCraft #19548, #19549)
    void mixedTextColoursShowAQuestionMark()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        if (!w.characterPanel()->isVisible()) w.command(QStringLiteral("window.panel.character"))->trigger();
        w.setTool(Tool::Type);
        Session* s = canvas->session();
        img::TextContent t;
        t.family = defaultFontFamily().toStdString();
        t.text = "ABCD";
        t.size = 46;
        t.m = {1, 0, 0, 1, 60, 150};
        t.restyle([](img::CharStyle& c) { c.color = {1, 0, 0}; });
        t.restyle(2, 4, [](img::CharStyle& c) { c.color = {0, 0, 1}; });
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("ABCD"));
        canvas->editTextLayer(layer, QPointF(65, 140));
        QVERIFY(canvas->editedContent());
        const auto wells = [&] {
            std::vector<QToolButton*> out;
            for (const char* name : {"textColor", "characterColor", "typeTaskBarColor"})
                for (auto* b : w.findChildren<QToolButton*>(QLatin1String(name)))
                    if (b->isVisible()) out.push_back(b);
            return out;
        };
        const auto show = [&](const QString& text, const QString& colour) {
            return QTest::qWaitFor([&] {
                const auto all = wells();
                return all.size() == 3 && std::ranges::all_of(all, [&](QToolButton* b) { return b->text() == text && b->styleSheet().contains(colour); });
            }, 2000);
        };
        canvas->setTextSelection(0, 2);
        QVERIFY(show(QString(), QStringLiteral("#ff0000")));
        canvas->setTextSelection(0, 4);
        QVERIFY(show(QStringLiteral("?"), QStringLiteral("#ffffff")));
        canvas->setTextSelection(2, 4);
        QVERIFY(show(QString(), QStringLiteral("#0000ff")));
        canvas->cancelText();
    }

    // Le calque d'index de la palette Exacte : le Crayon peint ses pixels transparents, le Pinceau et la Gomme non, et le
    // verrou reste (PhotoCraft #28573)
    void pencilPaintsTransparentIndexPixels()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 100, 60, false);
        QVERIFY(canvas);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 50, 60}, {0, 0, 0, 255});
        s->commit(QStringLiteral("Pinceau"));
        img::IndexedOptions o;
        o.palette = img::PaletteKind::Exact;
        o.forced = img::ForcedColors::None;
        QVERIFY(img::convertToIndexed(d, o, "Index", "Fond"));
        s->commit(QStringLiteral("Couleurs indexées"));
        QVERIFY(img::isIndexLayer(d, 0));
        const uint8_t locks = d.layer(0).locks;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto alpha = [&](int x, int y) { return int(d.layer(0).pixels.pixel(x - d.layer(0).x, y - d.layer(0).y).a); };
        QCOMPARE(alpha(75, 30), 0);
        w.tools().foreground = Qt::black;
        w.setTool(Tool::Brush);
        w.tools().brush.size = 8;
        w.tools().brush.hardness = 1;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(75, 15));
        QCOMPARE(alpha(75, 15), 0);
        w.setTool(Tool::Pencil);
        w.tools().pencil.size = 8;
        w.tools().pencil.hardness = 1;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(75, 30));
        QCOMPARE(alpha(75, 30), 255);
        QCOMPARE(alpha(75, 45), 0);
        QCOMPARE(d.layer(0).locks, locks);
        s->undo();
        QCOMPARE(alpha(75, 30), 0);
    }

    // Taille pilotée par la pression, sans stylet : un avertissement sur sa ligne seulement ; ni quand la Pose remplace la
    // pression, ni une fois un stylet vu (PhotoCraft #27466)
    void penPressureWarnsWithoutAPen()
    {
        MainWindow w;
        QVERIFY(open(w));
        w.setTool(Tool::Brush);
        w.tools().penSeen = false;
        img::BrushSettings& b = w.tools().brush;
        b.pressureSize = b.pressureOpacity = false;
        b.shapeDynamics.enabled = true;
        b.pose = {};
        b.shapeDynamics.size.control = b.shapeDynamics.roundness.control = img::BrushControl::Off;
        auto* panel = w.findChild<BrushSettingsPanel*>();
        QVERIFY(panel);
        panel->refresh();
        const auto mark = [&](const char* name) { return panel->findChild<QLabel*>(QLatin1String(name)); };
        const auto shown = [&](const char* name) { return !mark(name)->isHidden(); };
        auto* size = panel->findChild<QComboBox*>(QStringLiteral("sizeControl"));
        QVERIFY(!shown("sizeControlOverride"));
        const auto pressure = static_cast<int>(img::BrushControl::PenPressure);
        size->setCurrentIndex(size->findData(pressure));
        auto* round = panel->findChild<QComboBox*>(QStringLiteral("roundnessControl"));
        round->setCurrentIndex(round->findData(pressure));
        QVERIFY(shown("sizeControlOverride") && !shown("roundnessControlOverride"));
        const QString why = QStringLiteral("La pression de la plume demande un stylet ; aucun n'a encore servi");
        QCOMPARE(mark("sizeControlOverride")->accessibleName(), why);
        QCOMPARE(mark("sizeControlOverride")->toolTip(), why);
        QVERIFY(size->isEnabled());
        b.pose.enabled = b.pose.overridePressure = true;
        panel->refresh();
        QVERIFY(!shown("sizeControlOverride"));
        b.pose = {};
        panel->refresh();
        QVERIFY(shown("sizeControlOverride"));
        b.pressureSize = true; // le bouton de la barre garde son propre avertissement
        panel->refresh();
        QVERIFY(shown("sizeControlOverride") && mark("sizeControlOverride")->accessibleName() != why);
        b.pressureSize = false;
        w.tools().penSeen = true;
        panel->refresh();
        QVERIFY(!shown("sizeControlOverride"));
    }

    // Dégradé classique : l'aperçu de la barre suit l'Opacité ; le mode Dégradé, sans ce champ, ne change pas (PhotoCraft #18644)
    void classicGradientSwatchFollowsOpacity()
    {
        MainWindow w;
        QVERIFY(open(w));
        w.setTool(Tool::Gradient);
        auto* bar = w.findChild<OptionsBar*>();
        auto* preview = bar->findChild<QToolButton*>(QStringLiteral("gradientPreview"));
        auto* kind = bar->findChild<QComboBox*>(QStringLiteral("gradientKind"));
        const auto picture = [&] { return preview->icon().pixmap(72, 16).toImage(); };
        w.tools().foreground = Qt::black;
        w.tools().gradient.opacity = 100;
        w.tools().gradient.classic = false;
        bar->refresh();
        const QImage full = picture();
        w.tools().gradient.opacity = 20;
        bar->refresh();
        QCOMPARE(picture(), full);
        kind->setCurrentIndex(1);
        const QImage faint = picture();
        QVERIFY(faint.pixelColor(3, 8).lightness() > 140 && full.pixelColor(3, 8).lightness() < 60);
        w.tools().gradient.opacity = 100;
        bar->refresh();
        QCOMPARE(picture(), full);
        w.tools().gradient.opacity = 20;
        bar->refresh();
        kind->setCurrentIndex(0);
        QCOMPARE(picture(), full);
        w.tools().gradient.opacity = 100;
    }

    // Les sélecteurs du premier plan et de l'arrière-plan s'ouvrent où le dernier des deux s'est fermé, OK ou Annuler
    // (PhotoCraft #19689)
    void toolColourPickersShareTheirPlace()
    {
        MainWindow w;
        QVERIFY(open(w));
        ColorWell* well = nullptr;
        for (auto* c : w.findChildren<ColorWell*>())
            if (c->isVisible()) well = c;
        QVERIFY(well);
        const auto visit = [&](bool foreground, QPoint to, bool accept) {
            QPoint at;
            QTimer::singleShot(50, &w, [&] {
                auto* dlg = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                at = dlg->pos();
                dlg->move(to);
                accept ? dlg->accept() : dlg->reject();
            });
            QTest::mouseClick(well, Qt::LeftButton, {}, foreground ? QPoint(6, 6) : (well->width() > 45 ? QPoint(54, 54) : QPoint(37, 37)));
            return at;
        };
        visit(true, {40, 30}, true);
        QCOMPARE(visit(false, {70, 50}, false), QPoint(40, 30));
        QCOMPARE(visit(true, {100000, 100000}, true), QPoint(70, 50));
        const QRect room = w.screen()->availableGeometry();
        const QPoint back = visit(true, {40, 30}, true);
        QVERIFY(back.x() < room.right() && back.y() < room.bottom()); // ramenée dans l'écran
        // Une autre couleur garde sa place à elle
        QPoint other;
        QTimer::singleShot(50, &w, [&] {
            other = QApplication::activeModalWidget()->pos();
            qobject_cast<QDialog*>(QApplication::activeModalWidget())->reject();
        });
        ColorPickerDialog::getColor(Qt::red, &w, QStringLiteral("Couleur"));
        QVERIFY(other != QPoint(40, 30));
    }

    // « Effacer de l'historique » avec une source d'une autre taille d'image : grisée et décochée, choix gardé ; la gomme
    // efface, Alt reçoit l'alerte, Annuler rend tout (PhotoCraft #17691)
    void eraseToHistoryNeedsTheSameSize()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 100, 60);
        QVERIFY(canvas);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 100, 60}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Pinceau"));
        QVERIFY(s->setHistorySource(s->history().index()));
        w.setTool(Tool::Eraser);
        w.tools().eraserMode = EraserMode::Brush;
        w.tools().eraser.size = 10;
        w.tools().eraser.hardness = 1;
        w.tools().eraseToHistory = true;
        auto* bar = w.findChild<OptionsBar*>();
        bar->refresh();
        QCheckBox* box = nullptr;
        for (QCheckBox* c : w.findChildren<QCheckBox*>())
            if (c->text() == QStringLiteral("Effacer de l'historique")) box = c;
        QVERIFY(box && box->isEnabled() && box->isChecked());
        s->resizeCanvas(QRect(0, 0, 90, 60), {255, 255, 255, 255});
        QTRY_VERIFY(!box->isEnabled());
        QVERIFY(!box->isChecked());
        bar->refresh();
        emit bar->changed();
        QVERIFY(!box->isChecked() && w.tools().eraseToHistory);
        const auto alpha = [&](int x, int y) {
            const img::Layer& l = *d.activeLayer();
            return int(l.pixels.pixel(x - l.x, y - l.y).a);
        };
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        for (const bool stored : {true, false}) {
            w.tools().eraseToHistory = stored;
            const int states = s->history().index();
            QCOMPARE(alpha(40, 30), 255);
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(40, 30));
            QCOMPARE(alpha(40, 30), 255);
            QCOMPARE(s->history().index(), states);
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at(40, 30));
            QCOMPARE(alpha(40, 30), 0);
            QCOMPARE(s->history().index(), states + 1);
            QCOMPARE(w.tools().eraseToHistory, stored);
            s->undo();
        }
        w.tools().eraseToHistory = true;
        s->undo();
        QCOMPARE(d.width(), 100);
        QTRY_VERIFY(box->isEnabled() && box->isChecked());
        w.tools().eraseToHistory = false;
    }

    // Panneau Informations pendant un tracé du Dégradé : le classique montre sa fin, ses écarts, son angle et sa longueur, sans
    // couleur ; un nouveau calque garde les valeurs du point d'appui jusqu'au relâchement (PhotoCraft #17535)
    void gradientDragInInfoPanel()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 600, 500);
        QVERIFY(canvas);
        w.setRulerUnit(0);
        w.setTool(Tool::Gradient);
        auto* info = w.findChild<InfoPanel*>();
        QVERIFY(info);
        const auto text = [&](const char* name) { return info->findChild<QLabel*>(QLatin1String(name))->text(); };
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}); };
        const auto colour = [&] { return info->text().contains(QStringLiteral("255")); };
        w.tools().gradient.classic = true;
        const int states = canvas->session()->history().index();
        QMouseEvent press(QEvent::MouseButtonPress, at(499.25, 399.25), canvas->mapToGlobal(at(499.25, 399.25)), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(canvas, &press);
        move(canvas, at(99.25, 299.25));
        QTRY_COMPARE(text("infoX"), QStringLiteral("99"));
        QCOMPARE(text("infoY"), QStringLiteral("299"));
        QCOMPARE(text("infoWidth"), QStringLiteral("-400"));
        QCOMPARE(text("infoHeight"), QStringLiteral("-100"));
        QCOMPARE(text("infoAngle"), QLocale().toString(166.0, 'f', 1) + QStringLiteral("°"));
        QCOMPARE(text("infoLength"), QLocale().toString(412.31, 'f', 2));
        QVERIFY(!colour());
        // Vers la gauche : +180° ; avec Maj, la fin est le pied du pointeur sur le rayon à 45° le plus proche
        move(canvas, at(102.25, 247.25), Qt::ShiftModifier);
        QTRY_COMPARE(text("infoX"), QStringLiteral("102"));
        QCOMPARE(text("infoY"), QStringLiteral("399"));
        QCOMPARE(text("infoAngle"), QLocale().toString(180.0, 'f', 1) + QStringLiteral("°"));
        QCOMPARE(text("infoLength"), QLocale().toString(397.0, 'f', 2));
        QTest::keyClick(canvas, Qt::Key_Escape);
        QTRY_VERIFY(info->findChild<QLabel*>(QStringLiteral("infoAngle"))->isHidden() || !info->findChild<QLabel*>(QStringLiteral("infoAngle"))->isVisibleTo(info));
        QTRY_VERIFY(colour());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(102.25, 247.25).toPoint());
        QCOMPARE(canvas->session()->history().index(), states);

        // Nouveau calque Dégradé : le point d'appui, puis le pointeur
        w.tools().gradient.classic = false;
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(100, 100).toPoint());
        move(canvas, at(300, 200));
        QTest::qWait(60);
        move(canvas, at(320, 200));
        QTest::qWait(60);
        QVERIFY(std::abs(text("infoX").toInt() - 100) <= 1 && std::abs(text("infoY").toInt() - 100) <= 1);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(320, 200).toPoint());
        QTRY_VERIFY(std::abs(text("infoX").toInt() - 320) <= 1 && std::abs(text("infoY").toInt() - 200) <= 1);
    }

    // Aide du Pinceau de sélection, dans l'image et autour (PhotoCraft #25439)
    void selectionBrushHint()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        w.setTool(Tool::SelectionBrush);
        QVERIFY(canvas->infoHint().contains(QStringLiteral("Pinceau de sélection")));
        QTranslator english;
        QVERIFY(english.load(QStringLiteral(":/i18n/imagine_en.qm")));
        QCOMPARE(english.translate("CanvasWidget", canvas->infoHint().toUtf8().constData()),
                 QStringLiteral("Click and drag to mark an area with the Selection Brush. Shift, Alt and Ctrl change the selection options."));
    }

    // Pot de peinture : le clic droit montre ses modes, aucun coché ; un mode choisi ne remplit rien. Maj + clic droit garde la
    // liste cochée (PhotoCraft #12530)
    void bucketRightClickModes()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        w.setTool(Tool::PaintBucket);
        w.tools().bucket.mode = img::BlendMode::Normal;
        w.findChild<OptionsBar*>()->refresh();
        const int states = canvas->session()->history().index();
        const auto rightClick = [&](Qt::KeyboardModifiers mods) {
            const QPoint at = canvas->fromDoc({200, 150}).toPoint();
            QContextMenuEvent e(QContextMenuEvent::Mouse, at, canvas->mapToGlobal(at), mods);
            QApplication::sendEvent(canvas, &e);
        };
        const auto checked = [](const QMenu* menu) {
            return std::ranges::count_if(menu->actions(), [](const QAction* a) { return a->isChecked(); });
        };
        rightClick({});
        QMenu* menu = modeMenu();
        QVERIFY(menu);
        QCOMPARE(checked(menu), 0);
        QAction* multiply = nullptr;
        for (QAction* a : menu->actions())
            if (a->text() == QStringLiteral("Produit")) multiply = a;
        QVERIFY(multiply);
        multiply->trigger();
        QPointer<QMenu> gone(menu);
        menu->close();
        QTRY_VERIFY(!gone);
        QCOMPARE(w.tools().bucket.mode, img::BlendMode::Multiply);
        QCOMPARE(canvas->session()->history().index(), states);
        rightClick(Qt::ShiftModifier);
        menu = modeMenu();
        QVERIFY(menu);
        QCOMPARE(checked(menu), 1);
        gone = menu;
        menu->close();
        QTRY_VERIFY(!gone);
        w.tools().bucket.mode = img::BlendMode::Normal;
    }
};

static const UiTestsIn<UiTest423Peinture> registered;

#include "test_423_peinture.moc"

#include "common.h"

class UiTest403ObjetsA : public UiTests {
    Q_OBJECT
private slots:
    // Annuler et Rétablir reprennent les pas de la boîte ouverte, sans toucher au document (PhotoCraft #29243)
    void openBoxUndoSteps()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        QTRY_VERIFY(c->width() > 100);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({100, 80, 120, 90}, {255, 0, 0, 255});
        s->notifyPixels(QRect(100, 80, 120, 90));
        s->commit(QStringLiteral("Pinceau"));
        const int base = s->history().index();
        TransformState& t = w.tools().transform;
        QAction* undo = w.command(QStringLiteral("edit.undo"));
        QAction* redo = w.command(QStringLiteral("edit.redo"));
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(c->isTransforming());
        const QPointF start(t.x, t.y);
        const auto moved = [&] { return QPointF(t.x, t.y) - start; };
        // Rien à reprendre : les commandes sont grisées et la boîte reste
        QTRY_VERIFY(!undo->isEnabled() && !redo->isEnabled());
        t.x += 30;
        emit c->transformChanged();
        t.scaleX = 1.5;
        emit c->transformChanged();
        QTRY_VERIFY(undo->isEnabled());
        undo->trigger();
        QVERIFY(c->isTransforming());
        QCOMPARE(t.scaleX, 1.0);
        QCOMPARE(moved(), QPointF(30, 0));
        // Des flèches rapprochées ne font qu'un pas
        QTest::keyClick(c, Qt::Key_Down);
        QTest::keyClick(c, Qt::Key_Down);
        QTest::keyClick(c, Qt::Key_Down);
        QCOMPARE(moved(), QPointF(30, 3));
        undo->trigger();
        QCOMPARE(moved(), QPointF(30, 0));
        undo->trigger();
        QCOMPARE(moved(), QPointF());
        QTRY_VERIFY(!undo->isEnabled() && redo->isEnabled());
        // L'interpolation n'est pas un pas, et n'est pas reprise
        t.method = img::Resample::Nearest;
        emit c->transformChanged();
        QVERIFY(!undo->isEnabled() && redo->isEnabled());
        redo->trigger();
        QCOMPARE(moved(), QPointF(30, 0));
        QVERIFY(t.method == img::Resample::Nearest);
        redo->trigger();
        QCOMPARE(moved(), QPointF(30, 3));
        QCOMPARE(s->history().index(), base);
        QTest::keyClick(c, Qt::Key_Escape);
        QVERIFY(!c->isTransforming());
        QCOMPARE(s->history().index(), base);
        // Edition › Transformation › Déformation : Annuler revient à la grille de l'ouverture et y reste
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        QVERIFY(t.warp);
        const img::Warp opened = *t.warp;
        c->setWarpGrid(3);
        QVERIFY(!(*t.warp == opened));
        undo->trigger();
        QVERIFY(c->isTransforming() && t.warp && *t.warp == opened);
        undo->trigger();
        QVERIFY(c->isTransforming() && t.warp);
        c->cancelTransform();
        QCOMPARE(s->history().index(), base);
    }

    // Suppr sur des points choisis d'une forme dynamique : Non les garde tous, Oui les retire tous (PhotoCraft #27026)
    void deleteLiveShapeAnchors()
    {
        QSettings().remove(QStringLiteral("dialogs/liveShapeToPathSkip"));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        QTRY_VERIFY(c->width() > 100);
        Session* s = c->session();
        const auto live = img::liveRect(100, 80, 160, 100, {});
        s->newShapeLayer(img::livePath(live), {255, 0, 0, 255}, QStringLiteral("Rectangle"), {}, {}, true, live);
        const auto mask = [&]() -> const img::VectorMask& { return *s->doc().activeLayer()->vmask; };
        const int base = s->history().index();
        w.setTool(Tool::DirectSelection);
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        // Un cadre autour des deux coins du haut
        QTest::mousePress(c, Qt::LeftButton, {}, at(80, 60));
        QTest::mouseMove(c, at(200, 90));
        QTest::mouseMove(c, at(280, 100));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(280, 100));
        QCOMPARE(c->pathSelection().size(), size_t(2));
        int asked = 0;
        const auto answer = [&](QMessageBox::StandardButton button) {
            QTimer::singleShot(0, [&asked, button] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box && box->objectName() == QStringLiteral("liveShapePrompt"));
                ++asked;
                box->button(button)->click();
            });
        };
        answer(QMessageBox::No);
        QTest::keyClick(c, Qt::Key_Delete);
        QCOMPARE(asked, 1);
        QVERIFY(img::liveShape(mask()));
        QCOMPARE(c->pathSelection().size(), size_t(2));
        QCOMPARE(s->history().index(), base);
        answer(QMessageBox::Yes);
        QTest::keyClick(c, Qt::Key_Delete);
        QCOMPARE(asked, 2);
        QVERIFY(!img::liveShape(mask()));
        QCOMPARE(mask().path.subpaths.size(), size_t(1));
        QCOMPARE(mask().path.subpaths[0].knots.size(), size_t(2));
        QCOMPARE(s->history().index(), base + 1);
    }

    // Un clic hors de la boîte : la table de montage et les pixels d'un autre calque valident, le vide proche tient la boîte
    // (PhotoCraft #25012, #28323, #11100)
    void clickOutsideBox()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        QTRY_VERIFY(c->width() > 100);
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        Session* s = c->session();
        const auto add = [&](const img::Rect& r) {
            s->addLayer();
            s->doc().activeLayer()->pixels.fillRect(r, {255, 0, 0, 255});
            s->notifyPixels(toQRect(r));
            s->commit(QStringLiteral("Pinceau"));
        };
        add({300, 100, 60, 60});
        add({100, 100, 60, 60});
        const int active = s->doc().active();
        TransformState& t = w.tools().transform;
        w.setTool(Tool::Move);
        const auto click = [&](double x, double y) { QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({x, y}).toPoint()); };
        const auto open = [&](const char* id) {
            w.command(QLatin1String(id))->trigger();
            t.x += 5;
            emit c->transformChanged();
        };
        // Mode libre, tout près de la boîte droite : elle reste ouverte, sur le vide comme sur un autre calque
        open("edit.freeTransform");
        click(130, 220);
        QVERIFY(c->isTransforming());
        click(330, 130);
        QVERIFY(c->isTransforming());
        c->cancelTransform();
        // Homothétie : le vide du document la garde, un autre calque la valide sans être choisi
        open("edit.transform.scale");
        click(130, 220);
        QVERIFY(c->isTransforming());
        const int base = s->history().index();
        click(330, 130);
        QVERIFY(!c->isTransforming());
        QCOMPARE(s->history().index(), base + 1);
        QCOMPARE(s->doc().active(), active);
        s->undo();
        // Sur la table de montage aussi
        open("edit.transform.scale");
        click(-30, 130);
        QVERIFY(!c->isTransforming());
        QCOMPARE(s->history().index(), base + 1);
        s->undo();
        // Un glisser au même endroit n'est pas un clic
        open("edit.transform.rotate");
        QTest::mousePress(c, Qt::LeftButton, {}, c->fromDoc({330, 130}).toPoint());
        QTest::mouseMove(c, c->fromDoc({330, 180}).toPoint());
        QTest::mouseMove(c, c->fromDoc({330, 230}).toPoint());
        QTest::mouseRelease(c, Qt::LeftButton, {}, c->fromDoc({330, 230}).toPoint());
        QVERIFY(c->isTransforming());
        QVERIFY(t.angle != 0);
        c->cancelTransform();
    }

    // Avec un plan de travail, seul un clic hors du plan valide, même dans l'image (PhotoCraft #17019)
    void clickOutsideArtboards()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        QTRY_VERIFY(c->width() > 100);
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->group = true;
        s->doc().activeLayer()->artboard.emplace().rect = {60, 40, 280, 200};
        for (const img::Rect r : {img::Rect{260, 100, 50, 50}, img::Rect{100, 100, 50, 50}}) {
            s->addLayer();
            s->doc().activeLayer()->pixels.fillRect(r, {255, 0, 0, 255});
            s->notifyPixels(toQRect(r));
            s->commit(QStringLiteral("Pinceau"));
        }
        w.setTool(Tool::Move);
        const auto click = [&](double x, double y) { QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({x, y}).toPoint()); };
        w.command(QStringLiteral("edit.transform.scale"))->trigger();
        w.tools().transform.x += 5;
        emit c->transformChanged();
        const int base = s->history().index();
        click(285, 125); // sur un autre calque, dans le plan
        QVERIFY(c->isTransforming());
        click(200, 280); // dans l'image, sous le plan
        QVERIFY(!c->isTransforming());
        QCOMPARE(s->history().index(), base + 1);
    }

    // La boîte de l'échelle basée sur le contenu : ni autre transformation, ni rotation ; sa barre des tâches se montre (PhotoCraft #30936)
    void scaleBoxCommands()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        QTRY_VERIFY(c->width() > 100);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({60, 50, 120, 90}, {255, 0, 0, 255});
        s->notifyPixels(QRect(60, 50, 120, 90));
        s->commit(QStringLiteral("Pinceau"));
        const auto on = [&](const char* id) { return w.command(QLatin1String(id))->isEnabled(); };
        QTRY_VERIFY(on("edit.contentAwareScale") && on("edit.freeTransform") && on("edit.transform.rotate90Cw"));
        w.command(QStringLiteral("edit.contentAwareScale"))->trigger();
        QVERIFY(c->isTransforming());
        for (const char* id : {"edit.contentAwareScale", "edit.freeTransform", "edit.transform.scale", "edit.transform.warp", "edit.transform.rotate90Cw", "edit.transform.flipHorizontal"})
            QTRY_VERIFY2(!on(id), id);
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("transform"));
        c->cancelTransform();
        QTRY_VERIFY(on("edit.contentAwareScale") && on("edit.freeTransform") && on("edit.transform.rotate90Cw"));
    }

    // Transformer à nouveau a son nom dans l'historique (PhotoCraft #17860) ; le Déplacement au repos a son conseil (#25469)
    void againNameAndMoveHint()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        QTRY_VERIFY(c->width() > 100);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({20, 20, 40, 40}, {255, 0, 0, 255});
        s->notifyPixels(QRect(20, 20, 40, 40));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::Move);
        QVERIFY(!c->infoHint().isEmpty());
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        w.tools().transform.x += 25;
        emit c->transformChanged();
        QVERIFY(c->commitTransform());
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        QCOMPARE(label(), QStringLiteral("Transformation manuelle"));
        w.command(QStringLiteral("edit.transform.again"))->trigger();
        QCOMPARE(img::contentBounds(*s->doc().activeLayer()).x, 70);
        QCOMPARE(label(), QStringLiteral("Répéter la transformation"));
    }

    // La police absente du texte visé se montre entre crochets (PhotoCraft #18327)
    void missingFontInBrackets()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 200, true);
        Session* s = c->session();
        img::TextContent text;
        text.text = "Bonjour";
        text.family = QFontDatabase::families().constFirst().toStdString();
        s->newTextLayer(text);
        s->commit(QStringLiteral("Texte"));
        const int plain = s->doc().active();
        text.family = "Police Absente 403";
        text.style = "Demi";
        s->newTextLayer(text);
        s->commit(QStringLiteral("Texte"));
        const int absent = s->doc().active();
        w.setTool(Tool::Type);
        const auto shown = [&](const QString& name) -> QComboBox* {
            for (auto* box : w.findChildren<QComboBox*>(name))
                if (box->isVisible()) return box;
            return nullptr;
        };
        s->setActiveLayer(absent);
        QTRY_VERIFY(shown(QStringLiteral("textFamily")));
        QTRY_COMPARE(shown(QStringLiteral("textFamily"))->currentText(), QStringLiteral("[Police Absente 403]"));
        QCOMPARE(shown(QStringLiteral("textStyle"))->placeholderText(), QStringLiteral("[Demi]"));
        QCOMPARE(shown(QStringLiteral("textStyle"))->currentIndex(), -1);
        QCOMPARE(s->doc().layer(absent).text->style, std::string("Demi")); // montrer ne change rien
        s->setActiveLayer(plain);
        QTRY_COMPARE(shown(QStringLiteral("textFamily"))->currentText(), QFontDatabase::families().constFirst());
        QVERIFY(shown(QStringLiteral("textStyle"))->placeholderText().isEmpty());
        QVERIFY(shown(QStringLiteral("textStyle"))->currentIndex() >= 0);
    }

    // Barre d'options : glisser sur un champ y choisit du texte, seul le libellé règle la valeur (PhotoCraft #16814)
    void optionsFieldSelectsText()
    {
        ValueScrub::install();
        QToolBar bar;
        auto* row = new QWidget;
        auto* layout = new QHBoxLayout(row);
        auto* name = new QLabel(QStringLiteral("Opacité"));
        auto* field = new QSpinBox;
        field->setRange(0, 1000);
        field->setValue(200);
        layout->addWidget(name);
        layout->addWidget(field);
        bar.addWidget(row);
        bar.show();
        QVERIFY(QTest::qWaitForWindowExposed(&bar));
        const auto drag = [](QWidget* on, QPoint from, QPoint to) {
            QTest::mousePress(on, Qt::LeftButton, {}, from);
            for (const QPoint p : {(from + to) / 2, to}) {
                QMouseEvent move(QEvent::MouseMove, QPointF(p), on->mapToGlobal(QPointF(p)), Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(on, &move);
            }
            QTest::mouseRelease(on, Qt::LeftButton, {}, to);
        };
        auto* line = field->findChild<QLineEdit*>();
        drag(line, {1, line->height() / 2}, {line->width() - 2, line->height() / 2});
        QCOMPARE(field->value(), 200);
        QCOMPARE(line->selectedText(), QStringLiteral("200"));
        drag(name, {4, name->height() / 2}, {24, name->height() / 2});
        QCOMPARE(field->value(), 220);
    }

    // Une lettre d'outil tapée dans Adoucissement rend la valeur d'avant et prend l'outil (PhotoCraft #18133)
    void featherToolLetters()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        const auto field = [&]() -> QDoubleSpinBox* {
            for (auto* box : w.findChildren<QDoubleSpinBox*>(QStringLiteral("selectionFeather")))
                if (box->isVisible()) return box;
            return nullptr;
        };
        for (const Tool tool : {Tool::RectMarquee, Tool::Lasso}) {
            w.setTool(tool);
            QTRY_VERIFY(field());
            QDoubleSpinBox* feather = field();
            feather->setValue(4);
            feather->setFocus();
            QTRY_VERIFY(feather->hasFocus());
            feather->selectAll();
            QTest::keyClicks(feather, QStringLiteral("12"));
            QCOMPARE(feather->value(), 12.0);
            QTest::keyClick(feather, Qt::Key_X); // une lettre d'unité ne prend rien
            QCOMPARE(w.tools().tool, tool);
            QVERIFY(feather->hasFocus());
            QTest::keyClick(feather, Qt::Key_V);
            QCOMPARE(w.tools().tool, Tool::Move);
            QVERIFY(c->hasFocus());
            w.setTool(tool);
            QCOMPARE(field()->value(), 4.0);
            // Une lettre sans outil abandonne seulement la saisie
            field()->setFocus();
            QTest::keyClick(field(), Qt::Key_D);
            QCOMPARE(w.tools().tool, tool);
            QVERIFY(!field()->hasFocus());
        }
    }
};

static const UiTestsIn<UiTest403ObjetsA> registered;

#include "test_403_objetsa.moc"

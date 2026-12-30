#include "common.h"

#include "../../src/ui/propertiespanel.h"

// Roue dentée de l'Ellipse, menu des Niveaux, taille des glyphes et champs repris de PhotoCraft, lot 464
class UiTest464Calques : public UiTests {
    Q_OBJECT

    static CanvasWidget* opened(MainWindow& w, int width, int height)
    {
        w.resize(1400, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true);
        c->zoomTo(1, QRectF(c->rect()).center());
        auto extras = c->extras();
        extras.snap = false;
        c->setExtras(extras);
        return c;
    }
    // Un glisser, les touches enfoncées après son début
    static void drag(CanvasWidget* c, QPointF from, QPointF to, Qt::KeyboardModifiers mods = {})
    {
        const auto at = [&](QPointF p) { return c->fromDoc(p).toPoint(); };
        const auto move = [&](QPointF p) {
            QMouseEvent e(QEvent::MouseMove, QPointF(at(p)), c->mapToGlobal(QPointF(at(p))), Qt::NoButton, Qt::LeftButton, mods);
            QApplication::sendEvent(c, &e);
        };
        QTest::mousePress(c, Qt::LeftButton, {}, at(from));
        move((from + to) / 2);
        move(to);
        QTest::mouseRelease(c, Qt::LeftButton, mods, at(to));
    }

private slots:
    // Roue dentée de l'Ellipse : cercle, taille fixe, proportions et centre, à part de celle du Rectangle ; Créer une ellipse suit À
    // partir du centre et l'allume (PhotoCraft #13233)
    void ellipseGear()
    {
        MainWindow w;
        CanvasWidget* c = opened(w, 300, 200);
        QVERIFY(c);
        Session* s = c->session();
        w.setTool(Tool::EllipseShape);
        w.tools().shape.mode = ToolState::ShapeMode::Shape;
        const auto drawn = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}) {
            const int before = s->history().index();
            drag(c, a, b, mods);
            if (s->history().index() == before) return QRectF();
            const auto r = *s->doc().activeLayer()->vmask->path.controlBounds();
            s->undo();
            return QRectF(QPointF(r[0], r[1]), QPointF(r[2], r[3]));
        };
        const auto radio = [&](const char* name) { return w.findChild<QAbstractButton*>(QLatin1String(name)); };
        const auto field = [&](const char* name) { return w.findChild<QDoubleSpinBox*>(QLatin1String(name)); };
        const auto& gear = w.tools().shape.ellipse;
        QCOMPARE(radio("ellipseSquare")->text(), QStringLiteral("Cercle (tracé du diamètre ou du rayon)"));
        radio("ellipseSquare")->click();
        QCOMPARE(gear.constraint, ToolState::ShapeGear::Square);
        QCOMPARE(drawn({40, 30}, {60, 40}), QRectF(40, 30, 10, 10));
        QCOMPARE(drawn({40, 30}, {60, 40}, Qt::ShiftModifier), QRectF(40, 30, 20, 10)); // Maj l'enlève
        radio("ellipseFixed")->click();
        field("ellipseFixedWidth")->setValue(12);
        field("ellipseFixedHeight")->setValue(6);
        QCOMPARE(drawn({60, 40}, {90, 80}), QRectF(90, 80, 12, 6)); // posée sous le pointeur, comme le Rectangle
        radio("ellipseRatio")->click();
        field("ellipseRatioWidth")->setValue(2);
        QCOMPARE(drawn({40, 30}, {60, 50}), QRectF(40, 30, 20, 10));
        // L'outil prédéfini garde la roue dentée ; Réinitialiser l'outil ne touche que la sienne
        const QVariantMap kept = captureToolOptions(w.tools(), Tool::EllipseShape);
        QCOMPARE(w.tools().shape.constraint, ToolState::ShapeGear::Unconstrained);
        w.tools().shape.constraint = ToolState::ShapeGear::Square;
        resetTool(w.tools(), Tool::EllipseShape);
        QVERIFY(gear.constraint == ToolState::ShapeGear::Unconstrained && gear.ratioWidth == 1);
        QCOMPARE(w.tools().shape.constraint, ToolState::ShapeGear::Square);
        QCOMPARE(drawn({40, 30}, {60, 40}), QRectF(40, 30, 20, 10)); // le carré du Rectangle ne la contraint pas
        QVERIFY(applyToolOptions(w.tools(), Tool::EllipseShape, kept).isEmpty());
        QVERIFY(gear.constraint == ToolState::ShapeGear::Proportional && gear.ratioWidth == 2 && gear.fixedWidth == 12 && gear.fixedHeight == 6);
        resetTool(w.tools(), Tool::EllipseShape);
        resetTool(w.tools(), Tool::Rectangle);
        // Créer une ellipse
        const auto create = [&](bool expected, bool checked, bool accept) {
            QTimer::singleShot(0, this, [=] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([=] { accept ? dlg->accept() : dlg->reject(); });
                auto* box = dlg->findChild<QCheckBox*>(QStringLiteral("fromCenter"));
                QCOMPARE(box->isChecked(), expected);
                box->setChecked(checked);
                // Tab va de Largeur à Hauteur (PhotoCraft #33980)
                auto* width = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("shapeWidth"));
                QVERIFY(QTest::qWaitForWindowActive(dlg));
                width->setFocus();
                QTest::keyClick(width, Qt::Key_Tab);
                QTRY_VERIFY(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("shapeHeight"))->hasFocus());
            });
            emit c->shapeDialogRequested(QPointF(100, 100));
        };
        create(false, true, false);
        QVERIFY(!gear.fromCenter);
        create(false, true, true);
        QVERIFY(gear.fromCenter && !w.tools().shape.fromCenter);
        create(true, false, true); // décochée, elle ne sert que cette fois
        QVERIFY(gear.fromCenter);
        s->setActiveLayer(0);
        QCOMPARE(drawn({40, 30}, {50, 35}), QRectF(30, 25, 20, 10));
        QCOMPARE(drawn({40, 30}, {50, 35}, Qt::AltModifier), QRectF(40, 30, 10, 5));
        s->setUnsaved(false);
    }

    // Conversion de point : la barre d'espace déplace le point avec les tangentes qu'on tire (PhotoCraft #33082)
    void convertPointSpace()
    {
        MainWindow w;
        CanvasWidget* c = opened(w, 400, 400);
        QVERIFY(c);
        Session* s = c->session();
        img::Subpath square;
        square.closed = true;
        square.knots = {img::Knot::corner(100, 100), img::Knot::corner(300, 100), img::Knot::corner(300, 300), img::Knot::corner(100, 300)};
        s->newPath(QStringLiteral("T"));
        s->pathAt(0)->subpaths = {square};
        s->pathEdited(QStringLiteral("essai"));
        s->setActivePath(0);
        w.setTool(Tool::ConvertPoint);
        const int before = s->history().index();
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        const auto near = [](img::PathPoint p, double x, double y) { return std::hypot(p.x - x, p.y - y) <= 1.0; };
        QTest::mousePress(c, Qt::LeftButton, {}, at(300, 100));
        QTest::mouseMove(c, at(340, 100));
        QTest::keyPress(c, Qt::Key_Space);
        QTest::mouseMove(c, at(340, 140));
        QTest::keyRelease(c, Qt::Key_Space);
        QTest::mouseMove(c, at(350, 140));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(350, 140));
        const img::Knot& k = s->paths()[0].path.subpaths[0].knots[1];
        QVERIFY2(near(k.anchor, 300, 140) && near(k.out, 350, 140) && near(k.in, 250, 140),
                 qPrintable(QStringLiteral("%1,%2 %3,%4 %5,%6").arg(k.anchor.x).arg(k.anchor.y).arg(k.out.x).arg(k.out.y).arg(k.in.x).arg(k.in.y)));
        QCOMPARE(s->history().index(), before + 1);
        s->undo();
        QVERIFY(near(s->paths()[0].path.subpaths[0].knots[1].anchor, 300, 100));
        s->setUnsaved(false);
    }

    // Créer un tracé consomme la sélection dans la même étape (PhotoCraft #31561)
    void workPathTakesSelection()
    {
        MainWindow w;
        Session* s = w.newDocument(200, 200, true)->session();
        s->combineSelection(img::Mask::rect(200, 200, {20, 20, 60, 60}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        const int before = s->history().index();
        QSignalSpy changed(s, &Session::selectionChanged);
        QVERIFY(s->workPathFromSelection(1));
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(s->history().label(before + 1), QStringLiteral("Créer un tracé"));
        QVERIFY(!s->doc().hasSelection() && changed.count() > 0);
        QCOMPARE(s->paths().size(), size_t(1));
        QVERIFY(!s->workPathFromSelection(1)); // plus rien à tracer
        s->undo();
        QVERIFY(s->doc().hasSelection() && s->doc().selection().at(50, 50) == 255 && s->paths().empty());
        s->redo();
        QVERIFY(!s->doc().hasSelection() && s->paths().size() == 1);
        s->reselect();
        QVERIFY(s->doc().hasSelection() && s->doc().selection().at(50, 50) == 255);
        s->setUnsaved(false);
    }

    // Flou optimisé donne ses limites en dixièmes (PhotoCraft #31997)
    void smartBlurAlert()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, true)->session();
        s->doc().activeLayer()->pixels.fillRect({10, 10, 20, 20}, {200, 60, 160, 255});
        s->notifyPixels(s->docRect());
        QStringList told;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            const auto close = qScopeGuard([dlg] { dlg->reject(); });
            for (auto* field : dlg->findChildren<QDoubleSpinBox*>()) {
                if (field->property("rangeAlert").toString() != QStringLiteral("Flou optimisé")) continue;
                auto* edit = field->findChild<QLineEdit*>();
                edit->selectAll();
                QTest::keyClicks(edit, QStringLiteral("200"));
                field->interpretText();
                QMessageBox* box = nullptr;
                QTRY_VERIFY((box = dlg->findChild<QMessageBox*>(QStringLiteral("rangeAlert"))));
                told << box->windowTitle() + u'|' + box->text();
                QCOMPARE(field->value(), 100.);
                delete box;
            }
        });
        w.command(QStringLiteral("filter.blur.smartBlur"))->trigger();
        const QLocale plain;
        const QString text = QStringLiteral("Flou optimisé|Une valeur comprise entre %1 et %2 est requise. La valeur la plus proche a été insérée.").arg(plain.toString(0.1, 'f', 1), plain.toString(100., 'f', 1));
        QCOMPARE(told, (QStringList{text, text}));
        s->setUnsaved(false);
    }

    // Le curseur Effilé du Flou de tracé a 20 % en son milieu (PhotoCraft #31527)
    void pathBlurTaper()
    {
        QSettings().remove(QStringLiteral("filter/blurGallery"));
        const auto clear = qScopeGuard([] { QSettings().remove(QStringLiteral("filter/blurGallery")); });
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(80, 60, true)->session();
        s->doc().activeLayer()->pixels.fillRect({10, 10, 40, 30}, {200, 60, 160, 255});
        s->notifyPixels(s->docRect());
        bool done = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { dlg->reject(); });
            auto* field = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("galleryTaper"));
            QVERIFY(field);
            ScaledSlider* slider = nullptr;
            for (auto* one : dlg->findChildren<ScaledSlider*>())
                if (one->scale() == TrackScale::PathTaper) slider = one;
            QVERIFY(slider && slider->isVisible());
            field->setValue(75);
            QCOMPARE(slider->value(), 75);
            QTest::mouseClick(slider, Qt::LeftButton, {}, slider->rect().center());
            QVERIFY2(std::abs(field->value() - 20) <= 1, qPrintable(QString::number(field->value())));
            QCOMPARE(trackPosition(TrackScale::PathTaper, 60, 0, 100), .75);
            done = true;
        });
        w.command(QStringLiteral("filter.blurGallery.pathBlur"))->trigger();
        QVERIFY(done);
        s->setUnsaved(false);
    }

    // Proportions des pixels : un nombre mal tapé ne retient pas OK ; il s'arrondit au millième ou prend la limite (PhotoCraft #27906)
    void pixelAspectTyping()
    {
        const auto key = QStringLiteral("view/pixelAspects");
        const QVariant saved = QSettings().value(key);
        const auto restore = qScopeGuard([&] { saved.isValid() ? QSettings().setValue(key, saved) : QSettings().remove(key); });
        const char dot = QLocale().decimalPoint().front().toLatin1();
        for (const auto& [typed, expected] : {std::pair{QStringLiteral("1.23456"), 1.235}, {QStringLiteral("0"), .1}, {QStringLiteral("100"), 10.}, {QString(), .1}, {QStringLiteral("2x"), 2.}}) {
            MainWindow w;
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            Session* s = w.newDocument(60, 40, true)->session();
            QTimer::singleShot(0, &w, [&, typed] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                auto* edit = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("pixelAspectFactor"))->findChild<QLineEdit*>();
                edit->setFocus();
                edit->selectAll();
                QTest::keyClick(edit, Qt::Key_Delete);
                QTest::keyClicks(edit, QString(typed).replace(u'.', QLatin1Char(dot)));
                QTest::keyClick(edit, Qt::Key_Return);
                if (dlg->isVisible()) {
                    dlg->reject();
                    QFAIL(qPrintable(typed));
                }
            });
            w.command(QStringLiteral("view.pixelAspectRatio.custom"))->trigger();
            QVERIFY2(std::abs(s->doc().pixelAspect.ratio - expected) < 1e-9, qPrintable(QStringLiteral("%1 : %2").arg(typed).arg(s->doc().pixelAspect.ratio)));
            s->setUnsaved(false);
        }
    }

    // Le menu d'un calque Niveaux : préréglages, options d'Auto, écrêtage et Réinitialiser, qui garde les composantes du mode
    // (PhotoCraft #25709)
    void levelsMenu()
    {
        const auto forget = qScopeGuard([] { QSettings().remove(QStringLiteral("properties/levelsClipping")); });
        QSettings().remove(QStringLiteral("properties/levelsClipping"));
        for (const char* mode : {"", "image.mode.lab", "image.mode.cmyk"}) {
            MainWindow w;
            w.resize(1300, 900);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            Session* s = w.newDocument(60, 40, true)->session();
            if (*mode) w.command(QLatin1String(mode))->trigger();
            img::Adjustment a{.kind = img::Adjustment::Kind::Levels};
            using Space = img::Adjustment::ToneSpace;
            a.toneSpace = !*mode ? Space::Rgb : QLatin1String(mode).endsWith(QLatin1String("lab")) ? Space::Lab : Space::Cmyk;
            const auto start = img::encodeAdjustment(a);
            a.levelsChannels[0].gamma = 1.5f;
            s->newAdjustmentLayer(a, QStringLiteral("Niveaux 1"), QStringLiteral("Niveaux"));
            const int layer = s->doc().active();
            PropertiesPanel* panel = w.propertiesPanel();
            QTRY_VERIFY(panel->adjustmentEditor() && panel->isVisible());
            const auto rows = [&](QMenu& menu) {
                w.panelMenuRows(QStringLiteral("properties"), menu);
                QStringList out;
                for (QAction* row : menu.actions()) out << (row->isSeparator() ? QStringLiteral("-") : row->text());
                return out;
            };
            QMenu menu;
            const QStringList expected{QStringLiteral("Sélection automatique du paramètre"), QStringLiteral("-"),
                                       QStringLiteral("Enregistrer le paramètre prédéfini de niveaux…"), QStringLiteral("Charger le paramètre prédéfini de niveaux…"),
                                       QStringLiteral("Supprimer le paramètre prédéfini actif"), QStringLiteral("-"), QStringLiteral("Options automatiques…"),
                                       QStringLiteral("Afficher l'écrêtage des points noir et blanc"), QStringLiteral("-"), QStringLiteral("Réinitialiser les niveaux")};
            QCOMPARE(rows(menu).mid(0, expected.size()), expected);
            const auto on = menu.actions();
            QVERIFY(!on[4]->isEnabled()); // aucun préréglage choisi
            QVERIFY(on[7]->isCheckable() && !on[7]->isChecked() && on[9]->isEnabled());
            w.command(QStringLiteral("panel.properties.levelsClipping"))->trigger();
            QVERIFY(PropertiesPanel::levelsClipping());
            PropertiesPanel::setLevelsClipping(false);
            const int before = s->history().count();
            w.command(QStringLiteral("panel.properties.resetLevels"))->trigger();
            QCOMPARE(s->history().count(), before + 1);
            QCOMPARE(img::encodeAdjustment(*s->doc().layer(layer).adjustment), start);
            QMenu after;
            rows(after);
            QVERIFY(!after.actions()[9]->isEnabled());
            s->setUnsaved(false);
        }
    }

    // Glisser le point noir montre l'écrêtage sans Alt quand le menu le demande, au panneau seulement (PhotoCraft #25709)
    void levelsClippingDrag()
    {
        const auto forget = qScopeGuard([] { QSettings().remove(QStringLiteral("properties/levelsClipping")); });
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, true)->session();
        s->newAdjustmentLayer({.kind = img::Adjustment::Kind::Levels}, QStringLiteral("Niveaux 1"), QStringLiteral("Niveaux"));
        PropertiesPanel* panel = w.propertiesPanel();
        QTRY_VERIFY(panel->adjustmentEditor() && panel->isVisible());
        auto* input = panel->adjustmentEditor()->findChild<QWidget*>(QStringLiteral("levelsInputBar"));
        QVERIFY(input);
        QList<img::ClippingPreview> shown;
        connect(s, &Session::clippingPreviewChanged, this, [&](img::ClippingPreview mode) { shown << mode; });
        using Mode = img::ClippingPreview;
        const int y = input->height() - 6;
        for (const bool on : {false, true}) {
            shown.clear();
            PropertiesPanel::setLevelsClipping(on);
            QTest::mousePress(input, Qt::LeftButton, {}, QPoint(8, y));
            QMouseEvent move(QEvent::MouseMove, QPointF(30, y), input->mapToGlobal(QPointF(30, y)), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(input, &move);
            QTest::mouseRelease(input, Qt::LeftButton, {}, QPoint(30, y));
            QCOMPARE(shown, on ? (QList<Mode>{Mode::Shadows, Mode::None}) : QList<Mode>());
        }
        s->setUnsaved(false);
    }

    // Les commandes Affiner du masque tiennent dans un panneau étroit (PhotoCraft 6dd95d75ff)
    void maskButtonsFit()
    {
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, true)->session();
        s->addLayer();
        w.command(QStringLiteral("layer.layerMask.revealAll"))->trigger();
        QWidget* refine = nullptr;
        QTRY_VERIFY((refine = w.propertiesPanel()->findChild<QWidget*>(QStringLiteral("maskRefine"))));
        QVERIFY2(refine->minimumSizeHint().width() <= 212, qPrintable(QString::number(refine->minimumSizeHint().width()))); // 220 moins les marges
        s->setUnsaved(false);
    }

    // Glyphes : deux boutons changent la taille du glyphe dans sa case, qui garde la sienne ; un groupe bas fait défiler le
    // panneau ; un récent garde sa police (PhotoCraft #30332, #30342, #30288)
    void glyphScale()
    {
        const auto clean = [] {
            for (const char* key : {"glyphs/recent", "glyphs/scale", "glyphs/size"}) QSettings().remove(QLatin1String(key));
        };
        clean();
        const auto after = qScopeGuard(clean);
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(400, 200, true)->session();
        w.command(QStringLiteral("window.panel.glyphs"))->trigger();
        GlyphsPanel* panel = w.glyphsPanel();
        QVERIFY(panel && panel->isVisible());
        panel->family()->setCurrentFont(QFont(QStringLiteral("DejaVu Sans")));
        auto* smaller = panel->findChild<QToolButton*>(QStringLiteral("glyphsSmaller"));
        auto* larger = panel->findChild<QToolButton*>(QStringLiteral("glyphsLarger"));
        QVERIFY(smaller && larger && smaller->isEnabled() && larger->isEnabled());
        const auto size = [&] { return panel->grid()->model()->index(0, 0).data(Qt::FontRole).value<QFont>().pixelSize(); };
        const QSize cell = panel->grid()->gridSize();
        const int start = size();
        larger->click();
        QVERIFY(size() > start && panel->grid()->gridSize() == cell);
        for (int i = 0; i < 10 && larger->isEnabled(); ++i) larger->click();
        QVERIFY(!larger->isEnabled() && smaller->isEnabled());
        QCOMPARE(QSettings().value(QStringLiteral("glyphs/scale")).toInt(), 150);
        for (int i = 0; i < 12 && smaller->isEnabled(); ++i) smaller->click();
        QVERIFY(!smaller->isEnabled() && size() < start && panel->grid()->gridSize() == cell);
        larger->click();
        QVERIFY(smaller->isEnabled());
        // Un groupe bas
        auto* area = panel->findChild<QScrollArea*>(QStringLiteral("glyphsScroll"));
        QVERIFY(area);
        area->setFixedHeight(120);
        QTRY_VERIFY(area->verticalScrollBar()->maximum() > 0);
        // Le récent inséré après un changement de police du panneau
        img::TextContent t;
        t.text = "ab";
        t.family = "DejaVu Sans";
        t.size = 30;
        t.m = {1, 0, 0, 1, 20, 100};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("t"));
        s->setActiveLayer(layer);
        QCOMPARE(panel->family()->currentFont().family(), QStringLiteral("DejaVu Sans"));
        emit panel->grid()->doubleClicked(panel->grid()->model()->index(40, 0));
        QTRY_COMPARE(panel->recent()->count(), 1);
        const auto styled = [&] { return s->doc().layer(layer).text->styleAt(int(QString::fromStdString(s->doc().layer(layer).text->text).size()) - 1).family; };
        QCOMPARE(styled(), std::string("DejaVu Sans"));
        const QString other = QFontDatabase::hasFamily(QStringLiteral("Inter")) ? QStringLiteral("Inter") : QStringLiteral("DejaVu Serif");
        if (!QFontDatabase::hasFamily(other)) QSKIP("Une seule police");
        panel->family()->setCurrentFont(QFont(other));
        QCOMPARE(panel->recent()->item(0)->font().family(), QStringLiteral("DejaVu Sans"));
        s->setUnsaved(false);
    }
};
static const UiTestsIn<UiTest464Calques> registered;

#include "test_464_calques.moc"

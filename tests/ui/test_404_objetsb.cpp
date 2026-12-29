#include "common.h"

#include <QFontComboBox>

// Règles reprises de PhotoCraft : couche dupliquée, étapes et motifs du document, boîte Contour, composants d'image, contours et
// repères affichés
class UiTest404ObjetsB : public UiTests {
    Q_OBJECT

    static void whenDialog(const QString& title, std::function<void(QDialog*)> act)
    {
        auto* timer = new QTimer;
        QObject::connect(timer, &QTimer::timeout, [timer, title, act] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg || dlg->windowTitle() != title) return;
            timer->stop();
            timer->deleteLater();
            act(dlg);
        });
        timer->start(10);
    }
    static QString label(const Session* s) { return QString::fromStdString(s->history().label(s->history().index())); }

private slots:
    // La copie d'une couche devient la cible, les yeux restent ; Annuler et Rétablir rendent la cible (PhotoCraft #27478)
    void duplicatedChannelIsTarget()
    {
        MainWindow w;
        Session* s = w.newDocument(60, 40, true)->session();
        s->selectMask(img::Mask::rect(60, 40, {5, 5, 20, 20}), QStringLiteral("Sélection"));
        s->saveSelection(-1, QStringLiteral("Forme"), img::Mask::Op::Replace);
        const int base = img::alphaBase(s->doc());
        QVERIFY(s->allColorsTargeted());
        QVERIFY(s->duplicateChannel(0, QStringLiteral("Rouge copie")));
        QCOMPARE(s->alphaTarget(), 1);
        QVERIFY(!s->doc().channels[1].visible && !s->doc().channels[0].visible && img::colorsShown(s->doc()) == 3);
        s->undo();
        QVERIFY(s->allColorsTargeted() && s->doc().channels.size() == 1);
        s->redo();
        QCOMPARE(s->alphaTarget(), 1);
        QVERIFY(!s->doc().channels[1].visible && img::colorsShown(s->doc()) == 3);
        // D'une couche alpha ciblée, seule à l'écran
        s->selectChannel(base, false);
        QVERIFY(s->duplicateChannel(base, QStringLiteral("Forme copie")));
        QCOMPARE(s->alphaTarget(), 2);
        QVERIFY(s->doc().channels[0].visible && !s->doc().channels[2].visible && img::colorsShown(s->doc()) == 0);
        s->undo();
        QCOMPARE(s->alphaTarget(), 0);
        // Celle du masque temporaire laisse la cible au masque
        s->selectChannel(-1, false);
        s->toggleQuickMask();
        QVERIFY(s->inQuickMask());
        const int target = s->alphaTarget(), row = base + int(s->doc().channels.size()) - 1;
        QVERIFY(s->isQuickMaskRow(row));
        QVERIFY(s->duplicateChannel(row, QStringLiteral("Temporaire")));
        QVERIFY(s->inQuickMask() && s->alphaTarget() == target + 1 && s->doc().channels.back().quickMask);
    }

    // X et Y du panneau Propriétés : une transformation pour un objet dynamique, un déplacement sinon (PhotoCraft #31368)
    void smartObjectPlaceStep()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(200, 100, true)->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({20, 30, 40, 20}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Peindre"));
        auto* p = qobject_cast<PropertiesPanel*>(w.panel(QStringLiteral("properties")));
        QVERIFY(p);
        const auto place = [&](const char* name, double v) {
            p->field(QLatin1String(name))->setValue(v);
            emit p->field(QLatin1String(name))->editingFinished();
        };
        p->refresh();
        place("x", 50);
        QCOMPARE(label(s), QStringLiteral("Déplacer"));
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        QVERIFY(s->doc().activeLayer()->smart);
        p->refresh();
        place("x", 80);
        QCOMPARE(label(s), QStringLiteral("Transformation manuelle"));
        QCOMPARE(img::contentBounds(*s->doc().activeLayer()).x, 80);
        p->refresh();
        place("y", 10);
        QCOMPARE(label(s), QStringLiteral("Transformation manuelle"));
        QCOMPARE(img::contentBounds(*s->doc().activeLayer()).y, 10);
    }

    // Renommer un motif renomme sa copie dans le document, sans étape ; le document est à enregistrer (PhotoCraft #31586)
    void renamedPatternInDocument()
    {
        MainWindow w;
        auto& lib = PatternLibrary::instance();
        const auto clean = qScopeGuard([&] { lib.reset(); });
        lib.add({.name = "Essai damier", .width = 2, .height = 1, .rgba = {255, 0, 0, 255, 0, 0, 255, 255}});
        lib.add({.name = "Essai autre", .width = 1, .height = 1, .rgba = {0, 255, 0, 255}});
        Session* s = w.newDocument(20, 20, true)->session();
        s->addLayer();
        auto fill = std::make_shared<img::FillContent>();
        fill->kind = img::FillContent::Kind::Pattern;
        fill->patternName = "Essai damier";
        fill->patternWidth = 2;
        fill->patternHeight = 1;
        fill->patternPixels = {255, 0, 0, 255, 0, 0, 255, 255};
        s->doc().activeLayer()->fill = fill;
        auto style = std::make_shared<img::LayerStyle>();
        style->items = {img::defaultEffect(img::FxKind::PatternOverlay)};
        style->items[0].pattern = *lib.find("Essai damier");
        s->doc().activeLayer()->style = style;
        s->commit(QStringLiteral("Motif"));
        s->setUnsaved(false);
        w.tools().pattern = *lib.find("Essai damier");
        const int count = s->history().count(), at = s->history().index();
        lib.rename(int(lib.names().indexOf(QStringLiteral("Essai autre"))), QStringLiteral("Essai vert"));
        QVERIFY(!s->isModified()); // absent du document
        lib.rename(int(lib.names().indexOf(QStringLiteral("Essai damier"))), QStringLiteral("Essai carreaux"));
        QCOMPARE(s->doc().activeLayer()->fill->patternName, std::string("Essai carreaux"));
        QCOMPARE(s->doc().activeLayer()->style->items[0].pattern.name, std::string("Essai carreaux"));
        QCOMPARE(w.tools().pattern.name, std::string("Essai carreaux"));
        QVERIFY(s->isModified());
        QVERIFY(s->history().count() == count && s->history().index() == at);
        // Un état à rétablir reste
        s->renameLayer(s->doc().active(), QStringLiteral("Autre"));
        s->undo();
        lib.rename(int(lib.names().indexOf(QStringLiteral("Essai carreaux"))), QStringLiteral("Essai damier"));
        QCOMPARE(s->doc().activeLayer()->fill->patternName, std::string("Essai damier"));
        QVERIFY(s->history().canRedo());
        s->setUnsaved(false);
    }

    // Contour en mode Derrière et Effacer : « Conserver les zones transparentes » ne sert plus et ne retient rien ; l'arrière-plan
    // et le verrou des pixels transparents l'imposent
    void strokeBehindAndClear()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(40, 40, true)->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({10, 10, 20, 20}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Peindre"));
        s->selectMask(img::Mask::rect(40, 40, {10, 10, 20, 20}), QStringLiteral("Sélection"));
        w.tools().foreground = QColor(0, 0, 255);
        QAction* stroke = w.command(QStringLiteral("edit.stroke"));
        QTRY_VERIFY(stroke->isEnabled());
        int shown = 0;
        const auto run = [&](const QString& mode, bool enabled) {
            whenDialog(QStringLiteral("Contour"), [&, mode, enabled](QDialog* dlg) {
                const auto close = qScopeGuard([dlg] { dlg->accept(); });
                dlg->findChild<QSpinBox*>(QStringLiteral("strokeWidth"))->setValue(4);
                dlg->findChild<QRadioButton*>(QStringLiteral("strokePosition1"))->setChecked(true);
                auto* preserve = dlg->findChild<QCheckBox*>(QStringLiteral("strokePreserve"));
                auto* modes = dlg->findChild<QComboBox*>(QStringLiteral("strokeMode"));
                modes->setCurrentIndex(modes->findText(QStringLiteral("Normal")));
                QVERIFY(preserve->isEnabled());
                preserve->setChecked(true);
                const int at = modes->findText(mode);
                QVERIFY2(at >= 0, qPrintable(mode));
                modes->setCurrentIndex(at);
                QCOMPARE(preserve->isEnabled(), enabled);
                ++shown;
            });
            stroke->trigger();
        };
        const auto px = [&](int x, int y) { return s->doc().layer(1).pixelAt(x, y); };
        run(QStringLiteral("Derrière"), false);
        QCOMPARE(shown, 1);
        QCOMPARE(int(px(9, 20).b), 255);  // dessous, là où le calque était vide
        QCOMPARE(int(px(11, 20).r), 255); // le calque reste par-dessus
        QCOMPARE(int(px(11, 20).b), 0);
        run(QStringLiteral("Effacer"), false);
        QCOMPARE(int(px(9, 20).a), 0);
        QCOMPARE(int(px(11, 20).a), 0);
        QCOMPARE(int(px(15, 20).a), 255);
        run(QStringLiteral("Normal"), true); // conservées : rien hors du calque
        QCOMPARE(int(px(9, 20).a), 0);
        QCOMPARE(shown, 3);
        // Verrou : cochée et grisée ; arrière-plan : décochée et grisée
        const auto forced = [&](bool checked) {
            whenDialog(QStringLiteral("Contour"), [&, checked](QDialog* dlg) {
                const auto close = qScopeGuard([dlg] { dlg->reject(); });
                auto* preserve = dlg->findChild<QCheckBox*>(QStringLiteral("strokePreserve"));
                QVERIFY(!preserve->isEnabled());
                QCOMPARE(preserve->isChecked(), checked);
                ++shown;
            });
            stroke->trigger();
        };
        s->doc().layer(1).locks = img::LockTransparency;
        forced(true);
        s->setActiveLayer(0);
        QVERIFY(s->doc().layer(0).background);
        QTRY_VERIFY(stroke->isEnabled());
        forced(false);
        QCOMPARE(shown, 5);
    }

    // Générer › Composants d'image : une valeur impossible dans un nom est signalée une fois par calque (PhotoCraft #29962)
    void impossibleAssetNames()
    {
        MainWindow w;
        Session* s = w.newDocument(40, 20, true)->session();
        const auto add = [&](const char* name) {
            s->addLayer();
            s->doc().activeLayer()->pixels.fillRect({5, 2, 10, 6}, {255, 0, 0, 255});
            s->renameLayer(s->doc().active(), QString::fromUtf8(name));
        };
        add("a.jpg0, b.png, c.jpg11, d.jpg0");
        add("0% z.png");
        add("default 50% bas/, 200% @2x");
        QTemporaryDir dir;
        QStringList errors;
        const QStringList files = w.generateImageAssets(s, dir.path(), &errors);
        QCOMPARE(files.size(), qsizetype(2)); // b.png, dans ses deux variantes
        QCOMPARE(errors, (QStringList{QStringLiteral("a.jpg0, b.png, c.jpg11, d.jpg0 : qualité non valide : 0, qualité non valide : 110"),
                                      QStringLiteral("0% z.png : échelle non valide : 0%")}));
    }

    // Tracé de travail en Exclure : le texte et la Plume le prennent encore (PhotoCraft #29303)
    void excludedWorkPathTakesText()
    {
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(500, 400, true);
        Session* s = w.currentSession();
        img::Mask m = img::Mask::rect(500, 400, {100, 180, 300, 200});
        m.combine(img::Mask::rect(500, 400, {100, 180, 40, 40}), img::Mask::Op::Subtract); // un coin en moins : plus un rectangle
        s->selectMask(m, QStringLiteral("Sélection"));
        QVERIFY(s->workPathFromSelection(1));
        const int work = s->activePath();
        QCOMPARE(int(s->pathAt(work)->subpaths[0].op), int(img::PathOp::Exclude));
        s->deselect();
        s->setActivePath(work);
        w.setTool(Tool::Type);
        QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({300, 300}).toPoint());
        QVERIFY(c->isEditingText() && c->editedContent()->inArea());
        QTest::keyClicks(c, QStringLiteral("Dans la forme"));
        c->commitText();
        QVERIFY(s->doc().activeLayer()->text->inArea() && !img::contentBounds(*s->doc().activeLayer()).empty());
        // La Plume, Modification automatique : un point de plus sur le segment
        s->setActivePath(work);
        w.setTool(Tool::Pen);
        const size_t knots = s->pathAt(work)->subpaths[0].knots.size();
        QTest::mouseMove(c, c->fromDoc({300, 380}).toPoint());
        QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({300, 380}).toPoint());
        QCOMPARE(s->pathAt(work)->subpaths[0].knots.size(), knots + 1);
        QCOMPARE(int(s->pathAt(work)->subpaths[0].op), int(img::PathOp::Exclude));
    }

    // Contour de la sélection en pixels de l'appareil : la même épaisseur sur ses quatre côtés à 125 % et 150 % (PhotoCraft #7489)
    void antsInDevicePixels()
    {
        MainWindow w;
        w.resize(1000, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(200, 160, true);
        Session* s = c->session();
        w.setTool(Tool::RectMarquee);
        s->doc().layer(0).pixels.fillRect({0, 0, 200, 160}, {0, 200, 0, 255});
        s->notifyPixels(QRect(0, 0, 200, 160));
        c->zoomTo(1, QPointF(c->rect().center()));
        if (c->findChild<QOpenGLWidget*>()) QSKIP("dessin par OpenGL");
        for (const double scale : {1.0, 1.25, 1.5, 2.0})
            for (const int side : {41, 42, 43}) {
                s->selectMask(img::Mask::rect(200, 160, {50, 40, side, side}), QStringLiteral("Sélection"));
                QImage view((QSizeF(c->size()) * scale).toSize(), QImage::Format_RGB32);
                view.setDevicePixelRatio(scale);
                c->render(&view);
                const auto runs = [&](QPointF from, QPointF step) { // longueurs des suites de pixels noirs ou blancs
                    std::vector<int> out;
                    bool in = false;
                    for (QPointF q = c->fromDoc(from) * scale, end = c->fromDoc(from + step * 60) * scale; q.x() + q.y() < end.x() + end.y(); q += step) {
                        const QColor v = view.pixelColor(int(q.x()), int(q.y()));
                        const bool ant = std::abs(v.red() - v.green()) < 60 && v.red() == v.blue();
                        if (ant && !in) out.push_back(0);
                        if (ant) ++out.back();
                        in = ant;
                    }
                    return out;
                };
                const int want = int(std::ceil(scale));
                QCOMPARE(runs({40, 60}, {1, 0}), (std::vector<int>{want, want}));
                QCOMPARE(runs({70, 30}, {0, 1}), (std::vector<int>{want, want}));
            }
    }

    // Créer un rectangle… : un clic droit sur la largeur ou la hauteur choisit l'unité de ce champ seul, que la
    // boîte suivante oublie (PhotoCraft #7786, #7922)
    void shapeSizeUnits()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        Session* s = c->session();
        s->doc().resolution = 100;
        w.setTool(Tool::Rectangle);
        int shown = 0;
        const auto run = [&](bool first) {
            QTimer::singleShot(0, this, [&, first] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { dlg->accept(); });
                auto* width = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("shapeWidth"));
                auto* height = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("shapeHeight"));
                QCOMPARE(width->actions().size(), qsizetype(6));
                QCOMPARE(width->value(), 100.);
                QCOMPARE(height->value(), 100.);
                QVERIFY(width->actions()[0]->isChecked() && height->actions()[0]->isChecked());
                if (first) {
                    width->actions()[1]->trigger(); // pouces
                    QVERIFY(width->suffix().contains(QStringLiteral("in")) && !height->suffix().contains(QStringLiteral("in")));
                    QCOMPARE(width->value(), 1.);
                    QCOMPARE(height->value(), 100.);
                    QVERIFY(width->actions()[1]->isChecked() && height->actions()[0]->isChecked());
                    width->setValue(1.5);
                }
                ++shown;
            });
            emit c->shapeDialogRequested(QPointF(20, 20));
        };
        run(true);
        QCOMPARE(shown, 1);
        const img::LiveShape* live = img::liveShape(*s->doc().activeLayer()->vmask);
        QVERIFY(live && std::abs(live->rect[2] - 150) < 0.01 && std::abs(live->rect[3] - 100) < 0.01);
        run(false);
        QCOMPARE(shown, 2);
    }

    // Le Lasso trace un trait plein, sans pointillés, tant que la sélection n'est pas faite (PhotoCraft #7495)
    void lassoOutlineIsSolid()
    {
        MainWindow w;
        w.resize(1000, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(200, 160, true);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 200, 160}, {0, 200, 0, 255});
        s->notifyPixels(QRect(0, 0, 200, 160));
        c->zoomTo(1, QPointF(c->rect().center()));
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        const auto send = [&](QEvent::Type type, QPoint p) {
            QMouseEvent e(type, QPointF(p), c->mapToGlobal(QPointF(p)), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(c, &e);
        };
        // Combien de points clairs ou noirs, à l'écran, le long du côté haut
        const auto side = [&](bool black) {
            QApplication::processEvents();
            const QImage view = canvasView(c);
            int n = 0;
            for (int x = 40; x < 100; ++x) {
                bool found = false;
                for (int dy = -1; dy <= 1; ++dy) {
                    const QColor v = view.pixelColor(((QPointF(at(x, 40)) + QPointF(0, dy)) * c->devicePixelRatioF()).toPoint());
                    found |= black ? v.green() < 60 : v.red() > 240 && v.blue() > 240;
                }
                n += found;
            }
            return n;
        };
        for (const Tool tool : {Tool::Lasso, Tool::Patch}) {
            w.setTool(tool);
            s->deselect();
            send(QEvent::MouseButtonPress, at(30, 40));
            for (int x = 31; x <= 120; ++x) send(QEvent::MouseMove, at(x, 40));
            for (int y = 41; y <= 120; ++y) send(QEvent::MouseMove, at(120, y));
            if (tool == Tool::Lasso) {
                QCOMPARE(side(true), 60);
                QCOMPARE(side(false), 0);
            } else {
                QVERIFY(side(true) < 45 && side(false) > 15);
            }
            send(QEvent::MouseButtonRelease, at(120, 120));
            QVERIFY(s->doc().hasSelection());
            QVERIFY(side(false) > 15); // la sélection faite, les pointillés
        }
    }

    // Les repères restent sur l'aperçu d'une transformation et des déformations (PhotoCraft #5086, #7781) ; Enregistrer pour le web
    // attend la fin de la transformation (#6737)
    void guidesOverTransformPreview()
    {
        MainWindow w;
        w.resize(1000, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(200, 160, true);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({10, 10, 180, 140}, {200, 90, 30, 255});
        s->notifyPixels(QRect(0, 0, 200, 160));
        s->commit(QStringLiteral("Peindre"));
        const double x = 57;
        s->addGuide({.vertical = true, .position = x}, QStringLiteral("Repère"));
        w.setTool(Tool::Move);
        QApplication::processEvents();
        const QPointF at = c->fromDoc({x, 47});
        const QColor guide = canvasView(c).pixelColor((at * c->devicePixelRatioF()).toPoint());
        QVERIFY(guide != QColor(200, 90, 30));
        QAction* web = w.command(QStringLiteral("file.export.saveForWebLegacy"));
        QTRY_VERIFY(web->isEnabled());
        for (const char* id : {"edit.freeTransform", "edit.transform.warp", "edit.puppetWarp", "edit.perspectiveWarp"}) {
            w.command(QLatin1String(id))->trigger();
            QVERIFY2(c->isTransforming(), id);
            // Le maillage et les grilles passent par-dessus le repère : une partie de ses points se voit, pas tous
            QApplication::processEvents();
            const QImage view = canvasView(c);
            int same = 0;
            for (int y = 20; y < 140; ++y) same += view.pixelColor((c->fromDoc({x, double(y)}) * c->devicePixelRatioF()).toPoint()) == guide;
            QVERIFY2(same > 40, qPrintable(QStringLiteral("%1 : %2").arg(QLatin1String(id)).arg(same)));
            QTRY_VERIFY2(!web->isEnabled(), id);
            c->cancelTransform();
            QTRY_VERIFY2(web->isEnabled(), id);
        }
    }

    // Champ de la police : une fois une police choisie, ↑ et ↓ passent à la précédente et à la suivante (PhotoCraft #7407)
    void fontFieldArrows()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(200, 100, true)->session();
        img::TextContent t;
        t.text = "Bonjour";
        t.size = 24;
        t.m = {1, 0, 0, 1, 20, 60};
        s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        w.setTool(Tool::Type);
        auto* family = w.findChild<QFontComboBox*>(QStringLiteral("textFamily"));
        QVERIFY(family);
        if (family->count() < 3) QSKIP("trois polices au moins");
        family->setFocus();
        family->setCurrentIndex(0);
        emit family->activated(0);
        QCOMPARE(QString::fromStdString(s->doc().activeLayer()->text->family), family->itemText(0));
        QVERIFY(family->hasFocus() || family->lineEdit()->hasFocus());
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Down);
        QCOMPARE(family->currentIndex(), 1);
        QCOMPARE(QString::fromStdString(s->doc().activeLayer()->text->family), family->itemText(1));
        QVERIFY(family->hasFocus() || family->lineEdit()->hasFocus());
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Down);
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Up);
        QCOMPARE(QString::fromStdString(s->doc().activeLayer()->text->family), family->itemText(1));
    }
};

static const UiTestsIn<UiTest404ObjetsB> registered;

#include "test_404_objetsb.moc"

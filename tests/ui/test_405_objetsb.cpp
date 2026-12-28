#include "common.h"

#include <QFileDialog>
#include <QFontComboBox>

// Règles reprises de PhotoCraft : extension telle que tapée, cible au mode Masque, repères avec Ctrl, longueurs dans la barre de
// transformation, outil rendu après la saisie d'un texte
class UiTest405ObjetsB : public UiTests {
    Q_OBJECT

    static MainWindow* shown(MainWindow& w)
    {
        w.show();
        return QTest::qWaitForWindowExposed(&w) ? &w : nullptr;
    }
    static void addText(Session* s)
    {
        img::TextContent t;
        t.text = "Bonjour";
        t.size = 40;
        t.m = {1, 0, 0, 1, 40, 100};
        s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
    }

private slots:
    // Le nom proposé garde l'extension du fichier telle qu'elle est écrite, si le format reste le même (PhotoCraft #29967)
    void typedExtensionStays()
    {
        QTemporaryDir dir;
        QImage red(20, 10, QImage::Format_RGB32);
        red.fill(Qt::red);
        const QString path = dir.filePath(QStringLiteral("Foo.PNG"));
        QVERIFY(red.save(path, "PNG"));
        MainWindow w;
        w.openFile(path);
        QTRY_VERIFY(w.currentCanvas() && w.currentSession()->path() == path);
        QString proposed;
        const auto look = [&](bool copy) {
            proposed.clear();
            QTimer::singleShot(0, &w, [&proposed] {
                auto* dlg = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                if (auto* edit = dlg->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))) proposed = QFileInfo(edit->text()).fileName();
                dlg->reject();
            });
            w.command(copy ? QStringLiteral("file.saveACopy") : QStringLiteral("file.saveAs"))->trigger();
        };
        look(false);
        QCOMPARE(proposed, QStringLiteral("Foo.PNG"));
        look(true);
        QCOMPARE(proposed, QStringLiteral("Foo copie.PNG"));
        w.currentSession()->addLayer(); // un autre format : son extension à lui
        look(false);
        QCOMPARE(proposed, QStringLiteral("Foo.imagine"));
        // Composants d'image : « x.PNG8 » s'écrit « x.PNG »
        Session* s = w.currentSession();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 5, 5}, {0, 0, 255, 255});
        s->renameLayer(s->doc().active(), QStringLiteral("x.PNG8"));
        QTemporaryDir out;
        QStringList errors;
        w.generateImageAssets(s, out.path(), &errors);
        QVERIFY(errors.isEmpty());
        QCOMPARE(QDir(out.path()).entryList(QDir::Files), QStringList{QStringLiteral("x.PNG")});
    }

    // Le mode Masque prend la place du masque de fusion : en sortir vise les pixels, aussi après Annuler puis Rétablir ; annuler
    // l'entrée rend le masque (PhotoCraft #27478)
    void quickMaskGivesUpLayerMask()
    {
        MainWindow w;
        Session* s = w.newDocument(60, 40, true)->session();
        s->addLayer();
        w.command(QStringLiteral("layer.layerMask.revealAll"))->trigger();
        QVERIFY(s->editingMask());
        s->toggleQuickMask();
        QVERIFY(s->quickMaskTargeted() && !s->editingMask());
        s->undo();
        QVERIFY(!s->inQuickMask() && s->editingMask());
        s->redo();
        QVERIFY(s->quickMaskTargeted());
        s->toggleQuickMask();
        QVERIFY(!s->inQuickMask() && !s->editingMask() && s->allColorsTargeted());
        // Dans le mode Masque : annuler la copie d'une couche rend le masque, ou la couche, ciblé avant elle
        s->selectMask(img::Mask::rect(60, 40, {5, 5, 20, 20}), QStringLiteral("Sélection"));
        s->saveSelection(-1, QStringLiteral("Forme"), img::Mask::Op::Replace);
        s->toggleQuickMask();
        s->selectChannel(-1, false);
        s->setEditingMask(true);
        QVERIFY(s->editingMask());
        const int saved = img::alphaBase(s->doc());
        QVERIFY(s->duplicateChannel(saved, QStringLiteral("Copie")));
        QVERIFY(!s->editingMask() && s->alphaTarget() >= 0);
        s->undo();
        QVERIFY(s->inQuickMask() && s->editingMask());
        s->selectChannel(saved, false);
        QVERIFY(s->duplicateChannel(saved, QStringLiteral("Copie")));
        s->selectChannel(-1, false);
        s->setEditingMask(true);
        s->undo();
        QVERIFY(!s->editingMask());
        QCOMPARE(s->alphaTarget(), 0);
    }

    // Ctrl prend un repère avec les outils à qui il donne le Déplacement, Cadre, Plan de travail et Dégradé compris ; la Plume, les
    // formes et le Recadrage gardent leur Ctrl (PhotoCraft #6294)
    void ctrlDragsGuides()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        Session* s = c->session();
        for (const auto& [tool, moves] : std::vector<std::pair<Tool, bool>>{{Tool::Brush, true}, {Tool::Frame, true}, {Tool::Artboard, true}, {Tool::Gradient, true},
                                                                            {Tool::Pen, false}, {Tool::Rectangle, false}, {Tool::Crop, false}}) {
            s->setGuides({img::Guide{.vertical = true, .position = 200}}, QStringLiteral("Repères"));
            w.setTool(tool);
            const auto at = [&](double x) { return c->fromDoc({x, 150}).toPoint(); };
            QTest::mouseMove(c, at(300));
            QMouseEvent over(QEvent::MouseMove, at(200), c->mapToGlobal(at(200)), Qt::NoButton, Qt::NoButton, Qt::ControlModifier);
            QApplication::sendEvent(c, &over);
            QCOMPARE(c->cursor().shape() == Qt::SplitHCursor, moves);
            QTest::mousePress(c, Qt::LeftButton, Qt::ControlModifier, at(200));
            for (const double x : {220.0, 250.0}) {
                QMouseEvent move(QEvent::MouseMove, at(x), c->mapToGlobal(at(x)), Qt::NoButton, Qt::LeftButton, Qt::ControlModifier);
                QApplication::sendEvent(c, &move);
            }
            QTest::mouseRelease(c, Qt::LeftButton, Qt::ControlModifier, at(250));
            QVERIFY2(std::abs(s->doc().guides.at(0).position - (moves ? 250 : 200)) <= 2, qPrintable(QStringLiteral("outil %1 : %2").arg(int(tool)).arg(s->doc().guides[0].position)));
            QTest::keyClick(c, Qt::Key_Escape);
        }
    }

    // L et H en % prennent une longueur tapée, X et Y aussi ; règles en % : l'échelle à côté du pointeur (PhotoCraft #6293, #9400)
    void transformFieldLengths()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 400, true);
        Session* s = c->session();
        s->doc().resolution = 300;
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({50, 50, 100, 50}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 400, 400));
        QVERIFY(c->beginTransform());
        QCOMPARE(w.tools().transform.box, QRectF(50, 50, 100, 50));
        auto* across = w.findChild<QDoubleSpinBox*>(QStringLiteral("transformWidth"));
        auto* down = w.findChild<QDoubleSpinBox*>(QStringLiteral("transformHeight"));
        QVERIFY(across && down);
        w.tools().transform.link = false;
        c->update();
        emit c->transformChanged();
        const auto type = [&](QDoubleSpinBox* f, const QString& text) {
            auto* edit = f->findChild<QLineEdit*>();
            f->setFocus();
            edit->selectAll();
            QTest::keyClicks(edit, text);
            QTest::keyClick(edit, Qt::Key_Return);
            return f == across ? w.tools().transform.scaleX * 100 : w.tools().transform.scaleY * 100;
        };
        const auto near = [](double a, double b) { return std::abs(a - b) < 0.01; };
        for (const auto& [text, percent] : std::vector<std::pair<QString, double>>{{QStringLiteral("40px"), 40}, {QStringLiteral("2 in"), 600}, {QStringLiteral("5cm"), 5 / 2.54 * 300},
                                                                                  {QStringLiteral("25.4mm"), 300}, {QStringLiteral("72pt"), 300}, {QStringLiteral("-40px"), -40}, {QStringLiteral("55"), 55}}) {
            const double got = type(across, text);
            QVERIFY2(near(got, percent), qPrintable(QStringLiteral("%1 : %2").arg(text).arg(got)));
        }
        QCOMPARE(across->suffix(), QStringLiteral(" %")); // le champ garde son unité
        QVERIFY(near(type(down, QStringLiteral("1in")), 600));
        const double before = w.tools().transform.scaleY * 100;
        QVERIFY(near(type(down, QStringLiteral("abc")), before)); // pas un nombre : rien ne change
        // Un arrondi affiché puis validé tel quel ne change pas l'échelle
        type(across, QStringLiteral("5cm"));
        const double exact = w.tools().transform.scaleX;
        across->findChild<QLineEdit*>()->setModified(true);
        QTest::keyClick(across->findChild<QLineEdit*>(), Qt::Key_Return);
        QCOMPARE(w.tools().transform.scaleX, exact);
        c->cancelTransform();
        QVERIFY(c->beginTransform());
        ViewExtras extras = c->extras();
        extras.prefs.rulerUnit = 6;
        c->setExtras(extras);
        const auto pos = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        QTest::mousePress(c, Qt::LeftButton, Qt::NoModifier, pos(150, 75));
        QMouseEvent move(QEvent::MouseMove, pos(200, 75), c->mapToGlobal(pos(200, 75)), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(c, &move);
        const auto rows = c->readoutRows();
        QCOMPARE(rows.size(), size_t(2));
        QVERIFY(rows[0].second.endsWith(QStringLiteral(" %")));
        QVERIFY(std::abs(QLocale().toDouble(rows[0].second.chopped(2)) - w.tools().transform.scaleX * 100) < 0.01);
        QTest::mouseRelease(c, Qt::LeftButton, Qt::NoModifier, pos(200, 75));
        c->cancelTransform();
    }

    // Un texte repris par double-clic avec le Déplacement, ou par sa vignette, rend l'outil d'avant à la fin de la saisie ; un
    // outil choisi entre-temps reste (PhotoCraft #5528)
    void textEditReturnsTool()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 200, true);
        Session* s = c->session();
        addText(s);
        const int layer = s->doc().active();
        w.setTool(Tool::Move);
        const QPoint on = c->fromDoc({60, 90}).toPoint();
        QTest::mouseDClick(c, Qt::LeftButton, {}, on);
        QVERIFY(c->isEditingText());
        QCOMPARE(w.tools().tool, Tool::Type);
        c->commitText();
        QCOMPARE(w.tools().tool, Tool::Move);
        QTest::mouseDClick(c, Qt::LeftButton, {}, on);
        QVERIFY(c->isEditingText());
        c->cancelText();
        QCOMPARE(w.tools().tool, Tool::Move);
        // Un clic ailleurs valide : pas de nouveau texte
        const int count = s->doc().layerCount();
        QTest::mouseDClick(c, Qt::LeftButton, {}, on);
        QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({350, 20}).toPoint());
        QVERIFY(!c->isEditingText());
        QCOMPARE(w.tools().tool, Tool::Move);
        QCOMPARE(s->doc().layerCount(), count);
        // Un autre outil choisi pendant la saisie la valide et reste choisi
        QTest::mouseDClick(c, Qt::LeftButton, {}, on);
        QVERIFY(c->isEditingText());
        w.setTool(Tool::Brush);
        QVERIFY(!c->isEditingText());
        QCOMPARE(w.tools().tool, Tool::Brush);
        // La vignette du calque
        emit w.findChild<LayersPanel*>()->editTextRequested(layer);
        QVERIFY(c->isEditingText());
        QCOMPARE(w.tools().tool, Tool::Type);
        c->commitText();
        QCOMPARE(w.tools().tool, Tool::Brush);
        // Avec l'outil Texte, il reste
        w.setTool(Tool::Type);
        QVERIFY(c->editTextLayer(layer));
        c->commitText();
        QCOMPARE(w.tools().tool, Tool::Type);
    }

    // La molette sur la liste de polices fermée passe d'une famille à l'autre (PhotoCraft #3524)
    void wheelStepsFonts()
    {
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(400, 200, true)->session();
        addText(s);
        w.setTool(Tool::Type);
        auto* family = w.findChild<QFontComboBox*>(QStringLiteral("textFamily"));
        QVERIFY(family);
        if (family->count() < 3) QSKIP("trois polices au moins");
        family->setCurrentIndex(0);
        emit family->activated(0);
        const auto wheel = [&](int notches) {
            const QPointF at = family->rect().center();
            QWheelEvent e(at, family->mapToGlobal(at), {}, {0, notches * 120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(family, &e);
        };
        wheel(-1);
        QCOMPARE(family->currentIndex(), 1);
        QCOMPARE(QString::fromStdString(s->doc().activeLayer()->text->family), family->itemText(1));
        wheel(1);
        wheel(1);
        QCOMPARE(family->currentIndex(), 0);
    }

    // Permuter les couleurs recolore les caractères sélectionnés (PhotoCraft #5808) ; Maj pendant le glisser d'un contour le tient
    // sur un axe, sans attendre la souris (PhotoCraft #6231)
    void swapColorsAndOutlineAxis()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 200, true);
        Session* s = c->session();
        w.tools().foreground = Qt::red;
        w.tools().background = Qt::blue;
        s->selectMask(img::Mask::rect(400, 200, {50, 50, 60, 60}), QStringLiteral("Sélection"));
        w.setTool(Tool::RectMarquee);
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        QTest::mousePress(c, Qt::LeftButton, Qt::NoModifier, at(80, 80));
        QMouseEvent move(QEvent::MouseMove, at(140, 90), c->mapToGlobal(at(140, 90)), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(c, &move);
        QVERIFY(std::abs(s->doc().selection().bounds().y - 60) <= 1);
        QTest::keyPress(c, Qt::Key_Shift);
        QCOMPARE(s->doc().selection().bounds().y, 50);
        QTest::keyRelease(c, Qt::Key_Shift);
        QVERIFY(std::abs(s->doc().selection().bounds().y - 60) <= 1);
        QTest::mouseRelease(c, Qt::LeftButton, Qt::NoModifier, at(140, 90));
        s->deselect();
        addText(s);
        QVERIFY(c->editTextLayer(s->doc().active()));
        auto* well = w.findChild<ColorWell*>();
        QVERIFY(well);
        const QColor before = w.tools().foreground;
        for (int y = 0; y < well->height() && w.tools().foreground == before; y += 3)
            for (int x = well->width() - 1; x > well->width() / 2 && w.tools().foreground == before; x -= 3)
                if (y < well->height() / 3) QTest::mouseClick(well, Qt::LeftButton, {}, QPoint(x, y));
        QCOMPARE(w.tools().foreground, QColor(Qt::blue));
        {
            const auto& ink = s->doc().activeLayer()->text->color;
            QVERIFY(ink[2] > 0.95f && ink[0] < 0.05f && ink[1] < 0.05f);
        }
        c->commitText();
    }

    // Extras masqués : les poignées de l'outil Déplacement se cachent et ne répondent plus ; leur option reste (PhotoCraft #6699)
    void extrasHideTransformControls()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({50, 50, 80, 60}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 300, 200));
        w.setTool(Tool::Move);
        w.tools().move.transformControls = true;
        QVERIFY(c->moveControlsRect());
        w.command(QStringLiteral("view.extras"))->trigger();
        QVERIFY(!c->moveControlsRect());
        QVERIFY(w.tools().move.transformControls);
        const QPoint handle = c->fromDoc({130, 110}).toPoint();
        QTest::mousePress(c, Qt::LeftButton, Qt::NoModifier, handle);
        QMouseEvent move(QEvent::MouseMove, handle + QPoint(30, 20), c->mapToGlobal(handle + QPoint(30, 20)), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(c, &move);
        QVERIFY(!c->isTransforming());
        QTest::mouseRelease(c, Qt::LeftButton, Qt::NoModifier, handle + QPoint(30, 20));
        w.command(QStringLiteral("view.extras"))->trigger();
        QVERIFY(c->moveControlsRect());
    }

    // Ouvrir un fichier déjà ouvert montre son onglet (PhotoCraft #6598)
    void openFileShowsItsTab()
    {
        QTemporaryDir dir;
        QImage red(20, 10, QImage::Format_RGB32);
        red.fill(Qt::red);
        const QString a = dir.filePath(QStringLiteral("a.png")), b = dir.filePath(QStringLiteral("b.png"));
        QVERIFY(red.save(a) && red.save(b));
        MainWindow w;
        QVERIFY(w.openFile(a) && w.openFile(b));
        CanvasWidget* second = w.currentCanvas();
        QVERIFY(w.openFile(QDir(dir.path()).filePath(QStringLiteral("./a.png"))));
        QVERIFY(w.currentCanvas() != second);
        QCOMPARE(QFileInfo(w.currentSession()->path()).fileName(), QStringLiteral("a.png"));
        QVERIFY(w.canvasAt(0) && w.canvasAt(1) && !w.canvasAt(2));
        QVERIFY(w.openFile(b));
        QCOMPARE(w.currentCanvas(), second);
    }

    // Deux clics : le mot ; trois : la ligne ; quatre : le paragraphe ; cinq : tout ; le sixième recommence (PhotoCraft #3493)
    void multiClickSelectsText()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(500, 400, true);
        Session* s = c->session();
        img::TextContent t;
        t.text = "alpha beta gamma delta\nomega zeta\nfin";
        t.size = 40;
        t.m = {1, 0, 0, 1, 40, 40};
        t.box = true;
        t.boxW = 260;
        t.boxH = 320;
        s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        w.setTool(Tool::Type);
        QVERIFY(c->editTextLayer(s->doc().active()));
        QTest::qWait(50);                                 // les panneaux du texte ouverts, l'image a sa place
        const QPoint at = c->fromDoc({75, 65}).toPoint(); // dans « alpha »
        quint64 when = 10'000;
        const auto click = [&](QPoint where, bool doubled) {
            when += 20;
            QMouseEvent press(doubled ? QEvent::MouseButtonDblClick : QEvent::MouseButtonPress, where, c->mapToGlobal(where), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            press.setTimestamp(when);
            QApplication::sendEvent(c, &press);
            QMouseEvent up(QEvent::MouseButtonRelease, where, c->mapToGlobal(where), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            up.setTimestamp(when + 5);
            QApplication::sendEvent(c, &up);
            const auto [a, b] = c->textSelection();
            return QString::fromStdString(s->doc().activeLayer()->text->text).mid(std::min(a, b), std::abs(b - a));
        };
        QCOMPARE(click(at, false), QString());
        QCOMPARE(click(at, true), QStringLiteral("alpha"));
        const QString line = click(at, false);
        QVERIFY2(line.startsWith(QStringLiteral("alpha")) && line.size() > 5 && line.size() < 22, qPrintable(line)); // la ligne coupée du cadre
        QCOMPARE(click(at, true), QStringLiteral("alpha beta gamma delta"));
        QCOMPARE(click(at, false), QStringLiteral("alpha beta gamma delta\nomega zeta\nfin"));
        QCOMPARE(click(at, true), QString());
        QCOMPARE(click(at, false), QStringLiteral("alpha"));
        when += 5000; // une pause : un point d'insertion
        QCOMPARE(click(at, false), QString());
        c->cancelText();
    }

    // Maj retient la course d'un point d'ancrage sur 45° (PhotoCraft #5475)
    void shiftLocksAnchorDrag()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        Session* s = c->session();
        const int index = s->newPath(QStringLiteral("Tracé"));
        img::Subpath sub;
        sub.closed = true;
        sub.knots = {img::Knot::corner(100, 100), img::Knot::corner(200, 130), img::Knot::corner(150, 220)};
        s->pathAt(index)->subpaths = {sub};
        s->pathEdited(QStringLiteral("Triangle"));
        w.setTool(Tool::DirectSelection);
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to, Qt::KeyboardModifiers mods) {
            QTest::mousePress(c, Qt::LeftButton, Qt::NoModifier, from);
            QMouseEvent move(QEvent::MouseMove, to, c->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, mods);
            QApplication::sendEvent(c, &move);
            QTest::mouseRelease(c, Qt::LeftButton, mods, to);
        };
        QTest::mouseClick(c, Qt::LeftButton, Qt::NoModifier, at(100, 100)); // le tracé montre ses points
        const auto anchor = [&] { return s->pathAt(index)->subpaths[0].knots[0].anchor; };
        const auto start = anchor();
        drag(at(100, 100), at(160, 112), Qt::ShiftModifier);
        QVERIFY2(std::abs(anchor().y - start.y) < 1e-6 && anchor().x > start.x + 50, qPrintable(QStringLiteral("%1 %2").arg(anchor().x).arg(anchor().y)));
    }

    // Le cadre de recadrage, ou l'image qui bouge dessous, s'aimante par ses bords et son centre (PhotoCraft #8580) ; un coin tordu
    // se pose sur les repères (PhotoCraft #3928)
    void cropAndDistortSnap()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 400, true);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({100, 100, 100, 100}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 400, 400));
        s->setGuides({img::Guide{.vertical = true, .position = 230}, img::Guide{.vertical = false, .position = 90}}, QStringLiteral("Repères"));
        const auto send = [&](QEvent::Type type, QPointF doc, Qt::KeyboardModifiers mods) {
            const QPointF p = c->fromDoc(doc);
            QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
            QApplication::sendEvent(c, &e);
        };
        const double px = 3 / c->zoom();
        for (const bool named : {true, false}) {
            const Qt::KeyboardModifiers mods = named ? Qt::NoModifier : Qt::ControlModifier;
            QVERIFY(c->beginTransform(named ? CanvasWidget::TransformMode::Distort : CanvasWidget::TransformMode::Free));
            send(QEvent::MouseButtonPress, {200, 100}, mods);
            send(QEvent::MouseMove, {230 - px, 90 + px}, mods);
            QVERIFY(w.tools().transform.quad);
            QCOMPARE((*w.tools().transform.quad)[1], QPointF(230, 90));
            QCOMPARE((*w.tools().transform.quad)[0], QPointF(100, 100));
            send(QEvent::MouseButtonRelease, {230 - px, 90 + px}, mods);
            c->cancelTransform();
        }
        w.setTool(Tool::Crop);
        w.tools().crop.classic = true;
        const auto drag = [&](QPointF from, QPointF to) {
            send(QEvent::MouseButtonPress, from, Qt::NoModifier);
            send(QEvent::MouseMove, to, Qt::NoModifier);
        };
        drag({400, 400}, {120, 60});
        send(QEvent::MouseButtonRelease, {120, 60}, Qt::NoModifier);
        QCOMPARE(c->cropRect(), QRect(0, 0, 120, 60));
        drag({60, 30}, {170 - px, 30}); // le bord droit près du repère à 230
        QCOMPARE(c->cropRect(), QRect(110, 0, 120, 60));
        send(QEvent::MouseMove, {230 - px, 30}, Qt::NoModifier); // le centre
        QCOMPARE(c->cropRect(), QRect(170, 0, 120, 60));
        send(QEvent::MouseButtonRelease, {230 - px, 30}, Qt::NoModifier);
    }

    // Les boîtes des repères prennent des longueurs avec unité et des pourcentages (PhotoCraft #6082, #8719)
    void guideFieldsTakeUnits()
    {
        const auto forget = qScopeGuard([] { QSettings().remove(QStringLiteral("dialogs/guideLayout")); });
        QSettings().remove(QStringLiteral("dialogs/guideLayout"));
        MainWindow w;
        Session* s = w.newDocument(400, 200, true)->session();
        s->doc().resolution = 144;
        const auto open = [&](const QString& command, const std::function<void(QDialog*)>& act) {
            QTimer::singleShot(0, &w, [act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { dlg->accept(); });
                act(dlg);
            });
            w.command(command)->trigger();
        };
        const auto type = [](QDialog* dlg, const QString& name, const QString& text) {
            auto* f = dlg->findChild<QDoubleSpinBox*>(name);
            f->findChild<QLineEdit*>()->setText(text);
            f->interpretText();
            return f->value();
        };
        open(QStringLiteral("view.newGuide"), [&](QDialog* dlg) {
            QCOMPARE(type(dlg, QStringLiteral("guidePosition"), QStringLiteral("25%")), 100.0);
            QCOMPARE(type(dlg, QStringLiteral("guidePosition"), QStringLiteral("0.5in")), 72.0);
        });
        QCOMPARE(s->doc().guides.at(0).position, 72.0);
        open(QStringLiteral("view.newGuideLayout"), [&](QDialog* dlg) {
            QCOMPARE(type(dlg, QStringLiteral("columnsGutter"), QStringLiteral("2.54 cm")), 144.0);
            QCOMPARE(type(dlg, QStringLiteral("columnsGutter"), QStringLiteral("5%")), 20.0);
            QCOMPARE(type(dlg, QStringLiteral("rowsGutter"), QStringLiteral("5%")), 10.0);
            QCOMPARE(type(dlg, QStringLiteral("margin0"), QStringLiteral("10 %")), 20.0);
            QCOMPARE(type(dlg, QStringLiteral("margin1"), QStringLiteral("36pt")), 72.0);
            QCOMPARE(type(dlg, QStringLiteral("margin1"), QStringLiteral("12")), 12.0);
        });
    }

    // Règles en pourcentage : l'étiquette de la transformation donne l'échelle de la boîte de départ (PhotoCraft #9400)
    void percentRulersReadScale()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 400, true);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({50, 50, 100, 50}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 400, 400));
        QVERIFY(c->beginTransform());
        w.tools().transform.link = false;
        auto extras = c->extras();
        extras.snap = extras.smartGuides = false;
        extras.prefs.rulerUnit = 6;
        c->setExtras(extras);
        const auto send = [&](QEvent::Type type, QPointF doc) {
            const QPointF p = c->fromDoc(doc);
            QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(c, &e);
        };
        send(QEvent::MouseButtonPress, {150, 100});
        send(QEvent::MouseMove, {250, 125}); // deux fois plus large, une fois et demie plus haut
        const auto percent = [&](size_t row) {
            const auto rows = c->readoutRows();
            return rows.size() == 2 && rows[row].second.endsWith(QStringLiteral(" %")) ? QLocale().toDouble(rows[row].second.chopped(2)) : -1;
        };
        const double wide = percent(0), high = percent(1);
        send(QEvent::MouseButtonRelease, {250, 125});
        c->cancelTransform();
        QVERIFY2(std::abs(wide - 200) < 0.2 && std::abs(high - 150) < 0.2, qPrintable(QStringLiteral("%1 %2").arg(wide).arg(high)));
    }
};

static const UiTestsIn<UiTest405ObjetsB> registered;

#include "test_405_objetsb.moc"

#include "common.h"

class UiTest424ObjetsA : public UiTests {
    Q_OBJECT
    static CanvasWidget* open(MainWindow& w, int width = 400, int height = 300)
    {
        w.resize(1800, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true);
        if (!QTest::qWaitFor([&] { return c->width() > 100; })) return nullptr;
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        c->setFocus();
        return c;
    }
    static void mouse(CanvasWidget* c, QEvent::Type type, QPointF doc, Qt::KeyboardModifiers mods = {})
    {
        const QPointF p = c->fromDoc(doc);
        const bool move = type == QEvent::MouseMove;
        QMouseEvent e(type, p, c->mapToGlobal(p), move ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
        QApplication::sendEvent(c, &e);
    }
    static void drag(CanvasWidget* c, QPointF a, QPointF b, Qt::KeyboardModifiers mods = {})
    {
        mouse(c, QEvent::MouseButtonPress, a, mods);
        mouse(c, QEvent::MouseMove, (a + b) / 2, mods);
        mouse(c, QEvent::MouseMove, b, mods);
        mouse(c, QEvent::MouseButtonRelease, b, mods);
    }
    static QString label(Session* s) { return QString::fromStdString(s->history().label(s->history().index())); }
    static void select(Session* s, QRect r)
    {
        s->combineSelection(img::Mask::rect(s->doc().width(), s->doc().height(), {r.x(), r.y(), r.width(), r.height()}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
    }
    static img::TextContent content(const std::string& text, double x = 40, double y = 100, float size = 40)
    {
        img::TextContent t;
        t.text = text;
        t.size = size;
        t.m = {1, 0, 0, 1, x, y};
        return t;
    }
    static int addText(Session* s, const img::TextContent& t)
    {
        const int i = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        return i;
    }
    static void addLayer(Session* s, const QString& name) { s->newLayer(name, 0, img::BlendMode::Normal, 100, false, {}); }

    static QAction* cmd(MainWindow& w, const char* id) { return w.command(QLatin1String(id)); }
    static void rightClick(CanvasWidget* c, QPointF at)
    {
        QContextMenuEvent e(QContextMenuEvent::Mouse, at.toPoint(), c->mapToGlobal(at.toPoint()));
        QApplication::sendEvent(c, &e);
    }
    static QPolygonF box(MainWindow& w)
    {
        const TransformState& t = w.tools().transform;
        QPolygonF out;
        for (const QPointF& p : {t.box.topLeft(), t.box.topRight(), t.box.bottomRight(), t.box.bottomLeft()}) {
            const QPointF q = t.map(p);
            out << QPointF(std::round(q.x() * 100) / 100, std::round(q.y() * 100) / 100);
        }
        return out;
    }
    static img::Path square(double x, double y, double side)
    {
        img::Path p;
        p.subpaths.push_back({true, {img::Knot::corner(x, y), img::Knot::corner(x + side, y), img::Knot::corner(x + side, y + side), img::Knot::corner(x, y + side)}});
        return p;
    }
    static QString freeRow(MainWindow& w)
    {
        for (const auto& it : w.canvasContextItems({5, 5}))
            if (it.id == QLatin1String("edit.freeTransform")) return it.label;
        return {};
    }

private slots:
    // Rotations et symétries cliquées à la suite dans la barre des tâches : un seul pas ; un glisser entre deux les sépare, et
    // les commandes du menu font chacune le leur (PhotoCraft #19622)
    void barClicksUndoTogether424()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        addLayer(s, QStringLiteral("Bloc"));
        s->doc().activeLayer()->pixels.fillRect({90, 70, 100, 60}, {255, 0, 0, 255});
        w.setTool(Tool::Move);
        ViewExtras e = c->extras();
        e.snap = false;
        c->setExtras(e);
        QVERIFY(c->beginTransform());
        const auto click = [&](const QString& name) {
            for (auto* b : w.taskBar()->findChildren<QToolButton*>())
                if (b->accessibleName() == name) return b->click(), true;
            return false;
        };
        const QString turn = QStringLiteral("Rotation de 90° horaire");
        const QPolygonF start = box(w);
        QVERIFY(click(turn));
        const QPolygonF one = box(w);
        QVERIFY(click(turn));
        const QPolygonF both = box(w);
        QVERIFY(one != start && both != one);
        cmd(w, "edit.undo")->trigger();
        QCOMPARE(box(w), start);
        QVERIFY(!c->canStepWarp(-1));
        cmd(w, "edit.redo")->trigger();
        QCOMPARE(box(w), both);
        cmd(w, "edit.undo")->trigger();
        // Un glisser finit la suite
        QVERIFY(click(QStringLiteral("Symétrie axe vertical")));
        QVERIFY(click(turn));
        const QPolygonF first = box(w);
        drag(c, {120, 90}, {150, 101});
        const QPolygonF dragged = box(w);
        QVERIFY(dragged != first);
        QVERIFY(click(turn));
        cmd(w, "edit.undo")->trigger();
        QCOMPARE(box(w), dragged);
        cmd(w, "edit.undo")->trigger();
        QCOMPARE(box(w), first);
        cmd(w, "edit.undo")->trigger();
        QCOMPARE(box(w), start);
        // Le menu : un pas par commande
        cmd(w, "edit.transform.rotate90Cw")->trigger();
        QCOMPARE(box(w), one);
        cmd(w, "edit.transform.rotate90Cw")->trigger();
        cmd(w, "edit.undo")->trigger();
        QCOMPARE(box(w), one);
        c->cancelTransform();
    }

    // Un clic droit loin de la boîte la valide sans menu ; près d'elle, le menu s'ouvre (PhotoCraft #16729)
    void farRightClickApplies424()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 60, 40);
        QVERIFY(c);
        Session* s = c->session();
        addLayer(s, QStringLiteral("Bloc"));
        s->doc().activeLayer()->pixels.fillRect({8, 8, 16, 16}, {255, 0, 0, 255});
        w.setTool(Tool::Move);
        bool menu = false;
        QTimer closer;
        connect(&closer, &QTimer::timeout, [&] {
            if (auto* m = qobject_cast<QMenu*>(QApplication::activePopupWidget())) menu = true, m->close();
        });
        closer.start(20);
        QVERIFY(c->beginTransform());
        w.tools().transform.x += 8;
        const int before = s->history().index();
        const QPointF right = c->fromDoc({32, 16});
        QVERIFY(c->width() > right.x() + 240);
        rightClick(c, right + QPointF(150, 0));
        QVERIFY(menu);
        QVERIFY(c->isTransforming());
        QCOMPARE(s->history().index(), before);
        menu = false;
        rightClick(c, right + QPointF(230, 0));
        QVERIFY(!c->isTransforming());
        QTest::qWait(60);
        QVERIFY(!menu);
        QCOMPARE(s->history().index(), before + 1);
        const img::Rect moved = img::contentBounds(*s->doc().activeLayer());
        QCOMPARE(moved.x, 16);
    }

    // Première ligne du menu de la boîte : le tracé pour une forme seule ou un tracé entier, sinon la transformation manuelle
    // (PhotoCraft #16730)
    void boxMenuNamesPath424()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const QString path = QStringLiteral("Transformation libre du tracé"), manual = QStringLiteral("Transformation manuelle");
        addLayer(s, QStringLiteral("Pixels"));
        s->doc().activeLayer()->pixels.fillRect({30, 30, 50, 50}, {255, 0, 0, 255});
        w.setTool(Tool::Move);
        QVERIFY(c->beginTransform());
        QCOMPARE(freeRow(w), manual);
        c->cancelTransform();
        // Le tracé choisi, sur un calque de pixels
        s->doc().paths.push_back({"Tracé 1", square(100, 90, 60)});
        s->setActivePath(0);
        w.setTool(Tool::PathSelection);
        QVERIFY(c->beginTransform());
        QVERIFY(s->transformingPath());
        QCOMPARE(freeRow(w), path);
        c->cancelTransform();
        // Deux de ses points
        w.setTool(Tool::DirectSelection);
        drag(c, {90, 80}, {180, 100});
        QVERIFY(c->beginTransform());
        QVERIFY(!s->transformingKnots().empty());
        QCOMPARE(freeRow(w), manual);
        c->cancelTransform();
        s->setActivePath(-1);
        // Une forme, puis la sélection par-dessus
        w.setTool(Tool::Rectangle);
        w.tools().shape.mode = ToolState::ShapeMode::Shape;
        drag(c, {220, 100}, {300, 170});
        QVERIFY(s->doc().activeLayer()->shape);
        w.setTool(Tool::Move);
        QVERIFY(c->beginTransform());
        QCOMPARE(freeRow(w), path);
        c->cancelTransform();
        select(s, {20, 20, 60, 50});
        QVERIFY(c->beginTransform(CanvasWidget::TransformMode::Free, true));
        QCOMPARE(freeRow(w), manual);
        c->cancelTransform();
    }

    // Pendant un tracé à la Plume, la ligne du menu nomme ses points (PhotoCraft #12913)
    void penMenuNamesPoints424()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        w.setTool(Tool::Pen);
        w.tools().penShape = false;
        const auto rows = [&] {
            QStringList out;
            for (const auto& it : w.canvasContextItems({250, 200})) out << it.label;
            return out;
        };
        drag(c, {60, 60}, {60, 60});
        drag(c, {160, 60}, {160, 60});
        drag(c, {160, 140}, {160, 140});
        QVERIFY(c->penSubpath() >= 0);
        QVERIFY(rows().contains(QStringLiteral("Transformation manuelle des points")));
        QTest::keyClick(c, Qt::Key_Escape);
        QVERIFY(c->penSubpath() < 0);
        QVERIFY(!rows().contains(QStringLiteral("Transformation manuelle des points")));
        QVERIFY(rows().contains(QStringLiteral("Transformation libre du tracé")));
    }

    // Rangée et Colonne d'un pixel : style Normal, L et H vides, Lissage décoché, tout grisé ; les réglages restent (#18177).
    // Taille fixe : l'unité tapée devient celle du champ (#18146)
    void marqueeFixedSizeFields424()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 800, 600);
        QVERIFY(c);
        c->session()->doc().resolution = 72;
        w.setTool(Tool::RectMarquee);
        auto* bar = w.findChild<OptionsBar*>();
        auto* width = bar->findChild<QDoubleSpinBox*>(QStringLiteral("marqueeStyleWidth"));
        auto* height = bar->findChild<QDoubleSpinBox*>(QStringLiteral("marqueeStyleHeight"));
        auto* style = bar->findChild<QComboBox*>(QStringLiteral("marqueeStyle"));
        QVERIFY(width && height && style);
        QCheckBox* smooth = nullptr;
        for (auto* b : style->parentWidget()->findChildren<QCheckBox*>())
            if (b->text() == QLatin1String("Lissage")) smooth = b;
        QVERIFY(smooth);
        style->setCurrentIndex(RectStyle::FixedSize);
        width->setValue(31);
        height->setValue(17);
        const auto settings = [&] { return w.tools().selectionSettings(); };
        QCOMPARE(settings().style.sizeW, 31.);
        for (const Tool t : {Tool::SingleRowMarquee, Tool::SingleColumnMarquee}) {
            w.setTool(t);
            QVERIFY(!smooth->isEnabled() && !smooth->isChecked());
            QVERIFY(!style->isEnabled());
            QCOMPARE(style->currentText(), QStringLiteral("Normal"));
            for (auto* f : {width, height}) {
                QVERIFY(!f->isEnabled());
                QCOMPARE(f->text(), QString());
            }
        }
        w.setTool(Tool::RectMarquee);
        QVERIFY(smooth->isChecked() && settings().antialias);
        QCOMPARE(style->currentIndex(), int(RectStyle::FixedSize));
        QCOMPARE(width->text(), QStringLiteral("31 px"));
        QCOMPARE(settings().style.sizeH, 17.);
        const auto type = [&](QDoubleSpinBox* f, const QString& text) {
            f->setFocus();
            f->selectAll();
            QTest::keyClicks(f, text);
            QTest::keyClick(f, Qt::Key_Return);
        };
        type(width, QStringLiteral("3 in"));
        QCOMPARE(settings().style.unitW, 1);
        QCOMPARE(settings().style.sizeW, 216.);
        QCOMPARE(width->value(), 3.);
        QCOMPARE(settings().style.unitH, 0); // chaque champ a la sienne
        QCOMPARE(settings().style.sizeH, 17.);
        type(width, QStringLiteral("2")); // un nombre seul garde l'unité
        QCOMPARE(settings().style.unitW, 1);
        QCOMPARE(settings().style.sizeW, 144.);
        type(width, QStringLiteral("50%"));
        QCOMPARE(settings().style.unitW, 6);
        QCOMPARE(settings().style.sizeW, 400.);
        QCOMPARE(width->value(), 50.);
        type(width, QStringLiteral("120px"));
        QCOMPARE(settings().style.unitW, 0);
        QCOMPARE(settings().style.sizeW, 120.);
    }

    // Vérifier l'orthographe : sans suggestion, Remplacer par contient le mot ; taper le remplace aussitôt (PhotoCraft #14181)
    void spellingChangeTo424()
    {
        const QStringList savedWords = SpellingDialog::userWords();
        const auto restore = qScopeGuard([&] { SpellingDialog::setUserWords(savedWords); });
        SpellingDialog::setUserWords({});
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        img::TextContent t = content("xjqvzkwp recieve");
        t.language = "en-US";
        addText(s, t);
        SpellingDialog dlg(&w, s, c);
        QVERIFY(dlg.start());
        dlg.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dlg));
        QCOMPARE(dlg.current()->word, QStringLiteral("xjqvzkwp"));
        QVERIFY(dlg.current()->suggestions.isEmpty());
        QCOMPARE(dlg.changeToField()->text(), QStringLiteral("xjqvzkwp"));
        QCOMPARE(dlg.focusWidget(), dlg.changeToField());
        QCOMPARE(dlg.changeToField()->selectedText(), QStringLiteral("xjqvzkwp"));
        auto* ignore = dlg.findChild<QPushButton*>(QStringLiteral("spellingIgnore"));
        ignore->setFocus();
        ignore->click();
        QCOMPARE(dlg.current()->word, QStringLiteral("recieve"));
        QVERIFY(!dlg.current()->suggestions.isEmpty());
        QCOMPARE(dlg.changeToField()->text(), dlg.current()->suggestions.first());
        QCOMPARE(dlg.focusWidget(), dlg.changeToField());
        QTest::keyClicks(dlg.changeToField(), QStringLiteral("x"));
        QCOMPARE(dlg.changeToField()->text(), QStringLiteral("x"));
    }

    // Le dernier bouton de l'outil Texte ouvre et ferme Caractère et Paragraphe (PhotoCraft #12054)
    void textPanelsButton424()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        w.setTool(Tool::Type);
        auto* button = w.findChild<OptionsBar*>()->findChild<QToolButton*>(QStringLiteral("textPanels"));
        QVERIFY(button && button->isEnabled());
        QAction* shown = cmd(w, "window.panel.character");
        QVERIFY(!shown->isChecked());
        button->click();
        QTRY_VERIFY(shown->isChecked());
        QTRY_VERIFY(std::ranges::any_of(QApplication::allWidgets(), [](QWidget* p) { return qobject_cast<CharacterPanel*>(p) && p->isVisible(); }));
        button->click();
        QTRY_VERIFY(!shown->isChecked());
    }

    // Une autre famille part de son premier style, pour tout le texte visé (PhotoCraft #17344)
    void familyTakesFirstStyle424()
    {
        QStringList both;
        for (const QString& f : QFontDatabase::families())
            if (const QStringList k = QFontDatabase::styles(f); k.contains(QStringLiteral("Regular")) && k.contains(QStringLiteral("Bold"))) both << f;
        if (both.size() < 2) QSKIP("deux familles à Regular et Bold sont nécessaires");
        ToolState tools;
        tools.setTextFamily(both[0]);
        tools.setTextStyle(QStringLiteral("Bold"));
        tools.setTextFamily(both[0]); // la même garde son style
        QCOMPARE(tools.text.style, std::string("Bold"));
        tools.setTextFamily(both[1]);
        QCOMPARE(tools.text.style, std::string("Regular"));
        // Un texte aux styles mélangés : chaque caractère le prend, en un état
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        img::TextContent t = content("Bonjour");
        t.family = both[0].toStdString();
        t.style = "Regular";
        t.restyle(0, 3, [](img::CharStyle& k) { k.style = "Bold"; });
        const int layer = addText(s, t);
        w.setTool(Tool::Type);
        auto* family = w.findChild<OptionsBar*>()->findChild<QFontComboBox*>(QStringLiteral("textFamily"));
        const int before = s->history().index(), at = family->findText(both[1]);
        QVERIFY(at >= 0);
        family->setCurrentIndex(at);
        emit family->activated(at);
        QCOMPARE(s->history().index(), before + 1);
        for (const auto& r : s->doc().layer(layer).text->charRuns()) {
            QCOMPARE(r.style.family, both[1].toStdString());
            QCOMPARE(r.style.style, std::string("Regular"));
        }
    }

    // Un document s'ouvre au palier de zoom qui tient dans la vue ; Taille écran remplit ensuite exactement (PhotoCraft #17927)
    void opensOnZoomStop424()
    {
        MainWindow w;
        w.resize(1500, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(3000, 2000, true);
        QTRY_VERIFY(!c->awaitsFit());
        const double opened = c->zoom();
        c->fitOnScreen();
        const double fit = c->zoom();
        QVERIFY(opened <= fit);
        QVERIFY(std::abs(CanvasWidget::nextZoomStop(opened * 0.99, true) - opened) < 1e-9);
        QVERIFY(CanvasWidget::nextZoomStop(opened, true) > fit);
        // Très allongé : son plus petit zoom, même si l'image dépasse
        CanvasWidget* thin = w.newDocument(20000, 10, true);
        QTRY_VERIFY(!thin->awaitsFit());
        QVERIFY(std::abs(thin->zoom() - 0.2) < 1e-6);
        // Plus petit que la vue : 100 %
        CanvasWidget* small = w.newDocument(300, 200, true);
        QTRY_VERIFY(!small->awaitsFit());
        QCOMPARE(small->zoom(), 1.);
    }

    // Plusieurs calques, choisis ou liés : la boîte et les contrôles de l'outil Déplacement les entourent entiers, une sélection
    // ne limitant que les pixels qui bougent (PhotoCraft #25373)
    void severalLayersFrameWhole424()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 900, 600);
        QVERIFY(c);
        Session* s = c->session();
        img::Document& d = s->doc();
        w.setTool(Tool::Move);
        w.tools().move = {};
        w.tools().move.transformControls = true;
        const auto layer = [&](const char* name, img::Rect r) {
            addLayer(s, QLatin1String(name));
            d.activeLayer()->pixels.fillRect(r, {255, 0, 0, 255});
            s->commit(QStringLiteral("Remplir"));
            return d.active();
        };
        const int a = layer("A", {100, 100, 200, 200}), b = layer("B", {500, 300, 300, 200});
        const auto controls = [&] {
            const auto r = c->moveControlsRect();
            return r ? QRectF(c->toDoc(r->topLeft()), c->toDoc(r->bottomRight())).toRect() : QRect();
        };
        const auto opened = [&] {
            if (!c->beginTransform()) return QRect();
            const QRect r = w.tools().transform.box.toRect();
            c->cancelTransform();
            return r;
        };
        const QRect whole(100, 100, 700, 400), part(150, 150, 550, 300);
        s->setLayerSelection({a, b}, b);
        select(s, part);
        QCOMPARE(controls(), whole);
        QCOMPARE(opened(), whole);
        // Seuls les pixels choisis bougent
        QVERIFY(c->beginTransform());
        w.tools().transform.y += 50;
        emit c->transformChanged();
        QVERIFY(c->applyTransform());
        QCOMPARE(int(d.layer(a).pixelAt(120, 120).a), 255);
        QCOMPARE(int(d.layer(a).pixelAt(170, 170).a), 0);
        QCOMPARE(int(d.layer(a).pixelAt(170, 340).a), 255);
        s->undo();
        // Un calque seul garde le cadre de la sélection
        s->setLayerSelection({a}, a);
        QCOMPARE(controls(), part);
        QCOMPARE(opened(), part);
        // La sélection ne touche que l'un des deux, puis aucun : des cadres qui se croisent ne suffisent pas
        s->setLayerSelection({a, b}, b);
        select(s, {520, 320, 20, 20});
        QCOMPARE(controls(), whole);
        QCOMPARE(opened(), whole);
        select(s, {50, 150, 700, 400}); // elle dépasse des calques
        QCOMPARE(controls(), whole);
        QCOMPARE(opened(), whole);
        img::Mask gap = img::Mask::rect(900, 600, {60, 60, 20, 500});
        gap.combine(img::Mask::rect(900, 600, {820, 60, 20, 500}), img::Mask::Op::Add);
        s->combineSelection(gap, img::Mask::Op::Replace, QStringLiteral("Bords"));
        QVERIFY(!d.selection().bounds().intersected(img::layerFrame(d.layer(a))).empty());
        QCOMPARE(controls(), QRect());
        QCOMPARE(opened(), QRect());
        // Un calque lié : le même cadre depuis l'un des deux
        select(s, part);
        d.layer(a).link = d.layer(b).link = 7;
        s->setLayerSelection({b}, b);
        QCOMPARE(controls(), whole);
        QCOMPARE(opened(), whole);
        select(s, {520, 320, 20, 20});
        QCOMPARE(controls(), whole);
        s->deselect();
        QCOMPARE(controls(), whole);
        // Une pièce flottante : les calques tels que sa pose les laisse
        select(s, {500, 300, 300, 200});
        s->setLayerSelection({b}, b);
        QVERIFY(s->beginMoveSelected(false, {}).isEmpty());
        s->moveSelectedTo(50, 60);
        s->endMoveSelected();
        QVERIFY(s->hasFloatingPixels());
        const QRect after = controls();
        QCOMPARE(after, opened());
        QVERIFY(after.contains(QRect(100, 100, 200, 200)) && after.bottom() + 1 == 560);
    }
};

static const UiTestsIn<UiTest424ObjetsA> registered;
#include "test_424_objetsa.moc"

#include "common.h"

class UiTest429ObjetsA : public UiTests {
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
    static void click(CanvasWidget* c, QPointF at)
    {
        mouse(c, QEvent::MouseMove, at);
        mouse(c, QEvent::MouseButtonPress, at);
        mouse(c, QEvent::MouseButtonRelease, at);
        QTest::qWait(QApplication::doubleClickInterval() / 40);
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
    static QAction* cmd(MainWindow& w, const char* id) { return w.command(QLatin1String(id)); }
    static void rightClick(CanvasWidget* c, QPointF doc, Qt::KeyboardModifiers mods = {})
    {
        const QPoint at = c->fromDoc(doc).toPoint();
        QContextMenuEvent e(QContextMenuEvent::Mouse, at, c->mapToGlobal(at), mods);
        QApplication::sendEvent(c, &e);
    }
    // L'image d'un curseur peint, sans le mettre à la place du pointeur
    static bool sameCursor(const QCursor& a, const QCursor& b) { return a.hotSpot() == b.hotSpot() && a.pixmap().toImage() == b.pixmap().toImage(); }
    static void space(CanvasWidget* c, bool down) { down ? QTest::keyPress(c, Qt::Key_Space) : QTest::keyRelease(c, Qt::Key_Space); }

private slots:
    // Plume Courbure : un autre document affiché puis le premier ne change ni le tracé en cours, ni son historique. Échap ou un autre
    // outil y met fin comme sans détour (PhotoCraft #33419)
    void curvaturePenAcrossDocuments429()
    {
        MainWindow w;
        CanvasWidget* other = open(w);
        QVERIFY(other);
        const QPointF at[] = {{30, 120}, {70, 60}, {110, 120}, {150, 60}, {180, 120}};
        const auto show = [&](CanvasWidget* c) {
            w.documentArea()->tabs()->setCurrentIndex(w.documentArea()->indexOf(c));
            c->setFocus();
        };
        const auto fresh = [&] {
            CanvasWidget* c = w.newDocument(400, 300, true);
            w.command(QStringLiteral("view.actualPixels"))->trigger();
            w.setTool(Tool::CurvaturePen);
            c->setFocus();
            return c;
        };
        const auto work = [](CanvasWidget* c) { return c->session()->paths().empty() ? img::Path() : c->session()->paths().back().path; };
        const auto steps = [](CanvasWidget* c) {
            QStringList out;
            for (int i = 0; i < c->session()->history().count(); ++i) out << QString::fromStdString(c->session()->history().label(i));
            return out;
        };
        CanvasWidget* plain = fresh();
        for (const QPointF& p : at) click(plain, p);
        QCOMPARE(work(plain).subpaths.size(), size_t(1));
        QCOMPARE(work(plain).subpaths[0].knots.size(), size_t(5));
        for (const int before : {1, 3}) {
            CanvasWidget* c = fresh();
            for (int i = 0; i < 5; ++i) {
                if (i == before) {
                    show(other);
                    QVERIFY(w.currentCanvas() == other);
                    show(c);
                }
                click(c, at[i]);
            }
            QVERIFY(work(c) == work(plain));
            QCOMPARE(steps(c), steps(plain));
            // Dessiner dans l'autre document entre-temps n'y change rien non plus
            CanvasWidget* mixed = fresh();
            CanvasWidget* side = fresh();
            show(mixed);
            for (int i = 0; i < 5; ++i) {
                if (i == before) {
                    show(side);
                    click(side, {200, 200});
                    click(side, {240, 160});
                    show(mixed);
                }
                click(mixed, at[i]);
            }
            QVERIFY(work(mixed) == work(plain));
            QCOMPARE(work(side).subpaths.size(), size_t(1));
        }
        for (const int end : {0, 1}) { // Échap, un autre outil au retour
            CanvasWidget* c = fresh();
            for (int i = 0; i < 3; ++i) click(c, at[i]);
            show(other);
            if (end) w.setTool(Tool::Move);
            show(c);
            if (end) w.setTool(Tool::CurvaturePen);
            else QTest::keyClick(c, Qt::Key_Escape);
            const img::Path was = work(c);
            click(c, {250, 200});
            click(c, {300, 240});
            QCOMPARE(work(c).subpaths.size(), was.subpaths.size() + 1);
            QVERIFY(work(c).subpaths[0] == was.subpaths[0]);
        }
        for (auto* c : w.findChildren<CanvasWidget*>()) c->session()->setUnsaved(false);
    }

    // Une liste posée sur les calques de texte choisis est une étape, rejouée sur ceux d'un autre document (PhotoCraft #26175)
    void actionRecordsLists429()
    {
        using List = img::TextContent::List;
        using Kind = img::atn::Op::Kind;
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const int one = addText(s, content("un\ndeux", 40, 80)), two = addText(s, content("trois", 40, 220));
        w.setTool(Tool::Type);
        auto* panel = w.findChild<ActionsPanel*>();
        const auto record = [&](const std::function<void()>& run) {
            panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Liste"}}}});
            panel->select({0, 0, -1});
            panel->startRecording();
            run();
            panel->stop();
            return panel->sets()[0].actions[0].steps;
        };
        const auto kind = [](const img::ActionStep& step) { return img::atn::op(step.values); };
        for (const auto& [button, list, name] : {std::tuple{0, List::Bullet, "Liste à puces"}, std::tuple{1, List::Decimal, "Liste numérotée"}}) {
            s->setLayerSelection({one, two}, two);
            const auto steps = record([&] { QTest::mouseClick(w.paragraphPanel()->listButton(button), Qt::LeftButton); });
            QCOMPARE(s->doc().layer(one).text->lists, (std::vector<List>{list, list}));
            QCOMPARE(steps.size(), size_t(1));
            const auto op = kind(steps[0]);
            QVERIFY(op && op->kind == Kind::TextList && op->v[0] == double(list));
            QCOMPARE(QString::fromStdString(steps[0].label), QString::fromUtf8(name));
            const auto kept = panel->sets();
            // L'étape traverse un fichier .atn
            img::atn::Report out, in;
            const auto back = img::atn::read(img::atn::write(kept, out), in);
            QVERIFY(back.size() == 1 && back[0].actions[0].steps[0].values == steps[0].values);
            // Le même bouton retire la liste
            const auto off = record([&] { QTest::mouseClick(w.paragraphPanel()->listButton(button), Qt::LeftButton); });
            QVERIFY(s->doc().layer(one).text->lists.empty() && s->doc().layer(two).text->lists.empty());
            QVERIFY(off.size() == 1 && kind(off[0]) && kind(off[0])->v[0] == 0);
            QCOMPARE(QString::fromStdString(off[0].label), QStringLiteral("Retirer la liste"));
            // Rejouée : les textes choisis d'un autre document, en un pas d'historique
            panel->setSets(kept);
            CanvasWidget* d = w.newDocument(300, 200, true);
            const int there = addText(d->session(), content("a\nb\nc", 20, 60, 20));
            const int count = d->session()->history().count();
            QVERIFY(panel->playAction(0, 0));
            QCOMPARE(d->session()->doc().layer(there).text->lists, (std::vector<List>{list, list, list}));
            QCOMPARE(d->session()->history().count(), count + 1);
            // Sans calque de texte choisi, ou s'il est verrouillé, l'étape s'arrête ; de même pour une valeur inconnue
            const auto stops = [&](double value) {
                img::ActionStep step = steps[0];
                step.values = {img::atn::value({.kind = Kind::TextList, .v = {value}})};
                panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Liste", .steps = {step}}}}});
                bool asked = false;
                QTimer::singleShot(0, &w, [&] {
                    if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) asked = true, box->reject();
                });
                const bool played = panel->playAction(0, 0);
                return !played && asked;
            };
            d->session()->doc().layer(there).locks = img::LockAll;
            QVERIFY(stops(0));
            d->session()->doc().layer(there).locks = 0;
            QVERIFY(stops(99));
            d->session()->setActiveLayer(0);
            QVERIFY(stops(1));
            d->session()->setUnsaved(false);
            w.documentArea()->tabs()->setCurrentIndex(w.documentArea()->indexOf(c));
        }
        s->setUnsaved(false);
    }

    // Barre d'espace tenue, le clic droit ouvre le menu de la Main, ou du Zoom avec Ctrl ou Alt, quel que soit l'outil ; hors de
    // l'image, les couleurs du tour (PhotoCraft #11271, #20622)
    void spaceRightClick429()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        QStringList menuHand, menuZoom;
        const auto labels = [&](QPointF at, Qt::KeyboardModifiers mods = {}) {
            w.lastContextLabels_.clear();
            w.contextChoice_ = QStringLiteral("aucune"); // le menu se construit sans s'ouvrir
            rightClick(c, at, mods);
            return w.lastContextLabels_;
        };
        w.setTool(Tool::Hand);
        menuHand = labels({200, 150});
        w.setTool(Tool::Zoom);
        menuZoom = labels({200, 150});
        QVERIFY(menuHand.size() == 4 && menuZoom.size() == 7 && menuZoom.mid(0, 4) == menuHand);
        s->combineSelection(img::Mask::rect(400, 300, {100, 100, 200, 100}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        s->addLayer();
        for (const Tool t : {Tool::Move, Tool::Brush, Tool::RectMarquee, Tool::Pen, Tool::Gradient, Tool::CustomShape, Tool::Type, Tool::Crop}) {
            w.setTool(t);
            const int active = s->doc().active();
            space(c, true);
            QVERIFY(c->spaceHeld());
            QCOMPARE(labels({200, 150}), menuHand);
            QCOMPARE(labels({200, 150}, Qt::ControlModifier), menuZoom);
            QCOMPARE(labels({200, 150}, Qt::AltModifier), menuZoom);
            const QStringList around = labels({-20, 100});
            QVERIFY(around.contains(QStringLiteral("Gris foncé")) && !around.contains(QStringLiteral("100 %")));
            space(c, false);
            QVERIFY(!c->spaceHeld());
            QCOMPARE(s->doc().active(), active);
            QVERIFY(w.tools().tool == t);
        }
        // Relâchée, chaque outil retrouve le sien
        w.setTool(Tool::Move);
        QVERIFY(labels({200, 150}) != menuHand);
        // Une ligne agit
        w.setTool(Tool::Move);
        space(c, true);
        w.contextChoice_ = QStringLiteral("200 %");
        rightClick(c, {200, 150});
        QCOMPARE(c->zoom(), 2.0);
        space(c, false);
        // Pendant une saisie, Espace s'écrit : le menu du texte reste
        cmd(w, "view.actualPixels")->trigger();
        s->deselect();
        w.setTool(Tool::Type);
        QVERIFY(c->editTextLayer(addText(s, content("abc")), QPointF(50, 90)));
        space(c, true);
        QVERIFY(!c->spaceHeld());
        QVERIFY(labels({50, 90}) != menuHand);
        space(c, false);
        c->cancelText();
        s->setUnsaved(false);
    }

    // Le menu ouvert, les répétitions de la barre d'espace n'y choisissent rien ; relâchée pendant ce temps, elle ne tient plus la
    // vue. Échap ferme le menu seul : le recadrage en cours reste (PhotoCraft #11271)
    void spaceMenuKeys429()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        w.setTool(Tool::Crop);
        mouse(c, QEvent::MouseButtonPress, {60, 60});
        mouse(c, QEvent::MouseMove, {150, 120});
        mouse(c, QEvent::MouseMove, {300, 220});
        mouse(c, QEvent::MouseButtonRelease, {300, 220});
        QVERIFY(c->cropPending());
        for (const bool release : {false, true}) {
            bool opened = false, kept = false;
            QTimer::singleShot(300, &w, [&] {
                auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
                if (!menu) return;
                opened = true;
                menu->setActiveAction(menu->actions().at(2));
                for (int i = 0; i < 3; ++i) {
                    QKeyEvent again(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "), true);
                    QApplication::sendEvent(menu, &again);
                }
                kept = menu->isVisible();
                if (release) QTest::keyRelease(menu, Qt::Key_Space);
                QTest::keyClick(menu, Qt::Key_Escape);
            });
            space(c, true);
            rightClick(c, {180, 140});
            QVERIFY(opened && kept);
            QCOMPARE(c->spaceHeld(), !release);
            QCOMPARE(c->zoom(), 1.0);
            QVERIFY(c->cropPending());
            if (!release) space(c, false);
        }
        c->setFocus();
        QTest::keyClick(c, Qt::Key_Escape);
        QVERIFY(!c->cropPending());
        c->session()->setUnsaved(false);
    }

    // Outil Texte horizontal : la barre en I dans un cadre pointillé là où un clic commencerait un nouveau texte, seule sur un texte
    // qu'il reprendrait (PhotoCraft #12060)
    void newTextCursor429()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.setTool(Tool::Type);
        const QCursor fresh = paintcursors::newText(c->devicePixelRatioF());
        const auto over = [&](QPointF doc) {
            QTest::mouseMove(c, c->fromDoc(doc).toPoint());
            return c->cursor();
        };
        const QPointF empty(300, 250), on(60, 85);
        QVERIFY(sameCursor(over(empty), fresh) && sameCursor(over(on), fresh));
        addText(s, content("ABCDEF"));
        QCOMPARE(over(on).shape(), Qt::IBeamCursor);
        QVERIFY(sameCursor(over(empty), fresh));
        // Maj commence un nouveau texte sur l'ancien
        over(on);
        QTest::keyPress(c, Qt::Key_Shift, Qt::ShiftModifier);
        QVERIFY(sameCursor(c->cursor(), fresh));
        QTest::keyRelease(c, Qt::Key_Shift);
        QTRY_COMPARE(c->cursor().shape(), Qt::IBeamCursor);
        // Pendant une saisie, la barre seule partout
        QVERIFY(c->editTextLayer(0 + s->doc().active(), on));
        QCOMPARE(over(empty).shape(), Qt::IBeamCursor);
        c->cancelText();
        // Les autres outils de texte gardent le leur
        w.setTool(Tool::HorizontalTypeMask);
        QCOMPARE(over(empty).shape(), Qt::IBeamCursor);
        w.setTool(Tool::VerticalType);
        QVERIFY(sameCursor(over(empty), paintcursors::verticalType(true, c->devicePixelRatioF())));
        // Le point actif est sur la barre, plus près du bas : la ligne de base
        const QCursor drawn = paintcursors::newText(1);
        const QImage image = drawn.pixmap().toImage();
        const QPoint hot = drawn.hotSpot();
        const auto black = [&](int dx, int dy) { return image.pixelColor(hot + QPoint(dx, dy)).lightness() < 100 && image.pixelColor(hot + QPoint(dx, dy)).alpha() > 150; };
        QVERIFY(black(0, -5) && black(0, 2));
        QVERIFY(!black(5, -5));
        QVERIFY(hot.y() > image.height() / 2);
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest429ObjetsA> registered;
#include "test_429_objetsa.moc"

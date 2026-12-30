#include "common.h"

#include "actionspanel.h"
#include "typefields.h"
#include "textrender.h"

#include <thread>

class UiTest418ObjetsA : public UiTests {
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
    static QRect bounds(Session* s)
    {
        const img::Rect b = s->doc().selection().bounds();
        return QRect(b.x, b.y, b.w, b.h);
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
    // Le texte d'un calque tel que ses réglages le dessinent
    static img::Layer drawn(const img::Layer& l)
    {
        img::Layer out;
        out.pixels.setColor(l.pixels.color());
        out.text = l.text;
        renderTextLayer(out);
        return out;
    }
    static bool samePixels(const img::Layer& a, const img::Layer& b)
    {
        const img::Rect r = img::contentBounds(a).united(img::contentBounds(b));
        for (int y = r.y; y < r.bottom(); ++y)
            for (int x = r.x; x < r.right(); ++x)
                if (!(a.pixelAt(x, y) == b.pixelAt(x, y))) return false;
        return !r.empty();
    }

private slots:
    // Édition › Transformation › Déformation sur un calque de texte : ses styles seuls, Arc à 0 au départ, le texte reste
    // modifiable et une seule étape (PhotoCraft #3004, #12499, #27831)
    void typeWarp418()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const int layer = addText(s, content("Essai", 60, 150, 60));
        QAction* warp = w.command(QStringLiteral("edit.transform.warp"));
        QVERIFY(warp->isEnabled());
        for (const char* id : {"edit.transform.distort", "edit.transform.perspective", "edit.transform.splitWarpHorizontally", "edit.transform.splitWarpCrosswise"})
            QVERIFY2(!w.command(QLatin1String(id))->isEnabled(), id);
        const TransformState& t = w.tools().transform;
        const auto text = [&]() -> const img::TextContent& { return *s->doc().layer(layer).text; };
        const int states = s->history().count();
        warp->trigger();
        QVERIFY(c->isTransforming() && t.typeWarp && t.warp && t.warp->style == img::WarpStyle::Arc && t.warp->bend == 0);
        QVERIFY(warp->isChecked());
        QTest::keyClick(c, Qt::Key_Return);
        QVERIFY(!c->isTransforming());
        QCOMPARE(s->history().count(), states); // rien de changé, aucune étape

        // La barre : pas de fractionnement, grille grisée, Personnalisé hors d'atteinte ; Cylindre se choisit (PhotoCraft #28577)
        warp->trigger();
        auto* style = w.findChild<QComboBox*>(QStringLiteral("warpStyle"));
        QTRY_VERIFY(style && style->isVisible());
        for (int k = 0; k < 3; ++k) QVERIFY(!w.findChild<QToolButton*>(QStringLiteral("warpSplit%1").arg(k))->isVisible());
        QVERIFY(!w.findChild<QComboBox*>(QStringLiteral("warpGrid"))->isEnabled());
        auto* model = qobject_cast<QStandardItemModel*>(style->model());
        QVERIFY(model);
        QVERIFY(!model->item(style->findData(int(img::WarpStyle::Custom)))->isEnabled());
        QVERIFY(model->item(style->findData(int(img::WarpStyle::Cylinder)))->isEnabled());
        const auto pick = [&](img::WarpStyle k) {
            const int row = style->findData(int(k));
            style->setCurrentIndex(row);
            emit style->activated(row);
        };
        const auto bend = [&](double v) { w.findChild<QDoubleSpinBox*>(QStringLiteral("warpBend"))->setValue(v); };
        const img::Layer flat = s->doc().layer(layer);
        pick(img::WarpStyle::Flag);
        bend(30);
        QVERIFY(t.warp && t.warp->style == img::WarpStyle::Flag && t.warp->bend == 30);
        // Rien ne se saisit sur le canevas, et les flèches vont de pixel en pixel
        const auto before = *t.warp;
        drag(c, {120, 130}, {180, 170});
        QVERIFY(t.warp && *t.warp == before);
        c->setFocus();
        QTest::keyClick(c, Qt::Key_Right);
        QTest::keyClick(c, Qt::Key_Down, Qt::ShiftModifier);
        QTest::keyClick(c, Qt::Key_Return);
        QVERIFY(!c->isTransforming());
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(label(s), QStringLiteral("Déformation"));
        QCOMPARE(int(text().warpStyle), int(img::WarpStyle::Flag));
        QCOMPARE(text().warpBend, 30.f);
        QVERIFY(std::abs(text().m[4] - flat.text->m[4] - 1) < 1e-9 && std::abs(text().m[5] - flat.text->m[5] - 10) < 1e-9);
        QVERIFY(samePixels(s->doc().layer(layer), drawn(s->doc().layer(layer))));

        // Elle s'ouvre sur son style ; Annuler la boîte ne change rien ; sans courbure ni distorsion, elle est retirée
        warp->trigger();
        QVERIFY(t.warp->style == img::WarpStyle::Flag && t.warp->bend == 30);
        bend(-50);
        QTest::keyClick(c, Qt::Key_Escape);
        QCOMPARE(text().warpBend, 30.f);
        QVERIFY(samePixels(s->doc().layer(layer), drawn(s->doc().layer(layer))));
        warp->trigger();
        bend(0);
        c->setFocus();
        QTest::keyClick(c, Qt::Key_Return);
        QVERIFY(!text().warped());
        QCOMPARE(s->history().count(), states + 2);
        s->undo();
        QCOMPARE(text().warpBend, 30.f);
        QVERIFY(samePixels(s->doc().layer(layer), drawn(s->doc().layer(layer))));

        // Une boîte déjà transformée s'applique d'abord ; le bouton de la barre revient au cadre sans la déformation
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        w.tools().transform.scaleX = 2;
        warp->trigger();
        QVERIFY(c->isTransforming() && t.typeWarp);
        QVERIFY(std::abs(text().m[0] - 2) < 1e-9);
        bend(80);
        w.findChild<QToolButton*>(QStringLiteral("toFreeTransform"))->click();
        QVERIFY(c->isTransforming() && !t.warp && !t.typeWarp);
        c->cancelTransform();
        QCOMPARE(text().warpBend, 30.f);

        // Faux gras : refusée, comme Déformer le texte
        img::TextContent heavy = text();
        heavy.setCharRuns({{0, [&] { auto f = heavy.firstStyle(); f.styles |= img::TextContent::FauxBold; return f; }()}});
        s->setLayerText(layer, heavy);
        s->commitText(QStringLiteral("Gras"));
        QStringList said;
        connect(c, &CanvasWidget::message, &w, [&](const QString& m) { said << m; });
        warp->trigger();
        QVERIFY(!c->isTransforming());
        QVERIFY(said.size() == 1 && said[0].contains(QStringLiteral("Faux gras")));
        // Avec une sélection, tout le sous-menu est gris
        select(s, {10, 10, 50, 50});
        QTRY_VERIFY(!warp->isEnabled());
        s->setUnsaved(false);
    }

    // Enregistrée puis rejouée, après un passage par un .atn (PhotoCraft #3004)
    void typeWarpAction418()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const int layer = addText(s, content("Essai", 60, 150, 60));
        const int start = s->history().index();
        auto* panel = w.findChild<ActionsPanel*>();
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Texte"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        auto* style = w.findChild<QComboBox*>(QStringLiteral("warpStyle"));
        style->setCurrentIndex(style->findData(int(img::WarpStyle::Arch)));
        w.findChild<QDoubleSpinBox*>(QStringLiteral("warpBend"))->setValue(40);
        c->setFocus();
        QTest::keyClick(c, Qt::Key_Right);
        QTest::keyClick(c, Qt::Key_Return);
        panel->stop();
        const img::TextContent want = *s->doc().layer(layer).text;
        QCOMPARE(int(want.warpStyle), int(img::WarpStyle::Arch));
        img::atn::Report out, in;
        auto back = img::atn::read(img::atn::write(panel->sets(), out), in);
        QVERIFY(back.size() == 1 && !back[0].actions[0].steps.empty());
        s->jumpTo(start);
        QVERIFY(!s->doc().layer(layer).text->warped());
        panel->setSets(back);
        QVERIFY(panel->playAction(0, 0));
        const img::TextContent got = *s->doc().layer(layer).text;
        QCOMPARE(got.warpBend, 40.f);
        QCOMPARE(int(got.warpStyle), int(want.warpStyle));
        QVERIFY(std::abs(got.m[4] - want.m[4]) < 1e-9);
        s->setUnsaved(false);
    }

    // Un déplacement enregistré ne passe pas outre un calque lié verrouillé, ni un calque rangé sous le groupe (PhotoCraft #18138)
    void playedMoveKeepsLocks418()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        img::Document& d = s->doc();
        const auto square = [&](int x) {
            s->addLayer();
            d.activeLayer()->pixels.fillRect({x, 20, 10, 10}, img::Rgba8{255, 0, 0, 255});
            s->commit(QStringLiteral("Carré"));
            return d.active();
        };
        const int a = square(20), b = square(60);
        s->setActiveLayer(a);
        auto* panel = w.findChild<ActionsPanel*>();
        const auto left = [&](int i) { return img::contentBounds(d.layer(i)).x; };
        // L'étape telle que l'outil Déplacement l'enregistre
        w.setTool(Tool::Move);
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Déplacer"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        c->setFocus();
        QTest::keyClick(c, Qt::Key_Right, Qt::ShiftModifier);
        panel->stop();
        QCOMPARE(left(a), 30);
        QCOMPARE(panel->sets()[0].actions[0].steps.size(), size_t(1));
        img::atn::Report out, in;
        panel->setSets(img::atn::read(img::atn::write(panel->sets(), out), in));
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(left(a), 40);
        d.layer(a).link = d.layer(b).link = 1;
        d.layer(b).locks = img::LockAll;
        const int states = s->history().count();
        QTimer closer; // l'alerte de l'étape refusée
        connect(&closer, &QTimer::timeout, &w, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->reject();
        });
        closer.start(20);
        panel->playAction(0, 0);
        QVERIFY(left(a) == 40 && left(b) == 60);
        QCOMPARE(s->history().count(), states);
        d.layer(b).locks = 0;
        QVERIFY(panel->playAction(0, 0));
        QVERIFY(left(a) == 50 && left(b) == 70);
        s->setUnsaved(false);
    }

    // Un masque ne change pas la boîte d'un texte, et une symétrie garde les deux ensemble (PhotoCraft #20036)
    void maskedTextBox418()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const int layer = addText(s, content("Lin", 60, 150, 60));
        const auto box = [&] {
            c->beginTransform(CanvasWidget::TransformMode::Free);
            const QRectF r = w.tools().transform.box;
            c->cancelTransform();
            return r;
        };
        const QRectF bare = box();
        const img::Layer shown = s->doc().layer(layer);
        const img::Rect ink = img::contentBounds(shown);
        // Le masque laisse voir la moitié gauche du texte
        select(s, {ink.x - 5, ink.y - 5, ink.w / 2 + 5, ink.h + 10});
        w.command(QStringLiteral("layer.layerMask.revealSelection"))->trigger();
        QVERIFY(s->doc().layer(layer).mask);
        s->setEditingMask(false);
        QCOMPARE(box(), bare);
        const QImage before = s->render();
        const auto lit = [&](const QImage& img) {
            QRect r;
            for (int y = 0; y < img.height(); ++y)
                for (int x = 0; x < img.width(); ++x)
                    if (qAlpha(img.pixel(x, y)) > 0 && img.pixel(x, y) != qRgba(255, 255, 255, 255)) r |= QRect(x, y, 1, 1);
            return r;
        };
        const QRect was = lit(before);
        w.command(QStringLiteral("edit.transform.flipHorizontal"))->trigger();
        const QRect now = lit(s->render());
        QVERIFY(std::abs(now.width() - was.width()) <= 2); // le masque suit : la même moitié du texte
        const double middle = bare.center().x();
        QVERIFY2(std::abs((now.left() + now.right() + 1) / 2.0 - (2 * middle - (was.left() + was.right() + 1) / 2.0)) <= 1.5, "à la place reflétée");
        s->setUnsaved(false);
    }

    // Déformation est cochée tant que l'objet dynamique actif est déformé (PhotoCraft #9798)
    void warpChecked418()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({100, 100, 120, 80}, img::Rgba8{255, 0, 0, 255});
        s->commit(QStringLiteral("Carré"));
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        QVERIFY(s->doc().activeLayer()->smart);
        QAction* warp = w.command(QStringLiteral("edit.transform.warp"));
        QVERIFY(warp->isEnabled() && !warp->isChecked());
        warp->trigger();
        QVERIFY(warp->isChecked());
        auto* style = w.findChild<QComboBox*>(QStringLiteral("warpStyle"));
        style->setCurrentIndex(style->findData(int(img::WarpStyle::Arc)));
        QTest::keyClick(c, Qt::Key_Return);
        QVERIFY(!c->isTransforming());
        QVERIFY(warp->isChecked());
        s->undo();
        QTRY_VERIFY(!warp->isChecked());
        s->setUnsaved(false);
    }

    // L et H du Recadrage en colonnes, de la taille des Préférences (PhotoCraft #16812)
    void cropColumns418()
    {
        const auto [column, gutter] = Preferences::columns();
        const CropLength two = CropSettings::parseSize(QStringLiteral("2 col"), 0);
        QVERIFY(two == (CropLength{2, CropLength::Columns}));
        QCOMPARE(CropSettings::lengthText(two), QStringLiteral("2 col"));
        QVERIFY(std::abs(two.pixels(144) - (2 * (column + gutter) - gutter) * 2) < 1e-9);
        QVERIFY(std::abs(two.in(1, 144).pixels(144) - two.pixels(144)) < 1e-9);
        QVERIFY(CropSettings::parseSize(QStringLiteral("3"), CropLength::Columns) == (CropLength{3, CropLength::Columns}));
        QVERIFY(CropSettings::parseSize(QStringLiteral("3 in"), CropLength::Columns) == (CropLength{3, 1}));

        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        c->session()->doc().resolution = 72;
        CropSettings& crop = w.tools().crop;
        crop.ratio = CropSettings::Size;
        crop.width = {4, 1};
        crop.height = {6, 1};
        crop.resolution = 0;
        w.setTool(Tool::Crop);
        auto* width = w.findChild<QLineEdit*>(QStringLiteral("cropWidth"));
        QTRY_VERIFY(width && width->isVisible());
        const double pixels = crop.width.pixels(72);
        emit width->customContextMenuRequested(QPoint(3, 3));
        auto* menu = width->findChild<QMenu*>(QStringLiteral("lengthUnits"));
        QVERIFY(menu && menu->actions().size() == 7);
        QCOMPARE(menu->actions().last()->text(), QStringLiteral("Colonnes"));
        menu->actions().last()->trigger();
        menu->close();
        QCOMPARE(crop.width.unit, int(CropLength::Columns));
        QVERIFY(std::abs(crop.width.pixels(72) - pixels) < 1e-6); // la même longueur
        width->setFocus();
        width->selectAll();
        QTest::keyClicks(width, QStringLiteral("2"));
        QTest::keyClick(width, Qt::Key_Return);
        QVERIFY(crop.width == two);
        QCOMPARE(width->text(), QStringLiteral("2 col"));
        crop.width = crop.height = {};
        c->session()->setUnsaved(false);
    }

    // Une boîte en coins libres se reflète le long de ses axes, comme à l'écran quand ses côtés sont droits (PhotoCraft #20787)
    void distortedFlip418()
    {
        const auto near = [](QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()) < 1e-6; };
        const auto boxed = [](double angle) {
            TransformState t;
            t.start(QRectF(200, 200, 500, 300));
            t.angle = angle;
            return t;
        };
        // Tournée de 30° : les coins échangent leurs places deux à deux, rien ne bouge
        for (const auto turn : {img::Turn::FlipHorizontal, img::Turn::FlipVertical}) {
            TransformState t = boxed(30);
            t.makeQuad();
            const auto q = *t.quad;
            t.preset(turn);
            const std::array<size_t, 4> to = turn == img::Turn::FlipHorizontal ? std::array<size_t, 4>{1, 0, 3, 2} : std::array<size_t, 4>{3, 2, 1, 0};
            for (size_t i = 0; i < 4; ++i) QVERIFY(near((*t.quad)[i], q[to[i]]));
        }
        // Un quart de tour : l'horizontale de l'écran, qui est la verticale de la boîte
        TransformState t = boxed(90);
        t.makeQuad();
        auto q = *t.quad;
        const QPointF p = t.pivot();
        t.preset(img::Turn::FlipHorizontal);
        for (size_t i = 0; i < 4; ++i) QVERIFY(near((*t.quad)[i], {2 * p.x() - q[i].x(), q[i].y()}));
        // Un coin tiré : plus un quart de tour, donc ses propres axes, et deux fois la même symétrie la ramène
        t = boxed(90);
        t.makeQuad();
        (*t.quad)[2] += QPointF(-30, 40);
        t.setPivot((*t.quad)[0]);
        q = *t.quad;
        t.preset(img::Turn::FlipHorizontal);
        const QPointF along = q[1] - q[0], moved = (*t.quad)[1] - q[0]; // à l'envers sur la même droite, en perspective
        QVERIFY(QPointF::dotProduct(along, moved) < 0);
        QVERIFY(std::abs(along.x() * moved.y() - along.y() * moved.x()) < 1e-6 * std::hypot(along.x(), along.y()) * std::hypot(moved.x(), moved.y()));
        t.preset(img::Turn::FlipHorizontal);
        for (size_t i = 0; i < 4; ++i) QVERIFY(std::hypot((*t.quad)[i].x() - q[i].x(), (*t.quad)[i].y() - q[i].y()) < 1e-3);
    }

    // Les champs d'une boîte distordue lisent ses plus longs côtés ; valeurs mesurées par PhotoCraft (#28330)
    void distortedFields418()
    {
        const auto shows = [](const TransformState& t, const std::array<double, 5>& want) {
            const auto r = t.readout();
            const std::array<double, 5> got{r.scaleX * 100, r.scaleY * 100, r.angle, r.skewX, r.skewY};
            bool same = true;
            for (size_t i = 0; i < 5; ++i) same = same && std::abs(got[i] - want[i]) < 0.011;
            if (!same) qInfo() << got[0] << got[1] << got[2] << got[3] << got[4];
            return same;
        };
        TransformState start;
        start.start(QRectF(200, 200, 500, 300));
        const auto pulled = [&](TransformState t, std::initializer_list<std::pair<size_t, QPointF>> by) {
            t.makeQuad();
            for (const auto& [i, d] : by) (*t.quad)[i] += d;
            return t;
        };
        const std::array<double, 5> plain{100, 100, 0, 0, 0};
        QVERIFY(shows(pulled(start, {{0, {100, 50}}}), plain));
        QVERIFY(shows(pulled(start, {{1, {-100, 50}}}), plain));
        QVERIFY(shows(pulled(start, {{2, {-100, -50}}}), plain));
        QVERIFY(shows(pulled(start, {{3, {100, -50}}}), plain));
        QVERIFY(shows(pulled(start, {{2, {100, 50}}}), {120.42, 113.50, 4.76, 20.71, 0}));
        QVERIFY(shows(pulled(start, {{1, {0, 50}}, {2, {0, 50}}}), {100, 100, 0, 0, 5.71}));
        QVERIFY(shows(pulled(start, {{1, {0, -90}}}), {100, 130, 0, 0, -10.20}));
        QVERIFY(shows(pulled(start, {{0, {100, 0}}, {1, {-100, 0}}}), {100, 100, 0, 18.43, 0}));
        // Demi-tour : ce qui a été tapé, puis des tailles négatives une fois penchée
        TransformState half = start;
        half.turnTo(180);
        QVERIFY(shows(pulled(half, {}), {100, 100, 180, 0, 0}));
        QVERIFY(shows(pulled(half, {{0, {60, 0}}, {1, {60, 0}}}), {-100, -100, 0, 11.31, 0}));
        TransformState flipped = start;
        flipped.preset(img::Turn::FlipHorizontal);
        QVERIFY(shows(pulled(flipped, {}), {-100, 100, 0, 0, 0}));
        QVERIFY(shows(pulled(flipped, {{0, {100, -50}}}), {120.42, -113.50, 175.24, -20.71, 0}));
        TransformState leaning = start;
        leaning.skewTo(0, 10);
        QVERIFY(shows(pulled(leaning, {}), {100, 100, 0, 0, 10}));
        QVERIFY(shows(pulled(leaning, {{0, {60, 0}}, {1, {60, 0}}}), {101.54, 101.95, 10, -1.31, 0}));
        // Ce qu'on tape dans une boîte distordue y reste, et un déplacement ne le change pas
        TransformState t = pulled(start, {{2, {100, 50}}});
        t.turnTo(30);
        QVERIFY(shows(t, {120.42, 113.50, 30, 20.71, 0}));
        t.skewTo(t.readout().skewX, 12);
        QVERIFY(shows(t, {120.42, 113.50, 30, 20.71, 12}));
        t.movePivotTo({10, 20});
        QVERIFY(shows(t, {120.42, 113.50, 30, 20.71, 12}));
    }

    // Une taille de grille hors de 1 à 50 : l'alerte, la valeur la plus proche, et la boîte reste ouverte (PhotoCraft #12502)
    void customGridLimits418()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({100, 100, 120, 80}, img::Rgba8{255, 0, 0, 255});
        s->commit(QStringLiteral("Carré"));
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        auto* grid = w.findChild<QComboBox*>(QStringLiteral("warpGrid"));
        QString alert;
        bool stayed = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg || dlg->objectName() != QLatin1String("warpCustomGridDialog")) return;
            auto* columns = dlg->findChild<QSpinBox*>(QStringLiteral("warpGridColumns"));
            columns->setFocus();
            columns->selectAll();
            QTest::keyClicks(columns, QStringLiteral("80"));
            QTimer::singleShot(50, &w, [&] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    alert = box->text();
                    box->accept();
                }
            });
            dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            QTest::qWait(150);
            stayed = dlg->isVisible() && columns->value() == 50;
            columns->setValue(2);
            dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        emit grid->activated(grid->findData(-1));
        QVERIFY2(alert.contains(QStringLiteral("50")), qPrintable(alert));
        QVERIFY(stayed);
        QVERIFY(w.tools().transform.hasWarpGrid(2, 3));
        c->cancelTransform();
        s->setUnsaved(false);
    }

    // Les espaces de fin d'un texte de point ne décalent pas la ligne, avec un liant invisible aussi (PhotoCraft #12326)
    void hangingSpaceBeforeJoiner418()
    {
        const auto ends = [](const std::string& text, img::TextContent::Align align, float scaleX, bool whole) {
            img::TextContent t = content(text, 200, 100, 40);
            t.align = align;
            t.hscale = scaleX * 100;
            t.fractionalWidths = !whole;
            img::Layer l;
            l.text = std::make_shared<const img::TextContent>(t);
            renderTextLayer(l);
            return img::contentBounds(l);
        };
        using A = img::TextContent::Align;
        for (const bool whole : {false, true})
            for (const float scale : {1.f, 0.5f})
                for (const A align : {A::Right, A::Center}) {
                    const img::Rect plain = ends("ab", align, scale, whole);
                    QVERIFY(!plain.empty());
                    for (const char* text : {"ab ", "ab   ", "ab \u200D", "ab  \u200D", "ab \u2060", "ab\u200C \u200C"}) {
                        const img::Rect r = ends(text, align, scale, whole);
                        QVERIFY2(r == plain, qPrintable(QStringLiteral("« %1 » %2 %3 : %4 au lieu de %5").arg(QString::fromUtf8(text).toHtmlEscaped()).arg(int(align)).arg(scale).arg(r.x).arg(plain.x)));
                    }
                    const img::Rect hebrew = ends("שלום", align, scale, whole), spaced = ends("שלום  ", align, scale, whole);
                    QVERIFY2(std::abs(spaced.x - hebrew.x) <= 1 && std::abs(spaced.w - hebrew.w) <= 1, qPrintable(QStringLiteral("%1 au lieu de %2").arg(spaced.x).arg(hebrew.x)));
                }
    }

    // L'historique nomme ce qui a changé : caractères, paragraphes, orientation (PhotoCraft #12048)
    void typeStepNames418()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        addText(s, content("Pas", 60, 150, 60));
        w.setTool(Tool::Type);
        const auto apply = [&](const std::function<void(img::TextContent&)>& change) {
            change(w.tools().text);
            c->applyTextOptions();
            return label(s);
        };
        QCOMPARE(apply([](auto& t) { t.size = 40; }), QStringLiteral("Définir le style de caractère"));
        QCOMPARE(apply([](auto& t) { t.align = img::TextContent::Align::Center; }), QStringLiteral("Définir le style de paragraphe"));
        QCOMPARE(apply([](auto& t) { t.size = 50, t.align = img::TextContent::Align::Right; }), QStringLiteral("Modifier le calque de texte"));
        w.command(QStringLiteral("type.orientation.vertical"))->trigger();
        QCOMPARE(label(s), QStringLiteral("Orientation verticale"));
        w.command(QStringLiteral("type.orientation.horizontal"))->trigger();
        QCOMPARE(label(s), QStringLiteral("Orientation horizontale"));
        s->setUnsaved(false);
    }

    // Un texte agrandi et tourné, puis l'image agrandie : ses pixels sont ceux que ses réglages dessinent
    void resizedImageDrawsType418()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const int layer = addText(s, content("Net", 40, 100, 20));
        const auto stretch = [&](double kx, double ky, double angle) {
            if (!c->beginTransform(CanvasWidget::TransformMode::Free)) return false;
            TransformState& t = w.tools().transform;
            t.scaleX = kx, t.scaleY = ky, t.angle = angle;
            return c->commitTransform();
        };
        const auto apart = [](const img::Layer& a, const img::Layer& b) {
            int most = 0;
            const img::Rect r = img::contentBounds(a).united(img::contentBounds(b));
            for (int y = r.y; y < r.bottom(); ++y)
                for (int x = r.x; x < r.right(); ++x) most = std::max(most, std::abs(a.pixelAt(x, y).a - b.pixelAt(x, y).a));
            return most;
        };
        // Le texte tel qu'il sera dans l'image agrandie, dessiné à chaque pas : toujours les mêmes pixels, quoi que la police ait
        // dessiné entre-temps
        std::optional<img::Layer> first;
        const auto steady = [&](double scale) {
            auto t = std::make_shared<img::TextContent>(*s->doc().layer(layer).text);
            for (double& v : t->m) v *= scale;
            img::Layer now;
            now.text = t;
            renderTextLayer(now);
            if (!first) first = now;
            return apart(*first, now) == 0;
        };
        QVERIFY(stretch(3, 3, 0));
        QVERIFY(stretch(0.5, 0.8, 20));
        addText(s, content("Deux", 40, 200, 20));
        s->doc().setLayerSelected(layer, true);
        QVERIFY(stretch(1.5, 1.5, 0));
        QVERIFY(steady(2));
        img::TextContent lost = content("Perdu", 100, 100, 20);
        lost.family = "Police absente 415";
        const int gone = addText(s, lost);
        QVERIFY(steady(2));
        img::Layer& red = s->doc().layer(gone);
        red.pixels.clear();
        red.x = red.y = 0;
        red.pixels.fillRect({100, 80, 40, 20}, img::Rgba8{255, 0, 0, 255});
        s->commitText(QStringLiteral("Fichier"));
        s->setActiveLayer(gone);
        QVERIFY(steady(2));
        QVERIFY(Session::keepsTextPixels(s->doc().layer(gone)));
        QVERIFY(stretch(2, 2, 0));
        QVERIFY(steady(2));
        s->resizeImage(800, 600, img::Resample::Bilinear);
        const img::Layer& l = s->doc().layer(layer);
        QVERIFY(steady(1));
        const img::Layer one = drawn(l);
        QCOMPARE(apart(l, one), 0);
        QVERIFY(samePixels(l, one));
        s->setUnsaved(false);
    }

    // Le même texte se dessine toujours pareil, quoi qu'on ait dessiné entre-temps
    void typeDrawsTheSame418()
    {
        const auto shape = [](double scale, double angle) {
            img::TextContent t = content("Net", 150, 150, 20);
            const double a = angle * 3.14159265358979 / 180;
            t.m = {scale * std::cos(a), scale * std::sin(a), -scale * std::sin(a), scale * std::cos(a), 150, 150};
            return t;
        };
        const auto render = [](const img::TextContent& t) {
            img::Layer l;
            l.text = std::make_shared<const img::TextContent>(t);
            renderTextLayer(l);
            return l;
        };
        const auto worst = [](const img::Layer& a, const img::Layer& b) {
            int most = 0;
            const img::Rect r = img::contentBounds(a).united(img::contentBounds(b));
            for (int y = r.y; y < r.bottom(); ++y)
                for (int x = r.x; x < r.right(); ++x) most = std::max(most, std::abs(a.pixelAt(x, y).a - b.pixelAt(x, y).a));
            return most;
        };
        for (const double scale : {1., 1.5, 2., 3., 4., 6.})
            for (const double angle : {0., 20., 45.}) {
                const img::TextContent t = shape(scale, angle);
                const img::Layer first = render(t);
                for (const double other : {1., 2.5, 4., 8.}) render(shape(other, angle));
                const int again = worst(first, render(t));
                img::Layer apart; // Taille de l'image et Mettre à jour dessinent sur un autre fil
                std::thread([&] { apart = render(t); }).join();
                const int other = worst(first, apart);
                QVERIFY2(other == 0, qPrintable(QStringLiteral("%1 × %2°, autre fil : %3").arg(scale).arg(angle).arg(other)));
                QVERIFY2(again == 0, qPrintable(QStringLiteral("%1 × %2° : %3").arg(scale).arg(angle).arg(again)));
            }
    }
};

static const UiTestsIn<UiTest418ObjetsA> registered;
#include "test_418_objetsa.moc"

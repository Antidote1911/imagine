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

        // La barre : pas de fractionnement, grille grisée, Personnalisé et Cylindre hors d'atteinte
        warp->trigger();
        auto* style = w.findChild<QComboBox*>(QStringLiteral("warpStyle"));
        QTRY_VERIFY(style && style->isVisible());
        for (int k = 0; k < 3; ++k) QVERIFY(!w.findChild<QToolButton*>(QStringLiteral("warpSplit%1").arg(k))->isVisible());
        QVERIFY(!w.findChild<QComboBox*>(QStringLiteral("warpGrid"))->isEnabled());
        auto* model = qobject_cast<QStandardItemModel*>(style->model());
        QVERIFY(model);
        for (const auto k : {img::WarpStyle::Custom, img::WarpStyle::Cylinder}) QVERIFY(!model->item(style->findData(int(k)))->isEnabled());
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
};

static const UiTestsIn<UiTest418ObjetsA> registered;
#include "test_418_objetsa.moc"

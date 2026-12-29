#include "common.h"

#include "icons.h"
#include "paragraphpanel.h"
#include "textrender.h"

class UiTest415ObjetsA : public UiTests {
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
    // Des paragraphes qui n'ont pas les mêmes limites de césure : un champ vide chacune, et seule celle qu'on touche change (PhotoCraft #29152)
    void hyphenLimitsMixed415()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        img::TextContent t = content("Un gouvernement\nDeux gouvernements", 20, 20, 20);
        t.box = true;
        t.boxW = 200;
        t.boxH = 200;
        img::ParaStyle one, two;
        one.hyphenate = two.hyphenate = true;
        one.hyphenation.afterFirst = 3;
        two.hyphenation.afterFirst = 5;
        two.hyphenation.limit = 7;
        two.hyphenation.zone = 24;
        two.hyphenation.capitalized = false;
        t.setParaStyles({one, two});
        const int layer = addText(s, t);
        w.setTool(Tool::Type);
        const auto dialog = [&](const std::function<void(QDialog*)>& steps) {
            bool ran = false;
            QTimer::singleShot(0, this, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!d) return;
                steps(d);
                ran = true;
                if (d->isVisible()) d->reject();
            });
            w.paragraphPanel()->editHyphenation();
            return ran;
        };
        const auto number = [](QDialog* d, const char* name) { return d->findChild<QDoubleSpinBox*>(QLatin1String(name)); };
        const auto capitals = [](QDialog* d) { return d->findChild<QCheckBox*>(QStringLiteral("hyphenCapitals")); };
        const auto para = [&](size_t i) { return s->doc().layer(layer).text->paraAt(i); };
        const int steps = s->history().count();
        QVERIFY(dialog([&](QDialog* d) {
            QCOMPARE(number(d, "hyphenWordSize")->value(), double(one.hyphenation.wordSize - 1)); // la même partout
            for (const char* name : {"hyphenAfterFirst", "hyphenLimit", "hyphenZone"}) QVERIFY2(number(d, name)->text().trimmed().isEmpty(), name);
            QCOMPARE(capitals(d)->checkState(), Qt::PartiallyChecked);
            d->accept();
        }));
        QCOMPARE(s->history().count(), steps); // rien de touché, rien de changé
        QVERIFY(dialog([&](QDialog* d) {
            number(d, "hyphenAfterFirst")->setValue(4);
            d->accept();
        }));
        QCOMPARE(s->history().count(), steps + 1);
        one.hyphenation.afterFirst = two.hyphenation.afterFirst = 4;
        QVERIFY(para(0).hyphenation == one.hyphenation && para(1).hyphenation == two.hyphenation);
        QVERIFY(dialog([&](QDialog* d) {
            QCOMPARE(number(d, "hyphenAfterFirst")->value(), 4.);
            capitals(d)->setCheckState(Qt::Checked);
            number(d, "hyphenLimit")->setValue(2);
            d->accept();
        }));
        one.hyphenation.limit = two.hyphenation.limit = 2;
        two.hyphenation.capitalized = true;
        QVERIFY(para(0).hyphenation == one.hyphenation && para(1).hyphenation == two.hyphenation);
    }

    // Un texte transformé est redessiné à sa nouvelle taille ; quand sa police manque, il garde ses pixels (PhotoCraft #7278)
    void transformedTypeStaysSharp415()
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
        QVERIFY(stretch(3, 3, 0));
        const img::Layer* l = &s->doc().layer(layer);
        QVERIFY(std::abs(l->text->m[0] - 3) < 1e-9);
        QVERIFY(samePixels(*l, drawn(*l)));
        QVERIFY(stretch(0.5, 0.8, 20));
        l = &s->doc().layer(layer);
        QVERIFY(samePixels(*l, drawn(*l)));
        // Avec un autre calque aussi
        const int second = addText(s, content("Deux", 40, 200, 20));
        s->doc().setLayerSelected(layer, true);
        QVERIFY(stretch(1.5, 1.5, 0));
        for (const int i : {layer, second}) QVERIFY(samePixels(s->doc().layer(i), drawn(s->doc().layer(i))));

        // Police absente : les pixels du fichier, que la police de remplacement ne dessinerait pas
        img::TextContent lost = content("Perdu", 100, 100, 20);
        lost.family = "Police absente 415";
        const int gone = addText(s, lost);
        const auto block = [&] {
            img::Layer& at = s->doc().layer(gone);
            at.pixels.clear();
            at.x = at.y = 0;
            at.pixels.fillRect({100, 80, 40, 20}, img::Rgba8{255, 0, 0, 255});
            s->commitText(QStringLiteral("Fichier"));
        };
        block();
        s->setActiveLayer(gone);
        QVERIFY(Session::keepsTextPixels(s->doc().layer(gone)));
        QVERIFY(stretch(2, 2, 0));
        l = &s->doc().layer(gone);
        QCOMPARE(img::contentBounds(*l).w, 80);
        QCOMPARE(img::contentBounds(*l).h, 40);
        QVERIFY(l->text && std::abs(l->text->m[0] - 2) < 1e-9);
        const img::Rect red = img::contentBounds(*l);
        QCOMPARE(l->pixelAt(red.x + 20, red.y + 20), (img::Rgba8{255, 0, 0, 255}));
        // De même quand le document entier tourne ou change de taille
        s->resizeImage(800, 600, img::Resample::Bilinear);
        l = &s->doc().layer(gone);
        QCOMPARE(img::contentBounds(*l).w, 160);
        // Mettre à jour tous les calques de texte les redessine
        w.command(QStringLiteral("type.updateAllTextLayers"))->trigger();
        QVERIFY(samePixels(s->doc().layer(gone), drawn(s->doc().layer(gone))));
        s->setUnsaved(false);
    }

    // La boîte montre un texte agrandi redessiné, sans attendre la validation (PhotoCraft #5901)
    void enlargedTypePreview415()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        addText(s, content("Hi", 60, 60, 12));
        QVERIFY(c->beginTransform(CanvasWidget::TransformMode::Free));
        TransformState& t = w.tools().transform;
        t.scaleX = t.scaleY = 8;
        const auto shot = [&] {
            c->update();
            return c->grab().toImage();
        };
        const QImage stretched = shot();
        QTRY_VERIFY(shot() != stretched);
        c->cancelTransform();
        s->setUnsaved(false);
    }

    // Les tabulations s'arrêtent à chaque demi-pouce du bord du cadre ou de l'origine, comme dans Photoshop (PhotoCraft #1881)
    void tabStops415()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const auto places = [](const img::TextContent& t) {
            const auto info = layoutText(t);
            std::vector<double> out;
            const auto& line = info->lines.front();
            for (int i = 0; i < line.end - line.start; ++i)
                if (info->text[line.start + i] == u'\t') out.push_back(line.carets[static_cast<size_t>(i) + 1]);
            return out;
        };
        const auto near = [](const std::vector<double>& a, const std::vector<double>& b) {
            return std::ranges::equal(a, b, [](double x, double y) { return std::abs(x - y) < 0.1; });
        };
        img::TextContent t = content("a\tb\t\tc", 0, 100, 12);
        const auto print = [](const std::vector<double>& v) {
            QString out;
            for (const double x : v) out += QString::number(x) + QLatin1Char(' ');
            return out;
        };
        QVERIFY2(near(places(t), {36, 72, 108}), qPrintable(print(places(t))));
        t.box = true;
        t.boxW = 300;
        t.boxH = 100;
        t.indentLeft = 10;
        t.indentFirst = 5;
        QVERIFY2(near(places(t), {36, 72, 108}), qPrintable(print(places(t))));
        // Le demi-pouce suit la résolution du document
        s->doc().resolution = 144;
        const int layer = s->newTextLayer(t);
        QCOMPARE(s->doc().layer(layer).text->tabs.every, 72.f);
        QVERIFY(near(places(*s->doc().layer(layer).text), {72, 144, 216}));
        s->setUnsaved(false);
    }

    // Épaisseur du contour, Rayon, L et H du Recadrage : un clic droit choisit l'unité du champ, sans changer la longueur ;
    // une unité tapée devient la sienne (PhotoCraft #16812, #13336)
    void lengthFieldUnits415()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        c->session()->doc().resolution = 300;
        w.setTool(Tool::Rectangle);
        w.tools().shape.radii = {300, 300, 300, 300};
        w.tools().shape.strokeWidth = 6;
        w.setTool(Tool::EllipseShape);
        w.setTool(Tool::Rectangle);
        const auto shown = [&](const char* name) {
            QDoubleSpinBox* found = nullptr;
            for (auto* f : w.findChildren<QDoubleSpinBox*>(QLatin1String(name)))
                if (f->isVisible()) found = f;
            return found;
        };
        const auto pick = [&](QWidget* field, int unit, int before, int units = 6) {
            emit field->customContextMenuRequested(QPoint(3, 3));
            auto* menu = field->findChild<QMenu*>(QStringLiteral("lengthUnits"));
            if (!menu || menu->actions().size() != units || !menu->actions()[before]->isChecked()) return false;
            menu->actions()[unit]->trigger();
            menu->close();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            return true;
        };
        QTRY_VERIFY(shown("shapeRadius") && shown("shapeStrokeWidth"));
        QDoubleSpinBox* radius = shown("shapeRadius");
        QDoubleSpinBox* stroke = shown("shapeStrokeWidth");
        QTRY_COMPARE(radius->text(), QStringLiteral("300 px"));
        QVERIFY(pick(radius, 2, 0));
        QCOMPARE(radius->text(), QLocale().toString(2.54) + QStringLiteral(" cm"));
        QCOMPARE(w.tools().shape.radii[0], 300.0);
        QCOMPARE(w.tools().shape.radiusUnit, 2);
        QCOMPARE(w.tools().shape.strokeWidthUnit, 0);
        const auto type = [](QDoubleSpinBox* f, const QString& text) {
            f->setFocus();
            f->selectAll();
            QTest::keyClicks(f, text);
            QTest::keyClick(f, Qt::Key_Return);
        };
        type(stroke, QStringLiteral("1 cm"));
        QCOMPARE(w.tools().shape.strokeWidthUnit, 2);
        QVERIFY(std::abs(w.tools().shape.strokeWidth - 300 / 2.54) < 1e-3);
        QCOMPARE(stroke->text(), QStringLiteral("1 cm"));
        type(radius, QStringLiteral("100 px"));
        QCOMPARE(w.tools().shape.radii[0], 100.0);
        QCOMPARE(radius->text(), QStringLiteral("100 px"));
        // Le rayon va jusqu'à 150 000 px ; au-delà, la limite et une alerte
        type(radius, QStringLiteral("200000"));
        QCOMPARE(w.tools().shape.radii[0], 150000.0);
        QTRY_VERIFY(w.findChild<QMessageBox*>(QStringLiteral("emptiedFieldAlert")));
        w.findChild<QMessageBox*>(QStringLiteral("emptiedFieldAlert"))->accept();

        w.setTool(Tool::Crop);
        CropSettings& crop = w.tools().crop;
        crop.ratio = CropSettings::Size;
        crop.width = {4, 1};
        crop.height = {6, 1};
        crop.resolution = 0;
        w.setTool(Tool::Rectangle);
        w.setTool(Tool::Crop);
        auto* width = w.findChild<QLineEdit*>(QStringLiteral("cropWidth"));
        QVERIFY(width);
        QVERIFY(pick(width, 2, 1, 7)); // avec Colonnes
        QVERIFY(crop.width.unit == 2 && std::abs(crop.width.value - 10.16) < 1e-9);
        QVERIFY(crop.height == (CropLength{6, 1}));
        QCOMPARE(width->text(), QStringLiteral("10.16 cm"));
        c->session()->setUnsaved(false);
    }

    // PhotoCraft #12062 : le Texte vertical a son icône
    void verticalTypeIcon415()
    {
        const auto drawn = [](Tool tool) { return icons::get(QLatin1String(toolInfo(tool).icon)).pixmap(24, 24).toImage(); };
        const QImage vertical = drawn(Tool::VerticalType);
        QVERIFY(!vertical.isNull() && vertical != drawn(Tool::Type) && vertical != QImage(vertical.size(), vertical.format()));
    }

    // Un calque lié verrouillé, ou rangé juste sous un groupe déplacé, retient tout le déplacement et le dit
    // (PhotoCraft #18138, #18139)
    void moveRefusedByLinkedOrInner415()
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
        w.setTool(Tool::Move);
        QStringList said;
        connect(c, &CanvasWidget::message, &w, [&](const QString& text) { said << text; });
        const auto left = [&](int i) { return img::contentBounds(d.layer(i)).x; };
        const auto nudge = [&] {
            said.clear();
            c->setFocus();
            QTest::keyClick(c, Qt::Key_Right);
            if (auto* box = c->findChild<QMessageBox*>(QStringLiteral("lockedNudge"))) {
                said << box->text();
                box->accept();
                QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            }
        };
        d.layer(a).link = d.layer(b).link = 1;
        d.layer(b).locks = img::LockAll;
        s->setActiveLayer(a);
        nudge();
        QVERIFY(left(a) == 20 && left(b) == 60);
        QVERIFY(said.size() == 1 && said[0].contains(QStringLiteral("lié")));
        d.layer(b).locks = 0;
        nudge();
        QVERIFY(left(a) == 21 && left(b) == 61 && said.isEmpty());
        // Dans un groupe
        d.layer(a).link = d.layer(b).link = 0;
        s->setActiveLayer(b);
        QVERIFY(s->groupSelected(QStringLiteral("Groupe")));
        int group = -1;
        for (int i = 0; i < d.layerCount(); ++i)
            if (d.layer(i).group) group = i;
        QVERIFY(group > 0);
        const int inner = group - 1;
        d.layer(inner).locks = img::LockPosition;
        s->setActiveLayer(group);
        nudge();
        QCOMPARE(left(inner), 61);
        QVERIFY(said.size() == 1 && said[0].contains(QStringLiteral("groupe")));
        const auto at = [&](int x, int y) { return c->fromDoc({double(x), double(y)}).toPoint(); };
        w.tools().move.autoSelect = false;
        said.clear();
        QTest::mousePress(c, Qt::LeftButton, {}, at(65, 25));
        QTest::mouseMove(c, at(85, 25));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(85, 25));
        QCOMPARE(left(inner), 61);
        QVERIFY(said.size() == 1 && said[0].contains(QStringLiteral("groupe")));
        // Le seul verrou des pixels ne retient rien
        d.layer(inner).locks = img::LockPixels;
        nudge();
        QVERIFY(left(inner) == 62 && said.isEmpty());
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest415ObjetsA> registered;
#include "test_415_objetsa.moc"

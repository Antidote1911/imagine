#include "common.h"

#include "typefields.h"
#include "textrender.h"

#include <QContextMenuEvent>
#include <QRawFont>
#include <thread>

class UiTest420ObjetsA : public UiTests {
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
    // Les lignes du menu qu'ouvre un clic droit ; vide : aucun menu
    static QStringList menuAt(CanvasWidget* c, QPointF doc, Qt::KeyboardModifiers mods = {}, QStringList* greyed = nullptr)
    {
        QStringList rows;
        QTimer look;
        connect(&look, &QTimer::timeout, c, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if (!menu) return;
            for (const QAction* a : menu->actions()) {
                if (a->isSeparator()) continue;
                rows << a->text().remove(QLatin1Char('&')).section(QLatin1Char('\t'), 0, 0);
                if (greyed && !a->isEnabled()) *greyed << rows.back();
            }
            menu->close();
        });
        look.start(20);
        const QPoint p = c->fromDoc(doc).toPoint();
        QContextMenuEvent e(QContextMenuEvent::Mouse, p, c->mapToGlobal(p), mods);
        QApplication::sendEvent(c, &e);
        return rows;
    }
    static void addLayer(Session* s, const QString& name) { s->newLayer(name, 0, img::BlendMode::Normal, 100, false, {}); }
    static CanvasWidget* openIn(MainWindow& w, img::ColorMode mode)
    {
        img::Document doc(200, 150);
        doc.color.format = {mode, img::SampleType::U8};
        img::Layer& l = doc.layer(doc.addLayer("Fond"));
        l.pixels.fillRect({0, 0, 200, 150}, img::Rgba8{255, 255, 255, 255});
        l.background = true;
        CanvasWidget* c = w.addDocument(std::move(doc), {});
        if (!QTest::qWaitFor([&] { return c->width() > 100; })) return nullptr;
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        c->setFocus();
        return c;
    }
    static img::Layer render(const img::TextContent& t)
    {
        img::Layer l;
        l.text = std::make_shared<const img::TextContent>(t);
        renderTextLayer(l);
        return l;
    }

private slots:
    // Texte vertical agrandi : toujours les mêmes pixels, quoi qu'on ait dessiné entre-temps ; ses lettres ont la forme de
    // l'horizontal
    void verticalTypeDrawsTheSame420()
    {
        const auto shape = [](double scale, double angle, bool rotate) {
            img::TextContent t = content("Net g", 150, 60, 20);
            t.vertical = true;
            if (rotate) t.openType |= img::CharStyle::RotateRoman;
            const double a = angle * 3.14159265358979 / 180;
            t.m = {scale * std::cos(a), scale * std::sin(a), -scale * std::sin(a), scale * std::cos(a), 150, 60};
            return t;
        };
        for (const bool rotate : {false, true})
            for (const double scale : {1., 1.5, 3., 6.})
                for (const double angle : {0., 20.}) {
                    const img::TextContent t = shape(scale, angle, rotate);
                    const img::Layer first = render(t);
                    for (const double other : {1., 2.5, 4., 8.}) render(shape(other, angle, rotate));
                    QVERIFY2(samePixels(first, render(t)), qPrintable(QStringLiteral("%1 × %2°").arg(scale).arg(angle)));
                    img::Layer apart;
                    std::thread([&] { apart = render(t); }).join();
                    QVERIFY2(samePixels(first, apart), qPrintable(QStringLiteral("%1 × %2°, autre fil").arg(scale).arg(angle)));
                }
        // Une lettre seule, agrandie : le même contour qu'en horizontal, à sa place près
        img::TextContent flat = content("e", 50, 200, 200), column = flat;
        flat.m = column.m = {2, 0, 0, 2, 50, 200};
        column.vertical = true;
        const auto path = [](const img::TextContent& t) {
            std::array<double, 4> b{1e300, 1e300, -1e300, -1e300};
            for (const img::Subpath& sp : textOutline(t).subpaths) {
                const auto s = img::subpathBounds(sp);
                b = {std::min(b[0], s[0]), std::min(b[1], s[1]), std::max(b[2], s[2]), std::max(b[3], s[3])};
            }
            return b;
        };
        const auto a = path(flat), b = path(column);
        QVERIFY2(std::abs((a[2] - a[0]) - (b[2] - b[0])) < 0.05 && std::abs((a[3] - a[1]) - (b[3] - b[1])) < 0.05,
                 qPrintable(QStringLiteral("%1 × %2, %3 × %4").arg(a[2] - a[0]).arg(a[3] - a[1]).arg(b[2] - b[0]).arg(b[3] - b[1])));
        QVERIFY(a[2] - a[0] > 50);
    }

    // Une colonne finie par une espace et un liant invisible garde l'ancre du texte (PhotoCraft #12326)
    void verticalJoinersHang420()
    {
        for (const auto align : {img::TextContent::Align::Right, img::TextContent::Align::Center}) {
            const auto of = [&](const char* text) {
                img::TextContent t = content(text, 100, 200, 30);
                t.vertical = true;
                t.align = align;
                return render(t);
            };
            const img::Layer plain = of("AB");
            for (const char* text : {"AB ", "AB \u200D", "AB \u2060", "AB  \u2060"}) QVERIFY2(samePixels(plain, of(text)), text);
        }
    }

    // L'espacement des mots vaut pour chaque espace, même de suite ; sans espacement, rien ne change
    void wordSpacingEachSpace420()
    {
        const auto width = [](const char* text, float word) {
            img::TextContent t = content(text, 20, 100, 40);
            t.spacing.word.ideal = word;
            t.spacing.word.most = std::max(t.spacing.word.most, word);
            return img::contentBounds(render(t)).right();
        };
        const double one = width("a b", 2) - width("a b", 1), three = width("a   b", 2) - width("a   b", 1);
        QVERIFY2(one > 5 && std::abs(three - 3 * one) <= 2, qPrintable(QStringLiteral("%1, %2").arg(one).arg(three)));
    }

    // Un clic du Rectangle ou de l'Ellipse dans la forme active qu'il a tracée n'ouvre pas la boîte de taille ; les coins
    // arrondis et ceux du cadre de l'ellipse l'ouvrent (PhotoCraft #13340, #13231)
    void clickInActiveShape420()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        QStringList opened;
        const auto click = [&](QPointF at) {
            opened.clear();
            QTimer::singleShot(0, &w, [&] {
                if (QWidget* d = QApplication::activeModalWidget()) {
                    opened << d->windowTitle();
                    static_cast<QDialog*>(d)->reject();
                }
            });
            const int step = s->history().index();
            drag(c, at, at);
            QTest::qWait(1);
            return s->history().index() == step && opened.size() == 1;
        };
        for (const Tool tool : {Tool::Rectangle, Tool::EllipseShape}) {
            w.setTool(tool);
            w.tools().shape.mode = ToolState::ShapeMode::Shape;
            w.tools().shape.radii = {50, 50, 50, 50};
            const double x = tool == Tool::Rectangle ? 40 : 220;
            c->commitShape(ToolState::shapePath(tool, w.tools().shape, x, 40, 120, 100), ToolState::shapeLive(tool, w.tools().shape, x, 40, 120, 100));
            QVERIFY(!click({x + 60, 90}));
            QVERIFY(opened.isEmpty());
            QVERIFY(click({x + 13, 53})); // hors de l'arrondi, loin de la poignée
            QVERIFY(click({x + 60, 200}));
            w.tools().shape.mode = ToolState::ShapeMode::Pixels;
            QVERIFY(click({x + 60, 90}));
            w.tools().shape.mode = ToolState::ShapeMode::Shape;
        }
        w.setTool(Tool::Rectangle); // l'ellipse est active : la boîte s'ouvre
        QVERIFY(click({280, 90}));
        s->setUnsaved(false);
    }

    // Clic droit : rien pendant un contour du Lasso magnétique (PhotoCraft #11689), ni avec Alt seul sur une sélection (#19567), ni
    // de l'outil Retirer (#12551)
    void silentRightClicks420()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.setTool(Tool::MagneticLasso);
        QVERIFY(!menuAt(c, {100, 100}).isEmpty());
        drag(c, {50, 50}, {50, 50});
        mouse(c, QEvent::MouseMove, {120, 60});
        QVERIFY(c->magneticDrawing());
        QVERIFY(menuAt(c, {100, 100}).isEmpty());
        QVERIFY(menuAt(c, {-20, 100}).isEmpty());
        QVERIFY(c->magneticDrawing());
        QTest::keyClick(c, Qt::Key_Escape);
        QVERIFY(!c->magneticDrawing());

        for (const Tool tool : {Tool::RectMarquee, Tool::EllipseMarquee, Tool::SingleRowMarquee, Tool::SingleColumnMarquee, Tool::Lasso, Tool::PolygonLasso, Tool::MagneticLasso}) {
            w.setTool(tool);
            s->deselect();
            QVERIFY(!menuAt(c, {100, 100}, Qt::AltModifier).isEmpty());
            select(s, {60, 60, 100, 80});
            QVERIFY(menuAt(c, {100, 100}, Qt::AltModifier).isEmpty());
            QVERIFY(menuAt(c, {300, 250}, Qt::AltModifier).isEmpty());
            QVERIFY(!menuAt(c, {-20, 100}, Qt::AltModifier).isEmpty()); // la table de montage garde le sien
            QVERIFY(menuAt(c, {100, 100}).contains(QStringLiteral("Désélectionner")));
        }
        w.setTool(Tool::Remove);
        QVERIFY(menuAt(c, {100, 100}).isEmpty());
        s->setUnsaved(false);
    }

    // Plusieurs calques choisis : le menu du calque parle au pluriel, et le Comptage grise ce qui ne porte que sur un calque
    // (PhotoCraft #12358)
    void severalLayersMenu420()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        addLayer(s, QStringLiteral("Un"));
        addLayer(s, QStringLiteral("Deux"));
        w.setTool(Tool::Count);
        QStringList greyed;
        QStringList rows = menuAt(c, {100, 100}, {}, &greyed);
        QVERIFY(rows.contains(QStringLiteral("Supprimer le calque")) && rows.contains(QStringLiteral("Pixelliser le calque")));
        const auto lone = [&] {
            int n = 0;
            for (const QString& row : greyed) n += row.startsWith(QStringLiteral("Options de fusion")) || row.startsWith(QStringLiteral("Plage de couleurs"));
            return n;
        };
        QCOMPARE(lone(), 0);
        s->doc().setLayerSelected(1, true);
        s->doc().setLayerSelected(2, true);
        greyed.clear();
        rows = menuAt(c, {100, 100}, {}, &greyed);
        for (const char* row : {"Dupliquer les calques…", "Supprimer les calques", "Pixelliser les calques"}) QVERIFY2(rows.contains(QString::fromUtf8(row)), row);
        QCOMPARE(lone(), 2);
        s->setUnsaved(false);
    }

    // Hors du RVB, le Lasso magnétique suit la fusion quand le calque actif n'a pas de pixels à lui (PhotoCraft #11686)
    void magneticLassoSource420()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = openIn(w, img::ColorMode::Grayscale);
        QVERIFY(c);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({50, 30, 80, 80}, img::Rgba8{0, 0, 0, 255});
        s->newGroup(QStringLiteral("Vide"));
        QVERIFY(s->doc().activeLayer()->group);
        w.setTool(Tool::MagneticLasso);
        w.tools().magnetic.width = 10;
        drag(c, {46, 70}, {46, 70});
        QVERIFY(c->magneticDrawing());
        QVERIFY2(std::abs(c->magneticOutline().front().x() - 50) <= 1.5, qPrintable(QString::number(c->magneticOutline().front().x())));
        QTest::keyClick(c, Qt::Key_Escape);
        s->setUnsaved(false);
    }

    // Le point de référence caché, une boîte plus petite que deux poignées se déplace par son centre (PhotoCraft #11247)
    void smallTransformBox420()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        addLayer(s, QStringLiteral("Petit"));
        s->doc().activeLayer()->pixels.fillRect({100, 100, 10, 10}, img::Rgba8{255, 0, 0, 255});
        s->commitText(QStringLiteral("Petit"));
        w.tools().showReferencePoint = false;
        QVERIFY(c->beginTransform(CanvasWidget::TransformMode::Free));
        drag(c, {105, 105}, {125, 111});
        const TransformState& t = w.tools().transform;
        const QPointF a = t.map(t.box.topLeft()), b = t.map(t.box.bottomRight());
        QVERIFY2(QLineF(a, {120, 106}).length() < 0.01 && QLineF(b, {130, 116}).length() < 0.01,
                 qPrintable(QStringLiteral("%1, %2 ; %3, %4").arg(a.x()).arg(a.y()).arg(b.x()).arg(b.y())));
        drag(c, {130, 116}, {150, 136}); // son coin la redimensionne toujours
        QVERIFY(t.map(t.box.bottomRight()).x() > 140);
        c->cancelTransform();
        w.tools().showReferencePoint = true;
        s->setUnsaved(false);
    }

    // Le cadre fini du Recadrage de perspective retient la touche d'Annuler et les lettres d'outil ; le menu Édition, et des coins
    // encore posés un à un, non (PhotoCraft #11807)
    void perspectiveCropKeys420()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        addLayer(s, QStringLiteral("Un"));
        w.setTool(Tool::PerspectiveCrop);
        const std::array<QPointF, 4> corners{QPointF(50, 50), QPointF(150, 50), QPointF(150, 110), QPointF(50, 110)};
        for (const QPointF p : corners) drag(c, p, p);
        QVERIFY(c->perspectiveQuad());
        const int step = s->history().index();
        bool asked = false;
        QTimer look;
        connect(&look, &QTimer::timeout, &w, [&] {
            if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget())) asked = true, d->reject();
        });
        look.start(20);
        w.activateWindow();
        c->setFocus();
        QTRY_VERIFY(c->hasFocus());
        QTest::keyClick(c, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(s->history().index(), step);
        QTest::keyClick(c, Qt::Key_B);
        QTest::keyClick(c, Qt::Key_C, Qt::ShiftModifier);
        QVERIFY(c->perspectiveQuad() && !asked);
        QCOMPARE(w.tools().tool, Tool::PerspectiveCrop);
        w.command(QStringLiteral("edit.undo"))->trigger();
        QCOMPARE(s->history().index(), step - 1);
        c->cancelCrop();
        QTest::keyClick(c, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(s->history().index(), step);
        QTest::keyClick(c, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(s->history().index(), step - 1);
        QTest::keyClick(c, Qt::Key_B);
        QCOMPARE(w.tools().tool, Tool::Brush);
        s->setUnsaved(false);
    }

    // L'outil Image ne trace pas de cadre en Bitmap ni en Couleurs indexées (PhotoCraft #13886)
    void frameToolModes420()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        for (const auto mode : {img::ColorMode::Bitmap, img::ColorMode::Indexed, img::ColorMode::Grayscale}) {
            CanvasWidget* c = openIn(w, mode);
            QVERIFY(c);
            w.setTool(Tool::Frame);
            const int layers = c->session()->doc().layerCount(), step = c->session()->history().index();
            drag(c, {40, 40}, {120, 100});
            const bool made = c->session()->doc().layerCount() > layers;
            QCOMPARE(made, mode == img::ColorMode::Grayscale);
            QCOMPARE(c->session()->history().index() > step, made);
            c->session()->setUnsaved(false);
        }
    }

    // Les noms d'étape de Conversion de point (PhotoCraft #12736) et de la déformation d'un objet dynamique (#12492)
    void stepNames420()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        s->newPath(QStringLiteral("Tracé 1"));
        img::Subpath line;
        line.knots = {img::Knot::corner(40, 40), img::Knot::corner(100, 100), img::Knot::corner(180, 40)};
        s->pathAt(0)->subpaths = {line};
        s->pathEdited(QStringLiteral("Tracé"));
        w.setTool(Tool::ConvertPoint);
        drag(c, {100, 100}, {140, 100});
        QCOMPARE(label(s), QStringLiteral("Modifier le point d'ancrage"));
        QCOMPARE(s->paths()[0].path.subpaths[0].knots[1].out.x, 140.);
        drag(c, {140, 100}, {150, 130});
        QCOMPARE(label(s), QStringLiteral("Faire glisser l'angle"));
        w.setTool(Tool::Pen); // Alt : le nom du geste
        drag(c, {100, 100}, {100, 100}, Qt::AltModifier);
        QCOMPARE(label(s), QStringLiteral("Convertir le point d'ancrage"));

        s->setUnsaved(false);
        c = w.newDocument(400, 300, true); // sans tracé, que Déformation prendrait
        QVERIFY(QTest::qWaitFor([&] { return c->width() > 100; }));
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        c->setFocus();
        s = c->session();
        w.setTool(Tool::Move);
        addLayer(s, QStringLiteral("Carré"));
        s->doc().activeLayer()->pixels.fillRect({200, 100, 90, 90}, img::Rgba8{255, 0, 0, 255});
        s->commitText(QStringLiteral("Carré"));
        const auto warp = [&](QPointF from, QPointF to) {
            w.command(QStringLiteral("edit.transform.warp"))->trigger();
            if (!c->isTransforming()) return QString();
            drag(c, from, to);
            c->commitTransform();
            return label(s);
        };
        QCOMPARE(warp({290, 100}, {310, 90}), QStringLiteral("Déformation"));
        s->undo();
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        QVERIFY(s->doc().activeLayer()->smart);
        const int step = s->history().index();
        QCOMPARE(warp({290, 100}, {310, 90}), QStringLiteral("Transformation manuelle"));
        QCOMPARE(warp({310, 90}, {320, 80}), QStringLiteral("Transformation manuelle"));
        QCOMPARE(s->history().index(), step + 2);
        s->setUnsaved(false);
    }

    // Deux quarts de tour de suite dans la boîte se lisent L et H à −100 %, 0° ; le troisième, l'autre quart (PhotoCraft #19623)
    void pairedQuarterTurns420()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        addLayer(s, QStringLiteral("Bloc"));
        s->doc().activeLayer()->pixels.fillRect({100, 100, 200, 100}, img::Rgba8{255, 0, 0, 255});
        s->commitText(QStringLiteral("Bloc"));
        const TransformState& t = w.tools().transform;
        const auto reads = [&](double sx, double sy, double angle) { return std::abs(t.scaleX - sx) < 1e-9 && std::abs(t.scaleY - sy) < 1e-9 && std::abs(t.angle - angle) < 1e-9; };
        for (const int way : {1, -1}) {
            QAction* turn = w.command(way > 0 ? QStringLiteral("edit.transform.rotate90Cw") : QStringLiteral("edit.transform.rotate90Ccw"));
            w.command(QStringLiteral("edit.freeTransform"))->trigger();
            QVERIFY(c->isTransforming());
            const QPointF opposite = t.map(t.box.bottomRight());
            turn->trigger();
            QVERIFY(reads(1, 1, way * 90));
            turn->trigger();
            QVERIFY(reads(-1, -1, 0));
            QVERIFY(QLineF(t.map(t.box.topLeft()), opposite).length() < 1e-6);
            turn->trigger();
            QVERIFY(reads(1, 1, way * -90));
            turn->trigger();
            QVERIFY(reads(1, 1, 0));
            w.command(QStringLiteral("edit.transform.rotate180"))->trigger(); // le demi-tour garde son angle
            QVERIFY(reads(1, 1, 180));
            c->cancelTransform();
        }
        s->setUnsaved(false);
    }

    // Échap pendant le tracé d'un cadre le fait tel quel (PhotoCraft #13866)
    void frameEscape420()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.setTool(Tool::Frame);
        const int layers = s->doc().layerCount();
        for (const bool far : {false, true}) {
            mouse(c, QEvent::MouseButtonPress, {50, 50});
            mouse(c, QEvent::MouseMove, {51, 51});
            if (far) mouse(c, QEvent::MouseMove, {150, 120});
            QTest::keyClick(c, Qt::Key_Escape);
            QCOMPARE(s->doc().layerCount() > layers, far); // sur place, rien
            mouse(c, QEvent::MouseMove, {200, 200});
            mouse(c, QEvent::MouseButtonRelease, {200, 200});
        }
        const auto b = s->doc().activeLayer()->vmask->path.controlBounds();
        QVERIFY(b && std::abs((*b)[2] - 150) <= 1 && std::abs((*b)[3] - 120) <= 1);
        QCOMPARE(s->doc().layerCount(), layers + 1);
        s->setUnsaved(false);
    }

    // Un document Bitmap ne se tourne pas : Rotation › Paramétrée et Redresser grisés, un glisser hors du cadre le déplace, un recadrage
    // incliné joué par une action est refusé (PhotoCraft #14509, #17678)
    void bitmapCropStaysUpright420()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        for (const auto mode : {img::ColorMode::Bitmap, img::ColorMode::Grayscale}) {
            const bool turns = mode != img::ColorMode::Bitmap;
            CanvasWidget* c = openIn(w, mode);
            QVERIFY(c);
            Session* s = c->session();
            w.setTool(Tool::Crop);
            QTRY_COMPARE(w.command(QStringLiteral("image.rotation.arbitrary"))->isEnabled(), turns);
            QCOMPARE(w.findChild<QToolButton*>(QStringLiteral("cropStraighten"))->isEnabled(), turns);
            w.tools().crop.classic = true;
            drag(c, {20, 30}, {80, 90}); // loin du centre et des bords, qui aimantent
            const img::CropFrame drawn = c->cropFrame();
            QCOMPARE(drawn.angle, 0.);
            drag(c, {110, 70}, {115, 100});
            QCOMPARE(c->cropFrame().angle != 0, turns);
            if (!turns) QVERIFY(std::abs(c->cropFrame().x0 - drawn.x0 - 5) < 0.01 && std::abs(c->cropFrame().y0 - drawn.y0 - 30) < 0.01);
            const img::CropFrame before = c->cropFrame();
            drag(c, {80, 80}, {120, 90}, Qt::ControlModifier); // la ligne de redressement
            QCOMPARE(c->cropFrame().angle != before.angle, turns);
            c->cancelCrop();
            w.tools().crop.classic = false;
            int refusals = 0;
            connect(s, &Session::refused, c, [&] { ++refusals; });
            const int step = s->history().index();
            s->cropFrame({20, 20, 120, 100, 10}, {});
            QCOMPARE(refusals, turns ? 0 : 1);
            QCOMPARE(s->history().index() > step, turns);
            s->cropFrame({0, 0, 50, 40, 0}, {});
            QCOMPARE(s->docRect().size(), QSize(50, 40));
            s->setUnsaved(false);
        }
    }
};

static const UiTestsIn<UiTest420ObjetsA> registered;
#include "test_420_objetsa.moc"

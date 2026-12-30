#include "common.h"

#include "actionspanel.h"
#include "characterpanel.h"
#include "core/fileformat.h"
#include "core/psd/atn.h"
#include "core/psd/psd.h"
#include "core/textstyles.h"
#include "textrender.h"
#include "textstylespanel.h"

#include <QFontDatabase>
#include <QRawFont>
#include <QStandardItemModel>

class UiTest483ObjetsA : public UiTests {
    Q_OBJECT
    using Values = std::array<double, 7>;

    static CanvasWidget* open(MainWindow& w, int width = 600, int height = 400)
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
    static void drag(CanvasWidget* c, QPointF a, QPointF b)
    {
        const auto mouse = [c](QEvent::Type type, QPointF doc) {
            const QPointF p = c->fromDoc(doc);
            QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(c, &e);
        };
        mouse(QEvent::MouseButtonPress, a);
        mouse(QEvent::MouseMove, (a + b) / 2);
        mouse(QEvent::MouseMove, b);
        mouse(QEvent::MouseButtonRelease, b);
    }
    static img::TextContent content(const std::string& text, float size, std::array<double, 6> m = {1, 0, 0, 1, 60, 180})
    {
        img::TextContent t;
        t.text = text;
        t.size = size;
        t.m = m;
        return t;
    }
    static int addText(Session* s, const img::TextContent& t)
    {
        const int i = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        return i;
    }
    static bool near(const Values& a, const Values& b, double tol = 1e-6)
    {
        return std::ranges::equal(a, b, [tol](double x, double y) { return std::abs(x - y) <= tol; });
    }
    static Values valuesOf(const img::Warp& w)
    {
        Values v{};
        if (w.values.size() == 7) std::ranges::copy(w.values, v.begin());
        return v;
    }
    // Le cylindre posé sur la boîte, sa face avant plus basse de depth demi-axes
    static Values over(const QRectF& b, double depth) { return {b.left(), b.bottom(), b.right(), b.top(), depth, depth, 0.9}; }
    static img::TextContent bent(img::TextContent t, const std::function<Values(const TypeWarpBox&)>& values)
    {
        const auto box = typeWarpBox(t);
        t.warpStyle = img::TextContent::kCylinder;
        t.cylinder = values(*box);
        return t;
    }
    static img::Rect inkOf(const img::TextContent& t)
    {
        img::Layer l;
        l.text = std::make_shared<const img::TextContent>(t);
        renderTextLayer(l);
        return img::contentBounds(l);
    }
    static bool inDialog(const QString& name, const std::function<void(QDialog*)>& act, const std::function<void()>& run)
    {
        bool seen = false;
        QTimer::singleShot(0, qApp, [&] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!d || d->objectName() != name) return;
            seen = true;
            act(d);
            if (d->isVisible()) d->reject();
        });
        run();
        return seen;
    }
    // Une police qui a ces caractères, sans image
    static QString familyWith(const QString& chars)
    {
        for (const QString& family : QFontDatabase::families()) {
            if (!QFontDatabase::isSmoothlyScalable(family)) continue;
            img::TextContent t;
            t.family = family.toStdString();
            const QRawFont raw = QRawFont::fromFont(textFont(t, t.antialias, false));
            if (raw.isValid() && raw.familyName() == family && std::ranges::all_of(chars, [&](QChar c) { return raw.supportsCharacter(c) && !raw.pathForGlyph(raw.glyphIndexesForString(c).value(0)).isEmpty(); })) return family;
        }
        return {};
    }
    // L'encre de chaque caractère, le long de la ligne
    static std::vector<QRectF> letters(const img::TextContent& t)
    {
        std::vector<QRectF> out;
        for (const TextGlyph& g : textGlyphs(*layoutText(t)))
            if (!g.path.isEmpty()) out.push_back(g.path.boundingRect());
        return out;
    }
    static double widthOf(const img::TextContent& t)
    {
        const auto info = layoutText(t);
        const auto& c = info->lines.front().carets;
        return std::abs(c.back() - c.front());
    }
    static img::TextContent sans(const std::string& text, float tsume, float size = 100)
    {
        img::TextContent t;
        t.family = "Noto Sans";
        t.text = text;
        t.size = size;
        t.tsume = tsume;
        return t;
    }

private slots:
    // Transformation › Déformation, Cylindre : le texte reste modifiable, ses valeurs se lisent en pixels du document, et la même
    // validée deux fois n'ajoute pas d'étape (PhotoCraft #28577)
    void typeCylinder483()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const int layer = addText(s, content("WARP TEXT", 72));
        const auto text = [&]() -> const img::TextContent& { return *s->doc().layer(layer).text; };
        const auto frame = typeWarpBox(text());
        QVERIFY(frame);
        const img::Rect flat = img::contentBounds(s->doc().layer(layer));
        const int states = s->history().count();
        QAction* warp = w.command(QStringLiteral("edit.transform.warp"));
        warp->trigger();
        const TransformState& t = w.tools().transform;
        auto* style = w.findChild<QComboBox*>(QStringLiteral("warpStyle"));
        QTRY_VERIFY(style && style->isVisible());
        const int row = style->findData(int(img::WarpStyle::Cylinder));
        QVERIFY(!static_cast<QListView*>(style->view())->isRowHidden(row));
        QVERIFY(qobject_cast<QStandardItemModel*>(style->model())->item(row)->isEnabled());
        style->setCurrentIndex(row);
        QVERIFY(t.typeWarp && t.warp->style == img::WarpStyle::Cylinder);
        QCOMPARE(t.warp->values, img::CylinderValues::forBox({double(frame->doc.left()), double(frame->doc.top()), double(frame->doc.left() + frame->doc.width()), double(frame->doc.top() + frame->doc.height())}).values());
        // Ses poignées se saisissent : le bas s'arrondit davantage ; les flèches portent le cylindre et le texte
        const auto start = img::CylinderValues::fromValues(t.warp->values);
        const auto bottom = start.handlePoints()[3];
        drag(c, {bottom[0], bottom[1]}, {bottom[0], bottom[1] + 40});
        QVERIFY(img::CylinderValues::fromValues(t.warp->values).bottomDepth > start.bottomDepth + 0.1);
        c->setFocus();
        QTest::keyClick(c, Qt::Key_Right, Qt::ShiftModifier);
        const Values want = valuesOf(*t.warp);
        QTest::keyClick(c, Qt::Key_Return);
        QVERIFY(!c->isTransforming());
        QCOMPARE(s->history().count(), states + 1);
        QVERIFY(text().cylindrical() && text().cylinder);
        QCOMPARE(text().text, std::string("WARP TEXT"));
        QVERIFY(std::abs(text().m[4] - 70) < 1e-9);
        const img::Rect ink = img::contentBounds(s->doc().layer(layer));
        QVERIFY(ink.bottom() > flat.bottom() + 20);
        QVERIFY(ink.x >= frame->doc.left() + 9 && ink.right() <= frame->doc.left() + frame->doc.width() + 12);
        // Rouverte, elle montre ce qui a été validé ; Entrée ne change rien, même avec une inflexion qui ne sert pas
        img::TextContent psd = text();
        psd.warpBend = 0;
        s->doc().layer(layer).text = std::make_shared<const img::TextContent>(psd);
        warp->trigger();
        QVERIFY(t.typeWarp && t.warp->style == img::WarpStyle::Cylinder);
        QVERIFY(near(valuesOf(*t.warp), want));
        QTest::keyClick(c, Qt::Key_Return);
        QCOMPARE(s->history().count(), states + 1);
        // Un autre style le remplace, à 50 % ; Réinitialiser l'enlève
        warp->trigger();
        style->setCurrentIndex(style->findData(int(img::WarpStyle::Arch)));
        QCOMPARE(t.warp->bend, 50.);
        QTest::keyClick(c, Qt::Key_Return);
        QCOMPARE(int(text().warpStyle), int(img::WarpStyle::Arch));
        QVERIFY(!text().cylinder);
        s->undo();
        warp->trigger();
        c->resetWarp();
        c->setFocus();
        QTest::keyClick(c, Qt::Key_Return);
        QVERIFY(!text().warped() && !text().cylinder);
        s->setUnsaved(false);
    }

    // Un calque étiré ou retourné : ce que montre Déformation est ce qui a été validé, et le texte se courbe du bon côté
    void typeCylinderMatrix483()
    {
        for (const std::array<double, 6>& m : {std::array<double, 6>{1, 0, 0, 2, 60, 250}, {-1, 0, 0, 1, 560, 180}, {1, 0, 0, -1, 60, 120}}) {
            const img::TextContent t = content("WARP TEXT", 60, m);
            const auto frame = typeWarpBox(t);
            QVERIFY(frame);
            const QRectF b = frame->doc;
            // Décentré et à deux profondeurs : un côté ou un bord échangé se verrait
            const Values values{b.left(), b.bottom(), b.right() - 60, b.top(), 0.6, 0.4, 0.9};
            QVERIFY(near(frame->toDocument(frame->toText(values)), values));
            const img::TextContent r = bent(t, [&](const TypeWarpBox& box) { return box.toText(values); });
            const img::Rect ink = inkOf(r);
            QVERIFY2(ink.right() <= b.right() - 58, qPrintable(QString::number(ink.right() - b.right())));
            QVERIFY(ink.bottom() > b.bottom());
        }
    }

    // Trop loin ou trop grand : rien n'est enregistré, et la boîte reste ouverte
    void typeCylinderTooLarge483()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const int layer = addText(s, content("WARP TEXT", 72));
        const int states = s->history().count();
        QStringList said;
        connect(c, &CanvasWidget::message, &w, [&](const QString& m) { said << m; });
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        for (const double far : {1e12, 1e5}) {
            w.tools().transform.warp->setCylinder({0, far, far, 0, 0.5, 0.5, 0.9}, w.tools().transform.warp->bounds);
            said.clear();
            QTest::keyClick(c, Qt::Key_Return);
            QVERIFY(c->isTransforming());
            QCOMPARE(said.size(), 1);
            QVERIFY(said[0].contains(far > 1e6 ? QStringLiteral("trop loin") : QStringLiteral("trop grand")));
        }
        c->cancelTransform();
        QVERIFY(!s->doc().layer(layer).text->warped());
        QCOMPARE(s->history().count(), states);
        s->setUnsaved(false);
    }

    // Un cylindre d'un PSD abîmé ne s'ouvre pas : la validation le perdrait. Sur un tracé, Cylindre est grisé
    void typeCylinderDamaged483()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        img::TextContent t = content("Essai", 60);
        t.warpStyle = img::TextContent::kCylinder;
        const int layer = addText(s, t);
        QStringList said;
        connect(c, &CanvasWidget::message, &w, [&](const QString& m) { said << m; });
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        QVERIFY(!c->isTransforming());
        QVERIFY(said.size() == 1 && said[0].contains(QStringLiteral("cylindre")));
        QVERIFY(s->doc().layer(layer).text->cylindrical());
        img::TextContent onPath = content("Essai", 40, {1, 0, 0, 1, 0, 0});
        img::Path path;
        path.subpaths.push_back({});
        path.subpaths[0].knots.resize(2);
        path.subpaths[0].knots[0] = img::Knot::corner(100, 200);
        path.subpaths[0].knots[1] = img::Knot::corner(400, 200);
        onPath.shape = img::TextShape{.path = path};
        addText(s, onPath);
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        QVERIFY(c->isTransforming() && w.tools().transform.typeWarp);
        auto* style = w.findChild<QComboBox*>(QStringLiteral("warpStyle"));
        QTRY_VERIFY(style && style->isVisible());
        QVERIFY(!qobject_cast<QStandardItemModel*>(style->model())->item(style->findData(int(img::WarpStyle::Cylinder)))->isEnabled());
        c->cancelTransform();
        s->setUnsaved(false);
    }

    // Déformer le texte garde le cylindre d'un calque, sans pouvoir en faire un ; ce qu'il n'utilise pas est grisé
    void warpTextKeepsCylinder483()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const img::TextContent t = bent(content("WARP TEXT", 60), [](const TypeWarpBox& b) { return over(b.text, 0.5); });
        const int layer = addText(s, t);
        const int states = s->history().count();
        QStringList seen;
        const auto dialog = [&](const std::function<void(QComboBox*)>& act) {
            return inDialog(QStringLiteral("warpTextDialog"), [&](QDialog* d) {
                auto* style = d->findChild<QComboBox*>(QStringLiteral("warpTextStyle"));
                seen << QStringLiteral("%1 %2 %3").arg(style->currentData().toInt()).arg(style->findData(17) == style->count() - 1).arg(d->findChild<QSpinBox*>(QStringLiteral("warpTextBend"))->isEnabled());
                act(style);
                d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            }, [&] { w.command(QStringLiteral("type.warpText"))->trigger(); });
        };
        QVERIFY(dialog([](QComboBox*) {}));
        QCOMPARE(s->history().count(), states);
        QVERIFY(*s->doc().layer(layer).text == t);
        QVERIFY(dialog([](QComboBox* style) { style->setCurrentIndex(style->findData(2)); }));
        QCOMPARE(int(s->doc().layer(layer).text->warpStyle), 2);
        QVERIFY(!s->doc().layer(layer).text->cylinder);
        QVERIFY(dialog([](QComboBox*) {}));
        QCOMPARE(seen, (QStringList{QStringLiteral("17 1 0"), QStringLiteral("17 1 0"), QStringLiteral("2 0 1")}));
        s->setUnsaved(false);
    }

    // Ce que le cylindre reçoit au-dessus et au-dessous de sa boîte continue tout droit, et reste entre ses silhouettes ; un texte de
    // point devenu paragraphe garde le sien à sa place
    void cylinderPastBox483()
    {
        const img::TextContent t = bent(content("WARP", 60), [](const TypeWarpBox& b) { return over(b.text, 0.5); });
        const auto info = layoutText(t);
        const auto w = textWarp(t, *info);
        QVERIFY(w && w->style == img::WarpStyle::Cylinder);
        const auto [x0, y0, x1, y1] = w->bounds;
        const double x = x0 + (x1 - x0) * 0.3, h = y1 - y0;
        const QPointF a = bentPoint(*w, {x, y0}), b = bentPoint(*w, {x, y1}), above = bentPoint(*w, {x, y0 - h / 2});
        QVERIFY(QLineF(above, a - (b - a) / 2).length() < 1e-6);
        QVERIFY(std::abs(bentPoint(*w, {x0 - 50, y0}).x() - x0) < 1e-6);
        // Le cadre courbé change avec le texte, pas la place du cylindre
        const img::TextContent para = toParagraphText(t), back = toPointText(para);
        const Values place = typeWarpBox(t)->toDocument(*t.cylinder);
        QVERIFY(near(typeWarpBox(para)->toDocument(*para.cylinder), place, 1.5));
        QVERIFY(near(typeWarpBox(back)->toDocument(*back.cylinder), place, 1.5));
        const img::Rect before = inkOf(t), after = inkOf(back);
        QVERIFY(std::abs(after.x - before.x) <= 1 && std::abs(after.y - before.y) <= 1 && std::abs(after.right() - before.right()) <= 1 && std::abs(after.bottom() - before.bottom()) <= 1);
    }

    // Une action rejoue le cylindre d'un texte ; .imagine et PSD le gardent, avec le Tsume (PhotoCraft #28577, #32330)
    void cylinderFilesAndAction483()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        img::TextContent t = content("WARP TEXT", 60);
        img::CharStyle tight = t.firstStyle();
        tight.tsume = 0.6f;
        t.setCharRuns({{0, t.firstStyle()}, {5, tight}});
        const int layer = addText(s, t);
        const int start = s->history().index();
        auto* panel = w.findChild<ActionsPanel*>();
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Texte"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        auto* style = w.findChild<QComboBox*>(QStringLiteral("warpStyle"));
        style->setCurrentIndex(style->findData(int(img::WarpStyle::Cylinder)));
        c->setFocus();
        QTest::keyClick(c, Qt::Key_Return);
        panel->stop();
        const img::TextContent want = *s->doc().layer(layer).text;
        QVERIFY(want.cylinder);
        img::atn::Report out, in;
        auto back = img::atn::read(img::atn::write(panel->sets(), out), in);
        QVERIFY(back.size() == 1 && !back[0].actions[0].steps.empty());
        s->jumpTo(start);
        QVERIFY(!s->doc().layer(layer).text->warped());
        panel->setSets(back);
        QVERIFY(panel->playAction(0, 0));
        QVERIFY(s->doc().layer(layer).text->cylinder && near(*s->doc().layer(layer).text->cylinder, *want.cylinder));

        const auto kept = img::decodeText(img::encodeText(want).data(), img::encodeText(want).size());
        QVERIFY(kept && *kept == want);
        std::string error;
        const std::vector<uint8_t> psd = img::writePsd(s->doc(), error);
        QVERIFY2(!psd.empty(), error.c_str());
        img::Document read(1, 1);
        QVERIFY2(img::readPsd(psd, read, error), error.c_str());
        const auto found = std::ranges::find_if(read.layers(), [](const img::Layer& l) { return bool(l.text); });
        QVERIFY(found != read.layers().end());
        QVERIFY(found->text->cylinder && near(*found->text->cylinder, *want.cylinder, 1e-3));
        QCOMPARE(found->text->charRuns().size(), size_t(2));
        QCOMPARE(found->text->charRuns()[0].style.tsume, 0.f);
        QVERIFY(std::abs(found->text->charRuns()[1].style.tsume - 0.6f) < 1e-6f);
        s->setUnsaved(false);
    }

    // Un texte verrouillé le dit avant ce qui manque à son cylindre (PhotoCraft #28577)
    void typeCylinderLocked483()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        img::TextContent t = content("Essai", 60);
        t.warpStyle = img::TextContent::kCylinder;
        const int layer = addText(s, t);
        s->setLayerLocks(layer, img::LockAll);
        QStringList said;
        const auto hear = [&](const QString& m) { said << m; };
        connect(c, &CanvasWidget::message, &w, hear);
        connect(s, &Session::refused, &w, hear);
        c->beginTransform(CanvasWidget::TransformMode::Warp);
        QVERIFY(!c->isTransforming());
        QVERIFY(std::ranges::none_of(said, [](const QString& m) { return m.contains(QStringLiteral("cylindre")); }));
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest483ObjetsA> registered;
#include "test_483_objetsa.moc"

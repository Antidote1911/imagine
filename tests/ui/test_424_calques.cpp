#include "common.h"

#include "../../src/core/frame.h"
#include "../../src/core/perspective.h"
#include "../../src/core/psd/psd.h"
#include "../../src/core/psd/psddata.h"
#include "../../src/core/psd/psdfile.h"
#include "../../src/core/smartobject.h"
#include "../../src/core/textlayer.h"
#include "../../src/core/warp.h"

// Échap pendant un glisser sur les yeux, marques des compositions, menu des vignettes, cadres d'un PSD : lot 424
class UiTest424Calques : public UiTests {
    Q_OBJECT

    static void mouse(QListWidget* list, QEvent::Type type, QPoint at, bool held = false)
    {
        const bool move = type == QEvent::MouseMove, up = type == QEvent::MouseButtonRelease;
        QMouseEvent e(type, QPointF(at), QPointF(list->viewport()->mapToGlobal(at)), move ? Qt::NoButton : Qt::LeftButton,
                      up || (move && !held) ? Qt::NoButton : Qt::LeftButton, {});
        QApplication::sendEvent(list->viewport(), &e);
    }
    static void show(MainWindow& w)
    {
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
    }
    static std::optional<img::Document> reopened(const img::Document& d, std::vector<uint8_t>* file = nullptr)
    {
        std::string error;
        const auto bytes = img::writePsd(d, error);
        img::Document back;
        if (bytes.empty() || !img::readPsd(bytes, back, error)) return std::nullopt;
        if (file) *file = bytes;
        return back;
    }

    static QStringList filterNames(const img::Layer& l)
    {
        QStringList out;
        if (l.smart)
            for (const img::SmartFilter& f : l.smart->filters) out << QString::fromStdString(f.name);
        return out;
    }

private slots:
    // Filtres dynamiques lâchés sur des pixels, un texte, une forme ou un remplissage : il devient un objet dynamique et les reçoit,
    // en un seul état ; les autres calques refusent (#12991)
    void smartFiltersConvertTheirTarget()
    {
        MoveBench b;
        QVERIFY(b.open());
        Session* s = b.s;
        const auto& d = s->doc();
        const int source = b.box(10, 10, 20, 20);
        QVERIFY(s->editLayers([](img::Document& doc) { return img::convertToSmartObject(doc); }, QStringLiteral("Test")));
        QVERIFY(s->editSmartFilters(source, QStringLiteral("Test"), [](img::SmartObject& sm) {
            img::SmartFilter f;
            f.command = "filter.essai";
            f.fn = [](img::Plane&, const img::FilterArea&, const img::Mask&) { return img::Rect{}; };
            f.name = "Un";
            sm.filters.push_back(f);
            f.name = "Deux";
            sm.filters.push_back(f);
            sm.filterMask = img::LayerMask(255);
        }));
        const int pixels = b.box(100, 10, 20, 20), shape = b.rectangle(60, 60, 40, 40, 0);
        const auto add = [&](const char* name, const std::function<void(img::Layer&)>& make) {
            int at = -1;
            s->editLayers([&](img::Document& doc) {
                at = doc.addLayer(name);
                make(doc.layer(at));
                doc.setActive(at);
                return true;
            }, QStringLiteral("Test"));
            return at;
        };
        const int fill = add("Remplissage", [](img::Layer& l) { l.fill = std::make_shared<const img::FillContent>(); });
        const int adjustment = add("Réglage", [](img::Layer& l) { l.adjustment = std::make_shared<const img::Adjustment>(img::Adjustment{.kind = img::Adjustment::Kind::Invert}); });
        const int empty = add("Vide", [](img::Layer&) {});
        QStringList said;
        connect(s, &Session::refused, this, [&](const QString& why) { said << why; });
        for (const int to : {pixels, shape, fill})
            for (const bool copy : {true, false}) {
                s->setActiveLayer(to);
                s->toggleLayerSelected(adjustment);
                const auto chosen = d.selectedLayers();
                const int steps = s->history().index(), active = d.active();
                QVERIFY(s->canTransferSmartFilters(source, -1, to) && s->transferSmartFilters(source, copy ? -1 : 1, to, copy));
                QCOMPARE(filterNames(d.layer(to)), copy ? QStringList({"Un", "Deux"}) : QStringList({"Deux"}));
                QCOMPARE(filterNames(d.layer(source)), copy ? QStringList({"Un", "Deux"}) : QStringList({"Un"}));
                QVERIFY(d.layer(to).smart->filterMask && d.selectedLayers() == chosen && d.active() == active);
                QCOMPARE(s->history().index(), steps + 1);
                s->undo();
                QVERIFY(!d.layer(to).smart && filterNames(d.layer(source)).size() == 2);
            }
        QVERIFY(said.isEmpty());
        // Toute la pile apporte son masque à la place d'un masque blanc intact ; un masque touché reste, comme avec un seul filtre
        const auto maskOf = [&](int i, const img::LayerMask& m) {
            return s->editSmartFilters(i, QStringLiteral("Test"), [&m](img::SmartObject& sm) { sm.filterMask = m; });
        };
        img::LayerMask painted(255), off(255);
        painted.pixels.fillRect({12, 12, 4, 4}, {0, 0, 0, 255});
        off.enabled = false;
        QVERIFY(maskOf(source, painted) && s->transferSmartFilters(source, 0, pixels, true));
        QVERIFY(d.layer(pixels).smart->filterMask->pixels.tiles().empty());
        for (const bool copy : {true, false}) {
            QVERIFY(s->transferSmartFilters(source, -1, pixels, copy));
            QCOMPARE(int(d.layer(pixels).smart->filterMask->value(13, 13)), 0);
            s->undo();
            QVERIFY(d.layer(pixels).smart->filterMask->pixels.tiles().empty() && d.layer(source).smart->filterMask);
        }
        QVERIFY(maskOf(pixels, off) && s->transferSmartFilters(source, -1, pixels, true));
        QVERIFY(!d.layer(pixels).smart->filterMask->enabled && d.layer(pixels).smart->filterMask->pixels.tiles().empty());
        for (int i = 0; i < 4; ++i) s->undo(); // comme avant ces masques
        QVERIFY(!d.layer(pixels).smart && filterNames(d.layer(source)).size() == 2);
        QVERIFY(!s->canTransferSmartFilters(source, -1, adjustment) && !s->transferSmartFilters(source, -1, adjustment, true));
        // Une pièce qui flotte : un refus la laisse, un dépôt la pose
        s->setActiveLayer(pixels);
        s->selectMask(img::Mask::rect(d.width(), d.height(), {100, 10, 10, 10}), QStringLiteral("Test"));
        QVERIFY(s->beginMoveSelected(false, {255, 255, 255, 255}).isEmpty());
        s->moveSelectedTo(5, 5);
        s->endMoveSelected();
        QVERIFY(s->hasFloatingPixels());
        const int steps = s->history().index();
        QVERIFY(!s->transferSmartFilters(source, -1, empty, true) && !d.layer(empty).smart);
        QCOMPARE(said.size(), 1);
        QVERIFY(s->hasFloatingPixels());
        QCOMPARE(s->history().index(), steps);
        QVERIFY(s->transferSmartFilters(source, -1, pixels, true) && !s->hasFloatingPixels());
        QCOMPARE(s->history().index(), steps + 1);
        // Un texte : refusé avec une variable de remplacement de texte, pris avec une variable de visibilité, qui suit l'objet
        const int text = add("Texte", [](img::Layer& l) {
            img::TextContent t;
            t.text = "Ancien";
            l.text = std::make_shared<const img::TextContent>(t);
            l.pixels.fillRect({0, 0, 8, 8}, {0, 0, 0, 255});
        });
        const auto bind = [&](img::VarKind kind) {
            s->editLayers([&](img::Document& doc) {
                doc.variables.defs = {img::VariableDef{.name = "titre", .layer = doc.layer(text).uid, .kind = kind}};
                return true;
            }, QStringLiteral("Test"));
        };
        bind(img::VarKind::Text);
        const int before = s->history().index();
        QVERIFY(!s->transferSmartFilters(source, -1, text, true) && d.layer(text).text && !d.layer(text).smart);
        QVERIFY(said.size() == 2 && said.last().contains(QStringLiteral("titre")));
        QCOMPARE(s->history().index(), before);
        bind(img::VarKind::Visibility);
        QVERIFY(s->transferSmartFilters(source, -1, text, true) && d.layer(text).smart);
        QCOMPARE(d.variables.defs.front().layer, d.layer(text).uid);
        // Le panneau offre le dépôt
        auto* panel = b.w.findChild<LayersPanel*>();
        auto* list = panel->findChild<QListWidget*>();
        QTest::qWait(10);
        const auto over = [&](const QString& name) {
            for (int r = 0; r < list->count(); ++r)
                if (list->item(r)->text() == name) return list->visualItemRect(list->item(r)).center();
            return QPoint(-1, -1);
        };
        QVERIFY(!panel->fxDropMark(d.layer(source).uid, -3, over(QStringLiteral("Remplissage"))).isEmpty());
        QVERIFY(panel->fxDropMark(d.layer(source).uid, -3, over(QStringLiteral("Réglage"))).isEmpty());
    }

    // Échap pendant un glisser sur les yeux rend à chacun son état d'avant ; la suite du glisser ne fait plus rien
    void eyeSweepEscape()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int one = b.box(10, 10, 20, 20), two = b.box(20, 10, 20, 20), three = b.box(30, 10, 20, 20);
        auto* list = b.w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        const auto& d = b.s->doc();
        QTRY_COMPARE(list->count(), 4);
        b.s->setLayerVisible(two, false);
        QTest::qWait(5);
        const auto eye = [&](int row) { return QPoint(list->visualItemRect(list->item(row)).left() + 12, list->visualItemRect(list->item(row)).center().y()); };
        const int steps = b.s->history().index();
        mouse(list, QEvent::MouseButtonPress, eye(0));
        mouse(list, QEvent::MouseMove, eye(2), true);
        QVERIFY(!d.layer(three).visible && !d.layer(two).visible && !d.layer(one).visible);
        QTest::keyClick(b.c, Qt::Key_Escape); // le clavier est au canevas
        QVERIFY(d.layer(three).visible && !d.layer(two).visible && d.layer(one).visible);
        mouse(list, QEvent::MouseMove, eye(3), true);
        mouse(list, QEvent::MouseButtonRelease, eye(3));
        QTest::qWait(10);
        QVERIFY(d.layer(three).visible && !d.layer(two).visible && d.layer(one).visible && d.layer(0).visible);
        QVERIFY(b.s->history().index() <= steps + 1);
        // Le glisser suivant marche comme avant
        mouse(list, QEvent::MouseButtonPress, eye(0));
        mouse(list, QEvent::MouseMove, eye(2), true);
        mouse(list, QEvent::MouseButtonRelease, eye(2));
        QTest::qWait(10);
        QVERIFY(!d.layer(three).visible && !d.layer(one).visible);
    }

    // Trois marques par composition de calques : un clic en change une, un glisser la donne aux lignes passées, Échap les rend
    void compMarks()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(60, 40, false)->session();
        s->editLayers([](img::Document& d) {
            for (const char* name : {"Une", "Deux", "Trois"}) img::newLayerComp(d, name, "", true, true, false);
            return true;
        }, QStringLiteral("Scène"));
        w.showPanel(QStringLiteral("layerComps"));
        auto* panel = w.findChild<LayerCompsPanel*>();
        QVERIFY(panel);
        panel->resize(300, 200);
        QListWidget* list = panel->list();
        QTRY_VERIFY(list->isVisible());
        const auto at = [&](int comp, int mark) {
            const QRect r = list->visualItemRect(list->item(comp + 1));
            return QPoint(r.right() - 2 - (3 - mark) * 20 + 10, r.center().y());
        };
        const auto state = [&] {
            QString out;
            for (const auto& c : s->doc().comps.list) out += QStringLiteral("%1%2%3 ").arg(c.visibility).arg(c.position).arg(c.appearance);
            return out.trimmed();
        };
        QCOMPARE(state(), QStringLiteral("110 110 110"));
        const int steps = s->history().index();
        mouse(list, QEvent::MouseButtonPress, at(1, 2));
        mouse(list, QEvent::MouseButtonRelease, at(1, 2));
        QCOMPARE(state(), QStringLiteral("110 111 110"));
        QCOMPARE(s->history().index(), steps + 1);
        // Du haut au bas de la même colonne, un seul état
        mouse(list, QEvent::MouseButtonPress, at(0, 0));
        mouse(list, QEvent::MouseMove, at(2, 1), true);
        mouse(list, QEvent::MouseButtonRelease, at(2, 1));
        QCOMPARE(state(), QStringLiteral("010 011 010"));
        QCOMPARE(s->history().index(), steps + 2);
        s->undo();
        QCOMPARE(state(), QStringLiteral("110 111 110"));
        // Échap : les états d'avant, et plus rien jusqu'au relâchement
        QTRY_COMPARE(list->count(), 4);
        mouse(list, QEvent::MouseButtonPress, at(0, 2));
        mouse(list, QEvent::MouseMove, at(1, 2), true);
        QCOMPARE(state(), QStringLiteral("111 111 110"));
        QTest::keyClick(list, Qt::Key_Escape);
        QCOMPARE(state(), QStringLiteral("110 111 110"));
        mouse(list, QEvent::MouseMove, at(2, 2), true);
        mouse(list, QEvent::MouseButtonRelease, at(2, 2));
        QCOMPARE(state(), QStringLiteral("110 111 110"));
        // La ligne du dernier état n'a pas de marques
        mouse(list, QEvent::MouseButtonPress, at(-1, 0));
        mouse(list, QEvent::MouseButtonRelease, at(-1, 0));
        QCOMPARE(state(), QStringLiteral("110 111 110"));
    }

    // Clic droit sur la vignette d'un calque masqué, verrouillé ou écrêté sans pixels, d'un cadre : le menu du calque (#16777, #23461)
    void thumbnailMenuPart()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int pixels = b.box(10, 10, 20, 20);
        const int shape = b.rectangle(60, 60, 40, 40, 0);
        auto* panel = b.w.findChild<LayersPanel*>();
        auto* list = panel->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 3);
        using Part = LayersPanel::MenuPart;
        std::optional<Part> seen;
        disconnect(panel, &LayersPanel::contextMenuRequested, &b.w, nullptr); // le menu lui-même attendrait
        connect(panel, &LayersPanel::contextMenuRequested, this, [&](int, Part part, QPoint) { seen = part; });
        const auto part = [&](int layer) {
            seen.reset();
            QTest::qWait(5);
            const QRect r = list->visualItemRect(list->item(b.s->doc().layerCount() - 1 - layer));
            emit list->customContextMenuRequested({r.left() + 50, r.center().y()});
            return seen.value_or(Part::Empty);
        };
        const auto set = [&](int i, bool visible, uint32_t locks, bool clipped) {
            b.s->editLayers([&](img::Document& d) {
                d.layer(i).visible = visible;
                d.layer(i).locks = static_cast<decltype(d.layer(i).locks)>(locks);
                d.layer(i).clipped = clipped;
                return true;
            }, QStringLiteral("Test"));
        };
        QVERIFY(part(shape) == Part::Thumbnail && part(pixels) == Part::Thumbnail && part(0) == Part::Thumbnail);
        set(shape, false, 0, false);
        QVERIFY(part(shape) == Part::Layer);
        set(shape, true, img::LockPosition, false);
        QVERIFY(part(shape) == Part::Layer);
        set(shape, true, 0, true);
        QVERIFY(part(shape) == Part::Layer);
        set(pixels, false, img::LockPixels, false);
        QVERIFY(part(pixels) == Part::Thumbnail); // un calque de pixels garde le sien
        // Sans vignettes, le signe reste le chemin vers leurs tailles
        const auto size = panel->thumbnailSize();
        panel->setThumbnails(LayersPanel::ThumbnailSize::None, false);
        const auto back = qScopeGuard([&] { panel->setThumbnails(size, false); });
        QTest::qWait(5);
        const QRect r = list->visualItemRect(list->item(b.s->doc().layerCount() - 1 - shape));
        bool sign = false;
        for (int x = 24; x < 60; ++x) {
            seen.reset();
            emit list->customContextMenuRequested({r.left() + x, r.center().y()});
            sign |= seen == Part::Thumbnail;
        }
        QVERIFY(sign);
        panel->setThumbnails(size, false);
        img::Subpath sp;
        sp.closed = true;
        for (const img::PathPoint p : {img::PathPoint{200, 200}, {300, 200}, {300, 300}, {200, 300}}) sp.knots.push_back({p, p, p});
        img::Path outline;
        outline.subpaths.push_back(sp);
        const int frame = b.s->makeFrame(outline, std::nullopt, QStringLiteral("Cadre"), -1);
        QVERIFY(frame >= 0 && b.s->doc().layer(frame).frame);
        QVERIFY(part(frame) == Part::Layer);
    }

    // Récupérer la sélection : la couche du mode Masque n'est proposée que si le calque actif n'a pas de source à lui (d0631c75e2)
    void loadSelectionWithoutQuickMask()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(20, 20, true)->session();
        QVERIFY(s->newChannel(QStringLiteral("Un")));
        s->selectChannel(-1, false);
        const auto listed = [&] {
            QStringList names;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                if (auto* list = dlg->findChild<QComboBox*>(QStringLiteral("loadChannel")))
                    for (int i = 0; i < list->count(); ++i) names << list->itemText(i);
                dlg->reject();
            });
            w.command(QStringLiteral("select.loadSelection"))->trigger();
            return names;
        };
        const auto quick = [&] {
            for (const auto& c : s->doc().channels)
                if (c.quickMask) return QString::fromStdString(c.name);
            return QString();
        };
        s->toggleQuickMask();
        QVERIFY(!quick().isEmpty() && listed().contains(quick())); // l'arrière-plan
        s->toggleQuickMask();
        s->addLayer();
        s->toggleQuickMask();
        const QStringList names = listed();
        QVERIFY2(names.contains(QStringLiteral("Un")) && !quick().isEmpty() && !names.contains(quick()), qPrintable(names.join(QLatin1Char('|'))));
    }

    // Définir une forme et un motif : ouverts quand l'icône d'un réglage est la cible, grisés sur son masque (#18822)
    void defineFromAdjustmentIcon()
    {
        MoveBench b;
        QVERIFY(b.open());
        b.box(10, 10, 20, 20);
        QTimer::singleShot(0, this, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
        });
        b.w.command(QStringLiteral("layer.newAdjustmentLayer.invert"))->trigger();
        QTRY_VERIFY(b.s->doc().activeLayer()->adjustment && b.s->hasMask());
        const int adjustment = b.s->doc().active();
        auto* list = b.w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 3);
        const auto enabled = [&](bool on) {
            const auto is = [&] {
                return b.w.command(QStringLiteral("edit.defineBrushPreset"))->isEnabled() == on && b.w.command(QStringLiteral("edit.definePattern"))->isEnabled() == on;
            };
            return QTest::qWaitFor(is, 1000);
        };
        QVERIFY(enabled(false)); // un nouveau réglage : son masque
        b.s->setEditingMask(false); // l'icône
        QVERIFY(enabled(true) && b.s->editingMask()); // la peinture va encore au masque
        b.s->setMaskView(1);
        QVERIFY(enabled(false));
        b.s->setMaskView(0);
        b.s->setEditingMask(true);
        QVERIFY(enabled(false));
        b.s->setEditingMask(false);
        QVERIFY(enabled(true));
        b.s->setActiveLayer(0);
        b.s->setActiveLayer(adjustment); // choisi de nouveau : son masque
        QVERIFY(enabled(false));
        // Un clic sur l'icône dans le panneau
        const QRect r = list->visualItemRect(list->item(0));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, {r.left() + 50, r.center().y()});
        QVERIFY(enabled(true));
    }

    // Cadre d'après un calque vide : l'image est un objet dynamique au contenu du canevas, à peindre ensuite (#19479)
    void frameFromEmptyLayer()
    {
        img::Document d(24, 18);
        const int empty = d.addLayer("Encre");
        d.layer(empty).opacity = 128;
        d.layer(empty).mask = img::LayerMask(255);
        const int frame = img::frameFromLayers(d, "Cadre", 0, 0);
        QVERIFY(frame > 0 && d.layer(frame).frame);
        const img::Layer& image = d.layer(frame - 1);
        QVERIFY(image.smart && image.smart->contents && image.name == "Encre" && image.opacity == 128 && !image.mask);
        const img::Document& contents = *image.smart->contents;
        QVERIFY(contents.width() == 24 && contents.height() == 18 && contents.layerCount() == 1);
        const img::Layer& inner = contents.layer(0);
        QVERIFY(inner.visible && inner.mask && inner.opacity == 255 && !inner.locks && inner.hasPixels());
        // Le contenu peint se montre à sa place
        auto painted = std::make_shared<img::Document>(contents);
        painted->layer(0).pixels.fillRect({2, 3, 4, 4}, {255, 0, 0, 255});
        img::Layer& shown = d.layer(frame - 1);
        img::SmartObject sm = *shown.smart;
        sm.contents = painted;
        shown.smart = std::make_shared<const img::SmartObject>(std::move(sm));
        img::renderSmartObject(shown);
        QVERIFY(img::contentBounds(shown) == (img::Rect{2, 3, 4, 4}));
    }

    // Convertir en objet dynamique un calque en Fondu : l'opacité et le mode restent sur l'objet, le grain ne compte qu'une fois
    void dissolveStaysOnSmartObject()
    {
        for (const auto mode : {img::BlendMode::Dissolve, img::BlendMode::Multiply}) {
            img::Document d(20, 20);
            d.layer(d.addLayer("Fond")).pixels.fillRect({0, 0, 20, 20}, {255, 255, 255, 255});
            const int i = d.addLayer("Grain");
            d.layer(i).pixels.fillRect({0, 0, 20, 20}, {0, 0, 0, 255});
            d.layer(i).opacity = 128;
            d.layer(i).blend = mode;
            d.setActive(i);
            QVERIFY(img::convertToSmartObject(d, "Calque 0", true));
            const bool dissolve = mode == img::BlendMode::Dissolve;
            QVERIFY(d.layer(i).blend == mode && d.layer(i).opacity == (dissolve ? 128 : 255));
            QVERIFY(d.layer(i).smart->contents->layer(0).opacity == (dissolve ? 255 : 128));
        }
    }

    // Un PSD réenregistré garde le cadre de ses calques tant que leurs pixels y tiennent (#10809)
    void psdKeepsLayerRect()
    {
        img::Document d(20, 20);
        const int i = d.addLayer("Marges");
        d.layer(i).pixels.fillRect({4, 5, 3, 3}, {200, 40, 40, 255});
        auto first = reopened(d);
        QVERIFY(first);
        const auto rect = [&](const img::Document& doc) {
            std::vector<uint8_t> file;
            return reopened(doc, &file) ? img::psd::parseFile(file).layers.back().rect : img::Rect{};
        };
        const img::Rect whole{4, 5, 3, 3};
        QVERIFY(rect(*first) == whole);
        img::Layer& l = first->layer(first->layerCount() - 1);
        l.pixels.clear();
        l.pixels.fillRect({5 - l.x, 6 - l.y, 1, 1}, {200, 40, 40, 255});
        QVERIFY(img::contentBounds(l) == (img::Rect{5, 6, 1, 1}));
        QVERIFY(rect(*first) == whole);
        auto again = reopened(*first); // un fichier aux marges vides, relu puis réenregistré tel quel
        QVERIFY(again && rect(*again) == whole);
        l.pixels.fillRect({2 - l.x, 6 - l.y, 1, 1}, {200, 40, 40, 255}); // hors du cadre : celui des pixels
        QVERIFY(rect(*first) == (img::Rect{2, 6, 4, 1}));
    }

    // Objet dynamique à déformation personnalisée posé en perspective : ses coins sont ceux de la boîte des points de contrôle (#16445)
    void psdWarpInPerspective()
    {
        img::Document d(200, 200);
        d.layer(d.addLayer("Étiquette")).pixels.fillRect({0, 0, 100, 100}, {0, 200, 0, 255});
        QVERIFY(img::convertToSmartObject(d));
        img::Layer& l = d.layer(d.layerCount() - 1);
        const img::Box box{20, 10, 80, 90};
        img::Warp warp;
        warp.style = img::WarpStyle::Custom;
        warp.bounds = {0, 0, 100, 100};
        warp.mesh = img::BezierMesh::identity(box, 1, 1);
        warp.mesh->points[1][1] += 8, warp.mesh->points[2][1] += 8;
        QVERIFY(img::warpSmartObject(l, warp));
        const img::Quad quad{{{30, 20}, {170, 40}, {160, 180}, {40, 170}}};
        const auto h = img::Homography::rectToQuad(box, quad);
        QVERIFY(h && img::transformSmartObject(l, *h));
        std::vector<uint8_t> file;
        const auto back = reopened(d, &file);
        QVERIFY(back);
        const auto parsed = img::psd::parseFile(file);
        const auto* block = parsed.layers.back().block("SoLd");
        QVERIFY(block && block->data->size() > 8);
        const auto desc = img::psd::versionedPrefix(img::psd::View(*block->data).subspan(8));
        QVERIFY(desc);
        const auto* corners = desc->get("nonAffineTransform");
        QVERIFY(corners && corners->list.size() == 8);
        for (size_t k = 0; k < 8; ++k)
            QVERIFY2(std::abs(corners->list[k].number - quad[k / 2][k % 2]) < 1e-6, qPrintable(QString::number(corners->list[k].number)));
        // Relu, il se pose au même endroit
        const auto place = [](const img::Layer& layer, double x, double y) {
            std::pair p(x, y);
            for (const auto& step : layer.smart->steps) {
                if (const auto* w = std::get_if<img::Warp>(&step)) p = w->map(p.first, p.second);
                else p = std::get<img::Homography>(step).apply(p.first, p.second);
            }
            return p;
        };
        const img::Layer& read = back->layer(back->layerCount() - 1);
        QVERIFY(read.smart);
        for (const auto& [x, y] : {std::pair(0., 0.), {100., 0.}, {100., 100.}, {0., 100.}, {37., 61.}}) {
            const auto a = place(l, x, y), z = place(read, x, y);
            QVERIFY(std::abs(a.first - z.first) < 1e-3 && std::abs(a.second - z.second) < 1e-3);
        }
    }
};

static const UiTestsIn<UiTest424Calques> registered;
#include "test_424_calques.moc"

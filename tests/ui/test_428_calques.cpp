#include "common.h"

#include "../../src/core/effects.h"
#include "../../src/core/smartobject.h"
#include "../../src/core/warp.h"

// Déformation enregistrée et copie d'un filtre non pris en charge, aperçu d'un groupe d'écrêtage, couches annulées : lot 428
class UiTest428Calques : public UiTests {
    Q_OBJECT

    // Un filtre non pris en charge dans la pile de l'objet ; paint : son effet, moitié verte, moitié rouge, dans les pixels montrés
    static void unsupported(img::Layer& l, bool visible, bool paint = true)
    {
        auto sm = std::make_shared<img::SmartObject>(*l.smart);
        img::SmartFilter f;
        f.command = "psd.unsupportedFilter";
        f.name = "Brut";
        f.visible = visible;
        sm->filters = {f};
        sm->filterMask = img::LayerMask(255);
        l.smart = std::move(sm);
        if (!paint) return;
        const img::Rect r = img::contentBounds(l);
        for (int y = r.y; y < r.bottom(); ++y)
            for (int x = r.x; x < r.right(); ++x)
                if (l.pixelAt(x, y).a > 0) l.pixels.fillRect({x - l.x, y - l.y, 1, 1}, x < r.x + r.w / 2 ? img::Rgba8{0, 255, 0, 255} : img::Rgba8{255, 0, 0, 255});
    }
    static bool green(img::Rgba8 p) { return p.g > 200 && p.r < 60 && p.b < 60 && p.a > 200; }
    static bool red(img::Rgba8 p) { return p.r > 200 && p.g < 60 && p.b < 60 && p.a > 200; }

private slots:
    // Modifier ou retirer la déformation enregistrée garde l'effet : les pixels quittent l'ancienne forme pour la nouvelle (#15448)
    void storedWarpKeepsTheEffect428()
    {
        img::Document doc(400, 300);
        doc.addLayer("Objet");
        doc.layer(0).pixels.fillRect({100, 80, 80, 40}, {48, 101, 205, 255});
        doc.setActive(0);
        QVERIFY(img::convertToSmartObject(doc));
        const img::Layer start = doc.layer(0);
        const img::Warp arc{.style = img::WarpStyle::Arc, .bend = 40, .bounds = {100, 80, 180, 120}};
        const double c = std::cos(0.4), n = std::sin(0.4);
        const std::array<img::Homography, 2> poses{img::Homography{{1.5, 0, -60, 0, 1.5, -40, 0, 0, 1}}, img::Homography{{c, -n, 90, n, c, -40, 0, 0, 1}}};
        for (const img::Homography& pose : poses) {
            const auto at = [&](double x, double y) { return QPoint(int(pose.m[0] * x + pose.m[1] * y + pose.m[2]), int(pose.m[3] * x + pose.m[4] * y + pose.m[5])); };
            img::Layer l = start;
            QVERIFY(img::warpSmartObject(l, arc) && img::transformSmartObject(l, pose));
            unsupported(l, true);
            const auto stored = img::storedWarp(l);
            QVERIFY(stored);
            // L'objet droit, avec l'effet : ce que la déformation rouverte montre et déforme
            img::Layer flat = l;
            QVERIFY(img::replaceStoredWarp(flat, img::Warp{.style = img::WarpStyle::None}, false));
            const QPoint left = at(112, 100), right = at(168, 100), above = at(140, 72);
            QVERIFY(green(flat.pixelAt(left.x(), left.y())));
            QVERIFY(red(flat.pixelAt(right.x(), right.y())));
            QCOMPARE(int(flat.pixelAt(above.x(), above.y()).a), 0); // l'arc est parti
            QVERIFY(!img::storedWarp(flat));
            // Un autre style par-dessus : l'effet suit
            img::Layer other = l;
            img::Warp w = stored->warp;
            if (!stored->overSource) w.bend = -40;
            else for (auto& p : w.mesh->points) p[1] += 30;
            QVERIFY(img::replaceStoredWarp(other, w, stored->overSource));
            const img::Rect was = img::contentBounds(l), now = img::contentBounds(other);
            QVERIFY(now.y > was.y + 5);
            int greens = 0, reds = 0, blues = 0;
            for (int y = now.y; y < now.bottom(); ++y)
                for (int x = now.x; x < now.right(); ++x) {
                    const img::Rgba8 p = other.pixelAt(x, y);
                    greens += green(p), reds += red(p), blues += p.a > 200 && p.b > 60;
                }
            QVERIFY2(greens > 1000 && reds > 1000 && blues == 0, qPrintable(QStringLiteral("%1 %2 %3").arg(greens).arg(reds).arg(blues)));
        }
        // Par la boîte : la grille rouverte et validée sans modification n'ajoute pas d'étape
        img::Layer l = start;
        QVERIFY(img::warpSmartObject(l, arc));
        unsupported(l, true);
        doc.layer(0) = l;
        Session s(std::move(doc), QStringLiteral("Image"));
        QVERIFY(s.beginTransform(false, true, false, true) && s.storedWarp());
        QVERIFY(green(s.storedWarp()->flat.pixelAt(112, 100)));
        const int steps = s.history().count();
        s.endTransformStoredWarp(img::Warp{.style = img::WarpStyle::None}, false);
        QCOMPARE(s.history().count(), steps + 1);
        QVERIFY(green(s.doc().layer(0).pixelAt(112, 100)) && red(s.doc().layer(0).pixelAt(168, 100)));
    }

    // Un filtre non pris en charge ne se pose sur un autre calque que masqué, ou si l'objet ne montre pas ses filtres
    void hiddenUnsupportedFilterCopies428()
    {
        MoveBench b;
        QVERIFY(b.open());
        const auto smart = [&](int x) {
            const int i = b.box(x, 100, 40, 30);
            b.w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
            return i;
        };
        const int from = smart(100), to = smart(200), pixels = b.box(300, 100, 40, 30);
        const auto& d = b.s->doc();
        const auto show = [&](bool visible) {
            b.s->editLayers([&](img::Document& doc) { unsupported(doc.layer(from), visible); return true; }, QStringLiteral("Test"));
        };
        QStringList said;
        connect(b.s, &Session::refused, b.s, [&](const QString& why) { said << why; });
        show(true);
        const int steps = b.s->history().count();
        for (const int target : {to, pixels})
            for (const bool copy : {true, false}) QVERIFY(!b.s->transferSmartFilters(from, -1, target, copy));
        QCOMPARE(said.size(), 4);
        for (const QString& why : said) QVERIFY(why.contains(QStringLiteral("Brut")));
        QCOMPARE(b.s->history().count(), steps);
        QVERIFY(!d.layer(pixels).smart);
        show(false);
        QVERIFY(b.s->canTransferSmartFilters(from, 0, to) && b.s->transferSmartFilters(from, 0, to, true));
        QCOMPARE(d.layer(to).smart->filters.size(), size_t(1));
        QCOMPARE(d.layer(from).smart->filters.size(), size_t(1));
        QVERIFY(!d.layer(to).smart->filters[0].visible);
        QVERIFY(b.s->transferSmartFilters(from, -1, pixels, false));
        QVERIFY(d.layer(pixels).smart && d.layer(from).smart->filters.empty());
        QCOMPARE(said.size(), 4);
    }

    // Groupe d'écrêtage : un mode de fusion ou un réglage de la base ou d'un calque écrêté se voit pendant la transformation (#27073)
    void clipGroupBlendsInThePreview428()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int base = b.box(100, 100, 120, 90), clipped = b.box(110, 110, 60, 40);
        b.s->editLayers([&](img::Document& doc) {
            doc.layer(base).pixels.fillRect({0, 0, 120, 90}, {255, 128, 0, 255});
            doc.layer(clipped).pixels.fillRect({0, 0, 60, 40}, {128, 255, 255, 255});
            doc.layer(clipped).clipped = true;
            return true;
        }, QStringLiteral("Test"));
        const auto preview = [&](int moving) {
            b.s->setActiveLayer(moving);
            if (!b.c->beginTransform()) return false;
            const bool whole = b.s->needsMaskedTransformPreview();
            b.c->cancelTransform();
            return whole;
        };
        const auto set = [&](int i, img::BlendMode mode) {
            b.s->editLayers([&](img::Document& doc) { doc.layer(i).blend = mode; return true; }, QStringLiteral("Test"));
        };
        QVERIFY(!preview(base) && !preview(clipped));
        set(clipped, img::BlendMode::Multiply);
        QVERIFY(preview(base) && preview(clipped));
        // L'image montrée est celle de la validation
        b.s->setActiveLayer(base);
        QVERIFY(b.c->beginTransform());
        b.w.tools().transform.x += 40;
        const auto pixel = [&](QPointF p) {
            const QImage view = b.c->grab().toImage();
            return view.pixelColor((b.c->fromDoc(p) * view.devicePixelRatio()).toPoint());
        };
        const QColor shown = pixel({155, 130});
        QVERIFY(b.c->commitTransform());
        const QColor done = pixel({155, 130});
        QVERIFY(std::abs(shown.red() - done.red()) <= 1 && std::abs(shown.green() - done.green()) <= 1 && std::abs(shown.blue() - done.blue()) <= 1);
        QVERIFY(std::abs(done.red() - 128) <= 1 && std::abs(done.green() - 128) <= 1);
        set(clipped, img::BlendMode::Normal);
        set(base, img::BlendMode::Screen);
        QVERIFY(preview(clipped));
        set(base, img::BlendMode::Normal);
        b.s->editLayers([&](img::Document& doc) {
            doc.layer(clipped).adjustment = std::make_shared<const img::Adjustment>(img::Adjustment{.kind = img::Adjustment::Kind::Invert});
            return true;
        }, QStringLiteral("Test"));
        QVERIFY(preview(base));
    }

    // Annuler Supprimer la couche ou Réorganiser les couches rend la cible et les yeux d'avant (#19853)
    void channelStepsGiveBackTheView428()
    {
        Session s(img::Document(60, 40), QStringLiteral("Image"));
        s.editLayers([](img::Document& doc) {
            for (const char* name : {"A", "B", "C"}) {
                img::AlphaChannel c;
                c.name = name;
                doc.channels.push_back(std::move(c));
            }
            return true;
        }, QStringLiteral("Test"));
        const int base = img::alphaBase(s.doc());
        s.selectChannel(base + 1, false);
        QCOMPARE(s.alphaTarget(), 1);
        const bool eye = s.doc().channels[1].visible;
        const auto colours = s.doc().colorShown;
        QVERIFY(s.deleteChannel(1));
        QVERIFY(s.alphaTarget() < 0);
        s.undo();
        QCOMPARE(s.alphaTarget(), 1);
        QCOMPARE(s.doc().channels[1].visible, eye);
        QVERIFY(s.doc().colorShown == colours);
        s.redo();
        QVERIFY(s.alphaTarget() < 0);
        QCOMPARE(s.doc().channels.size(), size_t(2));
        s.undo();
        QVERIFY(s.moveChannel(1, 0));
        QCOMPARE(s.alphaTarget(), 0);
        s.selectChannel(base + 2, false);
        s.undo();
        QCOMPARE(s.alphaTarget(), 1);
        QCOMPARE(QString::fromStdString(s.doc().channels[1].name), QStringLiteral("B"));
    }

    // Sélection automatique : Groupe puis Calque, Calque au départ (#11380). Rechercher des calques laisse masqués les filtres masqués
    void autoSelectOrderAndHiddenFilters428()
    {
        MoveBench b;
        QVERIFY(b.open());
        auto* kind = b.w.findChild<QComboBox*>(QStringLiteral("moveAutoKind"));
        QVERIFY(kind);
        QCOMPARE(kind->itemText(0), QStringLiteral("Groupe"));
        QCOMPARE(kind->currentText(), QStringLiteral("Calque"));
        QVERIFY(!b.w.tools().move.autoGroup);
        kind->setCurrentIndex(0);
        QVERIFY(b.w.tools().move.autoGroup);
        kind->setCurrentIndex(1);
        QVERIFY(!b.w.tools().move.autoGroup);
        auto* panel = b.w.findChild<LayersPanel*>();
        const bool shown = panel->filtersShown();
        panel->setFiltersShown(false);
        b.c->setFocus();
        b.w.command(QStringLiteral("select.findLayers"))->trigger();
        QVERIFY(!panel->filtersShown());
        QCOMPARE(int(panel->filter()), int(LayersPanel::Filter::Name));
        panel->setFiltersShown(true);
        QApplication::processEvents();
        auto* focus = b.w.focusWidget();
        QVERIFY(!focus || !panel->isAncestorOf(focus));
        panel->setFiltersShown(shown);
    }

    // Calque › Disposition suit la place des calques choisis (#30465)
    void arrangeEntries428()
    {
        MoveBench b;
        QVERIFY(b.open());
        b.s->editLayers([](img::Document& doc) {
            for (const char* name : {"A", "B", "G1", "G2"}) doc.addLayer(name);
            return true;
        }, QStringLiteral("Test"));
        const auto find = [&](const QString& name) {
            for (int i = 0; i < b.s->doc().layerCount(); ++i)
                if (QString::fromStdString(b.s->doc().layer(i).name) == name) return i;
            return -1;
        };
        const auto select = [&](const QStringList& names) {
            std::vector<int> at;
            for (const QString& n : names) at.push_back(n == QStringLiteral("Fond") ? 0 : find(n));
            const int active = at.back();
            std::ranges::sort(at);
            b.s->setLayerSelection(at, active);
            QApplication::processEvents();
        };
        select({QStringLiteral("G1"), QStringLiteral("G2")});
        QVERIFY(b.s->groupSelected(QStringLiteral("Grp")));
        b.s->editLayers([](img::Document& doc) {
            for (const char* name : {"C", "D"}) {
                doc.setActive(doc.layerCount() - 1);
                doc.addLayer(name);
            }
            return true;
        }, QStringLiteral("Test"));
        QVERIFY(b.s->doc().layer(0).background);
        const std::vector<std::pair<const char*, const char*>> cases{
            {"D", "0011"}, {"A", "1100"}, {"G2", "1111"}, {"G1", "1111"}, {"Grp", "1111"}, {"B C", "1111"}, {"A C", "1110"}, {"A G1", "1110"},
            {"D A", "1010"}, {"C D", "1011"}, {"A B", "1110"}, {"Fond", "0000"}, {"Fond B", "0000"}, {"B Fond", "0000"}};
        for (const auto& [names, want] : cases) {
            select(QString::fromLatin1(names).split(QLatin1Char(' ')));
            QString got;
            for (const char* id : {"bringToFront", "bringForward", "sendBackward", "sendToBack"})
                got += b.w.command(QStringLiteral("layer.arrange.") + QLatin1String(id))->isEnabled() ? QLatin1Char('1') : QLatin1Char('0');
            QVERIFY2(got == QLatin1String(want), qPrintable(QStringLiteral("%1 : %2").arg(QLatin1String(names), got)));
        }
    }
};

static const UiTestsIn<UiTest428Calques> registered;
#include "test_428_calques.moc"

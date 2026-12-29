#include "common.h"

#include "../../src/core/parallel.h"
#include "../../src/core/smartobject.h"
#include "../../src/ui/actionspanel.h"
#include "../../src/ui/layerspanel.h"

// Étapes gardées des filtres dynamiques, panneau Calques pendant une transformation, zones redessinées, lot 454
class UiTest454Calques : public UiTests {
    Q_OBJECT

    using Pixels = std::function<void(img::FloatImage&, int, int, int, int)>;
    static img::SmartFilter filter(const char* name, Pixels f)
    {
        img::SmartFilter s;
        s.command = name;
        s.fn = [f](img::Plane& pl, const img::FilterArea& a, const img::Mask& sel) { return img::applyFilter(pl, a, sel, false, f, false, img::FilterReach::Layer); };
        return s;
    }
    static img::SmartFilter blur(float radius)
    {
        return filter("flou", [radius](img::FloatImage& q, int w, int h, int, int) { img::gaussianBlur(q, w, h, radius); });
    }

    // Un document de 300 × 220 à cette profondeur, dont le seul calque est un objet dynamique tacheté, tourné et agrandi
    static img::Document object(img::SampleType depth)
    {
        const auto speckled = [&] {
            img::Document d(200, 140);
            d.addLayer("un");
            for (int k = 0; k < 60; ++k)
                d.layer(0).pixels.fillRect({(k * 37) % 170, (k * 23) % 110, 34, 28}, {uint8_t(k * 4), uint8_t(k * 71 % 200), uint8_t(200 - k * 3), 200});
            if (depth != img::SampleType::U8) img::convertDepth(d, depth, false, "Fond", "Fusion");
            return d;
        };
        img::Document host(300, 220);
        host.addLayer("objet");
        if (depth != img::SampleType::U8) img::convertDepth(host, depth, false, "Fond", "Fusion");
        img::SmartObject sm;
        sm.contents = std::make_shared<const img::Document>(speckled());
        sm.steps.push_back(img::homographyOf(img::Affine{1.2, 0.2, -0.2, 1.2, 40, 10}));
        sm.filterCanvas = {0, 0, 300, 220};
        host.layer(0).smart = std::make_shared<const img::SmartObject>(std::move(sm));
        return host;
    }
    static void edit(img::Layer& l, const std::function<void(img::SmartObject&)>& change)
    {
        img::SmartObject sm = *l.smart;
        change(sm);
        l.smart = std::make_shared<const img::SmartObject>(std::move(sm));
    }
    // L'image rendue, le nombre de filtres calculés pour elle, et la même refaite sans rien de gardé
    struct Rendered {
        img::Plane image;
        uint64_t run;
        bool same;
    };
    static Rendered render(img::Layer& l)
    {
        const uint64_t before = img::smartFiltersRun();
        img::renderSmartObject(l);
        const uint64_t run = img::smartFiltersRun() - before;
        img::Layer cold = l;
        const size_t budget = img::smartStageBudget(0);
        cold.pixels.clear();
        cold.pixels.setColor(l.pixels.color());
        // Un autre objet, du même contenu recopié : aucune étape ne lui convient
        edit(cold, [](img::SmartObject& sm) { sm.contents = std::make_shared<const img::Document>(*sm.contents); });
        img::renderSmartObject(cold);
        img::smartStageBudget(budget);
        return {l, run, sameValues(l, cold)};
    }

    static bool shown(MainWindow& w)
    {
        w.resize(1200, 900);
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }
    static int named(Session* s, const char* name)
    {
        for (int i = 0; i < s->doc().layerCount(); ++i)
            if (s->doc().layer(i).name == name) return i;
        return -1;
    }
    // Deux calques, « Rouge » sous « Bleu » actif
    static CanvasWidget* pair(MainWindow& w)
    {
        CanvasWidget* c = w.newDocument(400, 300, true);
        c->fitToWindow();
        Session* s = c->session();
        for (const auto& [name, color, x] : {std::tuple("Rouge", img::Rgba8{255, 0, 0, 255}, 20), std::tuple("Bleu", img::Rgba8{0, 0, 255, 255}, 100)}) {
            s->addLayer();
            s->doc().activeLayer()->name = name;
            s->doc().activeLayer()->pixels.fillRect({x, 80, 60, 40}, color);
            s->commit(QString::fromLatin1(name));
        }
        return c;
    }
    static QListWidget* rows(MainWindow& w) { return w.findChild<LayersPanel*>()->findChild<QListWidget*>(); }
    static QRect row(MainWindow& w, const char* name)
    {
        QListWidget* list = rows(w);
        for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->text() == QLatin1String(name)) return list->visualItemRect(list->item(i));
        return {};
    }
    static void pressRow(MainWindow& w, const char* name) { QTest::mouseClick(rows(w)->viewport(), Qt::LeftButton, {}, row(w, name).center()); }
    static void pressEye(MainWindow& w, const char* name)
    {
        const QRect r = row(w, name);
        QTest::mouseClick(rows(w)->viewport(), Qt::LeftButton, {}, QPoint(r.left() + 8, r.center().y()));
    }
    static QAbstractButton* button(MainWindow& w, const char* name) { return w.findChild<LayersPanel*>()->findChild<QAbstractButton*>(QLatin1String(name)); }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // Changer un filtre dynamique ne refait que lui et les suivants, et l'image reste celle d'un rendu complet (PhotoCraft
    // smart_filter_stages, #21753)
    void filterStagesAreReused454_data()
    {
        QTest::addColumn<int>("depth");
        QTest::newRow("8 bits") << int(img::SampleType::U8);
        QTest::newRow("16 bits") << int(img::SampleType::U16);
        QTest::newRow("32 bits") << int(img::SampleType::F32);
    }
    void filterStagesAreReused454()
    {
        QFETCH(int, depth);
        const auto clean = qScopeGuard([] { img::forgetSmartStages(); });
        img::forgetSmartStages();
        img::Document host = object(static_cast<img::SampleType>(depth));
        img::Layer& l = host.layer(0);
        const auto sharpen = filter("nettete", [](img::FloatImage& q, int w, int h, int, int) { img::unsharpMask(q, w, h, 120, 2, 0, true); });
        const auto invert = filter("inverse", [](img::FloatImage& q, int w, int h, int, int) {
            for (size_t i = 0; i < size_t(w) * h; ++i)
                for (size_t c = 0; c < 3; ++c) q[i * 4 + c] = 1 - q[i * 4 + c];
        });
        edit(l, [&](img::SmartObject& sm) { sm.filters = {blur(3), sharpen, invert}; });
        const auto runs = [&](uint64_t expected) {
            const Rendered r = render(l);
            if (r.run != expected) qWarning() << "calculés" << r.run << "attendus" << expected;
            return r.run == expected && r.same;
        };
        QVERIFY(runs(3));
        QVERIFY(img::smartStageBytes() > 0);
        const img::Plane full = l;
        QVERIFY(runs(0));
        // Le dernier : son calcul, ses options de fusion
        edit(l, [](img::SmartObject& sm) { sm.filters[2].opacity = 120, sm.filters[2].blend = img::BlendMode::Multiply; });
        QVERIFY(runs(1));
        QVERIFY(!sameValues(l, full));
        edit(l, [](img::SmartObject& sm) { sm.filters[2] = blur(5); });
        QVERIFY(runs(1));
        // Celui du milieu, puis le premier
        edit(l, [](img::SmartObject& sm) { sm.filters[1].opacity = 200; });
        QVERIFY(runs(2));
        edit(l, [](img::SmartObject& sm) { sm.filters[0] = blur(4); });
        QVERIFY(runs(3));
        // L'œil du dernier : tout est déjà là, dans les deux sens
        edit(l, [](img::SmartObject& sm) { sm.filters[2].visible = false; });
        QVERIFY(runs(0));
        edit(l, [](img::SmartObject& sm) { sm.filters[2].visible = true; });
        QVERIFY(render(l).run <= 1);
        // Le masque filtrant ne refait aucun filtre
        edit(l, [](img::SmartObject& sm) {
            sm.filterMask.emplace(0);
            sm.filterMask->pixels.fillRect({60, 40, 90, 90}, {255, 255, 255, 255});
        });
        QVERIFY(runs(0));
        // L'objet placé autrement, un autre contenu : tout est à refaire
        edit(l, [](img::SmartObject& sm) { sm.steps.push_back(img::homographyOf(img::Affine{1, 0, 0, 1, 12.5, 3})); });
        QVERIFY(runs(3));
        edit(l, [](img::SmartObject& sm) {
            img::Document d = *sm.contents;
            d.layer(0).pixels.fillRect({50, 50, 40, 40}, {255, 255, 0, 255});
            sm.contents = std::make_shared<const img::Document>(std::move(d));
        });
        QVERIFY(runs(3));
        // Libérées, elles se refont à l'identique
        img::forgetSmartStages();
        QCOMPARE(img::smartStageBytes(), size_t(0));
        QVERIFY(runs(3));
    }

    // Une carte liée à un autre calque et un module externe changent sans leurs réglages : ni eux ni la suite ne sont gardés
    void liveFiltersAreNotKept454()
    {
        const auto clean = qScopeGuard([] { img::forgetSmartStages(); });
        img::forgetSmartStages();
        img::Document host = object(img::SampleType::U8);
        img::Layer& l = host.layer(0);
        edit(l, [&](img::SmartObject& sm) {
            sm.filters = {blur(3), blur(2), blur(1)};
            sm.filters[1].command = "plugin.run";
        });
        QCOMPARE(render(l).run, uint64_t(3));
        QCOMPARE(render(l).run, uint64_t(2));
        edit(l, [&](img::SmartObject& sm) {
            sm.filters[1] = img::SmartFilter{};
            sm.filters[1].command = "filter.distort.displace";
            sm.filters[1].displacement.emplace();
            sm.filters[1].displacement->link = img::DisplaceLink{.frame = {0, 0, 300, 220}};
        });
        QCOMPARE(render(l).run, uint64_t(2));
        QCOMPARE(render(l).run, uint64_t(2));
        // Sans calcul propre, un filtre qu'Imagine ne sait pas refaire ne se garde pas davantage
        edit(l, [&](img::SmartObject& sm) { sm.filters = {blur(3)}; sm.filters.push_back({.command = "inconnu"}); });
        const img::Plane image = render(l).image;
        QVERIFY(sameValues(render(l).image, image));
    }

    // La mémoire a une borne, l'entrée du dernier filtre part en dernier, et un contenu disparu emporte ses étapes
    void filterStagesHaveABound454()
    {
        const size_t budget = img::smartStageBudget();
        QCOMPARE(budget, size_t(768) << 20);
        const auto clean = qScopeGuard([budget] {
            img::smartStageBudget(budget);
            img::forgetSmartStages();
        });
        img::forgetSmartStages();
        img::Document host = object(img::SampleType::U16);
        img::Layer& l = host.layer(0);
        edit(l, [](img::SmartObject& sm) { sm.filters = {blur(3), blur(2), blur(1), blur(4)}; });
        QVERIFY(render(l).same);
        const size_t all = img::smartStageBytes();
        for (const size_t most : {all * 2 / 5, all / 4}) { // l'image placée et quatre étapes : deux, puis une seule tiennent
            img::forgetSmartStages();
            img::smartStageBudget(most);
            QVERIFY(render(l).same);
            for (const float radius : {6.f, 7.f}) {
                QVERIFY(img::smartStageBytes() > 0 && img::smartStageBytes() <= most);
                edit(l, [&](img::SmartObject& sm) { sm.filters[3] = blur(radius); });
                const Rendered last = render(l);
                QCOMPARE(last.run, uint64_t(1));
                QVERIFY(last.same);
            }
        }
        img::smartStageBudget(16);
        img::forgetSmartStages();
        QVERIFY(render(l).same);
        QCOMPARE(img::smartStageBytes(), size_t(0));
        img::smartStageBudget(budget);
        QVERIFY(render(l).same);
        img::forgetSmartStages(true);
        QVERIFY(img::smartStageBytes() > 0); // l'objet est encore là
        l.smart.reset();
        img::forgetSmartStages(true);
        QCOMPARE(img::smartStageBytes(), size_t(0));
    }

    // Dans l'interface : le troisième filtre, ses options, son œil, puis Edition › Purger › Tout et la fermeture du document
    void filterStagesInTheWindow454()
    {
        const auto clean = qScopeGuard([] { img::forgetSmartStages(); });
        img::forgetSmartStages();
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = pair(w)->session();
        QVERIFY(w.convertToSmartObject());
        const auto ran = [&](const std::function<void()>& act) {
            const uint64_t before = img::smartFiltersRun();
            act();
            s->finishLate();
            return img::smartFiltersRun() - before;
        };
        for (const char* id : {"filter.blur.blurMore", "filter.sharpen.sharpenMore", "filter.stylize.findEdges"})
            QCOMPARE(ran([&] { w.command(QLatin1String(id))->trigger(); }), uint64_t(1));
        const int i = s->doc().active();
        QCOMPARE(s->doc().layer(i).smart->filters.size(), size_t(3));
        const auto change = [&](const std::function<void(img::SmartObject&)>& fn) { return ran([&] { QVERIFY(s->editSmartFilters(i, QStringLiteral("Essai"), fn)); }); };
        QCOMPARE(change([](img::SmartObject& o) { o.filters[2].opacity = 90; }), uint64_t(1));
        QCOMPARE(change([](img::SmartObject& o) { o.filters[2].visible = false; }), uint64_t(0));
        QCOMPARE(change([](img::SmartObject& o) { o.filters.erase(o.filters.begin()); }), uint64_t(1));
        QVERIFY(img::smartStageBytes() > 0);
        QSettings().setValue(QStringLiteral("purge/skipQuestion"), true);
        w.command(QStringLiteral("edit.purge.all"))->trigger();
        QCOMPARE(img::smartStageBytes(), size_t(0));
        QCOMPARE(change([](img::SmartObject& o) { o.filters[0].opacity = 90; }), uint64_t(1));
        QVERIFY(img::smartStageBytes() > 0);
        s->setUnsaved(false);
        w.command(QStringLiteral("file.close"))->trigger();
        QTRY_COMPARE(img::smartStageBytes(), size_t(0));
    }




};

static const UiTestsIn<UiTest454Calques> registered;
#include "test_454_calques.moc"

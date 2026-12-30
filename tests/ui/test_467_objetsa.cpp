#include "common.h"

#include "core/parallel.h"
#include "core/projection.h"
#include "core/seamcarve.h"
#include "core/transform.h"
#include "core/warp.h"
#include "opentype.h"
#include "textrender.h"

#include <QRawFont>

#include <thread>

class UiTest467ObjetsA : public UiTests {
    Q_OBJECT
    static CanvasWidget* opened(MainWindow& w, int width, int height)
    {
        w.resize(1200, 800);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true);
        c->zoomTo(1, QRectF(c->rect()).center());
        c->session()->addLayer();
        return c;
    }
    static std::vector<uint8_t> read(const img::Layer& l, img::Rect r)
    {
        std::vector<uint8_t> out(size_t(r.w) * r.h * 4);
        l.pixels.readRect(r.translated(-l.x, -l.y), out.data(), std::ptrdiff_t(r.w) * 4);
        return out;
    }
    static img::Warp stretched(QRectF box, double k)
    {
        img::Warp w;
        w.bounds = {box.left(), box.top(), box.right(), box.bottom()};
        w.mesh = w.toMesh();
        for (img::P2& p : w.mesh->points) p = {box.left() + (p[0] - box.left()) * k, box.top() + (p[1] - box.top()) * k};
        return w;
    }

private slots:
    // Une boucle répartie garde ses fils : lancées à la fois de plusieurs, l'une dans l'autre, elles finissent toutes
    void parallelLoopsShareThreads467()
    {
        std::atomic<int> wrong = 0;
        std::vector<std::thread> callers;
        for (int c = 0; c < 12; ++c)
            callers.emplace_back([&] {
                for (int n = 0; n < 40; ++n) {
                    std::atomic<size_t> sum = 0;
                    img::parallelFor(60, [&](size_t i) { img::parallelFor(40, [&](size_t j) { sum += i * j; }); });
                    wrong += sum != 59 * 30 * 39 * 20;
                }
            });
        for (std::thread& t : callers) t.join();
        QCOMPARE(int(wrong), 0);
        const std::atomic<bool> stop = true;
        const img::CancelScope scope(&stop);
        bool cancelled = false;
        try {
            img::parallelFor(1000, [](size_t) {});
        } catch (const img::Cancelled&) {
            cancelled = true;
        }
        QVERIFY(cancelled);
    }

    // Plusieurs calques à la fois dans une Déformation démesurée : la boîte reste et le dit, rien ne se calcule (PhotoCraft #6493)
    void hugeWarpOfLayersRefused467()
    {
        MainWindow w;
        CanvasWidget* c = opened(w, 1000, 800);
        QVERIFY(c);
        Session* s = c->session();
        for (int i = 0; i < 2; ++i) {
            const int at = s->doc().addLayer("Calque");
            s->doc().layer(at).pixels.fillRect({100 + i * 300, 100, 200, 200}, {uint8_t(200 * i), 30, 30, 255});
        }
        s->notifyPixels(QRect(0, 0, 1000, 800));
        const int top = s->doc().layerCount() - 1;
        s->setActiveLayer(top);
        s->toggleLayerSelected(top - 1);
        const int steps = s->history().count();
        QStringList told;
        connect(c, &CanvasWidget::message, &w, [&](const QString& text) { told << text; });
        connect(s, &Session::refused, &w, [&](const QString& text) { told << text; });
        QVERIFY(c->beginTransform(CanvasWidget::TransformMode::Warp));
        const QRectF box = w.tools().transform.box;
        QCOMPARE(box, QRectF(100, 100, 500, 200));
        w.tools().transform.warp = stretched(box, 1000);
        QElapsedTimer clock;
        clock.start();
        QVERIFY(!c->commitTransform());
        QVERIFY(clock.elapsed() < 5000);
        QVERIFY(c->isTransforming());
        QVERIFY2(told.size() == 1 && told[0].contains(QLocale().toString(202001)), qPrintable(told.join(u'\n')));
        w.tools().transform.warp = stretched(box, 0.5);
        QVERIFY(c->commitTransform());
        QTRY_VERIFY(!c->isTransforming());
        QCOMPARE(told.size(), 1);
        QCOMPARE(s->history().count(), steps + 1);
        QVERIFY(std::abs(img::contentBounds(s->doc().layer(top)).w - 100) <= 2);
        // Par la session, comme une action
        s->setActiveLayer(top);
        s->toggleLayerSelected(top - 1);
        QVERIFY(s->beginTransform());
        s->endTransformWarp(stretched(QRectF(100, 100, 250, 100), 5000), img::Resample::Bicubic);
        QCOMPARE(told.size(), 2);
        QCOMPARE(s->history().count(), steps + 1);
        QVERIFY(std::abs(img::contentBounds(s->doc().layer(top)).w - 100) <= 2);
    }

    // Le résultat ne couvre que la place du contenu, et se remplit par bandes : les mêmes pixels, là où la grille se replie aussi, et
    // un contenu au-delà de 32 768 pixels garde les siens
    void warpKeepsPixels467()
    {
        img::Layer l;
        std::vector<uint8_t> px(300 * 260 * 4);
        quint32 v = 7;
        for (size_t i = 0; i < px.size(); i += 4) {
            for (int k = 0; k < 3; ++k) px[i + k] = uint8_t((v = v * 1664525 + 1013904223) >> 24);
            px[i + 3] = 255;
        }
        l.pixels.writeRect({40, 30, 300, 260}, px.data(), 300 * 4);
        const std::array<double, 4> box{0, 0, 900, 700};
        const auto fold = [](double x, double y) { return std::pair{x + 90 * std::sin(y / 40), y + 80 * std::sin(x / 50 + y / 30)}; };
        const auto bent = [&] { return img::forwardWarpedLayer(l, box, fold, img::Resample::Bicubic); };
        const img::Layer spread = bent();
        const img::Layer alone = [&] {
            const img::SerialScope serial;
            return bent();
        }();
        const img::Rect all{-200, -200, 1300, 1100};
        QVERIFY(!img::contentBounds(spread).empty());
        QCOMPARE(read(spread, all), read(alone, all));
        const auto [x0, y0, x1, y1] = img::forwardWarpReach({40, 30, 300, 260}, box, fold);
        const img::Rect got = img::contentBounds(spread);
        QVERIFY(got.x >= x0 - 1 && got.y >= y0 - 1 && got.right() <= x1 + 2 && got.bottom() <= y1 + 2);
        const img::Layer far = img::forwardWarpedLayer(l, box, [](double x, double y) { return std::pair{x + 60000, y}; }, img::Resample::Nearest);
        QCOMPARE(img::contentBounds(far), (img::Rect{60040, 30, 300, 260}));
        QCOMPARE(read(far, {60040, 30, 300, 260}), px);
    }

    // Le cadre du contenu, les tuiles reprises et une image tournée, calculés par plusieurs fils, valent ce qu'un seul trouve
    void sharedTileWorkKeepsPixels467()
    {
        const int width = 2100, height = 1500;
        std::vector<uint8_t> px(size_t(width) * height * 4);
        quint32 v = 11;
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                uint8_t* p = px.data() + (size_t(y) * width + x) * 4;
                for (int k = 0; k < 3; ++k) p[k] = uint8_t((v = v * 1664525 + 1013904223) >> 24);
                p[3] = x >= 37 && y >= 41 && x < width - 29 && y < height - 23 ? uint8_t(1 + (v >> 24) % 255) : 0;
            }
        img::Layer l;
        l.pixels.writeRect({-300, -200, width, height}, px.data(), width * 4);
        std::vector<uint8_t> back(px.size());
        l.pixels.readRect({-300, -200, width, height}, back.data(), width * 4);
        for (size_t i = 0; i < px.size(); i += 4)
            if (px[i + 3]) QVERIFY(!memcmp(&px[i], &back[i], 4));
        QCOMPARE(img::contentBounds(l), (img::Rect{-263, -159, width - 66, height - 64}));

        // Refaites pareilles, les tuiles sont celles d'avant ; une seule change
        img::TileBuffer again;
        again.writeRect({-300, -200, width, height}, px.data(), width * 4);
        again.fillRect({700, 600, 1, 1}, {1, 2, 3, 4});
        const img::Rect changed = again.keepEqualTiles(l.pixels);
        QVERIFY(changed.contains(700, 600) && changed.w <= 256 && changed.h <= 256);
        QVERIFY(again.tile(0, 0) == l.pixels.tile(0, 0));

        // Une homographie qui n'est affine qu'à très peu près passe par le calcul général
        img::Homography h;
        h.m = {0.93, 0.21, 40.4, -0.17, 1.08, 12.7, 0, 0, 1};
        for (const img::Resample method : {img::Resample::Bicubic, img::Resample::BicubicSharper}) {
            const img::Layer spread = img::projectPixels(l, h, method);
            const img::Rect all = img::contentBounds(spread);
            const std::vector<uint8_t> a = read(spread, all);
            {
                const img::SerialScope serial;
                QCOMPARE(read(img::projectPixels(l, h, method), all), a);
            }
            img::Homography bent = h;
            bent.m[6] = 1e-13;
            const std::vector<uint8_t> b = read(img::projectPixels(l, bent, method), all);
            size_t off = 0;
            for (size_t i = 0; i < a.size(); ++i) off += std::abs(int(a[i]) - b[i]) > 1;
            QVERIFY2(off * 100000 < a.size(), qPrintable(QString::number(off)));
        }
    }

    // La langue du panneau Caractère choisit les formes de la police : la cédille du ş devient une virgule en roumain, les places
    // restent ; le français dessine comme avant
    void languageForms467()
    {
        int seen = 0;
        for (const QString& family : QFontDatabase::families()) {
            if (seen == 3) break;
            if (!QFontDatabase::isSmoothlyScalable(family)) continue;
            img::TextContent t;
            t.text = QStringLiteral("aşa ţi Şase").toStdString();
            t.family = family.toStdString();
            t.antialias = img::TextContent::AntiAlias::Smooth;
            t.m = {1, 0, 0, 1, 20, 220};
            t.size = 40;
            if (!hasLocalForms(QRawFont::fromFont(textFont(t, t.antialias, false)), "ro") || localForms(QRawFont::fromFont(textFont(t, t.antialias, false)), QStringLiteral("aşa"), 0, 3, "ro").empty()) continue;
            ++seen;
            for (const float size : {40.f, 120.f}) {
                t.size = size;
                const auto drawn = [&](const char* language) {
                    img::TextContent one = t;
                    one.language = language;
                    img::Layer l;
                    l.text = std::make_shared<const img::TextContent>(one);
                    renderTextLayer(l);
                    return read(l, {0, 0, 1400, 300});
                };
                const auto plain = drawn(""), french = drawn("fr"), romanian = drawn("ro");
                QVERIFY(french == plain);
                QVERIFY2(romanian != plain, qPrintable(family));
                img::TextContent other = t;
                other.language = "ro";
                const auto a = layoutText(t), b = layoutText(other);
                QCOMPARE(b->lines[0].carets, a->lines[0].carets);
                QVERIFY(a->localForms.empty() && !b->localForms.empty());
                // Le premier mot seul en roumain
                other.runs = {{0, other}, {4, t}};
                const auto first = layoutText(other);
                for (const auto& [at, local] : first->localForms) QCOMPARE(at.first, 1);
            }
        }
        if (!seen) QSKIP("aucune police avec des formes roumaines");
    }
};

static const UiTestsIn<UiTest467ObjetsA> registered;
#include "test_467_objetsa.moc"

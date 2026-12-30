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
};

static const UiTestsIn<UiTest467ObjetsA> registered;
#include "test_467_objetsa.moc"

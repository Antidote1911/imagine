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
};

static const UiTestsIn<UiTest467ObjetsA> registered;
#include "test_467_objetsa.moc"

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

    // Les lettres d'une ligne en gros corps se remplissent à part, plusieurs à la fois : le même dessin que ligne par ligne, à
    // quelques bords près d'un texte tourné (4 sur 255)
    void bigTextSamePixels467()
    {
        const QStringList families = QFontDatabase::families();
        QStringList drawn{QApplication::font().family()};
        for (const QString& f : families)
            if (QFontDatabase::isSmoothlyScalable(f) && drawn.size() < 24 && !drawn.contains(f) && (qHash(f) & 7) < 3) drawn << f;
        // Celles-ci ont des lettres dont les bords se croisent : à ces quelques pixels, Qt compte les bords à peu près, et autrement
        // quand la ligne entière est remplie d'un coup. L'un ou l'autre est le plus près du compte exact, selon la police
        for (const QString& f : {QStringLiteral("Liberation Serif"), QStringLiteral("Noto Serif Display Medium")})
            if (families.contains(f) && !drawn.contains(f)) drawn << f;
        int checked = 0;
        for (const QString& family : drawn)
            for (int kind = 0; kind < 6; ++kind) {
                img::TextContent t;
                t.text = QStringLiteral("Affluer, WAVE à fjord\nVoÿez l'œuf 1234 (Tôt)\nÅÇ jgy ffi ﷽ عربي").toStdString();
                t.family = family.toStdString();
                t.size = kind == 1 ? 64 : 90 + 7 * kind;
                t.antialias = img::TextContent::AntiAlias::Smooth;
                t.m = {1, 0, 0, 1, 60.3, 160.6};
                if (kind == 2) t.styles = img::CharStyle::FauxItalic;
                if (kind == 3) t.m = {0.94, 0.34, -0.34, 0.94, 420, 160};
                if (kind == 4) t.tracking = -160, t.color = {0.8f, 0.1f, 0.3f}; // des lettres qui se recouvrent
                if (kind == 5) t.box = true, t.boxW = 700, t.boxH = 600, t.leading = 60, t.hscale = 130;
                img::Layer l;
                l.text = std::make_shared<const img::TextContent>(t);
                QVERIFY(renderTextLayer(l));
                const img::Rect r = img::contentBounds(l);
                if (r.empty()) continue;
                QImage im(r.w + 40, r.h + 40, QImage::Format_RGBA8888_Premultiplied);
                im.setDotsPerMeterX(2835);
                im.setDotsPerMeterY(2835);
                im.fill(Qt::transparent);
                {
                    const auto info = layoutText(t);
                    QPainter p(&im);
                    p.setTransform(QTransform(t.m[0], t.m[1], t.m[2], t.m[3], t.m[4], t.m[5]) * QTransform::fromTranslate(20 - r.x, 20 - r.y));
                    paintText(p, t, *info);
                }
                const std::vector<uint8_t> px = read(l, {r.x - 20, r.y - 20, im.width(), im.height()});
                int most = 0, off = 0, crossed = 0;
                for (int y = 20; y < 20 + r.h; ++y) // le calque s'arrête à l'encre qu'il attend, la référence non
                    for (int x = 20 * 4; x < (20 + r.w) * 4; ++x)
                        if (const int d = std::abs(im.constScanLine(y)[x] - px[(size_t(y) * im.width()) * 4 + x])) most = std::max(most, d), ++off, crossed += d > 6;
                QVERIFY2(most <= 32 && crossed <= 32 && off < 200, qPrintable(QStringLiteral("%1, essai %2 : %3 valeurs, écart %4").arg(family).arg(kind).arg(off).arg(most)));
                ++checked;
            }
        QVERIFY(checked > 6);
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

    // Une frappe dans un long texte ne redessine que ce qui change
    void typingRedrawsItsPlace467()
    {
        MainWindow w;
        CanvasWidget* c = opened(w, 2000, 1500);
        QVERIFY(c);
        Session* s = c->session();
        img::TextContent t;
        t.text = "Un\nDeux\nTrois";
        t.size = 200;
        t.m = {1, 0, 0, 1, 100, 300};
        const int at = s->newTextLayer(t);
        s->commit(QStringLiteral("Texte"));
        const img::TileBuffer before = s->doc().layer(at).pixels;
        QRect changed;
        connect(s, &Session::pixelsChanged, this, [&](QRect r) { changed |= r; });
        t.text += "s";
        s->setLayerText(at, t);
        QVERIFY(!changed.isEmpty() && changed.top() > 400 && changed.left() > 300);
        // Ce qui n'est pas annoncé n'a pas changé
        const img::Layer& l = s->doc().layer(at);
        img::Layer drawn;
        drawn.text = l.text;
        QVERIFY(renderTextLayer(drawn));
        QCOMPARE(read(l, {0, 0, 2000, 1500}), read(drawn, {0, 0, 2000, 1500}));
        img::Layer was;
        was.pixels = before;
        std::vector<uint8_t> a = read(was, {0, 0, 2000, 1500});
        const std::vector<uint8_t> b = read(l, {0, 0, 2000, 1500});
        for (int y = changed.top(); y <= changed.bottom(); ++y)
            for (int x = changed.left(); x <= changed.right(); ++x) std::copy_n(&b[(size_t(y) * 2000 + x) * 4], 4, &a[(size_t(y) * 2000 + x) * 4]);
        QCOMPARE(a, b);
        s->setUnsaved(false);
    }

    // Un cran de molette sur le corps part de la taille écrite : depuis 100 pt, la plus proche de la liste, 72 pt
    void sizeWheelFollowsValue467()
    {
        MainWindow w;
        CanvasWidget* c = opened(w, 600, 400);
        QVERIFY(c);
        Session* s = c->session();
        w.setTool(Tool::Type);
        img::TextContent t;
        t.text = "Corps";
        t.size = 100;
        t.m = {1, 0, 0, 1, 50, 200};
        const int at = s->newTextLayer(t);
        s->commit(QStringLiteral("Texte"));
        s->setActiveLayer(at);
        QTest::qWait(50);
        QComboBox* size = nullptr;
        for (QComboBox* b : w.findChildren<QComboBox*>(QStringLiteral("textSize")))
            if (b->isVisible()) size = b;
        QVERIFY(size);
        QTRY_COMPARE(size->currentText(), QStringLiteral("100 pt"));
        const auto turn = [&](int notches) {
            const QPointF p = size->rect().center();
            QWheelEvent e(p, size->mapToGlobal(p), {}, {0, notches * 120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(size, &e);
            return s->doc().layer(at).text->size;
        };
        QCOMPARE(turn(-1), 100.f);
        QCOMPARE(turn(1), 72.f);
        QCOMPARE(turn(1), 60.f);
        QCOMPARE(turn(-1), 72.f);
        size->setEditText(QStringLiteral("33 pt"));
        emit size->lineEdit()->editingFinished();
        QCOMPARE(turn(-1), 36.f);
        s->setUnsaved(false);
    }

    // Échelle basée sur le contenu : une fois la boîte au repos, l'aperçu passe de 256 pixels de côté à une taille qui montre les
    // coutures de la validation
    void contentAwareScalePreviewRefines467()
    {
        MainWindow w;
        CanvasWidget* c = opened(w, 760, 420);
        QVERIFY(c);
        Session* s = c->session();
        const int at = s->doc().activeOrNone() >= 0 && s->doc().activeLayer() ? s->doc().activeOrNone() : s->doc().addLayer("Photo");
        QImage photo(760, 420, QImage::Format_RGBA8888_Premultiplied);
        {
            QPainter p(&photo);
            QLinearGradient sky(0, 0, 0, 420);
            sky.setColorAt(0, QColor(70, 120, 200));
            sky.setColorAt(1, QColor(210, 220, 230));
            p.fillRect(photo.rect(), sky);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(QColor(60, 40, 30), 5));
            for (int x = 30; x < 760; x += 90) p.drawLine(x, 60, x + 25, 400);
            p.setBrush(QColor(200, 60, 40));
            p.drawEllipse(300, 120, 150, 180);
        }
        s->doc().layer(at).pixels.writeRect({0, 0, 760, 420}, photo.constBits(), photo.bytesPerLine());
        s->setActiveLayer(at);
        s->notifyPixels(QRect(0, 0, 760, 420));
        s->commit(QStringLiteral("Photo"));
        c->zoomTo(1, QPointF(c->rect().center()));
        QVERIFY(c->beginContentAwareScale());
        w.tools().transform.scaleX = 0.7;
        emit c->transformChanged();
        c->update();
        const auto seen = [&] {
            const QRect view(c->fromDoc({130, 20}).toPoint(), c->fromDoc({600, 400}).toPoint());
            return c->grab(view.intersected(c->rect())).toImage().convertToFormat(QImage::Format_RGB32);
        };
        const auto gap = [](const QImage& a, const QImage& b) {
            double sum = 0;
            for (int y = 0; y < a.height(); ++y)
                for (int x = 0; x < a.width() * 4; ++x) sum += std::abs(a.constScanLine(y)[x] - b.constScanLine(y)[x]);
            return sum / a.width() / a.height();
        };
        const QImage rough = seen();
        QImage fine = rough;
        QTRY_VERIFY_WITH_TIMEOUT((fine = seen()) != rough, 20000);
        QTest::qWait(300);
        fine = seen();
        QVERIFY(c->commitTransform());
        QTRY_VERIFY(!c->isTransforming());
        QTest::qWait(300);
        const QImage done = seen();
        QCOMPARE(fine.size(), done.size());
        qInfo("écart avec la validation : %g puis %g", gap(rough, done), gap(fine, done));
        QVERIFY(gap(fine, done) < gap(rough, done) / 4);
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest467ObjetsA> registered;
#include "test_467_objetsa.moc"

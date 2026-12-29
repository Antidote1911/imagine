#include "common.h"

#include "core/colormanage.h"
#include "core/colormode.h"
#include "core/nativepixels.h"
#include "core/renderart.h"
#include "mainwindow_p.h"
#include "toolpresets.h"

class UiTest418Peinture : public UiTests {
    Q_OBJECT

    static bool convert(Session* s, img::ColorMode mode, img::SampleType sample)
    {
        img::Document& d = s->doc();
        if (sample != img::SampleType::U8 && !img::convertDepth(d, sample, false, "Fond", "Fond")) return false;
        if (mode != img::ColorMode::Rgb && !img::convertMode(d, mode, false, "Fond")) return false;
        s->commit(QStringLiteral("Mode"));
        return true;
    }

private slots:
    // Une couleur peinte sur un ton direct ou une encre y met le gris de l'espace de travail, ou les poids du RVB dans un
    // document RVB, avec chaque outil (PhotoCraft #28467)
    void inkTakesTheWorkingGray()
    {
        const auto settings = img::colorSettings();
        const auto restore = qScopeGuard([&] { img::colorSettings() = settings; });
        const QColor colors[] = {{220, 30, 30}, {0, 200, 0}, {0, 0, 255}, {30, 120, 200}, {128, 128, 128}};
        const std::array gamma{114., 171., 71., 115., 127.}, dots{92., 153., 51., 93., 105.}, rgb{87., 118., 28., 102., 128.};
        const std::array deep{29226 / 257., 43887 / 257., 18318 / 257., 29476 / 257., 32638 / 257.};
        using enum img::ColorMode;
        using enum img::SampleType;
        struct Case {
            img::ColorMode mode;
            img::SampleType sample;
            const char* space;
            std::array<double, 5> want;
        };
        const char *g22 = "gray-gamma-2.2", *dot = "dot-gain-20-compat";
        for (const Case& k : {Case{Rgb, U8, g22, rgb}, Case{Multichannel, U8, g22, gamma}, Case{Multichannel, U8, dot, dots}, Case{Multichannel, U16, g22, deep},
                              Case{Cmyk, U8, g22, gamma}, Case{Lab, U8, dot, dots}, Case{Grayscale, U8, g22, gamma}, Case{Grayscale, U8, dot, dots}}) {
            img::colorSettings() = settings;
            MainWindow w;
            w.resize(1200, 800);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            CanvasWidget* canvas = w.newDocument(60, 60, true);
            QTRY_VERIFY(canvas->width() > 50);
            Session* s = canvas->session();
            QVERIFY(convert(s, k.mode == Multichannel ? Rgb : k.mode, k.sample));
            if (k.mode == Multichannel) {
                w.command(QStringLiteral("image.mode.multichannel"))->trigger();
                QCOMPARE(s->doc().color.format.mode, Multichannel);
            } else {
                QVERIFY(s->newChannel(QStringLiteral("Encre")));
                s->doc().channels[0].spot = true;
            }
            s->selectChannel(img::alphaBase(s->doc()), false);
            QVERIFY(s->spotTarget());
            img::colorSettings().gray = k.space;
            const auto tone = [&] {
                const auto& pixels = s->doc().channels[0].plane.pixels;
                if (const auto c = pixels.color()) {
                    std::array<float, 5> v{};
                    img::readNative(pixels, *c, {30, 30, 1, 1}, v.data());
                    return 255 - 255. * v[0];
                }
                return 255. - s->doc().channels[0].plane.value(30, 30);
            };
            for (size_t i = 0; i < std::size(colors); ++i) {
                w.tools().foreground = w.tools().background = colors[i];
                const auto click = [&](Tool tool) {
                    w.setTool(tool);
                    w.tools().foreground = w.tools().background = colors[i];
                    img::BrushSettings& b = tool == Tool::Eraser ? w.tools().eraser : tool == Tool::Pencil ? w.tools().pencil : w.tools().brush;
                    b = img::BrushSettings{.size = 21, .hardness = 1};
                    b.smoothing.amount = 0;
                    QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({30.5, 30.5}).toPoint());
                };
                const std::pair<const char*, std::function<void()>> steps[] = {
                    {"pinceau", [&] { click(Tool::Brush); }},
                    {"crayon", [&] { click(Tool::Pencil); }},
                    {"gomme", [&] { click(Tool::Eraser); }},
                    {"remplir", [&] { s->fill(toToolColor(colors[i]), {}, QStringLiteral("Remplir")); }},
                    {"pot", [&] { s->bucketFill({30, 30}, toToolColor(colors[i]), 32, true, false, false, {}); }},
                    {"effacer", [&] {
                         s->selectAll();
                         s->clearSelected(QStringLiteral("Effacer"), toToolColor(colors[i]));
                         s->deselect();
                     }}};
                for (const auto& [name, run] : steps) {
                    s->fill(toToolColor(Qt::white), {}, QStringLiteral("Blanc"));
                    QVERIFY(tone() > 254);
                    run();
                    QVERIFY2(std::abs(tone() - k.want[i]) <= 1.1, qPrintable(QStringLiteral("mode %1, %2 bits %3, %4, couleur %5 : %6 au lieu de %7")
                                                                               .arg(int(k.mode)).arg(k.sample == U8 ? 8 : 16).arg(QLatin1String(k.space), QLatin1String(name))
                                                                               .arg(i).arg(tone()).arg(k.want[i])));
                }
            }
            s->markSaved({});
        }
    }

    // La Gomme sur toutes les encres suit aussi l'espace de gris (PhotoCraft #28467)
    void eraserOnEveryInkFollowsTheGray()
    {
        const auto settings = img::colorSettings();
        const auto restore = qScopeGuard([&] { img::colorSettings() = settings; });
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 60, true);
        Session* s = canvas->session();
        w.command(QStringLiteral("image.mode.multichannel"))->trigger();
        QVERIFY(s->allInks());
        img::colorSettings().gray = "gray-gamma-2.2";
        w.setTool(Tool::Eraser);
        w.tools().eraser = {.size = 21, .hardness = 1};
        w.tools().background = QColor(220, 30, 30);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({30.5, 30.5}).toPoint());
        for (int k = 0; k < 3; ++k) QVERIFY2(std::abs(255 - s->doc().channels[size_t(k)].plane.value(30, 30) - 114) <= 1, qPrintable(QString::number(k)));
        s->markSaved({});
    }

    // Crayon en Produit : une seule couche et l'image entière d'un document CMJN ou Lab se mélangent aussi en valeurs du
    // document (PhotoCraft #32735)
    void pencilMultipliesStoredValues()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        using enum img::ColorMode;
        using enum img::SampleType;
        const QColor warm(200, 100, 50), red(220, 30, 30);
        struct Case {
            img::ColorMode mode;
            img::SampleType sample;
            QColor fill, color;
            int target; // -1 : l'image
            int clicks;
            std::vector<double> want; // sur 255 ; vide : le produit par ce que pose un clic en Normal
            double tolerance;
        };
        const double ab = 255 / 65280.; // a et b comptent jusqu'à 65280 en 16 bits
        for (const Case& k : {Case{Lab, U8, warm, red, 0, 1, {47}, 2}, Case{Lab, U8, warm, red, 1, 1, {57}, 2}, Case{Lab, U8, warm, red, 2, 1, {59}, 2},
                              Case{Lab, U16, warm, red, 0, 1, {12124 / 257.}, .2}, Case{Lab, U16, warm, red, 1, 1, {14516 * ab}, .5}, Case{Lab, U16, warm, red, 2, 1, {15220 * ab}, .5},
                              Case{Lab, U8, warm, red, -1, 1, {67, 215, 208}, 2}, Case{Lab, U16, warm, red, -1, 1, {17118 / 257., 54969 / 257., 53157 / 257.}, 1.5},
                              Case{Cmyk, U8, warm, red, 0, 2, {}, 1.5}, Case{Cmyk, U16, warm, red, 0, 2, {}, 1.5}, Case{Cmyk, U8, warm, red, -1, 2, {}, 1.5},
                              Case{Cmyk, U16, warm, red, -1, 2, {}, 1.5}, Case{Lab, U16, QColor(128, 128, 128), QColor(0, 0, 0), -1, 10, {0, 128, 128}, .1},
                              Case{Lab, U16, QColor(128, 128, 128), QColor(Qt::white), -1, 10, {-1, 128, 128}, .1}}) {
            CanvasWidget* canvas = w.newDocument(40, 40, true);
            QTRY_VERIFY(canvas->width() > 50);
            Session* s = canvas->session();
            img::Document& d = s->doc();
            QVERIFY(convert(s, k.mode, k.sample));
            const auto now = [&] {
                std::array<float, 5> v{};
                img::readNative(d.layer(0).pixels, d.color, {20, 20, 1, 1}, v.data());
                return v;
            };
            const auto put = [&](const QColor& c) {
                s->selectChannel(-1, false);
                s->fill(s->docColor(toToolColor(c)), {}, QStringLiteral("Remplir"));
                if (k.target >= 0) s->selectChannel(k.target, false);
                return now();
            };
            const auto click = [&](img::BlendMode mode) {
                w.setTool(Tool::Pencil);
                w.tools().pencil = {.size = 9, .hardness = 1};
                w.tools().pencil.smoothing.amount = 0;
                w.tools().pencil.mode = mode;
                w.tools().foreground = k.color;
                QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({20.5, 20.5}).toPoint());
            };
            put(k.fill);
            click(img::BlendMode::Normal);
            const auto color = now(), was = put(k.fill);
            for (int i = 0; i < k.clicks; ++i) click(img::BlendMode::Multiply);
            const auto after = now();
            for (int c = 0; c < d.color.format.colors(); ++c) {
                const auto at = static_cast<size_t>(c);
                if (k.target >= 0 && c != k.target) {
                    QCOMPARE(after[at], was[at]);
                    continue;
                }
                const double want = k.want.empty() ? 255 * (1 - (1 - was[at]) * std::pow(1 - color[at], k.clicks)) : k.want[k.target >= 0 ? 0 : at];
                if (want < 0) continue;
                QVERIFY2(std::abs(after[at] * 255 - want) <= k.tolerance, qPrintable(QStringLiteral("mode %1, %2 bits, cible %3, couche %4 : %5 au lieu de %6")
                                                                                        .arg(int(k.mode)).arg(k.sample == U8 ? 8 : 16).arg(k.target).arg(c).arg(after[at] * 255).arg(want)));
            }
            s->markSaved({});
        }
        w.tools().pencil.mode = img::BlendMode::Normal;
    }

    // Pinceau de réglage : le masque d'un calque de réglage masqué ne se peint pas, avec ou sans « Choisir un objet »
    // (PhotoCraft #31672)
    void adjustmentBrushRefusesAHiddenLayer()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(80, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        w.setTool(Tool::AdjustmentBrush);
        w.tools().adjustmentBrush.brush.size = 9;
        w.tools().adjustmentBrush.brush.hardness = 1;
        const auto choose = qScopeGuard([&] { w.tools().adjustmentBrush.chooseObject = false; });
        const auto click = [&](double x, Qt::KeyboardModifiers mods = {}) { QTest::mouseClick(canvas, Qt::LeftButton, mods, canvas->fromDoc({x, 30}).toPoint()); };
        w.tools().adjustmentBrush.chooseObject = false;
        click(20);
        QCOMPARE(d.layerCount(), 2);
        const int own = d.active();
        QVERIFY(d.layer(own).adjustment && d.layer(own).mask->value(20, 30) > 250);
        s->setLayerVisible(own, false);
        const int step = s->history().index();
        QSignalSpy refused(canvas, &CanvasWidget::refused);
        for (const bool object : {false, true}) {
            w.tools().adjustmentBrush.chooseObject = object;
            click(60);
            QCOMPARE(refused.count(), object ? 2 : 1);
            QVERIFY(refused.last()[0].toString().contains(QStringLiteral("masqué")));
            QCOMPARE(d.layerCount(), 2);
            QCOMPARE(s->history().index(), step);
            QCOMPARE(int(d.layer(own).mask->value(60, 30)), 0);
        }
        click(20, Qt::AltModifier); // prélève seulement : le blanc du masque
        QCOMPARE(refused.count(), 2);
        w.tools().adjustmentBrush.chooseObject = false;
        s->setLayerVisible(own, true);
        click(60);
        QVERIFY(d.layer(own).mask->value(60, 30) > 250);
        s->markSaved({});
    }

    // L'outil prédéfini choisi quitte la bibliothèque : plus rien n'est choisi et la corbeille se grise (PhotoCraft #32217)
    void goneToolPresetIsNoLongerChosen()
    {
        MainWindow w;
        auto& lib = ToolPresetLibrary::instance();
        const auto initial = lib.presets();
        const auto restore = qScopeGuard([&] {
            while (!lib.presets().empty()) lib.remove(0);
            for (const auto& p : initial) lib.add(p);
        });
        ToolState& tools = w.tools();
        ToolPresetList list(&tools, false);
        list.currentOnly()->setChecked(false);
        auto* trash = list.findChild<QToolButton*>(QStringLiteral("toolPresetDelete"));
        const auto choose = [&](const QString& name) {
            const auto at = std::ranges::find(lib.presets(), name, &ToolPreset::name);
            QVERIFY(at != lib.presets().end());
            tools.toolPreset = name;
            tools.toolPresetId = at->id;
            list.mark();
            QVERIFY(list.list()->currentItem());
            QVERIFY(trash->isEnabled());
        };
        lib.add({.name = QStringLiteral("Mon pinceau"), .tool = Tool::Brush});
        choose(QStringLiteral("Mon pinceau"));
        lib.add({.name = QStringLiteral("Un autre"), .tool = Tool::Brush});
        QCOMPARE(tools.toolPreset, QStringLiteral("Mon pinceau")); // un ajout le garde
        QVERIFY(trash->isEnabled());
        QString error;
        QVERIFY(lib.resetSet(ToolPresetLibrary::Mode::Replace, error, ToolPresetLibrary::Set::Defaults));
        QVERIFY(tools.toolPreset.isEmpty());
        QVERIFY(!list.list()->currentItem());
        QVERIFY(!trash->isEnabled());
    }

    // Flamme de bougie : une goutte qui s'effile le long de chaque sous-tracé, selon la largeur et non la longueur (PhotoCraft #30297)
    void candleTapersAlongThePath()
    {
        using namespace img::art;
        const auto draw = [](const FlameSpec& spec, const Polylines& paths) {
            img::Layer l;
            composite(l, flame(spec, paths), {0, 0, 400, 300}, nullptr);
            return l;
        };
        const auto width = [](const img::Layer& l, int x) {
            int n = 0;
            for (int y = 150; y < 300; ++y) n += l.pixelAt(x, y).a > 25;
            return n;
        };
        FlameSpec spec;
        spec.type = FlameType::CandleLight;
        const Polylines line{{{50, 250}, {350, 250}}};
        const img::Layer candle = draw(spec, line);
        QVERIFY(width(candle, 70) > width(candle, 200) && width(candle, 200) > width(candle, 310) && width(candle, 310) > 0);
        FlameSpec other = spec;
        other.length = 10;
        QVERIFY(flame(other, line) == flame(spec, line));
        other = spec;
        other.width = 80;
        QVERIFY(width(draw(other, line), 70) > width(candle, 70));
        for (const FlameStyle style : {FlameStyle::Violent, FlameStyle::Flat}) {
            other = spec;
            other.style = style;
            QVERIFY(!(flame(other, line) == flame(spec, line)));
        }
        // Un point seul monte tout droit ; chaque sous-tracé a sa bougie
        const img::Layer two = draw(spec, {{{20, 200}, {100, 200}}, {{150, 200}}});
        QVERIFY(two.pixelAt(60, 200).a > 0 && two.pixelAt(150, 190).a > 0);
        // Les coins d'un long tracé restent, et le travail reste borné
        other = spec;
        other.width = 4;
        other.turbulent = 0;
        img::Layer corner;
        composite(corner, flame(other, {{{0, 100}, {1006, 100}, {1006, 1100}}}), {1000, 90, 20, 20}, nullptr);
        QVERIFY(corner.pixelAt(1006, 99).a > 0);
        Polylines zigzag(1);
        for (int i = 0; i < 4096; ++i) zigzag[0].emplace_back(float(i * 2), i % 2 ? 513.f : 511.f);
        QVERIFY(flame(spec, zigzag).size() <= 160 + 128);
    }
};

static const UiTestsIn<UiTest418Peinture> registered;

#include "test_418_peinture.moc"

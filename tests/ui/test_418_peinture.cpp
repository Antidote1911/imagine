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

    // Gomme magique en 32 bits : niveaux en gamma 2,2 (RVB) ou linéaires (Niveaux de gris), distincts au-delà du blanc (PhotoCraft #18065, #20165)
    void magicEraserAboveWhite()
    {
        const auto erased = [](img::ColorMode mode, const std::vector<float>& values, int tolerance, bool allLayers) {
            const int n = static_cast<int>(values.size());
            img::Document doc(n, 1);
            doc.color.format = {mode, img::SampleType::F32};
            doc.addLayer("Image");
            img::Layer& layer = doc.layer(0);
            layer.pixels.setColor(std::make_shared<const img::DocumentColor>(doc.color));
            std::vector<float> px;
            for (const float v : values) {
                for (int c = 0; c < doc.color.format.colors(); ++c) px.push_back(v);
                px.push_back(1);
            }
            img::writeNative(layer.pixels, doc.color, {0, 0, n, 1}, px.data());
            Session s(std::move(doc), QStringLiteral("Image"));
            s.magicEraser({0, 0}, tolerance, false, false, allLayers, 100, {255, 255, 255, 255});
            QString out;
            for (int x = 0; x < n; ++x) out += s.doc().layer(0).pixels.pixel(x, 0).a < 128 ? QLatin1Char('1') : QLatin1Char('0');
            return out;
        };
        // RVB : 1 donne 255, 1,2 donne 277, 1,4 donne 297, 4 donne 479
        for (const bool all : {false, true}) QCOMPARE(erased(img::ColorMode::Rgb, {1.f, 1.2f, 1.4f, 4.f}, 32, all), QStringLiteral("1100"));
        // 0,2 donne 123 et 0,3 donne 148 : pris à 25, non à 24
        QCOMPARE(erased(img::ColorMode::Rgb, {0.2f, 0.3f}, 25, false), QStringLiteral("11"));
        QCOMPARE(erased(img::ColorMode::Rgb, {0.2f, 0.3f}, 24, false), QStringLiteral("10"));
        // Niveaux de gris : 1 donne 255, 1,1 donne 281, 1,2 donne 306 ; 0,2 et 0,3 sont à 26 niveaux (51 et 77)
        QCOMPARE(erased(img::ColorMode::Grayscale, {1.f, 1.1f, 1.2f}, 32, false), QStringLiteral("110"));
        QCOMPARE(erased(img::ColorMode::Grayscale, {0.2f, 0.3f}, 26, false), QStringLiteral("11"));
        QCOMPARE(erased(img::ColorMode::Grayscale, {0.2f, 0.3f}, 25, false), QStringLiteral("10"));
    }

    // Remplir en Couleurs indexées : l'entrée la plus proche de la table, chaque pixel rempli ou laissé, au seuil de 50 % (PhotoCraft #17472)
    void indexedFillStaysInTheTable()
    {
        const img::Rgba8 red{255, 0, 0, 255}, blue{0, 0, 255, 255}, white{255, 255, 255, 255}, black{0, 0, 0, 255}, gray{128, 128, 128, 255};
        const auto indexed = [&](bool withGray) {
            img::Document doc(64, 40);
            doc.addLayer("Image");
            std::vector<img::Rgba8> colors{red, white, black, blue};
            if (withGray) colors.push_back(gray);
            doc.layer(0).pixels.fillRect({0, 0, 64, 40}, blue);
            for (size_t i = 0; i < colors.size(); ++i) doc.layer(0).pixels.fillRect({static_cast<int>(i), 0, 1, 1}, colors[i]);
            img::IndexedOptions o;
            o.dither = img::DitherKind::None;
            o.palette = img::PaletteKind::Exact;
            if (!img::convertToIndexed(doc, o, "Index", "Fond")) doc = img::Document(1, 1);
            auto s = std::make_unique<Session>(std::move(doc), QStringLiteral("Image"));
            s->combineSelection(img::Mask::rect(64, 40, {10, 10, 40, 24}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
            return s;
        };
        const auto fill = [](Session& s, img::Rgba8 c, float opacity, img::BlendMode mode = img::BlendMode::Normal) {
            img::FillOptions o;
            o.opacity = opacity;
            o.mode = mode;
            s.fill(c, o, QStringLiteral("Remplir"));
        };
        for (const auto& [color, want] : {std::pair{red, red}, std::pair{img::Rgba8{51, 204, 102, 255}, black}, std::pair{img::Rgba8{140, 140, 140, 255}, white}}) {
            const auto s = indexed(false);
            QCOMPARE(s->doc().color.format.mode, img::ColorMode::Indexed);
            fill(*s, color, 1);
            const auto hex = [](img::Rgba8 c) { return QColor(c.r, c.g, c.b, c.a).name(QColor::HexArgb); };
            QCOMPARE(hex(s->doc().layer(0).pixels.pixel(20, 20)), hex(want));
            QCOMPARE(hex(s->doc().layer(0).pixels.pixel(5, 20)), hex(blue));
        }
        for (const auto& [opacity, want] : {std::pair{0.25f, blue}, std::pair{0.49f, blue}, std::pair{0.5f, white}, std::pair{0.75f, white}}) {
            const auto s = indexed(false);
            fill(*s, white, opacity);
            QVERIFY(s->doc().layer(0).pixels.pixel(20, 20) == want);
        }
        // Le bord progressif : rempli ou laissé, jamais le gris de la table
        const auto s = indexed(true);
        std::vector<uint8_t> ramp(64 * 40, 0);
        for (int y = 10; y < 34; ++y)
            for (int x = 10; x < 50; ++x) ramp[static_cast<size_t>(y) * 64 + x] = static_cast<uint8_t>(x < 30 ? (x - 10) * 13 : 255);
        const img::Mask where = img::Mask::fromBytes(64, 40, ramp.data(), 64);
        s->combineSelection(where, img::Mask::Op::Replace, QStringLiteral("Dégradé"));
        fill(*s, white, 1);
        int soft = 0;
        for (int x = 0; x < 64; ++x) {
            const uint8_t k = where.at(x, 20);
            soft += k > 0 && k < 255;
            QVERIFY(s->doc().layer(0).pixels.pixel(x, 20) == (k >= 128 ? white : blue));
        }
        QVERIFY(soft > 4);
        // Fondu : des pixels entiers de la couleur de la table
        const auto d = indexed(false);
        fill(*d, red, 0.5f, img::BlendMode::Dissolve);
        int painted = 0;
        for (int y = 10; y < 34; ++y)
            for (int x = 10; x < 50; ++x) {
                const img::Rgba8 p = d->doc().layer(0).pixels.pixel(x, y);
                QVERIFY(p == red || p == blue);
                painted += p == red;
            }
        QVERIFY(painted > 960 * 0.3 && painted < 960 * 0.7);
        // Un motif d'un autre mode est refusé, l'historique aussi (#17476)
        img::Pattern motif{"Motif", 1, 1, {255, 0, 0, 255}};
        const auto p = indexed(false);
        const int steps = p->history().count();
        QVERIFY(!p->fill({}, {}, QStringLiteral("Remplir"), &motif));
        QVERIFY(!p->fillHistoryUsable() && !p->fillHistory({}, QStringLiteral("Remplir")).isEmpty());
        QCOMPARE(p->history().count(), steps);
        motif.table = p->doc().color.table;
        QVERIFY(p->fill({}, {}, QStringLiteral("Remplir"), &motif));
        QVERIFY(p->doc().layer(0).pixels.pixel(20, 20) == red);
    }

    // Boîte Remplir : « Seuil » et les contenus grisés en Couleurs indexées et en Bitmap (PhotoCraft #17476)
    void fillDialogInFewColors()
    {
        for (const img::ColorMode mode : {img::ColorMode::Rgb, img::ColorMode::Indexed, img::ColorMode::Bitmap}) {
            MainWindow w;
            w.resize(1200, 800);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            CanvasWidget* canvas = w.newDocument(60, 60, true);
            Session* s = canvas->session();
            if (mode == img::ColorMode::Indexed) QVERIFY(img::convertToIndexed(s->doc(), img::IndexedOptions{}, "Index", "Fond"));
            if (mode == img::ColorMode::Bitmap) {
                QVERIFY(img::convertMode(s->doc(), img::ColorMode::Grayscale, false, "Fond"));
                img::convertToBitmap(s->doc(), img::BitmapScreen{}, "Fond");
            }
            s->commit(QStringLiteral("Mode"));
            QCOMPARE(s->doc().color.format.mode, mode);
            s->combineSelection(img::Mask::rect(60, 60, {10, 10, 30, 30}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
            bool seen = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                const auto close = qScopeGuard([dlg] { dlg->reject(); });
                const auto on = [dlg](const QString& label) {
                    for (auto* c : dlg->findChildren<QComboBox*>())
                        if (const int i = c->findText(label); i >= 0) return qobject_cast<QStandardItemModel*>(c->model())->item(i)->isEnabled();
                    return false;
                };
                const bool rgb = mode == img::ColorMode::Rgb;
                QCOMPARE(on(QStringLiteral("Seuil")), !rgb);
                QCOMPARE(on(QStringLiteral("Normal")), rgb);
                QCOMPARE(on(QStringLiteral("Contenu pris en compte")), rgb);
                QCOMPARE(on(QStringLiteral("Historique")), rgb);
                QCOMPARE(on(QStringLiteral("50 % gris")), mode != img::ColorMode::Bitmap);
                QVERIFY(on(QStringLiteral("Blanc")));
                seen = true;
            });
            w.command(QStringLiteral("edit.fill"))->trigger();
            QVERIFY(seen);
            s->markSaved({});
        }
    }

    // Barre d'options : la poignée la détache, la bande sous la barre de menus la reprend, et chaque espace de travail garde sa
    // place (PhotoCraft #19792, #31319, #32017)
    void optionsBarFloats()
    {
        const auto keys = {QStringLiteral("workspace/optionsPlace"), QStringLiteral("workspace/locked"), QStringLiteral("workspace/current")};
        QVariantMap kept;
        for (const auto& k : keys)
            if (QSettings().contains(k)) kept[k] = QSettings().value(k);
        for (const auto& k : keys) QSettings().remove(k);
        const auto restore = qScopeGuard([&] {
            for (const auto& k : keys) {
                if (kept.contains(k)) QSettings().setValue(k, kept[k]);
                else QSettings().remove(k);
            }
        });
        QPoint place;
        {
            MainWindow w;
            w.resize(1300, 800);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            CanvasWidget* canvas = w.newDocument(100, 80, true);
            auto* bar = w.findChild<QToolBar*>(QStringLiteral("options"));
            auto* grip = bar->findChild<QWidget*>(QStringLiteral("optionsGrip"));
            QVERIFY(bar && grip && grip->isVisible());
            const auto drag = [&](QPoint to) { // to : dans la fenêtre
                const QPoint held = grip->rect().center();
                QTest::mousePress(grip, Qt::LeftButton, {}, held);
                for (const QPoint& p : {grip->mapTo(&w, held) + QPoint(0, 24), to}) {
                    const QPoint global = w.mapToGlobal(p);
                    QMouseEvent move(QEvent::MouseMove, QPointF(grip->mapFromGlobal(global)), QPointF(global), Qt::NoButton, Qt::LeftButton, {});
                    QApplication::sendEvent(grip, &move);
                }
                const QPoint global = w.mapToGlobal(to);
                QMouseEvent release(QEvent::MouseButtonRelease, QPointF(grip->mapFromGlobal(global)), QPointF(global), Qt::LeftButton, Qt::NoButton, {});
                QApplication::sendEvent(grip, &release);
                QCoreApplication::processEvents();
            };
            const auto gripAt = [&] { return grip->mapTo(&w, grip->rect().center()); };
            const auto top = [&] { return canvas->mapTo(&w, QPoint()).y(); };
            const auto floats = [&] { return w.toolBarArea(bar) == Qt::NoToolBarArea; };
            const QRect docked = bar->geometry();
            const int documents = top();
            QVERIFY(!floats());
            drag({250, 600});
            QVERIFY(floats() && bar->isVisible());
            QVERIFY(top() <= documents - docked.height()); // la bande se ferme
            QVERIFY(std::abs(gripAt().x() - 250) <= 1 && std::abs(gripAt().y() - 600) <= 1);
            w.setTool(Tool::Brush); // sa largeur ne change pas
            const int width = bar->width();
            w.setTool(Tool::Move);
            QCOMPARE(bar->width(), width);
            drag({200, docked.center().y() + 1}); // une demi-barre plus bas : elle flotte encore
            QVERIFY(floats());
            const QPoint left = bar->pos();
            drag({200, docked.top() + docked.height() / 4});
            QVERIFY(!floats());
            QCOMPARE(bar->geometry(), docked);
            QCOMPARE(top(), documents);
            // Verrouiller l'espace de travail : ancrée, elle y reste ; flottante, elle bouge encore
            w.command(QStringLiteral("workspace.lock"))->trigger();
            QVERIFY(!grip->isEnabled());
            w.command(QStringLiteral("workspace.lock"))->trigger();
            drag({700, 500}); // elle s'arrête au bord de la fenêtre
            QCOMPARE(bar->geometry().right() + 1, w.width());
            QVERIFY(floats() && bar->pos() != left);
            w.command(QStringLiteral("workspace.lock"))->trigger();
            QVERIFY(grip->isEnabled());
            w.command(QStringLiteral("workspace.lock"))->trigger();
            place = bar->pos();
            // Un autre espace de travail a la sienne ; Réinitialiser ancre celle-ci
            w.command(QStringLiteral("window.workspace.coreTools"))->trigger();
            QVERIFY(!floats() && bar->isVisible());
            w.command(QStringLiteral("window.workspace.essentials"))->trigger();
            QVERIFY(floats());
            QCOMPARE(bar->pos(), place);
            // Fenêtre plus petite : elle reste dedans. Options, du menu Fenêtre, la cache et la rend au même endroit
            bar->toggleViewAction()->trigger();
            QVERIFY(!bar->isVisible());
            bar->toggleViewAction()->trigger();
            QVERIFY(bar->isVisible() && floats());
            QCOMPARE(bar->pos(), place);
            w.currentSession()->markSaved({});
        }
        MainWindow w; // une autre séance
        w.resize(1300, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* bar = w.findChild<QToolBar*>(QStringLiteral("options"));
        QCOMPARE(w.toolBarArea(bar), Qt::NoToolBarArea);
        QCOMPARE(bar->pos(), place);
        w.command(QStringLiteral("workspace.reset"))->trigger();
        QCOMPARE(w.toolBarArea(bar), Qt::TopToolBarArea);
    }
};

static const UiTestsIn<UiTest418Peinture> registered;

#include "test_418_peinture.moc"

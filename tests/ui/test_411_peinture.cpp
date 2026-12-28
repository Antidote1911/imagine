#include "common.h"

#include "cli/player.h"
#include "core/psd/descriptor.h"
#include "mainwindow_p.h"

class UiTest411Peinture : public UiTests {
    Q_OBJECT

    // Ouvre la boîte d'une commande et y agit ; acceptée ensuite, sauf si act l'a déjà fermée
    static bool dialog(MainWindow& w, const char* command, const std::function<void(QDialog*)>& act)
    {
        bool seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->accept(); });
            seen = true;
            act(dlg);
        });
        w.command(QLatin1String(command))->trigger();
        return seen;
    }
    static Session* striped(MainWindow& w)
    {
        Session* s = w.newDocument(80, 60, false)->session();
        for (int x = 0; x < 80; x += 2) s->doc().layer(0).pixels.fillRect({x, 0, 1, 60}, {uint8_t(x * 3), 40, uint8_t(255 - x), 255});
        s->commit(QStringLiteral("Rayures"));
        return s;
    }
    static std::vector<std::string> values(const char* id, const char* params)
    {
        const auto v = img::json::parse(params);
        return cli::stepFor(QLatin1String(id), *v).values;
    }
    static QStringList names(const Session& s)
    {
        QStringList out;
        for (const img::AlphaChannel& c : s.doc().channels) out << QString::fromStdString(c.name);
        return out;
    }
    static QStringList shown(const Session& s)
    {
        QStringList out;
        for (const img::AlphaChannel& c : s.doc().channels)
            if (c.visible) out << QString::fromStdString(c.name);
        return out;
    }
    static QString target(const Session& s)
    {
        const int k = s.alphaTarget();
        return k < 0 ? QString() : QString::fromStdString(s.doc().channels[static_cast<size_t>(k)].name);
    }
    static bool spot(Session& s, const char* name)
    {
        img::AlphaChannel ink;
        ink.name = name;
        return s.newSpotChannel(ink);
    }
    static int row(const Session& s, const char* name) { return img::alphaBase(s.doc()) + int(names(s).indexOf(QLatin1String(name))); }
    // Alpha 1 et Alpha 2, la composite pour cible
    static std::unique_ptr<Session> alphas()
    {
        img::Document doc(20, 20);
        doc.addLayer("Image");
        doc.layer(0).pixels.fillRect({0, 0, 20, 20}, {255, 255, 255, 255});
        auto s = std::make_unique<Session>(std::move(doc), QStringLiteral("Image"));
        s->newChannel(QString());
        s->newChannel(QString());
        s->selectChannel(-1, false);
        return s;
    }

private slots:
    // Halo, Fibres et Cisaillement s'ouvrent sur leur dernier passage : centre, motif et courbe (PhotoCraft #30718, #29846, #31935)
    void filtersReopenOnTheirLastRun()
    {
        MainWindow w;
        w.show();
        Session* s = striped(w);
        const auto text = [](QDialog* d, const char* name) {
            auto* l = d->findChild<QLineEdit*>(QLatin1String(name));
            return l ? l->text() : QString();
        };
        QVERIFY(dialog(w, "filter.render.lensFlare", [](QDialog* d) { d->findChild<QLineEdit*>(QStringLiteral("flarePosition"))->setText(QStringLiteral("[0.25,0.75]")); }));
        QString kept;
        QVERIFY(dialog(w, "filter.render.lensFlare", [&](QDialog* d) { kept = text(d, "flarePosition"), d->reject(); }));
        QCOMPARE(kept, QStringLiteral("[0.25,0.75]"));

        QVERIFY(dialog(w, "filter.distort.shear", [](QDialog* d) { d->findChild<QLineEdit*>(QStringLiteral("curveText"))->setText(QStringLiteral("0;0;0.5;0.4;1;0")); }));
        QVERIFY(dialog(w, "filter.distort.shear", [&](QDialog* d) { kept = text(d, "curveText"), d->reject(); }));
        QCOMPARE(kept, QStringLiteral("0;0;0.5;0.4;1;0"));

        const int before = s->history().index();
        QVERIFY(dialog(w, "filter.render.fibers", [](QDialog*) {}));
        s->finishLate();
        const QImage first = s->render();
        s->jumpTo(before);
        QVERIFY(dialog(w, "filter.render.fibers", [](QDialog*) {}));
        s->finishLate();
        QCOMPARE(s->render(), first);
        // Un clic sur Randomiser change le motif, et le nouveau se garde
        s->jumpTo(before);
        QVERIFY(dialog(w, "filter.render.fibers", [](QDialog* d) {
            for (auto* b : d->findChildren<QPushButton*>())
                if (b->text() == QStringLiteral("Randomiser")) b->click();
        }));
        s->finishLate();
        const QImage second = s->render();
        QVERIFY(second != first);
        s->jumpTo(before);
        QVERIFY(dialog(w, "filter.render.fibers", [](QDialog*) {}));
        s->finishLate();
        QCOMPARE(s->render(), second);
    }

    // Un réglage qu'un script ne dit pas garde celui du dernier passage (PhotoCraft #27341, #27718, #29822, #30880, #31661, #32176, #32465)
    void scriptedFiltersKeepTheirLastValues()
    {
        using V = std::vector<std::string>;
        QCOMPARE(values("filter.stylize.wind", R"({"direction":"fromLeft","seed":3})"), (V{"-", "-", "-", "-", "b:0", "b:1", "x:seed=3"}));
        QCOMPARE(values("filter.pixelate.crystallize", R"({"seed":3})"), (V{"-", "-", "-", "x:seed=3"}));
        const V tiles = values("filter.stylize.tiles", R"({"maxOffset":20,"seed":3})");
        QCOMPARE(int(tiles.size()), 8);
        QVERIFY(tiles[1] == "-" && tiles[2] == "s:20" && tiles[3] == "-");
        QVERIFY(values("filter.pixelate.colorHalftone", R"({"channel2":30})")[1] == "-");
        // Un autre filtre prend toujours sa valeur par défaut
        QCOMPARE(values("filter.noise.dustAndScratches", R"({"radius":4})"), (V{"-", "s:4", "-", "s:0", "-"}));
        // Accentuation : un nombre hors de sa plage est ramené à son bord (PhotoCraft #32368)
        QCOMPARE(QString::fromStdString(values("filter.sharpen.unsharpMask", R"({"amount":900,"radius":0,"threshold":999})")[1]), QStringLiteral("s:500"));
    }

    // Onde : une borne modifiée emmène l'autre (PhotoCraft #32444)
    void waveLimitsFollow()
    {
        MainWindow w;
        w.show();
        striped(w);
        QVERIFY(dialog(w, "filter.distort.wave", [](QDialog* d) {
            d->activateWindow();
            const auto prefixed = [d](const QString& p) {
                QList<QSpinBox*> out;
                for (auto* f : d->findChildren<QSpinBox*>())
                    if (f->prefix() == p) out << f;
                return out;
            };
            const auto low = prefixed(QStringLiteral("Min. ")), high = prefixed(QStringLiteral("Max. "));
            QCOMPARE(int(low.size()), 2);
            QCOMPARE(int(high.size()), 2);
            const auto type = [](QSpinBox* f, const char* digits) {
                f->setFocus();
                QTRY_VERIFY(f->hasFocus());
                f->selectAll();
                QTest::keyClicks(f, QLatin1String(digits));
                QTest::keyClick(f, Qt::Key_Tab);
            };
            for (int k = 0; k < 2; ++k) {
                QSpinBox *min = low[k], *max = high[k];
                min->setValue(10), max->setValue(50);
                type(min, "300");
                QCOMPARE(max->value(), 301);
                type(max, "100");
                QCOMPARE(min->value(), 99);
                type(min, "100"); // égales : rien ne bouge
                QCOMPARE(max->value(), 100);
                min->stepBy(1);
                QCOMPARE(max->value(), 102);
                type(max, "200"); // « 2 », « 20 » : la frappe en cours n'emmène rien
                QCOMPARE(min->value(), 101);
            }
            d->reject();
        }));
    }

    // Ondulation : une quantité hors plage prend la plus proche, et l'alerte le dit (PhotoCraft #31807)
    void rippleRangeAlert()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        striped(w);
        QString title;
        double held = 0;
        QVERIFY(dialog(w, "filter.distort.ripple", [&](QDialog* d) {
            const auto close = qScopeGuard([d] { d->reject(); });
            auto* amount = d->findChildren<QDoubleSpinBox*>().first();
            d->activateWindow();
            amount->setFocus();
            QTRY_VERIFY(amount->hasFocus());
            amount->selectAll();
            QTest::keyClicks(amount, QStringLiteral("2000"));
            QTest::keyClick(amount, Qt::Key_Tab);
            QMessageBox* box = nullptr;
            QTRY_VERIFY((box = d->findChild<QMessageBox*>(QStringLiteral("rangeAlert"))));
            title = box->windowTitle();
            held = amount->value();
            box->close();
        }));
        QCOMPARE(title, QStringLiteral("Ondulation"));
        QCOMPARE(held, 999.0);
    }

    // Correspondance de la couleur, Luminance seule (PhotoCraft #25758) : une couleur garde sa teinte ; le Fondu n'y change rien
    void matchColorLuminanceAlone()
    {
        const auto run = [](img::Rgba8 c, float luminance, float fade = 0) {
            img::Layer l;
            l.pixels.fillRect({0, 0, 4, 4}, c);
            img::LabStats stats = *img::labStats(l, {0, 0, 4, 4}, nullptr);
            stats.rgb8 = true;
            img::matchColor(l, {0, 0, 4, 4}, stats, std::nullopt, {.luminance = luminance, .fade = fade}, {});
            return l.pixelAt(1, 1);
        };
        const img::Rgba8 red = run({255, 0, 0, 255}, 50);
        QVERIFY2(std::abs(red.r - 214) <= 2 && red.g == 0 && red.b == 0, qPrintable(QString::number(red.r)));
        const img::Rgba8 dark = run({128, 128, 128, 255}, 50), light = run({128, 128, 128, 255}, 150);
        QVERIFY(std::abs(dark.r - 106) <= 2 && std::abs(dark.r - dark.b) <= 1);
        QVERIFY(std::abs(light.r - 143) <= 2);
        QVERIFY(run({128, 128, 128, 255}, 50, 100) == dark);
    }

    // Antipoussière garde l'alpha ; les pixels transparents restent et ne comptent pas (PhotoCraft #29531)
    void dustKeepsAlpha()
    {
        constexpr int W = 9, H = 7;
        img::FloatImage px(size_t(W * H * 4), 0.f);
        const auto put = [&](int x, int y, std::array<float, 4> c) { std::copy(c.begin(), c.end(), px.begin() + (y * W + x) * 4); };
        const auto at = [&](const img::FloatImage& p, int x, int y) {
            std::array<float, 4> c{};
            std::copy_n(p.begin() + (y * W + x) * 4, 4, c.begin());
            return c;
        };
        using C = std::array<float, 4>;
        put(1, 1, C{0, 1, 0, 1}), put(2, 2, C{0, 0, 1, 1}), put(3, 1, C{0, 1, 0, 1}); // le bleu a deux voisins verts
        for (int y = 3; y < 7; ++y)
            for (int x = 5; x < 9; ++x) put(x, y, C{0, 0, 1, 0.5f});
        put(6, 5, C{1, 1, 0, 0.75f});
        put(8, 0, C{0.25f, 0.5f, 0.75f, 0.3f}); // seul
        const img::FloatImage was = px;
        img::median(px, W, H, 1, 0);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                QCOMPARE(at(px, x, y)[3], at(was, x, y)[3]);
                if (at(was, x, y)[3] == 0) QVERIFY(at(px, x, y) == at(was, x, y));
            }
        QVERIFY(at(px, 1, 1) == at(was, 1, 1) && at(px, 8, 0) == at(was, 8, 0));
        QVERIFY(at(px, 2, 2) == (C{0, 1, 0, 1}));
        QVERIFY(at(px, 6, 5) == (C{0, 0, 1, 0.75f}));
        // Un alpha qui n'est pas un nombre : le pixel seul garde sa couleur
        img::FloatImage lone(size_t(W * H * 4), 0.f);
        const C bad{0.25f, 0.5f, 0.75f, std::numeric_limits<float>::quiet_NaN()};
        std::copy(bad.begin(), bad.end(), lone.begin() + (3 * W + 4) * 4);
        img::median(lone, W, H, 2, 0);
        QVERIFY(std::equal(bad.begin(), bad.begin() + 3, lone.begin() + (3 * W + 4) * 4));
        QVERIFY(at(lone, 5, 3) == C{});
    }

    // Peinture à l'huile : l'Échelle ne change que le relief, plus gros et à peu près aussi fort (PhotoCraft #31304)
    void oilScaleIsTheRelief()
    {
        constexpr int W = 120, H = 90;
        const auto painted = [](float scale, bool lighting, bool flat) {
            img::FloatImage px(size_t(W * H * 4), 1.f);
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    float* p = &px[size_t(y * W + x) * 4];
                    p[0] = flat ? .5f : float((x / 8 + y / 8) % 2) * .7f, p[1] = flat ? .5f : std::sin(float(x) * .31f + float(y) * .17f) * .5f + .5f, p[2] = flat ? .5f : float(y) / H;
                }
            img::oilPaint(px, W, H, 0, 0, {.stylization = 4, .cleanliness = 2.3f, .scale = scale, .bristleDetail = 10, .lighting = lighting, .angle = -60, .shine = 1.3f});
            return px;
        };
        QVERIFY(painted(0.1f, false, false) == painted(10, false, false));
        std::vector<double> coarse, spread;
        for (const float scale : {0.1f, 0.8f, 3.f, 10.f}) {
            const img::FloatImage px = painted(scale, true, true);
            const auto at = [&](int x, int y) { return double(px[size_t(y * W + x) * 4]); };
            double mean = 0, var = 0, step = 0;
            int n = 0;
            for (int y = 20; y < H - 20; ++y)
                for (int x = 20; x < W - 20; ++x, ++n) mean += at(x, y);
            mean /= n;
            for (int y = 20; y < H - 20; ++y)
                for (int x = 20; x < W - 20; ++x) {
                    var += std::pow(at(x, y) - mean, 2);
                    step += (std::pow(at(x + 1, y) - at(x, y), 2) + std::pow(at(x, y + 1) - at(x, y), 2)) / 2;
                }
            spread.push_back(std::sqrt(var / n));
            coarse.push_back(std::sqrt(step / var));
        }
        for (size_t i = 1; i < 4; ++i) QVERIFY2(coarse[i] < coarse[i - 1], qPrintable(QString::number(i)));
        for (const double v : spread) QVERIFY2(v > spread[1] * .5 && v < spread[1] * 1.6, qPrintable(QString::number(v / spread[1])));
    }

    // PFM : la lumière linéaire, quel que soit le profil ; pas de transparence (PhotoCraft)
    void pfmIsLinearAndOpaque()
    {
        for (const bool gray : {false, true}) {
            img::FlatImage image;
            QVERIFY(image.allocate(2, 1, {gray ? img::ColorMode::Grayscale : img::ColorMode::Rgb, img::SampleType::F32}));
            const int alpha = image.format.colors();
            for (size_t i = 0; i < 2; ++i) {
                for (int c = 0; c < alpha; ++c) img::writeSample(image.at(i), img::SampleType::F32, c, 0.25f);
                img::writeSample(image.at(i), img::SampleType::F32, alpha, i ? 0.5f : 1.f);
            }
            image.alpha = true;
            auto doc = img::documentFromFlat(image, "Image", "Image");
            QString why;
            QStringList notes;
            const QByteArray b = imageio::write(doc, QStringLiteral("pfm"), {}, why, &notes);
            QVERIFY2(!b.isEmpty(), qPrintable(why));
            img::FlatImage back;
            std::string err;
            QVERIFY2(img::decodeRasterFile(img::RasterFormat::Netpbm, {b.begin(), b.end()}, back, err), err.c_str());
            QVERIFY(std::abs(img::readSample(back.at(0), img::SampleType::F32, 0) - 0.25f) < 1e-5f);
            // Une couleur se pose sur du blanc ; un gris garde sa valeur
            QVERIFY(std::abs(img::readSample(back.at(1), img::SampleType::F32, 0) - (gray ? 0.25f : 0.625f)) < 1e-4f);
        }
    }

    // Une étape Flamme d'un fichier .atn devient Rendu › Flamme, et se réécrit telle quelle (PhotoCraft #30317)
    void flameStepFromAtn()
    {
        static const QString kText = QStringLiteral("({mFlameType:2, lines:10, quality:2, randShape:false, arrange:1, fLength1:100, width:70, interval:30, adjustInterval:true, angle:-90, shape:3, "
                                                    "turbulent:15, customFlameColor:true, jag:0, opacity:25, alignment:30, style:0, randHeight:false, flameColor:[1, 0.43137254901961, 0.10980392156863]})");
        using V = img::psd::Value;
        const auto loaded = [](const QString& text, double opacity, std::string* raw) {
            img::psd::Descriptor d;
            d.with("Usng", V::enumeration("FlCn", "Ptrn")).with("Opct", V::unit("#Prc", opacity)).with("Md  ", V::enumeration("BlnM", "normal"));
            d.with("decoScriptFile", V::str("C:\\introuvable\\Flame.jsx")).with("decoScriptParameters", V::str(text.toStdString()));
            img::psd::Writer w;
            for (int b : {0, 1, 0, 0}) w.u8(uint8_t(b));
            w.tag("TEXT");
            const auto name = [&](std::string_view s) {
                w.u32(uint32_t(s.size()));
                w.bytes({reinterpret_cast<const uint8_t*>(s.data()), s.size()});
            };
            name("decoRenderFlame");
            name("Flame");
            w.i32(-1);
            img::psd::writeDescriptor(w, d);
            img::ActionStep step;
            step.command = img::kActionPhotoshopStep;
            step.photoshop = img::base64Encode(w.out);
            img::ActionSet set;
            set.name = "Lot";
            set.actions.push_back({});
            set.actions[0].name = "Flamme";
            set.actions[0].steps.push_back(step);
            img::atn::Report out, in;
            const auto sets = img::atn::read(img::atn::write({set}, out), in);
            if (sets.empty() || sets[0].actions.empty() || sets[0].actions[0].steps.empty()) return img::ActionStep{};
            const img::ActionStep read = sets[0].actions[0].steps[0];
            if (raw) { // réécrite, elle se relit pareille
                const auto again = img::atn::read(img::atn::write(sets, out), in);
                *raw = !again.empty() && again[0].actions[0].steps[0].photoshop == read.photoshop && out.own.empty() ? "pareille" : "autre";
            }
            return read;
        };
        std::string raw;
        const img::ActionStep step = loaded(kText, 100, &raw);
        QCOMPARE(step.command, std::string("filter.render.flame"));
        QCOMPARE(raw, std::string("pareille"));
        QVERIFY(step.hasDialog && step.values.size() == 1);
        const QJsonObject o = QJsonDocument::fromJson(QByteArray::fromStdString(step.values[0].substr(2))).object();
        QCOMPARE(o.value(QStringLiteral("flameType")).toInt(), int(img::art::FlameType::MultipleOneDirection));
        QCOMPARE(o.value(QStringLiteral("flameLength")).toDouble(), 100.0);
        QCOMPARE(o.value(QStringLiteral("flameAngle")).toDouble(), -90.0);
        QCOMPARE(o.value(QStringLiteral("flameShape")).toInt(), 3);
        QCOMPARE(o.value(QStringLiteral("flameColor")).toString(), QStringLiteral("#ffff6e1c"));
        // La boîte les prend
        MainWindow w;
        w.show();
        striped(w);
        double length = 0, angle = 0;
        QVERIFY(dialog(w, "filter.render.flame", [&](QDialog* d) {
            ActionsPanel::applyDialog(d, step.values);
            length = d->findChild<QDoubleSpinBox*>(QStringLiteral("flameLength"))->value();
            angle = d->findChild<QDoubleSpinBox*>(QStringLiteral("flameAngle"))->value();
            d->reject();
        }));
        QCOMPARE(length, 100.0);
        QCOMPARE(angle, -90.0);
        // Tout autre texte reste une étape non prise en charge, gardée telle quelle
        const auto changed = [](const char* from, const char* to) {
            QString t = kText;
            return t.replace(QLatin1String(from), QLatin1String(to));
        };
        for (const QString& bad : {changed("lines:10", "lines:0"), changed("lines:10", "lines:true"), changed("lines:10", "lines:alert(1)"), changed("lines:10, ", ""), changed("jag:0", "lines:0"),
                                   changed("jag:0", "jag:0, futur:1"), changed("arrange:1", "arrange:2"), changed("mFlameType:2", "mFlameType:1.5"), changed("[1, ", "[2, "), changed("[1, ", "["),
                                   changed("jag:0", "jag:1e999"), changed("0.43137254901961", "0.43"), kText + QStringLiteral(";app.quit()"), QStringLiteral("({})"), QString()}) {
            const img::ActionStep kept = loaded(bad, 100, &raw);
            QVERIFY2(kept.command == img::kActionPhotoshopStep && raw == "pareille", qPrintable(bad));
        }
        QCOMPARE(loaded(kText, 50, nullptr).command, std::string(img::kActionPhotoshopStep));
    }

    // Vibrance : Réinitialiser rend d'abord les valeurs d'ouverture, puis celles par défaut (PhotoCraft #28971)
    void vibranceResetsInTwoSteps()
    {
        MainWindow w;
        w.resize(1300, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, true)->session();
        img::Adjustment a{.kind = img::Adjustment::Kind::Vibrance};
        a.vibrance = 30;
        s->newAdjustmentLayer(a, QStringLiteral("Vibrance 1"), QStringLiteral("Vibrance"));
        const int layer = s->doc().active();
        const auto reset = [&] { return w.findChild<QToolButton*>(QStringLiteral("adjustReset")); };
        const auto vibrance = [&] { return s->doc().layer(layer).adjustment->vibrance; };
        QTRY_VERIFY(reset() && reset()->isEnabled());
        QCOMPARE(reset()->accessibleName(), QStringLiteral("Rétablir les valeurs par défaut du réglage"));
        a.vibrance = 55, a.vibranceSaturation = 10;
        s->setLayerAdjustment(layer, a);
        s->commit(QStringLiteral("essai"));
        QTRY_COMPARE(reset()->accessibleName(), QStringLiteral("Rétablir les valeurs d'ouverture du réglage"));
        reset()->click();
        QCOMPARE(vibrance(), 30.f);
        QCOMPARE(s->doc().layer(layer).adjustment->vibranceSaturation, 0.f);
        QTRY_COMPARE(reset()->accessibleName(), QStringLiteral("Rétablir les valeurs par défaut du réglage"));
        const int before = s->history().index();
        reset()->click();
        QCOMPARE(vibrance(), 0.f);
        QCOMPARE(s->history().index(), before + 1);
        QTRY_VERIFY(!reset()->isEnabled());
        // Une modification faite dans le panneau et ce premier clic ne font qu'un état
        a.vibrance = 20, a.vibranceSaturation = 0;
        s->newAdjustmentLayer(a, QStringLiteral("Vibrance 2"), QStringLiteral("Vibrance"));
        const int second = s->doc().active();
        QSlider* slider = nullptr;
        QTRY_VERIFY(reset() && reset()->isEnabled() && (slider = w.findChild<PropertiesPanel*>()->findChild<QSlider*>()));
        const int start = s->history().index();
        slider->setValue(slider->value() + 10);
        QTRY_COMPARE(s->history().index(), start + 1);
        QTRY_COMPARE(reset()->accessibleName(), QStringLiteral("Rétablir les valeurs d'ouverture du réglage"));
        reset()->click();
        QCOMPARE(s->doc().layer(second).adjustment->vibrance, 20.f);
        QCOMPARE(s->history().index(), start + 1);
    }

    // Tampon : avec Masquer automatiquement, Alt + Maj ne montrent rien (PhotoCraft)
    void heldCloneOverlayRespectsAutoHide()
    {
        MainWindow w;
        w.show();
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 40, 60}, {200, 0, 0, 255});
        emit s->pixelsChanged({0, 0, 100, 60});
        w.setTool(Tool::CloneStamp);
        CloneSettings& c = w.tools().clone;
        c.overlay.show = c.overlay.clipped = false;
        c.overlay.autoHide = true;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(20, 30));
        QTest::mouseMove(canvas, at(70, 30));
        QEnterEvent enter(QPointF(at(70, 30)), QPointF(at(70, 30)), QPointF(canvas->mapToGlobal(at(70, 30))));
        QApplication::sendEvent(canvas, &enter);
        const auto seen = [&] { return canvasView(canvas).pixelColor(at(60, 30) * canvas->devicePixelRatioF()); };
        canvas->setFocus();
        const auto hold = [&] {
            QTest::keyPress(canvas, Qt::Key_Shift, Qt::ShiftModifier);
            QTest::keyPress(canvas, Qt::Key_Alt, Qt::ShiftModifier | Qt::AltModifier);
            const QColor now = seen();
            QTest::keyRelease(canvas, Qt::Key_Alt, Qt::ShiftModifier);
            QTest::keyRelease(canvas, Qt::Key_Shift);
            return now;
        };
        QCOMPARE(hold(), QColor(Qt::white));
        c.overlay.autoHide = false;
        QVERIFY(hold() != QColor(Qt::white));
    }

    // Correction sélective ne se pose pas dans tous les modes ; Flou optimisé veut 8 bits (PhotoCraft #31870, #31998)
    void refusalsByMode()
    {
        using enum img::ColorMode;
        using img::SampleType;
        constexpr auto kind = img::Adjustment::Kind::SelectiveColor;
        for (const auto mode : {Lab, Grayscale, Indexed, Multichannel}) QVERIFY(!mainwindow::adjustmentLayerRefusal({mode, SampleType::U8}, kind).isEmpty());
        for (const auto mode : {Rgb, Cmyk}) QVERIFY(mainwindow::adjustmentLayerRefusal({mode, SampleType::U8}, kind).isEmpty());
        MainWindow w;
        w.show();
        Session* s = striped(w);
        QAction* blur = w.command(QStringLiteral("filter.blur.smartBlur"));
        QTRY_VERIFY(blur->isEnabled());
        w.command(QStringLiteral("image.mode.bits16"))->trigger();
        QCOMPARE(s->doc().color.format.sample, SampleType::U16);
        QTRY_VERIFY(!blur->isEnabled());
        QVERIFY(s->addMask(Session::MaskKind::RevealAll)); // un masque l'accepte
        s->setEditingMask(true);
        QTRY_VERIFY(blur->isEnabled());
    }

    // Une forme en dégradé à Fond nul ne se voit pas : un motif déposé va dessous (PhotoCraft #31572) ; choisir un motif dans la barre
    // d'options ne touche pas au calque de motif actif (PhotoCraft #31079)
    void patternDropAndChoice()
    {
        const auto& items = PatternLibrary::instance().groups().front().items;
        QVERIFY(items.size() > 1);
        MainWindow w;
        w.show();
        Session* s = w.newDocument(80, 80, true)->session();
        const int fill = s->dropPattern(items[0], {40, 40});
        QCOMPARE(fill, 1);
        w.setTool(Tool::Healing);
        const int before = s->history().index();
        PatternPicker* picker = nullptr;
        for (auto* p : w.findChildren<PatternPicker*>())
            if (p->objectName() != QStringLiteral("patternsPanel")) picker = p;
        QVERIFY(picker);
        emit picker->chosen(items[1]);
        QVERIFY(s->doc().layer(1).fill->patternName == items[0].name);
        QCOMPARE(s->history().index(), before);
    }

    // Nouvelle couche de ton direct : devant les couches alpha, elle devient la cible ; annuler rend la vue d'avant (PhotoCraft #27562)
    void newSpotPlaceTargetAndUndo()
    {
        const auto s = alphas();
        s->setChannelVisible(row(*s, "Alpha 2"), true);
        QVERIFY(spot(*s, "Un") && spot(*s, "Deux"));
        QCOMPARE(names(*s), (QStringList{"Un", "Deux", "Alpha 1", "Alpha 2"}));
        QCOMPARE(target(*s), QStringLiteral("Deux"));
        QCOMPARE(shown(*s), (QStringList{"Un", "Deux", "Alpha 2"}));
        QVERIFY(img::allColorsShown(s->doc()));
        s->undo();
        QCOMPARE(target(*s), QStringLiteral("Un"));
        s->undo();
        QCOMPARE(names(*s), (QStringList{"Alpha 1", "Alpha 2"}));
        QCOMPARE(target(*s), QString());
        QCOMPARE(shown(*s), QStringList{"Alpha 2"});
        // Rétablir laisse la cible et les yeux du moment à leurs couches
        s->selectChannel(row(*s, "Alpha 1"), false);
        s->redo();
        QCOMPARE(target(*s), QStringLiteral("Alpha 1"));
        QCOMPARE(shown(*s), (QStringList{"Un", "Alpha 1"}));
        // Depuis une seule couche de couleur : toutes se montrent, et annuler la rend
        const auto lone = alphas();
        lone->selectChannel(0, false);
        const auto view = lone->doc().colorShown;
        const uint8_t red = lone->colorTarget();
        QVERIFY(spot(*lone, "Encre") && img::allColorsShown(lone->doc()));
        lone->undo();
        QVERIFY(lone->doc().colorShown == view && lone->colorTarget() == red && lone->alphaTarget() < 0);
    }

    // En mode Masque, le masque reste la cible
    void newSpotInQuickMask()
    {
        const auto s = alphas();
        s->toggleQuickMask();
        QVERIFY(s->quickMaskTargeted());
        QVERIFY(spot(*s, "Encre"));
        QVERIFY(s->quickMaskTargeted());
        QCOMPARE(names(*s).first(), QStringLiteral("Encre"));
        QVERIFY(s->doc().channels.back().quickMask);
        s->toggleQuickMask();
        QCOMPARE(names(*s), (QStringList{"Encre", "Alpha 1", "Alpha 2"}));
        QCOMPARE(target(*s), QString());
    }

    // Un masque montré seul rend l'image, et annuler le remontre
    void newSpotLeavesTheMaskView()
    {
        const auto s = alphas();
        s->addLayer();
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        s->setMaskView(1);
        QVERIFY(spot(*s, "Encre"));
        QCOMPARE(s->doc().maskView, 0);
        QCOMPARE(target(*s), QStringLiteral("Encre"));
        s->undo();
        QCOMPARE(s->doc().maskView, 1);
        QVERIFY(s->editingMask());
    }

    // La cible et les yeux suivent leur couche dans l'historique, un instantané et Version précédente (PhotoCraft #27562)
    void channelsKeepTheirEyesThroughHistory()
    {
        const auto s = alphas();
        const int snapshot = s->newSnapshot(QStringLiteral("Avant"));
        QVERIFY(snapshot >= 0);
        QVERIFY(spot(*s, "Encre"));
        s->selectChannel(row(*s, "Alpha 2"), false);
        QVERIFY(s->selectSnapshot(snapshot));
        QCOMPARE(names(*s), (QStringList{"Alpha 1", "Alpha 2"}));
        QCOMPARE(target(*s), QStringLiteral("Alpha 2"));
        QCOMPARE(shown(*s), QStringList{"Alpha 2"});
        QCOMPARE(img::colorsShown(s->doc()), 0);
        s->jumpTo(s->history().index() - 1);
        QCOMPARE(target(*s), QStringLiteral("Alpha 2"));
        QCOMPARE(names(*s).size(), 3);
        // Une cible que l'instantané n'a pas laisse la composite, les couleurs montrées
        s->selectChannel(row(*s, "Encre"), false);
        QVERIFY(s->selectSnapshot(snapshot));
        QCOMPARE(target(*s), QString());
        QVERIFY(img::allColorsShown(s->doc()));
        // Un changement d'ordre
        s->selectChannel(row(*s, "Alpha 1"), false);
        QVERIFY(s->moveChannel(0, 1));
        QCOMPARE(target(*s), QStringLiteral("Alpha 1"));
        s->undo();
        QCOMPARE(target(*s), QStringLiteral("Alpha 1"));
        QCOMPARE(shown(*s), QStringList{"Alpha 1"});
        s->redo();
        QCOMPARE(target(*s), QStringLiteral("Alpha 1"));

        QTemporaryDir dir;
        MainWindow w;
        w.show();
        Session* f = w.newDocument(20, 20, true)->session();
        f->newChannel(QString());
        f->newChannel(QString());
        const QString path = dir.filePath(QStringLiteral("couches.psd"));
        QString why;
        QVERIFY2(w.writeFile(w.currentCanvas(), path, false, &why), qPrintable(why));
        QCOMPARE(f->path(), path);
        QVERIFY(spot(*f, "Encre"));
        f->selectChannel(row(*f, "Alpha 1"), false);
        w.command(QStringLiteral("file.revert"))->trigger();
        QCOMPARE(names(*f), (QStringList{"Alpha 1", "Alpha 2"}));
        QCOMPARE(target(*f), QStringLiteral("Alpha 1"));
        QCOMPARE(shown(*f), QStringList{"Alpha 1"});
        f->undo();
        QCOMPARE(target(*f), QStringLiteral("Alpha 1"));
        QCOMPARE(names(*f).size(), 3);
    }
};

static const UiTestsIn<UiTest411Peinture> registered;

#include "test_411_peinture.moc"

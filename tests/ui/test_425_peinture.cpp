#include "common.h"

#include "mainwindow_p.h"

class UiTest425Peinture : public UiTests {
    Q_OBJECT

    static CanvasWidget* open(MainWindow& w, int width, int height)
    {
        w.resize(1700, 1000);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* canvas = w.newDocument(width, height, true);
        return QTest::qWaitFor([&] { return canvas->width() > 300; }) ? canvas : nullptr;
    }

    // La liste Mode de l'outil en main, dans la barre d'options
    static QComboBox* modeList(MainWindow& w)
    {
        for (QComboBox* c : w.findChildren<QComboBox*>())
            if (c->isVisible() && c->findData(int(img::BlendMode::Behind)) >= 0 && c->findData(int(img::BlendMode::Luminosity)) >= 0 && inBar(c)) return c;
        return nullptr;
    }
    static bool inBar(const QWidget* c)
    {
        for (; c; c = c->parentWidget())
            if (qobject_cast<const OptionsBar*>(c)) return true;
        return false;
    }
    static bool offers(QComboBox* c, img::BlendMode m)
    {
        const auto* model = qobject_cast<QStandardItemModel*>(c->model());
        const QStandardItem* item = model ? model->item(c->findData(int(m))) : nullptr;
        return item && item->isEnabled();
    }

private slots:
    // Le Crayon écrit une couleur choisie en Lab telle quelle, même hors du sRVB, en Lab 8 et 16 bits ; Effacement automatique
    // la reconnaît et peint de même l'arrière-plan (PhotoCraft #28551)
    void pencilKeepsPickedLab()
    {
        for (const img::SampleType sample : {img::SampleType::U8, img::SampleType::U16}) {
            MainWindow w;
            CanvasWidget* canvas = open(w, 200, 120);
            QVERIFY(canvas);
            Session* s = canvas->session();
            QVERIFY(img::convertMode(s->doc(), img::ColorMode::Lab, false, "Fond"));
            if (sample != img::SampleType::U8) QVERIFY(img::convertDepth(s->doc(), sample, false, "Fond", "Fond"));
            s->commit(QStringLiteral("Lab"));
            ToolState& t = w.tools();
            const auto pick = [&](int which, QColor shown, double l, double a, double b) {
                (which ? t.background : t.foreground) = shown;
                t.picks[static_cast<size_t>(which)] = ToolState::PickedValues{shown, img::ColorMode::Lab,
                    {static_cast<float>(l / 100), static_cast<float>((a + 128) / 255), static_cast<float>((b + 128) / 255), 0.f}};
            };
            const auto labAt = [&](int x, int y) {
                const img::Plane& p = *s->paintTarget();
                std::array<float, 5> px{};
                img::readNative(p.pixels, *p.pixels.color(), {x - p.x, y - p.y, 1, 1}, px.data());
                return std::array<double, 3>{px[0] * 100., px[1] * 255. - 128, px[2] * 255. - 128};
            };
            const auto near = [](const std::array<double, 3>& v, double l, double a, double b) {
                return std::abs(v[0] - l) <= 0.5 && std::abs(v[1] - a) <= 1.01 && std::abs(v[2] - b) <= 1.01;
            };
            // En 16 bits, la comparaison par niveaux manque certaines couleurs, dont ce rose (#32220) : on part alors du vert
            const bool wide = sample == img::SampleType::U16;
            const auto pink = [&](int which) { pick(which, QColor(255, 0, 122), 50, 120, 0); };
            const auto green = [&](int which) { pick(which, QColor(0, 159, 122), 50, -100, 0); };
            const double first = wide ? -100 : 120, second = wide ? 120 : -100;
            wide ? green(0) : pink(0);
            wide ? pink(1) : green(1);
            const QPoint at = canvas->fromDoc({50, 50}).toPoint();
            w.setTool(Tool::Pencil);
            t.pencil.size = 20;
            t.autoErase = true;
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at);
            QVERIFY(near(labAt(50, 50), 50, first, 0));
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at);
            QVERIFY(near(labAt(50, 50), 50, second, 0));
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at);
            QVERIFY(near(labAt(50, 50), 50, first, 0));
            // Une autre couleur Lab, de même couleur d'écran, n'est pas reconnue : elle se peint
            pick(0, t.foreground, 50, wide ? -90 : 108, 0);
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at);
            QVERIFY(near(labAt(50, 50), 50, wide ? -90 : 108, 0));
            pink(0);
            t.autoErase = false;
            // Le Pinceau, lui, garde la couleur d'écran
            w.setTool(Tool::Brush);
            t.brush.size = 20;
            t.brush.hardness = 1;
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({120, 50}).toPoint());
            QVERIFY(labAt(120, 50)[1] > 60 && labAt(120, 50)[1] < 100);
        }
    }

    // Tampon de motif : la barre grise Derrière et Effacer sur l'arrière-plan, comme pour les autres pinceaux (PhotoCraft #12879)
    void patternStampGreysBehindOnTheBackground()
    {
        MainWindow w;
        w.resize(1700, 1000);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(80, 60, true);
        QVERIFY(canvas->session()->doc().layer(0).background);
        w.setTool(Tool::PatternStamp);
        QTRY_VERIFY(modeList(w));
        QTRY_VERIFY(!offers(modeList(w), img::BlendMode::Behind));
        QVERIFY(offers(modeList(w), img::BlendMode::Dissolve) && offers(modeList(w), img::BlendMode::Darken));
        canvas->session()->addLayer();
        QTRY_VERIFY(offers(modeList(w), img::BlendMode::Behind));
    }

    // Dégradé classique sur un masque de fusion : les six modes de couleur sont grisés, avec Derrière (PhotoCraft #18634)
    void classicGradientGreysColourModesOnAMask()
    {
        using enum img::BlendMode;
        MainWindow w;
        CanvasWidget* canvas = open(w, 80, 60);
        QVERIFY(canvas);
        Session* s = canvas->session();
        w.tools().gradient.classic = true;
        w.setTool(Tool::Gradient);
        QTRY_VERIFY(modeList(w));
        const auto greyed = [&] {
            int n = 0;
            for (const img::BlendMode m : {DarkerColor, LighterColor, Hue, Saturation, Color, Luminosity}) n += !offers(modeList(w), m);
            return n;
        };
        QTRY_COMPARE(greyed(), 0);
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        s->setEditingMask(true);
        QTRY_COMPARE(greyed(), 6);
        QVERIFY(!offers(modeList(w), Behind) && offers(modeList(w), Multiply) && offers(modeList(w), Difference));
        s->setEditingMask(false);
        QTRY_COMPARE(greyed(), 0);
    }

    // Retirer : Ctrl + Alt + glisser soustrait de la zone peinte, sans régler la taille ni copier le calque (PhotoCraft #25462)
    void removeSubtractsWithCtrlAlt()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 200, 120);
        QVERIFY(canvas);
        w.setTool(Tool::Remove);
        ToolState& t = w.tools();
        t.remove.afterEach = false;
        t.remove.brush.size = 30;
        const auto drag = [&](Qt::KeyboardModifiers mods, QPointF from, QPointF to) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, canvas->fromDoc(from).toPoint());
            QMouseEvent move(QEvent::MouseMove, canvas->fromDoc(to), canvas->mapToGlobal(canvas->fromDoc(to)), Qt::NoButton, Qt::LeftButton, mods);
            QCoreApplication::sendEvent(canvas, &move);
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, canvas->fromDoc(to).toPoint());
        };
        drag({}, {60, 60}, {120, 60});
        QCOMPARE(canvas->removeWaiting(), 1);
        const size_t layers = canvas->session()->doc().layerCount();
        drag(Qt::ControlModifier | Qt::AltModifier, {80, 60}, {100, 60});
        QCOMPARE(canvas->removeWaiting(), 2);
        QCOMPARE(t.remove.brush.size, 30.f);
        QCOMPARE(canvas->session()->doc().layerCount(), layers);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QCOMPARE(canvas->removeWaiting(), 0);
    }

    // Un bouton de la barre d'outils maintenu enfoncé choisit son outil en ouvrant sa liste (PhotoCraft #4453)
    void heldToolButtonPicksItsTool()
    {
        ToolState tools;
        QMainWindow w;
        auto* bar = new ToolBox(&tools);
        w.addToolBar(Qt::LeftToolBarArea, bar);
        w.resize(400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        bar->setGroupsOnHover(false);
        QToolButton* button = nullptr;
        for (auto* b : bar->extrasButton()->parentWidget()->findChildren<QToolButton*>(QString(), Qt::FindDirectChildrenOnly))
            if (b->isCheckable() && b != bar->quickMaskButton() && b->isEnabled() && b->menu() && !b->isChecked()) button = b;
        QVERIFY(button);
        QSignalSpy picked(bar, &ToolBox::toolClicked);
        int shown = 0;
        QTimer watch;
        connect(&watch, &QTimer::timeout, this, [&] {
            if (!button->menu()->isVisible()) return;
            ++shown;
            button->menu()->close();
        });
        watch.start(20);
        QTest::mousePress(button, Qt::LeftButton);
        QTRY_VERIFY(shown > 0);
        watch.stop();
        QTest::mouseRelease(button, Qt::LeftButton);
        QCOMPARE(picked.count(), 1);
    }

    // Effacement automatique décoché puis recoché : la suite de Maj + clics repart de la couleur sous le clic (PhotoCraft #20512)
    void switchingAutoEraseEndsTheChain()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 200, 120);
        QVERIFY(canvas);
        ToolState& t = w.tools();
        t.foreground = Qt::black;
        t.background = QColor(0, 0, 255);
        w.setTool(Tool::Pencil);
        t.pencil.size = 10;
        t.setAutoErase(true);
        const auto at = [&](double x) { return canvas->fromDoc({x, 60}).toPoint(); };
        const auto colour = [&](int x) { return canvas->session()->paintTarget()->pixelAt(x, 60); };
        for (const bool switched : {false, true}) {
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at(40));                 // pose le premier plan
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at(40));                 // posé dessus : l'arrière-plan
            QCOMPARE(colour(40), (img::Rgba8{0, 0, 255, 255}));
            if (switched) {
                t.setAutoErase(false);
                t.setAutoErase(true);
            }
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(100)); // la suite garde l'arrière-plan
            QCOMPARE(colour(100), switched ? (img::Rgba8{0, 0, 0, 255}) : (img::Rgba8{0, 0, 255, 255}));
            for (int i = 0; i < 3; ++i) canvas->session()->undo();
        }
    }

    // Éditeur de dégradés : un arrêt tiré de l'autre côté de la barre s'enlève aussi (PhotoCraft #10823)
    void gradientStopLeavesByEitherSide()
    {
        using Row = GradientBar::Row;
        img::GradientPreset preset;
        for (const float at : {0.f, 0.5f, 1.f}) {
            preset.colors.push_back({at, img::GradientPreset::Source::Rgb, {at, 0, 0}});
            preset.opacity.emplace_back(at, 1.f);
        }
        preset.colorMidpoints = preset.opacityMidpoints = {0.5f, 0.5f};
        for (const Row row : {Row::Color, Row::Opacity})
            for (const int side : {-1, 1}) {
                GradientBar bar(preset, Qt::black, Qt::white);
                bar.resize(400, bar.minimumHeight());
                const QPoint from = bar.markerPoint({row, 1, false}), to(from.x(), side < 0 ? bar.barRect().top() - 60 : bar.barRect().bottom() + 60);
                const auto send = [&](QEvent::Type type, QPoint p) {
                    QMouseEvent e(type, p, bar.mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, {});
                    QCoreApplication::sendEvent(&bar, &e);
                };
                send(QEvent::MouseButtonPress, from);
                send(QEvent::MouseMove, to);
                send(QEvent::MouseButtonRelease, to);
                QCOMPARE(bar.gradient().colors.size(), row == Row::Color ? size_t(2) : size_t(3));
                QCOMPARE(bar.gradient().opacity.size(), row == Row::Opacity ? size_t(2) : size_t(3));
            }
    }

    // Une ligne de 1 px au Crayon pose les mêmes pixels dans les deux sens (PhotoCraft #6336)
    void pencilLineIsTheSameBothWays()
    {
        img::BrushSettings b;
        b.size = 1;
        b.aliased = b.pointerGrid = true;
        const auto line = [&](QPointF from, QPointF to) {
            auto p = std::make_unique<img::Plane>();
            img::BrushStroke stroke(*p, b, img::Rgba8{0, 0, 0, 255}, false, {0, 0, 80, 80});
            stroke.begin(float(from.x()), float(from.y()), 1);
            stroke.lineTo(float(to.x()), float(to.y()), 1);
            stroke.finish();
            std::vector<uint8_t> out(80 * 80 * 4);
            p->pixels.readRect({-p->x, -p->y, 80, 80}, out.data(), 320);
            return out;
        };
        for (const QPointF to : {QPointF(70.5, 13.5), QPointF(70.5, 33.5), QPointF(23.5, 70.5), QPointF(70.5, 70.5), QPointF(41.5, 12.5), QPointF(61.5, 37.5)})
            QVERIFY(line({10.5, 10.5}, to) == line(to, {10.5, 10.5}));
    }

    // Gomme d'arrière-plan, Pastille d'arrière-plan : des encres choisies entre deux niveaux de 8 bits s'effacent en entier à une
    // Tolérance de 1 %, comme les pixels remplis avec elles (PhotoCraft #12352)
    void backgroundSwatchInksAreStored()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 80, 60);
        QVERIFY(canvas);
        Session* s = canvas->session();
        img::convertMode(s->doc(), img::ColorMode::Cmyk, false, "Fond");
        s->commit(QStringLiteral("CMJN"));
        const img::DocumentColor& c = s->doc().color;
        QCOMPARE(c.format.mode, img::ColorMode::Cmyk);
        const img::Rgba8 shown = img::inksInDocument(c, {0.3f, 0, 0, 0}, 255);
        img::Plane layer;
        layer.pixels.setColor(std::make_shared<const img::DocumentColor>(c));
        img::FillOptions fill;
        fill.exact = std::array{0.3f, 0.f, 0.f, 0.f};
        img::fillColor(layer, {0, 0, 80, 60}, shown, img::Mask(), fill);
        img::BrushSettings b;
        b.size = 20;
        b.hardness = 1;
        b.pressureSize = false;
        img::RetouchSettings r{.kind = img::RetouchKind::BackgroundErase};
        r.sampling = img::ReplaceSampling::BackgroundSwatch;
        r.limits = img::ReplaceLimits::Discontiguous;
        r.tolerance = 0.01f;
        r.swatch = shown;
        img::RetouchStroke stroke(layer, b, r, {0, 0, 80, 60});
        stroke.begin(40, 30, 1);
        QCOMPARE(int(layer.pixels.pixel(40, 30).a), 0);
        QCOMPARE(int(layer.pixels.pixel(5, 5).a), 255);
    }

    // Pipette glissée sur une autre fenêtre : le masque qu'on y modifie se prélève, comme dans la sienne (PhotoCraft #19484)
    void eyedropperReadsTheMaskOfAnotherWindow()
    {
        MainWindow w;
        CanvasWidget* other = open(w, 60, 40);
        QVERIFY(other);
        CanvasWidget* canvas = w.newDocument(200, 150, true);
        QTRY_VERIFY(canvas->width() > 300);
        Session* s = other->session();
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        s->doc().layer(0).mask->pixels.fillRect({0, 0, 60, 40}, {96, 96, 96, 255});
        s->commit(QStringLiteral("Masque"));
        w.documentArea()->tabs()->setCurrentIndex(w.documentArea()->indexOf(other));
        w.command(QStringLiteral("window.arrange.floatInWindow"))->trigger();
        w.documentArea()->setPlace(w.documentArea()->floatingFrame(other), {20, 60, 300, 300});
        w.documentArea()->tabs()->setCurrentIndex(w.documentArea()->indexOf(canvas));
        other->zoomTo(4, QPointF(other->rect().center()));
        w.setTool(Tool::Eyedropper);
        const QPoint from = canvas->fromDoc({150, 100}).toPoint(), over = canvas->mapFromGlobal(other->mapToGlobal(other->rect().center()));
        for (const bool aimed : {true, false}) {
            s->setEditingMask(aimed);
            const QColor shown = *s->pickColor({30, 20}, 1);
            QVERIFY(shown != QColor(96, 96, 96));
            QTest::mousePress(canvas, Qt::LeftButton, {}, from);
            for (const QPoint p : {from + QPoint(4, 0), over}) {
                QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, {});
                QCoreApplication::sendEvent(canvas, &move);
            }
            QCOMPARE(w.tools().foreground, aimed ? QColor(96, 96, 96) : shown);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, over);
        }
    }

    // Sélecteur de couleurs, en Multicouche : la couche visée se lit en gris, l'alpha par son ton, l'encre à l'envers (PhotoCraft #25359)
    void pickerReadsTheTargetedInk()
    {
        img::Document doc(64, 40);
        doc.color.format.mode = img::ColorMode::Multichannel;
        doc.addLayer("Dessin");
        for (const bool spot : {true, true, false}) {
            img::AlphaChannel channel;
            channel.spot = spot;
            const auto v = static_cast<uint8_t>(spot ? 55 : 180);
            channel.plane.pixels.fillRect({0, 0, 64, 40}, {v, v, v, 255});
            doc.channels.push_back(std::move(channel));
        }
        Session s(std::move(doc), QStringLiteral("Nouveau"));
        QVERIFY(s.allInks() && !s.pickInkTone({20, 20}, 1)); // toutes les encres ensemble : la couleur montrée
        s.selectChannel(img::alphaBase(s.doc()) + 1, false);
        QCOMPARE(s.pickInkTone({20, 20}, 1), std::optional(QColor(200, 200, 200)));
        s.selectChannel(img::alphaBase(s.doc()) + 2, false);
        QCOMPARE(s.pickInkTone({20, 20}, 1), std::optional(QColor(180, 180, 180)));
        QVERIFY(!s.pickInkTone({90, 20}, 1));
    }
};

static const UiTestsIn<UiTest425Peinture> registered;
#include "test_425_peinture.moc"

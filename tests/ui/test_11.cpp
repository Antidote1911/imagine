#include "common.h"

#include <QAccessible>
#include <QDockWidget>
#include <QMainWindow>

class UiTest11 : public UiTests {
    Q_OBJECT
private slots:
    void bucketTileBoundary()
    {
        // La sélection limite la peinture. Le trajet entre ses deux morceaux passe hors de la sélection.
        const int t = img::kTile;
        for (bool allLayers : {true, false}) {
            img::Document doc(2 * t + 5, t + 8);
            doc.addLayer("Source");
            auto& base = doc.layer(0);
            base.x = -17;
            base.y = 5;
            base.pixels.fillRect({17, 0, 2 * t + 5, t + 3}, {32, 32, 32, 255});
            base.pixels.fillRect({17 + t, 0, 1, t - 5}, {112, 112, 112, 255});
            if (allLayers) doc.addLayer("Cible");
            auto sel = img::Mask::rect(doc.width(), doc.height(), {t - 4, 40, 5, 10});
            sel.combine(img::Mask::rect(doc.width(), doc.height(), {t + 20, 40, 5, 10}), img::Mask::Op::Add);
            doc.setSelection(sel);
            Session s(std::move(doc), QStringLiteral("Source"));
            const auto before = s.doc().activeLayer()->pixelAt(t + 22, 43);
            const int states = s.history().count();
            QVERIFY(s.bucketFill({t - 2, 43}, {255, 0, 0, 255}, 10, true, true, allLayers, {}));
            const auto& layer = *s.doc().activeLayer();
            QCOMPARE(layer.pixelAt(t - 2, 43).r, 255);
            QCOMPARE(layer.pixelAt(t + 22, 43).r, 255);
            QCOMPARE(layer.pixelAt(t + 12, 43), before);
            const auto edge = layer.pixelAt(t, 43);
            if (allLayers) QCOMPARE(edge.a, 172); // 70 niveaux au-delà de la tolérance, sur 216
            else QVERIFY(edge.r > 112 && edge.r < 255);
            QCOMPARE(s.history().count(), states + 1);
            s.undo();
            QCOMPARE(s.doc().activeLayer()->pixelAt(t + 22, 43), before);
            QVERIFY(s.doc().selection() == sel);
        }
    }

    void bucketAllLayersRule()
    {
        // « Tous les calques » : la règle du pot sur l'image fusionnée (l'alpha ne compte pas), celle de la baguette avec
        // le lissage ou les pixels transparents verrouillés (PhotoCraft, paint_bucket_all_layers_rule_tests.rs)
        const auto filled = [](bool antialias, bool locked) {
            img::Document doc(121, 256);
            doc.addLayer("Image");
            for (int y = 0; y < 256; ++y)
                for (int x = 0; x < 121; ++x) {
                    const auto v = static_cast<uint8_t>(((100 + x - 60) * y + 127) / 255);
                    const uint8_t px[4] = {v, v, v, static_cast<uint8_t>(y)};
                    doc.layer(doc.active()).pixels.writeRect({x, y, 1, 1}, px, 4);
                }
            Session s(std::move(doc), QStringLiteral("Nouveau"));
            s.addLayer();
            img::Layer& top = *s.doc().activeLayer();
            top.pixels.fillRect({0, 0, 121, 256}, {0, 0, 0, 0});
            if (locked) top.locks |= img::LockTransparency;
            s.bucketFill(QPoint(60, 200), {0, 255, 0, 255}, 32, false, antialias, true, {});
            return std::pair{static_cast<int>(top.pixels.pixel(60, 120).a), static_cast<int>(top.pixels.pixel(60, 190).a)};
        };
        QCOMPARE(filled(false, false), (std::pair{255, 255}));
        QCOMPARE(filled(true, false), (std::pair{0, 255}));
        QCOMPARE(filled(false, true), (std::pair{0, 0}));
        // Sur le calque lui-même : l'alpha ne compte pas en RVB 8 bits, et compte hors de lui
        for (const auto mode : {img::ColorMode::Rgb, img::ColorMode::Grayscale, img::ColorMode::Cmyk, img::ColorMode::Lab}) {
            img::Document doc(2, 1);
            doc.addLayer("Image");
            const uint8_t px[8] = {90, 90, 90, 255, 60, 60, 60, 170}; // la même couleur, prémultipliée
            doc.layer(doc.active()).pixels.writeRect({0, 0, 2, 1}, px, 8);
            if (mode != img::ColorMode::Rgb) QVERIFY(img::convertMode(doc, mode, false, "Fond"));
            Session s(std::move(doc), QStringLiteral("Nouveau"));
            QVERIFY(s.bucketFill(QPoint(0, 0), {0, 0, 0, 255}, 32, true, false, false, {}));
            QCOMPARE(s.doc().activeLayer()->pixels.pixel(1, 0).a == 255, mode == img::ColorMode::Rgb);
        }
    }

    // Les niveaux que le Crayon écrit : sur un masque, une couche alpha ou en mode Masque (#28555, #28556), et en Lab 8 bits, où
    // Remplir suit la même règle et où l'Effacement automatique cherche un autre niveau (#28550)
    void pencilStoredLevels()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        using enum img::ColorMode;
        using enum img::SampleType;
        CanvasWidget* canvas = nullptr;
        Session* s = nullptr;
        const auto fresh = [&](img::ColorMode mode, img::SampleType sample) {
            canvas = w.newDocument(40, 40, true);
            s = canvas->session();
            QTRY_VERIFY(canvas->width() > 50);
            if (mode != Rgb) QVERIFY(img::convertMode(s->doc(), mode, false, "Fond"));
            if (sample != U8) QVERIFY(img::convertDepth(s->doc(), sample, false, "Fond", "Fond"));
            s->commit(QStringLiteral("Mode"));
            s->addLayer();
            w.setTool(Tool::Pencil);
            w.tools().pencil = penBrush(9, 1, 0);
            w.tools().pencil.smoothing.amount = 0;
            w.tools().autoErase = false;
        };
        const auto click = [&](double x = 20.5) { QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({x, 20.5}).toPoint()); };
        const auto level = [&] {
            float v = 0;
            const img::Plane& p = *s->paintTarget();
            img::readCoverage(p.pixels, 20 - p.x, 20 - p.y, 1, &v);
            return v;
        };
        struct Case {
            img::ColorMode mode;
            img::SampleType sample;
            std::array<float, 3> levels; // rouge (220, 30, 30), vert (0, 200, 0), bleu (0, 0, 255)
            float near;
        };
        for (const Case& c : {Case{Rgb, U8, {87 / 255.f, 118 / 255.f, 28 / 255.f}, 1e-4f}, Case{Rgb, U16, {22360 / 65535.f, 30326 / 65535.f, 7208 / 65535.f}, 2e-4f},
                              Case{Rgb, F32, {.3412f, .4627f, .11f}, 2e-4f}, Case{Grayscale, U8, {92 / 255.f, 153 / 255.f, 51 / 255.f}, 1.01f / 255},
                              Case{Cmyk, U8, {92 / 255.f, 153 / 255.f, 51 / 255.f}, 1.01f / 255}, Case{Lab, U16, {23574 / 65535.f, 39445 / 65535.f, 13048 / 65535.f}, 128 / 65535.f},
                              Case{Grayscale, F32, {.1693f, .4141f, .0606f}, 1e-3f}})
            for (const int target : {0, 1, 2}) { // masque, couche alpha, mode Masque
                fresh(c.mode, c.sample);
                if (target == 0) QVERIFY(s->addMask(Session::MaskKind::RevealAll));
                else if (target == 1) QVERIFY(s->newChannel(QStringLiteral("Alpha 1")));
                else s->toggleQuickMask();
                QVERIFY(s->pencilMaskTarget());
                const std::array<QColor, 3> colors{QColor(220, 30, 30), QColor(0, 200, 0), QColor(0, 0, 255)};
                float last = 0;
                for (size_t i = 0; i < 3; ++i) {
                    w.tools().foreground = colors[i];
                    click();
                    last = level();
                    QVERIFY2(std::abs(last - c.levels[i]) <= c.near, qPrintable(QStringLiteral("%1/%2/%3 : %4").arg(int(c.mode)).arg(target).arg(i).arg(last)));
                }
                // Effacement automatique : du bleu au vert, et retour
                w.tools().background = colors[1];
                w.tools().autoErase = true;
                click();
                QVERIFY(std::abs(level() - c.levels[1]) <= c.near);
                click();
                QCOMPARE(level(), last);
                // La Dynamique de la couleur tire sa couleur avant le gris : du bleu sans pureté est blanc
                w.tools().autoErase = false;
                w.tools().pencil.colorDynamics.enabled = true;
                w.tools().pencil.colorDynamics.purity = -1;
                click();
                QVERIFY(level() > .995f);
            }

        // Lab 8 bits : niveaux mesurés, et si un second clic d'Effacement automatique retrouve la couleur
        struct Stored {
            QColor color;
            std::array<int, 3> lab;
            bool found;
        };
        for (const Stored& c : {Stored{{255, 0, 0}, {138, 80, 69}, false}, Stored{{30, 120, 200}, {124, -4, -50}, false}, Stored{{0, 255, 255}, {232, -51, -15}, false},
                                Stored{{255, 0, 255}, {154, 93, -61}, false}, Stored{{200, 100, 50}, {138, 38, 46}, true}, Stored{{0, 0, 255}, {75, 68, -112}, true},
                                Stored{{64, 64, 64}, {69, 0, 0}, true}, Stored{{255, 255, 255}, {255, 0, 0}, true}, Stored{{0, 0, 0}, {0, 0, 0}, true}}) {
            fresh(Lab, U8);
            const auto lab = [&] {
                std::array<float, 4> px{};
                const img::Plane& p = *s->paintTarget();
                img::readNative(p.pixels, s->doc().color, {20 - p.x, 20 - p.y, 1, 1}, px.data());
                return std::array{int(std::lround(px[0] * 255)), int(std::lround(px[1] * 255)) - 128, int(std::lround(px[2] * 255)) - 128};
            };
            const auto same = [&](const std::array<int, 3>& want) {
                const auto got = lab();
                if (got != want) qWarning("%s : %d %d %d", qPrintable(c.color.name()), got[0], got[1], got[2]);
                return got == want;
            };
            w.tools().foreground = c.color;
            w.tools().background = QColor(0, 255, 0);
            w.tools().autoErase = true;
            click();
            QVERIFY(same(c.lab));
            click();
            QVERIFY(same(c.found ? std::array{224, -79, 80} : c.lab));
            QVERIFY(s->fill(toToolColor(c.color), {}, QStringLiteral("Remplir")));
            QVERIFY(same(c.lab));
        }
        // À 50 %, ou par un autre outil, le niveau le plus proche
        w.tools().foreground = QColor(255, 0, 0);
        fresh(Lab, U8);
        w.tools().pencil.opacity = .5f;
        click();
        std::array<float, 4> px{};
        img::readNative(s->paintTarget()->pixels, s->doc().color, {20 - s->paintTarget()->x, 20 - s->paintTarget()->y, 1, 1}, px.data());
        QVERIFY(std::lround(px[0] * 255) == 138 && std::lround(px[1] * 255) == 209 && std::lround(px[2] * 255) == 198);
        w.tools().autoErase = false;
    }

    // La pression d'opacité du Crayon active le Transfert pour le trait, sans modifier la case mémorisée (#23682).
    void pencilTransfer()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(240, 100, true);
        auto* s = canvas->session();
        s->addLayer();
        QTRY_VERIFY(canvas->width() > 50);
        auto& tools = w.tools();
        auto* panel = w.findChild<BrushSettingsPanel*>();
        auto* section = panel->findChild<QListWidget*>(QStringLiteral("brushSettingsSections"))->item(6);
        for (bool initial : {false, true}) {
            tools.pencil.transfer.enabled = initial;
            tools.pencil.pressureOpacity = true;
            w.setTool(Tool::Pencil);
            QCOMPARE(section->checkState(), Qt::Checked);
            section->setCheckState(Qt::Unchecked);
            QCOMPARE(section->checkState(), Qt::Checked);
            QCOMPARE(tools.pencil.transfer.enabled, initial);
            tools.pencil.pressureOpacity = false;
            panel->refresh();
            QCOMPARE(section->checkState(), initial ? Qt::Checked : Qt::Unchecked);
        }
        const auto click = [&](int row) {
            int lowest = 255, highest = 0;
            for (int i = 0; i < 24; ++i) {
                const int x = 10 + 9 * i;
                QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({x + 0.5, row + 0.5}).toPoint());
                const int a = s->doc().layer(1).pixels.pixel(x, row).a;
                lowest = std::min(lowest, a);
                highest = std::max(highest, a);
            }
            return highest - lowest;
        };
        auto& pencil = tools.pencil;
        pencil.size = 5;
        pencil.pressureOpacity = true;
        pencil.transfer.enabled = false;
        pencil.transfer.opacity.jitter = 1;
        panel->refresh();
        QVERIFY(click(20) > 25);
        QVERIFY(!pencil.transfer.enabled);
        // Le bouton de pression coche aussi le Transfert du Pinceau (PhotoCraft #25342), mais n'active pas ses variations.
        tools.brush = pencil;
        w.setTool(Tool::Brush);
        QCOMPARE(section->checkState(), Qt::Checked);
        QCOMPARE(click(45), 0);
        QCOMPARE(s->doc().layer(1).pixels.pixel(10, 45).a, 255);
        tools.eraser = pencil;
        tools.eraserMode = EraserMode::Pencil;
        w.setTool(Tool::Eraser);
        QCOMPARE(section->checkState(), Qt::Unchecked);
        QCOMPARE(click(45), 0);
        QCOMPARE(s->doc().layer(1).pixels.pixel(10, 45).a, 0);
    }

    void pencilAndEraserModes()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true);
        Session* s = canvas->session();
        s->addLayer();
        QTRY_VERIFY(canvas->width() > 50);
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };

        QTest::keyClick(&w, Qt::Key_B);
        for (int i = 0; i < 5 && w.tools().tool != Tool::Pencil; ++i) QTest::keyClick(&w, Qt::Key_B, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::Pencil);
        QCOMPARE(w.tools().pencil.size, 1.0f); // 1 px par défaut, comme Photoshop
        QCheckBox* autoErase = nullptr;
        for (QCheckBox* c : w.findChild<OptionsBar*>()->findChildren<QCheckBox*>())
            if (c->text() == QStringLiteral("Effacement automatique") && c->isVisible()) autoErase = c;
        QVERIFY(autoErase);
        // Trait de 5 px : aucun pixel à demi peint
        w.tools().pencil.size = 5;
        w.tools().foreground = QColor(0, 0, 255);
        w.tools().background = QColor(255, 255, 0);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(30.4, 30.6));
        int partial = 0, full = 0;
        for (int y = 20; y < 40; ++y)
            for (int x = 20; x < 40; ++x) {
                const uint8_t a = d.layer(1).pixels.pixel(x, y).a;
                partial += a != 0 && a != 255;
                full += a == 255;
            }
        QVERIFY(partial == 0 && full > 9);
        // Effacement automatique : parti du bleu (premier plan), le trait peint le jaune (arrière-plan)
        autoErase->setChecked(true);
        QVERIFY(w.tools().autoErase);
        w.tools().pencil.size = 5; // la barre a repris sa propre taille en appliquant la case
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(31.5, 31.5)); // dans le bleu, pas au même point (double-clic)
        QCOMPARE(s->render().pixelColor(31, 31), QColor(255, 255, 0));
        // ... parti d'ailleurs, il peint le premier plan
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(70.5, 70.5));
        QCOMPARE(s->render().pixelColor(70, 70), QColor(0, 0, 255));
        // Maj + clic : la ligne garde la couleur du premier trait, bien qu'elle parte d'un pixel qu'il vient de peindre ; une
        // couleur changée commence une nouvelle suite (PhotoCraft f24fbcc0a2 #20494, b92a870733)
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(70.5, 85.5));
        QCOMPARE(s->render().pixelColor(70, 80), QColor(0, 0, 255));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(85.5, 85.5));
        QCOMPARE(s->render().pixelColor(80, 85), QColor(0, 0, 255));
        w.tools().background = QColor(0, 255, 0);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(85.5, 70.5));
        QCOMPARE(s->render().pixelColor(85, 76), QColor(0, 255, 0));

        // Gomme en mode Pavé : carré de 16 pixels d'écran, opacité grisée
        d.layer(1).pixels.fillRect({0, 0, 100, 100}, {255, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 100, 100));
        w.setTool(Tool::Eraser);
        QComboBox* mode = nullptr;
        for (QComboBox* c : w.findChild<OptionsBar*>()->findChildren<QComboBox*>())
            if (c->isVisible() && c->findText(QStringLiteral("Carré")) >= 0) mode = c;
        QVERIFY(mode);
        mode->setCurrentIndex(mode->findText(QStringLiteral("Carré")));
        QCOMPARE(w.tools().eraserMode, EraserMode::Block);
        w.tools().eraser.opacity = 0.2f; // ignorée par le pavé
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 50));
        const double side = 16.0 / canvas->zoom();
        QCOMPARE(d.layer(1).pixels.pixel(50, 50).a, uint8_t(0));
        QCOMPARE(d.layer(1).pixels.pixel(static_cast<int>(50 - side), 50).a, uint8_t(255));
        // Mode Crayon : bord net
        mode->setCurrentIndex(mode->findText(QStringLiteral("Crayon")));
        w.tools().eraser.opacity = 1;
        w.tools().eraser.size = 9;
        w.tools().eraser.hardness = 0;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20.5, 80.5));
        partial = 0;
        for (int y = 70; y < 90; ++y)
            for (int x = 10; x < 30; ++x) {
                const uint8_t a = d.layer(1).pixels.pixel(x, y).a;
                partial += a != 0 && a != 255;
            }
        QCOMPARE(partial, 0);
        QCOMPARE(d.layer(1).pixels.pixel(20, 80).a, uint8_t(0));

        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            w.setTool(Tool::Pencil);
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/crayon.png"));
        }
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // La vue ne demande à la pyramide que les tuiles visibles, au niveau qui correspond au zoom.
    // D'un lancement à l'autre, la colonne des panneaux garde sa largeur
    void panelWidthsKept()
    {
        QSettings().remove(QStringLiteral("window"));
        int first = 0;
        for (int k = 0; k < 4; ++k) {
            MainWindow w;
            w.resize(1400, 900);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            CanvasWidget* canvas = w.newDocument(400, 300, true);
            QTest::qWait(50);
            if (!k) first = canvas->width();
            QCOMPARE(canvas->width(), first);
            QVERIFY(w.close());
        }
    }

    // Une colonne ne s'arrête qu'à une bande de 30 pixels des documents, dont les cadres reviennent à leur place ; celle des
    // calques descend à 208 pixels, toutes les commandes de l'en-tête restant entières (PhotoCraft #28299)
    void docksLeaveAStrip()
    {
        QSettings().remove(QStringLiteral("window"));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        for (int i = 0; i < 6; ++i) w.newDocument(400, 300, true);
        auto* manager = w.findChild<ads::CDockManager*>();
        const auto dock = [&](const char* id) { return manager->findDockWidget(QLatin1String(id)); };
        auto* page = w.findChild<QWidget*>(QStringLiteral("documentsPage"));
        QVERIFY(manager && page && dock("layers"));
        // Le séparateur, dans ce sens, qui a les documents d'un côté et ce panneau de l'autre
        const auto split = [&](QWidget* panel, Qt::Orientation o) -> QSplitter* {
            for (QWidget* p = panel; p; p = p->parentWidget())
                if (auto* s = qobject_cast<QSplitter*>(p); s && s->orientation() == o && s->isAncestorOf(page)) return s;
            return nullptr;
        };
        const auto drag = [&](QSplitter* s, QWidget* panel, QPoint by) {
            int at = 0;
            while (at < s->count() && !s->widget(at)->isAncestorOf(panel)) ++at;
            QSplitterHandle* handle = s->handle(at);
            const QPoint from = handle->rect().center();
            QTest::mousePress(handle, Qt::LeftButton, {}, from);
            const QPoint start = handle->mapToGlobal(from);
            for (int k = 1; k <= 4; ++k) {
                QTest::mouseMove(handle, handle->mapFromGlobal(start + by * k / 4));
                QApplication::processEvents();
            }
            QTest::mouseRelease(handle, Qt::LeftButton, {}, handle->mapFromGlobal(start + by));
            QTest::qWait(30);
        };
        const auto frames = [&] {
            QList<QRect> out;
            for (QTabWidget* f : w.findChildren<QTabWidget*>(QStringLiteral("documentFrame"))) out << QRect(f->mapTo(&w, QPoint()), f->size());
            std::sort(out.begin(), out.end(), [](const QRect& a, const QRect& b) { return std::pair(a.y(), a.x()) < std::pair(b.y(), b.x()); });
            return out;
        };
        const auto same = [](const QList<QRect>& a, const QList<QRect>& b) {
            if (a.size() != b.size()) return false;
            for (int i = 0; i < a.size(); ++i)
                if (std::max({std::abs(a[i].left() - b[i].left()), std::abs(a[i].top() - b[i].top()), std::abs(a[i].right() - b[i].right()),
                              std::abs(a[i].bottom() - b[i].bottom())}) > 2)
                    return false;
            return true;
        };

        w.command(QStringLiteral("window.arrange.sixUp"))->trigger();
        QTest::qWait(30);
        const QList<QRect> placed = frames();
        QCOMPARE(placed.size(), 6);
        QWidget* layers = dock("layers")->widget();
        QSplitter* beside = split(layers, Qt::Horizontal);
        QVERIFY(beside);
        const int width = page->width();
        drag(beside, layers, {-2000, 0});
        QVERIFY2(page->width() > 0 && page->width() < 45, qPrintable(QString::number(page->width())));
        QCOMPARE(frames().size(), 6);
        drag(beside, layers, {width - page->width(), 0});
        QCOMPARE(page->width(), width);
        QVERIFY(same(frames(), placed));

        // Au-dessous des documents
        manager->addDockWidget(ads::BottomDockWidgetArea, dock("paths"), manager->centralWidget()->dockAreaWidget());
        QTest::qWait(50);
        QWidget* paths = dock("paths")->widget();
        QSplitter* under = split(paths, Qt::Vertical);
        QVERIFY(under);
        const QList<QRect> above = frames();
        const int height = page->height();
        drag(under, paths, {0, -2000});
        QVERIFY2(page->height() > 0 && page->height() < 45, qPrintable(QString::number(page->height())));
        QCOMPARE(frames().size(), 6);
        drag(under, paths, {0, height - page->height()});
        QCOMPARE(page->height(), height);
        QVERIFY(same(frames(), above));

        // L'en-tête des calques : chaque commande entière, à l'écart des autres
        const auto controls = [&] {
            QList<QWidget*> out;
            QWidget* list = layers->findChild<QListWidget*>();
            const int top = list->mapTo(layers, QPoint()).y();
            for (QWidget* c : layers->findChildren<QWidget*>()) {
                if (!c->isVisible() || list->isAncestorOf(c) || qobject_cast<QComboBox*>(c->parentWidget()) || qobject_cast<QAbstractSpinBox*>(c->parentWidget())) continue;
                if (qobject_cast<QComboBox*>(c) || qobject_cast<QSpinBox*>(c) || qobject_cast<QToolButton*>(c) || (qobject_cast<QLabel*>(c) && c->mapTo(layers, QPoint()).y() < top)) out << c;
            }
            return out;
        };
        const auto whole = [&](const char* when) {
            const QList<QWidget*> all = controls();
            QVERIFY2(all.size() >= (layers->findChild<QComboBox*>(QStringLiteral("layerFilterKind"))->currentIndex() ? 20 : 25), when);
            for (int i = 0; i < all.size(); ++i) {
                const QRect r(all[i]->mapTo(layers, QPoint()), all[i]->size());
                const QByteArray what = QByteArray(when) + ' ' + all[i]->metaObject()->className() + ' ' + all[i]->objectName().toUtf8() + ' ' + QByteArray::number(r.x()) + ' ' + QByteArray::number(r.width());
                QVERIFY2(layers->rect().contains(r), what.constData());
                // Une liste peut abréger son choix ; un bouton ou un intitulé a toute sa place
                if (!qobject_cast<QComboBox*>(all[i])) QVERIFY2(r.width() >= std::min(all[i]->sizeHint().width(), all[i]->maximumWidth()), what.constData());
                else QVERIFY2(r.width() >= 90, what.constData());
                for (int j = i + 1; j < all.size(); ++j)
                    QVERIFY2(!r.intersects(QRect(all[j]->mapTo(layers, QPoint()), all[j]->size())), what.constData());
            }
        };
        const auto y = [&](const char* name) {
            auto* c = layers->findChild<QWidget*>(QLatin1String(name));
            return c->mapTo(layers, c->rect().center()).y();
        };
        whole("au départ");
        for (const char* id : {"color", "swatches", "gradients", "patterns", "properties", "adjustments"}) dock(id)->toggleView(false);
        QTest::qWait(50);
        QVERIFY(dock("channels")->dockAreaWidget() == dock("layers")->dockAreaWidget());
        beside = split(layers, Qt::Horizontal);
        const auto narrow = [&](int to) { drag(beside, layers, {layers->width() - to, 0}); };
        narrow(340);
        QCOMPARE(layers->width(), 340);
        whole("large");
        QVERIFY(std::abs(y("fill") - y("lockAutoNest")) < 6 && std::abs(y("layerFilterKind") - y("layerFilterSwitch")) < 6);
        const int listTop = layers->findChild<QListWidget*>()->y();
        narrow(100);
        QVERIFY2(layers->width() > 195 && layers->width() < 215, qPrintable(QString::number(layers->width())));
        whole("étroite");
        QVERIFY(y("fill") > y("lockAutoNest") + 15);
        QVERIFY(layers->findChild<QListWidget*>()->y() > listTop + 60); // les trois lignes en deviennent six
        for (int kind = 1; kind < 10; ++kind) { // chaque filtre, dont la commande est passée dessous
            layers->findChild<QComboBox*>(QStringLiteral("layerFilterKind"))->setCurrentIndex(kind);
            QApplication::processEvents();
            whole("filtre");
        }
        layers->findChild<QComboBox*>(QStringLiteral("layerFilterKind"))->setCurrentIndex(0);
        narrow(340);
        whole("élargie");
        QCOMPARE(layers->findChild<QListWidget*>()->y(), listTop);
        QVERIFY(std::abs(y("fill") - y("lockAutoNest")) < 6);
        // Les autres onglets de la colonne tiennent aussi dans cette largeur
        narrow(100);
        dock("channels")->setAsCurrentTab();
        QTest::qWait(30);
        QVERIFY(dock("channels")->widget()->width() < 215);
        for (QToolButton* b : dock("channels")->widget()->findChildren<QToolButton*>())
            if (b->isVisible()) QVERIFY(QRect(QPoint(), dock("channels")->widget()->size()).contains(QRect(b->mapTo(dock("channels")->widget(), QPoint()), b->size())));
    }

    void viewTiles()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(4000, 3000, true);
        canvas->session()->addLayer(); // comme dans Photoshop, un nouveau document n'a que l'arrière-plan
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        QVERIFY(!canvas->usesGpu()); // hors écran : affichage logiciel
        canvas->fitToWindow(); // un document s'ouvre au palier de zoom qui tient

        // Zoom d'ajustement (moins de 25 %) : niveau réduit, peu de tuiles, interpolation
        QVERIFY(canvas->zoom() < 0.25);
        CanvasWidget::Frame f = canvas->frame(canvas->rect());
        QVERIFY(!f.tiles.empty() && f.tiles.size() <= 12);
        QVERIFY(f.smooth);
        QCOMPARE(int(f.tiles.front().key >> 48), 2); // niveau 2 : quatre fois plus petit
        // Les tuiles couvrent exactement le document dans la vue
        QRectF covered;
        for (const CanvasWidget::TileQuad& q : f.tiles) covered |= q.target;
        QVERIFY(std::abs(covered.width() - f.document.width()) < 0.01 && std::abs(covered.height() - f.document.height()) < 0.01);

        // À 100 % : niveau 0, pixels nets, seulement les tuiles de la zone visible
        canvas->zoomActual();
        f = canvas->frame(canvas->rect());
        // Chaque texture porte un texel de ses voisines ; au bord du document, le sien est répété
        {
            const auto left = std::find_if(f.tiles.begin(), f.tiles.end(), [](const CanvasWidget::TileQuad& q) { return q.known[5] && q.around[5]; });
            QVERIFY(left != f.tiles.end());
            CanvasWidget::TileQuad q = *left;
            auto own = std::make_shared<img::Tile>(), right = std::make_shared<img::Tile>();
            std::fill(own->px.begin(), own->px.end(), uint8_t(40));
            std::fill(right->px.begin(), right->px.end(), uint8_t(200));
            q.tile = own;
            q.source = QRectF(0, 0, img::kTile, img::kTile);
            q.around = {};
            q.known = {};
            q.around[5] = right;
            q.known[5] = q.known[3] = true; // à gauche, une voisine transparente
            const auto texture = GlView::borderedTile(q);
            const int side = GlView::kTextureSide;
            const auto value = [&](int x, int y) { return int(texture[size_t(y * side + x) * 4]); };
            QCOMPARE(int(texture.size()), side * side * 4);
            QCOMPARE(value(side - 1, 100), 200);
            QCOMPARE(value(side - 2, 100), 40);
            QCOMPARE(value(0, 100), 0);
            QCOMPARE(value(100, 0), 40);
            QCOMPARE(value(100, side - 1), 40);
        }
        QVERIFY(!f.smooth);
        QCOMPARE(int(f.tiles.front().key >> 48), 0);
        QVERIFY(f.tiles.size() < 4000 / 256 * (3000 / 256));

        // Une zone qui ne touche pas le document ne demande rien
        QVERIFY(canvas->frame(QRect(-100000, -100000, 10, 10)).tiles.empty());

        // Après un trait, la tuile touchée change de version ; les autres non
        const auto versionAt = [&](QPointF docPos) -> uint64_t {
            const QPointF v = canvas->fromDoc(docPos);
            for (const CanvasWidget::TileQuad& q : canvas->frame(canvas->rect()).tiles)
                if (q.target.contains(v)) return q.version;
            return 0;
        };
        const QPointF near = canvas->toDoc(canvas->rect().center()), far = near + QPointF(300, 0);
        const uint64_t nearBefore = versionAt(near), farBefore = versionAt(far);
        QVERIFY(nearBefore != 0 && farBefore != 0);
        w.tools().brush.size = 10;
        w.tools().brush.hardness = 1;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->rect().center());
        QVERIFY(versionAt(near) != nearBefore);
        QCOMPARE(versionAt(far), farBefore);

        // L'image affichée est bien celle du document : la capture montre le point peint
        const QColor shown = canvas->grab().toImage().pixelColor(canvas->rect().center());
        QCOMPARE(shown, w.tools().foreground);

        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Panneau Informations : le cadre, même celui de départ, remplace la sélection (#3145).
    void cropInfoPanel()
    {
        MainWindow w;
        w.resize(1400, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(400, 300, true);
        QTRY_VERIFY(c->width() > 500);
        auto* s = c->session();
        s->doc().resolution = 100;
        const int saved = Preferences::load().rulerUnit;
        const auto restore = qScopeGuard([&] { w.setRulerUnit(saved); });
        w.setRulerUnit(0);
        auto* info = w.findChild<InfoPanel*>();
        auto* presets = w.findChild<QComboBox*>(QStringLiteral("cropPreset"));
        auto* reset = w.findChild<QToolButton*>(QStringLiteral("cropReset"));
        QVERIFY(info && presets && reset);
        const auto check = [&](const QString& width, const QString& height) {
            const QString text = info->text();
            QVERIFY2(text.contains(QStringLiteral("L : %1 H : %2 ").arg(width, height)), qPrintable(text));
        };
        w.setTool(Tool::Crop);
        check("400", "300");
        s->selectMask(img::Mask::rect(400, 300, {60, 70, 200, 120}), QStringLiteral("Sélection"));
        check("200", "120");
        emit presets->activated(presets->findText(QStringLiteral("5 : 7")));
        QVERIFY(c->cropPending()); // choisie sur une sélection, la proportion commence le recadrage (PhotoCraft #27222)
        check("214", "300");
        w.setRulerUnit(1);
        check("2.140", "3.000"); // arrondi au pixel avant la conversion en pouces
        w.setRulerUnit(0);
        c->cancelCrop();
        w.setTool(Tool::Brush);
        check("200", "120");
        s->setRuler(img::Document::RulerLine{20, 50, 80, 35});
        w.setTool(Tool::Ruler);
        check("60", "-15");
        w.setTool(Tool::Crop);
        check("200", "120");
        reset->click();
        check("200", "120");
        s->deselect();
        check("400", "300");

        // Deux valeurs intermédiaires, avant le relâchement du bouton de la souris.
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        c->setFocus();
        const auto at = [&](double x, double y) { return c->viewRotation().map(c->fromDoc({x, y})).toPoint(); };
        const auto move = [&](QPoint p, Qt::KeyboardModifiers mods = {}) {
            QMouseEvent event(QEvent::MouseMove, QPointF(p), c->mapToGlobal(QPointF(p)), Qt::NoButton, Qt::LeftButton, mods);
            QApplication::sendEvent(c, &event);
        };
        QTest::mousePress(c, Qt::LeftButton, {}, at(60, 50));
        move(at(140, 110));
        check("80", "60");
        move(at(220, 150));
        check("160", "100");
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(220, 150));
        w.setRulerUnit(6);
        check("40.0%", "33.3%");
        w.setRulerUnit(0);
        const QPoint center = at(140, 100);
        QTest::mousePress(c, Qt::LeftButton, Qt::ShiftModifier, center + QPoint(100, 0));
        move(center + QPoint(0, 100), Qt::ShiftModifier);
        QTest::mouseRelease(c, Qt::LeftButton, Qt::ShiftModifier, center + QPoint(0, 100));
        QCOMPARE(c->cropFrame().angle, -90.);
        check("160", "100");
        QTest::keyClick(c, Qt::Key_P);
        QTest::keyClick(c, Qt::Key_X);
        check("100", "160");
        QVERIFY(c->stepCrop(-1));
        check("160", "100");
        QVERIFY(c->stepCrop(1));
        check("100", "160");
        c->cancelCrop();
        check("400", "300");

        // Les dimensions de sortie ne s'affichent qu'une fois le recadrage appliqué.
        auto& crop = w.tools().crop;
        crop.ratio = CropSettings::Size;
        crop.width = {80, 0};
        crop.height = {40, 0};
        c->refitCrop();
        check("400", "200");
        c->commitCrop();
        check("80", "40");
        w.setTool(Tool::Brush);
        check("–", "–");
    }

    // Accueil et le sélecteur d'outils prédéfinis sont grisés pendant une saisie, une transformation et un cadre dessiné, pas
    // pour un cadre seulement mis aux proportions choisies (PhotoCraft #31225)
    void optionsBarDuringEdits()
    {
        MainWindow w;
        w.resize(1400, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(400, 300, false);
        QTRY_VERIFY(c->width() > 50);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({50, 50, 100, 100}, {200, 30, 30, 255});
        s->commit(QStringLiteral("Rouge"));
        auto* home = w.findChild<QToolButton*>(QStringLiteral("homeButton"));
        auto* picker = w.findChild<QToolButton*>(QStringLiteral("toolPresetPicker"));
        QVERIFY(home && picker);
        const auto grey = [&] { return !home->isEnabled() && !picker->isEnabled(); };
        const auto live = [&] { return home->isEnabled() && picker->isEnabled(); };
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b) {
            QTest::mousePress(c, Qt::LeftButton, {}, at(a.x(), a.y()));
            QTest::mouseMove(c, at((a.x() + b.x()) / 2, (a.y() + b.y()) / 2));
            QTest::mouseMove(c, at(b.x(), b.y()));
            QTest::mouseRelease(c, Qt::LeftButton, {}, at(b.x(), b.y()));
        };
        QVERIFY(live());
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(c->isTransforming() && grey());
        c->cancelTransform();
        QVERIFY(live());
        w.setTool(Tool::Type);
        QTest::mouseClick(c, Qt::LeftButton, {}, at(200, 200));
        QVERIFY(c->isEditingText() && grey());
        QTest::keyClick(c, Qt::Key_Escape);
        QVERIFY(!c->isEditingText() && live());
        // Recadrage : une taille choisie seule ne grise rien ; un cadre dessiné, si, et une proportion choisie ensuite n'y change rien
        w.setTool(Tool::Crop);
        QVERIFY(live());
        auto& crop = w.tools().crop;
        crop.ratio = CropSettings::Size;
        crop.width = {200, 0};
        crop.height = {100, 0};
        c->refitCrop();
        QVERIFY(c->cropPending() && live());
        drag({120, 110}, {240, 180});
        QVERIFY(c->cropDrawn() && grey());
        const img::CropFrame drawn = c->cropFrame();
        crop.height = {200, 0};
        c->refitCrop();
        QVERIFY(grey());
        // Un cadre dessiné garde sa largeur, la hauteur suit (PhotoCraft #32932)
        QCOMPARE(c->cropFrame().width(), drawn.width());
        QCOMPARE(c->cropFrame().height(), drawn.width());
        QVERIFY(c->stepCrop(-1) && grey());
        QVERIFY(c->stepCrop(-1) && c->cropPending() && live());
        QVERIFY(c->stepCrop(1) && grey());
        c->cancelCrop();
        QVERIFY(live());
        crop.clear();
        s->setUnsaved(false);
    }

    // Filtre › Divers dans l'ordre de PhotoCraft (#30328) : Passe-haut avant TSL/TSI
    void otherFiltersOrder()
    {
        MainWindow w;
        const QMenu* other = nullptr;
        for (const QMenu* menu : w.findChildren<QMenu*>())
            if (menu->actions().contains(w.command(QStringLiteral("filter.other.highPass")))) other = menu;
        QVERIFY(other);
        QStringList ids;
        for (QAction* a : other->actions())
            for (const char* id : {"custom", "highPass", "hsbHsl", "maximum", "minimum", "offset"})
                if (a == w.command(QStringLiteral("filter.other.") + QLatin1String(id))) ids << QLatin1String(id);
        QCOMPARE(ids, QStringLiteral("custom highPass hsbHsl maximum minimum offset").split(u' '));
    }

    void cropSelectionPreset()
    {
        QSettings().remove(QStringLiteral("taskBar"));
        MainWindow w;
        w.resize(1400, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(400, 300, true);
        auto* s = c->session();
        w.setTool(Tool::Crop);
        auto* bar = w.findChild<QComboBox*>(QStringLiteral("cropPreset"));
        const auto task = [&] { return w.taskBar()->findChild<QComboBox*>(QStringLiteral("cropTaskBarPreset")); };
        const QString selection = QStringLiteral("Sélection");
        QVERIFY(bar && task());
        QCOMPARE(bar->findText(selection), -1);
        s->selectMask(img::Mask::rect(400, 300, {30, 40, 100, 60}), selection);
        const int steps = s->history().index();
        QCOMPARE(bar->findText(selection), 0);
        QCOMPARE(bar->currentText(), selection);
        QCOMPARE(task()->currentText(), selection);
        QVERIFY(!c->cropPending());

        // Activer la ligne déjà affichée engage le cadre, sans recadrer le document.
        emit task()->activated(0);
        QVERIFY(c->cropPending());
        QCOMPARE(c->cropRect(), QRect(30, 40, 100, 60));
        QCOMPARE(s->docRect().size(), QSize(400, 300));
        QVERIFY(s->doc().hasSelection());
        QCOMPARE(bar->findText(selection), -1);
        QCOMPARE(task()->currentText(), QStringLiteral("Proportions"));
        w.command(QStringLiteral("edit.undo"))->trigger();
        QVERIFY(!c->cropPending());
        QCOMPARE(bar->currentText(), selection);
        QCOMPARE(task()->currentText(), selection);
        w.command(QStringLiteral("edit.redo"))->trigger();
        QVERIFY(c->cropPending());
        QCOMPARE(s->history().index(), steps);
        c->cancelCrop();
        QCOMPARE(bar->currentText(), selection);
        const int square = bar->findText(QStringLiteral("1 : 1 (carré)"));
        QVERIFY(square > 0);
        emit bar->activated(square);
        QCOMPARE(bar->findText(selection), -1);
        QCOMPARE(c->cropRect(), QRect(50, 0, 300, 300));
        QVERIFY(c->cropPending());
        // La proportion gardée ne touche pas le cadre de la sélection (PhotoCraft #27222) ; la choisir de nouveau donne le plus grand cadre
        // de cette proportion, centré dans l'image (#11011)
        c->cancelCrop();
        w.setTool(Tool::Brush);
        w.setTool(Tool::Crop);
        QVERIFY(!c->cropPending());
        QCOMPARE(c->cropRect(), QRect(30, 40, 100, 60));
        QCOMPARE(bar->currentText(), selection);
        emit bar->activated(bar->findText(QStringLiteral("1 : 1 (carré)")));
        QCOMPARE(c->cropRect(), QRect(50, 0, 300, 300));
        c->cancelCrop();
        emit bar->activated(bar->findText(QStringLiteral("Proportions")));
        QCOMPARE(bar->currentText(), selection);
        s->deselect();
        QCOMPARE(bar->findText(selection), -1);
        s->undo();
        QCOMPARE(bar->currentText(), selection);
        emit bar->activated(0);
        c->commitCrop();
        QCOMPARE(s->docRect().size(), QSize(100, 60));
        QVERIFY(!s->doc().hasSelection() && !c->cropPending());
        QCOMPARE(bar->findText(selection), -1);
        s->undo();
        QCOMPARE(bar->currentText(), selection);
        w.newDocument(200, 150, true);
        QCOMPARE(bar->findText(selection), -1);
        QCOMPARE(task()->findText(selection), -1);
    }

    void cropFieldRanges()
    {
        MainWindow w;
        w.resize(1500, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(400, 300, true);
        w.setTool(Tool::Crop);
        auto& crop = w.tools().crop;
        auto* bar = w.findChild<QComboBox*>(QStringLiteral("cropPreset"));
        auto* width = w.findChild<QLineEdit*>(QStringLiteral("cropWidth"));
        auto* height = w.findChild<QLineEdit*>(QStringLiteral("cropHeight"));
        auto* dpi = w.findChild<QLineEdit*>(QStringLiteral("cropResolution"));
        auto* unit = w.findChild<QComboBox*>(QStringLiteral("cropUnit"));
        QVERIFY(bar && width && height && dpi && unit);
        QStringList warnings;
        QTimer timer;
        connect(&timer, &QTimer::timeout, &timer, [&] {
            auto* dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!dialog) return;
            warnings << dialog->text();
            dialog->accept();
        });
        timer.start(5);
        const auto type = [&](QLineEdit* field, const QString& text, int alerts, Qt::Key key = Qt::Key_Return) {
            warnings.clear();
            field->setFocus();
            field->selectAll();
            if (text.isEmpty()) QTest::keyClick(field, Qt::Key_Backspace);
            else QTest::keyClicks(field, text);
            QTest::keyClick(field, key);
            emit field->editingFinished(); // perdre le focus après Entrée ne répète pas l'alerte
            QCOMPARE(warnings.size(), alerts);
        };
        // Valeurs mesurées de PhotoCraft (#19769, #19770). Un zéro tapé diffère du champ vide.
        type(width, QStringLiteral("0,125"), 1, Qt::Key_Tab);
        QCOMPARE(crop.sideWidth, 1.);
        QVERIFY(warnings.join(' ').contains(QStringLiteral("300000")));
        type(height, QStringLiteral("300001"), 1);
        QCOMPARE(crop.sideHeight, 300000.);
        type(width, QStringLiteral("1,5"), 0);
        QCOMPARE(crop.sideWidth, 1.5);
        type(height, QStringLiteral("0"), 1);
        QCOMPARE(crop.sideHeight, 1.);
        type(height, {}, 0);
        QCOMPARE(crop.ratio, CropSettings::Free);
        QCOMPARE(crop.sideHeight, 0.);
        emit bar->activated(bar->findText(QStringLiteral("L x H x Résolution")));
        // De 1 à 300 000 pixels à la Résolution, à 72 px/in sans elle ; trop court : la longueur d'avant (#27137)
        const auto says = [&](const char* low, const char* high, bool restored) {
            const QString text = warnings.join(' ');
            return text.contains(QLatin1String(low)) && text.contains(QLatin1String(high)) && text.contains(QStringLiteral("dernière valeur valide")) == restored;
        };
        type(dpi, QStringLiteral("300"), 0);
        type(width, QStringLiteral("0.001 in"), 1); // un champ vide : un pixel
        QCOMPARE(crop.width, (CropLength{1, 0}));
        QVERIFY(says("1 px", "300000 px", true));
        type(width, QStringLiteral("2000 in"), 1);
        QCOMPARE(crop.width, (CropLength{1000, 1}));
        QVERIFY(says(QLocale().decimalPoint() == QLatin1String(",") ? "0,003 in" : "0.003 in", "1000 in", false));
        type(width, QStringLiteral("12,345"), 0);
        QCOMPARE(crop.width, (CropLength{12.345, 1}));
        type(width, QStringLiteral("0.001"), 1);
        QCOMPARE(crop.width, (CropLength{12.345, 1}));
        QVERIFY(says(QLocale().decimalPoint() == QLatin1String(",") ? "0,003 in" : "0.003 in", "1000 in", true));
        type(width, QStringLiteral("0.003"), 0);
        type(height, QStringLiteral("25.4 cm"), 0);
        type(height, QStringLiteral("0,001 cm"), 1);
        QCOMPARE(crop.height, (CropLength{25.4, 2}));
        type(height, QStringLiteral("3000"), 1);
        QCOMPARE(crop.height, (CropLength{2540, 2}));
        type(height, QStringLiteral("25.4 cm"), 0);
        type(height, QStringLiteral("invalide"), 1);
        QCOMPARE(crop.height, (CropLength{25.4, 2}));
        QVERIFY(warnings.join(' ').contains(QStringLiteral("dernière valeur valide")));
        type(height, QStringLiteral("30000 mm"), 1);
        QCOMPARE(crop.height, (CropLength{25400, 3}));
        type(height, QStringLiteral("0 px"), 1);
        QCOMPARE(crop.height, (CropLength{25400, 3}));
        type(height, QStringLiteral("300001 px"), 1);
        QCOMPARE(crop.height, (CropLength{300000, 0}));
        type(dpi, QStringLiteral("150"), 0);
        type(width, QStringLiteral("2500 in"), 1);
        QCOMPARE(crop.width, (CropLength{2000, 1}));
        type(dpi, {}, 0);
        type(width, QStringLiteral("4000 in"), 0);
        QCOMPARE(crop.width, (CropLength{4000, 1}));
        type(width, QStringLiteral("4500 in"), 1);
        QCOMPARE(crop.width, (CropLength{4166.667, 1}));
        type(width, QStringLiteral("100 px"), 0);
        type(height, QStringLiteral("100 px"), 0);
        crop.height.value = 1e9; // un ancien réglage prédéfini : contrôlé à la validation
        type(dpi, QStringLiteral("1000000001"), 1);
        QCOMPARE(crop.resolution, 1e9);
        // À la validation on contrôle les pixels et la résolution en px/in avant toute conversion en entier.
        QSignalSpy messages(c, &CanvasWidget::message);
        c->commitCrop();
        QVERIFY(c->cropPending() && messages.size() == 1);
        QVERIFY(messages.takeFirst()[0].toString().contains(QStringLiteral("300000")));
        type(width, QStringLiteral("200 px"), 0);
        type(height, QStringLiteral("100 px"), 0);
        unit->setCurrentIndex(1);
        emit unit->activated(1); // convertit la résolution (PhotoCraft #11977)
        type(dpi, QStringLiteral("4000"), 0);
        c->commitCrop();
        QVERIFY(c->cropPending() && messages.size() == 1);
        QCOMPARE(c->session()->docRect().size(), QSize(400, 300));
        type(dpi, QStringLiteral("100,125"), 0);
        QCOMPARE(crop.resolution, 100.13);
        c->commitCrop();
        QCOMPARE(c->session()->docRect().size(), QSize(200, 100));
        QCOMPARE(c->session()->doc().resolution, 100.13 * 2.54);
    }

    // Échap ou Entrée cachent le cadre ; un clic le remontre autour du document, un glisser en trace un autre (PhotoCraft #27080)
    void cropHiddenFrame()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        for (const bool classic : {true, false})
            for (const Qt::Key end : {Qt::Key_Escape, Qt::Key_Return}) {
                auto* c = w.newDocument(200, 100, true);
                QTRY_VERIFY(c->width() > 400);
                auto* s = c->session();
                w.setTool(Tool::Brush);
                w.setTool(Tool::Crop);
                w.tools().crop.classic = classic;
                w.command(QStringLiteral("view.actualPixels"))->trigger();
                c->setFocus();
                const auto drag = [&](QPointF a, QPointF b) {
                    QTest::mousePress(c, Qt::LeftButton, {}, c->fromDoc(a).toPoint());
                    for (const QPointF& p : {(a + b) / 2, b}) {
                        const QPointF pos = c->fromDoc(p).toPoint();
                        QMouseEvent move(QEvent::MouseMove, pos, c->mapToGlobal(pos), Qt::NoButton, Qt::LeftButton, {});
                        QApplication::sendEvent(c, &move);
                    }
                    QTest::mouseRelease(c, Qt::LeftButton, {}, c->fromDoc(b).toPoint());
                };
                QVERIFY(!c->cropHidden()); // l'outil montre d'abord son cadre
                const QImage shown = canvasView(c);
                drag({20, 15}, {140, 85});
                QVERIFY(c->cropPending());
                QTest::keyClick(c, end);
                const QSize size = end == Qt::Key_Return ? QSize(120, 70) : QSize(200, 100);
                QCOMPARE(s->docRect().size(), size);
                QVERIFY(c->cropHidden() && !c->cropPending());
                const int steps = s->history().index();
                QTest::keyClick(c, Qt::Key_Return); // rien à recadrer
                QCOMPARE(s->history().index(), steps);
                const QImage hidden = canvasView(c);
                if (end == Qt::Key_Escape) QVERIFY(hidden != shown);
                QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({20, 15}).toPoint());
                QVERIFY(!c->cropHidden() && !c->cropPending());
                QCOMPARE(c->cropRect(), QRect(QPoint(), size));
                QVERIFY(canvasView(c) != hidden);
                QCOMPARE(s->history().index(), steps);
                drag({double(size.width()), size.height() / 2.}, {size.width() - 10., size.height() / 2.}); // ses poignées servent
                QVERIFY(c->cropPending() && c->cropRect().width() < size.width() && c->cropRect().height() == size.height());
                QTest::keyClick(c, Qt::Key_Escape);
                QVERIFY(c->cropHidden());
                drag({40, 24}, {80, 59});
                QCOMPARE(c->cropRect(), QRect(40, 24, 40, 35));
                c->cancelCrop();
                c->refitCrop(); // une proportion choisie le remontre
                QVERIFY(!c->cropHidden());
                c->cancelCrop();
                w.setTool(Tool::Brush);
                w.setTool(Tool::Crop);
                QVERIFY(!c->cropHidden());
                w.tools().crop.classic = false;
            }
    }

    void cropArtboards()
    {
        const auto make = [](const std::vector<img::Rect>& bounds) {
            img::Document doc(100, 80);
            std::vector<img::Layer> boards;
            for (const auto& r : bounds) {
                auto& b = boards.emplace_back();
                b.group = true;
                b.artboard = img::Artboard{r};
            }
            doc.restore(std::move(boards), 0, {});
            return doc;
        };
        const img::Rect full{0, 0, 100, 80}, partial{60, 10, 30, 40};
        for (bool cut : {false, true}) {
            Session s(make({full}), QStringLiteral("Plans"));
            Session::CropOptions options;
            options.deletePixels = cut;
            for (const auto& f : {img::CropFrame{20, 10, 80, 50}, img::CropFrame{-10, -5, 120, 90}, img::CropFrame{20, 10, 80, 50, 10}}) {
                s.cropFrame(f, options);
                QVERIFY(s.doc().layer(0).artboard->rect == s.doc().bounds());
                s.undo();
                QVERIFY(s.doc().layer(0).artboard->rect == full);
                s.redo();
                QVERIFY(s.doc().layer(0).artboard->rect == s.doc().bounds());
                s.undo();
            }
            options.fitArtboard = false; // Image › Recadrer ne redimensionne pas le plan
            s.cropFrame({20, 10, 80, 50}, options);
            QVERIFY(s.doc().layer(0).artboard->rect == full.translated(-20, -10));
        }
        for (const auto& boards : {std::vector{partial}, std::vector{full, partial}}) {
            Session s(make(boards), QStringLiteral("Plans"));
            s.cropFrame({20, 10, 80, 50}, {});
            for (int i = 0; i < s.doc().layerCount(); ++i)
                QVERIFY(s.doc().layer(i).artboard->rect == boards[static_cast<size_t>(i)].translated(-20, -10));
        }
    }

    // Au-delà du canevas, la couleur d'arrière-plan et les pixels cachés du calque
    // correspondent à ce qu'on retrouve après validation.
    void cropOutside()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(240, 160, true);
        QTRY_VERIFY(c->width() > 400);
        auto* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({-20, 20, 20, 20}, {0, 255, 0, 255});
        s->commit(QStringLiteral("Pixels cachés"));
        w.tools().background = Qt::red;
        w.setTool(Tool::Crop);
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        c->setFocus();
        for (int i = 0; i < 4; ++i) QTest::keyClick(c, Qt::Key_Right, Qt::ShiftModifier);
        QCOMPARE(c->cropRect(), QRect(-40, 0, 240, 160));
        const auto seen = [&](int x) {
            const QPointF at = c->viewRotation().map(c->fromDoc({double(x), 30}));
            return canvasView(c).pixelColor((at * c->devicePixelRatioF()).toPoint());
        };
        QCOMPARE(seen(-30), QColor(Qt::red));
        QCOMPARE(seen(-10), QColor(Qt::green));
        QTest::keyClick(c, Qt::Key_P);
        QVERIFY(seen(-10) != QColor(Qt::green));
        QTest::keyClick(c, Qt::Key_P);
        QTest::keyClick(c, Qt::Key_Return);
        QCOMPARE(s->render().pixelColor(10, 30), QColor(Qt::red));
        QCOMPARE(s->render().pixelColor(30, 30), QColor(Qt::green));
    }

    // Mode image : les coordonnées du cadre sont celles des pixels qui seront gardés, même si
    // c'est l'image qui se déplace à l'écran. Les gestes passent par plusieurs positions intermédiaires.
    void cropPreview()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(400, 300, true);
        QTRY_VERIFY(c->width() > 500);
        auto* s = c->session();
        ViewExtras extras = c->extras();
        extras.snap = false;
        c->setExtras(extras);
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        w.setTool(Tool::Crop);
        c->setFocus();
        auto& options = w.tools().crop;
        QVERIFY(!options.classic && options.autoCenter);
        s->doc().layer(0).pixels.fillRect({110, 107, 10, 10}, {0, 0, 255, 255});
        s->commit(QStringLiteral("Repère bleu"));
        const auto at = [&](double x, double y) { return c->viewRotation().map(c->fromDoc({x, y})).toPoint(); };
        const auto corner = [&](int part) {
            const auto h = c->cropFrame().corner(part);
            return at(h.x, h.y);
        };
        const auto drag = [&](QPoint a, QPoint b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(c, Qt::LeftButton, mods, a);
            for (const QPoint p : {(a + b) / 2, b, b}) {
                QMouseEvent move(QEvent::MouseMove, QPointF(p), c->mapToGlobal(QPointF(p)), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(c, &move);
            }
            QTest::mouseRelease(c, Qt::LeftButton, mods, b);
        };
        const int steps = s->history().index();
        const QPoint origin = at(0, 0);
        QTest::keyClick(c, Qt::Key_Right);
        QCOMPARE(c->cropRect(), QRect(-1, 0, 400, 300));
        QCOMPARE(at(0, 0), origin + QPoint(1, 0));
        QTest::keyClick(c, Qt::Key_Escape);
        QCOMPARE(at(0, 0), origin);
        drag(at(60, 50), at(220, 150));
        QCOMPARE(c->cropRect(), QRect(60, 50, 160, 100));
        const QPoint middle = at(140, 100);
        QVERIFY((middle - c->rect().center()).manhattanLength() <= 2);
        const QPoint before = corner(0);
        drag(middle, middle + QPoint(20, 10));
        QCOMPARE(c->cropRect(), QRect(40, 40, 160, 100));
        QCOMPARE(corner(0), before);
        QCOMPARE(at(140, 100), middle + QPoint(20, 10));
        QTest::keyClick(c, Qt::Key_Up, Qt::ShiftModifier);
        QCOMPARE(c->cropRect(), QRect(40, 50, 160, 100));
        QCOMPARE(corner(0), before);
        const QPoint right = corner(3);
        drag(right, right - QPoint(10, 0));
        QCOMPARE(c->cropRect(), QRect(40, 50, 140, 100));
        QCOMPARE(corner(3), right - QPoint(10, 0));
        QCOMPARE(corner(0), before + QPoint(10, 0));
        QVERIFY(c->stepCrop(-1));
        QCOMPARE(corner(0), before);
        QVERIFY(c->stepCrop(1));
        QCOMPARE(corner(3), right - QPoint(10, 0));

        // Un quart de tour de l'image vers la droite. Le cadre reste droit, sans rotation de la vue enregistrée.
        drag(middle + QPoint(100, 0), middle + QPoint(0, 100), Qt::ShiftModifier);
        QCOMPARE(c->cropFrame().angle, -90.);
        QCOMPARE(c->viewAngle(), 0.);
        QCOMPARE(corner(2) - corner(0), QPoint(140, 0));
        QCOMPARE(at(120, 100) - at(110, 100), QPoint(0, 10));
        QCOMPARE(canvasView(c).pixelColor(at(115, 112) * c->devicePixelRatioF()), QColor(Qt::blue));
        // Zoom et Main portent sur la vue, sans changer l'angle ni le cadrage.
        const QPoint mark = at(115, 112);
        c->zoomTo(2, c->fromDoc({115, 112}));
        QCOMPARE(at(115, 112), mark);
        c->panBy({15, -20});
        QCOMPARE(at(115, 112), mark + QPoint(15, -20));
        c->panBy({-15, 20});
        c->zoomTo(1, c->fromDoc({115, 112}));
        QCOMPARE(at(115, 112), mark);
        const auto rotated = c->cropFrame();
        // Le panneau Navigation centre la zone demandée même dans l'aperçu redressé.
        const QPointF oldCenter = c->toDoc(c->unrotate(QRectF(c->rect()).center()));
        c->zoomToRect(QRectF(75, 50, 80, 120));
        QCOMPARE(c->zoom(), std::min(c->width() / 120., c->height() / 80.));
        QCOMPARE(at(115, 110), QRectF(c->rect()).center().toPoint());
        QVERIFY(c->cropFrame() == rotated);
        c->zoomTo(1, QRectF(c->rect()).center());
        c->centerOn(oldCenter);
        QTest::keyClick(c, Qt::Key_Right);
        QCOMPARE(c->cropRect(), QRect(40, 51, 140, 100));
        QVERIFY(c->stepCrop(-1));
        QTest::keyClick(c, Qt::Key_H);
        QVERIFY(!options.showCropped);
        QTest::keyClick(c, Qt::Key_P);
        QVERIFY(options.classic && w.tools().tool == Tool::Crop);
        QVERIFY(c->cropFrame() == rotated);
        QCOMPARE(corner(2) - corner(0), QPoint(0, -140));
        QTest::keyClick(c, Qt::Key_H);
        QVERIFY(!options.showCropped);
        auto* gear = w.findChild<QToolButton*>(QStringLiteral("cropGear"));
        QVERIFY(gear && gear->menu());
        QMenu* menu = gear->menu();
        emit menu->aboutToShow();
        const auto rows = menu->actions();
        QVERIFY(rows.size() >= 3 && rows[0]->isChecked());
        QVERIFY(rows[1]->isChecked() && !rows[1]->isEnabled() && !rows[2]->isEnabled());
        QTest::keyClick(c, Qt::Key_P);
        QVERIFY(!options.classic && !options.showCropped);
        QCOMPARE(corner(2) - corner(0), QPoint(140, 0));
        QCOMPARE(s->history().index(), steps);
        QTest::keyClick(c, Qt::Key_Return);
        QCOMPARE(s->docRect().size(), QSize(140, 100));
        QCOMPARE(s->render().pixelColor(58, 55), QColor(Qt::blue));
        QCOMPARE(s->history().index(), steps + 1);
        QVERIFY(!c->viewTransformed() && !c->cropPending());
        s->undo();
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        emit menu->aboutToShow();
        QVERIFY(menu->actions()[2]->isEnabled());
        menu->actions()[2]->trigger();
        QVERIFY(!options.autoCenter);
        const QPoint fixed = at(0, 0);
        drag(at(100, 100), at(200, 200));
        QCOMPARE(at(0, 0), fixed);
        drag(corner(4), corner(4) + QPoint(30, 20));
        QCOMPARE(c->cropRect(), QRect(100, 100, 130, 120));
        QCOMPARE(at(0, 0), fixed);
        drag(at(260, 160), at(165, 255), Qt::ShiftModifier);
        QVERIFY(c->viewTransformed());
        w.newDocument(100, 100, true);
        QVERIFY(!c->cropPending() && !c->viewTransformed());
        QCOMPARE(s->docRect().size(), QSize(400, 300));
    }

    // Outil Recadrage : proportions, L x H x Résolution, redressement, rotation, pas du cadre, incrustation, remplissage
    // (valeurs de PhotoCraft 14198a29e5, draw/src/ui/crop et crop_ui)
    void cropOptions()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer();
        QTRY_VERIFY(canvas->width() > 500);
        Session* s = canvas->session();
        w.tools().background = QColor(255, 0, 0);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, from);
            for (const QPoint p : {(from + to) / 2, to}) {
                QMouseEvent move(QEvent::MouseMove, QPointF(p), canvas->mapToGlobal(QPointF(p)), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, to);
        };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const int states = s->history().index();
        w.setTool(Tool::Crop);
        w.tools().crop.autoCenter = false; // poignées mesurées sur l'image fixe
        auto* preset = w.findChild<QComboBox*>(QStringLiteral("cropPreset"));
        auto* width = w.findChild<QLineEdit*>(QStringLiteral("cropWidth"));
        auto* height = w.findChild<QLineEdit*>(QStringLiteral("cropHeight"));
        auto* straighten = w.findChild<QToolButton*>(QStringLiteral("cropStraighten"));
        QVERIFY(preset && width && height && straighten);
        const auto choose = [&](const QString& text) {
            const int i = preset->findText(text);
            QVERIFY2(i >= 0, qPrintable(text));
            preset->setCurrentIndex(i);
            emit preset->activated(i);
        };
        const auto type = [&](QLineEdit* field, const QString& text) {
            field->selectAll();
            QTest::keyClicks(field, text);
            QTest::keyClick(field, Qt::Key_Return);
        };

        // Une ligne prise à la souris rend le clavier au canevas, une ligne prise au clavier le laisse à la barre (PhotoCraft #27078)
        // Le canevas prend aussi le clavier quand la souris y entre : la garder sur la barre
        QCursor::setPos(preset->mapToGlobal(preset->rect().center()));
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        for (const bool mouse : {false, true}) {
            preset->setFocus();
            preset->showPopup();
            QAbstractItemView* list = preset->view();
            const QModelIndex line = list->model()->index(preset->findText(QStringLiteral("1 : 1 (carré)")), 0);
            QTRY_VERIFY(list->isVisible());
            QTest::qWait(QApplication::doubleClickInterval() + 50); // la liste ignore un relâchement trop proche de son ouverture
            list->setCurrentIndex(line);
            list->scrollTo(line);
            if (mouse) QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualRect(line).center());
            else QTest::keyClick(list, Qt::Key_Return);
            QTRY_VERIFY(!list->isVisible());
            // Le widget de la fenêtre qui aura le clavier : hors écran, la fenêtre n'est pas réactivée après la liste
            if (mouse) QTRY_COMPARE(w.focusWidget(), canvas);
            QTest::qWait(50);
            QCOMPARE(w.focusWidget() == canvas, mouse);
        }
        // Proportions : le cadre de départ s'y ajuste sans devenir un recadrage en attente ; Entrée n'y fait rien
        choose(QStringLiteral("1 : 1 (carré)"));
        QCOMPARE(canvas->cropRect(), QRect(50, 0, 300, 300));
        QVERIFY(!canvas->cropPending());
        QCOMPARE(width->text(), QStringLiteral("1"));
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(s->history().index(), states);
        // Dans le cadre de départ, un glissement trace un cadre ; la plus grande étendue l'emporte
        drag(at(100, 100), at(150, 120));
        QCOMPARE(canvas->cropRect(), QRect(100, 100, 50, 50));
        drag(at(150, 150), at(200, 160));
        QCOMPARE(canvas->cropRect(), QRect(100, 100, 100, 100));
        // Annuler et Rétablir portent sur les pas du cadre
        w.command(QStringLiteral("edit.undo"))->trigger();
        QCOMPARE(canvas->cropRect(), QRect(100, 100, 50, 50));
        w.command(QStringLiteral("edit.undo"))->trigger();
        QVERIFY(!canvas->cropPending());
        w.command(QStringLiteral("edit.redo"))->trigger();
        QCOMPARE(canvas->cropRect(), QRect(100, 100, 50, 50));
        QCOMPARE(s->history().index(), states);
        // Proportions tapées, permutées par X et par le bouton
        type(width, QStringLiteral("2"));
        QCOMPARE(canvas->cropRect(), QRect(100, 113, 50, 25));
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_X);
        QCOMPARE(canvas->cropRect(), QRect(113, 100, 25, 50));
        QCOMPARE(height->text(), QStringLiteral("2"));
        // O change d'incrustation, Maj+O d'orientation (celles qui en ont plusieurs), H cache la zone recadrée
        for (int i = 0; i < 3; ++i) QTest::keyClick(canvas, Qt::Key_O);
        QTest::keyClick(canvas, Qt::Key_O, Qt::ShiftModifier);
        QCOMPARE(w.tools().crop.guide, img::CropGuide::Triangle);
        QCOMPARE(w.tools().crop.orientation, 1);
        QTest::keyClick(canvas, Qt::Key_H);
        QVERIFY(!w.tools().crop.showCropped);
        const QColor outside = canvasView(canvas).pixelColor(at(350, 250) * canvas->devicePixelRatioF());
        QCOMPARE(outside, canvas->pasteboard());
        QTest::keyClick(canvas, Qt::Key_H);
        QCOMPARE(w.tools().tool, Tool::Crop);

        // L x H x Résolution : le cadre est en attente, puis l'image est rééchantillonnée
        QTest::keyClick(canvas, Qt::Key_Escape);
        choose(QStringLiteral("4 x 5 in 300 ppp"));
        QCOMPARE(width->text(), QStringLiteral("4 in"));
        QCOMPARE(canvas->cropRect(), QRect(80, 0, 240, 300));
        QVERIFY(canvas->cropPending());
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(s->docRect().size(), QSize(1200, 1500));
        QCOMPARE(s->doc().resolution, 300.0);
        QCOMPARE(label(), QStringLiteral("Recadrer"));
        s->undo();
        QCOMPARE(s->docRect().size(), QSize(400, 300));
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        choose(QStringLiteral("16 : 9"));
        QCOMPARE(canvas->cropRect(), QRect(0, 38, 400, 225));
        w.findChild<QToolButton*>(QStringLiteral("cropReset"))->click(); // Réinitialiser : proportions et cadre
        QCOMPARE(canvas->cropRect(), QRect(0, 0, 400, 300));
        choose(QStringLiteral("Proportions"));
        QVERIFY(!canvas->cropPending());

        QCOMPARE(s->doc().layerCount(), 2);
        // Redresser : le cadre s'incline et prend la plus grande place dans l'image
        straighten->click();
        drag(at(100, 100), at(300, 120));
        QVERIFY(!straighten->isChecked());
        const img::CropFrame level = canvas->cropFrame();
        if (!qEnvironmentVariable("IMAGINE_CAPTURES").isEmpty()) w.grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/recadrage-options.png"));
        QVERIFY(std::abs(level.angle - 5.71) < 0.3 && level.width() < 400 && std::abs(level.width() / level.height() - 4.0 / 3) < 1e-6);
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(s->docRect().size(), QSize(static_cast<int>(std::lround(level.width())), static_cast<int>(std::lround(level.height()))));
        QCOMPARE(s->render().pixelColor(1, 1), QColor(255, 255, 255)); // aucun coin découvert
        s->undo();
        // En mode classique, hors du cadre, on le tourne ; Maj accroche à 15°
        w.tools().crop.classic = true;
        drag(at(350, 150), at(250, 200)); // trace un cadre
        drag(at(370, 175), at(368, 193), Qt::ShiftModifier);
        QCOMPARE(canvas->cropFrame().angle, 15.0);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QCOMPARE(canvas->cropFrame().angle, 0.0);

        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(200, 150)); // un clic ramène le cadre caché par Échap
        QVERIFY(!canvas->cropHidden());
        // Agrandi à gauche : la couleur d'arrière-plan, ou d'après le contenu
        auto* fill = w.findChild<QComboBox*>(QStringLiteral("cropFill"));
        for (const bool aware : {false, true}) {
            fill->setCurrentIndex(aware ? 1 : 0);
            emit fill->activated(aware ? 1 : 0);
            drag(at(0, 150), at(-20, 150));
            const QRect grown = canvas->cropRect(); // au pixel d'écran près
            QVERIFY2(std::abs(grown.left() + 20) <= 1 && grown.right() == 399 && grown.height() == 300, qPrintable(QStringLiteral("%1 %2 %3 x %4").arg(grown.x()).arg(grown.y()).arg(grown.width()).arg(grown.height())));
            QTest::keyClick(canvas, Qt::Key_Return);
            QCOMPARE(s->docRect().size(), grown.size());
            QCOMPARE(s->render().pixelColor(5, 150), aware ? QColor(255, 255, 255) : QColor(255, 0, 0));
            QCOMPARE(label(), aware ? QStringLiteral("Recadrage d'après le contenu") : QStringLiteral("Recadrer"));
            s->undo();
        }
        // Sans supprimer les pixels rognés, le remplissage garde les règles mais l'arrière-plan devient « Calque 0 » (PhotoCraft
        // #28487) ; plusieurs calques, ou aucun, grisent le choix (#28492)
        w.tools().crop.contentAware = true;
        w.tools().cropDelete = false;
        drag(at(0, 150), at(-20, 150));
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!s->doc().hasBackground());
        QCOMPARE(QString::fromStdString(s->doc().layer(0).name), QStringLiteral("Calque 0"));
        QCOMPARE(s->render().pixelColor(5, 150), QColor(255, 255, 255));
        QCOMPARE(label(), QStringLiteral("Recadrage d'après le contenu"));
        s->undo();
        w.tools().cropDelete = true;
        QVERIFY(s->contentAwareCropRefusal().isEmpty());
        s->deselectLayers();
        QVERIFY(!s->contentAwareCropRefusal().isEmpty());
        s->setActiveLayer(0);
        w.tools().crop.contentAware = false;
        // Sans « Supprimer les pixels recadrés », l'arrière-plan devient un calque ; changer d'outil applique le cadre
        w.tools().cropDelete = false;
        drag(at(400, 300), at(200, 150));
        w.setTool(Tool::Move);
        QCOMPARE(s->docRect().size(), QSize(200, 150));
        QVERIFY(!s->doc().hasBackground());
        s->undo();
        // Le cadre de départ suit la sélection, que le recadrage retire
        w.tools().cropDelete = true;
        s->selectMask(img::Mask::rect(400, 300, {30, 40, 100, 60}), QStringLiteral("Sélection"));
        w.setTool(Tool::Crop);
        QCOMPARE(canvas->cropRect(), QRect(30, 40, 100, 60));
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(s->docRect().size(), QSize(100, 60));
        QVERIFY(!s->doc().hasSelection());
    }

    // Une réduction au 1/16 traverse l’ancien seuil de la vignette. Mesurer le résultat
    // en lumière linéaire avant affichage, y compris les hautes lumières au-delà de 1.
    void sizingPreviewNative()
    {
        img::Document doc(2048, 128);
        doc.color.format = {img::ColorMode::Rgb, img::SampleType::F32};
        doc.addLayer("Photo");
        std::vector<float> pixels(static_cast<size_t>(doc.width() * doc.height() * 4));
        for (size_t i = 0; i < pixels.size(); i += 4) {
            pixels[i] = (i / 4) % 16 < 8 ? 0.f : 1.5f;
            pixels[i + 1] = .125f;
            pixels[i + 2] = .25f;
            pixels[i + 3] = 1.f;
        }
        img::writeNative(doc.layer(0).pixels, doc.color, doc.bounds(), pixels.data());
        const auto color = [&](img::Resample method) {
            img::Document result = doc;
            img::resizeDocument(result, 128, 8, method);
            uint8_t sample[4];
            result.composite({64, 4, 1, 1}, sample, 4);
            return QColor(sample[0], sample[1], sample[2]);
        };
        const auto linear = color(img::Resample::Bilinear), nearest = color(img::Resample::Nearest);
        QVERIFY(linear != nearest);
        QTimer::singleShot(0, this, [&] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            const auto close = qScopeGuard([&] { d->reject(); });
            auto* view = d->findChild<QWidget*>("imageSizePreview");
            auto* width = d->findChild<QDoubleSpinBox*>("imageWidth");
            auto* method = d->findChild<QComboBox*>("imageMethod");
            QVERIFY(view && width && method);
            const auto display = [view] { return view->grab().toImage().pixelColor(150, 150); };
            const auto select = [method](img::Resample m) { method->setCurrentIndex(method->findData(static_cast<int>(m))); };
            width->setValue(128);
            select(img::Resample::Bilinear);
            QTRY_COMPARE(display(), linear);
            select(img::Resample::Nearest);
            QTRY_COMPARE(display(), nearest);
            // Saisies rapprochées : ne pas remettre une ancienne réponse sur le dernier réglage.
            width->setValue(4096);
            select(img::Resample::Automatic);
            QTest::qWait(85);
            width->setValue(128);
            select(img::Resample::Bilinear);
            QTRY_COMPARE(display(), linear);
            if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) d->grab().save(dir + "/size-native.png");
        });
        QVERIFY(!askImageSize(nullptr, doc, Preferences::load()));
        QCOMPARE(doc.width(), 2048);
        float original[4];
        img::readNative(doc.layer(0).pixels, doc.color, {8, 0, 1, 1}, original);
        QCOMPARE(original[0], 1.5f);
    }

    void sizingPreview()
    {
        const auto initial = Preferences::load();
        Preferences settings = initial;
        settings.columnWidth = 72;
        settings.columnGutter = 6;
        img::Document doc(256, 128);
        doc.resolution = 72;
        doc.addLayer("Couleurs");
        doc.layer(0).pixels.fillRect({0, 0, 128, 128}, {255, 0, 0, 255});
        doc.layer(0).pixels.fillRect({128, 0, 128, 128}, {0, 0, 255, 255});
        const auto open = [&](std::function<void(QDialog*)> setup) {
            QTimer::singleShot(0, this, [setup] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
                setup(d);
            });
        };
        open([](QDialog* d) {
            auto* view = d->findChild<QWidget*>("imageSizePreview");
            auto* unit = d->findChild<QComboBox*>("imageUnit");
            auto* width = d->findChild<QDoubleSpinBox*>("imageWidth");
            auto* height = d->findChild<QDoubleSpinBox*>("imageHeight");
            QVERIFY(view && unit && width && height);
            const auto color = [view](int x) { return view->grab().toImage().pixelColor(x, 150); };
            QTRY_COMPARE(color(42), QColor(Qt::red));
            QCOMPARE(color(200), QColor(Qt::blue));
            unit->setCurrentIndex(7);
            width->setValue(2);
            unit->setCurrentIndex(1);
            QCOMPARE(width->value(), 150.);
            QCOMPARE(height->value(), 75.);
            QVERIFY(d->findChild<QLabel*>("imageMemorySize")->text().startsWith(QLocale().toString(150 * 75 * 3 / 1024., 'f', 1)));
            QTRY_VERIFY(color(42) != QColor(Qt::red));
            QCOMPARE(color(98), QColor(Qt::red));
            const QPoint at(150, 150);
            QWheelEvent wheel(at, view->mapToGlobal(at), {}, {0, 120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(view, &wheel);
            QTRY_COMPARE(color(42), QColor(Qt::red));
            if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) d->grab().save(dir + "/size-preview.png");
            d->accept();
        });
        auto resized = askImageSize(nullptr, doc, settings);
        QVERIFY(resized && resized->width == 150 && resized->height == 75);
        QCOMPARE(doc.width(), 256);
        open([](QDialog* d) {
            d->findChild<QCheckBox*>("imageResample")->setChecked(false);
            d->findChild<QComboBox*>("imageUnit")->setCurrentIndex(7);
            d->findChild<QDoubleSpinBox*>("imageWidth")->setValue(1);
            QCOMPARE(d->findChild<QDoubleSpinBox*>("imageResolution")->value(), 256.);
            d->accept();
        });
        resized = askImageSize(nullptr, doc, settings);
        QVERIFY(resized && resized->width == 256 && resized->height == 128 && resized->resolution == 256.);
        open([](QDialog* d) {
            d->findChild<QComboBox*>("canvasUnit")->setCurrentIndex(7);
            d->findChild<QCheckBox*>("canvasRelative")->setChecked(true);
            auto* w = d->findChild<QDoubleSpinBox*>("canvasWidth");
            auto* h = d->findChild<QDoubleSpinBox*>("canvasHeight");
            QCOMPARE(w->value(), 0.);
            w->setValue(-2);
            h->setValue(.5);
            d->findChild<QComboBox*>("canvasUnit")->setCurrentIndex(1);
            QCOMPARE(w->value(), -150.);
            QCOMPARE(h->value(), 36.);
            d->reject();
        });
        QVERIFY(!askCanvasSize(nullptr, doc, settings));
        img::Document print(1024, 1024);
        print.color.format = {img::ColorMode::Cmyk, img::SampleType::U16};
        open([](QDialog* d) {
            const auto* memory = d->findChild<QLabel*>("imageMemorySize");
            QVERIFY(memory && memory->text().startsWith(QLocale().toString(8., 'f', 1)));
            d->reject();
        });
        QVERIFY(!askImageSize(nullptr, print, settings));
    }

    void geometry()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer(); // comme dans Photoshop, un nouveau document n'a que l'arrière-plan
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        };
        const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
        // Accepte la boîte de dialogue qui va s'ouvrir, après avoir laissé le test la régler
        const auto accept = [&](std::function<void(QDialog*)> setup = {}) {
            QTimer::singleShot(0, &w, [setup] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                if (setup) setup(dlg);
                dlg->accept();
            });
        };
        const QColor white(255, 255, 255), red(255, 0, 0);
        const auto size = [&] { return s->docRect().size(); };

        // Repère rouge dans le coin haut gauche : un carré de 40 px (Alt + Retour arrière : couleur de premier plan)
        w.tools().foreground = red;
        w.setTool(Tool::RectMarquee);
        drag(at(0, 0), at(40, 40));
        QTest::keyClick(&w, Qt::Key_Backspace, Qt::AltModifier);
        s->deselect();
        QCOMPARE(s->render().pixelColor(5, 5), red);
        QCOMPARE(s->render().pixelColor(45, 45), white);

        // Rotation de l'image : le document change de taille, l'annulation la lui rend, la vue suit
        run("image.imageRotation.90cw");
        QCOMPARE(size(), QSize(300, 400));
        QCOMPARE(s->render().pixelColor(294, 5), red);
        QCOMPARE(s->render().pixelColor(5, 5), white);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Rotation de l'image"));
        QVERIFY(!canvas->grab().isNull());
        s->undo();
        QCOMPARE(size(), QSize(400, 300));
        QCOMPARE(s->render().pixelColor(5, 5), red);
        run("image.imageRotation.180");
        QCOMPARE(s->render().pixelColor(394, 294), red);
        s->undo();
        run("image.imageRotation.flipCanvasHorizontal");
        QCOMPARE(s->render().pixelColor(394, 5), red);
        s->undo();
        // Edition › Transformation : le calque actif seul, autour du centre de son contenu.
        // Le carré reçoit un bloc de 40 × 20 à sa droite : le contenu fait 80 × 40, centre (40, 20).
        drag(at(40, 0), at(80, 20));
        QTest::keyClick(&w, Qt::Key_Backspace, Qt::AltModifier);
        s->deselect();
        run("edit.transform.flipVertical");
        QCOMPARE(size(), QSize(400, 300));
        QCOMPARE(s->render().pixelColor(60, 30), red);
        QCOMPARE(s->render().pixelColor(60, 10), white);
        QCOMPARE(s->render().pixelColor(5, 5), red);
        s->undo();
        run("edit.transform.rotate90Cw"); // 40 × 80 autour du même centre : le calque dépasse en haut du document
        QCOMPARE(size(), QSize(400, 300));
        QCOMPARE(s->render().pixelColor(50, 40), red);
        QCOMPARE(s->render().pixelColor(30, 40), white);
        QCOMPARE(s->render().pixelColor(5, 5), white);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Rotation"));
        s->undo();
        s->undo(); // le bloc
        s->undo(); // sa sélection
        s->deselect();
        QCOMPARE(s->render().pixelColor(60, 10), white);

        // Taille de l'image : largeur à 200, les proportions suivent
        accept([](QDialog* dlg) { dlg->findChildren<QDoubleSpinBox*>().first()->setValue(200); });
        run("image.imageSize");
        QCOMPARE(size(), QSize(200, 150));
        QCOMPARE(s->render().pixelColor(5, 5), red);
        QCOMPARE(s->render().pixelColor(100, 100), white);
        s->undo();
        QCOMPARE(size(), QSize(400, 300));
        // « Mettre à l'échelle les styles », dans le menu d'options de la boîte : coché au départ (PhotoCraft #14769)
        for (const bool scale : {true, false}) {
            img::LayerStyle fx;
            fx.items.push_back({.kind = img::FxKind::Stroke, .size = 10});
            const int at = s->doc().active();
            s->setLayerStyle(at, fx, QStringLiteral("Contour"));
            accept([scale](QDialog* dlg) {
                auto* option = dlg->findChild<QAction*>(QStringLiteral("imageScaleStylesAction"));
                QVERIFY(option && option->isChecked());
                if (!scale) option->trigger();
                dlg->findChildren<QDoubleSpinBox*>().first()->setValue(200);
            });
            run("image.imageSize");
            QCOMPARE(size(), QSize(200, 150));
            QCOMPARE(s->doc().layer(at).style->items[0].size, scale ? 5.f : 10.f);
            s->undo();
            s->undo();
        }
        // Sans rééchantillonnage : la résolution seule change (300 ppp), les pixels restent ; 400 px = 1,33 pouce
        accept([](QDialog* dlg) {
            dlg->findChild<QCheckBox*>(QStringLiteral("imageResample"))->setChecked(false);
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("imageResolution"))->setValue(300);
            dlg->findChild<QComboBox*>(QStringLiteral("imageUnit"))->setCurrentIndex(2);
            QVERIFY(std::abs(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("imageWidth"))->value() - 1.33) < 0.01);
        });
        run("image.imageSize");
        QCOMPARE(size(), QSize(400, 300));
        QCOMPARE(s->doc().resolution, 300.0);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Taille de l'image"));
        // Avec rééchantillonnage, en pouces : 2 pouces à 300 ppp donnent 600 px
        accept([](QDialog* dlg) {
            dlg->findChild<QComboBox*>(QStringLiteral("imageUnit"))->setCurrentIndex(2);
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("imageWidth"))->setValue(2);
        });
        run("image.imageSize");
        QCOMPARE(size(), QSize(600, 450));
        s->undo();
        s->undo();
        QCOMPARE(s->doc().resolution, 72.0);
        QCOMPARE(size(), QSize(400, 300));

        // La boîte retient ses derniers choix (« Relative »…) : un autre essai a pu en laisser
        QSettings().remove(QStringLiteral("canvasSize"));
        // Taille de la zone de travail : 500 × 400 autour du centre ; la marge du calque Arrière-plan prend la
        // couleur choisie (noir), celle des autres calques reste transparente
        accept([](QDialog* dlg) {
            const QList<QDoubleSpinBox*> fields{dlg->findChild<QDoubleSpinBox*>(QStringLiteral("canvasWidth")),
                                                dlg->findChild<QDoubleSpinBox*>(QStringLiteral("canvasHeight"))};
            fields[0]->setValue(500);
            fields[1]->setValue(400);
            for (QComboBox* c : dlg->findChildren<QComboBox*>())
                if (c->isEnabled() && c->findText(QStringLiteral("Noir")) >= 0) c->setCurrentText(QStringLiteral("Noir"));
        });
        run("image.canvasSize");
        QCOMPARE(size(), QSize(500, 400));
        QCOMPARE(s->render().pixelColor(10, 10), QColor(0, 0, 0));
        QCOMPARE(s->doc().layers()[1].pixelAt(10, 10).a, uint8_t(0));
        QCOMPARE(s->render().pixelColor(55, 55), red);
        s->undo();
        // En pourcentage, relative : +50 % en largeur donne 600 × 300
        accept([](QDialog* dlg) {
            // La couleur du dernier OK est reprise (PhotoCraft cac9f222f1)
            QCOMPARE(dlg->findChild<QComboBox*>(QStringLiteral("canvasColor"))->currentText(), QStringLiteral("Noir"));
            dlg->findChild<QComboBox*>(QStringLiteral("canvasUnit"))->setCurrentIndex(0);
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("canvasWidth"))->value(), 100.0);
            for (QCheckBox* c : dlg->findChildren<QCheckBox*>())
                if (c->text() == QStringLiteral("Relative")) c->setChecked(true);
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("canvasWidth"))->setValue(50);
        });
        run("image.canvasSize");
        QCOMPARE(size(), QSize(600, 300));
        s->undo();
        // Plus petite, ancrée en haut à gauche : Photoshop prévient, on confirme
        accept([&w](QDialog* dlg) {
            const QList<QDoubleSpinBox*> fields{dlg->findChild<QDoubleSpinBox*>(QStringLiteral("canvasWidth")),
                                                dlg->findChild<QDoubleSpinBox*>(QStringLiteral("canvasHeight"))};
            // L'unité et « Relative » du dernier OK aussi
            QCOMPARE(dlg->findChild<QComboBox*>(QStringLiteral("canvasUnit"))->currentIndex(), 0);
            auto* relative = dlg->findChild<QCheckBox*>(QStringLiteral("canvasRelative"));
            QVERIFY(relative->isChecked());
            relative->setChecked(false);
            dlg->findChild<QComboBox*>(QStringLiteral("canvasUnit"))->setCurrentIndex(1);
            fields[0]->setValue(100);
            fields[1]->setValue(80);
            dlg->findChild<QButtonGroup*>()->button(0)->click();
            QTimer::singleShot(0, &w, [] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->button(QMessageBox::Ok)->click();
            });
        });
        run("image.canvasSize");
        QCOMPARE(size(), QSize(100, 80));
        QCOMPARE(s->render().pixelColor(5, 5), red);
        s->undo();

        // Rogner d'après le pixel inférieur droit (blanc) : il reste le carré rouge
        accept([](QDialog* dlg) { dlg->findChildren<QRadioButton*>().at(2)->setChecked(true); });
        run("image.trim");
        QCOMPARE(size(), QSize(40, 40));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Rogner"));
        s->undo();
        QCOMPARE(size(), QSize(400, 300));
        // Aucun côté, ou une image entièrement transparente : pas d'état ; un contenu qui touche les bords en laisse un
        {
            img::Document blank(20, 10);
            blank.addLayer("Calque");
            Session trimmed(std::move(blank), QStringLiteral("Nouveau"));
            const int start = trimmed.history().index();
            QVERIFY(!trimmed.trim(img::TrimBasis::Transparent, {}));
            QCOMPARE(trimmed.history().index(), start);
            trimmed.editLayers([](img::Document& doc) { doc.activeLayer()->pixels.fillRect(doc.bounds(), {9, 9, 9, 255}); return true; }, QStringLiteral("Plein"));
            QVERIFY(!trimmed.trim(img::TrimBasis::Transparent, {false, false, false, false}));
            QCOMPARE(trimmed.history().index(), start + 1);
            QVERIFY(trimmed.trim(img::TrimBasis::Transparent, {}));
            QCOMPARE(trimmed.history().index(), start + 2);
            // Supprimer et remplir la sélection : les pixels et la désélection font un seul état
            trimmed.selectMask(img::Mask::rect(20, 10, {8, 4, 3, 3}), QStringLiteral("Sélection"));
            const int selected = trimmed.history().index();
            QVERIFY(trimmed.deleteAndFillSelection());
            QVERIFY(!trimmed.doc().hasSelection());
            QCOMPARE(trimmed.history().index(), selected + 1);
            QCOMPARE(trimmed.doc().activeLayer()->pixelAt(9, 5).a, uint8_t(255));
            trimmed.undo();
            QVERIFY(trimmed.doc().hasSelection());
        }

        // Image › Recadrer : grisée sans sélection, puis le document prend le cadre de la sélection
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        QVERIFY(!w.command(QStringLiteral("image.crop"))->isEnabled());
        drag(at(20, 20), at(220, 120));
        QVERIFY(w.command(QStringLiteral("image.crop"))->isEnabled());
        run("image.crop");
        QCOMPARE(size(), QSize(200, 100));
        QVERIFY(s->doc().hasSelection()); // Image › Recadrer la garde, à la nouvelle origine (PhotoCraft #30424)
        QCOMPARE(s->render().pixelColor(5, 5), red);
        QCOMPARE(s->render().pixelColor(25, 25), white);
        s->undo();
        s->deselect();

        // Outil Recadrage (touche C) : le cadre couvre d'abord tout le document (à 100 %, pour viser au pixel)
        run("view.actualPixels");
        QTest::keyClick(&w, Qt::Key_C);
        QCOMPARE(w.tools().tool, Tool::Crop);
        w.tools().crop.classic = true; // dans ce mode on déplace le cadre sur l'image
        QCOMPARE(canvas->cropRect(), QRect(0, 0, 400, 300));
        drag(at(400, 300), at(200, 150)); // poignée du coin bas droit
        QCOMPARE(canvas->cropRect(), QRect(0, 0, 200, 150));
        drag(at(100, 75), at(150, 95)); // dans le cadre : il se déplace
        QCOMPARE(canvas->cropRect(), QRect(50, 20, 200, 150));
        drag(at(50, 95), at(30, 95)); // poignée du milieu à gauche
        QCOMPARE(canvas->cropRect(), QRect(30, 20, 220, 150));
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Escape); // Échap : le cadre revient au document, rien n'est fait
        QCOMPARE(canvas->cropRect(), QRect(0, 0, 400, 300));
        QCOMPARE(size(), QSize(400, 300));

        // Sans « Supprimer les pixels rognés », ce qui sort du cadre est gardé
        w.tools().cropDelete = false;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(200, 150)); // un clic ramène le cadre caché par Échap
        drag(at(0, 0), at(100, 100)); // poignée du coin haut gauche
        QCOMPARE(canvas->cropRect(), QRect(100, 100, 300, 200));
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/recadrage.png"));
        }
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(size(), QSize(300, 200));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Recadrer"));
        QCOMPARE(s->render().pixelColor(5, 5), white);
        QCOMPARE(canvas->cropRect(), QRect(0, 0, 300, 200));
        run("image.revealAll");
        QCOMPARE(size(), QSize(400, 300));
        QCOMPARE(s->render().pixelColor(5, 5), red);
        s->undo();
        s->undo();
        // Avec la case cochée, les pixels sont supprimés : rien à faire réapparaître
        w.tools().cropDelete = true;
        drag(at(0, 0), at(100, 100));
        QTest::mouseDClick(canvas, Qt::LeftButton, {}, at(200, 200)); // double-clic dans le cadre : valider
        QCOMPARE(size(), QSize(300, 200));
        run("image.revealAll");
        QCOMPARE(size(), QSize(300, 200));

        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }


    void distortTransform()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer();
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const auto alpha = [&](int x, int y) { return s->doc().layer(1).pixelAt(x, y).a; };
        TransformState& t = w.tools().transform;
        // Carré opaque de 100 × 100 en (100, 100)
        s->doc().layer(1).pixels.fillRect({100, 100, 100, 100}, {255, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 400, 300));
        s->commit(QStringLiteral("Carré"));
        QTRY_VERIFY(w.command(QStringLiteral("edit.transform.distort"))->isEnabled());
        // Torsion : le coin haut droit tiré de (200, 100) à (260, 60), les autres restent
        w.command(QStringLiteral("edit.transform.distort"))->trigger();
        QVERIFY(canvas->isTransforming() && t.quad);
        drag(at(200, 100), at(260, 60));
        QVERIFY(std::abs((*t.quad)[1].x() - 260) < 1 && std::abs((*t.quad)[1].y() - 60) < 1);
        QVERIFY(std::abs((*t.quad)[0].x() - 100) < 1e-6 && std::abs((*t.quad)[2].y() - 200) < 1e-6);
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(label(), QStringLiteral("Transformation manuelle"));
        QCOMPARE(int(alpha(230, 95)), 255); // dans le nouveau coin
        QCOMPARE(int(alpha(110, 110)), 255);
        QCOMPARE(int(alpha(105, 199)), 255);
        s->undo();
        QCOMPARE(int(alpha(230, 95)), 0);
        // Perspective : tirer le coin haut gauche vers la droite rapproche aussi le coin haut droit
        w.command(QStringLiteral("edit.transform.perspective"))->trigger();
        drag(at(100, 100), at(130, 100));
        QVERIFY(std::abs((*t.quad)[0].x() - 130) < 1 && std::abs((*t.quad)[1].x() - 170) < 1);
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(int(alpha(110, 101)), 0);   // le haut s'est resserré
        QCOMPARE(int(alpha(150, 101)), 255);
        QCOMPARE(int(alpha(104, 195)), 255); // le bas reste large (le bord réduit par la perspective est adouci)
        // Répéter rejoue la même forme
        s->undo();
        w.command(QStringLiteral("edit.transform.again"))->trigger();
        QCOMPARE(int(alpha(110, 101)), 0);
        QCOMPARE(int(alpha(150, 101)), 255);
    }

    // PhotoCraft #12493 : le menu de la grille revient à la boîte sans valider la déformation.
    void warpUnderBox()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(240, 180, false);
        QTRY_VERIFY(canvas->width() > 100);
        auto* s = canvas->session();
        const auto run = [&](const char* command) { w.command(QLatin1String(command))->trigger(); };
        w.setTool(Tool::Move);
        auto* l = s->doc().activeLayer();
        l->pixels.fillRect({20, 15, 180, 150}, {255, 0, 0, 255});
        l->pixels.fillRect({70, 55, 20, 20}, {0, 0, 255, 255});
        s->commit(QStringLiteral("Deux couleurs"));
        const int base = s->history().index();
        const auto original = s->render();
        auto& t = w.tools().transform;
        const auto bend = [&] {
            run("edit.transform.warp");
            QVERIFY(t.warp && t.warp->mesh);
            canvas->setWarpGrid(3);
            auto& m = *t.warp->mesh;
            const size_t k = 3 * m.nx() + 3;
            const auto before = m.points;
            m.dragPoints(before, {k}, k, {15, 10});
            canvas->warpChanged();
        };
        bend();
        const auto grid = *t.warp;
        canvas->commitTransform();
        const auto bent = s->render();
        QVERIFY(bent != original);
        s->undo();
        bend();
        run("edit.transform.scale");
        QVERIFY(canvas->isTransforming() && t.held && !t.warp);
        QCOMPARE(s->history().index(), base);
        // Une seule touche pour distinguer dans Annuler le déplacement des changements de mode.
        QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
        const auto moved = t.carriedWarp();
        QVERIFY(moved && moved->mesh);
        QCOMPARE(moved->mesh->points.size(), grid.mesh->points.size());
        for (size_t i = 0; i < grid.mesh->points.size(); ++i) {
            QVERIFY(std::abs(moved->mesh->points[i][0] - grid.mesh->points[i][0] - 10) < 1e-6);
            QVERIFY(std::abs(moved->mesh->points[i][1] - grid.mesh->points[i][1]) < 1e-6);
        }
        // L'aperçu déplace le carré déjà déformé, sans redessiner la grille.
        const QImage view = canvasView(canvas);
        const auto at = [&](int x, int y) { return (canvas->fromDoc({x + 0.5, y + 0.5}) * view.devicePixelRatio()).toPoint(); };
        QCOMPARE(view.pixelColor(at(105, 75)), QColor(Qt::blue));
        QCOMPARE(view.pixelColor(at(85, 60)), QColor(Qt::red));
        run("edit.transform.warp");
        QVERIFY(t.warp && !t.held && *t.warp == *moved);
        run("edit.undo");
        QVERIFY(!t.warp && t.carriedWarp() == moved);
        run("edit.redo");
        QVERIFY(t.warp == moved && !t.held);
        run("edit.undo");
        run("edit.undo");
        QVERIFY(!t.warp && t.carriedWarp() == grid);
        run("edit.undo");
        QVERIFY(t.warp == grid && !t.held);
        run("edit.redo");
        QVERIFY(!t.warp && t.carriedWarp() == grid);
        run("edit.redo");
        QVERIFY(t.carriedWarp() == moved);
        canvas->commitTransform();
        QCOMPARE(s->history().index(), base + 1);
        const QImage together = s->render();
        QCOMPARE(together.copy(10, 0, 230, 180), bent.copy(0, 0, 230, 180));
        s->undo();
        QCOMPARE(s->render(), original);
        // Les six modes de boîte rendent la grille modifiable. Échap abandonne l'ensemble.
        for (const char* id : {"edit.freeTransform", "edit.transform.scale", "edit.transform.rotate", "edit.transform.skew",
                               "edit.transform.perspective", "edit.transform.distort"}) {
            bend();
            run(id);
            QVERIFY2(!t.warp && t.held && t.carriedWarp(), id);
            canvas->toggleWarp();
            QVERIFY(t.warp && !t.held);
            canvas->toggleWarp();
            QVERIFY(!t.warp && t.held);
            canvas->cancelTransform();
            QCOMPARE(s->render(), original);
            QCOMPARE(s->history().index(), base);
        }
        // Une grille intacte, même en 3 × 3, n'impose pas de déformation.
        run("edit.transform.warp");
        canvas->setWarpGrid(3);
        run("edit.transform.scale");
        QVERIFY(!t.warp && !t.held);
        canvas->cancelTransform();
        // Une boîte dégénérée reste ouverte. Aucune sauvegarde de la couche provisoirement vidée.
        bend();
        run("edit.transform.distort");
        QVERIFY(t.held && t.quad);
        auto& q = *t.quad;
        q[2] = (q[1] + q[3]) / 2;
        QVERIFY(!t.carriedWarp());
        QSignalSpy errors(canvas, &CanvasWidget::message);
        canvas->commitTransform();
        QVERIFY(canvas->isTransforming() && t.held && !errors.isEmpty());
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("test.imagine"));
        QString why;
        QVERIFY(!w.writeFile(canvas, path, false, &why));
        QVERIFY(!why.isEmpty() && !QFile::exists(path));
        QCOMPARE(s->history().index(), base);
        canvas->cancelTransform();
        QCOMPARE(s->render(), original);
    }

    // Une autre taille de grille perd les points déplacés d'une grille de plusieurs carreaux : elle demande avant, et OK
    // repart de la grille plane là où la boîte la pose ; plane, d'un carreau ou d'un style, rien (PhotoCraft #27835)
    void warpGridQuestion()
    {
        const QString skipKey = QStringLiteral("dialogs/warpGridDiscardSkip");
        QSettings().remove(skipKey);
        const auto forget = qScopeGuard([&] { QSettings().remove(skipKey); });
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(500, 400, true);
        Session* s = canvas->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({150, 120, 200, 150}, {192, 48, 32, 255});
        s->pixelsChanged(QRect(0, 0, 500, 400));
        s->commit(QStringLiteral("Rectangle"));
        TransformState& t = w.tools().transform;
        auto* grid = w.findChild<QComboBox*>(QStringLiteral("warpGrid"));
        auto* style = w.findChild<QComboBox*>(QStringLiteral("warpStyle"));
        QVERIFY(grid && style);
        const auto run = [&](const char* id) {
            QTRY_VERIFY(w.command(QLatin1String(id))->isEnabled());
            w.command(QLatin1String(id))->trigger();
        };
        int asked = 0;
        bool tick = false;
        QTimer watch; // répond à la question, si elle s'ouvre
        QMessageBox::StandardButton answer = QMessageBox::Ok;
        img::BezierMesh before;
        connect(&watch, &QTimer::timeout, &w, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box || box->objectName() != QLatin1String("warpGridDiscard")) return;
            ++asked;
            QCOMPARE(box->windowTitle(), QStringLiteral("Déformation"));
            QCOMPARE(box->icon(), QMessageBox::Warning);
            QVERIFY(box->checkBox() && !box->checkBox()->isChecked());
            QCOMPARE(box->defaultButton(), box->button(QMessageBox::Ok));
            QCOMPARE(*t.warp->mesh, before); // rien ne change avant la réponse
            box->checkBox()->setChecked(tick);
            box->button(answer)->click();
        });
        watch.start(5);
        const auto pick = [&](int size) {
            asked = 0;
            before = t.warp->toMesh();
            grid->setCurrentIndex(grid->findData(size));
        };
        const auto cells = [&] { return std::pair{t.warp->mesh->us.size() - 1, t.warp->mesh->vs.size() - 1}; };
        const auto movePoint = [&](size_t k) {
            t.warp->mesh->points[k][0] += 20;
            t.warp->mesh->points[k][1] += 15;
            canvas->warpChanged();
        };
        const auto apart = [](const img::BezierMesh& a, const img::BezierMesh& b) {
            double far = 0;
            for (int i = 0; i <= 12; ++i)
                for (int j = 0; j <= 12; ++j) {
                    const img::P2 p = a.eval(i / 12., j / 12.), q = b.eval(i / 12., j / 12.);
                    far = std::max(far, std::hypot(p[0] - q[0], p[1] - q[1]));
                }
            return far;
        };
        // Grille modifiée : Annuler la garde, OK repart à plat en un seul pas
        for (const int size : {4, 1}) {
            run("edit.transform.warp");
            QCOMPARE(grid->currentData().toInt(), 1);
            const img::BezierMesh flat = *t.warp->mesh;
            pick(3);
            QCOMPARE(asked, 0);
            movePoint(33);
            const img::BezierMesh edited = *t.warp->mesh;
            answer = QMessageBox::Cancel;
            pick(size);
            QCOMPARE(asked, 1);
            QCOMPARE(*t.warp->mesh, edited);
            QCOMPARE(grid->currentData().toInt(), 3);
            answer = QMessageBox::Ok;
            pick(size);
            QCOMPARE(asked, 1);
            QCOMPARE(cells(), (std::pair<size_t, size_t>(size, size)));
            QCOMPARE(grid->currentData().toInt(), size);
            QVERIFY(apart(*t.warp->mesh, flat) < 1e-6);
            QVERIFY(canvas->stepWarp(-1));
            QCOMPARE(*t.warp->mesh, edited);
            canvas->cancelTransform();
        }
        // Une grille d'un carreau et un style gardent leur forme sans question
        run("edit.transform.warp");
        movePoint(0);
        img::BezierMesh was = *t.warp->mesh;
        pick(3);
        QCOMPARE(asked, 0);
        QCOMPARE(cells(), (std::pair<size_t, size_t>(3, 3)));
        QVERIFY(apart(*t.warp->mesh, was) < 1e-6);
        canvas->cancelTransform();
        run("edit.transform.warp");
        style->setCurrentIndex(style->findData(int(img::WarpStyle::Arc)));
        was = t.warp->toMesh();
        QVERIFY(grid->isEnabled());
        pick(4);
        QCOMPARE(asked, 0);
        QVERIFY(t.warp->style == img::WarpStyle::Custom && cells() == (std::pair<size_t, size_t>(4, 4)));
        QVERIFY(apart(*t.warp->mesh, was) < 1);
        canvas->cancelTransform();
        // Personnalisé… demande aussi
        run("edit.transform.warp");
        const img::BezierMesh plain = *t.warp->mesh;
        pick(4);
        movePoint(42);
        before = *t.warp->mesh;
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QLatin1String("warpCustomGridDialog"));
            dlg->accept();
        });
        emit grid->activated(grid->findData(-1));
        QCOMPARE(asked, 1);
        QCOMPARE(cells(), (std::pair<size_t, size_t>(3, 3)));
        QVERIFY(apart(*t.warp->mesh, plain) < 1e-6);
        canvas->cancelTransform();
        // La boîte réduite puis en perspective porte la grille plane, sans la compter comme une modification
        run("edit.freeTransform");
        t.scaleX = .5;
        t.scaleY = .8;
        run("edit.transform.warp");
        QVERIFY(!t.warp->isIdentity());
        const img::BezierMesh scaled = *t.warp->mesh;
        pick(3);
        pick(4);
        QCOMPARE(asked, 0);
        movePoint(42);
        pick(3);
        QCOMPARE(asked, 1);
        QVERIFY(apart(*t.warp->mesh, scaled) < 1e-6);
        canvas->cancelTransform();
        // Tenue sous une boîte en perspective, la grille plane le reste ; un point déplacé avant se reconnaît après
        for (const bool edit : {false, true}) {
            run("edit.transform.warp");
            pick(3);
            const double skew = 30;
            if (edit) movePoint(33);
            else t.warp->mesh->points[33][0] += 5e-4; // sous la tolérance d'une grille lue dans un fichier
            run("edit.transform.distort");
            QVERIFY(t.held && t.quad);
            (*t.quad)[0].rx() += skew;
            (*t.quad)[1].rx() -= skew;
            run("edit.transform.warp");
            QVERIFY(t.warp && cells() == (std::pair<size_t, size_t>(3, 3)));
            pick(4);
            QCOMPARE(asked, edit ? 1 : 0);
            QVERIFY(std::abs(t.warp->mesh->points[0][0] - 180) < 1e-3);
            canvas->cancelTransform();
        }
        // Un objet dynamique tourné dont la grille enregistrée est plane : rien à perdre, et OK revient à elle
        run("layer.smartObjects.convertToSmartObject");
        img::Layer& object = *s->doc().activeLayer();
        img::Warp even;
        even.bounds = {150, 120, 350, 270};
        even.mesh = img::BezierMesh::identity(even.bounds, 3, 3);
        even.mesh->points[0][0] += 5e-4;
        QVERIFY(img::warpSmartObject(object, even));
        QVERIFY(img::transformSmartObject(object, img::Homography{{0.8, -0.6, 150, 0.6, 0.8, -100, 0, 0, 1}}));
        s->pixelsChanged(QRect(0, 0, 500, 400));
        s->commit(QStringLiteral("Tourner"));
        run("edit.transform.warp");
        QVERIFY(t.stored && t.warp && cells() == (std::pair<size_t, size_t>(3, 3)));
        const img::BezierMesh turned = *t.warp->mesh;
        QVERIFY(std::abs(turned.points[0][1] - turned.points[9][1]) > 10);
        pick(4);
        QCOMPARE(asked, 0);
        QVERIFY(apart(*t.warp->mesh, turned) < 1e-2);
        movePoint(42);
        pick(3);
        QCOMPARE(asked, 1);
        QVERIFY(apart(*t.warp->mesh, turned) < 1e-2);
        // « Ne plus afficher », retenu avec OK : la suite se fait sans question, à plat
        movePoint(33);
        answer = QMessageBox::Cancel;
        tick = true;
        pick(5);
        QVERIFY(asked == 1 && !QSettings().value(skipKey).toBool());
        answer = QMessageBox::Ok;
        pick(5);
        QVERIFY(asked == 1 && QSettings().value(skipKey).toBool());
        movePoint(42);
        pick(4);
        QCOMPARE(asked, 0);
        QCOMPARE(cells(), (std::pair<size_t, size_t>(4, 4)));
        QVERIFY(apart(*t.warp->mesh, turned) < 1e-2);
        canvas->cancelTransform();
    }

    // Un choix dans la barre de la Déformation rend le clavier au canevas : Entrée valide aussitôt (PhotoCraft #27757)
    void warpEnterAfterPick()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.activateWindow();
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        Session* s = canvas->session();
        s->addLayer();
        s->doc().layer(1).pixels.fillRect({100, 100, 100, 100}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Carré"));
        TransformState& t = w.tools().transform;
        auto* style = w.findChild<QComboBox*>(QStringLiteral("warpStyle"));
        auto* grid = w.findChild<QComboBox*>(QStringLiteral("warpGrid"));
        auto* split = w.findChild<QToolButton*>(QStringLiteral("warpSplit0"));
        QVERIFY(style && grid && split);
        const auto open = [&] {
            QTRY_VERIFY(w.command(QStringLiteral("edit.transform.warp"))->isEnabled());
            w.command(QStringLiteral("edit.transform.warp"))->trigger();
            QTRY_VERIFY(canvas->isTransforming() && style->isVisible());
        };
        const auto focused = [&] { return w.focusWidget(); };
        const auto pick = [&](QComboBox* box, int item) { // au pointeur, dans la liste ouverte
            box->setFocus();
            box->showPopup();
            QTRY_VERIFY(box->view()->isVisible());
            const QModelIndex i = box->model()->index(item, 0);
            box->view()->scrollTo(i);
            QTest::mouseClick(box->view()->viewport(), Qt::LeftButton, {}, box->view()->visualRect(i).center());
            QTRY_VERIFY(!box->view()->isVisible());
        };
        const int states = s->history().count();
        const int arc = style->findText(QStringLiteral("Arc")), flag = style->findText(QStringLiteral("Drapeau"));
        open();
        pick(style, arc);
        QCOMPARE(t.warp->style, img::WarpStyle::Arc);
        QCOMPARE(focused(), canvas);
        QTest::keyClick(focused(), Qt::Key_Return);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(s->history().count(), states + 1);
        s->undo();
        // Le style déjà montré ; puis au clavier dans la liste ouverte
        open();
        pick(style, style->currentIndex());
        QCOMPARE(focused(), canvas);
        style->setFocus();
        style->showPopup();
        style->view()->setCurrentIndex(style->model()->index(flag, 0));
        QTest::keyClick(style->view(), Qt::Key_Return);
        QCOMPARE(t.warp->style, img::WarpStyle::Flag);
        QCOMPARE(focused(), canvas);
        // Échap referme la liste sans rendre le clavier, et les flèches sur la liste fermée non plus
        style->setFocus();
        style->showPopup();
        QTest::keyClick(style->view(), Qt::Key_Escape);
        QTRY_VERIFY(!style->view()->isVisible());
        QCOMPARE(focused(), style);
        QTest::keyClick(style, Qt::Key_Up);
        QVERIFY(t.warp->style != img::WarpStyle::Flag);
        QCOMPARE(focused(), style);
        // Un champ garde Entrée pour sa valeur
        auto* bend = w.findChild<QDoubleSpinBox*>(QStringLiteral("warpBend"));
        bend->setFocus();
        bend->selectAll();
        QTest::keyClicks(bend, QStringLiteral("20"));
        QTest::keyClick(bend, Qt::Key_Return);
        QVERIFY(canvas->isTransforming());
        QCOMPARE(t.warp->bend, 20.0);
        QVERIFY(focused() != canvas);
        canvas->cancelTransform();
        // La grille, le fractionnement, et Personnalisé… une fois sa boîte acceptée, ouverte une seule fois
        open();
        pick(grid, grid->findData(4));
        QCOMPARE(t.warp->mesh->us.size(), size_t(5));
        QCOMPARE(focused(), canvas);
        grid->setFocus();
        QTest::mouseClick(split, Qt::LeftButton);
        QVERIFY(t.pendingSplit);
        QCOMPARE(focused(), canvas);
        QTest::mouseClick(split, Qt::LeftButton);
        // Hors écran, Qt simule une entrée du pointeur dans la fenêtre quand une boîte s'ouvre ou se ferme : le canevas prendrait le clavier
        struct NoEnter : QObject {
            bool eventFilter(QObject*, QEvent* e) override { return e->type() == QEvent::Enter; }
        } noEnter;
        canvas->installEventFilter(&noEnter);
        int asked = 0;
        QPointer<QDialog> last; // une boîte qui se ferme reste un instant la fenêtre modale : ne la compter qu'une fois
        for (const bool ok : {false, true}) {
            QTimer answer; // la liste se referme par une boucle d'évènements : la boîte peut tarder
            connect(&answer, &QTimer::timeout, &w, [&, ok] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg || dlg == last || dlg->objectName() != QStringLiteral("warpCustomGridDialog")) return;
                last = dlg;
                ++asked;
                ok ? dlg->accept() : dlg->reject();
            });
            answer.start(10);
            grid->setFocus();
            grid->showPopup();
            grid->view()->setCurrentIndex(grid->model()->index(grid->findData(-1), 0));
            QTest::keyClick(grid->view(), Qt::Key_Return);
            QTRY_COMPARE(asked, ok ? 2 : 1);
            QTRY_COMPARE(focused() == canvas, ok); // le focus revient quand la boîte a fini de se fermer
        }
        QTest::keyClick(focused(), Qt::Key_Return); // la grille n'a pas bougé : fermée sans étape
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(s->history().index(), states - 1);
    }

    void warpTransform()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer();
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const auto alpha = [&](int x, int y) { return s->doc().layer(1).pixelAt(x, y).a; };
        TransformState& t = w.tools().transform;
        s->doc().layer(1).pixels.fillRect({100, 100, 100, 100}, {255, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 400, 300));
        s->commit(QStringLiteral("Carré"));
        // Déformation : une grille d'un carreau sur le carré ; la barre d'options montre la page Déformation
        QTRY_VERIFY(w.command(QStringLiteral("edit.transform.warp"))->isEnabled());
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        QVERIFY(canvas->isTransforming() && t.warp && t.warp->mesh && t.warp->mesh->points.size() == 16);
        auto* style = w.findChild<QComboBox*>(QStringLiteral("warpStyle"));
        QVERIFY(style && style->isVisible());
        // Cinq groupes séparés, une icône par style, et Personnalisé en tête (PhotoCraft #12500)
        {
            QStringList groups;
            for (int i = 1; i < style->count(); ++i)
                if (style->itemData(i - 1, Qt::AccessibleDescriptionRole).toString() == QLatin1String("separator")) groups << style->itemText(i);
            QCOMPARE(groups, QStringList({QStringLiteral("Arc"), QStringLiteral("Arche"), QStringLiteral("Drapeau"), QStringLiteral("Fisheye"), QStringLiteral("Cylindre")}));
            QCOMPARE(style->itemText(0), QStringLiteral("Personnalisé"));
            QVERIFY(style->itemIcon(0).pixmap(16).toImage() != style->itemIcon(2).pixmap(16).toImage());
        }
        QVERIFY(!w.command(QStringLiteral("edit.transform.removeWarpSplit"))->isEnabled());
        // Le coin haut droit tiré de (200, 100) à (240, 80)
        drag(at(200, 100), at(240, 80));
        drag(at(150, 150), at(160, 170)); // tirer dans le carreau
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) w.grab().save(shots + QStringLiteral("/deformation.png"));
        const img::P2 c = t.warp->mesh->points[3];
        QVERIFY(std::abs(c[0] - 240) < 1 && std::abs(c[1] - 80) < 1);
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(label(), QStringLiteral("Déformation"));
        QCOMPARE(int(alpha(230, 88)), 255); // dans le coin emmené
        QCOMPARE(int(alpha(150, 150)), 255);
        QCOMPARE(int(alpha(105, 195)), 255); // le coin bas gauche reste
        s->undo();
        QCOMPARE(int(alpha(230, 88)), 0);
        // Fractionner transversalement : armé par le menu, placé au clic suivant ; la grille par défaut ne reçoit que la
        // croix placée (PhotoCraft #27820)
        w.command(QStringLiteral("edit.transform.splitWarpCrosswise"))->trigger();
        QVERIFY(canvas->isTransforming() && t.pendingSplit == img::WarpSplit::Crosswise);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(125, 125));
        QVERIFY(!t.pendingSplit);
        QCOMPARE(t.warp->mesh->us.size(), size_t(3));
        QCOMPARE(t.warp->mesh->vs.size(), size_t(3));
        // Sans point choisi à un croisement, la commande est grisée (PhotoCraft #12942)
        QTRY_VERIFY(!w.command(QStringLiteral("edit.transform.removeWarpSplit"))->isEnabled());
        // Supprimer le fractionnement au point cliqué
        canvas->warpSplit(img::WarpSplit::Remove);
        QVERIFY(t.warp->mesh->us.size() == 2 || t.warp->mesh->vs.size() == 2);
        // Une ancre choisie à un croisement retire ses deux lignes, où qu'elles soient par rapport au centre ; une ancre
        // du bord, la sienne seule (PhotoCraft #27818)
        {
            auto* size = w.findChild<QComboBox*>(QStringLiteral("warpGrid"));
            size->setCurrentIndex(size->findData(3));
            const std::vector<double> us = t.warp->mesh->us, vs = t.warp->mesh->vs;
            QVERIFY(us.size() == 4 && vs.size() == 4);
            const size_t nx = t.warp->mesh->nx();
            const auto pick = [&](size_t column, size_t row) {
                const size_t k = 3 * row * nx + 3 * column;
                const img::P2 anchor = t.warp->mesh->points[k];
                QTest::mouseClick(canvas, Qt::LeftButton, {}, at(anchor[0], anchor[1]));
                QCOMPARE(canvas->warpSelectedAnchors(), std::vector<size_t>{k});
            };
            pick(2, 1);
            // Convertir le point d'ancrage : lisse à angle et retour, chacun annulable (PhotoCraft #28381)
            {
                QAction* convert = w.command(QStringLiteral("edit.transform.convertWarpAnchorPoint"));
                QCoreApplication::processEvents();
                QVERIFY(convert->isEnabled());
                convert->trigger();
                QVERIFY(canvas->isTransforming() && t.warp->isCorner(3 * nx + 6));
                QVERIFY(canvas->stepWarp(-1) && t.warp->corners.empty());
                QCoreApplication::processEvents();
                QVERIFY(!convert->isEnabled()); // plus de point choisi
                pick(2, 1);
            }
            w.command(QStringLiteral("edit.transform.removeWarpSplit"))->trigger();
            QCOMPARE(t.warp->mesh->us, (std::vector<double>{us[0], us[1], us[3]}));
            QCOMPARE(t.warp->mesh->vs, (std::vector<double>{vs[0], vs[2], vs[3]}));
            size->setCurrentIndex(size->findData(4));
            size->setCurrentIndex(size->findData(3));
            QVERIFY(t.warp->mesh->us == us && t.warp->mesh->vs == vs);
            pick(1, 0);
            QTRY_VERIFY(!w.command(QStringLiteral("edit.transform.removeWarpSplit"))->isEnabled()); // sur le bord : grisée aussi
            canvas->warpSplit(img::WarpSplit::Remove);
            QCOMPARE(t.warp->mesh->us, (std::vector<double>{us[0], us[2], us[3]}));
            QCOMPARE(t.warp->mesh->vs, vs);
        }
        // Grille 4 × 4, puis un style : Arc à 50 %, la poignée d'inflexion règle la courbure
        auto* grid = w.findChild<QComboBox*>(QStringLiteral("warpGrid"));
        grid->setCurrentIndex(grid->findData(4));
        QCOMPARE(t.warp->mesh->us.size(), size_t(5));
        style->setCurrentIndex(style->findData(int(img::WarpStyle::Arc)));
        QVERIFY(t.warp->style == img::WarpStyle::Arc && t.warp->bend == 50 && !t.warp->mesh);
        auto* bend = w.findChild<QDoubleSpinBox*>(QStringLiteral("warpBend"));
        QVERIFY(bend->isEnabled() && grid->isEnabled()); // une taille fait du style une grille de la même forme
        const auto h = t.warp->bendHandle();
        QVERIFY(h);
        drag(at((*h)[0], (*h)[1]), at((*h)[0], (*h)[1] + 15));
        QVERIFY(t.warp->bend < 50);
        QCOMPARE(bend->value(), t.warp->bend);
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(label(), QStringLiteral("Déformation"));
        QCOMPARE(int(alpha(150, 150)), 255);
        s->undo();
        // Passer de la transformation manuelle à la déformation et retour, sans rien changer
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        auto* toWarp = w.findChild<QToolButton*>(QStringLiteral("toWarp"));
        QVERIFY(toWarp && toWarp->isEnabled());
        toWarp->click();
        QVERIFY(t.warp && style->isVisible());
        w.findChild<QToolButton*>(QStringLiteral("toFreeTransform"))->click();
        QVERIFY(canvas->isTransforming() && !t.warp);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isTransforming());
        // Répéter rejoue la dernière déformation
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        drag(at(200, 100), at(240, 80));
        QTest::keyClick(canvas, Qt::Key_Return);
        s->undo();
        QCOMPARE(int(alpha(230, 88)), 0);
        w.command(QStringLiteral("edit.transform.again"))->trigger();
        QCOMPARE(int(alpha(230, 88)), 255);
        s->undo();
        // Les flèches déplacent toute la déformation, une étape annulable à la fois ; un style garde sa courbure, un cylindre
        // reste un cylindre, et le sens suit l'écran dans une vue tournée (PhotoCraft #27831)
        {
            const int before = s->history().index();
            const img::Rect square = img::contentBounds(s->doc().layer(1));
            const auto open = [&](img::WarpStyle kind) {
                w.command(QStringLiteral("edit.transform.warp"))->trigger();
                style->setCurrentIndex(style->findData(int(kind)));
                canvas->setFocus();
            };
            open(img::WarpStyle::Arc);
            const img::Warp arc = *t.warp;
            const auto middle = arc.map(150, 150);
            QTest::keyClick(canvas, Qt::Key_Right);
            QTest::keyClick(canvas, Qt::Key_Down, Qt::ShiftModifier);
            QVERIFY(t.warp->style == img::WarpStyle::Arc && t.warp->bend == 50 && style->currentData().toInt() == int(img::WarpStyle::Arc));
            const auto now = t.warp->map(150, 150);
            QVERIFY(std::abs(now.first - middle.first - 1) < 1e-9 && std::abs(now.second - middle.second - 10) < 1e-9);
            QVERIFY(canvas->canStepWarp(-1) && canvas->stepWarp(-1));
            QCOMPARE(t.warp->moved, (img::P2{1, 0}));
            QVERIFY(canvas->stepWarp(-1) && *t.warp == arc);
            QVERIFY(canvas->stepWarp(1) && canvas->stepWarp(1));
            canvas->resetWarp();
            QVERIFY(t.warp->isIdentity());
            QTest::keyClick(canvas, Qt::Key_Escape);
            QCOMPARE(s->history().index(), before);
            // Validée, la forme déplacée ; à plat, un simple déplacement ; annulé par la flèche opposée, rien
            open(img::WarpStyle::Custom);
            QTest::keyClick(canvas, Qt::Key_Left, Qt::ShiftModifier);
            QTest::keyClick(canvas, Qt::Key_Return);
            QCOMPARE(label(), QStringLiteral("Déformation"));
            QCOMPARE(img::contentBounds(s->doc().layer(1)), square.translated(-10, 0));
            s->undo();
            open(img::WarpStyle::Custom);
            QTest::keyClick(canvas, Qt::Key_Left);
            QTest::keyClick(canvas, Qt::Key_Right);
            QTest::keyClick(canvas, Qt::Key_Return);
            QCOMPARE(s->history().index(), before);
            open(img::WarpStyle::Arc);
            QTest::keyClick(canvas, Qt::Key_Return);
            const img::Rect plain = img::contentBounds(s->doc().layer(1));
            s->undo();
            open(img::WarpStyle::Arc);
            QTest::keyClick(canvas, Qt::Key_Down, Qt::ShiftModifier);
            QTest::keyClick(canvas, Qt::Key_Return);
            const img::Rect lower = img::contentBounds(s->doc().layer(1));
            QVERIFY(std::abs(lower.y - plain.y - 10) <= 1 && std::abs(lower.x - plain.x) <= 1 && std::abs(lower.w - plain.w) <= 1);
            s->undo();
            open(img::WarpStyle::Cylinder);
            const double left = t.warp->values[0];
            canvas->setViewAngle(90);
            QTest::keyClick(canvas, Qt::Key_Up);
            QVERIFY(t.warp->style == img::WarpStyle::Cylinder && std::abs(std::abs(t.warp->values[0] - left) - 1) < 1e-9);
            canvas->setViewAngle(0);
            QVERIFY(!w.command(QStringLiteral("edit.transform.toggleWarpGuides"))->isEnabled()); // ses lignes à lui
            QTest::keyClick(canvas, Qt::Key_Escape);
            // Changer de forme garde le déplacement des flèches, d'un style au cylindre, du cylindre à un style et depuis la
            // grille ; Réinitialiser l'oublie (PhotoCraft, SessionWarp::nudged)
            const auto choose = [&](img::WarpStyle kind) { style->setCurrentIndex(style->findData(int(kind))); };
            open(img::WarpStyle::Cylinder);
            const img::Warp still = *t.warp;
            QTest::keyClick(canvas, Qt::Key_Escape);
            const auto shifted = [&](double dx, double dy) {
                const auto a = t.warp->map(150, 150), b = still.map(150, 150);
                return std::abs(a.first - b.first - dx) < 1e-6 && std::abs(a.second - b.second - dy) < 1e-6;
            };
            open(img::WarpStyle::Arc);
            QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
            QTest::keyClick(canvas, Qt::Key_Up);
            choose(img::WarpStyle::Cylinder);
            QVERIFY(t.warp->style == img::WarpStyle::Cylinder && shifted(10, -1));
            QTest::keyClick(canvas, Qt::Key_Right);
            choose(img::WarpStyle::Flag);
            QCOMPARE(t.warp->moved, (img::P2{11, -1}));
            choose(img::WarpStyle::Cylinder);
            QVERIFY(shifted(11, -1));
            canvas->resetWarp();
            QVERIFY(t.warp->isIdentity());
            choose(img::WarpStyle::Cylinder);
            QVERIFY(shifted(0, 0));
            QTest::keyClick(canvas, Qt::Key_Escape);
            open(img::WarpStyle::Custom);
            QTest::keyClick(canvas, Qt::Key_Down);
            choose(img::WarpStyle::Arc);
            QCOMPARE(t.warp->moved, (img::P2{0, 1}));
            QTest::keyClick(canvas, Qt::Key_Escape);
            open(img::WarpStyle::Arc); // la déformation suivante repart de zéro
            QCOMPARE(t.warp->moved, (img::P2{0, 0}));
            QTest::keyClick(canvas, Qt::Key_Escape);
        }
        // Afficher/masquer les repères : de Toujours au dernier autre choix et retour, sans valider la grille (PhotoCraft
        // #28970) ; le bouton Paramètres règle couleur, opacité, densité et affichage (#12501)
        {
            const WarpGuides kept = w.tools().warpGuides;
            const auto restore = qScopeGuard([&] {
                w.tools().warpGuides = kept;
                QSettings().remove(QStringLiteral("transform/warpGuides"));
            });
            w.tools().warpGuides = {};
            QAction* toggle = w.command(QStringLiteral("edit.transform.toggleWarpGuides"));
            QVERIFY(toggle && !toggle->isEnabled());
            w.command(QStringLiteral("edit.transform.warp"))->trigger();
            QVERIFY(toggle->isEnabled());
            const auto line = [&] { return canvasView(canvas).pixelColor(at(133.333, 150) * canvas->devicePixelRatioF()); };
            const QColor guided = line();
            toggle->trigger();
            QVERIFY(canvas->isTransforming() && t.warp);
            QCOMPARE(w.tools().warpGuides.show, WarpGuides::Show::Auto);
            QVERIFY(line() != guided); // seulement pendant un glissement
            toggle->trigger();
            QCOMPARE(w.tools().warpGuides.show, WarpGuides::Show::Always);
            QCOMPARE(line(), guided);
            auto* gear = w.findChild<QToolButton*>(QStringLiteral("warpGuides"));
            QVERIFY(gear && gear->isVisible() && gear->menu());
            const auto part = [&]<class T>(T*, const char* name) { return gear->menu()->findChild<T*>(QLatin1String(name)); };
            part((QRadioButton*)nullptr, "warpGuidesShow2")->setChecked(true);
            QCOMPARE(w.tools().warpGuides.show, WarpGuides::Show::Never);
            QVERIFY(line() != guided);
            toggle->trigger();
            QCOMPARE(line(), guided);
            toggle->trigger();
            QCOMPARE(w.tools().warpGuides.show, WarpGuides::Show::Never); // le dernier autre choix
            toggle->trigger();
            part((QSpinBox*)nullptr, "warpGuidesOpacity")->setValue(100);
            part((QComboBox*)nullptr, "warpGuidesColor")->setCurrentIndex(3);
            const QColor green = line();
            QVERIFY(green.green() > 200 && green.blue() < 100); // Chartreuse sur le carré rouge
            part((QSpinBox*)nullptr, "warpGuidesDensity")->setValue(1);
            QVERIFY(line() != green);
            QCOMPARE(WarpGuides::load(), w.tools().warpGuides);
            QTest::keyClick(canvas, Qt::Key_Escape);
            QVERIFY(!toggle->isEnabled());
        }
        // Échap désarme d'abord un fractionnement armé : la déformation et ses modifications restent, et l'Échap suivant
        // annule ; le bouton Annuler de la barre d'options annule aussitôt (PhotoCraft #27832)
        const int rest = s->history().index();
        const auto warpBar = [&](const QString& tip) -> QToolButton* {
            for (auto* b : w.findChildren<QToolButton*>())
                if (b->isVisible() && b->toolTip() == tip) return b;
            return nullptr;
        };
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        drag(at(200, 100), at(240, 80));
        const img::Warp bent = *t.warp;
        auto* vertical = w.findChild<QToolButton*>(QStringLiteral("warpSplit1"));
        QVERIFY(vertical && vertical->isVisible());
        vertical->click();
        QVERIFY(t.pendingSplit == img::WarpSplit::Vertical && vertical->isChecked());
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(canvas->isTransforming() && !t.pendingSplit && t.warp && *t.warp == bent);
        QVERIFY(!vertical->isChecked());
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(s->history().index(), rest);
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        vertical->click();
        QVERIFY(t.pendingSplit.has_value());
        QVERIFY(warpBar(QStringLiteral("Annuler la transformation (Échap)")));
        warpBar(QStringLiteral("Annuler la transformation (Échap)"))->click();
        QVERIFY(!canvas->isTransforming());
        // Un cylindre n'a pas de grille à fractionner : un fractionnement armé avant lui ne retient pas Échap
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        vertical->click();
        style->setCurrentIndex(style->findData(int(img::WarpStyle::Cylinder)));
        QVERIFY(t.warp && t.warp->style == img::WarpStyle::Cylinder);
        t.pendingSplit = img::WarpSplit::Vertical;
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(s->history().index(), rest);
    }

    void cropAndStraightenPhotos()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(600, 440, true);
        Session* s = canvas->session();
        // Deux « photos » tournées sur le fond blanc du scan
        img::Layer& bg = s->doc().layer(0);
        for (const auto& [cx, cy, a, color] : {std::tuple{170.0, 150.0, 8.0, img::Rgba8{40, 90, 160, 255}}, std::tuple{430.0, 290.0, -5.0, img::Rgba8{180, 60, 40, 255}}}) {
            const double r = a * std::numbers::pi / 180;
            for (int y = 0; y < 440; ++y)
                for (int x = 0; x < 600; ++x) {
                    const double dx = x + 0.5 - cx, dy = y + 0.5 - cy;
                    const double u = std::cos(r) * dx + std::sin(r) * dy, v = -std::sin(r) * dx + std::cos(r) * dy;
                    if (std::abs(u) < 100 && std::abs(v) < 60) bg.pixels.fillRect({x, y, 1, 1}, color);
                }
        }
        s->doc().resolution = 600;
        s->doc().color.format.sample = img::SampleType::U16;
        s->doc().color.setProfile(img::IccProfile::builtin("display-p3"));
        s->pixelsChanged(QRect(0, 0, 600, 440));
        s->commit(QStringLiteral("Scan"));
        // Le calque sélectionné autorise la commande, la détection porte sur toute l'image fusionnée.
        auto* crop = w.command(QStringLiteral("file.automate.cropAndStraightenPhotos"));
        QTRY_VERIFY(crop->isEnabled());
        s->addLayer();
        QVERIFY(s->groupSelected(QStringLiteral("Dossier")));
        const int group = s->doc().active();
        s->setActiveLayer(1);
        s->setLayerVisible(group, false);
        QTRY_VERIFY(!crop->isEnabled());
        s->setLayerVisible(group, true);
        QTRY_VERIFY(crop->isEnabled());
        s->setLayerLocks(group, img::LockAll);
        QTRY_VERIFY(!crop->isEnabled());
        s->setLayerLocks(group, 0);
        QTRY_VERIFY(crop->isEnabled());
        s->setLayerLocks(1, img::LockPixels);
        QTRY_VERIFY(!crop->isEnabled());
        s->setLayerLocks(1, img::LockPosition);
        QTRY_VERIFY(crop->isEnabled());
        s->deselectLayers();
        QTRY_VERIFY(!crop->isEnabled());
        s->setActiveLayer(1);
        QTRY_VERIFY(crop->isEnabled());
        // Plusieurs calques choisis : refusé, rien ne change (PhotoCraft 6494914b68)
        {
            s->setActiveLayer(0);
            s->toggleLayerSelected(1);
            QCOMPARE(s->doc().selectedLayers().size(), size_t(2));
            const int at = s->history().index();
            QTRY_VERIFY(crop->isEnabled());
            QString said;
            expectBox(w, &said);
            crop->trigger();
            QVERIFY2(said.startsWith(QStringLiteral("Plusieurs calques sont sélectionnés")), qPrintable(said));
            QCOMPARE(s->history().index(), at);
            s->setActiveLayer(0);
            s->setActiveLayer(1);
        }
        // La sélection du scan disparaît, une étape de son historique (PhotoCraft #29955)
        s->combineSelection(img::Mask::rect(600, 440, {0, 0, 600, 440}), img::Mask::Op::Replace, QStringLiteral("Tout sélectionner"));
        const int before = s->history().index();
        crop->trigger();
        QVERIFY(!s->doc().hasSelection());
        QCOMPARE(QString::fromStdString(s->history().label(before + 1)), QStringLiteral("Rogner et redresser les photos"));
        // Deux nouveaux documents, droits, de la taille des photos ; les pixels du scan ne changent pas
        QTabWidget* tabs = w.findChild<QTabWidget*>(QStringLiteral("documentTabs"));
        QCOMPARE(tabs->count(), 3);
        QCOMPARE(s->history().index(), before + 1);
        QVERIFY(w.currentSession() != s && w.currentSession()->title().endsWith(QStringLiteral(" copie 1"))); // la première devant (PhotoCraft #29950)
        QVERIFY(tabs->currentIndex() == 1);
        tabs->setCurrentIndex(2);
        Session* last = w.currentSession();
        QVERIFY(last != s && last->title().endsWith(QStringLiteral(" copie 2")));
        QVERIFY(last->isModified()); // jamais enregistré (PhotoCraft #29212)
        QVERIFY(std::abs(last->doc().width() - 200) <= 4 && std::abs(last->doc().height() - 120) <= 4);
        QVERIFY(last->doc().layer(0).background);
        QCOMPARE(last->doc().resolution, 600.);
        QCOMPARE(last->doc().color.format.sample, img::SampleType::U16);
        QCOMPARE(last->doc().color.profile, s->doc().color.profile);
        const img::Rgba8 mid = last->doc().layer(0).pixelAt(last->doc().width() / 2, last->doc().height() / 2);
        QVERIFY(mid.r > 150 && mid.b < 80);
        // Un fond uni : rien à découper
        w.newDocument(300, 200, true);
        bool told = false;
        const auto whenDialog = [](const QString& title, std::function<void(QDialog*)> act) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, [timer, title, act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg || dlg->windowTitle() != title) return;
                timer->stop();
                timer->deleteLater();
                act(dlg);
            });
            timer->start(10);
        };
        whenDialog(QStringLiteral("Imagine"), [&](QDialog* dlg) {
            told = true;
            dlg->accept();
        });
        w.command(QStringLiteral("file.automate.cropAndStraightenPhotos"))->trigger();
        QVERIFY(told);
        QCOMPARE(tabs->count(), 4);
    }

    // Échelle basée sur le contenu : Échap referme le menu, puis le volet éventuel, puis la boîte (PhotoCraft #30941).
    void contentAwareScaleEscape()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.activateWindow();
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        Session* s = canvas->session();
        s->addLayer();
        s->fill({192, 48, 32, 255}, img::FillOptions{}, QStringLiteral("Remplir"));
        const int steps = s->history().count();
        auto* layers = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QVERIFY(layers);
        layers->setFocus();
        QTRY_VERIFY(layers->hasFocus());
        QAction* scale = w.command(QStringLiteral("edit.contentAwareScale"));
        scale->trigger();
        QVERIFY(canvas->isTransforming() && w.tools().transform.contentAware);
        QTRY_VERIFY(canvas->hasFocus());
        TransformState& t = w.tools().transform;
        t.scaleX = 0.75;
        auto* amount = w.findChild<QSpinBox*>(QStringLiteral("casAmount"));
        QVERIFY(amount);
        amount->setValue(60);
        for (bool history : {false, true}) {
            if (history) w.command(QStringLiteral("window.panel.history"))->trigger();
            bool grey = false, closed = false;
            QTimer::singleShot(0, &w, [&] {
                if (auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget())) {
                    grey = std::ranges::none_of(menu->actions(), [](QAction* a) { return !a->isSeparator() && a->isEnabled(); });
                    QTest::keyClick(menu, Qt::Key_Escape);
                    closed = !menu->isVisible();
                    if (!closed) menu->close(); // ne pas bloquer l'essai si Échap n'a pas fermé le menu
                }
            });
            const QPoint at = canvas->fromDoc({50, 40}).toPoint();
            QContextMenuEvent rightClick(QContextMenuEvent::Mouse, at, canvas->mapToGlobal(at));
            QApplication::sendEvent(canvas, &rightClick);
            QVERIFY(grey && closed);
            QVERIFY(w.lastContextLabels_.contains(QStringLiteral("Inclinaison")));
            QVERIFY(canvas->isTransforming() && t.contentAware);
            QCOMPARE(t.scaleX, 0.75);
            QCOMPARE(t.casAmount, 60.0);
            QCOMPARE(bool(w.panelIcons()->flyout()), history);
        }
        QTRY_COMPARE(w.focusWidget(), canvas);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!w.panelIcons()->flyout() && canvas->isTransforming());
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(s->history().count(), steps);
        scale->trigger();
        QVERIFY(canvas->isTransforming());
        QTRY_COMPARE(w.focusWidget(), canvas);
        QTest::keyClick(canvas, Qt::Key_Escape); // sans menu ni volet, la première touche suffit
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(s->history().count(), steps);
    }

    void contentAwareScale()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer();
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const auto pixel = [&](int x, int y) { return s->doc().layer(1).pixelAt(x, y); };
        TransformState& t = w.tools().transform;
        // Bande grise de 200 × 50 en (100, 100) avec une barre rouge de 10 px au milieu
        s->doc().layer(1).pixels.fillRect({100, 100, 200, 50}, {128, 128, 128, 255});
        for (int x = 195; x < 205; ++x) // barre rayée : chaque colonne a de l'énergie
            s->doc().layer(1).pixels.fillRect({x, 100, 1, 50}, x % 2 ? img::Rgba8{255, 0, 0, 255} : img::Rgba8{200, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 400, 300));
        s->commit(QStringLiteral("Bande"));
        QTRY_VERIFY(w.command(QStringLiteral("edit.contentAwareScale"))->isEnabled());
        w.command(QStringLiteral("edit.contentAwareScale"))->trigger();
        QVERIFY(canvas->isTransforming() && t.contentAware);
        auto* amount = w.findChild<QSpinBox*>(QStringLiteral("casAmount"));
        QVERIFY(amount && amount->isVisible() && amount->value() == 100);
        t.casLink = false;
        QVERIFY(t.link && !t.linked()); // son lien est à part de celui de la transformation (PhotoCraft #30922)
        // La poignée de droite tirée de 100 px vers la gauche : la bande passe à 100 px de large
        drag(at(300, 125), at(200, 125));
        QVERIFY(std::abs(t.scaleX - 0.5) < 0.01 && t.angle == 0);
        drag(at(150, 160), at(150, 175)); // hors de la boîte : pas de rotation en homothétie
        QCOMPARE(t.angle, 0.0);
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(label(), QStringLiteral("Echelle basée sur le contenu"));
        QCOMPARE(int(pixel(250, 125).a), 0); // la place laissée est vide
        int red = 0;
        for (int x = 100; x < 200; ++x) red += pixel(x, 125).r >= 200 && pixel(x, 125).g == 0;
        QCOMPARE(red, 10); // la barre rouge garde sa largeur
        s->undo();
        // Quantité 0 : une mise à l'échelle simple, la barre se rétrécit
        w.command(QStringLiteral("edit.contentAwareScale"))->trigger();
        QVERIFY(t.casLink); // remis à chaque ouverture
        amount->setValue(0);
        QCOMPARE(t.casAmount, 0.0);
        drag(at(300, 125), at(200, 125));
        QTest::keyClick(canvas, Qt::Key_Return);
        red = 0;
        for (int x = 100; x < 200; ++x) red += pixel(x, 125).r >= 190 && pixel(x, 125).g < 30;
        QVERIFY(red < 8);
        s->undo();
        // Le même point de référence que la transformation manuelle : Alt met à l'échelle autour de lui
        w.command(QStringLiteral("edit.contentAwareScale"))->trigger();
        w.tools().showReferencePoint = true;
        emit canvas->transformChanged();
        QTest::mouseClick(w.findChild<QToolButton*>(QStringLiteral("referenceAnchor3")), Qt::LeftButton);
        QCOMPARE(t.pivot(), QPointF(100, 125));
        QTest::mousePress(canvas, Qt::LeftButton, Qt::AltModifier, at(300, 125));
        for (const double x : {250., 200.}) {
            QMouseEvent move(QEvent::MouseMove, QPointF(at(x, 125)), canvas->mapToGlobal(QPointF(at(x, 125))), Qt::NoButton, Qt::LeftButton, Qt::AltModifier);
            QApplication::sendEvent(canvas, &move);
        }
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::AltModifier, at(200, 125));
        QVERIFY(std::abs(t.scaleX - 0.5) < 0.01);
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(int(pixel(105, 125).a), 255); // à gauche rien ne bouge
        QCOMPARE(int(pixel(210, 125).a), 0);
        w.tools().showReferencePoint = false;
        // La transformation manuelle remontre l'angle et l'interpolation, pas la Quantité
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(!t.contentAware && !amount->isVisible());
        QTest::keyClick(canvas, Qt::Key_Escape);
    }


    // Masques de fusion, masques filtrants et couches alpha d'un document 16 bits : peints et filtrés dans leurs valeurs
    void masksKeepDepth()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(300, 60, false);
        Session* s = canvas->session();
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        cmd("image.mode.bits16")->trigger();
        QCOMPARE(s->doc().color.format.sample, img::SampleType::U16);
        std::vector<float> ramp(300 * 60);
        for (size_t i = 0; i < ramp.size(); ++i) ramp[i] = (static_cast<float>(i) + 0.4f) / static_cast<float>(ramp.size());
        const auto value = [](const img::LayerMask& m, int x, int y) {
            float v = 0;
            img::readMaskRow(m, x, y, 1, &v);
            return v;
        };
        const auto at = [&](int x, int y) { return ramp[static_cast<size_t>(y * 300 + x)]; };
        constexpr float eps = 2.01f / 65535;
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        QVERIFY(s->newChannel(QStringLiteral("Alpha 1")));
        for (const bool channel : {false, true}) {
            const auto target = [&]() -> const img::LayerMask& { return channel ? s->doc().channels[0].plane : *s->doc().activeLayer()->mask; };
            if (channel) s->selectChannel(img::alphaBase(s->doc()), false);
            else {
                s->selectChannel(-1, false);
                s->setEditingMask(true);
            }
            QCOMPARE(static_cast<const img::Plane*>(s->paintTarget()), static_cast<const img::Plane*>(&target()));
            img::writeCoverage(s->paintTarget()->pixels, img::SampleType::U16, s->doc().bounds(), ramp.data());
            s->commit(QStringLiteral("dégradé"));
            QVERIFY(std::abs(value(target(), 123, 45) - at(123, 45)) < eps);
            // Un remplissage ne change que la sélection
            img::FillOptions half;
            half.opacity = 0.5f;
            s->doc().setSelection(img::Mask::rect(300, 60, {10, 10, 20, 20}));
            QVERIFY(s->fill({0, 0, 0, 255}, half, QStringLiteral("Remplir")));
            QVERIFY(std::abs(value(target(), 15, 15) - at(15, 15) / 2) < eps);
            QVERIFY(std::abs(value(target(), 35, 15) - at(35, 15)) < eps);
            s->undo();
            QVERIFY(std::abs(value(target(), 15, 15) - at(15, 15)) < eps);
            // Négatif, puis un flou qui garde une rampe telle quelle loin des bords
            s->doc().setSelection(img::Mask{});
            QVERIFY(cmd("image.adjustments.invert")->isEnabled());
            cmd("image.adjustments.invert")->trigger();
            QVERIFY(std::abs(value(target(), 123, 45) - (1 - at(123, 45))) < eps);
            QVERIFY(std::abs(value(target(), 290, 3) - (1 - at(290, 3))) < eps);
            cmd("filter.blur.blur")->trigger();
            QVERIFY(std::abs(value(target(), 123, 45) - (1 - at(123, 45))) < 8 * eps);
            s->undo();
            s->undo();
            QVERIFY(std::abs(value(target(), 123, 45) - at(123, 45)) < eps);
        }
        // Retour en 8 bits : des masques ordinaires
        s->selectChannel(-1, false);
        cmd("image.mode.bits8")->trigger();
        QVERIFY(!s->doc().activeLayer()->mask->pixels.color() && !s->doc().channels[0].plane.pixels.color());
        QCOMPARE(int(s->doc().channels[0].plane.value(123, 45)), int(std::lround(at(123, 45) * 255)));
        s->undo();
        QVERIFY(std::abs(value(s->doc().channels[0].plane, 123, 45) - at(123, 45)) < eps);
        // Masque filtrant
        s->setEditingMask(false);
        QVERIFY(s->fill({200, 40, 90, 255}, {}, QStringLiteral("Remplir")));
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        cmd("filter.blur.average")->trigger();
        QVERIFY(s->doc().activeLayer()->smart && s->doc().activeLayer()->smart->filterMask);
        s->setEditingFilterMask(true);
        img::FillOptions part;
        part.opacity = 0.3f;
        QVERIFY(s->fill({0, 0, 0, 255}, part, QStringLiteral("Remplir")));
        QVERIFY(std::abs(value(*s->doc().activeLayer()->smart->filterMask, 100, 30) - 0.7f) < eps);
        s->setUnsaved(false);
    }

    // Copier conserve la marge du rectangle. Coller choisit le cadre à centrer
    // d’après le document, la sélection et la place disponible (PhotoCraft #21540, #12522).
    // Un dessin SVG du presse-papiers devient des pixels, un par unité : format natif, sinon texte (PhotoCraft #21018)
    void pasteSvg()
    {
        const QByteArray svg = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"20\"><rect width=\"20\" height=\"20\" fill=\"#ff0000\"/></svg>";
        MainWindow w;
        w.resize(900, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(100, 80, false)->session();
        const auto put = [&](const QByteArray& native, const QString& text) {
            auto* data = new QMimeData;
            if (!native.isEmpty()) data->setData(QStringLiteral("image/svg+xml"), native);
            if (!text.isEmpty()) data->setText(text);
            QApplication::clipboard()->setMimeData(data);
        };
        QAction* paste = w.command(QStringLiteral("edit.paste"));
        // Un SVG natif illisible laisse la place au texte ; un texte ordinaire ne se colle pas
        for (const auto& [native, text] : {std::pair<QByteArray, QString>{svg, {}}, {"<svg", QStringLiteral("\n ") + QString::fromUtf8(svg)}}) {
            put(native, text);
            QTRY_VERIFY(paste->isEnabled());
            const int before = s->doc().layerCount();
            QTimer::singleShot(20, &w, [] { // la boîte Coller (PhotoCraft #11158)
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                dlg->findChild<QRadioButton*>(QStringLiteral("pasteAsPixels"))->click();
                dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            });
            paste->trigger();
            QCOMPARE(s->doc().layerCount(), before + 1);
            const img::Rect b = img::contentBounds(*s->doc().activeLayer());
            QCOMPARE(b.w, 20);
            QCOMPARE(b.h, 20);
            QCOMPARE(s->doc().activeLayer()->pixelAt(b.x + 5, b.y + 5), (img::Rgba8{255, 0, 0, 255}));
        }
        const int count = s->doc().layerCount();
        put({}, QStringLiteral("texte < svg"));
        paste->trigger();
        QCOMPARE(s->doc().layerCount(), count);
        QApplication::clipboard()->clear();
        QSettings().remove(QStringLiteral("pasteVector"));
    }

    void pastePlacement()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(400, 300, false);
        Session* s = canvas->session();
        const auto run = [&](const char* command) { w.command(QLatin1String(command))->trigger(); };
        const auto select = [&](img::Rect r) { s->selectMask(img::Mask::rect(400, 300, r), QStringLiteral("Rectangle")); };
        const auto bounds = [](Session* target) { return toQRect(img::contentBounds(*target->doc().activeLayer())); };
        const QRect ink(50, 50, 40, 20);
        s->doc().layer(0).pixels.fillRect(toRect(ink), {200, 15, 30, 255});
        s->commit(QStringLiteral("Peinture"));
        select({30, 30, 100, 100});
        run("edit.copy");
        QCOMPARE(QApplication::clipboard()->image().size(), QSize(100, 100));
        run("edit.paste");
        QCOMPARE(bounds(s), QRect(60, 70, 40, 20));
        QVERIFY(!s->doc().hasSelection());
        s->undo();
        QVERIFY(s->doc().hasSelection());
        select({250, 50, 100, 100});
        run("edit.paste");
        QCOMPARE(bounds(s), QRect(280, 90, 40, 20));
        s->undo();
        select({390, 290, 10, 10});
        run("edit.paste");
        QCOMPARE(bounds(s), QRect(360, 280, 40, 20));
        s->undo();
        run("edit.pasteSpecial.pasteInPlace");
        QCOMPARE(bounds(s), ink);
        s->undo();
        // Dans un document d'une autre taille : le milieu des pixels garde sa fraction ; à une autre résolution, sa place
        // (PhotoCraft #29679)
        {
            CanvasWidget* home = w.currentCanvas();
            const QSize from = s->docRect().size();
            for (const double dpi : {72., 72.009, 300.}) {
                Session* other = w.newDocument(from.width() * 2, from.height() / 2, false)->session();
                other->doc().resolution = dpi;
                run("edit.pasteSpecial.pasteInPlace");
                const QPoint at(int((ink.x() + ink.width() / 2.) * 2 - ink.width() / 2.), int((ink.y() + ink.height() / 2.) / 2 - ink.height() / 2.));
                QCOMPARE(bounds(other), dpi > 100 ? ink : QRect(at, ink.size()));
                other->setUnsaved(false);
            }
            w.documentArea()->tabs()->setCurrentIndex(w.documentArea()->indexOf(home));
        }
        select({0, 0, 10, 10});
        for (const char* command : {"edit.pasteSpecial.pasteInto", "edit.pasteSpecial.pasteOutside"}) {
            run(command);
            QCOMPARE(bounds(s), QRect(20, 20, 40, 20)); // le cadre copié reste dans l'image, comme avec Coller (#29682)
            QVERIFY(s->doc().activeLayer()->mask && !s->doc().activeLayer()->mask->linked);
            s->undo();
        }
        // Valeurs de PhotoCraft #29682 : une image de 100 × 100 collée dans une sélection près des bords
        {
            const QMimeData* held = QApplication::clipboard()->mimeData();
            auto* kept = new QMimeData;
            for (const QString& f : held->formats()) kept->setData(f, held->data(f));
            const QImage image = QApplication::clipboard()->image();
            QImage full(100, 100, QImage::Format_ARGB32);
            full.fill(Qt::red);
            QApplication::clipboard()->setImage(full);
            for (const auto& [r, at] : {std::pair{img::Rect{0, 0, 20, 20}, QPoint(0, 0)}, {{380, 280, 20, 20}, {300, 200}}, {{10, 200, 40, 80}, {0, 190}},
                                        {{150, 10, 100, 20}, {150, 0}}, {{300, 20, 80, 60}, {290, 0}}, {{100, 100, 200, 100}, {150, 100}}})
                for (const char* command : {"edit.pasteSpecial.pasteInto", "edit.pasteSpecial.pasteOutside"}) {
                    select(r);
                    run(command);
                    QCOMPARE(bounds(s), QRect(at, QSize(100, 100)));
                    s->undo();
                }
            // Avec un plan de travail, la place centrée sur la sélection reste, même hors de l'image
            select({0, 0, 20, 20});
            const auto before = s->doc().layers();
            img::Layer board;
            board.group = true;
            board.artboard = img::Artboard{{0, 0, 200, 200}, img::Artboard::Background::Transparent};
            s->doc().addLayer("Plan");
            s->doc().activeLayer()->group = true;
            s->doc().activeLayer()->artboard = board.artboard;
            s->setActiveLayer(0);
            select({0, 0, 20, 20});
            run("edit.pasteSpecial.pasteInto");
            QCOMPARE(bounds(s), QRect(-40, -40, 100, 100));
            s->undo();
            s->doc().restore(before, 0, {});
            s->commit(QStringLiteral("Sans plan"));
            if (!image.isNull()) kept->setImageData(image);
            QApplication::clipboard()->setMimeData(kept);
        }
        // Sans sélection, au milieu de la zone de travail quand elle est entière à l'écran (PhotoCraft #29661)
        s->deselect();
        run("edit.paste");
        QCOMPARE(bounds(s), QRect(180, 140, 40, 20));
        s->undo();

        // Si la copie est hors champ, le centre de la vue prend le relais.
        canvas->zoomTo(10, QPointF(canvas->width(), canvas->height()) / 2);
        canvas->centerOn({300, 210});
        run("edit.paste");
        QCOMPARE(bounds(s), QRect(270, 180, 40, 20));
        s->undo();

        // Dans un autre document, la marge est conservée sur chaque axe où elle tient.
        select({30, 30, 100, 100});
        run("edit.copyMerged");
        const auto pasteTo = [&](int width, int height) {
            auto* view = w.newDocument(width, height, false);
            view->centerOn({width / 2., height / 2.});
            run("edit.paste");
            return bounds(view->session());
        };
        QCOMPARE(pasteTo(400, 300), QRect(170, 120, 40, 20));
        QCOMPARE(pasteTo(120, 40), QRect(30, 10, 40, 20));
        QCOMPARE(pasteTo(48, 8), QRect(4, 0, 40, 20));
        QCOMPARE(pasteTo(30, 12), QRect(0, 0, 40, 20));

        // Un presse-papiers externe ne reprend ni la source ni ses marges.
        QImage external(50, 20, QImage::Format_ARGB32);
        external.fill(Qt::transparent);
        external.setPixelColor(18, 8, Qt::red);
        QApplication::clipboard()->setImage(external);
        QCOMPARE(pasteTo(30, 12), QRect(18, 8, 1, 1));
    }

    // Copier puis Coller, d'un document 16 bits CMJN à l'autre et sur place : les encres mêmes ; une image venue
    // d'ailleurs entre-temps n'est pas confondue avec la copie
    void pasteKeepsDepth()
    {
        MainWindow w;
        const auto inks = [&](float first) {
            Session* s = w.newDocument(40, 30, false)->session();
            w.command(QStringLiteral("image.mode.cmyk"))->trigger();
            w.command(QStringLiteral("image.mode.bits16"))->trigger();
            std::vector<float> px;
            for (int i = 0; i < 40 * 30; ++i) px.insert(px.end(), {first, .2345f, .3456f, .4567f, 1.f});
            img::writeNative(s->doc().layer(0).pixels, s->doc().color, s->doc().bounds(), px.data());
            s->pixelsChanged(QRect(0, 0, 40, 30));
            s->commit(QStringLiteral("Image"));
            return s;
        };
        const auto at = [](Session* s, int x, int y) {
            std::array<float, 5> v{};
            const img::Layer& l = *s->doc().activeLayer();
            img::readNative(l.pixels, s->doc().color, {x - l.x, y - l.y, 1, 1}, v.data());
            return v;
        };
        Session* a = inks(.1234f);
        a->doc().setSelection(img::Mask::rect(40, 30, {5, 6, 12, 10}));
        emit a->selectionChanged();
        w.command(QStringLiteral("edit.copy"))->trigger();
        const auto from = at(a, 8, 8);
        w.command(QStringLiteral("edit.pasteSpecial.pasteInPlace"))->trigger();
        QCOMPARE(a->doc().layerCount(), 2);
        QVERIFY(at(a, 8, 8) == from && at(a, 2, 2)[4] == 0);
        Session* b = inks(.9f);
        w.command(QStringLiteral("edit.pasteSpecial.pasteInPlace"))->trigger();
        QCOMPARE(b->doc().layerCount(), 2);
        QVERIFY(at(b, 8, 8) == from);
        // Copier avec fusion
        b->doc().setSelection(img::Mask::rect(40, 30, {5, 6, 12, 10}));
        emit b->selectionChanged();
        w.command(QStringLiteral("edit.copyMerged"))->trigger();
        w.command(QStringLiteral("edit.pasteSpecial.pasteInPlace"))->trigger();
        for (size_t c = 0; c < 5; ++c) QVERIFY(std::abs(at(b, 8, 8)[c] - from[c]) < 2e-5f);
        // Le presse-papiers change : l'image du système est collée
        QImage white(12, 10, QImage::Format_ARGB32);
        white.fill(Qt::white);
        QApplication::clipboard()->setImage(white);
        w.command(QStringLiteral("edit.paste"))->trigger();
        const img::Layer& l = *b->doc().activeLayer();
        QVERIFY(at(b, l.x + 4, l.y + 4)[3] < .02f);
    }

    // Utiliser comme motif, dans un document CMJN 16 bits : Remplir, le Tampon de motif et la Pièce rendent ses encres. Un
    // motif pris dans une image en couleurs indexées se tamponne dans une image de même palette, et pas les autres
    // Texte, objets dynamiques et pile de fichiers hors du RVB 8 bits
    void exactTextAndSmartObjects()
    {
        const auto at = [](const img::Document& d, int i, int x, int y) {
            std::array<float, 5> v{};
            const img::Layer& l = d.layer(i);
            img::readNative(l.pixels, d.color, {x - l.x, y - l.y, 1, 1}, v.data());
            return v;
        };
        using img::ColorMode, img::SampleType;
        for (const img::PixelFormat f : {img::PixelFormat{ColorMode::Rgb, SampleType::U16}, img::PixelFormat{ColorMode::Rgb, SampleType::F32},
                                         img::PixelFormat{ColorMode::Cmyk, SampleType::U16}, img::PixelFormat{ColorMode::Grayscale, SampleType::U8}}) {
            img::Document d(120, 90);
            d.color.format = f;
            d.addLayer("texte");
            img::TextContent t;
            t.text = "HHH";
            t.size = 70;
            t.color = {.1234f, .4321f, .6789f};
            img::Layer& l = d.layer(0);
            l.text = std::make_shared<const img::TextContent>(t);
            renderTextLayer(l);
            const size_t n = size_t(f.channels());
            const img::PaintColor want = img::PaintColor::fromSrgb(d.color, {t.color[0], t.color[1], t.color[2], 1});
            const img::Rect b = img::contentBounds(l);
            QVERIFY(!b.empty() && l.pixels.color());
            int full = 0, partial = 0;
            for (int y = b.y; y < b.y + b.h; ++y)
                for (int x = b.x; x < b.x + b.w; ++x) {
                    const auto px = at(d, 0, x, y);
                    if (px[n - 1] <= .02f) continue;
                    ++(px[n - 1] > .999f ? full : partial);
                    for (size_t c = 0; c + 1 < n; ++c) QVERIFY2(std::abs(px[c] - want.native[c]) < (f.sample == SampleType::U8 ? .0021f : 3e-5f), qPrintable(QStringLiteral("%1 %2 %3 a %4").arg(int(f.mode)).arg(px[c]).arg(want.native[c]).arg(px[n - 1]))); // la couleur exacte, bords compris
                }
            QVERIFY(full > 50 && partial > 0);
        }
        // Un fichier 16 bits porte une pile 8 bits à 16 bits ; l'ouverture en objet dynamique garde le format du fichier
        QTemporaryDir dir;
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(20, 16, false);
        Session* s = canvas->session();
        QVERIFY(w.writeFile(canvas, dir.filePath(QStringLiteral("huit.imagine"))));
        w.command(QStringLiteral("image.mode.bits16"))->trigger();
        std::vector<float> px;
        for (int i = 0; i < 20 * 16; ++i) px.insert(px.end(), {.1234f, .2345f, .3456f, 1.f});
        img::writeNative(s->doc().layer(0).pixels, s->doc().color, s->doc().bounds(), px.data());
        s->pixelsChanged(QRect(0, 0, 20, 16));
        s->commit(QStringLiteral("Image"));
        const QString deep = dir.filePath(QStringLiteral("seize.imagine"));
        QVERIFY(w.writeFile(canvas, deep));
        const auto exact = [&](const img::Document& d, int i) {
            const auto v = at(d, i, 9, 9);
            return std::abs(v[0] - .1234f) < 3e-5f && std::abs(v[1] - .2345f) < 3e-5f && std::abs(v[2] - .3456f) < 3e-5f;
        };
        for (const bool smart : {false, true}) {
            CanvasWidget* c = w.loadFilesIntoStack({deep, dir.filePath(QStringLiteral("huit.imagine"))}, smart);
            QVERIFY(c);
            QVERIFY(c->session()->doc().color.format.sample == SampleType::U16);
            QVERIFY(exact(c->session()->doc(), smart ? 0 : 1));
        }
        // Un document fait par une commande n'a jamais été enregistré (PhotoCraft #29212)
        QVERIFY(w.currentSession()->isModified());
        w.openAsSmartObject(deep);
        QVERIFY(w.currentSession()->isModified());
        const img::Document& o = w.currentSession()->doc();
        QVERIFY(o.layer(0).smart && o.color.format.sample == SampleType::U16 && exact(o, 0));
    }

    void patternKeepsDepth()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, false);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.command(QStringLiteral("image.mode.cmyk"))->trigger();
        w.command(QStringLiteral("image.mode.bits16"))->trigger();
        const auto paint = [&](std::array<float, 5> ink) {
            std::vector<float> px;
            for (int i = 0; i < 60 * 40; ++i) px.insert(px.end(), ink.begin(), ink.end());
            img::writeNative(s->doc().layer(0).pixels, s->doc().color, s->doc().bounds(), px.data());
            s->pixelsChanged(QRect(0, 0, 60, 40));
            s->commit(QStringLiteral("Image"));
        };
        const auto at = [&](int x, int y) {
            std::array<float, 5> v{};
            img::readNative(s->doc().layer(0).pixels, s->doc().color, {x, y, 1, 1}, v.data());
            return v;
        };
        const auto same = [](const std::array<float, 5>& a, const std::array<float, 5>& b) {
            for (size_t c = 0; c < 5; ++c)
                if (std::abs(a[c] - b[c]) > 3e-5f) return false;
            return true;
        };
        const std::array<float, 5> ink{.1234f, .2345f, .3456f, .4567f, 1}, other{.7f, .1f, .2f, .05f, 1};
        paint(ink);
        const std::optional<img::Pattern> pattern = s->patternFromImage();
        QVERIFY(pattern && pattern->exact && !pattern->table);
        auto& library = PatternLibrary::instance();
        const auto restore = qScopeGuard([&] { library.reset(); });
        library.add(*pattern);
        library.reload();
        QVERIFY(img::sameClip(pattern->exact, library.groups().back().items.back().exact));
        paint(other);
        s->fill({}, {}, QStringLiteral("Remplir"), &*pattern);
        QVERIFY(same(at(30, 20), ink));
        s->undo();
        QVERIFY(same(at(30, 20), other));
        w.setTool(Tool::PatternStamp);
        auto& t = w.tools();
        t.pattern = *pattern;
        const auto whenDialog = [](const QString& title, std::function<void(QDialog*)> act) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, [timer, title, act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg || dlg->windowTitle() != title) return;
                timer->stop();
                timer->deleteLater();
                act(dlg);
            });
            timer->start(10);
        };
        // Calque › Nouveau calque de remplissage › Motif : les mêmes valeurs
        whenDialog(QStringLiteral("Nouveau calque"), [&](QDialog* dlg) {
            whenDialog(QStringLiteral("Remplissage de motif"), [&](QDialog* box) {
                emit box->findChild<PatternPicker*>(QStringLiteral("patternPicker"))->chosen(*pattern);
                box->accept();
            });
            dlg->accept();
        });
        w.command(QStringLiteral("layer.newFillLayer.pattern"))->trigger();
        QCOMPARE(s->doc().layerCount(), 2);
        QVERIFY(s->doc().layer(1).fill && img::sameClip(s->doc().layer(1).fill->patternExact, pattern->exact));
        const auto mixed = [&] {
            std::array<float, 4> v{};
            s->doc().compositeNative({30, 20, 1, 1}, v.data());
            return v;
        };
        const std::array<float, 4> want = img::pixelToRgba(s->doc().color.format, ink.data(), s->doc().color.cmyk.get());
        for (size_t c = 0; c < 4; ++c) QVERIFY(std::abs(mixed()[c] - want[c]) < 1e-3f);
        s->undo();
        QCOMPARE(s->doc().layerCount(), 1);
        t.patternStampPattern = *pattern;
        t.patternStamp.size = 16;
        t.patternStamp.hardness = 1;
        const auto click = [&](int x, int y) { QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({x + .5, y + .5}).toPoint()); };
        click(30, 20);
        QVERIFY(same(at(30, 20), ink) && same(at(3, 3), other));
        s->undo();

        // Couleurs indexées
        QSignalSpy refused(canvas, &CanvasWidget::refused);
        disconnect(canvas, &CanvasWidget::refused, &w, nullptr);
        auto table = std::make_shared<img::ColorTable>();
        table->colors = {{0, 0, 0}, {255, 255, 255}};
        s->doc().color = img::DocumentColor{.format = {img::ColorMode::Indexed, img::SampleType::U8}};
        s->doc().color.table = table;
        click(30, 20);
        QCOMPARE(refused.count(), 1);
        img::Pattern own{"à moi", 1, 1, {255, 255, 255, 255}};
        own.table = std::make_shared<const img::ColorTable>(*table);
        library.add(own);
        library.reload();
        t.patternStampPattern = library.groups().back().items.back();
        QVERIFY(t.patternStampPattern && t.patternStampPattern->table && *t.patternStampPattern->table == *table);
        click(30, 20);
        QCOMPARE(refused.count(), 1);
    }

    // Tous les outils de retouche, à la souris, hors du RVB 8 bits : des valeurs plus fines que 1/255, et rien d'autre de touché
    void retouchKeepsDepth()
    {
        using img::ColorMode;
        using img::SampleType;
        struct Mode {
            const char* command;
            const char* depth;
            ColorMode mode;
        };
        constexpr int W = 120, H = 80;
        for (const Mode& m : {Mode{nullptr, "image.mode.bits16", ColorMode::Rgb}, Mode{nullptr, "image.mode.bits32", ColorMode::Rgb},
                              Mode{"image.mode.cmyk", "image.mode.bits16", ColorMode::Cmyk}, Mode{"image.mode.lab", "image.mode.bits16", ColorMode::Lab},
                              Mode{"image.mode.grayscale", "image.mode.bits16", ColorMode::Grayscale}}) {
            MainWindow w;
            w.resize(1200, 800);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            CanvasWidget* canvas = w.newDocument(W, H, false);
            QTRY_VERIFY(canvas->width() > 50);
            Session* s = canvas->session();
            if (m.command) {
                QTimer::singleShot(50, &w, [] {
                    if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()); box && box->defaultButton()) box->defaultButton()->click();
                });
                w.command(QLatin1String(m.command))->trigger();
            }
            w.command(QLatin1String(m.depth))->trigger();
            const img::DocumentColor color = s->doc().color;
            QCOMPARE(color.format.mode, m.mode);
            const auto n = static_cast<size_t>(color.format.channels());
            const auto paint = [&](bool flat) {
                std::vector<float> px(static_cast<size_t>(W * H) * n);
                for (size_t i = 0; i < px.size(); ++i) {
                    const size_t x = i / n % W, y = i / n / W, c = i % n;
                    px[i] = c + 1 == n ? 1.f : flat ? .2f + static_cast<float>(c) * .05f : .15f + static_cast<float>((x * (c + 1) + y * y / 3) % 70) * .01013f;
                }
                img::writeNative(s->doc().layer(0).pixels, color, s->doc().bounds(), px.data());
                s->pixelsChanged(QRect(0, 0, W, H));
                s->commit(QStringLiteral("Image"));
            };
            const auto read = [&] {
                std::vector<float> v(static_cast<size_t>(W * H) * n);
                img::readNative(s->doc().layer(0).pixels, color, s->doc().bounds(), v.data());
                return v;
            };
            paint(false);
            const auto at = [&](QPointF p) { return canvas->fromDoc(p).toPoint(); };
            const auto stroke = [&](QPointF from, QPointF to, Qt::KeyboardModifiers mods = {}) {
                QTest::mousePress(canvas, Qt::LeftButton, mods, at(from));
                QTest::mouseMove(canvas, at((from + to) / 2));
                QTest::mouseMove(canvas, at(to));
                QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(to));
            };
            // Change des pixels près du trait, finement ; ailleurs, au bit près ; annuler rend tout
            const auto check = [&](const QString& name, const std::vector<float>& before, int index, bool changes = true) {
                const QByteArray where = (name + QLatin1Char(' ') + QString::fromLatin1(m.command ? m.command : m.depth)).toUtf8();
                const std::vector<float> after = read();
                bool changed = false, fine = false;
                for (size_t i = 0; i < after.size(); ++i) {
                    if (after[i] == before[i]) continue;
                    QVERIFY2(i / n / W > 10 && i / n / W < 70, where.constData());
                    changed = true;
                    fine = fine || std::abs(after[i] * 255 - std::round(after[i] * 255)) > .02f;
                }
                QVERIFY2(changed == changes && fine == changes, where.constData());
                while (s->history().index() > index) s->undo();
                QVERIFY2(read() == before, where.constData());
            };
            auto& t = w.tools();
            t.foreground = QColor(200, 80, 60);
            const bool grey = n == 2;
            for (const Tool tool : {Tool::Blur, Tool::Sharpen, Tool::Smudge, Tool::Dodge, Tool::Burn, Tool::Sponge, Tool::ColorReplacement, Tool::BackgroundEraser}) {
                w.setTool(tool);
                t.retouchSettings(tool).brush.size = 16;
                const int index = s->history().index();
                const std::vector<float> before = read();
                stroke({40, 40}, {70, 40});
                // Refusés par Photoshop : Remplacement de couleur en gris et en RVB 32 bits, Gomme d'arrière-plan en 32 bits
                const bool real = color.format.sample == SampleType::F32;
                const bool refused = (grey && (tool == Tool::Sponge || tool == Tool::ColorReplacement)) || (real && (tool == Tool::ColorReplacement || tool == Tool::BackgroundEraser));
                check(toolName(tool), before, index, !refused);
            }
            for (const Tool tool : {Tool::CloneStamp, Tool::Healing, Tool::SpotHealing, Tool::MixerBrush, Tool::Remove}) {
                w.setTool(tool);
                t.clone.brush.size = t.heal.brush.size = t.spotHeal.brush.size = t.mixerBrush.size = 14;
                const int index = s->history().index();
                const std::vector<float> before = read();
                if (tool == Tool::CloneStamp || tool == Tool::Healing) stroke({30, 30}, {30, 30}, Qt::AltModifier);
                stroke({60, 42}, {80, 42});
                check(toolName(tool), before, index);
            }
            // Pièce : le contenu sélectionné est réparé d'après l'endroit visé
            {
                const int index = s->history().index();
                const std::vector<float> before = read();
                s->doc().setSelection(img::Mask::rect(W, H, {30, 30, 16, 16}));
                QVERIFY(s->patch(QPoint(35, 3), t.patch));
                check(QStringLiteral("Pièce"), before, index);
                s->doc().setSelection({});
            }
            // Formes d'historique : l'instantané d'ouverture est en RVB 8 bits, refusées comme dans Photoshop
            QSignalSpy refused(canvas, &CanvasWidget::refused);
            disconnect(canvas, &CanvasWidget::refused, &w, nullptr); // pas de boîte
            const std::vector<float> now = read();
            const int index = s->history().index();
            for (const Tool tool : {Tool::HistoryBrush, Tool::ArtHistoryBrush}) {
                w.setTool(tool);
                stroke({40, 40}, {70, 40});
                // CMJN et Lab : seule la forme d'historique artistique est refusée (PhotoCraft convertit la source de l'autre)
                const bool allowed = tool == Tool::HistoryBrush && (m.mode != ColorMode::Rgb);
                QCOMPARE(refused.count(), allowed ? 0 : 1);
                QCOMPARE(read() == now, !allowed);
                refused.clear();
                while (s->history().index() > index) s->undo();
            }
            // Document ouvert tel quel : son propre état d'ouverture revient au bit près
            QTemporaryDir dir;
            const QString path = dir.filePath(QStringLiteral("profond.imagine"));
            QString error;
            QVERIFY2(s->writeNative(path, error), qPrintable(error));
            MainWindow again;
            again.resize(1200, 800);
            again.show();
            QVERIFY(QTest::qWaitForWindowExposed(&again));
            QVERIFY(again.openFile(path));
            canvas = again.currentCanvas();
            QTRY_VERIFY(canvas->width() > 50);
            s = canvas->session();
            const std::vector<float> opened = read();
            QVERIFY(opened == now);
            paint(true);
            again.setTool(Tool::HistoryBrush);
            again.tools().historyBrush.size = 20;
            again.tools().historyBrush.hardness = 1;
            stroke({40, 40}, {70, 40});
            const std::vector<float> back = read();
            const size_t middle = static_cast<size_t>(40 * W + 55) * n;
            for (size_t c = 0; c < n; ++c)
                QVERIFY2(back[middle + c] == opened[middle + c], qPrintable(QStringLiteral("%1 %2 : %3, %4").arg(QLatin1String(m.depth)).arg(int(m.mode)).arg(back[middle + c], 0, 'g', 9).arg(opened[middle + c], 0, 'g', 9)));
        }
    }

    // Chaque filtre calcule sur les valeurs exactes du document : en 16 bits, son résultat ne tombe pas sur les 256 niveaux
    // d'une image 8 bits ; il passe dans tous les modes, sélection douce comprise
    void filtersKeepDepth()
    {
        using img::ColorMode;
        using img::SampleType;
        setFilterSeedOverride(1);
        const auto random = qScopeGuard([] { setFilterSeedOverride(std::nullopt); });
        // Sans boîte (titre vide) ou avec ; false : ses couleurs sont pures par nature
        struct Filter {
            const char* id;
            const char* title;
            bool fine = true;
        };
        const std::vector<Filter> filters = {
            {"filter.noise.despeckle", ""}, {"filter.sharpen.sharpen", ""}, {"filter.sharpen.sharpenMore", ""}, {"filter.sharpen.sharpenEdges", ""},
            {"filter.pixelate.facet", ""}, {"filter.pixelate.fragment", ""}, {"filter.video.ntscColors", ""}, {"filter.stylize.findEdges", ""},
            {"filter.stylize.solarize", ""}, {"filter.render.clouds", ""}, {"filter.render.differenceClouds", ""},
            {"filter.sharpen.unsharpMask", "Accentuation"}, {"filter.sharpen.smartSharpen", "Netteté optimisée"}, {"filter.other.highPass", "Passe-haut"},
            {"filter.other.minimum", "Minimum"}, {"filter.other.maximum", "Maximum"}, {"filter.other.custom", "Personnalisé"},
            {"filter.other.hsbHsl", "Paramètres TSL/TSI"}, {"filter.noise.median", "Médiane"}, {"filter.noise.dustAndScratches", "Antipoussière"},
            {"filter.noise.addNoise", "Ajout de bruit"}, {"filter.noise.reduceNoise", "Réduction du bruit"}, {"filter.distort.twirl", "Tourbillon"},
            {"filter.distort.pinch", "Contraction"}, {"filter.distort.spherize", "Sphérisation"}, {"filter.distort.ripple", "Ondulation"},
            {"filter.distort.wave", "Onde"}, {"filter.distort.polarCoordinates", "Coordonnées polaires"}, {"filter.distort.zigZag", "Zigzag"},
            {"filter.pixelate.mosaic", "Mosaïque"}, {"filter.pixelate.crystallize", "Cristallisation"}, {"filter.pixelate.pointillize", "Pointillisme"},
            {"filter.pixelate.mezzotint", "Mezzo-tinto", false}, {"filter.pixelate.colorHalftone", "Demi-teintes couleur"},
            {"filter.stylize.emboss", "Estampage"}, {"filter.stylize.diffuse", "Diffusion"}, {"filter.stylize.traceContour", "Courbes de niveau", false},
            {"filter.stylize.wind", "Soufflerie"}, {"filter.stylize.oilPaint", "Peinture à l'huile"}, {"filter.stylize.extrude", "Extrusion"},
            {"filter.stylize.tiles", "Carrelage", false}, {"filter.render.lensFlare", "Halo"}, {"filter.render.lightingEffects", "Eclairage"},
            {"filter.render.fibers", "Fibres"}, {"filter.blurGallery.fieldBlur", "Galerie d'effets de flou"}, {"filter.blurGallery.spinBlur", "Galerie d'effets de flou"},
            {"filter.video.deInterlace", "Désentrelacement"}, {"filter.filterGallery", "Galerie de filtres"}};
        struct Mode {
            const char* command;
            const char* depth;
            ColorMode mode;
            SampleType sample;
        };
        // Les effets de la galerie par leur nom, au menu Filtre
        const auto initial = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(initial); });
        auto prefs = initial;
        prefs.galleryMenus = true;
        prefs.save();
        constexpr int W = 48, H = 32;
        for (const Mode& m : {Mode{nullptr, "image.mode.bits16", ColorMode::Rgb, SampleType::U16}, Mode{nullptr, "image.mode.bits32", ColorMode::Rgb, SampleType::F32},
                              Mode{"image.mode.cmyk", "image.mode.bits16", ColorMode::Cmyk, SampleType::U16}, Mode{"image.mode.lab", "image.mode.bits16", ColorMode::Lab, SampleType::U16},
                              Mode{"image.mode.grayscale", "image.mode.bits16", ColorMode::Grayscale, SampleType::U16}}) {
            MainWindow w;
            Session* s = w.newDocument(W, H, false)->session();
            if (m.command) {
                QTimer::singleShot(50, &w, [] { // Niveaux de gris demande s'il faut supprimer les couleurs
                    if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()); box && box->defaultButton()) box->defaultButton()->click();
                });
                w.command(QLatin1String(m.command))->trigger();
            }
            w.command(QLatin1String(m.depth))->trigger();
            const img::DocumentColor color = s->doc().color;
            QVERIFY(color.format.mode == m.mode && color.format.sample == m.sample);
            const auto n = static_cast<size_t>(color.format.channels());
            std::vector<float> px(static_cast<size_t>(W * H) * n);
            for (size_t i = 0; i < px.size(); ++i) {
                const size_t x = i / n % W, y = i / n / W, c = i % n;
                // Des rampes et des bords, différents dans chaque couche, jamais sur un niveau 8 bits
                px[i] = c + 1 == n ? 1.f : .1f + static_cast<float>((x * (c + 1) + y * 3 + (x > 20 && y > 8 ? 30 : 0)) % 80) * .01013f;
            }
            img::writeNative(s->doc().layer(0).pixels, color, s->doc().bounds(), px.data());
            s->pixelsChanged(QRect(0, 0, W, H));
            s->commit(QStringLiteral("Image"));
            const auto read = [&] {
                std::vector<float> v(px.size());
                img::readNative(s->doc().layer(0).pixels, color, s->doc().bounds(), v.data());
                return v;
            };
            const std::vector<float> before = read();
            for (size_t i = 0; i < px.size(); ++i) QVERIFY(std::abs(before[i] - px[i]) < 1e-4f); // toutes les couches sont la cible, noir du CMJN compris
            for (const Filter& f : filters) {
                if (m.mode == ColorMode::Cmyk && QLatin1String(f.id) == QLatin1String("filter.video.deInterlace")) continue; // refusé (PhotoCraft #28024)
                // La sélection laisse la gauche telle quelle
                if (QLatin1String(f.id) == QLatin1String("filter.stylize.emboss")) s->doc().setSelection(img::Mask::rect(W, H, {8, 0, W - 8, H}));
                const int state = s->history().index();
                bool closed = !*f.title;
                if (*f.title)
                    QTimer::singleShot(0, &w, [&closed] {
                        if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                            closed = true;
                            dlg->accept();
                        }
                    });
                QAction* action = w.command(QLatin1String(f.id));
                if (QLatin1String(f.id) == QLatin1String("filter.filterGallery")) { // refusée ici (PhotoCraft #30204), mais pas un seul de ses effets
                    QVERIFY(action && !action->isEnabled());
                    action = w.findChild<QAction*>(QStringLiteral("filter.gallery.coloredPencil"));
                }
                if (m.mode == ColorMode::Rgb && m.sample == SampleType::F32 && (QLatin1String(f.id) == QLatin1String("filter.sharpen.sharpenEdges") || QLatin1String(f.id) == QLatin1String("filter.noise.despeckle") || QLatin1String(f.id) == QLatin1String("filter.noise.reduceNoise"))) {
                    QVERIFY(action && !action->isEnabled()); // PhotoCraft #30251, #30194, #31762
                    continue;
                }
                if (m.mode == ColorMode::Lab && (QLatin1String(f.id) == QLatin1String("filter.stylize.solarize") || QLatin1String(f.id) == QLatin1String("filter.render.differenceClouds"))) {
                    QVERIFY(action && !action->isEnabled()); // PhotoCraft #30264, #30233
                    continue;
                }
                if (m.mode == ColorMode::Rgb) { // PhotoCraft #32466, #32177 ; en 32 bits, #30263
                    const QLatin1String id(f.id);
                    const bool eightOnly = id == QLatin1String("filter.stylize.wind") || id == QLatin1String("filter.stylize.tiles");
                    const bool not32 = id == QLatin1String("filter.stylize.findEdges") || id == QLatin1String("filter.stylize.solarize");
                    if (eightOnly || (not32 && m.sample == SampleType::F32)) {
                        QVERIFY2(action && !action->isEnabled(), f.id);
                        s->doc().setSelection(img::Mask{});
                        continue;
                    }
                }
                { // PhotoCraft #29593, #29824, #30240, #30255, #30719, #30822, #31313
                    const QLatin1String id(f.id);
                    const bool rgb = m.mode == ColorMode::Rgb, deep = rgb && m.sample == SampleType::F32;
                    const bool median = id == QLatin1String("filter.noise.dustAndScratches") || id == QLatin1String("filter.noise.median"), hsb = id == QLatin1String("filter.other.hsbHsl");
                    const bool colorOnly = hsb || id == QLatin1String("filter.render.lensFlare") || id == QLatin1String("filter.stylize.oilPaint") || id == QLatin1String("filter.video.ntscColors");
                    if ((deep && (median || hsb)) || (!rgb && colorOnly) || (id == QLatin1String("filter.stylize.extrude") && (rgb || m.mode == ColorMode::Lab))) {
                        QVERIFY2(action && !action->isEnabled(), f.id);
                        s->doc().setSelection(img::Mask{});
                        continue;
                    }
                }
                QVERIFY2(action && action->isEnabled(), f.id);
                action->trigger();
                QVERIFY2(closed, f.id);
                const std::vector<float> after = read();
                int fine = 0, changed = 0;
                for (size_t i = 0; i < after.size(); ++i) {
                    QVERIFY2(std::isfinite(after[i]), f.id);
                    if (i % n + 1 == n || after[i] == before[i]) continue;
                    ++changed;
                    const double v = m.sample == SampleType::F32 ? img::linearToSrgb(std::max(after[i], 0.f)) * 255.0 : after[i] * 255.0;
                    fine += std::abs(v - std::round(v)) > 1e-3;
                }
                // Les couleurs NTSC ne touchent que les couleurs vives ; le noyau de départ de Personnalisé ne change rien
                const QLatin1String id(f.id);
                QVERIFY2(changed > 40 || id == QLatin1String("filter.video.ntscColors") || id == QLatin1String("filter.other.custom"), f.id);
                if (changed > 40 && f.fine)
                    QVERIFY2(fine > changed / 5, qPrintable(QStringLiteral("%1 %2 : %3 / %4").arg(QLatin1String(f.id), QLatin1String(m.depth)).arg(fine).arg(changed)));
                if (s->doc().hasSelection()) {
                    QVERIFY2(after[0] == before[0] && after[n * 7] == before[n * 7] && changed > 40,
                             qPrintable(QStringLiteral("%1 %2 : %3 %4 %5").arg(QLatin1String(f.id)).arg(int(m.mode)).arg(double(after[0] - before[0])).arg(double(after[n * 7] - before[n * 7])).arg(changed)));
                    s->doc().setSelection(img::Mask{});
                }
                if (s->history().index() > state) s->undo();
                QVERIFY2(read() == before, f.id);
            }
            s->setUnsaved(false);
        }
    }

    // Ouvrir et enregistrer sans perdre le mode, la profondeur, la densité ni le profil ; exports : sRVB et profil
    void imageFilesKeepDepth()
    {
        using img::ColorMode;
        using img::SampleType;
        QTemporaryDir dir;
        const QString root = dir.path();
        const auto flat = [](ColorMode mode, SampleType sample, bool alpha, const char* icc) {
            img::FlatImage f;
            f.allocate(40, 30, {mode, sample});
            f.alpha = alpha;
            f.dpi = 150;
            for (size_t i = 0; i < f.pixels(); ++i) {
                for (int c = 0; c < f.format.colors(); ++c) img::writeSample(f.at(i), sample, c, static_cast<float>((i * static_cast<size_t>(3 + c * 2)) % 1200) / 1199.f);
                img::writeSample(f.at(i), sample, f.format.colors(), alpha && i % 3 ? 0.5f : 1.f);
            }
            if (icc) f.icc = img::IccProfile::builtin(icc)->bytes();
            return f;
        };
        struct Case {
            const char* file;
            ColorMode mode;
            SampleType sample;
            bool alpha;
            const char* icc;
        };
        const Case cases[] = {{"rgb16.png", ColorMode::Rgb, SampleType::U16, false, "adobe-rgb-compat"}, {"rgba16.png", ColorMode::Rgb, SampleType::U16, true, "display-p3"},
                              {"rgb8.png", ColorMode::Rgb, SampleType::U8, false, "srgb"},                {"gray16.png", ColorMode::Grayscale, SampleType::U16, false, "gray-gamma-2.2"},
                              {"gray8.png", ColorMode::Grayscale, SampleType::U8, false, "sgray"},       {"graya16.png", ColorMode::Grayscale, SampleType::U16, true, "dot-gain-20-compat"},
                              {"graya8.png", ColorMode::Grayscale, SampleType::U8, true, "sgray"},       {"cmyk16.tif", ColorMode::Cmyk, SampleType::U16, true, "coated-fogra39"},
                              {"lab16.tif", ColorMode::Lab, SampleType::U8, false, nullptr},             {"rgb32.tif", ColorMode::Rgb, SampleType::F32, true, "linear-srgb"},
                              {"rgb32.exr", ColorMode::Rgb, SampleType::F32, true, "linear-srgb"},       {"gray32.exr", ColorMode::Grayscale, SampleType::F32, false, "linear-gray"}};
        QString error;
        for (const Case& c : cases) {
            const img::FlatImage f = flat(c.mode, c.sample, c.alpha, c.icc);
            const img::Document doc = img::documentFromFlat(f, "Arrière-plan", "Calque 0");
            const QString path = root + QLatin1Char('/') + QLatin1String(c.file);
            const QByteArray bytes = imageio::write(doc, QFileInfo(path).suffix(), {}, error);
            QVERIFY2(!bytes.isEmpty(), qPrintable(error));
            QFile out(path);
            QVERIFY(out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size());
            out.close();
            img::Document back;
            QVERIFY2(imageio::read(path, {}, back, error), qPrintable(error));
            if (qstrcmp(c.file, "gray32.exr") == 0) { // une couche grise d'un EXR s'ouvre en RVB (PhotoCraft #16149)
                QVERIFY(back.color.format == (img::PixelFormat{ColorMode::Rgb, SampleType::F32}));
                QVERIFY(back.color.profile && back.color.profile->bytes() == img::IccProfile::builtin("linear-srgb")->bytes());
                const img::FlatImage opened = img::flatFromDocument(back);
                for (size_t i = 0; i < f.pixels(); ++i)
                    for (int k = 0; k < 3; ++k) QCOMPARE(img::readSample(opened.at(i), SampleType::F32, k), img::readSample(f.at(i), SampleType::F32, 0));
                continue;
            }
            QVERIFY2(back.color.format == f.format, c.file);
            if (c.icc) QVERIFY2(back.color.profile && back.color.profile->bytes() == f.icc, c.file);
            if (!path.endsWith(QLatin1String(".exr"))) QVERIFY2(std::abs(back.resolution - 150) < 0.02, c.file);
            QCOMPARE(back.layer(0).background, !c.alpha);
            if (!f.format.plainRgb8()) QVERIFY2(img::flatFromDocument(back).px == f.px, c.file);
            else QCOMPARE(mergedAt(back, 7, 5), mergedAt(doc, 7, 5));
        }
        // Une image 8 bits sans profil s'ouvre comme avant, en RVB 8 bits sans profil
        QImage plain(20, 10, QImage::Format_RGB32);
        plain.fill(QColor(10, 200, 30));
        QVERIFY(plain.save(root + QStringLiteral("/plain.png")));
        img::Document doc;
        QVERIFY(imageio::read(root + QStringLiteral("/plain.png"), {}, doc, error));
        QVERIFY(doc.color == img::DocumentColor{} && doc.layer(0).background && mergedAt(doc, 3, 3).g == 200);
        // JPEG gris et CMJN
        const auto write = [&](const img::Document& d, const QString& name) {
            QFile out(root + QLatin1Char('/') + name);
            const QByteArray b = imageio::write(d, QFileInfo(name).suffix(), {100}, error);
            return !b.isEmpty() && out.open(QIODevice::WriteOnly) && out.write(b) == b.size();
        };
        const auto smooth = [](ColorMode mode, const char* icc) {
            img::FlatImage f;
            f.allocate(32, 32, {mode, SampleType::U8});
            for (size_t i = 0; i < f.pixels(); ++i)
                for (int c = 0; c < f.format.channels(); ++c) f.at(i)[c] = c == f.format.colors() ? 255 : static_cast<uint8_t>(20 + 40 * c + i / 32 * 2);
            f.icc = img::IccProfile::builtin(icc)->bytes();
            return f;
        };
        for (const auto& [mode, icc, name] : {std::tuple{ColorMode::Grayscale, "gray-gamma-2.2", "gray.jpg"}, std::tuple{ColorMode::Cmyk, "coated-cmyk", "cmyk.jpg"}}) {
#if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
            if (mode == ColorMode::Cmyk) continue;
#endif
            const img::FlatImage f = smooth(mode, icc);
            QVERIFY2(write(img::documentFromFlat(f, "a", "b"), QLatin1String(name)), qPrintable(error));
            QVERIFY(imageio::read(root + QLatin1Char('/') + QLatin1String(name), {}, doc, error));
            QCOMPARE(doc.sourceJpegQuality, 100);
            QVERIFY2(doc.color.format == f.format && doc.color.profile && doc.color.profile->bytes() == f.icc, name);
            const img::FlatImage g = img::flatFromDocument(doc);
            int most = 0;
            for (size_t i = 0; i < f.px.size(); ++i) most = std::max(most, std::abs(f.px[i] - g.px[i]));
            QVERIFY2(most <= 3, qPrintable(QString::number(most)));
        }
        // Palette : couleurs indexées, la table gardée à l'enregistrement en PNG, GIF et BMP
        QImage indexed(8, 4, QImage::Format_Indexed8);
        indexed.setColorTable({qRgb(255, 0, 0), qRgb(0, 0, 255), qRgba(0, 0, 0, 0)});
        indexed.fill(1);
        indexed.setPixel(0, 0, 2);
        indexed.setPixel(1, 0, 0);
        QVERIFY(indexed.save(root + QStringLiteral("/p.png")));
        QVERIFY(imageio::read(root + QStringLiteral("/p.png"), {}, doc, error));
        QCOMPARE(doc.sourceJpegQuality, 0);
        QVERIFY(doc.color.format.mode == ColorMode::Indexed && doc.color.table && doc.color.table->transparent == 2 && !doc.layer(0).background);
        for (const char* name : {"q.png", "q.gif", "q.bmp"}) {
            QVERIFY2(write(doc, QLatin1String(name)), qPrintable(error));
            img::Document again;
            QVERIFY(imageio::read(root + QLatin1Char('/') + QLatin1String(name), {}, again, error));
            QVERIFY2(again.color.format.mode == ColorMode::Indexed && again.color.table->colors[1] == (std::array<uint8_t, 3>{0, 0, 255}), name);
            QCOMPARE(mergedAt(again, 1, 0).r, uint8_t(255));
            QCOMPARE(mergedAt(again, 0, 0).a, uint8_t(QLatin1String(name) == QLatin1String("q.bmp") ? 255 : 0));
        }

        // Exporter sous : Convertir en sRVB change les nombres, Incorporer le profil met le bon
        img::FlatImage wide = flat(ColorMode::Rgb, SampleType::U8, false, "adobe-rgb-compat");
        for (size_t i = 0; i < wide.pixels(); ++i) {
            const uint8_t px[4] = {100, 200, 60, 255};
            std::memcpy(wide.at(i), px, 4);
        }
        Session s(img::documentFromFlat(wide, "a", "b"), QStringLiteral("Ouvrir"));
        QSettings().remove(QStringLiteral("exportAs"));
        ExportAsDialog dlg(nullptr, &s);
        auto* srgb = dlg.findChild<QCheckBox*>(QStringLiteral("exportSrgb"));
        auto* embed = dlg.findChild<QCheckBox*>(QStringLiteral("exportEmbed"));
        QVERIFY(srgb->isEnabled() && srgb->isChecked() && embed->isEnabled() && !embed->isChecked());
        const auto exported = [&] { return QImage::fromData(dlg.encoded(1)); };
        const QRgb converted = exported().pixel(3, 3);
        QVERIFY(qRed(converted) < 60 && qGreen(converted) >= 200); // plus saturé en sRVB
        QVERIFY(exported().colorSpace().iccProfile().isEmpty());
        embed->setChecked(true);
        QCOMPARE(exported().colorSpace().iccProfile(), QByteArray(reinterpret_cast<const char*>(img::IccProfile::builtin("srgb")->bytes().data()), qsizetype(img::IccProfile::builtin("srgb")->bytes().size())));
        srgb->setChecked(false);
        QCOMPARE(exported().pixel(3, 3), qRgb(100, 200, 60));
        QCOMPARE(exported().colorSpace().iccProfile(), QByteArray(reinterpret_cast<const char*>(wide.icc.data()), qsizetype(wide.icc.size())));
        QSettings().remove(QStringLiteral("exportAs"));
    }

    void imageProcessorSeries()
    {
        const auto initial = rawio::Defaults::load();
        const auto restore = qScopeGuard([&] { initial.save(); });
        rawio::Defaults defaults;
        defaults.interactive = false;
        defaults.profile = "srgb";
        defaults.save();
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        QDir root(tmp.path());
        QVERIFY(root.mkpath("serie/suite") && root.mkpath("serie/sorties"));
        ImageProcessorSettings st;
        st.useOpen = st.sameLocation = false;
        st.openFirst = st.subfolders = st.keepStructure = true;
        st.inputDir = root.filePath("serie");
        st.outputDir = root.filePath("serie/sorties");
        st.quality = 11;
        st.copyright = QStringLiteral("© Essai");
        st.psd = st.tiff = st.tiffLzw = true;
        st.psdResize = true;
        st.psdWidth = 128;
        st.psdHeight = 96;

        // Un fichier de réglages est indépendant de l’ordre des actions et ne peut pas en substituer une autre.
        const std::vector<img::ActionSet> sets{{"Divers", {{"Autre"}}}, {"Photo", {{"Contraste"}, {"Inverser"}}}};
        ImageProcessorSettings saved = st;
        saved.runAction = saved.skipExisting = true;
        saved.actionSetName = "Photo";
        saved.actionName = "Inverser";
        const auto put = [](const QString& name, const QByteArray& data) {
            QFile f(name);
            return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
        };
        QVERIFY(ImageProcessorSettings::decode(saved.encode()) == saved);
        auto invalid = saved;
        invalid.quality = 13;
        QVERIFY(!ImageProcessorSettings::decode(invalid.encode()));
        const auto preset = root.filePath("reglages.json");
        QVERIFY(put(preset, saved.encode()));
        MainWindow w;
        ImageProcessorDialog dlg(&w, true, sets);
        QString error;
        QVERIFY2(dlg.loadPreset(preset, error), qPrintable(error));
        saved.actionSet = saved.action = 1;
        QVERIFY(dlg.settings() == saved);
        QVERIFY(dlg.savePreset(preset, error));
        dlg.findChild<QCheckBox*>("ipSkipExisting")->click();
        QVERIFY(!dlg.settings().skipExisting);
        QVERIFY(dlg.loadPreset(preset, error));
        QVERIFY(dlg.settings() == saved);
        invalid = saved;
        invalid.actionName = "Absente";
        QVERIFY(put(preset, invalid.encode()));
        QVERIFY(!dlg.loadPreset(preset, error) && !error.isEmpty());
        QVERIFY(dlg.settings() == saved);
        QVERIFY(put(preset, "{}"));
        QVERIFY(!dlg.loadPreset(preset, error) && dlg.settings() == saved);
        if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            dlg.show();
            QVERIFY(QTest::qWaitForWindowExposed(&dlg));
            dlg.grab().save(dir + "/processeur-reglages.png");
            dlg.hide();
        }

        QImage png(24, 16, QImage::Format_RGB32);
        png.fill(Qt::red);
        QVERIFY(png.save(root.filePath("serie/00.png")));
        QVERIFY(put(root.filePath("serie/01.dng"), "invalide"));
        const auto bytes = bayerDng();
        const QByteArray raw(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()));
        QVERIFY(put(root.filePath("serie/a.dng"), raw));
        QVERIFY(put(root.filePath("serie/suite/b.DNG"), raw));
        img::CameraRaw first, other;
        first.exposure = -1;
        other.exposure = 1;
        const img::RawCrop crop{.25, .25, .75, .75, 0};
        const auto xmp = saveCameraRawXmp(other, {});
        QVERIFY(put(root.filePath("serie/a.xmp"), saveCameraRawXmp(first, crop)));
        QVERIFY(put(root.filePath("serie/suite/b.xmp"), xmp));
        auto sources = w.processorSources(st);
        QCOMPARE(sources.size(), size_t(4));
        QStringList written, errors;
        // Annuler le premier développement laisse aussi le PNG précédent sans sortie.
        QTimer::singleShot(0, &w, [] { if (auto* dlg = currentCameraRawDialog()) dlg->reject(); });
        const auto stopped = processImages(st, sources, written, errors, {}, &w);
        QVERIFY(stopped.cancelled && written.isEmpty() && !root.exists("serie/sorties/JPEG"));
        int dialogs = 0;
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, &w, [&] {
            auto* dialog = currentCameraRawDialog();
            if (!dialog || !dialog->isVisible()) return;
            ++dialogs;
            const auto close = qScopeGuard([&] { dialog->accept(); });
            QCOMPARE(dialog->settings().exposure, -1.f);
            QVERIFY(dialog->crop() == crop);
            auto settings = dialog->settings();
            settings.exposure = -.5f;
            dialog->setSettings(settings);
        });
        timer.start(10);
        errors.clear();
        const auto report = processImages(st, sources, written, errors, {}, &w);
        timer.stop();
        QCOMPARE(dialogs, 1);
        QCOMPARE(report.sources, 4);
        QCOMPARE(report.failures, 1);
        QCOMPARE(report.loaded, 3);
        QCOMPARE(report.saved, 9);
        QCOMPARE(written.size(), 9);
        QVERIFY(report.text().contains("01.dng") && report.text().contains("suite/JPEG/b.jpg"));
        const QImage a(root.filePath("serie/sorties/JPEG/a.jpg")), b(root.filePath("serie/sorties/suite/JPEG/b.jpg"));
        QCOMPARE(a.size(), QSize(64, 48));
        QCOMPARE(b, a);
        QCOMPARE(QImage(root.filePath("serie/sorties/JPEG/00.jpg")).size(), QSize(24, 16));
        QFile side(root.filePath("serie/suite/b.xmp"));
        QVERIFY(side.open(QIODevice::ReadOnly));
        QCOMPARE(side.readAll(), xmp);
        QCOMPARE(processorInputFiles(st).size(), 4);
        if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            showProcessorReport(&w, report);
            auto* panel = w.findChild<QDialog*>("processorReport");
            QVERIFY(panel && QTest::qWaitForWindowExposed(panel));
            panel->grab().save(dir + "/processeur-bilan.png");
            panel->close();
        }

        st.openFirst = false;
        st.skipExisting = true;
        written.clear();
        errors.clear();
        const auto skipped = processImages(st, w.processorSources(st), written, errors, {}, &w);
        QCOMPARE(skipped.skipped, 9);
        QVERIFY(written.isEmpty() && errors.size() == 1);
        st.skipExisting = false;
        st.psd = st.tiff = false;
        const auto numbered = processImages(st, w.processorSources(st), written, errors, {}, &w);
        QCOMPARE(numbered.renamed, 3);
        QVERIFY(root.exists("serie/sorties/suite/JPEG/b_1.jpg"));
        QCOMPARE(QImage(root.filePath("serie/sorties/suite/JPEG/b_1.jpg")).size(), QSize(128, 96));
        QCOMPARE(QImage(root.filePath("serie/sorties/suite/JPEG/b.jpg")), b);
        st.sameLocation = true;
        QVERIFY(root.mkpath("serie/suite/JPEG"));
        QVERIFY(png.save(root.filePath("serie/suite/JPEG/source.png")));
        QVERIFY(png.save(root.filePath("serie/suite/JPEG/resultat.jpg")));
        const auto files = processorInputFiles(st);
        QVERIFY(files.contains(root.filePath("serie/suite/JPEG/source.png")));
        QVERIFY(!files.contains(root.filePath("serie/suite/JPEG/resultat.jpg")));
    }

    void imageProcessor()
    {
        QCOMPARE(jpegQuality(0), 1);
        QCOMPARE(jpegQuality(12), 100);
        QCOMPARE(jpegQuality(5), 42);
        QTemporaryDir dir;
        QDir(dir.path()).mkpath(QStringLiteral("src/sous"));
        QImage a(400, 300, QImage::Format_RGB32);
        a.fill(Qt::red);
        QImage b(100, 50, QImage::Format_RGB32);
        b.fill(Qt::green);
        QVERIFY(a.save(dir.filePath(QStringLiteral("src/a.png"))));
        QVERIFY(b.save(dir.filePath(QStringLiteral("src/sous/b.png"))));
        QCOMPARE(processorFolderFiles(dir.filePath(QStringLiteral("src")), false).size(), 1);
        QCOMPARE(processorFolderFiles(dir.filePath(QStringLiteral("src")), true).size(), 2);

        MainWindow w;
        ImageProcessorSettings st;
        st.useOpen = false;
        st.inputDir = dir.filePath(QStringLiteral("src"));
        st.subfolders = true;
        st.sameLocation = false;
        st.outputDir = dir.filePath(QStringLiteral("out"));
        QDir(dir.path()).mkpath(QStringLiteral("out"));
        st.keepStructure = true;
        st.jpegResize = true;
        st.jpegWidth = 200;
        st.jpegHeight = 200;
        st.copyright = QStringLiteral("© Test");
        QStringList written, errors;
        processImages(st, w.processorSources(st), written, errors);
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char('\n'))));
        QCOMPARE(written.size(), 2);
        // Ajusté à 200 × 200 sans être agrandi, dans un sous-dossier JPEG, structure conservée
        QImage outA(dir.filePath(QStringLiteral("out/JPEG/a.jpg")));
        QCOMPARE(outA.size(), QSize(200, 150));
        QVERIFY(qRed(outA.pixel(100, 75)) > 240);
        QCOMPARE(QImage(dir.filePath(QStringLiteral("out/sous/JPEG/b.jpg"))).size(), QSize(100, 50));
        QImageReader meta(dir.filePath(QStringLiteral("out/JPEG/a.jpg")));
        QVERIFY(meta.text(QStringLiteral("Copyright")).contains(QStringLiteral("© Test")));
        const auto rights = fileInfoFromFile(dir.filePath(QStringLiteral("out/JPEG/a.jpg")), {});
        QCOMPARE(rights.copyright, std::string("© Test"));
        QCOMPARE(rights.copyrightStatus, 1);
        // Une seconde passe n'écrase rien : « a_1.jpg »
        written.clear();
        processImages(st, w.processorSources(st), written, errors);
        QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("out/JPEG/a_1.jpg"))));
        // TIFF : l'image fusionnée sur du blanc, sans couche alpha (PhotoCraft #13898)
        {
            QDir(dir.path()).mkpath(QStringLiteral("clear/in"));
            QImage clear(20, 10, QImage::Format_ARGB32);
            clear.fill(Qt::transparent);
            for (int x = 0; x < 10; ++x)
                for (int y = 0; y < 10; ++y) clear.setPixelColor(x, y, Qt::blue);
            QVERIFY(clear.save(dir.filePath(QStringLiteral("clear/in/c.png"))));
            ImageProcessorSettings t;
            t.useOpen = false;
            t.inputDir = dir.filePath(QStringLiteral("clear/in"));
            t.sameLocation = false;
            t.outputDir = dir.filePath(QStringLiteral("clear"));
            t.jpeg = false;
            t.tiff = true;
            QStringList out, why;
            processImages(t, w.processorSources(t), out, why);
            QVERIFY2(why.isEmpty(), qPrintable(why.join(QLatin1Char('\n'))));
            QFile f(dir.filePath(QStringLiteral("clear/TIFF/c.tif")));
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QByteArray bytes = f.readAll();
            img::FlatImage tif;
            std::string error;
            QVERIFY(img::decodeTiff(std::vector<uint8_t>(bytes.begin(), bytes.end()), tif, error));
            QVERIFY(!tif.alpha);
            const size_t n = tif.px.size() / size_t(tif.width * tif.height);
            const auto at = [&](int x, int y) { return QColor(tif.px[(size_t(y) * tif.width + x) * n], tif.px[(size_t(y) * tif.width + x) * n + 1], tif.px[(size_t(y) * tif.width + x) * n + 2]); };
            QCOMPARE(at(15, 5), QColor(Qt::white));
            QCOMPARE(at(5, 5), QColor(Qt::blue));
            img::Document editable;
            QString problem;
            QVERIFY2(imageio::read(f.fileName(), {}, editable, problem), qPrintable(problem));
            QCOMPARE(editable.layer(0).pixelAt(15, 5).a, uint8_t(0));
        }
        // Exécuter l'action : chaque image passe par l'action (Négatif) avant d'être enregistrée
        {
            ActionsPanel* panel = w.findChild<ActionsPanel*>();
            QVERIFY(panel);
            panel->setSets(ActionsPanel::defaultSets());
            img::Action invert;
            invert.name = "Négatif";
            invert.steps.push_back({"image.adjustments.invert", "Négatif", true, false, false, {}, {}});
            panel->sets()[0].actions = {invert};
            ImageProcessorSettings acted = st;
            acted.subfolders = false;
            acted.jpegResize = false;
            acted.runAction = true;
            acted.outputDir = dir.filePath(QStringLiteral("acted"));
            QDir(dir.path()).mkpath(QStringLiteral("acted"));
            written.clear();
            errors.clear();
            processImages(acted, w.processorSources(acted), written, errors, w.processorAction(acted));
            QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char('\n'))));
            QCOMPARE(written.size(), 1);
            const QImage inverted(dir.filePath(QStringLiteral("acted/JPEG/a.jpg")));
            QVERIFY(qRed(inverted.pixel(100, 75)) < 15 && qGreen(inverted.pixel(100, 75)) > 240);
            QCOMPARE(w.findChildren<CanvasWidget*>().size(), qsizetype(0)); // la fenêtre de l'action est refermée
            // Une action qui échoue : l'image est signalée, pas enregistrée
            panel->sets()[0].actions[0].steps.insert(panel->sets()[0].actions[0].steps.begin(),
                                                     img::ActionStep{"commande.inconnue", "Inconnue", true, false, false, {}, {}});
            written.clear();
            processImages(acted, w.processorSources(acted), written, errors, w.processorAction(acted));
            QCOMPARE(written.size(), 0);
            QCOMPARE(errors.size(), 1);
            panel->setSets(ActionsPanel::defaultSets());
        }
        // Images ouvertes au même emplacement ; un document jamais enregistré est signalé
        w.newDocument(30, 20, true);
        ImageProcessorSettings open;
        written.clear();
        errors.clear();
        processImages(open, w.processorSources(open), written, errors);
        QCOMPARE(written.size(), 0);
        QCOMPARE(errors.size(), 1);
        // La boîte : sans type de fichier, Exécuter refuse ; Annuler ferme
        bool done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<ImageProcessorDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Processeur d'images"));
            QVERIFY(dlg->findChild<QRadioButton*>(QStringLiteral("ipUseOpen"))->isEnabled());
            QVERIFY(!dlg->findChild<QSpinBox*>(QStringLiteral("ipJpegWidth"))->isEnabled() ||
                    dlg->findChild<QCheckBox*>(QStringLiteral("ipJpegResize"))->isChecked());
            dlg->findChild<QCheckBox*>(QStringLiteral("ipJpeg"))->setChecked(false);
            QVERIFY(!dlg->findChild<QSpinBox*>(QStringLiteral("ipQuality"))->isEnabled());
            done = true;
        });
        w.command(QStringLiteral("file.scripts.imageProcessor"))->trigger();
        QVERIFY(done);
    }

    // Chaque document garde son filtre de calques ; un nouveau document commence sans filtre (PhotoCraft #11554)
    void layerFilterPerDocument()
    {
        MainWindow w;
        w.newDocument(10, 10, true);
        auto* panel = w.findChild<LayersPanel*>();
        panel->setFilter(LayersPanel::Filter::Color);
        CanvasWidget* second = w.newDocument(10, 10, true);
        QCOMPARE(panel->filter(), LayersPanel::Filter::Kind);
        panel->kindButton(2)->setChecked(true);
        auto* tabs = w.findChild<QTabWidget*>();
        QVERIFY(tabs && tabs->count() == 2);
        tabs->setCurrentIndex(0);
        QCOMPARE(panel->filter(), LayersPanel::Filter::Color);
        QVERIFY(!panel->kindButton(2)->isChecked());
        tabs->setCurrentWidget(second);
        tabs->setCurrentIndex(1);
        QVERIFY(panel->filter() == LayersPanel::Filter::Kind && panel->kindButton(2)->isChecked());
    }

    // Fichier ouvert : ses listes d'effets sont fermées ; Charger les fichiers dans une pile : Ajouter les fichiers
    // ouverts ne prend que les documents enregistrés et inchangés, Trier par nom (PhotoCraft #16942, #14001, #14002)
    void collapsedEffectsAndStackList()
    {
        QTemporaryDir dir;
        MainWindow w;
        QStringList paths;
        for (const char* name : {"b.imagine", "a.imagine"}) {
            CanvasWidget* c = w.newDocument(10, 10, true);
            c->session()->addLayer();
            c->session()->editLayers([](img::Document& d) {
                d.layer(d.active()).style = std::make_shared<const img::LayerStyle>(img::LayerStyle{true, {img::defaultEffect(img::FxKind::Stroke)}});
                return true;
            }, QStringLiteral("Style"));
            paths << dir.filePath(QLatin1String(name));
            QVERIFY(w.writeFile(c, paths.back()));
            c->session()->markSaved(paths.back());
        }
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QCoreApplication::processEvents();
        const int open = list->count();
        w.currentSession()->markSaved(QString()); // sinon son onglet reviendrait
        QVERIFY(w.openFile(paths.back()));
        QCoreApplication::processEvents();
        QCOMPARE(list->count(), open - 2); // sans « Effets » ni « Contour »
        w.newDocument(10, 10, true); // jamais enregistré
        bool alert = false;
        QStringList before, after;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            auto* files = dlg->findChild<QListWidget*>();
            QPushButton* ok = dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            auto* sort = dlg->findChild<QPushButton*>(QStringLiteral("stackSort"));
            QVERIFY(!ok->isEnabled() && !sort->isEnabled());
            QTimer::singleShot(0, dlg, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                alert = box && box->text().contains(QStringLiteral("enregistrés"));
                if (box) box->accept();
            });
            dlg->findChild<QPushButton*>(QStringLiteral("stackAddOpen"))->click();
            for (int i = 0; i < files->count(); ++i) before << files->item(i)->text();
            QVERIFY(ok->isEnabled() && sort->isEnabled());
            sort->click();
            for (int i = 0; i < files->count(); ++i) after << files->item(i)->text();
            dlg->reject();
        });
        w.command(QStringLiteral("file.scripts.loadFilesIntoStack"))->trigger();
        QVERIFY(alert);
        QCOMPARE(before, (QStringList{QStringLiteral("b.imagine"), QStringLiteral("a.imagine")}));
        QCOMPARE(after, (QStringList{QStringLiteral("a.imagine"), QStringLiteral("b.imagine")}));
    }

    // Alignement et Fusion automatiques des calques, Photomerge, case d'alignement des piles
    void alignBlendPhotomerge()
    {
        // Une scène de taches, et ses photos décalées
        QImage scene(640, 300, QImage::Format_RGB32);
        {
            uint32_t seed = 12345;
            const auto next = [&seed](int n) { return int((seed = seed * 1664525u + 1013904223u) >> 8) % n; };
            QPainter p(&scene);
            p.fillRect(scene.rect(), QColor(90, 100, 110));
            p.setPen(Qt::NoPen);
            for (int i = 0; i < 900; ++i) {
                p.setBrush(QColor(next(256), next(256), next(256)));
                const QRect r(next(640), next(300), 4 + next(14), 4 + next(11));
                if (i % 2) p.drawRect(r);
                else p.drawEllipse(r);
            }
        }
        QTemporaryDir dir;
        QStringList paths;
        for (const QPoint o : {QPoint(20, 30), QPoint(190, 40), QPoint(360, 25)}) {
            paths << dir.filePath(QStringLiteral("%1.png").arg(char('a' + paths.size())));
            QVERIFY(scene.copy(QRect(o, QSize(260, 220))).save(paths.last()));
        }
        const QString captures = qEnvironmentVariable("IMAGINE_CAPTURES");
        const auto answer = [&captures](const char* name, std::function<void(QDialog*)> fill) {
            QTimer::singleShot(0, [=] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                fill(dlg);
                if (!captures.isEmpty()) dlg->grab().save(captures + QLatin1Char('/') + QLatin1String(name) + QStringLiteral(".png"));
                dlg->accept();
            });
        };
        for (const char* group : {"autoAlign", "autoBlend", "photomerge"}) QSettings().remove(QLatin1String(group));
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto enabled = [&w](const char* id) { return w.command(QLatin1String(id))->isEnabled(); };
        QVERIFY(enabled("file.automate.photomerge") && !enabled("edit.autoAlignLayers") && !enabled("edit.autoBlendLayers"));
        // Pile alignée : le premier fichier (en haut) est la référence dès trois images
        CanvasWidget* c = w.loadFilesIntoStack(paths, false, {}, true);
        QVERIFY(c);
        QVERIFY(std::abs(c->session()->doc().width() - 600) <= 4);
        QCOMPARE(img::contentBounds(c->session()->doc().layer(2)).x, 0);
        // Sans la case, les calques restent superposés ; la commande les aligne
        c = w.loadFilesIntoStack(paths);
        Session* s = c->session();
        QCOMPARE(s->doc().width(), 260);
        auto* button = w.findChild<QToolButton*>(QStringLiteral("moveAutoAlign"));
        QVERIFY(button && !button->isEnabled() && !enabled("edit.autoAlignLayers"));
        s->editLayers([](img::Document& d) { for (int i = 0; i < 3; ++i) d.setLayerSelected(i, true); return true; }, QStringLiteral("Test"));
        w.command(QStringLiteral("edit.autoAlignLayers")); // l'état des commandes suit la sélection
        QTRY_VERIFY(enabled("edit.autoAlignLayers") && enabled("edit.autoBlendLayers") && button->isEnabled());
        answer("autoAlign", [](QDialog* d) {
            auto* vignette = d->findChild<QCheckBox*>(QStringLiteral("autoAlignVignette"));
            QVERIFY(d->findChild<QRadioButton*>(QStringLiteral("autoAlign_auto"))->isChecked() && vignette->isEnabled());
            vignette->setChecked(true);
            QVERIFY(d->findChild<QLabel*>(QStringLiteral("autoAlignNotes"))->text().count(QStringLiteral("Attention")) == 2);
            d->findChild<QRadioButton*>(QStringLiteral("autoAlign_reposition"))->setChecked(true);
            QVERIFY(!vignette->isEnabled() && !vignette->isChecked());
        });
        button->click();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Alignement automatique des calques"));
        QVERIFY(std::abs(s->doc().width() - 600) <= 2);
        QCOMPARE(QSettings().value(QStringLiteral("autoAlign/projection")).toString(), QStringLiteral("reposition"));
        // Fusion avec remplissage : chaque étape est un état, la copie fusionnée est seule sélectionnée et sans trou
        const int states = s->history().count();
        answer("autoBlend", [](QDialog* d) {
            QVERIFY(d->findChild<QRadioButton*>(QStringLiteral("autoBlendPanorama"))->isChecked());
            QVERIFY(d->findChild<QCheckBox*>(QStringLiteral("autoBlendSeamless"))->isChecked());
            d->findChild<QCheckBox*>(QStringLiteral("autoBlendFill"))->setChecked(true);
        });
        w.command(QStringLiteral("edit.autoBlendLayers"))->trigger();
        QStringList labels;
        for (int i = states; i < s->history().count(); ++i) labels << QString::fromStdString(s->history().label(i));
        QCOMPARE(labels, (QStringList{QStringLiteral("Fusion automatique des calques"), QStringLiteral("Estampiller les calques"), QStringLiteral("Rogner"),
                                      QStringLiteral("Récupérer la sélection"), QStringLiteral("Remplir")}));
        const img::Document& d = s->doc();
        QCOMPARE(d.selectedLayers().size(), size_t(1));
        QCOMPARE(QString::fromStdString(d.activeLayer()->name), QStringLiteral("a.png (fusionné)"));
        for (const QPoint p : {QPoint(0, 0), QPoint(d.width() - 1, 0), QPoint(0, d.height() - 1), QPoint(d.width() - 1, d.height() - 1)})
            QCOMPARE(int(d.activeLayer()->pixelAt(p.x(), p.y()).a), 255);
        // Des calques tous masqués : refusé avant la fusion
        {
            MainWindow other;
            Session* h = other.loadFilesIntoStack(paths)->session();
            h->editLayers([](img::Document& x) { for (int i = 0; i < 3; ++i) x.setLayerSelected(i, true), x.layer(i).visible = false; return true; }, QStringLiteral("Test"));
            QString error;
            const int count = h->history().count();
            QVERIFY(!h->autoBlend({}, true, error) && !error.isEmpty());
            QCOMPARE(h->history().count(), count);
        }
        // Photomerge : la boîte, le document, l'instantané d'avant la fusion
        QSettings().setValue(QStringLiteral("photomerge/folder"), dir.path());
        answer("photomerge", [](QDialog* dlg) {
            auto* layout = dlg->findChild<QComboBox*>(QStringLiteral("photomergeLayout"));
            QCOMPARE(layout->count(), 6);
            QCOMPARE(layout->itemText(4), QStringLiteral("Collage"));
            layout->setCurrentIndex(5);
            QVERIFY(dlg->findChild<QCheckBox*>(QStringLiteral("photomergeBlend"))->isChecked());
        });
        w.command(QStringLiteral("file.automate.photomerge"))->trigger();
        s = w.currentSession();
        QVERIFY(s->title().startsWith(QStringLiteral("Panorama_sans_titre-1")));
        QCOMPARE(s->doc().layerCount(), 3);
        QCOMPARE(s->doc().selectedLayers().size(), size_t(3));
        QCOMPARE(s->doc().layer(2).name, std::string("a.png"));
        QVERIFY(s->doc().layer(2).mask);
        const img::Layer* first = s->history().sourceLayer(s->doc().layer(2).uid);
        QVERIFY(first && !first->mask);
        // Sans alignement, la fusion garde un instantané sans masque et ne prétend pas avoir rempli.
        PhotomergeChoice choice;
        QTemporaryDir flat;
        QImage solid(64, 48, QImage::Format_RGB32);
        for (const auto& name : {QStringLiteral("a.png"), QStringLiteral("b.png")}) {
            solid.fill(name.startsWith(QLatin1Char('a')) ? Qt::red : Qt::blue);
            QVERIFY(solid.save(flat.filePath(name)));
        }
        choice.folder = flat.path();
        choice.options.fill = true;
        QString failed, warning;
        auto* fallback = w.photomerge(choice, failed, &warning);
        QVERIFY(fallback && !warning.isEmpty());
        Session* merged = fallback->session();
        QCOMPARE(merged->title(), QStringLiteral("Panorama_sans_titre-2")); // le premier numéro libre (PhotoCraft #14093)
        const auto& top = merged->doc().layer(1);
        QVERIFY(top.mask && top.mask->value(0, 0) == 0);
        QCOMPARE(merged->doc().selectedLayers().size(), size_t(2));
        QCOMPARE(merged->history().label(merged->history().index()), QStringLiteral("Fusion automatique des calques"));
        const auto* original = merged->history().sourceLayer(top.uid);
        QVERIFY(original && !original->mask);
        // Un seul fichier : une raison, pas de document
        choice.folder = dir.filePath(QStringLiteral("rien"));
        QString error;
        QVERIFY(!w.photomerge(choice, error) && !error.isEmpty());
    }

    void loadDicomFiles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto put = [&](const QString& name, const std::vector<uint8_t>& data) {
            QFile f(dir.filePath(name));
            return f.open(QIODevice::WriteOnly) && f.write(reinterpret_cast<const char*>(data.data()), qint64(data.size())) == qint64(data.size());
        };
        const std::string evr = "1.2.840.10008.1.2.1";
        const auto mono = [&](int value) {
            return dicomFixture(evr, true, 0, 1, 2, 1, 8, "MONOCHROME2", {uint8_t(value), 255});
        };
        img::Document doc(17, 13);
        QString error;
        QVERIFY(put("README", {1, 2, 3}));
        QVERIFY(put("ignore.txt", mono(55)));
        QVERIFY(put("DICOMDIR", mono(77)));
        QVERIFY(!dicom::readFolder(dir.path(), doc, error) && !error.isEmpty());
        QCOMPARE(doc.width(), 17);
        QVERIFY(put("slice10.DCM", mono(160)));
        QVERIFY(put("slice2.dic", dicomFixture(evr, true, 0, 1, 2, 1, 8, "MONOCHROME2", {20, 40, 60, 80}, "2")));
        QVERIFY(put("slice11", mono(200)));
        QVERIFY(imageio::readableSuffixes().contains("dic"));
        QVERIFY2(imageio::read(dir.filePath("slice2.dic"), {}, doc, error), qPrintable(error));
        QCOMPARE(doc.layerCount(), 2);
        QCOMPARE(doc.layer(1).pixelAt(0, 0).r, 20);
        QCOMPARE(doc.layer(0).pixelAt(0, 0).r, 60);
        QVERIFY2(dicom::readFolder(dir.path(), doc, error), qPrintable(error));
        QCOMPARE(doc.layerCount(), 4);
        QCOMPARE(doc.color.format.mode, img::ColorMode::Grayscale);
        QCOMPARE(doc.layer(3).pixelAt(0, 0).r, 20);
        QCOMPARE(doc.layer(2).pixelAt(0, 0).r, 60);
        QCOMPARE(doc.layer(1).pixelAt(0, 0).r, 160);
        QCOMPARE(doc.layer(0).pixelAt(0, 0).r, 200);
        for (int i = 0; i < doc.layerCount(); ++i) {
            QVERIFY(!doc.layer(i).background);
            QCOMPARE(QString::fromStdString(doc.layer(i).name), QStringLiteral("Image %1").arg(4 - i));
        }
        // Un lot interrompu ou invalide ne doit pas laisser une pile partielle.
        QVERIFY(!dicom::readFolder(dir.path(), doc, error, [](double f) { return f < 0.6; }));
        QVERIFY(error.isEmpty() && doc.layerCount() == 4);
        QVERIFY(put("slice12.dc3", {0, 1}));
        QVERIFY(!dicom::readFolder(dir.path(), doc, error) && error.contains("slice12.dc3"));
        QCOMPARE(doc.layerCount(), 4);
        QVERIFY(put("slice12.dc3", dicomFixture(evr, true, 0, 2, 1, 1, 16, "MONOCHROME2", {0x39, 0x30, 0xff, 0xff})));
        QVERIFY2(dicom::readFolder(dir.path(), doc, error), qPrintable(error));
        QCOMPARE(doc.layerCount(), 5);
        QCOMPARE(doc.width(), 2);
        QCOMPARE(doc.height(), 2);
        QCOMPARE(doc.color.format.sample, img::SampleType::U16);
        QCOMPARE(doc.layer(0).pixelAt(1, 0).a, 0);
        QVERIFY(put("slice13.dicom", dicomFixture(evr, true, 0, 1, 1, 3, 8, "RGB", {251, 15, 5})));

        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto reset = qScopeGuard([previous] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* action = w.command("file.scripts.loadMultipleDicomFiles");
        QVERIFY(action && action->isEnabled());
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QTimer::singleShot(3000, dialog, &QDialog::reject);
            auto* edit = dialog->findChild<QLineEdit*>("fileNameEdit");
            QVERIFY(edit);
            edit->setText(dir.path());
            QMetaObject::invokeMethod(dialog, "accept");
        });
        action->trigger();
        QVERIFY(w.currentCanvas());
        const auto* session = w.currentCanvas()->session();
        QVERIFY(session->path().isEmpty());
        const auto& stack = session->doc();
        QCOMPARE(stack.layerCount(), 6);
        QCOMPARE(stack.color.format.sample, img::SampleType::U16);
        QCOMPARE(stack.color.format.mode, img::ColorMode::Rgb);
        QVERIFY(stack.layer(0).pixelAt(0, 0).r >= 249 && stack.layer(0).pixelAt(0, 0).b <= 7);
    }

    void loadFilesIntoStack()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTemporaryDir dir;
        QImage red(40, 30, QImage::Format_RGBA8888);
        red.fill(Qt::red);
        QImage blue(60, 20, QImage::Format_RGBA8888);
        blue.fill(Qt::blue);
        QVERIFY(red.save(dir.filePath(QStringLiteral("rouge.png"))));
        QVERIFY(blue.save(dir.filePath(QStringLiteral("bleu.png"))));
        // Le premier fichier en haut, les calques nommés d'après les fichiers, la zone de travail la plus grande
        CanvasWidget* c = w.loadFilesIntoStack({dir.filePath(QStringLiteral("rouge.png")), dir.filePath(QStringLiteral("bleu.png"))});
        QVERIFY(c);
        const img::Document& d = c->session()->doc();
        QCOMPARE(d.width(), 60);
        QCOMPARE(d.height(), 30);
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(d.layer(1).name, std::string("rouge.png"));
        QCOMPARE(d.layer(0).name, std::string("bleu.png"));
        QCOMPARE(int(d.layer(1).pixelAt(5, 5).r), 255);
        QCOMPARE(int(d.layer(1).pixelAt(50, 5).a), 0); // le calque rouge ne couvre pas toute la largeur
        QCOMPARE(int(d.layer(0).pixelAt(50, 5).b), 255);
        QVERIFY(c->session()->path().isEmpty()); // un nouveau document sans titre
        QVERIFY(w.command(QStringLiteral("file.scripts.loadFilesIntoStack"))->isEnabled());
        // Créer un objet dynamique après le chargement des calques : un seul calque, l'objet avec les deux fichiers
        c = w.loadFilesIntoStack({dir.filePath(QStringLiteral("rouge.png")), dir.filePath(QStringLiteral("bleu.png"))}, true);
        QVERIFY(c);
        const img::Document& e = c->session()->doc();
        QCOMPARE(e.layerCount(), 1);
        QVERIFY(e.layer(0).smart && !e.layer(0).smart->stackMode && e.layer(0).smart->contents->layerCount() == 2);
        QCOMPARE(e.layer(0).name, std::string("rouge.png"));
        QCOMPARE(int(e.layer(0).pixelAt(5, 5).r), 255);
        QCOMPARE(int(e.layer(0).pixelAt(50, 5).b), 255);
    }

    void package()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTemporaryDir dir;
        CanvasWidget* canvas = w.newDocument(40, 30, true);
        QVERIFY(w.writeFile(canvas, dir.filePath(QStringLiteral("affiche.imagine"))));
        QVERIFY(w.command(QStringLiteral("file.package"))->isEnabled());
        // Un dossier « affiche » avec le document et Links ; un second assemblage demande, puis remplace tout le dossier
        QVERIFY(w.packageTo(canvas, dir.path()));
        QVERIFY(QFileInfo(dir.filePath(QStringLiteral("Dossier affiche/affiche.imagine"))).isFile());
        QVERIFY(QFileInfo(dir.filePath(QStringLiteral("Dossier affiche/Links"))).isDir());
        QVERIFY(QFile::copy(dir.filePath(QStringLiteral("Dossier affiche/affiche.imagine")), dir.filePath(QStringLiteral("Dossier affiche/ancien.imagine"))));
        QTimer::singleShot(0, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->button(QMessageBox::Cancel)->click();
        });
        QVERIFY(!w.packageTo(canvas, dir.path()));
        QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("Dossier affiche/ancien.imagine"))));
        QVERIFY(w.packageTo(canvas, dir.path(), true));
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("Dossier affiche/ancien.imagine"))));
        QCOMPARE(QDir(dir.path()).entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot), QStringList{QStringLiteral("Dossier affiche")});
        // Un dossier du même nom sans ce document n'est pas remplacé (PhotoCraft)
        QVERIFY(QFile::rename(dir.filePath(QStringLiteral("Dossier affiche/affiche.imagine")), dir.filePath(QStringLiteral("Dossier affiche/autre.imagine"))));
        QTimer::singleShot(0, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        QVERIFY(!w.packageTo(canvas, dir.path(), true));
        QVERIFY(QFile::rename(dir.filePath(QStringLiteral("Dossier affiche/autre.imagine")), dir.filePath(QStringLiteral("Dossier affiche/affiche.imagine"))));
        // Le document assemblé se rouvre
        QVERIFY(w.openFile(dir.filePath(QStringLiteral("Dossier affiche/affiche.imagine"))));
        QCOMPARE(w.currentCanvas()->session()->doc().width(), 40);
        // Un objet lié : son fichier est copié dans Links, le document assemblé est lié à la copie
        QImage im(8, 8, QImage::Format_RGB32);
        im.fill(Qt::red);
        QVERIFY(im.save(dir.filePath(QStringLiteral("logo.png"))));
        w.command(QStringLiteral("file.close"))->trigger();
        QCOMPARE(w.currentCanvas(), canvas);
        w.placeFile(true, dir.filePath(QStringLiteral("logo.png")));
        canvas->commitTransform();
        QVERIFY(w.packageTo(canvas, dir.path(), true));
        const QString copy = QFileInfo(dir.filePath(QStringLiteral("Dossier affiche/Links/logo.png"))).absoluteFilePath();
        QVERIFY(QFileInfo(copy).isFile());
        QVERIFY(w.openFile(dir.filePath(QStringLiteral("Dossier affiche/affiche.imagine"))));
        const img::Layer* placed = w.currentCanvas()->session()->doc().activeLayer();
        QVERIFY(placed->smart && placed->smart->linkedPath == copy.toStdString() && linkState(*placed->smart) == LinkState::UpToDate);
        // Un lien rangé dans un objet incorporé, même imbriqué, est assemblé aussi ; le document ouvert garde le sien
        w.command(QStringLiteral("file.close"))->trigger();
        for (int k = 0; k < 2; ++k)
            canvas->session()->editLayers([](img::Document& x) { return img::convertToSmartObject(x); }, QStringLiteral("Convertir"));
        const auto innermost = [](const img::Layer& l) {
            const img::Layer* at = &l;
            while (at->smart && at->smart->linkedPath.empty() && at->smart->contents) at = at->smart->contents->activeLayer();
            return at->smart ? QString::fromStdString(at->smart->linkedPath) : QString();
        };
        const QString original = innermost(*canvas->session()->doc().activeLayer());
        QCOMPARE(QFileInfo(original), QFileInfo(dir.filePath(QStringLiteral("logo.png"))));
        QVERIFY(w.packageTo(canvas, dir.path(), true));
        QVERIFY(QFileInfo(copy).isFile());
        QCOMPARE(innermost(*canvas->session()->doc().activeLayer()), original);
        QVERIFY(w.openFile(dir.filePath(QStringLiteral("Dossier affiche/affiche.imagine"))));
        QCOMPARE(innermost(*w.currentCanvas()->session()->doc().activeLayer()), copy);
    }

    void searchCommands()
    {
        QCOMPARE(searchKey(QStringLiteral("Taille de l'Image…")), QStringLiteral("taille de l'image"));
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(100, 80, true);
        // Les commandes de menu et les outils ; accents et casse ignorés ; les entrées grisées après les autres
        const std::vector<SearchEntry> entries = w.searchEntries();
        const auto first = [&](const QString& q) {
            const std::vector<int> m = searchMatches(entries, q);
            return m.empty() ? QString() : entries[size_t(m[0])].title;
        };
        QCOMPARE(first(QStringLiteral("taille image")), QStringLiteral("Taille de l'image…"));
        {
            bool tool = false, menu = false;
            for (int i : searchMatches(entries, QStringLiteral("DEGRADE"))) {
                tool = tool || (entries[size_t(i)].title == QStringLiteral("Outil Dégradé") && entries[size_t(i)].where == QStringLiteral("Outils"));
                menu = menu || entries[size_t(i)].where.startsWith(QStringLiteral("Calque"));
            }
            QVERIFY(tool && menu);
        }
        const std::vector<int> brush = searchMatches(entries, QStringLiteral("pinceau"));
        QVERIFY(!brush.empty());
        for (size_t k = 1; k < brush.size(); ++k) QVERIFY(entries[size_t(brush[k - 1])].enabled || !entries[size_t(brush[k])].enabled);
        QVERIFY(searchMatches(entries, QStringLiteral("zzzz introuvable")).empty());
    }

    // Rechercher : un volet ancré à droite, qui laisse le clavier à l'application (PhotoCraft #26535) ; Échap (#26539) ; Entrée, tous les
    // résultats et la Sélection rapide (#26540, #26534) ; où se trouve un résultat (#26896)
    void searchPanel()
    {
        const auto forget = [] {
            for (const char* key : {"prefs/searchQuickSelect", "prefs/searchLocationMarks"}) QSettings().remove(QLatin1String(key));
        };
        forget();
        const auto after = qScopeGuard(forget);
        // Quatre commandes au plus, puis les paramètres prédéfinis (PhotoCraft #26536)
        std::vector<SearchEntry> named(8);
        for (int k = 0; k < 8; ++k) named[size_t(k)].title = QStringLiteral("Flou %1").arg(k), named[size_t(k)].preset = k > 5;
        QCOMPARE(suggestions(named, QStringLiteral("flou")), (std::vector<int>{0, 1, 2, 3, 6, 7}));

        MainWindow w;
        w.resize(1500, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.activateWindow();
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        canvas->setFocus();
        QAction* command = w.command(QStringLiteral("edit.search"));
        const int free = canvas->width();
        command->trigger();
        auto* panel = w.findChild<SearchPanel*>();
        QVERIFY(panel && panel->isVisible() && panel->mapTo(&w, QPoint(panel->width(), 0)).x() >= w.width() - 2);
        QTRY_VERIFY(canvas->width() < free);
        QVERIFY(!panel->isAncestorOf(QApplication::focusWidget()));
        auto* field = panel->findChild<QLineEdit*>(QStringLiteral("searchField"));
        auto* list = panel->findChild<QListWidget*>(QStringLiteral("searchResults"));
        QVERIFY(list->isHidden()); // rien de tapé, rien à montrer
        QTest::mouseClick(field, Qt::LeftButton);
        QTRY_COMPARE(QApplication::focusWidget(), field);
        w.setTool(Tool::Move);
        QTest::keyClicks(field, QStringLiteral("outil pinceau"));
        QVERIFY(list->isVisible() && !panel->showsAll() && panel->resultCount() > 0);
        QVERIFY(list->item(0)->text().endsWith(QStringLiteral("voir tous les résultats")) && list->currentRow() == 0);

        // Le pointeur sur l'outil : sa case dans la barre d'outils ; une touche l'enlève
        emit list->itemEntered(list->item(1));
        auto* place = w.findChild<QLabel*>(QStringLiteral("searchPlace"));
        QVERIFY(place && place->isVisible() && place->text().startsWith(QStringLiteral("Outil Pinceau")));

        // Entrée : tous les résultats, sans rien lancer ; Retour, puis Échap deux fois
        QTest::keyClick(field, Qt::Key_Return);
        QVERIFY(!place->isVisible());
        QVERIFY(panel->isVisible() && panel->showsAll() && w.tools().tool == Tool::Move);
        QCOMPARE(panel->findChild<QLabel*>(QStringLiteral("searchHeading"))->text(), QStringLiteral("Résultats pour « outil pinceau »"));
        QTest::mouseClick(panel->findChild<QToolButton*>(QStringLiteral("searchBack")), Qt::LeftButton);
        QVERIFY(!panel->showsAll());
        for (const char* left : {"outil pinceau", "", ""}) {
            QTest::keyClick(field, Qt::Key_Escape);
            QVERIFY(list->isHidden() && field->text() == QLatin1String(left) && panel->isVisible());
        }

        // Sélection rapide : Entrée prend le premier, et ferme le volet ; la requête reste, sauf si le document change entre-temps
        QTest::mouseClick(panel->findChild<QToolButton*>(QStringLiteral("searchSettings")), Qt::LeftButton);
        auto* quick = panel->findChild<QCheckBox*>(QStringLiteral("searchQuickSelect"));
        QVERIFY(quick->isVisible() && !quick->isChecked() && panel->findChild<QCheckBox*>(QStringLiteral("searchLocationMarks"))->isChecked());
        quick->click();
        QTest::mouseClick(panel->findChild<QPushButton*>(QStringLiteral("searchPreferencesDone")), Qt::LeftButton);
        QVERIFY(SearchPanel::quickSelect() && field->isVisible());
        panel->setQuery(QStringLiteral("outil pinceau"));
        QTest::keyClick(field, Qt::Key_Return);
        QCOMPARE(w.tools().tool, Tool::Brush);
        QVERIFY(!panel->isVisible());
        command->trigger();
        QVERIFY(panel->isVisible() && field->text() == QStringLiteral("outil pinceau"));
        panel->setQuery(QStringLiteral("taille de l'image"));
        QVERIFY(panel->resultCount() > 0);
        w.newDocument(50, 50, true);
        QCOMPARE(field->text(), QStringLiteral("taille de l'image")); // ouvert, il garde sa recherche
        command->trigger();
        QVERIFY(!panel->isVisible());
        w.newDocument(40, 40, true);
        command->trigger();
        QCOMPARE(field->text(), QString());

        // L'accueil le couvre ; Rechercher y ramène l'espace de travail
        w.command(QStringLiteral("window.home"))->trigger();
        QVERIFY(!panel->isVisible());
        command->trigger();
        QVERIFY(panel->isVisible());
        QTest::mouseClick(panel->findChild<QToolButton*>(QStringLiteral("searchClose")), Qt::LeftButton);
        QVERIFY(!panel->isVisible());
    }

    void searchAccessibility()
    {
#if QT_CONFIG(accessibility)
        QSettings().remove(QStringLiteral("prefs/searchQuickSelect"));
        SearchPanel panel([] {
            std::vector<SearchEntry> entries(3);
            entries[0].title = QStringLiteral("Flou…");
            entries[0].where = QStringLiteral("Filtre");
            entries[0].shortcut = QStringLiteral("Ctrl+F");
            entries[1].title = QStringLiteral("Flou radial");
            entries[2].title = QStringLiteral("Flou de surface");
            entries[2].enabled = false;
            return entries;
        });
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        panel.activateWindow();
        auto* field = panel.findChild<QLineEdit*>(QStringLiteral("searchField"));
        auto* list = panel.findChild<QListWidget*>(QStringLiteral("searchResults"));
        field->setFocus();
        QTRY_COMPARE(QApplication::focusWidget(), field);
        auto* input = QAccessible::queryAccessibleInterface(field);
        auto* results = QAccessible::queryAccessibleInterface(list);
        QVERIFY(input && results);
        QCOMPARE(input->role(), QAccessible::EditableText);
        QCOMPARE(input->text(QAccessible::Name), QStringLiteral("Rechercher des commandes"));
        QCOMPARE(results->role(), QAccessible::List);
        QCOMPARE(results->text(QAccessible::Name), QStringLiteral("Résultats de la recherche"));
        // Qt peut utiliser le texte indicatif comme description quand il n'y a pas de résultats affichés.
        const QString hint = input->text(QAccessible::Description);
        panel.setQuery(QStringLiteral("flou"));
        QCOMPARE(results->text(QAccessible::Description), QStringLiteral("3 résultats")); // sans la ligne « voir tous »
        QCOMPARE(results->childCount(), 4);
        auto* first = results->child(1);
        QVERIFY(first);
        QCOMPARE(first->text(QAccessible::Name), QStringLiteral("Flou"));
        QCOMPARE(first->text(QAccessible::Description), QStringLiteral("Filtre, Ctrl+F"));
        QTest::keyClick(field, Qt::Key_Down);
        QCOMPARE(input->text(QAccessible::Description), QStringLiteral("3 résultats\nFlou, Filtre, Ctrl+F"));
        QTest::keyClick(field, Qt::Key_Down);
        QTest::keyClick(field, Qt::Key_Down); // le dernier résultat est grisé
        QCOMPARE(input->text(QAccessible::Description), QStringLiteral("3 résultats\nFlou radial"));
        QCOMPARE(QApplication::focusWidget(), field);
        QTest::keyClick(field, Qt::Key_Escape);
        QCOMPARE(input->text(QAccessible::Description), hint);
        QCOMPARE(results->text(QAccessible::Description), QString());
        panel.setQuery(QStringLiteral("radial"));
        QCOMPARE(results->text(QAccessible::Description), QStringLiteral("1 résultat"));
        panel.setQuery(QStringLiteral("introuvable"));
        QCOMPARE(results->text(QAccessible::Description), QStringLiteral("Aucun résultat"));
        QTest::keyClick(field, Qt::Key_Return);
        QCOMPARE(input->text(QAccessible::Description), QStringLiteral("Aucun résultat"));
#else
        QSKIP("Qt sans accessibilité");
#endif
    }

    void searchNarrowWindow()
    {
        // Même ancrage que dans l'éditeur, sans la largeur minimale de ses autres panneaux.
        QMainWindow w;
        w.setCentralWidget(new QWidget);
        auto* dock = new QDockWidget(&w);
        dock->setFeatures(QDockWidget::NoDockWidgetFeatures);
        dock->setTitleBarWidget(new QWidget);
        auto* panel = new SearchPanel([] {
            std::vector<SearchEntry> entries(1);
            entries[0].title = QStringLiteral("Outil ") + QString(100, QLatin1Char('a'));
            return entries;
        });
        dock->setWidget(panel);
        w.addDockWidget(Qt::RightDockWidgetArea, dock);
        w.resize(480, 360);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        panel->setQuery(QStringLiteral("outil"));
        auto* field = panel->findChild<QLineEdit*>(QStringLiteral("searchField"));
        auto* list = panel->findChild<QListWidget*>(QStringLiteral("searchResults"));
        for (int width : {480, 920, 420, 800}) {
            w.resize(width, 360);
            QTRY_COMPARE(w.width(), width);
            QTRY_COMPARE(panel->width(), std::min(width / 2, SearchPanel::kWidth));
            QTRY_VERIFY(w.centralWidget()->width() >= width / 2 - 12);
            for (QWidget* child : {static_cast<QWidget*>(field), static_cast<QWidget*>(list)}) {
                QVERIFY(child->isVisible());
                QVERIFY(panel->rect().contains(QRect(child->mapTo(panel, QPoint()), child->size())));
            }
        }
        dock->hide();
        w.resize(460, 360);
        dock->show();
        QTRY_COMPARE(panel->width(), 230);
    }

    void searchExtraToolPlace()
    {
        QSettings().remove(QStringLiteral("prefs/searchQuickSelect"));
        QSettings().remove(QStringLiteral("prefs/searchLocationMarks"));
        MainWindow w;
        w.resize(1500, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(100, 80, true);
        w.setTool(Tool::Move);
        auto* bar = w.toolBox();
        auto layout = ToolbarLayout::defaults();
        for (auto& group : layout.groups) std::erase(group, Tool::Brush);
        std::erase_if(layout.groups, [](const auto& group) { return group.empty(); });
        layout.extras.push_back(Tool::Brush);
        bar->setToolbarLayout(layout);
        auto* more = bar->extrasButton();
        bool front = true;
        QCOMPARE(bar->buttonOf(Tool::Brush, front), more);
        QVERIFY(!front);
        w.command(QStringLiteral("edit.search"))->trigger();
        auto* panel = w.findChild<SearchPanel*>();
        auto* list = panel->findChild<QListWidget*>(QStringLiteral("searchResults"));
        panel->setQuery(QStringLiteral("outil pinceau"));
        QTRY_VERIFY(more->isVisible() && list->isVisible());
        auto* brush = list->item(1);
        QVERIFY(brush && brush->text().startsWith(toolName(Tool::Brush)));
        emit list->itemEntered(brush);
        auto* place = w.findChild<QLabel*>(QStringLiteral("searchPlace"));
        QVERIFY(place && place->isVisible());
        QCOMPARE(place->text(), QStringLiteral("%1 (Outils supplémentaires, bouton « … »)").arg(toolName(Tool::Brush)));
        const QRect button(more->mapTo(&w, QPoint()), more->size());
        QVERIFY(place->x() > button.right() && std::abs(place->geometry().center().y() - button.center().y()) <= 1);
        QVERIFY(place->geometry().right() < panel->mapTo(&w, QPoint()).x());
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, list->visualItemRect(brush).center());
        QCOMPARE(w.tools().tool, Tool::Brush);
        QVERIFY(!place->isVisible() && !panel->isVisible());
    }

    // Rechercher : panneaux et paramètres prédéfinis, choisis d'un clic comme dans leur panneau
    void searchPresets()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto entry = [&](const std::vector<SearchEntry>& all, const QString& title, const QString& where) -> const SearchEntry* {
            for (int i : searchMatches(all, title + QLatin1Char(' ') + where))
                if (all[size_t(i)].title == title && all[size_t(i)].where.startsWith(where)) return &all[size_t(i)];
            return nullptr;
        };
        const auto name = [](const auto& preset) { return QString::fromStdString(preset.name); };

        // Un style demande un calque : grisé sans document
        const img::StylePreset style = StyleLibrary::instance().groups().front().items.back();
        const std::vector<SearchEntry> none = w.searchEntries();
        const SearchEntry* e = entry(none, name(style), QStringLiteral("Styles"));
        QVERIFY(e && !e->enabled);
        Session* s = w.newDocument(100, 80, true)->session();
        const std::vector<SearchEntry> all = w.searchEntries();

        // Un panneau déjà ouvert derrière un autre passe devant au lieu de se fermer
        const SearchEntry* swatches = entry(all, QStringLiteral("Nuancier"), QStringLiteral("Fenêtre"));
        QVERIFY(swatches);
        for (int k = 0; k < 2; ++k) {
            swatches->run();
            QVERIFY(w.findChild<SwatchesPanel*>()->isVisible());
        }
        // Le nom anglais d'une commande la trouve aussi (PhotoCraft)
        const std::vector<int> english = searchMatches(all, QStringLiteral("image size"));
        QVERIFY(!english.empty() && all[size_t(english[0])].title.startsWith(QStringLiteral("Taille de l'image")));

        const img::ShapePreset shape = ShapeLibrary::instance().groups().front().items.front();
        e = entry(all, name(shape), QStringLiteral("Formes personnalisées"));
        QVERIFY(e && !e->thumbnail().isNull());
        e->run();
        QCOMPARE(w.tools().tool, Tool::CustomShape);
        QVERIFY(w.tools().shape.custom && w.tools().shape.custom->name == shape.name);

        const img::GradientPreset gradient = GradientStore::instance().groups().back().items.front();
        e = entry(all, name(gradient), QStringLiteral("Dégradés"));
        QVERIFY(e && !e->thumbnail().isNull());
        e->run();
        QCOMPARE(w.tools().gradient.preset.name, gradient.name);

        const img::Pattern pattern = PatternLibrary::instance().groups().back().items.back();
        e = entry(all, name(pattern), QStringLiteral("Motifs"));
        QVERIFY(e && !e->thumbnail().isNull());
        e->run();
        QCOMPARE(w.tools().pattern.name, pattern.name);

        w.setTool(Tool::Move);
        const img::BrushPreset& brush = *BrushLibrary::instance().at(1);
        e = entry(all, name(brush), QStringLiteral("Formes"));
        QVERIFY(e && !e->thumbnail().isNull());
        e->run();
        QCOMPARE(w.tools().tool, Tool::Brush);
        QCOMPARE(w.tools().brushPreset(), brush.name); // la taille courante reste, comme dans le panneau

        // Une couleur du nuancier : la pastille, et la couleur de premier plan comme d'un clic dans le panneau
        {
            const auto& groups = SwatchStore::instance().groups();
            int g = 0;
            while (g < int(groups.size()) && groups[size_t(g)].entries.empty()) ++g;
            QVERIFY(g < int(groups.size()));
            const img::SwatchEntry swatch = groups[size_t(g)].entries.back();
            const QColor color = SwatchStore::display(swatch);
            w.tools().foreground = QColor(1, 2, 3);
            e = entry(all, name(swatch), QStringLiteral("Nuancier"));
            QVERIFY(e && e->enabled && !e->thumbnail().isNull());
            QCOMPARE(e->thumbnail().pixmap(16, 16).toImage().pixelColor(8, 8).rgb(), color.rgb());
            e->run();
            QCOMPARE(w.tools().foreground.rgb(), color.rgb());
        }
        // Un outil prédéfini : l'outil et ses réglages
        {
            QString presetError;
            QVERIFY(ToolPresetLibrary::instance().resetSet(ToolPresetLibrary::Mode::Replace, presetError)); // vidés par un autre essai
            const auto& presets = ToolPresetLibrary::instance().presets();
            QVERIFY(!presets.empty());
            const ToolPreset tool = presets.front();
            w.setTool(tool.tool == Tool::Move ? Tool::Hand : Tool::Move);
            const std::vector<SearchEntry> now = w.searchEntries();
            e = entry(now, tool.name, QStringLiteral("Outils prédéfinis"));
            QVERIFY(e && e->enabled && !e->thumbnail().isNull());
            e->run();
            QCOMPARE(w.tools().tool, tool.tool);
        }

        // Un style, posé d'un clic dans la liste
        s->addLayer();
        bool done = false;
        w.command(QStringLiteral("edit.search"))->trigger();
        auto* panel = w.findChild<SearchPanel*>();
        QVERIFY(panel);
        auto* list = panel->findChild<QListWidget*>(QStringLiteral("searchResults"));
        panel->setQuery(name(style) + QStringLiteral(" styles"));
        for (int r = 0; r < list->count() && !done; ++r)
            if (list->item(r)->text().startsWith(name(style) + QLatin1Char(' ')) && list->item(r)->text().contains(QStringLiteral("Styles ›"))) {
                list->scrollToItem(list->item(r));
                QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualItemRect(list->item(r)).center());
                done = !panel->isVisible();
                break;
            }
        QVERIFY(done);
        QVERIFY(!style.style.items.empty() && s->doc().activeLayer()->style && s->doc().activeLayer()->style->items.size() == style.style.items.size());
    }

    void spellAsYouType()
    {
        img::TextContent t;
        t.text = "🔤 NASA ZQXV abc123 https://teh.invalid (https://teh.invalid/a_(b)),teh www.teh.invalid "
                 "<https://zqxv.org>,brwon zqxv@example.org,teh@brwon.org teh,zqxv@test.org mailto:teh@test.org Hasu Haus";
        t.restyle(t.text.find("Hasu"), t.text.size(), [](img::CharStyle& st) { st.language = "de-DE"; });
        const auto review = spell::asYouType(t, {});
        QVERIFY(review.unchecked.isEmpty());
        QStringList found;
        const QString text = QString::fromStdString(t.text);
        for (const auto& error : review.errors) {
            found << error.word;
            QCOMPARE(text.mid(error.start, error.end - error.start), error.word);
            QVERIFY(error.suggestions.isEmpty());
        }
        QCOMPARE(found, QStringList({"teh", "brwon", "teh", "Hasu"}));
        QCOMPARE(review.errors.back().language, spell::Language::German);
        t.restyle(0, t.text.find("Hasu"), [](img::CharStyle& st) { st.language = "fr"; });
        const auto mixed = spell::asYouType(t, {QStringLiteral("hasu")});
        QCOMPARE(mixed.unchecked, QStringList{"fr"});
        QVERIFY(mixed.errors.isEmpty());
        t.runs.clear();
        t.language = "fr";
        t.text = "ZQXV https://teh.fr zxqv123";
        QVERIFY(spell::asYouType(t, {}).unchecked.isEmpty());

        const Preferences saved = Preferences::load();
        const auto words = SpellingDialog::userWords();
        const auto restore = qScopeGuard([&] {
            SpellingDialog::setUserWords(words);
            restorePreferences(saved);
        });
        SpellingDialog::setUserWords({});
        Preferences prefs;
        QVERIFY(prefs.textSpelling);
        QTimer::singleShot(0, this, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            auto* check = dlg->findChild<QCheckBox*>(QStringLiteral("prefTextSpelling"));
            QVERIFY(check && check->isVisible() && check->isChecked());
            check->click();
            dlg->accept();
        });
        QVERIFY(askPreferences(nullptr, prefs, int(preferencePageIds().indexOf(QStringLiteral("edit.preferences.type")))));
        QVERIFY(!prefs.textSpelling);
        prefs.save();
        QVERIFY(!Preferences::load().textSpelling);
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(480, 300, true);
        w.setTool(Tool::Type);
        QVERIFY(!w.tools().textPrefs.spelling);
        Session* s = c->session();
        t.text = "Teh cat ";
        t.language = "en";
        t.size = 34;
        t.m = {1, 0, 0, 1, 55, 96};
        const int index = s->newTextLayer(t);
        s->commitText(QStringLiteral("Teh cat"));
        const auto original = s->render();
        const int history = s->history().index();
        QVERIFY(c->editTextLayer(index));
        // Le soulignement est une surimpression dessinée par la vue, y compris avec le moteur OpenGL.
        const auto wave = [c] {
            QImage overlay(c->size(), QImage::Format_ARGB32_Premultiplied);
            overlay.fill(Qt::transparent);
            QPainter painter(&overlay);
            c->paintOverlay(painter, overlay.rect());
            painter.end();
            QRect red;
            for (int y = 0; y < overlay.height(); ++y) {
                const auto* line = reinterpret_cast<const QRgb*>(overlay.constScanLine(y));
                for (int x = 0; x < overlay.width(); ++x)
                    if (qRed(line[x]) > 140 && qGreen(line[x]) < 100 && qBlue(line[x]) < 100) red |= QRect(x, y, 1, 1);
            }
            return red;
        };
        c->setTextCaret(8);
        QVERIFY(wave().isEmpty());
        w.tools().textPrefs.spelling = true;
        c->refreshSpelling();
        QTRY_VERIFY(!wave().isEmpty());
        QVERIFY(wave().width() > wave().height());
        for (int caret : {0, 1, 3}) {
            c->setTextCaret(caret);
            QVERIFY(wave().isEmpty());
        }
        c->setTextSelection(1, 6);
        QVERIFY(wave().isEmpty());
        c->setTextSelection(3, 6); // la sélection touche le mot sans le couvrir
        QVERIFY(!wave().isEmpty());
        QCOMPARE(s->render(), original);
        QCOMPARE(s->history().index(), history);
        const auto menu = [&] { return w.canvasContextItems({58, 92}); };
        const auto row = [&](const QString& id) {
            for (const auto& item : menu())
                if (item.id == id) return item;
            return MainWindow::ContextItem{};
        };
        QCOMPARE(menu().front().id, QStringLiteral("spelling.replace.0"));
        QCOMPARE(menu().front().label, QStringLiteral("The"));
        QVERIFY(!row(QStringLiteral("spelling.replace.3")).run);
        menu().front().run();
        QCOMPARE(c->textSelection(), std::pair(3, 3));
        QCOMPARE(c->editedText(), QStringLiteral("The cat "));
        QVERIFY(wave().isEmpty());
        c->textUndo();
        QCOMPARE(c->textSelection(), std::pair(3, 3)); // la fin de ce qui a changé (PhotoCraft #16374)
        QCOMPARE(c->editedText(), QStringLiteral("Teh cat "));
        c->setTextSelection(3, 6);
        QVERIFY(!wave().isEmpty());
        const auto ignore = row(QStringLiteral("spelling.ignoreAll"));
        QVERIFY(ignore.run);
        ignore.run();
        QVERIFY(wave().isEmpty());
        QVERIFY(!row(QStringLiteral("spelling.ignoreAll")).run);
        QVERIFY(SpellingDialog::userWords().isEmpty());
        c->cancelText();
        QVERIFY(c->editTextLayer(index));
        c->setTextCaret(8);
        QVERIFY(wave().isEmpty()); // Tout ignorer vaut aussi pour les saisies suivantes.
        c->selectAllText();
        c->pasteText(QStringLiteral("brwon "));
        QVERIFY(!wave().isEmpty());
        const auto add = row(QStringLiteral("spelling.add"));
        QVERIFY(add.run);
        add.run();
        QCOMPARE(SpellingDialog::userWords(), QStringList{"brwon"});
        QVERIFY(wave().isEmpty());
        c->selectAllText();
        c->pasteText(QStringLiteral("zqxv"));
        QVERIFY(wave().isEmpty());
        QTest::keyClick(c, Qt::Key_Space);
        QVERIFY(!wave().isEmpty());

        QSignalSpy notices(c, &CanvasWidget::message);
        c->editText([](img::TextContent& content, size_t, size_t) { content.language = "fr"; });
        QVERIFY(wave().isEmpty());
        QCOMPARE(notices.size(), 1);
        QVERIFY(notices.first().first().toString().contains(QStringLiteral("fr")));
        QTest::keyClicks(c, QStringLiteral("encore "));
        QCOMPARE(notices.size(), 1);
        c->cancelText();
        QCOMPARE(s->history().index(), history);
        QCOMPARE(s->render(), original);
        // Une ligne qui déborde du cadre ne doit pas recevoir de soulignement visible.
        t.text = "cat\nzqxv ";
        t.box = true;
        t.boxW = 340;
        t.boxH = 44;
        s->setLayerText(index, t);
        s->commitText(QStringLiteral("Cadre"));
        QVERIFY(c->editTextLayer(index));
        c->setTextCaret(0);
        QVERIFY(wave().isEmpty());
        c->editText([](img::TextContent& content, size_t, size_t) { content.boxH = 170; });
        QVERIFY(!wave().isEmpty());
        c->editText([](img::TextContent& content, size_t, size_t) {
            content.vertical = true;
            content.box = false;
            content.m[4] = 270;
            content.m[5] = 30;
        });
        QVERIFY(wave().height() > wave().width());
        c->cancelText();
    }

    void checkSpelling()
    {
        // Le vérificateur (cas des tests de PhotoCraft, crates/text/src/spell.rs)
        const spell::Dictionary& en = spell::Dictionary::of(spell::Language::English);
        QVERIFY(en.size() > 70000);
        for (const char* w : {"the", "The", "THE", "color", "colors", "running", "don't", "don\u2019t", "Paris", "PARIS", "photographer's", "NASA", "MOTHER'S",
                              "Mother's", "MOTHER\u2019S", "2026", "B2B"})
            QVERIFY2(en.check(QString::fromUtf8(w)), w);
        for (const char* w : {"teh", "recieve", "paris", "Photograpy", "zxqv", "MOTHER'SX"}) QVERIFY2(!en.check(QString::fromUtf8(w)), w);
        QCOMPARE(en.suggest(QStringLiteral("teh"), 3).first(), QStringLiteral("the"));
        QVERIFY(en.suggest(QStringLiteral("recieve"), 5).contains(QStringLiteral("receive")));
        QCOMPARE(en.suggest(QStringLiteral("Wrold"), 1), QStringList{QStringLiteral("World")});
        QCOMPARE(en.suggest(QStringLiteral("brwon"), 1), QStringList{QStringLiteral("brown")});
        QCOMPARE(en.suggest(QStringLiteral("HELO"), 5).first(), en.suggest(QStringLiteral("HELO"), 5).first().toUpper());
        const spell::Dictionary small = spell::Dictionary::fromList(QStringLiteral("#10\nworld\nworlds\nMonday\n"));
        for (const auto& [word, want] : {std::pair{"wrold's", "world's"}, {"Wrold's", "World's"}, {"WROLD'S", "WORLD'S"}, {"WROLD's", "WORLD's"}, {"Mnday's", "Monday's"}})
            QCOMPARE(small.suggest(QLatin1String(word), 1), QStringList{QLatin1String(want)});
        QVERIFY(small.suggest(QStringLiteral("wrold's"), 0).isEmpty());
        const spell::Dictionary possessive = spell::Dictionary::fromList(QStringLiteral("world\nworld's\n"));
        QCOMPARE(possessive.suggest(QString::fromUtf8("wrold\u2019s"), 1), QStringList{QStringLiteral("world's")});
        QVERIFY(possessive.suggest(QStringLiteral("world's"), 8).isEmpty());
        const QString tokens = QString::fromUtf8("it's well-known 'quoted' café (doesn\u2019t)");
        QStringList found;
        for (const auto& [a, b] : spell::words(tokens)) found << tokens.mid(a, b - a);
        QCOMPARE(found, (QStringList{QStringLiteral("it's"), QStringLiteral("well"), QStringLiteral("known"), QStringLiteral("quoted"), QString::fromUtf8("café"),
                                     QString::fromUtf8("doesn\u2019t")}));
        // Langues : sans langue, l'anglais ; l'allemand ; les autres ne sont pas vérifiées
        QVERIFY(spell::languageOf("") == spell::Language::English && spell::languageOf("en-GB") == spell::Language::English);
        QVERIFY(spell::languageOf("de-CH-1901") == spell::Language::German && spell::languageOf("DE") == spell::Language::German);
        QVERIFY(!spell::languageOf("fr") && !spell::languageOf("en--US") && !spell::languageOf("ja"));
        const spell::Dictionary& de = spell::Dictionary::of(spell::Language::German);
        QVERIFY(de.size() > 100000 && de.check(QStringLiteral("Haus")) && !de.check(QStringLiteral("Hasu")));

        // La boîte : trois calques de texte, celui du milieu masqué, celui du haut en français (pas vérifié)
        const QStringList savedWords = SpellingDialog::userWords();
        const auto restore = qScopeGuard([&] { SpellingDialog::setUserWords(savedWords); });
        SpellingDialog::setUserWords({});
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        Session* s = canvas->session();
        QVERIFY(w.command(QStringLiteral("edit.checkSpelling"))->isEnabled());
        img::TextContent t;
        t.language = "en-US";
        t.text = "Teh cat and the brwon dog brwon Imagin";
        const int bottom = s->newTextLayer(t);
        t.text = "A wrold";
        const int middle = s->newTextLayer(t);
        t.language = "fr";
        t.text = "Bonjour chatt";
        const int top = s->newTextLayer(t);
        s->doc().layer(middle).visible = false;
        s->commit(QStringLiteral("Texte"));
        s->setActiveLayer(bottom);
        const int states = s->history().count();
        // Questions des calques passés et fin de la vérification : une réponse choisie par le test
        QString answer;
        QStringList asked;
        QTimer answers;
        connect(&answers, &QTimer::timeout, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box) return;
            asked << box->objectName();
            for (QAbstractButton* b : box->buttons())
                if (box->objectName() == QLatin1String("spellingComplete") || b->text() == answer) {
                    b->click();
                    return;
                }
        });
        answers.start(10);
        {
            // Vérifier tous les calques décochée : le calque actif seul
            SpellingDialog dlg(&w, s, canvas);
            QVERIFY(dlg.start());
            QVERIFY(!dlg.allLayersBox()->isChecked());
            QCOMPARE(dlg.items().size(), 4); // Teh, brwon, brwon, Imagin
            QCOMPARE(dlg.current()->word, QStringLiteral("Teh"));
            QCOMPARE(dlg.changeToField()->text(), QStringLiteral("The"));
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
                dlg.show();
                QApplication::processEvents();
                dlg.grab().save(dir + QStringLiteral("/orthographe.png"));
                dlg.hide();
            }
            dlg.change();
            QCOMPARE(QString::fromStdString(s->doc().layer(bottom).text->text), QStringLiteral("The cat and the brwon dog brwon Imagin"));
            QCOMPARE(dlg.current()->word, QStringLiteral("brwon"));
            // Un clic sur une suggestion la met dans Remplacer par ; Tout remplacer : les deux « brwon »
            QCOMPARE(dlg.suggestionList()->item(0)->text(), QStringLiteral("brown"));
            dlg.changeAll();
            QCOMPARE(QString::fromStdString(s->doc().layer(bottom).text->text), QStringLiteral("The cat and the brown dog brown Imagin"));
            QCOMPARE(dlg.current()->word, QStringLiteral("Imagin"));
            // Ajouter : dans le dictionnaire de l'utilisateur ; puis la fin de la vérification
            dlg.addWord();
            QCOMPARE(SpellingDialog::userWords(), QStringList{QStringLiteral("Imagin")});
            QTRY_VERIFY(asked.contains(QStringLiteral("spellingComplete")));
        }
        // Toutes les corrections : un seul état d'historique
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Orthographe"));
        QCOMPARE(s->doc().activeOrNone(), bottom);
        {
            // Tous les calques : le calque masqué est passé sur demande ; le texte français n'est pas vérifié
            SpellingDialog::setUserWords({});
            asked.clear();
            answer = QStringLiteral("Passer");
            SpellingDialog dlg(&w, s, canvas);
            QVERIFY(dlg.start()); // « Imagin » encore relevé
            dlg.allLayersBox()->setChecked(true);
            QCOMPARE(dlg.current()->word, QStringLiteral("Imagin"));
            QCOMPARE(dlg.items().size(), 1);
            // Tout ignorer : le mot n'est plus relevé dans ce calque
            dlg.ignoreAll();
            QTRY_VERIFY(asked.contains(QStringLiteral("spellingSkip")) && asked.contains(QStringLiteral("spellingComplete")));
            Q_UNUSED(top);
        }
        // Pendant la saisie : le texte en cours seul, le mot y est sélectionné et corrigé dans la saisie
        asked.clear();
        QVERIFY(canvas->editTextLayer(bottom));
        QVERIFY(canvas->isEditingText());
        canvas->setTextCaret(0);
        {
            SpellingDialog::setUserWords({});
            SpellingDialog dlg(&w, s, canvas);
            QVERIFY(dlg.start());
            QVERIFY(!dlg.allLayersBox()->isEnabled() && !dlg.allLayersBox()->isChecked());
            QCOMPARE(dlg.current()->word, QStringLiteral("Imagin"));
            QCOMPARE(canvas->textSelection(), (std::pair<int, int>{32, 38}));
            dlg.changeToField()->setText(QStringLiteral("Imagine"));
            dlg.change();
            QCOMPARE(canvas->editedText(), QStringLiteral("The cat and the brown dog brown Imagine"));
            QTRY_VERIFY(asked.contains(QStringLiteral("spellingComplete")));
        }
        canvas->commitText();
        QCOMPARE(QString::fromStdString(s->doc().layer(bottom).text->text), QStringLiteral("The cat and the brown dog brown Imagine"));
        // Sans mot mal écrit : la boîte ne s'ouvre pas ; Vérifier tous les calques est retenue, le calque masqué est demandé,
        // puis « Vérification de l'orthographe terminée. »
        asked.clear();
        {
            SpellingDialog dlg(&w, s, canvas);
            QVERIFY(!dlg.start());
            QVERIFY(dlg.allLayersBox()->isChecked());
            QVERIFY(asked.contains(QStringLiteral("spellingSkip")) && asked.contains(QStringLiteral("spellingComplete")));
            QVERIFY(!dlg.isVisible());
        }
        // Par le menu
        asked.clear();
        answer = QStringLiteral("Tout passer");
        w.command(QStringLiteral("edit.checkSpelling"))->trigger();
        QVERIFY(asked.contains(QStringLiteral("spellingComplete")));
        // Annuler à la question d'un calque masqué arrête la vérification
        asked.clear();
        answer = QStringLiteral("Annuler");
        {
            SpellingDialog dlg(&w, s, canvas);
            QVERIFY(!dlg.start());
            QVERIFY(asked.contains(QStringLiteral("spellingSkip")) && !asked.contains(QStringLiteral("spellingComplete")));
        }
    }

    void findAndReplaceText()
    {
        // Règles de correspondance (PhotoCraft) : casse, mot entier, accents
        const auto m = [](const QString& t, const QString& f, bool c, bool w, bool a) { return findTextMatches(t, f, c, w, a); };
        QCOMPARE(m(QStringLiteral("Chat chat CHAT"), QStringLiteral("chat"), false, false, false).size(), 3);
        QCOMPARE(m(QStringLiteral("Chat chat CHAT"), QStringLiteral("chat"), true, false, false).size(), 1);
        QCOMPARE(m(QStringLiteral("chaton chat"), QStringLiteral("chat"), false, true, false), (QList<QPair<int, int>>{{7, 11}}));
        QCOMPARE(m(QStringLiteral("café cafe"), QStringLiteral("cafe"), false, false, false).size(), 1);
        QCOMPARE(m(QStringLiteral("café cafe"), QStringLiteral("cafe"), false, false, true).size(), 2);
        QCOMPARE(m(QStringLiteral("aaaa"), QStringLiteral("aa"), false, false, false).size(), 2);

        QSettings().remove(QStringLiteral("findReplace"));
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        Session* s = canvas->session();
        img::TextContent t;
        t.text = "Bonjour le chat";
        const int low = s->newTextLayer(t);
        t.text = "Un chat, deux chats";
        const int high = s->newTextLayer(t);
        s->commit(QStringLiteral("Texte"));
        QVERIFY(low < high);
        s->setActiveLayer(0);
        const int states = s->history().count();
        QVERIFY(w.command(QStringLiteral("edit.findAndReplaceText"))->isEnabled());
        bool done = false;
        w.command(QStringLiteral("edit.findAndReplaceText"))->trigger();
        [&] {
            auto* dlg = w.findChild<FindReplaceDialog*>();
            QVERIFY(dlg);
            QVERIFY(!dlg->isModal());
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->accept(); });
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Rechercher et remplacer du texte"));
            dlg->findChild<QLineEdit*>(QStringLiteral("findWhat"))->setText(QStringLiteral("chat"));
            dlg->findChild<QLineEdit*>(QStringLiteral("changeTo"))->setText(QStringLiteral("chien"));
            dlg->findChild<QCheckBox*>(QStringLiteral("findWhole"))->setChecked(true);
            // Vers l'avant, du bas vers le haut : d'abord le calque du bas, puis celui du haut
            QVERIFY(dlg->findNext());
            QCOMPARE(dlg->foundLayer(), low);
            QCOMPARE(s->doc().active(), low);
            QVERIFY(dlg->replaceFind()); // remplace et trouve la suivante
            QCOMPARE(dlg->foundLayer(), high);
            QCOMPARE(s->doc().layer(low).text->text, std::string("Bonjour le chien"));
            QVERIFY(dlg->replace());
            QCOMPARE(s->doc().layer(high).text->text, std::string("Un chien, deux chats"));
            QVERIFY(!dlg->findNext()); // « chats » n'est pas un mot entier « chat »
            // Tout remplacer sans « Mot entier »
            dlg->findChild<QCheckBox*>(QStringLiteral("findWhole"))->setChecked(false);
            QCOMPARE(dlg->replaceAll(), 1);
            QCOMPARE(s->doc().layer(high).text->text, std::string("Un chien, deux chiens"));
            done = true;
        }();
        QVERIFY(done);
        // Un seul état d'historique pour toute la boîte ; l'annuler rend les deux textes
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Rechercher et remplacer"));
        s->undo();
        QCOMPARE(s->doc().layer(low).text->text, std::string("Bonjour le chat"));
        QCOMPARE(s->doc().layer(high).text->text, std::string("Un chat, deux chats"));
        // Tout le texte verrouillé : commande grisée
        s->doc().layer(low).locks = img::LockAll;
        s->doc().layer(high).locks = img::LockAll;
        s->commit(QStringLiteral("Verrou"));
        QTRY_VERIFY(!w.command(QStringLiteral("edit.findAndReplaceText"))->isEnabled());
    }

    // Texte déformé en cours : le clic, le double-clic, le tirer et le clic droit visent la lettre dessinée (PhotoCraft #9701)
    void warpedTextClicks()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(1200, 900, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        canvas->zoomTo(1, QPointF(canvas->rect().center()));
        for (const double degrees : {0.0, 25.0}) {
            img::TextContent t;
            t.text = "HOUSE brwon HOUSE";
            t.size = 50;
            t.language = "en-US";
            const double c = std::cos(degrees * M_PI / 180), n = std::sin(degrees * M_PI / 180);
            t.m = {c, n, -n, c, 350, 450};
            t.warpStyle = int(img::WarpStyle::Arc);
            t.warpBend = 100;
            const int layer = s->newTextLayer(t);
            s->commit(QStringLiteral("Texte"));
            const auto info = layoutText(t);
            const auto warp = textWarp(t, *info);
            QVERIFY(warp);
            // Le milieu du côté gauche du caractère k, un quart de sa largeur en dedans, là où il est dessiné
            const auto drawn = [&](int k) {
                const QLineF l = caretLine(*info, k), r = caretLine(*info, k + 1);
                const auto [x, y] = warp->map(l.x1() + (r.x1() - l.x1()) / 4, (l.y1() + l.y2()) / 2);
                return canvas->fromDoc(QPointF(t.m[0] * x + t.m[2] * y + t.m[4], t.m[1] * x + t.m[3] * y + t.m[5])).toPoint();
            };
            const int states = s->history().count(), layers = s->doc().layerCount();
            w.setTool(Tool::Type);
            QVERIFY(canvas->editTextLayer(layer));
            for (int k = 0; k < int(t.text.size()); ++k) {
                QVERIFY(canvas->rect().contains(drawn(k)));
                QTest::mouseClick(canvas, Qt::LeftButton, {}, drawn(k));
                QVERIFY(canvas->isEditingText());
                QCOMPARE(canvas->textCaret(), k);
            }
            // Le coin de la zone dessinée, loin de la ligne droite et de l'encre : toujours le même texte
            {
                const QRectF b = info->bounds;
                double x = b.center().x(), y = b.center().y();
                for (int k = 0; k <= 20; ++k) x = std::min(x, warp->map(b.left(), b.top() + b.height() * k / 20).first), y = std::min(y, warp->map(b.left() + b.width() * k / 20, b.top()).second);
                x += 3, y += 3;
                QVERIFY(y < b.top() - 40);
                QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc(QPointF(t.m[0] * x + t.m[2] * y + t.m[4], t.m[1] * x + t.m[3] * y + t.m[5])).toPoint());
                QVERIFY(canvas->isEditingText());
                QCOMPARE(s->doc().layerCount(), layers);
                QCOMPARE(canvas->editedText(), QString::fromStdString(t.text));
            }
            // Maj + clic étend jusqu'à la lettre ; tirer sélectionne d'une lettre à l'autre
            QTest::mouseClick(canvas, Qt::LeftButton, {}, drawn(1));
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, drawn(15));
            QCOMPARE(canvas->textSelection(), std::pair(1, 15));
            QTest::qWait(QApplication::doubleClickInterval() + 20);
            QTest::mousePress(canvas, Qt::LeftButton, {}, drawn(14));
            QTest::mouseMove(canvas, drawn(8));
            QTest::mouseMove(canvas, drawn(3));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, drawn(3));
            QCOMPARE(canvas->textSelection(), std::pair(14, 3)); // l'ancre d'abord
            // Double-clic : le mot dessiné là
            QTest::mouseDClick(canvas, Qt::LeftButton, {}, drawn(14));
            QCOMPARE(canvas->textSelection(), std::pair(12, 17));
            // Clic droit : l'orthographe du mot dessiné là
            const auto wrong = canvas->spellingAt(canvas->toDoc(QPointF(drawn(8))));
            QVERIFY(wrong && wrong->word == QStringLiteral("brwon"));
            QVERIFY(!canvas->spellingAt(canvas->toDoc(QPointF(drawn(2)))));
            QCOMPARE(s->doc().layerCount(), layers);
            canvas->cancelText();
            QCOMPARE(s->history().count(), states);
            // Outil Déplacement : le double-clic ouvre le texte à la lettre visée
            w.setTool(Tool::Move);
            QTest::qWait(QApplication::doubleClickInterval() + 20);
            QTest::mouseDClick(canvas, Qt::LeftButton, {}, drawn(8));
            QVERIFY(canvas->isEditingText());
            canvas->cancelText();
            s->doc().layer(layer).visible = false;
        }
    }

    // Rechercher et remplacer : le surlignage suit un texte déformé ou tourné, et la vue va jusqu'à l'occurrence
    void findReplaceShowsMatch()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(3000, 2000, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto add = [&](double x, double y, double degrees, bool arc) {
            img::TextContent t;
            t.text = "HHHHHHHHHHHH";
            t.size = 60;
            const double c = std::cos(degrees * M_PI / 180), n = std::sin(degrees * M_PI / 180);
            t.m[0] = c, t.m[1] = n, t.m[2] = -n, t.m[3] = c, t.m[4] = x, t.m[5] = y;
            if (arc) t.warpStyle = int(img::WarpStyle::Arc), t.warpBend = 80;
            const int i = s->newTextLayer(t);
            s->commit(QStringLiteral("Texte"));
            return i;
        };
        canvas->zoomTo(1, QPointF(canvas->rect().center()));
        // Part de l'encre (pixels noirs du texte seul) qui bleuit sous le surlignage de tout le texte
        const auto covered = [&](int layer) {
            const uint64_t uid = s->doc().layer(layer).uid;
            canvas->showTextMatch(CanvasWidget::TextMatch{uid, 0, 12});
            const QImage on = canvas->grab().toImage();
            const QPoint corner = canvas->fromDoc({0, 0}).toPoint();
            canvas->showTextMatch({});
            if (canvas->fromDoc({0, 0}).toPoint() != corner) return -1.0;
            const QImage off = canvas->grab().toImage();
            int ink = 0, blue = 0;
            for (int y = 40; y < off.height() - 40; ++y)
                for (int x = 40; x < off.width() - 40; ++x)
                    if (off.pixelColor(x, y).lightness() < 20 && off.pixelColor(x, y).saturation() < 20 &&
                        !canvas->childAt(x, y)) { // hors de la barre de tâches
                        ++ink;
                        blue += on.pixelColor(x, y).blue() > off.pixelColor(x, y).blue() + 40;
                    }
            return ink > 1000 ? double(blue) / ink : -2.0;
        };
        const int bent = add(300, 400, 0, true);
        const double arc = covered(bent);
        QVERIFY2(arc > 0.97, qPrintable(QString::number(arc)));
        s->doc().layer(bent).visible = false;
        const int turned = add(300, 300, 35, false);
        const double tilted = covered(turned);
        QVERIFY2(tilted > 0.97, qPrintable(QString::number(tilted)));

        // Hors de la vue : la vue y va ; déjà entière à l'écran : elle ne bouge pas
        const auto inside = [&](QPointF doc) { return QRectF(canvas->rect()).contains(canvas->fromDoc(doc)); };
        const int far = add(2300, 1850, 0, false);
        QVERIFY(!inside({2400, 1840}));
        canvas->showTextMatch(CanvasWidget::TextMatch{s->doc().layer(far).uid, 0, 3});
        QVERIFY(inside({2300, 1850}) && inside({2400, 1820}));
        const QPointF kept = canvas->fromDoc({0, 0});
        canvas->showTextMatch(CanvasWidget::TextMatch{s->doc().layer(far).uid, 1, 4});
        QCOMPARE(canvas->fromDoc({0, 0}), kept);
        canvas->showTextMatch(CanvasWidget::TextMatch{s->doc().layer(turned).uid, 0, 3});
        QVERIFY(inside({310, 300}) && !inside({2400, 1820}));
        canvas->showTextMatch({});
    }

    // Rechercher et remplacer : occurrence surlignée, calques masqués et verrouillés, texte en cours de saisie
    void findReplaceWarnings()
    {
        QSettings().remove(QStringLiteral("findReplace"));
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const auto add = [&](const char* text, double y) {
            img::TextContent t;
            t.text = text;
            t.m[4] = 20;
            t.m[5] = y;
            const int i = s->newTextLayer(t);
            s->renameLayer(i, QString::fromLatin1(text).section(QLatin1Char(' '), 0, 0));
            return i;
        };
        const int low = add("Bas chat chat", 60), hidden = add("Cache chat", 100), locked = add("Fixe chat", 130), high = add("Haut chat", 160);
        s->doc().layer(hidden).visible = false;
        s->doc().layer(locked).locks |= img::LockAll;
        s->commit(QStringLiteral("Textes"));
        s->setActiveLayer(low);
        s->toggleLayerSelected(high);
        const int states = s->history().count(), active = s->doc().active();
        const auto text = [&](int i) { return QString::fromStdString(s->doc().layer(i).text->text); };
        QStringList asked;
        // Chaque question reçoit la réponse suivante, sans délai fixe
        QStringList answers;
        QTimer replies;
        connect(&replies, &QTimer::timeout, &w, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box || box->objectName() != QLatin1String("findReplaceSkip")) return;
            asked << box->text();
            const QString button = answers.isEmpty() ? QString() : answers.takeFirst();
            for (QAbstractButton* b : box->buttons())
                if (b->text() == button) return b->click();
            box->reject(); // une question de trop : asked le montre
        });
        replies.start(5);
        const auto fill = [](FindReplaceDialog& dlg) {
            dlg.findChild<QLineEdit*>(QStringLiteral("findWhat"))->setText(QStringLiteral("chat"));
            dlg.findChild<QLineEdit*>(QStringLiteral("changeTo"))->setText(QStringLiteral("chien"));
        };
        {
            FindReplaceDialog dlg(&w, s, canvas);
            fill(dlg);
            // La boîte part du calque actif et fait le tour une fois
            QVERIFY(dlg.findNext());
            QCOMPARE(dlg.foundLayer(), high);
            QVERIFY(canvas->textMatch() && canvas->textMatch()->layer == s->doc().layer(high).uid);
            QCOMPARE(canvas->textMatch()->start, 5);
            QVERIFY(canvas->isEditingText());
            QCOMPARE(canvas->textSelection(), std::pair(5, 9)); // choisie dans la saisie du calque (PhotoCraft #14667)
            QVERIFY(dlg.findNext() && dlg.findNext());
            QCOMPARE(dlg.foundLayer(), low);
            QVERIFY(dlg.replace());
            QVERIFY(!canvas->textMatch());
            // Le calque masqué demande d'abord, puis le verrouillé ; Annuler ferme la boîte et reprend le remplacement
            QCOMPARE(text(low), QStringLiteral("Bas chat chien"));
            answers = {QStringLiteral("Passer"), QStringLiteral("Annuler")};
            QVERIFY(!dlg.findNext());
            QCOMPARE(asked.size(), 2);
            QVERIFY(asked[0].contains(QStringLiteral("« Cache » est masqué")) && asked[1].contains(QStringLiteral("« Fixe » est verrouillé")));
            QCOMPARE(text(low), QStringLiteral("Bas chat chat"));
            QCOMPARE(s->history().count(), states);
            QCOMPARE(s->doc().active(), active); // les calques choisis à l'ouverture
            QVERIFY(s->doc().isSelected(low) && s->doc().isSelected(high));
            QVERIFY(!dlg.findNext());
        }
        {
            // Tout remplacer : les deux questions, puis les calques libres
            asked.clear();
            FindReplaceDialog dlg(&w, s, canvas);
            fill(dlg);
            answers = {QStringLiteral("Tout passer"), QStringLiteral("Tout passer")};
            QCOMPARE(dlg.replaceAll(), 3);
            QCOMPARE(asked.size(), 2);
            QCOMPARE(text(hidden), QStringLiteral("Cache chat"));
            QCOMPARE(text(locked), QStringLiteral("Fixe chat"));
            QCOMPARE(s->history().count(), states + 1);
            s->undo();
        }

        // Pendant la saisie : ce texte seul, depuis le point d'insertion ; la commande garde la saisie ouverte
        w.setTool(Tool::Type);
        QVERIFY(canvas->editTextLayer(low));
        canvas->setTextSelection(5, 5);
        bool ran = false;
        w.command(QStringLiteral("edit.findAndReplaceText"))->trigger();
        [&] {
            auto* dlg = w.findChild<FindReplaceDialog*>();
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { dlg->reject(); });
            fill(*dlg);
            QVERIFY(canvas->isEditingText());
            QVERIFY(!dlg->findChild<QCheckBox*>(QStringLiteral("findAllLayers"))->isEnabled());
            QVERIFY(dlg->findNext());
            QCOMPARE(canvas->textSelection(), std::pair(9, 13)); // la deuxième : la première est avant le curseur
            QVERIFY(dlg->replace());
            QCOMPARE(canvas->editedText(), QStringLiteral("Bas chat chien"));
            QCOMPARE(canvas->textSelection(), std::pair(14, 14));
            QVERIFY(!dlg->findNext()); // sans revenir au début
            dlg->findChild<QCheckBox*>(QStringLiteral("findForward"))->setChecked(false);
            QVERIFY(dlg->findNext());
            QCOMPARE(canvas->textSelection(), std::pair(4, 8));
            QCOMPARE(dlg->replaceAll(), 1);
            QCOMPARE(canvas->editedText(), QStringLiteral("Bas chien chien"));
            ran = true;
        }();
        QVERIFY(ran);
        QVERIFY(canvas->isEditingText());
        QCOMPARE(s->history().count(), states + 1); // celui que l'on peut rétablir : rien de validé
        canvas->textUndo();
        QCOMPARE(canvas->editedText(), QStringLiteral("Bas chat chien"));
        canvas->commitText();
        QCOMPARE(text(low), QStringLiteral("Bas chat chien"));
        s->setUnsaved(false);
    }

    // Page précédente et suivante pendant la saisie : rien sur un texte de point, sauf avec Maj ; les bouts d'un texte de
    // paragraphe (PhotoCraft #17905)
    void textPageKeys()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 200, true);
        Session* s = canvas->session();
        w.setTool(Tool::Type);
        for (const bool paragraph : {false, true}) {
            img::TextContent t;
            t.text = "ABCDEFGH\nIJKLMNOP";
            if (paragraph) t.box = true, t.boxW = 350, t.boxH = 150;
            const int layer = s->newTextLayer(t);
            s->commit(QStringLiteral("Texte"));
            QVERIFY(canvas->editTextLayer(layer));
            for (const auto& [key, end] : {std::pair(Qt::Key_PageUp, 0), std::pair(Qt::Key_PageDown, 17)}) {
                canvas->setTextSelection(6, 2);
                QTest::keyClick(canvas, key);
                QCOMPARE(canvas->textSelection(), paragraph ? std::pair(end, end) : std::pair(6, 2));
                canvas->setTextSelection(4, 4);
                QTest::keyClick(canvas, key, Qt::ShiftModifier);
                QCOMPARE(canvas->textSelection(), std::pair(4, end));
            }
            QCOMPARE(canvas->editedText(), QStringLiteral("ABCDEFGH\nIJKLMNOP"));
            canvas->cancelText();
        }
        s->setUnsaved(false);
    }

    // Édition › Menus : onze couleurs, dans l'ordre de Photoshop, chacune avec sa pastille (PhotoCraft #14336)
    void menuColorList()
    {
        QSettings().remove(QStringLiteral("menus"));
        const auto reset = qScopeGuard([] { QSettings().remove(QStringLiteral("menus")); });
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QStringList names;
        int swatches = 0;
        QTimer::singleShot(0, &w, [&] {
            QWidget* dlg = QApplication::activeModalWidget();
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { static_cast<QDialog*>(dlg)->accept(); });
            auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("menusTree"));
            QVERIFY(tree);
            QTreeWidgetItem* item = nullptr;
            for (QTreeWidgetItemIterator it(tree); *it && !item; ++it)
                if ((*it)->data(0, Qt::UserRole).toInt() >= 0 && !(*it)->childCount() && (*it)->parent()) item = *it;
            QVERIFY(item);
            tree->scrollToItem(item);
            tree->editItem(item, 2);
            auto* list = tree->findChild<QComboBox*>(QStringLiteral("menuColorList"));
            QVERIFY(list);
            for (int i = 0; i < list->count(); ++i) {
                names << list->itemText(i);
                swatches += i > 1 && !list->itemIcon(i).isNull();
            }
            item->setText(2, QStringLiteral("Indigo"));
        });
        w.command(QStringLiteral("edit.menus"))->trigger();
        QCOMPARE(names.size(), 13); // Aucune, un trait, les onze couleurs
        QCOMPARE(names.mid(2), QStringList({QStringLiteral("Rouge"), QStringLiteral("Orange"), QStringLiteral("Jaune"), QStringLiteral("Vert"), QStringLiteral("Vert d'eau"),
                                            QStringLiteral("Bleu"), QStringLiteral("Indigo"), QStringLiteral("Magenta"), QStringLiteral("Fuchsia"), QStringLiteral("Violet"),
                                            QStringLiteral("Gris")}));
        QCOMPARE(swatches, 11);
        const QVariantMap colors = QSettings().value(QStringLiteral("menus/colors")).toMap();
        QCOMPARE(colors.size(), 1);
        QCOMPARE(colors.first().toInt(), 9); // le nombre d'une couleur ne dépend pas de sa place dans la liste
        QCOMPARE(ColorMenu::color(9), QColor(70, 75, 200));
    }

    // La fenêtre reste ouverte pendant le travail, retient ses champs, passe de calque en calque avec Entrée et finit sur un
    // message qui compte les remplacements (PhotoCraft #14665, #18261, #18264, #18267, #18271)
    void findReplaceWindow()
    {
        QSettings().remove(QStringLiteral("findReplace"));
        const auto reset = qScopeGuard([] { QSettings().remove(QStringLiteral("findReplace")); });
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        Session* s = canvas->session();
        const auto add = [&](const char* text) {
            img::TextContent t;
            t.text = text;
            const int i = s->newTextLayer(t);
            s->commit(QStringLiteral("Texte"));
            return i;
        };
        const int a = add("un un un"), b = add("un deux un"), c = add("trois");
        s->setActiveLayer(a);
        const auto text = [&](int i) { return QString::fromStdString(s->doc().layer(i).text->text); };
        QAction* command = w.command(QStringLiteral("edit.findAndReplaceText"));
        const auto open = [&] {
            command->trigger();
            for (auto* d : w.findChildren<FindReplaceDialog*>())
                if (d->isVisible()) return d;
            return static_cast<FindReplaceDialog*>(nullptr);
        };
        const auto field = [](FindReplaceDialog* d, const char* name) { return d->findChild<QLineEdit*>(QLatin1String(name)); };
        const auto button = [](FindReplaceDialog* d, const char* name) { return d->findChild<QPushButton*>(QLatin1String(name)); };
        QStringList messages;
        bool never = false;
        const auto okEnd = [&] {
            QTimer::singleShot(0, &w, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                messages << box->text();
                box->checkBox()->setChecked(never);
                box->accept();
            });
        };

        QPointer<FindReplaceDialog> dlg = open();
        QVERIFY(dlg && !dlg->isModal());
        QVERIFY(field(dlg, "findWhat")->text().isEmpty() && !button(dlg, "findNext")->isEnabled());
        field(dlg, "findWhat")->setText(QStringLiteral("un"));
        field(dlg, "changeTo")->setText(QStringLiteral("dix"));
        QCOMPARE(open(), dlg.data()); // la même fenêtre
        // Rechercher : l'occurrence, puis le clavier va à « Remplacer par »
        button(dlg, "findNext")->click();
        QCOMPARE(dlg->foundLayer(), a);
        QCOMPARE(dlg->focusWidget(), field(dlg, "changeTo"));
        QVERIFY(button(dlg, "findReplace")->isEnabled());
        // Entrée : la première du calque suivant, qui reste dans son champ
        field(dlg, "findWhat")->setFocus();
        QTest::keyClick(field(dlg, "findWhat"), Qt::Key_Return);
        QCOMPARE(dlg->foundLayer(), b);
        QCOMPARE(canvas->textMatch()->start, 0);
        QCOMPARE(dlg->focusWidget(), field(dlg, "findWhat"));
        QTest::keyClick(field(dlg, "findWhat"), Qt::Key_Return); // et de nouveau le premier
        QCOMPARE(dlg->foundLayer(), a);
        button(dlg, "findReplace")->click();
        QCOMPARE(text(a), QStringLiteral("dix un un"));
        QVERIFY(!button(dlg, "findReplace")->isEnabled());
        const int states = s->history().count();
        // Le document change pendant ce temps : ses états ne sont pas repris par la fenêtre
        const int d = add("quatre");
        button(dlg, "findNext")->click();
        QVERIFY(button(dlg, "findReplaceFind")->isEnabled());
        img::TextContent other = *s->doc().layer(dlg->foundLayer()).text;
        other.text = "rien";
        s->setLayerText(dlg->foundLayer(), other);
        s->commit(QStringLiteral("Ailleurs"));
        QVERIFY(!button(dlg, "findReplaceFind")->isEnabled() && !canvas->textMatch()); // elle n'est plus là
        QCOMPARE(s->history().count(), states + 2);
        // Tout remplacer : le compte depuis l'ouverture ; OK ferme la fenêtre et rend le calque de l'ouverture
        field(dlg, "changeTo")->setFocus();
        okEnd();
        button(dlg, "findReplaceAll")->click();
        const int left = text(b).count(QStringLiteral("un")) + text(a).count(QStringLiteral("un"));
        QCOMPARE(left, 0);
        QCOMPARE(messages.size(), 1);
        QVERIFY(messages[0].startsWith(QStringLiteral("Plus aucune occurrence, ")));
        QVERIFY(!dlg || !dlg->isVisible());
        QCOMPARE(s->doc().active(), a);
        QCOMPARE(s->history().count(), states + 3);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(!dlg);

        // Champs et cases retenus ; Entrée ferme quand un seul calque est cherché ; Espace laisse les cases
        dlg = open();
        QCOMPARE(field(dlg, "findWhat")->text(), QStringLiteral("un"));
        QCOMPARE(field(dlg, "changeTo")->text(), QStringLiteral("dix"));
        auto* accents = dlg->findChild<QCheckBox*>(QStringLiteral("findAccents"));
        QTest::keyClick(accents, Qt::Key_Space);
        QVERIFY(!accents->isChecked());
        accents->click();
        dlg->findChild<QCheckBox*>(QStringLiteral("findAllLayers"))->click();
        field(dlg, "changeTo")->setFocus();
        QTest::keyClick(field(dlg, "changeTo"), Qt::Key_Return);
        QVERIFY(!dlg || !dlg->isVisible());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        dlg = open();
        QVERIFY(dlg->findChild<QCheckBox*>(QStringLiteral("findAccents"))->isChecked());
        QVERIFY(!dlg->findChild<QCheckBox*>(QStringLiteral("findAllLayers"))->isChecked());
        dlg->findChild<QCheckBox*>(QStringLiteral("findAllLayers"))->click();
        // Rien à trouver ; « Ne plus afficher » : la fenêtre se ferme ensuite sans message
        field(dlg, "findWhat")->setText(QStringLiteral("absent"));
        never = true;
        okEnd();
        button(dlg, "findNext")->click();
        QCOMPARE(messages.size(), 2);
        QCOMPARE(messages[1], QStringLiteral("Aucune occurrence trouvée, aucun remplacement effectué."));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        dlg = open();
        button(dlg, "findNext")->click();
        QCOMPARE(messages.size(), 2);
        QVERIFY(!dlg || !dlg->isVisible());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        // Un autre document passe devant : elle se ferme
        dlg = open();
        QVERIFY(dlg->isVisible());
        CanvasWidget* second = w.newDocument(50, 50, true);
        QVERIFY(!dlg || !dlg->isVisible());
        Q_UNUSED(c)
        Q_UNUSED(d)
        s->setUnsaved(false);
        second->session()->setUnsaved(false);
    }

    void copyCss()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        Session* s = canvas->session();
        QAction* copy = w.command(QStringLiteral("layer.copyCSS"));
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({5, 6, 20, 10}, {0, 0, 255, 255});
        s->pixelsChanged(QRect(0, 0, 100, 80));
        s->commit(QStringLiteral("Bleu"));
        QTRY_VERIFY(copy->isEnabled());
        QGuiApplication::clipboard()->clear();
        copy->trigger();
        const QString css = QGuiApplication::clipboard()->text();
        QVERIFY(css.startsWith(QStringLiteral(".Calque_1 {\n  background-image: url(\"Calque 1.png\");")));
        QVERIFY(css.contains(QStringLiteral("left: 5px;\n  top: 6px;\n  width: 20px;\n  height: 10px;\n  z-index: 2;")));

        // Un texte de point se place par sa ligne, qui commence au-dessus de ses pixels (PhotoCraft)
        img::TextContent t;
        t.text = "Hello";
        t.size = 24;
        t.leading = 30;
        t.m = {1, 0, 0, 1, 10, 50};
        QVERIFY(s->newTextLayer(t) >= 0);
        QTRY_VERIFY(copy->isEnabled());
        copy->trigger();
        const QString type = QGuiApplication::clipboard()->text();
        QVERIFY2(type.contains(QStringLiteral("  line-height: 1.25;\n")), qPrintable(type));
        const auto value = [&](const char* key) { return type.section(QStringLiteral("  %1: ").arg(QLatin1String(key)), 1).section(QStringLiteral("px;"), 0, 0).toDouble(); };
        const img::Rect ink = img::contentBounds(*s->doc().activeLayer());
        QVERIFY2(std::abs(value("left") - 10) < 1.5, qPrintable(type));
        QVERIFY2(std::abs(value("top") - (ink.y + ink.bottom() - 30) / 2.0) < 0.01, qPrintable(type));
    }

    void copySvg()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(400, 300, true)->session();
        QAction* copy = w.command(QStringLiteral("layer.copySvg"));
        img::TextContent t;
        t.text = "Deux mots\nfin";
        t.size = 24;
        t.color = {30 / 255.0f, 144 / 255.0f, 1};
        t.m = {1, 0, 0, 1, 20, 60};
        QVERIFY(s->newTextLayer(t) >= 0);
        QTRY_VERIFY(copy->isEnabled());
        QGuiApplication::clipboard()->clear();
        copy->trigger();
        const QString svg = QGuiApplication::clipboard()->text();
        QVERIFY2(svg.startsWith(QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\"")) && svg.endsWith(QStringLiteral("</svg>")), qPrintable(svg));
        // PhotoCraft : le corps en pixels, la couleur sur un <tspan> par ligne, les espaces en &#32;
        QVERIFY2(svg.contains(QStringLiteral("<text kerning=\"auto\" font-family=\"")) && svg.contains(QStringLiteral(" font-size=\"24px\" ")), qPrintable(svg));
        QVERIFY2(svg.contains(QStringLiteral("<tspan fill=\"#1e90ff\">Deux&#32;mots</tspan><tspan x=\"")), qPrintable(svg));
        QVERIFY2(svg.contains(QStringLiteral(" fill=\"#1e90ff\">fin</tspan></text>\n</svg>")), qPrintable(svg));
    }

    // Menus : PhotoCraft range « Compositions de calques dans des fichiers » avant « Calques dans des fichiers », ne met plus
    // « Fusionner les composants » dans Combiner les formes, et nomme autrement les raccourcis dans Espace de travail
    void menuRowsOfPhotoCraft()
    {
        MainWindow w;
        const auto rows = [&](const QString& menuTitle) {
            QStringList out;
            for (QMenu* m : w.findChildren<QMenu*>())
                if (m->title() == menuTitle)
                    for (QAction* a : m->actions()) out << (a->isSeparator() ? QStringLiteral("-") : a->text());
            return out;
        };
        const QStringList exports = rows(QStringLiteral("Exportation"));
        const int comps = int(exports.indexOf(w.command(QStringLiteral("file.export.layerCompsToFiles"))->text()));
        QVERIFY(comps > 0);
        QCOMPARE(exports.value(comps + 1), w.command(QStringLiteral("file.export.layersToFiles"))->text());
        QCOMPARE(exports.value(comps + 2), w.command(QStringLiteral("file.export.colorLookupTables"))->text());
        QCOMPARE(rows(QStringLiteral("Combiner les formes")).size(), 4);
        const QStringList workspace = rows(QStringLiteral("Espace de travail"));
        QVERIFY(workspace.contains(QStringLiteral("Raccourcis clavier et menus…")));
        QCOMPARE(w.command(QStringLiteral("edit.keyboardShortcuts"))->text(), QStringLiteral("Raccourcis clavier…"));
    }

    // Raccourcis (PhotoCraft 9eeb32f2e1, 822bc27156) et pas de la grille
    void shortcutRules()
    {
        QVERIFY(menuKeysAllowed(QStringLiteral("Ctrl+K")) && menuKeysAllowed(QStringLiteral("Shift+F5")) && menuKeysAllowed(QString()));
        QVERIFY(!menuKeysAllowed(QStringLiteral("J")) && !menuKeysAllowed(QStringLiteral("Alt+Shift+J")));
        const auto reserved = [](const char* key) { return !reservedShortcutWarning(QString::fromLatin1(key)).isEmpty(); };
        QVERIFY(!reserved("") && !reserved("Ctrl+Shift+F5") && !reserved("Ctrl+Alt+Shift+F1"));
#ifdef Q_OS_MACOS
        QVERIFY(reserved("Ctrl+Tab") && reserved("Ctrl+Shift+Tab") && reserved("Ctrl+`") && reserved("Ctrl+Alt+Esc"));
        QVERIFY(!reserved("Alt+F4") && !reserved("Ctrl+Alt+Del"));
#else
        QVERIFY(reserved("Alt+Tab") && reserved("Alt+Shift+Tab") && reserved("Alt+F4") && reserved("Ctrl+Alt+Del"));
        QVERIFY(!reserved("Ctrl+Tab") && !reserved("Ctrl+Shift+Tab"));
#ifdef Q_OS_WIN
        QVERIFY(reserved("Ctrl+Esc") && reserved("Ctrl+Shift+Esc") && !reserved("Ctrl+Alt+F1"));
#else
        QVERIFY(reserved("Ctrl+Alt+F1") && reserved("Ctrl+Alt+F12") && !reserved("Ctrl+Alt+F13"));
        QVERIFY(!reserved("Ctrl+Esc"));
#endif
#endif
        const QString page = shortcutsSummary({{QStringLiteral("a"), QStringLiteral("Filtre <x>/Flou"), QStringLiteral("Gaussien & co"), {}, QStringLiteral("Ctrl+G")},
                                               {QStringLiteral("b"), QStringLiteral("Vide"), QStringLiteral("Rien"), {}, {}}});
        QVERIFY(page.contains(QStringLiteral("<h2>Filtre &lt;x&gt;</h2>")) && page.contains(QStringLiteral("<td>Gaussien &amp; co</td>")) &&
                !page.contains(QStringLiteral("Rien")));
        // Grille : 2 cm par défaut, au pixel entier quand la longueur en fait un (PhotoCraft 3afe450fdf)
        Preferences p;
        QCOMPARE(p.gridPixels(1000, 635), 500.0);
        p.gridUnit = 6;
        QCOMPARE(p.gridPixels(1000, 72), 20.0);
    }

    void interfaceLanguage()
    {
        // Traduction anglaise compilée dans la ressource :/i18n (translations/imagine_en.ts)
        QTranslator english;
        QVERIFY(english.load(QStringLiteral(":/i18n/imagine_en.qm")));
        QCOMPARE(english.translate("Preferences", "Langue de l'interface :"), QStringLiteral("UI Language:"));
        QCOMPARE(english.translate("HistoryPanel", "Ouvrir la copie"), QStringLiteral("Open Copy"));
        // Textes du cœur, traduits par la fonction installée au démarrage (contexte « core »)
        QCoreApplication::installTranslator(&english);
        img::setTranslator([](const char* context, const char* text) { return QCoreApplication::translate(context, text).toStdString(); });
        QCOMPARE(QString::fromStdString(img::translate("core", "Ombre portée")), QStringLiteral("Drop Shadow"));
        QCoreApplication::removeTranslator(&english);
        QCOMPARE(QString::fromStdString(img::translate("core", "Ombre portée")), QStringLiteral("Ombre portée"));
        img::setTranslator(nullptr);

        // Menus en anglais : libellés de la version anglaise de Photoshop
        i18n::setLanguage(QStringLiteral("en"));
        {
            MainWindow w;
            QCOMPARE(w.command(QStringLiteral("file.new"))->text(), QStringLiteral("New…"));
            QCOMPARE(w.command(QStringLiteral("file.saveAll"))->text(), QStringLiteral("Save All"));
            QCOMPARE(w.command(QStringLiteral("shape.roundCorners"))->text(), QStringLiteral("Round Corners…"));
            QCOMPARE(w.command(QStringLiteral("layer.mergeVisible"))->text(), QStringLiteral("Merge Visible"));
        }
        i18n::setLanguage(QStringLiteral("fr"));
        // Un vrai changement de langue, même si le système utilise déjà l'anglais par défaut.
        QSettings().remove(QStringLiteral("prefs"));
        QSettings().setValue(QStringLiteral("prefs/language"), QStringLiteral("fr"));
        MainWindow w;
        QCOMPARE(w.command(QStringLiteral("file.new"))->text(), QStringLiteral("Nouveau…"));

        // Préférences › Interface : la langue choisie est enregistrée pour le prochain lancement
        bool done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            auto* language = dlg->findChild<QComboBox*>(QStringLiteral("prefsLanguage"));
            QVERIFY(language && language->isEnabled() && language->isVisible());
            QCOMPARE(language->count(), int(i18n::languages().size()));
            language->setCurrentIndex(language->findData(QStringLiteral("en")));
            done = true;
            dlg->accept();
        });
        w.command(QStringLiteral("edit.preferences.interface"))->trigger();
        QVERIFY(done);
        QCOMPARE(QSettings().value(QStringLiteral("prefs/language")).toString(), QStringLiteral("en"));
        QCOMPARE(i18n::savedLanguage(), QStringLiteral("en"));
        QCOMPARE(i18n::language(), QStringLiteral("fr")); // au prochain lancement seulement
        QSettings().remove(QStringLiteral("prefs"));
    }

    // Les langues de PhotoCraft : catalogues tirés de l'anglais, qui reste affiché quand une traduction manque
    void catalogLanguages()
    {
        const auto restore = qScopeGuard([] { i18n::setLanguage(QStringLiteral("fr")); });
        const auto& all = i18n::languages();
        QCOMPARE(int(all.size()), 39);
        QCOMPARE(all.front().code, QStringLiteral("en"));
        QStringList names;
        for (const auto& l : all) names << l.name;
        QVERIFY(names.indexOf(QStringLiteral("Bosanski")) < names.indexOf(QStringLiteral("Čeština")) &&
                names.indexOf(QStringLiteral("Čeština")) < names.indexOf(QStringLiteral("Dansk")));
        // Étiquettes du système
        for (const auto& [tag, code] : {std::pair{"de_AT.UTF-8", "de"}, {"zh-TW", "zh-hant"}, {"zh_CN.UTF-8", "zh-hans"}, {"zh-Hant-HK", "zh-hant"},
                                        {"zh-Hans-TW", "zh-hans"}, {"pt-PT", "pt-br"}, {"sr_RS@latin", "sr-latn"}, {"nn-NO", "nb"}, {"iw", "he"},
                                        {"fr-CA", "fr"}, {"kn_IN.UTF-8", "kn"}, {"or-IN", "or"}, {"C", "en"}, {"POSIX", "en"}, {"eo", ""}, {"", ""}})
            QCOMPARE(i18n::fromTag(QLatin1String(tag)), QLatin1String(code));
        static const QRegularExpression place(QStringLiteral("%L?\\d+"));
        const auto places = [](const QString& text) {
            QStringList found;
            for (auto it = place.globalMatch(text); it.hasNext();) found << it.next().captured();
            found.sort();
            return found;
        };
        for (const auto& l : all) {
            QCOMPARE(i18n::locale(l.code).zeroDigit(), QStringLiteral("0"));
            if (l.code == QLatin1String("en") || l.code == QLatin1String("fr")) continue;
            // Chaque ligne : deux colonnes, les mêmes repères %1, %2… des deux côtés
            QFile f(QStringLiteral(":/languages/%1.tsv").arg(l.code));
            QVERIFY(f.open(QIODevice::ReadOnly));
            for (const QString& line : QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
                QStringList cells = line.split(QLatin1Char('\t'));
                // Un pluriel : ses formes anglaises, puis celles de la langue, qui gardent toutes le nombre sauf « un » et « deux »
                if (cells[0] == QLatin1String("@plural")) {
                    cells.removeFirst();
                    QVERIFY2(cells.size() == 2 && cells[0].count(QLatin1Char('|')) == 1 && cells[1].split(QLatin1Char('|')).last().contains(QLatin1String("%n")), qPrintable(l.code + QStringLiteral(" : ") + line));
                }
                QVERIFY2(cells.size() == 2 && !cells[1].isEmpty() && (places(cells[0]).isEmpty() || places(cells[0]) == places(cells[1])) // « 50% » s'écrit « %50 » en turc
                         , qPrintable(l.code + QStringLiteral(" : ") + line));
            }
        }

        i18n::CatalogTranslator german(QStringLiteral("de"));
        QCOMPARE(german.translate("Preferences", "Langue de l'interface :", nullptr, -1), QStringLiteral("UI Language:")); // sans traduction : l'anglais
        QCOMPARE(german.translate("ads::CDockWidgetTab", "Close", nullptr, -1), QStringLiteral("Schließen"));
        QVERIFY(german.translate("QPlatformTheme", "Cancel", nullptr, -1).isEmpty()); // au traducteur de Qt
        // Pluriels : la forme de la langue pour ce nombre (Qt remplace ensuite %n)
        const auto files = [](const char* code, int n) {
            return i18n::CatalogTranslator(QLatin1String(code)).translate("ContactSheetDialog", "%n fichier(s)", nullptr, n);
        };
        QCOMPARE(files("de", 1), QStringLiteral("%n Datei"));
        QCOMPARE(files("de", 0), QStringLiteral("%n Dateien"));
        for (const auto& [n, text] : {std::pair{1, "%n файл"}, {3, "%n файла"}, {5, "%n файлов"}, {11, "%n файлов"}, {21, "%n файл"}, {112, "%n файлов"}})
            QCOMPARE(files("ru", n), QString::fromUtf8(text));
        QCOMPARE(files("pl", 21), QStringLiteral("%n plików"));
        QCOMPARE(files("pl", 22), QStringLiteral("%n pliki"));
        QCOMPARE(files("pt-br", 0), QStringLiteral("%n arquivo"));
        QCOMPARE(files("ko", 4), QStringLiteral("파일 %n개"));
        QCOMPARE(files("ja", 1), QStringLiteral("%n file")); // sans traduction : la forme anglaise
        QCOMPARE(files("ja", 2), QStringLiteral("%n files"));
        for (const auto& [code, n, form] : {std::tuple{"ar", 0, 0}, {"ar", 2, 2}, {"ar", 103, 3}, {"ar", 11, 4}, {"ar", 100, 5}, {"he", 2, 1}, {"cs", 4, 1}, {"cs", 5, 2},
                                            {"ro", 0, 1}, {"ro", 119, 1}, {"ro", 20, 2}, {"tr", 1, 0}, {"tr", 2, 1}, {"gu", 0, 0}, {"kn", 2, 1}, {"ml", 0, 1}, {"or", 1, 0}})
            QCOMPARE(i18n::pluralForm(QLatin1String(code), n), form);

        // Menus, touches d'accès aux commandes et capture
        i18n::setLanguage(QStringLiteral("de"));
        QCoreApplication::installTranslator(&german);
        {
            MainWindow w;
            w.resize(1400, 900);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            QCOMPARE(w.command(QStringLiteral("file.new"))->text(), QStringLiteral("Neu…"));
            QCOMPARE(w.menuBar()->actions().value(0)->text(), QStringLiteral("Datei"));
            QVERIFY(w.newDocument(300, 200, true));
            if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) w.grab().save(dir + QStringLiteral("/langue-allemand.png"));
        }
        QCoreApplication::removeTranslator(&german);
        i18n::CatalogTranslator hebrew(QStringLiteral("he"));
        i18n::setLanguage(QStringLiteral("he"));
        QCoreApplication::installTranslator(&hebrew);
        QGuiApplication::setLayoutDirection(i18n::locale(QStringLiteral("he")).textDirection());
        {
            const auto ltr = qScopeGuard([] { QGuiApplication::setLayoutDirection(Qt::LeftToRight); });
            QCOMPARE(QGuiApplication::layoutDirection(), Qt::RightToLeft);
            MainWindow w;
            w.resize(1400, 900);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            CanvasWidget* canvas = w.newDocument(300, 200, true);
            // Tous les menus tiennent dans la barre, le premier à droite ; les outils sont à droite, les panneaux à gauche
            const auto menus = w.menuBar()->actions();
            QTRY_VERIFY(w.menuBar()->rect().contains(w.menuBar()->actionGeometry(menus.last())));
            QVERIFY(w.menuBar()->actionGeometry(menus.first()).x() > w.menuBar()->actionGeometry(menus.last()).x());
            QVERIFY(w.findChild<ToolBox*>()->mapTo(&w, QPoint()).x() > w.width() / 2);
            // Le dessin ne se retourne pas : la gauche du document reste à gauche
            QVERIFY(canvas->fromDoc({300, 0}).x() > canvas->fromDoc({0, 0}).x());
            if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) w.grab().save(dir + QStringLiteral("/langue-hebreu.png"));
        }
        QCoreApplication::removeTranslator(&hebrew);
    }

    // Edition › Personnaliser les formats de fichier de la boîte Enregistrer (PhotoCraft #18241)
    void saveFormats()
    {
        saveformats::save(saveformats::defaults());
        // Chaque format une fois ; Photoshop et le format volumineux ne peuvent pas être désactivés ; un format absent
        // revient aux activés
        const saveformats::Orders odd = saveformats::normalized({{QStringLiteral("png"), QStringLiteral("png"), QStringLiteral("zzz")}, {QStringLiteral("psd"), QStringLiteral("gif")}});
        QCOMPARE(odd.enabled.first(), QStringLiteral("png"));
        QCOMPARE(odd.disabled, QStringList{QStringLiteral("gif")});
        QCOMPARE(odd.enabled.size() + odd.disabled.size(), saveformats::ids().size());
        MainWindow w;
        QTimer::singleShot(0, this, [] {
            auto* dlg = QApplication::activeModalWidget();
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("saveFormatsDialog"));
            auto* on = dlg->findChild<QListWidget*>(QStringLiteral("saveFormatsEnabled"));
            auto* off = dlg->findChild<QListWidget*>(QStringLiteral("saveFormatsDisabled"));
            auto* across = dlg->findChild<QPushButton*>(QStringLiteral("saveFormatsAcross"));
            auto* up = dlg->findChild<QPushButton*>(QStringLiteral("saveFormatsUp"));
            QCOMPARE(on->count(), saveformats::ids().size());
            QCOMPARE(off->count(), 0);
            const auto rowOf = [on](const QString& name) {
                for (int k = 0; k < on->count(); ++k)
                    if (on->item(k)->text() == name) return k;
                return -1;
            };
            on->setCurrentRow(rowOf(QStringLiteral("Photoshop")));
            QVERIFY(!across->isEnabled()); // ne peut pas être désactivé
            on->setCurrentRow(rowOf(QStringLiteral("PNG")));
            QVERIFY(across->isEnabled() && up->isEnabled());
            across->click();
            QCOMPARE(off->count(), 1);
            QCOMPARE(off->item(0)->text(), QStringLiteral("PNG"));
            QCOMPARE(across->text(), QStringLiteral("Activer le format"));
            // JPEG monte d'un cran
            on->setCurrentRow(rowOf(QStringLiteral("JPEG")));
            const int jpeg = on->currentRow();
            up->click();
            QCOMPARE(on->item(jpeg - 1)->text(), QStringLiteral("JPEG"));
            dlg->findChild<QPushButton*>(QStringLiteral("saveFormatsDone"))->click();
        });
        w.command(QStringLiteral("edit.customizeSaveFormats"))->trigger();
        const saveformats::Orders saved = saveformats::load();
        QCOMPARE(saved.disabled, QStringList{QStringLiteral("png")});
        QCOMPARE(saved.enabled.indexOf(QStringLiteral("jpg")), saveformats::ids().indexOf(QStringLiteral("jpg")) - 2);
        // Enregistrer sous : seuls les formats activés ; un PNG proposé devient un PSD du même nom
        QString suffix = QStringLiteral("png"), selected;
        const QStringList filters = saveformats::dialogFilters(suffix, &selected);
        QCOMPARE(suffix, QStringLiteral("psd"));
        QCOMPARE(selected, saveformats::filter(QStringLiteral("psd")));
        QVERIFY(!filters.contains(saveformats::filter(QStringLiteral("png"))));
        // Avec un document : seulement les types qui le gardent, dans l'ordre choisi (PhotoCraft #26060, #29163)
        {
            img::Document layered(8, 8);
            layered.addLayer("Un");
            layered.addLayer("Deux");
            suffix = QStringLiteral("jpg");
            const QStringList kept = saveformats::dialogFilters(suffix, &selected, &layered);
            QCOMPARE(suffix, QStringLiteral("psd"));
            QCOMPARE(kept.size(), 6); // imagine, psd, psb, tif, pdf et ora
            QVERIFY(!kept.contains(saveformats::filter(QStringLiteral("jpg"))));
        }
        // Effacer les formats : seuls ceux qui ne peuvent pas être désactivés restent ; Annuler ne garde rien
        QTimer::singleShot(0, this, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QPushButton*>(QStringLiteral("saveFormatsClear"))->click();
            auto* on = dlg->findChild<QListWidget*>(QStringLiteral("saveFormatsEnabled"));
            QCOMPARE(on->count(), 2);
            dlg->findChild<QPushButton*>(QStringLiteral("saveFormatsDefaults"))->click();
            QCOMPARE(on->count(), saveformats::ids().size());
            dlg->reject();
        });
        w.command(QStringLiteral("edit.customizeSaveFormats"))->trigger();
        QCOMPARE(saveformats::load().disabled, QStringList{QStringLiteral("png")});
        saveformats::save(saveformats::defaults());
    }

    // Les types que propose Enregistrer sous selon le document : listes mesurées par PhotoCraft (#26060)
    void saveAsKeepsTheDocument()
    {
        using M = img::ColorMode;
        using S = img::SampleType;
        const auto kept = [](const img::Document& d) {
            QStringList ids = saveformats::ids();
            for (const char* own : {"imagine", "psd", "psb", "ora", "avif", "jp2", "dds", "fits", "ico"}) ids.removeAll(QLatin1String(own));
            QStringList out = saveformats::keeping(d, ids);
            out.sort();
            return out.join(QLatin1Char(' '));
        };
        const auto flat = [](M mode, S depth, bool background, uint8_t alpha = 255) {
            img::Document d(12, 8);
            d.color.format.mode = mode;
            d.color.format.sample = depth;
            img::Layer& l = d.layer(d.addLayer("Fond"));
            l.pixels.fillRect({0, 0, 12, 8}, {200, 100, 50, alpha});
            l.background = background;
            img::settle(d, nullptr);
            return d;
        };
        const auto keeps = [](const img::Document& d, const char* id) { return !saveformats::keeping(d, {QLatin1String(id)}).isEmpty(); };
        img::Document rgb = flat(M::Rgb, S::U8, true);
        QCOMPARE(kept(rgb), QStringLiteral("bmp gif iff jpg jxl pdf png pnm tga tif webp"));
        QVERIFY(keeps(rgb, "fits") && keeps(rgb, "ico") && keeps(rgb, "ora") && keeps(rgb, "imagine") && keeps(rgb, "psd"));
        QCOMPARE(kept(flat(M::Rgb, S::U8, false)), QStringLiteral("iff jpg jxl pdf png tif webp"));
        QCOMPARE(kept(flat(M::Rgb, S::U8, false, 90)), QStringLiteral("iff jxl pdf png tif webp"));
        QVERIFY(keeps(flat(M::Rgb, S::U8, false), "fits") && !keeps(flat(M::Rgb, S::U8, false, 90), "fits"));
        QCOMPARE(kept(flat(M::Rgb, S::U16, true)), QStringLiteral("cin dpx iff jxl pdf png pnm tif"));
        QCOMPARE(kept(flat(M::Rgb, S::F32, true)), QStringLiteral("exr hdr jxl pnm tif"));
        QCOMPARE(kept(flat(M::Cmyk, S::U8, true)), QStringLiteral("jpg pdf tif"));
        QCOMPARE(kept(flat(M::Lab, S::U8, true)), QStringLiteral("pdf tif"));
        QCOMPARE(kept(flat(M::Grayscale, S::U8, true)), QStringLiteral("bmp gif iff jpg jxl pdf png pnm tga tif"));
        QCOMPARE(kept(flat(M::Bitmap, S::U8, true)), QStringLiteral("bmp gif iff pdf png pnm tif"));
        QCOMPARE(kept(flat(M::Indexed, S::U8, true)), QStringLiteral("bmp gif iff pdf png tga tif"));
        // Couche alpha ; un ton direct n'est pas mesuré
        rgb.channels.push_back({.name = "Alpha 1"});
        QCOMPARE(kept(rgb), QStringLiteral("bmp iff pdf tga tif"));
        QVERIFY(!keeps(rgb, "ora"));
        rgb.channels[0].spot = true;
        QCOMPARE(kept(rgb), QStringLiteral("bmp gif iff jpg jxl pdf png pnm tga tif webp"));
        // Deux calques, ou un seul qu'une image aplatie perdrait ; un Lab à calques en 32 bits n'a pas de TIFF
        img::Document layered = flat(M::Rgb, S::U8, true);
        layered.addLayer("Deux");
        QCOMPARE(kept(layered), QStringLiteral("pdf tif"));
        QVERIFY(keeps(layered, "ora"));
        layered.layer(1).clipped = true;
        QVERIFY(!keeps(layered, "ora") && keeps(layered, "psb"));
        img::Document faded = flat(M::Rgb, S::U8, false);
        faded.layer(0).opacity = 100;
        QCOMPARE(kept(faded), QStringLiteral("pdf tif"));
        // Au-delà de 256 pixels, pas d'icône ; un mode non mesuré garde tout
        img::Document wide(300, 8);
        wide.addLayer("Fond");
        QVERIFY(!keeps(wide, "ico"));
        img::Document multi = flat(M::Multichannel, S::U8, true);
        QVERIFY(keeps(multi, "jpg") && keeps(multi, "pnm"));
    }

    void exportPreferences()
    {
        QSettings().remove(QStringLiteral("prefs"));
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTemporaryDir dir;
        CanvasWidget* canvas = w.newDocument(30, 20, true);
        Session* s = canvas->session();
        const QString doc = dir.filePath(QStringLiteral("photo.imagine"));
        QVERIFY(w.writeFile(canvas, doc));
        QAction* quick = w.command(QStringLiteral("file.export.quickExportAsPng"));
        QCOMPARE(quick->text(), QStringLiteral("Exportation rapide au format PNG…")); // elle demande l'emplacement
        // Fichier › Exportation › Préférences d'exportation : la page Exportation ; JPG, dossier de ressources
        bool done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            auto* format = dlg->findChild<QComboBox*>(QStringLiteral("prefsQuickFormat"));
            QVERIFY(format && format->isVisible()); // la page affichée est Exportation
            format->setCurrentIndex(1);
            QVERIFY(dlg->findChild<QSpinBox*>(QStringLiteral("prefsQuickQuality"))->isVisible());
            dlg->findChild<QRadioButton*>(QStringLiteral("prefsQuickAssets"))->setChecked(true);
            done = true;
            dlg->accept();
        });
        w.command(QStringLiteral("file.export.exportPreferences"))->trigger();
        QVERIFY(done);
        QCOMPARE(quick->text(), QStringLiteral("Exportation rapide au format JPG"));
        // L'exportation rapide écrit photo-assets/photo.jpg sans rien demander
        quick->trigger();
        const QImage jpg(dir.filePath(QStringLiteral("photo-assets/photo.jpg")));
        QVERIFY(!jpg.isNull());
        QCOMPARE(jpg.size(), QSize(30, 20));
        // Document jamais enregistré : « Documents-assets » à côté du dossier Documents (PhotoCraft 51bd15c504)
        w.newDocument(12, 8, true);
        const QFileInfo docs(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
        const QString unsaved = docs.path() + QLatin1Char('/') + docs.fileName() + QStringLiteral("-assets/") + w.currentSession()->title() + QStringLiteral(".jpg");
        quick->trigger();
        QCOMPARE(QImage(unsaved).size(), QSize(12, 8));
        QFile::remove(unsaved);
        QSettings().remove(QStringLiteral("prefs"));
        (void)s;
    }

    void exportQuickSvg()
    {
        QSettings().remove("prefs");
        QSettings().remove("exportAs");
        const auto reset = qScopeGuard([] {
            QSettings().remove("prefs");
            QSettings().remove("exportAs");
        });
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTemporaryDir dir;
        auto* canvas = w.newDocument(120, 80, false);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 16, 80}, {0, 255, 0, 255});
        s->newShapeLayer(img::rectShape(20, 10, 36, 20), {255, 0, 0, 255}, "Rectangle");
        s->doc().info.copyright = "Atelier & Cie";
        s->doc().info.description = "Privé";
        QVERIFY(w.writeFile(canvas, dir.filePath("logo.imagine")));
        auto* preferences = w.command("file.export.exportPreferences");
        auto* quick = w.command("file.export.quickExportAsPng");
        bool done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            auto* format = dlg->findChild<QComboBox*>("prefsQuickFormat");
            const int svg = format->findText("SVG");
            QVERIFY(svg >= 0 && format->model()->flags(format->model()->index(svg, 0)).testFlag(Qt::ItemIsEnabled));
            auto* srgb = dlg->findChild<QCheckBox*>("prefsQuickSrgb");
            auto* alpha = dlg->findChild<QCheckBox*>("prefsQuickTransparency");
            format->setCurrentIndex(1);
            QVERIFY(srgb->isVisible() && !alpha->isVisible());
            format->setCurrentIndex(svg);
            QVERIFY(!srgb->isVisible() && alpha->isVisible());
            QVERIFY(!dlg->findChild<QSpinBox*>("prefsQuickQuality")->isVisible());
            alpha->setChecked(false);
            dlg->findChild<QRadioButton*>("prefsQuickAssets")->setChecked(true);
            dlg->findChild<QRadioButton*>("prefsQuickCopyright")->setChecked(true);
            if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) dlg->grab().save(shots + "/rapide-svg.png");
            done = true;
            dlg->accept();
        });
        preferences->trigger();
        QVERIFY(done);
        QCOMPARE(quick->text(), "Exportation rapide au format SVG");
        QCOMPARE(Preferences::load().quickSuffix(), "svg");
        quick->trigger();
        QFile file(dir.filePath("logo-assets/logo.svg"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        QVERIFY(bytes.contains("<path ") && bytes.contains("data:image/png;base64,"));
        QVERIFY(bytes.contains("Atelier &amp; Cie") && !bytes.contains("Privé"));
        ExportAsDialog dlg(&w, s);
        dlg.findChild<QComboBox*>("exportFormat")->setCurrentText("SVG");
        dlg.findChild<QCheckBox*>("exportTransparency")->setChecked(false);
        dlg.findChild<QRadioButton*>("exportCopyright")->setChecked(true);
        QImage preview;
        QCOMPARE(dlg.encoded(1, &preview), bytes);
        QCOMPARE(preview.pixelColor(5, 40), QColor(Qt::green));
        QCOMPARE(preview.pixelColor(40, 20), QColor(Qt::red));
        QCOMPARE(preview.pixelColor(80, 50), QColor(Qt::white));
        // La commande rapide du menu Calque conserve son format PNG.
        QVERIFY(w.quickExportPng(canvas, dir.filePath("calque.png"), true));
        QCOMPARE(QImage(dir.filePath("calque.png")).size(), QSize(36, 20));
    }

    void exportQuickFormats()
    {
        QSettings().remove("prefs");
        const auto reset = qScopeGuard([] { QSettings().remove("prefs"); });
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTemporaryDir dir;
        auto* canvas = w.newDocument(120, 80, false);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({16, 10, 68, 42}, {16, 92, 123, 255});
        s->doc().info.author = "Alix";
        s->doc().info.copyright = "Atelier & Cie";
        s->doc().info.description = "Privé";
        QVERIFY(w.writeFile(canvas, dir.filePath("mire.imagine")));
        auto* preferences = w.command("file.export.exportPreferences");
        auto* quick = w.command("file.export.quickExportAsPng");
        bool done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            auto* format = dlg->findChild<QComboBox*>("prefsQuickFormat");
            auto* lossless = dlg->findChild<QCheckBox*>("prefsQuickWebpLossless");
            auto* quality = dlg->findChild<QSpinBox*>("prefsQuickWebpQuality");
            auto* copyright = dlg->findChild<QRadioButton*>("prefsQuickCopyright");
            auto* jpeg = dlg->findChild<QSpinBox*>("prefsQuickQuality");
            QVERIFY(format && lossless && quality && copyright && jpeg);
            format->setCurrentText("JPG");
            jpeg->setValue(92);
            format->setCurrentText("OpenEXR");
            QVERIFY(!lossless->isVisible() && !quality->isVisible() && !copyright->isVisible() && !jpeg->isVisible());
            QVERIFY(!dlg->findChild<QCheckBox*>("prefsQuickSrgb")->isVisible());
            QVERIFY(!dlg->findChild<QCheckBox*>("prefsQuickTransparency")->isVisible());
            format->setCurrentText("WebP");
            QVERIFY(lossless->isVisible() && lossless->isChecked() && quality->isVisible() && !quality->isEnabled());
            lossless->click();
            QVERIFY(quality->isEnabled());
            quality->setValue(71);
            lossless->click();
            QVERIFY(copyright->isVisible());
            copyright->setChecked(true);
            dlg->findChild<QRadioButton*>("prefsQuickAssets")->setChecked(true);
            if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) dlg->grab().save(shots + "/rapide-webp.png");
            done = true;
            dlg->accept();
        });
        preferences->trigger();
        QVERIFY(done);
        QCOMPARE(quick->text(), "Exportation rapide au format WebP");
        auto saved = Preferences::load();
        QCOMPARE(saved.quickSuffix(), "webp");
        QCOMPARE(saved.quickQuality, 92);
        QCOMPARE(saved.quickWebpQuality, 71);
        QVERIFY(saved.quickWebpLossless);
        const auto read = [&](const QString& name) {
            QFile f(dir.filePath(name));
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        quick->trigger();
        const auto bytes = read("mire-assets/mire.webp");
        QVERIFY(bytes.startsWith("RIFF") && bytes.mid(8, 4) == "WEBP");
        QVERIFY(bytes.contains("VP8L") && bytes.contains("ICCP") && bytes.contains("XMP "));
        QVERIFY(bytes.contains("Alix") && bytes.contains("Atelier &amp; Cie") && !bytes.contains("Privé"));
        QVERIFY(w.openFile(dir.filePath("mire-assets/mire.webp")));
        QCOMPARE(w.currentSession()->doc().info.copyright, std::string("Atelier & Cie"));
        QCOMPARE(w.currentSession()->render(), s->render());
        QVERIFY(w.quickExportPng(canvas, dir.filePath("test.JPEG")));
        const auto jpeg = read("test.JPEG");
        QVERIFY(jpeg.startsWith("\xff\xd8") && jpeg.contains("\xff\xc2"));
        QVERIFY(w.quickExportPng(canvas, dir.filePath("test.png")));
        QVERIFY(read("test.png").startsWith("\x89PNG"));
        QVERIFY(w.quickExportPng(canvas, dir.filePath("test")));
        QCOMPARE(read("test.webp"), bytes);
        bool warning = false;
        QTimer::singleShot(0, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                warning = box->text().contains("imagine");
                box->accept();
            }
        });
        const auto before = read("mire.imagine");
        QVERIFY(!w.quickExportPng(canvas, dir.filePath("mire.imagine")));
        QVERIFY(warning);
        QCOMPARE(read("mire.imagine"), before);

        ExportEncoding options;
        options.format = "webp";
        options.webpLossless = false;
        options.quality = 100;
        QImage source = s->render();
        source.setText("XML:com.adobe.xmp", "Privé");
        QImage decoded;
        const auto lossy = encodeExport(source, options, &decoded);
        QVERIFY(lossy.contains("VP8 ") && !lossy.contains("XMP ") && !lossy.contains("ICCP"));
        QCOMPARE(decoded.size(), source.size());
        QCOMPARE(decoded.pixelColor(5, 5).alpha(), 0);

        // Le trajet OpenEXR ne passe pas par l’aperçu 8 bits du document.
        img::FlatImage hdr;
        QVERIFY(hdr.allocate(8, 6, {img::ColorMode::Rgb, img::SampleType::F32}));
        hdr.alpha = true;
        const std::array<float, 4> scene{3.5f, -0.5f, 0.125f, 0.5f};
        for (size_t i = 0; i < hdr.pixels(); ++i)
            for (int c = 0; c < 4; ++c) img::writeSample(hdr.at(i), hdr.format.sample, c, scene[size_t(c)]);
        const auto encoded = img::encodeExr(hdr);
        QFile file(dir.filePath("source.exr"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(reinterpret_cast<const char*>(encoded.data()), qsizetype(encoded.size())), qsizetype(encoded.size()));
        file.close();
        QVERIFY(w.openFile(file.fileName()));
        done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            auto* format = dlg->findChild<QComboBox*>("prefsQuickFormat");
            QCOMPARE(format->currentText(), "WebP");
            format->setCurrentText("OpenEXR");
            done = true;
            dlg->accept();
        });
        preferences->trigger();
        QVERIFY(done);
        QCOMPARE(quick->text(), "Exportation rapide au format OpenEXR");
        QCOMPARE(Preferences::load().quickSuffix(), "exr");
        quick->trigger();
        const auto exr = read("source-assets/source.exr");
        img::FlatImage back;
        std::string error;
        QVERIFY2(img::decodeExr({exr.begin(), exr.end()}, back, error), error.c_str());
        QVERIFY(back.format == hdr.format && back.alpha);
        for (int c = 0; c < 4; ++c) QCOMPARE(img::readSample(back.at(0), back.format.sample, c), scene[size_t(c)]);
    }

    void jpegBands()
    {
        const auto encode = [](const QImage& image, bool progressive = false) {
            QByteArray bytes;
            QBuffer buffer(&bytes);
            buffer.open(QIODevice::WriteOnly);
            QImageWriter writer(&buffer, "jpeg");
            writer.setQuality(92);
            writer.setProgressiveScanWrite(progressive);
            return writer.write(image) ? bytes : QByteArray{};
        };
        // Bords de tuiles, dernière bande incomplète et couleurs non prémultipliées.
        for (auto format : {QImage::Format_RGB32, QImage::Format_Grayscale8
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
                            , QImage::Format_CMYK8888
#endif
             }) {
            QImage source(529, 273, format);
            source.fill(QColor(48, 96, 142));
            const auto jpeg = encode(source);
            QVERIFY(!jpeg.isEmpty());
            const QImage qt = QImage::fromData(jpeg);
            QVERIFY(!qt.isNull());
            img::Document doc(11, 12);
            QCOMPARE(imageio::readJpegBands(jpeg, doc, "Fond", {}, 256), imageio::JpegRead::TooLarge);
            QCOMPARE(doc.width(), 11);
            // Un JPEG progressif : les mêmes tuiles que par Qt, et ses coefficients dans la limite de mémoire
            {
                QImage detail = source;
                for (int y = 0; y < detail.height(); ++y)
                    for (int x = 0; x < detail.bytesPerLine(); ++x) detail.scanLine(y)[x] = static_cast<uchar>(128 + 90 * std::sin(x / 37.0 + y / 11.0));
                const QByteArray scans = encode(detail, true);
                const QImage whole = QImage::fromData(scans);
                QVERIFY(!whole.isNull());
                const int channels = format == QImage::Format_RGB32 ? 4 : format == QImage::Format_Grayscale8 ? 10 : 13, inks = channels == 4 ? 3 : channels == 10 ? 1 : 4;
                QCOMPARE(imageio::readJpegBands(scans, doc, "Fond", {}, 3 * 2 * 65536 * channels + 529 * 256 * inks), imageio::JpegRead::TooLarge);
                QCOMPARE(doc.width(), 11);
                img::Document bands;
                QCOMPARE(imageio::readJpegBands(scans, bands, "Fond", {}, 64 << 20), imageio::JpegRead::Read);
                if (whole.depth() <= 32 && format != QImage::Format_Grayscale8 && whole.format() == QImage::Format_RGB32) {
                    int wrong = 0;
                    for (int y = 0; y < whole.height(); ++y)
                        for (int x = 0; x < whole.width(); ++x) {
                            const auto px = bands.layer(0).pixelAt(x, y);
                            wrong += qRgb(px.r, px.g, px.b) != whole.pixel(x, y);
                        }
                    QCOMPARE(wrong, 0);
                } else {
                    std::vector<float> values(size_t(529) * 273 * size_t(bands.color.format.channels()));
                    img::readNative(bands.layer(0).pixels, bands.color, {0, 0, 529, 273}, values.data());
                    QCOMPARE(bands.color.format.colors(), inks);
                    int wrong = 0;
                    for (int y = 0; y < 273; ++y)
                        for (int x = 0; x < 529 * inks; ++x)
                            wrong += qRound(values[size_t(y) * 529 * size_t(inks + 1) + size_t(x / inks * (inks + 1) + x % inks)] * 255) != whole.constScanLine(y)[x];
                    QCOMPARE(wrong, 0);
                }
            }
            QCOMPARE(imageio::readJpegBands(jpeg, doc, "Fond", {}, 64 << 20), imageio::JpegRead::Read);
            QCOMPARE(doc.width(), 529);
            QCOMPARE(doc.height(), 273);
            QVERIFY(doc.layer(0).background);
            if (format == QImage::Format_Grayscale8) QCOMPARE(doc.color.format.mode, img::ColorMode::Grayscale);
            for (const QPoint pt : {QPoint(0, 0), QPoint(256, 255), QPoint(528, 272)}) {
                const auto px = doc.layer(0).pixelAt(pt.x(), pt.y());
                const auto expected = qt.pixelColor(pt);
                QCOMPARE(px.a, uint8_t(255));
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
                if (qt.format() == QImage::Format_CMYK8888) {
                    QCOMPARE(doc.color.format.mode, img::ColorMode::Cmyk);
                    float ink[5]{};
                    img::readNative(doc.layer(0).pixels, doc.color, {pt.x(), pt.y(), 1, 1}, ink);
                    const auto* raw = qt.constScanLine(pt.y()) + pt.x() * 4;
                    for (int k = 0; k < 4; ++k) QCOMPARE(qRound(ink[k] * 255), int(raw[k]));
                    continue;
                }
#endif
                QCOMPARE(int(px.r), expected.red());
                QCOMPARE(int(px.g), expected.green());
                QCOMPARE(int(px.b), expected.blue());
            }
        }
        // Plus de 32 Mio une fois décodée. Le chemin par bandes n’a besoin d’aucune QImage complète.
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("bandes.jpg"));
        QImage photo(4097, 2051, QImage::Format_RGB32);
        photo.fill(QColor(52, 98, 181));
        photo.setColorSpace(QColorSpace::SRgb);
        photo.setDotsPerMeterX(11811);
        photo.setDotsPerMeterY(11811);
        const QByteArray data = encode(photo);
        QVERIFY(!data.isEmpty());
        photo = {};
        const auto save = [&](const QByteArray& bytes) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
        };
        QVERIFY(save(data));
        img::Document doc;
        QString error;
        QImage shown;
        QVERIFY2(imageio::read(path, {}, doc, error, &shown), qPrintable(error));
        QVERIFY(shown.isNull() && doc.layer(0).background);
        QCOMPARE(doc.width(), 4097);
        QCOMPARE(doc.height(), 2051);
        QVERIFY(doc.color.profile && doc.color.profile->space() == img::IccSpace::Rgb);
        QVERIFY(std::abs(doc.resolution - 300.) < 1.);
        QCOMPARE(doc.sourceJpegQuality, img::jpegFileQuality({reinterpret_cast<const uint8_t*>(data.constData()), size_t(data.size())}));
        QCOMPARE(doc.layer(0).pixelAt(0, 0), doc.layer(0).pixelAt(4096, 2050));
        // Rotation EXIF 6, un quart de tour. La lecture par Qt doit rester possible.
        const QByteArray exif = QByteArray::fromHex("ffe1002245786966000049492a0008000000010012010300010000000600000000000000");
        QVERIFY(save(data.left(2) + exif + data.mid(2)));
        QVERIFY2(imageio::read(path, {}, doc, error, &shown), qPrintable(error));
        QVERIFY(!shown.isNull());
        QCOMPARE(doc.width(), 2051);
        QCOMPARE(doc.height(), 4097);
    }

    void pngBands()
    {
        // Les mêmes documents par bandes et par Qt : un texte après les pixels rend le fichier à Qt
        QTemporaryDir dir;
        const QString fast = dir.filePath(QStringLiteral("bandes.png")), slow = dir.filePath(QStringLiteral("qt.png"));
        const auto save = [](const QString& path, const QByteArray& bytes) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
        };
        const int w = 3001, h = 2801;
        uint32_t seed = 5;
        const auto next = [&seed] { return (seed = seed * 1664525u + 1013904223u) >> 24; };
        const auto compare = [&](const QByteArray& bytes, img::ColorMode mode, img::SampleType sample) {
            const std::vector<uint8_t> file(bytes.begin(), bytes.end());
            const std::vector<uint8_t> titled = img::pngWithText(file, "Title", "Après");
            const qsizetype more = static_cast<qsizetype>(titled.size()) - bytes.size();
            QByteArray other = bytes;
            other.insert(bytes.size() - 12, QByteArray(reinterpret_cast<const char*>(titled.data()) + 33, more));
            QVERIFY(save(fast, bytes) && save(slow, other));
            img::Document a, b;
            QString error;
            QImage shown;
            QVERIFY2(imageio::read(fast, {}, a, error, &shown), qPrintable(error));
            QVERIFY(shown.isNull()); // aucune image entière
            QVERIFY2(imageio::read(slow, {}, b, error, &shown), qPrintable(error));
            QVERIFY(!shown.isNull());
            QCOMPARE(a.color.format.mode, mode);
            QCOMPARE(a.color.format.sample, sample);
            QCOMPARE(a.resolution, b.resolution);
            QVERIFY(img::encodeDocument(a) == img::encodeDocument(b));
        };
        for (const QImage::Format format : {QImage::Format_RGB32, QImage::Format_ARGB32, QImage::Format_Grayscale8, QImage::Format_Grayscale16, QImage::Format_RGBX64, QImage::Format_RGBA64}) {
            QImage image(w, h, format);
            image.fill(QColor(30, 60, 90));
            const int unit = image.depth() / 8;
            for (int y = 0; y < h; ++y) // du bruit, un aplat, un dégradé : tous les filtres
                for (int x = 0; x < 1400 * unit; ++x) image.scanLine(y)[x] = static_cast<uchar>(x < 500 * unit ? next() : (x / unit + y) / 9);
            if (format == QImage::Format_RGBX64) image = image.convertToFormat(QImage::Format_RGBA64).convertToFormat(QImage::Format_RGBX64);
            image.setDotsPerMeterX(11811);
            image.setDotsPerMeterY(11811);
            if (format == QImage::Format_ARGB32) image.setColorSpace(QColorSpace::DisplayP3);
            QByteArray bytes;
            QBuffer buffer(&bytes);
            buffer.open(QIODevice::WriteOnly);
            QVERIFY(image.save(&buffer, "PNG", 90));
            const bool gray = format == QImage::Format_Grayscale8 || format == QImage::Format_Grayscale16;
            compare(bytes, gray ? img::ColorMode::Grayscale : img::ColorMode::Rgb, unit == 8 || format == QImage::Format_Grayscale16 ? img::SampleType::U16 : img::SampleType::U8);
            if (QTest::currentTestFailed()) return;
            if (format != QImage::Format_RGB32) continue;
            // Abîmé ou coupé : jamais par bandes ; trop grand : refusé
            img::Document doc(11, 12);
            QCOMPARE(imageio::readPngBands(bytes, doc, "Fond", "Calque 0", {}, 0, 1000), imageio::PngRead::TooLarge);
            QCOMPARE(imageio::readPngBands(bytes.first(bytes.size() / 2), doc, "Fond", "Calque 0", {}, 0, 1 << 30), imageio::PngRead::UseQt);
            QByteArray bad = bytes;
            bad[bad.size() / 2] = static_cast<char>(bad[bad.size() / 2] ^ 1);
            QCOMPARE(imageio::readPngBands(bad, doc, "Fond", "Calque 0", {}, 0, 1 << 30), imageio::PngRead::UseQt);
            QCOMPARE(doc.width(), 11);
            // Un bloc eXIf : par bandes si l'image est à l'endroit, sinon par Qt, qui la tourne
            for (const char orientation : {1, 6}) {
                QByteArray exif = QByteArray::fromHex("65584966" "49492a00080000000100120103000100000001000000" "00000000");
                exif[4 + 18] = orientation;
                QByteArray size(4, 0), crc(4, 0);
                qToBigEndian<quint32>(quint32(exif.size() - 4), size.data());
                qToBigEndian<quint32>(quint32(crc32(0, reinterpret_cast<const Bytef*>(exif.constData()), uInt(exif.size()))), crc.data());
                QVERIFY(save(fast, bytes.first(33) + size + exif + crc + bytes.mid(33)));
                QString why;
                QImage seen;
                QVERIFY2(imageio::read(fast, {}, doc, why, &seen), qPrintable(why));
                QImageReader turned(fast);
                const bool upright = turned.transformation() == QImageIOHandler::TransformationNone; // Qt n'a pas toujours lu ce bloc
                QVERIFY(orientation != 1 || upright);
                QCOMPARE(seen.isNull(), upright);
                QCOMPARE(doc.width(), upright ? w : h);
            }
            // Les textes de l'en-tête
            const std::vector<uint8_t> named = img::pngWithText({bytes.begin(), bytes.end()}, "Title", "Falaise");
            QVERIFY(save(fast, QByteArray(reinterpret_cast<const char*>(named.data()), static_cast<qsizetype>(named.size()))));
            QString error;
            QStringList notes;
            QVERIFY(documentio::readImage(fast, {}, doc, error, notes));
            QCOMPARE(doc.info.title, std::string("Falaise"));
        }
        for (const img::SampleType sample : {img::SampleType::U8, img::SampleType::U16}) {
            img::FlatImage soft;
            QVERIFY(soft.allocate(w, h, {img::ColorMode::Grayscale, sample}));
            for (size_t i = 0; i < soft.px.size(); ++i) soft.px[i] = static_cast<uint8_t>(i / 5000 % 3 ? i / 777 : next());
            soft.alpha = true;
            const std::vector<uint8_t> bytes = img::encodeGrayAlphaPng(soft);
            compare(QByteArray(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size())), img::ColorMode::Grayscale, sample);
            if (QTest::currentTestFailed()) return;
        }
    }

    // Un PNG écrit par bandes : les pixels du document, dans une suite compressée valable, avec le profil, la résolution et le texte
    void writesPngByBands()
    {
        uint32_t seed = 9;
        const auto next = [&seed] { return static_cast<uint8_t>((seed = seed * 1664525u + 1013904223u) >> 24); };
        struct Case {
            int w, h;
            img::ColorMode mode;
            img::SampleType sample;
            bool alpha;
            int type; // celui de l'en-tête PNG
        };
        using img::ColorMode, img::SampleType;
        for (const Case c : {Case{700, 610, ColorMode::Rgb, SampleType::U8, false, 2}, {700, 610, ColorMode::Rgb, SampleType::U8, true, 6}, {701, 300, ColorMode::Rgb, SampleType::U16, false, 2},
                             {3000, 2500, ColorMode::Rgb, SampleType::U16, true, 6}, {700, 610, ColorMode::Grayscale, SampleType::U8, false, 0}, {700, 610, ColorMode::Grayscale, SampleType::U16, false, 0},
                             {700, 610, ColorMode::Grayscale, SampleType::U8, true, 4}, {700, 610, ColorMode::Grayscale, SampleType::U16, true, 4}, {700, 610, ColorMode::Indexed, SampleType::U8, true, 3},
                             {1, 5000, ColorMode::Rgb, SampleType::U8, false, 2}, {5000, 1, ColorMode::Rgb, SampleType::U8, true, 6}}) {
            img::Document doc(c.w, c.h);
            doc.addLayer("Fond");
            doc.layer(0).background = !c.alpha;
            std::vector<uint8_t> px(static_cast<size_t>(c.w) * c.h * 4, 255);
            for (int y = 0; y < c.h; ++y) // du bruit, un dégradé, un aplat
                for (int x = 0; x < c.w; ++x) {
                    uint8_t* p = &px[(static_cast<size_t>(y) * c.w + x) * 4];
                    for (int k = 0; k < 3; ++k) p[k] = x < c.w / 5 ? next() : x < c.w / 2 ? static_cast<uint8_t>((x * (k + 1) + y) / 9) : 77;
                    if (c.alpha && (x / 40 + y / 40) % 3 == 0) std::fill_n(p, 4, uint8_t{0});
                }
            doc.layer(0).pixels.writeRect(doc.bounds(), px.data(), c.w * 4);
            doc.color.setProfile(img::IccProfile::builtin("adobe-rgb-compat"));
            doc.resolution = 200;
            if (c.sample != SampleType::U8) QVERIFY(img::convertDepth(doc, c.sample, false, "Fond", "Fusion"));
            if (c.mode == ColorMode::Indexed) QVERIFY(img::convertToIndexed(doc, img::IndexedOptions{}, "Index", "Fond"));
            else if (c.mode != ColorMode::Rgb) QVERIFY(img::convertMode(doc, c.mode, false, "Fond"));
            QString error;
            imageio::WriteOptions options;
            options.comment = QStringLiteral("Été à la mer");
            const QByteArray bytes = imageio::write(doc, QStringLiteral("png"), options, error);
            QVERIFY2(!bytes.isEmpty(), qPrintable(error));
            QCOMPARE(int(bytes[25]), c.type);
            QByteArray packed;
            for (qsizetype at = 8; at + 12 <= bytes.size(); at += 12 + qFromBigEndian<quint32>(bytes.constData() + at))
                if (bytes.mid(at + 4, 4) == "IDAT") packed += bytes.mid(at + 8, qFromBigEndian<quint32>(bytes.constData() + at));
            const qsizetype unit = (c.type == 6 ? 4 : c.type == 2 ? 3 : c.type == 4 ? 2 : 1) * (c.sample == SampleType::U16 ? 2 : 1);
            const qsizetype size = (c.w * unit + 1) * c.h;
            char prefix[4];
            qToBigEndian(static_cast<quint32>(size), prefix);
            QCOMPARE(qUncompress(QByteArray(prefix, 4) + packed).size(), size); // somme de contrôle de zlib comprise
            QImage back;
            QVERIFY(back.loadFromData(bytes, "PNG"));
            QCOMPARE(back.size(), QSize(c.w, c.h));
            QCOMPARE(back.dotsPerMeterX(), 7874);
            if (c.type != 4) QCOMPARE(back.text(QStringLiteral("Copyright")), options.comment);
            QVERIFY(bytes.indexOf("iCCP") > 0 && (c.type == 4 || back.colorSpace().isValid())); // Qt lit un gris transparent en RVB, sans son profil gris
            img::FileTraits traits;
            traits.deep16 = traits.palette = true;
            const img::FlatImage flat = img::forFile(doc, traits);
            const bool deep = c.sample == SampleType::U16, gray = c.mode == ColorMode::Grayscale;
            back.setColorSpace({});
            back = back.convertToFormat(deep ? QImage::Format_RGBA64 : QImage::Format_RGBA8888);
            const int samples = deep ? 2 : 1, stored = gray ? 2 : 4;
            qint64 wrong = 0;
            for (int y = 0; y < c.h; ++y)
                for (int x = 0; x < c.w; ++x) {
                    const uint8_t *want = flat.px.data() + (static_cast<size_t>(y) * c.w + x) * stored * samples, *got = back.constScanLine(y) + x * 4 * samples;
                    const uint8_t *a = want + (stored - 1) * samples, *b = got + 3 * samples;
                    if (c.mode == ColorMode::Indexed && *a < 128) wrong += *b != 0; // l'entrée transparente a sa propre couleur
                    else wrong += std::memcmp(want, got, static_cast<size_t>(gray ? 1 : 3) * samples) != 0 || (c.alpha && std::memcmp(a, b, samples) != 0);
                }
            QCOMPARE(wrong, qint64(0));
        }
    }

    // Écrits au fur et à mesure ou en mémoire, les mêmes octets ; un disque plein laisse l'ancien fichier entier
    void savesByBands()
    {
        QImage noise(900, 700, QImage::Format_ARGB32);
        uint32_t seed = 3;
        for (int y = 0; y < noise.height(); ++y)
            for (int x = 0; x < noise.width(); ++x) {
                seed = seed * 1664525u + 1013904223u;
                reinterpret_cast<QRgb*>(noise.scanLine(y))[x] = (seed ^ seed >> 15) | 0xff000000u;
            }
        img::Document doc = Session::documentFromImage(noise);
        doc.color.setProfile(img::IccProfile::builtin("adobe-rgb-compat"));
        doc.addLayer("Dessus");
        doc.layer(1).pixels.fillRect({10, 20, 500, 400}, {40, 60, 80, 128});
        doc.info.title = "Falaise";
        doc.info.description = std::string(3000, 'd');
        QTemporaryDir dir;
        const auto read = [](const QString& path) {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        QString error;
        imageio::WriteOptions options;
        for (const QString suffix : {"tif", "png", "jpg", "bmp"}) {
            const QString path = dir.filePath(QStringLiteral("image.") + suffix);
            QVERIFY2(documentio::saveImage(path, doc, suffix, options, doc, error), qPrintable(error));
            const QByteArray bytes = read(path);
            QVERIFY(bytes.size() > 200000);
            if (suffix != QLatin1String("tif")) QVERIFY(bytes == documentio::encodeImage(doc, suffix, options, doc, error));
            if (suffix == QLatin1String("jpg")) { // JFIF, puis le paquet XMP, puis le profil
                QCOMPARE(bytes.mid(6, 4), QByteArray("JFIF"));
                QVERIFY(bytes.indexOf("ns.adobe.com/xap") > 0 && bytes.indexOf("ns.adobe.com/xap") < bytes.indexOf("ICC_PROFILE"));
            }
            if (suffix == QLatin1String("png")) QCOMPARE(bytes.mid(37, 4), QByteArray("iTXt"));
            img::Document back;
            QStringList notes;
            QVERIFY2(documentio::readImage(path, {}, back, error, notes), qPrintable(error));
            QCOMPARE(back.layerCount(), suffix == QLatin1String("tif") ? 2 : 1);
            if (suffix != QLatin1String("bmp")) QCOMPARE(back.info.title, std::string("Falaise"));
        }
        // BMP en gris : les octets qui complètent chaque rangée sont nuls
        img::Document gray(37, 50);
        gray.addLayer("Fond");
        gray.layer(0).pixels.fillRect({0, 0, 37, 50}, {200, 200, 200, 255});
        QVERIFY(img::convertMode(gray, img::ColorMode::Grayscale, false, "Fond"));
        for (int round = 0; round < 3; ++round) {
            const QByteArray bmp = documentio::encodeImage(gray, QStringLiteral("bmp"), options, gray, error);
            const auto first = qFromLittleEndian<quint32>(bmp.constData() + 10);
            QCOMPARE(qFromLittleEndian<quint16>(bmp.constData() + 28), quint16(8));
            QCOMPARE(bmp.size(), qsizetype(first + 40 * 50));
            for (int y = 0; y < 50; ++y) {
                QVERIFY(bmp[first + 40 * y + 36] != 0);
                QCOMPARE(bmp.mid(first + 40 * y + 37, 3), QByteArray(3, '\0'));
            }
        }
#ifdef Q_OS_LINUX
        // Aucun fichier de plus de 100 Ko : l'écriture est refusée en chemin
        Session session(img::Document(doc), {});
        const QByteArray old = "l'ancien fichier";
        for (const QString suffix : {"imagine", "tif", "png", "jpg", "psd"}) {
            const QString path = dir.filePath(QStringLiteral("ancien.") + suffix);
            {
                QFile f(path);
                QVERIFY(f.open(QIODevice::WriteOnly) && f.write(old) == old.size());
            }
            const auto before = QDir(dir.path()).entryList(QDir::Files | QDir::Hidden);
            rlimit was{};
            QCOMPARE(getrlimit(RLIMIT_FSIZE, &was), 0);
            const auto signal = std::signal(SIGXFSZ, SIG_IGN);
            rlimit small = was;
            small.rlim_cur = 100000;
            setrlimit(RLIMIT_FSIZE, &small);
            error.clear();
            const bool ok = suffix == QLatin1String("imagine") ? session.writeNative(path, error)
                          : suffix == QLatin1String("psd")     ? psdfiles::write(path, doc, error)
                                                               : documentio::saveImage(path, doc, suffix, options, doc, error);
            setrlimit(RLIMIT_FSIZE, &was);
            std::signal(SIGXFSZ, signal);
            QVERIFY2(!ok && !error.isEmpty(), qPrintable(suffix));
            QCOMPARE(read(path), old);
            QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden), before); // aucun reste
        }
#endif
    }

    // Le fichier d'échange (src/ui/scratchdisk.h) : d'anciens états d'historique passent sur le disque et servent comme avant
    void scratchHistory()
    {
        QTemporaryDir dir;
        const auto forget = qScopeGuard([] {
            for (const char* k : {"prefs/scratchDisks", "prefs/scratchLimitMb", "prefs/memoryPercent"}) QSettings().remove(QLatin1String(k));
        });
        const QString place = dir.filePath(QStringLiteral("échange"));
        QSettings().setValue(QStringLiteral("prefs/scratchDisks"), QStringList{QStringLiteral("0|/nulle/part"), QStringLiteral("1|") + place});
        MainWindow w;
        w.resize(1000, 800);
        w.show();
        QVERIFY(w.scratch() == nullptr); // un essai ou imagine-cli n'en a pas
        CanvasWidget* canvas = w.newDocument(900, 700, true);
        QPointer<Session> s = canvas->session();
        std::vector<std::vector<uint8_t>> states{img::encodeDocument(s->doc())};
        uint32_t seed = 11;
        const auto paint = [&](Session* to, const QString& label) {
            to->doc().layer(0).pixels.fillRect({0, 0, 900, 700}, {uint8_t(seed), uint8_t(seed >> 8), 40, 255});
            for (int tx = 0; tx < 3; ++tx)
                for (uint8_t* p : {to->doc().layer(0).pixels.writable(tx, 0).at(0, 0)})
                    for (int i = 0; i < img::kTile * img::kTile * 4; ++i) {
                        seed = seed * 1664525u + 1013904223u;
                        p[i] = i % 4 == 3 ? 255 : uint8_t(seed >> 24);
                    }
            to->commit(label);
        };
        const auto add = [&] {
            paint(s, QStringLiteral("Trait"));
            states.push_back(img::encodeDocument(s->doc()));
        };
        for (int i = 0; i < 8; ++i) add();
        const auto away = [&](Session* of, int i) {
            int n = 0;
            for (const auto& [k, t] : of->history().layersAt(i)->front().pixels.tiles()) n += t->away != nullptr;
            return n;
        };
        startTestScratch(w);
        ScratchDisk& disk = *w.scratch();
        const auto settle = [&] { QTRY_VERIFY_WITH_TIMEOUT(!disk.working(), 20000); };
        // Sous le plafond, rien ne change
        uint64_t held = 1000;
        disk.measure = [&] { return img::MemorySample{100000, 90000, held}; };
        disk.setCeiling(2000);
        QTest::qWait(250);
        settle();
        QVERIFY(disk.stats().moved == 0 && !QFileInfo::exists(place));
        // Au-dessus : les états passés partent, le document et ses pixels non
        held = 1u << 30;
        disk.setCeiling(1u << 20);
        settle();
        QVERIFY(disk.stats().moved > 7 * 3 * 262144 && disk.stats().refusals == 0 && disk.stats().used > 0);
#ifndef Q_OS_WIN
        QVERIFY(QFileInfo::exists(place) && QDir(place).isEmpty(QDir::Files | QDir::Hidden | QDir::System));
#endif
        QVERIFY(away(s, 4) >= 3 && away(s, 8) == 0);
        const auto shows = [&](int i) { return s->history().index() == i && img::encodeDocument(s->doc()) == states[size_t(i)]; };
        QVERIFY(shows(8));
        // Annuler, Rétablir, un clic dans l'Historique, un instantané
        s->undo();
        QVERIFY(shows(7));
        s->redo();
        QVERIFY(shows(8));
        settle();
        s->jumpTo(2);
        QVERIFY(shows(2));
        settle();
        QVERIFY(away(s, 8) >= 3);
        s->jumpTo(8);
        QVERIFY(shows(8));
        settle();
        QVERIFY(s->selectSnapshot(0));
        QVERIFY(img::encodeDocument(s->doc()) == states[0]);
        s->undo();
        settle();
        // La Forme d'historique lit un état parti, et Remplir › Historique
        QVERIFY(s->setHistorySource(3) && away(s, 3) >= 3);
        const auto wanted = s->history().stateId(3);
        w.setTool(Tool::HistoryBrush);
        w.tools().historyBrush.size = 20;
        w.tools().historyBrush.hardness = 1;
        const QPoint at = canvas->fromDoc(QPointF(100, 100)).toPoint();
        const auto now = s->doc().layer(0).pixels.pixel(100, 100);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at);
        QVERIFY(s->history().stateId(3) == wanted && away(s, 3) == 0);
        const auto then = s->history().layersAt(3)->front().pixels.pixel(100, 100);
        QVERIFY(!(then == now) && s->doc().layer(0).pixels.pixel(100, 100) == then);
        s->undo();
        settle();
        QVERIFY(away(s, 3) >= 3);
        QVERIFY(s->fillHistory({}, QStringLiteral("Remplir")).isEmpty());
        QVERIFY(img::encodeDocument(s->doc()).size() == states[3].size() && s->doc().layer(0).pixels.pixel(300, 200) == s->history().layersAt(3)->front().pixels.pixel(300, 200));
        s->undo();
        // Atténuer reprend l'état d'avant, même parti
        paint(s, QStringLiteral("Trait"));
        settle();
        QTRY_VERIFY(away(s, 8) >= 3);
        // Un geste en cours : rien ne part avant qu'il finisse
        w.setTool(Tool::Brush);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at);
        QTest::mouseMove(canvas, at + QPoint(40, 5));
        QVERIFY(canvas->isStroking());
        const auto before = disk.stats().moved;
        disk.setCeiling(1u << 20);
        QTest::qWait(500);
        QVERIFY(canvas->isStroking() && disk.stats().moved == before);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at + QPoint(40, 5));
        settle();
        QVERIFY(disk.stats().moved > before);
#ifndef Q_OS_WIN
        // Une tuile altérée sur le disque : l'état est refusé et le dit, le document ne change pas
        {
            const auto doc = img::encodeDocument(s->doc());
            const int index = s->history().index();
            QSignalSpy refused(s, &Session::refused);
            for (const auto& [k, t] : s->history().layersAt(5)->front().pixels.tiles())
                if (t->away && t->away->extent.size > 100000) {
                    const char bad[4]{};
                    QCOMPARE(pwrite(int(t->away->file->handle()), bad, 4, off_t(t->away->extent.at + 500)), ssize_t(4));
                    break;
                }
            s->jumpTo(5);
            QVERIFY(refused.size() == 1 && s->history().index() == index && img::encodeDocument(s->doc()) == doc);
            QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("disque de travail")));
            s->jumpTo(4);
            QVERIFY(shows(4));
            s->jumpTo(index);
            QVERIFY(img::encodeDocument(s->doc()) == doc && refused.size() == 1);
        }
#endif
        settle();
        // Fermer un document pendant que ses états partent, puis la fenêtre pendant ceux d'un autre
        {
            const auto untilBusy = [&] { // juste après le départ d'une écriture
                QEventLoop loop;
                disk.measure = [&] {
                    QTimer::singleShot(0, &loop, [&] {
                        if (disk.busy()) loop.quit();
                    });
                    return img::MemorySample{1u << 30, 1u << 29, held};
                };
                QTimer::singleShot(20000, &loop, &QEventLoop::quit);
                disk.setCeiling(1u << 20);
                loop.exec();
                disk.measure = [held] { return img::MemorySample{1u << 30, 1u << 29, held}; };
                return disk.busy();
            };
            CanvasWidget* other = w.newDocument(900, 700, true);
            QPointer<Session> o = other->session();
            for (int i = 0; i < 20; ++i) paint(o, QStringLiteral("Trait"));
            QVERIFY(untilBusy());
            w.dropDocuments();
            QTRY_VERIFY(!o && !s);
            settle();
            CanvasWidget* last = w.newDocument(900, 700, true);
            for (int i = 0; i < 20; ++i) paint(last->session(), QStringLiteral("Trait"));
            QVERIFY(untilBusy());
        }
    }

#ifdef Q_OS_UNIX
    // Le disque refuse (plein, taille permise atteinte, dossier impossible) : tout reste en mémoire, un seul message
    void scratchRefused()
    {
        QTemporaryDir dir;
        const auto forget = qScopeGuard([] {
            for (const char* k : {"prefs/scratchDisks", "prefs/scratchLimitMb"}) QSettings().remove(QLatin1String(k));
        });
        const auto refusal = [&](const QStringList& places, int limitMb, bool full) {
            QStringList disks;
            for (const QString& p : places) disks << QStringLiteral("1|") + p;
            QSettings().setValue(QStringLiteral("prefs/scratchDisks"), disks);
            QSettings().setValue(QStringLiteral("prefs/scratchLimitMb"), limitMb);
            MainWindow w;
            CanvasWidget* canvas = w.newDocument(700, 500, true);
            Session* s = canvas->session();
            std::vector<std::vector<uint8_t>> states{img::encodeDocument(s->doc())};
            uint32_t seed = 5;
            for (int i = 0; i < 6; ++i) {
                for (int tx = 0; tx < 2; ++tx)
                    for (uint8_t& v : s->doc().layer(0).pixels.writable(tx, 0).px) v = uint8_t((seed = seed * 1664525u + 1013904223u) >> 24) | 128;
                s->commit(QStringLiteral("Trait"));
                states.push_back(img::encodeDocument(s->doc()));
            }
            rlimit was{};
            getrlimit(RLIMIT_FSIZE, &was);
            const auto signal = std::signal(SIGXFSZ, SIG_IGN);
            const auto back = qScopeGuard([&] {
                setrlimit(RLIMIT_FSIZE, &was);
                std::signal(SIGXFSZ, signal);
            });
            if (full) {
                rlimit small = was;
                small.rlim_cur = 600000;
                setrlimit(RLIMIT_FSIZE, &small);
            }
            startTestScratch(w);
            ScratchDisk& disk = *w.scratch();
            disk.measure = [] { return img::MemorySample{1u << 30, 1u << 29, 1u << 30}; };
            disk.setCeiling(1u << 20);
            QTRY_COMPARE_WITH_TIMEOUT(disk.stats().refusals, 1, 10000);
            QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("restent en mémoire")));
            QTest::qWait(1500); // un nouvel essai a eu lieu : pas de second message
            QCOMPARE(disk.stats().refusals, 1);
            QVERIFY(disk.stats().written < 6);
            for (int i = 6; i-- > 0;) {
                s->undo();
                QVERIFY(img::encodeDocument(s->doc()) == states[size_t(i)]);
            }
        };
        refusal({dir.filePath(QStringLiteral("a"))}, 0, true);
        refusal({dir.filePath(QStringLiteral("b"))}, 1, false);
        QFile f(dir.filePath(QStringLiteral("fichier")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        const QString never = f.fileName() + QStringLiteral("/dedans");
        refusal({never}, 0, false);
        refusal({never, dir.filePath(QStringLiteral("c"))}, 1, false); // le second se remplit à son tour : un seul message
        // Le premier disque est impossible : le second sert, sans message. Sélections et objets dynamiques partent aussi
        QSettings().setValue(QStringLiteral("prefs/scratchLimitMb"), 0);
        QSettings().setValue(QStringLiteral("prefs/scratchDisks"), QStringList{QStringLiteral("1|") + never, QStringLiteral("1|") + dir.filePath(QStringLiteral("d"))});
        MainWindow w;
        Session* s = w.newDocument(700, 500, true)->session();
        std::vector<std::vector<uint8_t>> states{img::encodeDocument(s->doc())};
        const auto step = [&](const QString& label) {
            s->commit(label);
            states.push_back(img::encodeDocument(s->doc()));
        };
        uint32_t seed = 5;
        for (int tx = 0; tx < 2; ++tx)
            for (uint8_t& v : s->doc().layer(0).pixels.writable(tx, 0).px) v = uint8_t((seed = seed * 1664525u + 1013904223u) >> 24) | 128;
        step(QStringLiteral("Trait"));
        QVERIFY(img::convertToSmartObject(s->doc()));
        step(QStringLiteral("Convertir"));
        s->doc().layer(0).smart.reset();
        s->doc().layer(0).pixels.clear();
        step(QStringLiteral("Vider"));
        startTestScratch(w);
        ScratchDisk& disk = *w.scratch();
        disk.measure = [] { return img::MemorySample{1u << 30, 1u << 29, 1u << 30}; };
        disk.setCeiling(1u << 20);
        const auto contentsAway = [&] {
            int n = 0;
            for (const auto& [k, t] : s->history().layersAt(2)->front().smart->contents->layer(0).pixels.tiles()) n += t->away != nullptr;
            return n;
        };
        QTRY_VERIFY_WITH_TIMEOUT(contentsAway() >= 2, 10000);
        QVERIFY(disk.stats().refusals == 0 && QFileInfo::exists(dir.filePath(QStringLiteral("d"))));
        for (int i = 3; i-- > 0;) {
            s->undo();
            QVERIFY(img::encodeDocument(s->doc()) == states[size_t(i)]);
        }
    }
#endif

    // Préférences › Performances et Disques de travail : les réglages de PhotoCraft et ses valeurs de départ
    void scratchPreferences()
    {
        const auto forget = qScopeGuard([] {
            for (const char* k : {"prefs/scratchDisks", "prefs/scratchLimitMb", "prefs/memoryPercent"}) QSettings().remove(QLatin1String(k));
        });
        // Un ordinateur dont on ne sait rien : la table montre les dossiers seuls
        const auto survey = std::exchange(ScratchTable::survey, [](const auto&, const auto&) { return img::DriveSurvey{}; });
        const auto restore = qScopeGuard([&] { ScratchTable::survey = survey; });
        MainWindow w;
        const auto with = [&](const char* page, const std::function<void(QDialog*)>& work) {
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                work(dlg);
                dlg->accept();
            });
            w.command(QLatin1String(page))->trigger();
        };
        QVERIFY(!ScratchDisk::systemFolder().isEmpty());
        QCOMPARE(ScratchDisk::foldersOf(Preferences::load()), QStringList{ScratchDisk::systemFolder()});
        with("edit.preferences.scratchDisks", [](QDialog* dlg) {
            auto* disks = dlg->findChild<ScratchTable*>();
            QVERIFY(disks && disks->isVisible());
            QCOMPARE(disks->topLevelItemCount(), 1);
            disks->topLevelItem(0)->setCheckState(ScratchTable::Active, Qt::Unchecked);
            QCOMPARE(disks->topLevelItem(0)->checkState(ScratchTable::Active), Qt::Checked); // il en faut un
            auto* limit = dlg->findChild<QSpinBox*>(QStringLiteral("scratchLimit"));
            QCOMPARE(limit->value(), 0);
            limit->setValue(4096);
            auto* memory = dlg->findChild<MemoryUsage*>();
            QVERIFY(memory && memory->percent() == 70);
            dlg->findChild<QSlider*>(QStringLiteral("prefsMemoryBar"))->setValue(40);
        });
        Preferences p = Preferences::load();
        QVERIFY(p.memoryPercent == 40 && p.scratchLimitMb == 4096 && p.scratchFolders == Preferences().scratchFolders);
        p.scratchFolders.append({QStringLiteral("/data/échange"), true});
        QCOMPARE(ScratchDisk::foldersOf(p), (QStringList{ScratchDisk::systemFolder(), QStringLiteral("/data/échange")}));
        p.save();
        MainWindow again;
        QTimer::singleShot(0, &again, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* disks = dlg->findChild<ScratchTable*>();
            QCOMPARE(disks->topLevelItemCount(), 2);
            disks->setCurrentItem(disks->topLevelItem(1));
            dlg->findChild<QToolButton*>(QStringLiteral("scratchUp"))->click();
            QVERIFY(disks->currentItem() == disks->topLevelItem(0) && disks->topLevelItem(0)->text(ScratchTable::Disk) == QStringLiteral("/data/échange"));
            disks->topLevelItem(1)->setCheckState(ScratchTable::Active, Qt::Unchecked);
            dlg->accept();
        });
        again.command(QStringLiteral("edit.preferences.scratchDisks"))->trigger();
        const Preferences q = Preferences::load();
        QVERIFY(q.scratchFolders == (QList<Preferences::ScratchFolder>{{QStringLiteral("/data/échange"), true}, {Preferences::kSystemTemp, false}}));
        QCOMPARE(ScratchDisk::foldersOf(q), QStringList{QStringLiteral("/data/échange")});
        // La même liste seule, qu'ouvre Ctrl+Alt au lancement (PhotoCraft #25984) : OK la garde, Annuler non
        const auto alone = [&](bool ok) {
            QTimer::singleShot(0, &again, [&, ok] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto closed = qScopeGuard([dlg, ok] { ok ? dlg->accept() : dlg->reject(); });
                QCOMPARE(dlg->objectName(), QStringLiteral("scratchDiskPreferences"));
                auto* disks = dlg->findChild<ScratchTable*>();
                QCOMPARE(disks->topLevelItemCount(), 2);
                disks->topLevelItem(1)->setCheckState(ScratchTable::Active, Qt::Checked);
                if (const QString to = qEnvironmentVariable("IMAGINE_CAPTURES"); !to.isEmpty()) dlg->grab().save(to + QStringLiteral("/disques-lancement.png"));
            });
            again.askScratchDisks();
        };
        alone(false);
        QCOMPARE(Preferences::load().scratchFolders, q.scratchFolders);
        alone(true);
        QCOMPARE(Preferences::load().scratchFolders, (QList<Preferences::ScratchFolder>{{QStringLiteral("/data/échange"), true}, {Preferences::kSystemTemp, true}}));
        QVERIFY(launchkeys::supported(QStringLiteral("xcb"), false) && launchkeys::supported(QStringLiteral("windows"), false));
        QVERIFY(!launchkeys::supported(QStringLiteral("xcb"), true) && !launchkeys::supported(QStringLiteral("wayland"), true));
        QVERIFY(!launchkeys::ctrlAltHeld()); // la plateforme des essais n'en sait rien
        QVERIFY(!launchkeys::resetHeld());
    }

    // Au démarrage, seule une réponse Oui, sans autre instance, autorise la remise à zéro (PhotoCraft #29434).
    void resetPreferencesAtStartup()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        using Session = launchkeys::PreferencesSession;
        using Result = Session::Result;
        // Comme au lancement d'Imagine, QSettings a besoin d'une organisation pour écrire sans erreur.
        const QString organization = QCoreApplication::organizationName();
        QCoreApplication::setOrganizationName(QStringLiteral("ImagineTests"));
        const auto restore = qScopeGuard([&] { QCoreApplication::setOrganizationName(organization); });
        QSettings settings;
        const auto clean = qScopeGuard([&] { settings.clear(); });
        settings.clear();
        settings.setValue(QStringLiteral("prefs/historyStates"), 12);
        settings.setValue(QStringLiteral("prefs/largeTabs"), false);
        settings.setValue(QStringLiteral("files/recent"), QStringList{QStringLiteral("photo.png")});
        settings.setValue(QStringLiteral("curves/presets"), QStringLiteral("Portrait"));
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
        {
            Session first(dir.path()), second(dir.path());
            QCOMPARE(first.start(false), Result::Ready);
            QCOMPARE(second.start(false), Result::Ready);
            Session refused(dir.path());
            QCOMPARE(refused.start(true), Result::Busy);
        }
        for (bool yes : {false, true}) {
            Session launch(dir.path());
            bool asked = false;
            QObject question;
            QTimer::singleShot(0, &question, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                auto close = qScopeGuard([&] { box->reject(); });
                QCOMPARE(box->objectName(), QStringLiteral("resetOnStartupConfirm"));
                QCOMPARE(box->defaultButton(), box->button(QMessageBox::No));
                QCOMPARE(settings.value(QStringLiteral("prefs/historyStates")).toInt(), 12);
                asked = true;
                box->button(yes ? QMessageBox::Yes : QMessageBox::No)->click();
                close.dismiss();
            });
            QCOMPARE(launch.start(true), yes ? Result::Reset : Result::Ready);
            QVERIFY(asked);
            settings.sync();
            QCOMPARE(settings.contains(QStringLiteral("prefs/historyStates")), !yes);
            QCOMPARE(Preferences::load().largeTabs, yes);
            QCOMPARE(settings.value(QStringLiteral("files/recent")).toStringList(), QStringList{QStringLiteral("photo.png")});
            QCOMPARE(settings.value(QStringLiteral("curves/presets")).toString(), QStringLiteral("Portrait"));
            Session refused(dir.path());
            QCOMPARE(refused.start(true), Result::Busy);
        }
    }

    void resetPreferencesArguments()
    {
        QTemporaryDir home;
        QVERIFY(home.isValid());
        auto env = QProcessEnvironment::systemEnvironment();
        for (const char* key : {"HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME"}) env.insert(QLatin1String(key), home.path());
        for (const QString& option : {QStringLiteral("--control"), QStringLiteral("--capture"), QStringLiteral("--droplet")}) {
            QProcess p;
            p.setProcessEnvironment(env);
            p.setWorkingDirectory(home.path());
            p.start(QStringLiteral(IMAGINE_PROGRAM), {QStringLiteral("--reset-preferences"), option, QStringLiteral("0")});
            QVERIFY(p.waitForFinished(15000));
            QCOMPARE(p.exitCode(), 2);
            const auto error = p.readAllStandardError();
            QVERIFY2(error.contains("--reset-preferences") && error.contains(option.toUtf8()), error.constData());
        }
    }

    // La table des disques de l'ordinateur (PhotoCraft #25980)
    void scratchDrives()
    {
        using Folders = QList<Preferences::ScratchFolder>;
        const QString temp = Preferences::kSystemTemp, c = QStringLiteral("/c"), d = QStringLiteral("/d"), e = QStringLiteral("/e");
        const auto own = [](const QString& root) { return root + QStringLiteral("/Imagine Scratch"); };
        QStringList gone;
        bool tempOnStartup = true;
        const auto survey = std::exchange(ScratchTable::survey, [&](const auto&, const std::vector<std::filesystem::path>& stored) {
            constexpr uint64_t gb = 1u << 30;
            img::DriveSurvey out{{{"/c", 10 * gb + gb / 2, true, tempOnStartup}, {"/d", 875 * gb, false, false}, {"/e", 3 * gb, false, false}}, {}};
            for (const auto& p : stored) out.missing.push_back(gone.contains(QString::fromStdU16String(p.generic_u16string())));
            return out;
        });
        const auto restore = qScopeGuard([&] { ScratchTable::survey = survey; });
        const auto row = [](const ScratchTable& t, const QString& name) {
            for (int i = 0; i < t.topLevelItemCount(); ++i)
                if (QDir::fromNativeSeparators(t.topLevelItem(i)->text(ScratchTable::Disk)) == name) return t.topLevelItem(i);
            return static_cast<QTreeWidgetItem*>(nullptr);
        };
        const auto order = [](const ScratchTable& t) {
            QStringList out;
            for (int i = 0; i < t.topLevelItemCount(); ++i) out << QDir::fromNativeSeparators(t.topLevelItem(i)->text(ScratchTable::Disk));
            return out;
        };
        const auto on = [&](const ScratchTable& t, const QString& name) { return row(t, name)->checkState(ScratchTable::Active) == Qt::Checked; };
        const auto tick = [&](ScratchTable& t, const QString& name) {
            t.resize(600, 260);
            t.show();
            const QRect cell = t.visualRect(t.model()->index(t.indexOfTopLevelItem(row(t, name)), ScratchTable::Active));
            QStyleOptionViewItem o;
            o.initFrom(&t);
            o.rect = cell;
            o.features = QStyleOptionViewItem::HasCheckIndicator;
            QTest::mouseClick(t.viewport(), Qt::LeftButton, {}, t.style()->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &o, &t).center());
        };
        const auto active = [](const ScratchTable& t) {
            QStringList out;
            for (const auto& f : t.folders())
                if (f.on) out << f.path;
            return out;
        };

        { // les réglages de départ : tous les disques, celui du système coché
            ScratchTable t(Preferences().scratchFolders);
            QCOMPARE(order(t), (QStringList{c, d, e}));
            QVERIFY(on(t, c) && !on(t, d) && !on(t, e));
            QCOMPARE(t.headerItem()->text(ScratchTable::Free), QStringLiteral("Espace disponible"));
            QCOMPARE(row(t, c)->text(ScratchTable::Free), QLocale().toString(10.5, 'f', 2) + QStringLiteral(" Go"));
            QCOMPARE(row(t, c)->text(ScratchTable::Information), QStringLiteral("Démarrage"));
            QVERIFY(row(t, d)->text(ScratchTable::Information).isEmpty() && row(t, e)->text(ScratchTable::Rank) == QStringLiteral("3"));
            QCOMPARE(t.folders(), Preferences().scratchFolders); // rien n'a changé : rien ne s'ajoute
            tick(t, c);
            QVERIFY(on(t, c)); // il en faut un
            tick(t, d);
            QCOMPARE(active(t), (QStringList{temp, own(d)}));
            if (const QString to = qEnvironmentVariable("IMAGINE_CAPTURES"); !to.isEmpty()) t.grab().save(to + QStringLiteral("/disques.png"));
            // La case d'un disque décoché se voit
            const QImage cell = t.viewport()->grab(t.visualRect(t.model()->index(2, ScratchTable::Active))).toImage();
            const QColor back = t.palette().color(QPalette::Base);
            int marks = 0;
            for (int y = 0; y < cell.height(); ++y)
                for (int x = 0; x < cell.width(); ++x) marks += std::abs(cell.pixelColor(x, y).lightness() - back.lightness()) > 60;
            QVERIFY2(marks > 20, qPrintable(QString::number(marks)));
            // Le disque choisi monte ; décoché, il garde sa ligne, puis la perd à la prochaine ouverture
            t.setCurrentItem(row(t, e));
            tick(t, e);
            t.move(-1);
            t.move(-1);
            t.move(-1);
            QCOMPARE(order(t), (QStringList{e, c, d}));
            QCOMPARE(active(t), (QStringList{own(e), temp, own(d)}));
            QCOMPARE(ScratchTable(t.folders()).folders(), t.folders());
            tick(t, e);
            QCOMPARE(order(t), (QStringList{e, c, d}));
            QCOMPARE(order(ScratchTable(t.folders())), (QStringList{c, d, e}));
        }
        { // les disques cochés d'abord, dans leur ordre ; « Démarrage » dit ce qui servait à l'ouverture
            ScratchTable t(Folders{{temp, false}, {own(e), true}, {own(d), true}});
            QCOMPARE(order(t), (QStringList{e, d, c}));
            tick(t, c);
            QVERIFY(on(t, c) && row(t, c)->text(ScratchTable::Information).isEmpty());
        }
        { // un disque absent est gardé sans être montré, et sert après les autres
            gone = {own(QStringLiteral("/gone"))};
            ScratchTable t(Folders{{gone[0], true}, {temp, true}});
            QCOMPARE(order(t), (QStringList{c, d, e}));
            tick(t, c);
            QVERIFY(on(t, c)); // le disque absent ne compte pas
            tick(t, d);
            QCOMPARE(active(t), (QStringList{temp, own(d), gone[0]}));
            gone.clear();
        }
        { // un dossier de l'utilisateur garde sa place dans l'ordre
            ScratchTable t(Folders{{QStringLiteral("/mine"), true}, {temp, true}});
            QCOMPARE(order(t), (QStringList{QStringLiteral("/mine"), c, d, e}));
            t.setCurrentItem(t.topLevelItem(0));
            t.move(1);
            QCOMPARE(active(t), (QStringList{temp, QStringLiteral("/mine")}));
            t.add(QStringLiteral("/autre"));
            QCOMPARE(active(t), (QStringList{temp, QStringLiteral("/mine"), QStringLiteral("/autre")}));
        }
        { // deux entrées pour un disque : décoché, il l'est des deux
            ScratchTable t(Folders{{d, true}, {temp, true}, {own(d), true}});
            QCOMPARE(order(t), (QStringList{d, c, own(d), e}));
            tick(t, d);
            QCOMPARE(active(t), QStringList{temp});
            ScratchTable only(Folders{{d, true}, {own(d), true}});
            tick(only, d);
            QCOMPARE(active(only), (QStringList{d, own(d)}));
        }
        { // le dossier temporaire est ailleurs : le disque du système a le sien
            tempOnStartup = false;
            ScratchTable t(Folders{{own(d), true}});
            tick(t, c);
            QCOMPARE(active(t), (QStringList{own(d), own(c)}));
        }
    }

    // Copies de secours (src/ui/recovery.h) : le dossier, ses verrous, ce qui se relit et ce qui reste
    void recoveryStore()
    {
        QTemporaryDir dir;
        const QString place = dir.filePath(QStringLiteral("état/Recovery"));
        const auto names = [&](const QString& pattern) { return QDir(place).entryList({pattern}, QDir::Files | QDir::Hidden, QDir::Name); };
        img::Document doc(300, 200);
        doc.addLayer("Fond");
        doc.layer(0).pixels.fillRect({0, 0, 300, 200}, {200, 10, 20, 255});
        img::Document back;
        QString error;
        auto first = std::make_unique<RecoveryStore>(place);
        QVERIFY(first->claim().empty() && !QFileInfo::exists(place)); // rien n'est créé pour lire
        const QString a = first->newKey(), b = first->newKey();
        QVERIFY(a != b && RecoveryStore(place).newKey() != a);
        QVERIFY2(first->write(a, doc, {QStringLiteral("Été.psd"), QStringLiteral("/tmp/Été.psd"), 1234, 5678, 100, true}, error), qPrintable(error));
        QVERIFY2(first->write(b, doc, {QStringLiteral("Sans titre 1"), {}, -1, 0, 200, false}, error), qPrintable(error));
#ifdef Q_OS_UNIX
        // À l'utilisateur seul
        const auto mode = [](const QString& path) { return QFileInfo(path).permissions() & QFileDevice::Permissions(0x0077); };
        QCOMPARE(mode(place), QFileDevice::Permissions());
        for (const QString& f : names(QStringLiteral("*"))) QVERIFY2(!mode(place + QLatin1Char('/') + f), qPrintable(f));
#endif
        // Un autre programme ne prend pas celles d'un programme ouvert
        RecoveryStore other(place);
        QVERIFY(other.claim().empty());
        first.reset(); // disparu
        auto left = other.claim();
        QCOMPARE(left.size(), size_t(2));
        QCOMPARE(left[0].key, b); // la plus récente d'abord
        QCOMPARE(left[1].info.name, QStringLiteral("Été.psd"));
        QCOMPARE(left[1].info.path, QStringLiteral("/tmp/Été.psd"));
        QVERIFY(left[1].info.size == 1234 && left[1].info.modified == 5678 && left[1].info.upright && left[0].info.size == -1);
        QVERIFY(other.read(a, back, error));
        QCOMPARE(back.layer(0).pixels.pixel(5, 5), (img::Rgba8{200, 10, 20, 255}));
        QVERIFY(RecoveryStore(place).claim().empty()); // reprises
        QCOMPARE(names(QStringLiteral("*.imagine")).size(), 2); // les relire ne les enlève pas
        other.discard(b);
        QCOMPARE(names(QStringLiteral("*.imagine")), QStringList{a + QStringLiteral(".imagine")});
        QCOMPARE(names(QStringLiteral("*")), (QStringList{a + QStringLiteral(".imagine"), a + QStringLiteral(".lock")}));
        // Une copie illisible reste, et celle qui a perdu sa description se relit sans fichier
        const QString bad = place + QStringLiteral("/doc-mal-1.imagine"), alone = place + QStringLiteral("/doc-seul-1.imagine");
        QVERIFY(writeText(bad, "pas un document"));
        const auto whole = [&](const QString& path) { // une copie de l'ancien format
            const auto bytes = img::encodeDocument(doc);
            return writeText(path, QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size())));
        };
        QVERIFY(whole(alone));
        QVERIFY(writeText(place + QStringLiteral("/doc-seul-1.json"), "{coupé"));
        const QString former = place + QStringLiteral("/doc-ancien-1");
        QVERIFY(whole(former + QStringLiteral(".imagine")));
        QVERIFY(writeText(former + QStringLiteral(".json"), R"({"name":"Été.psd","path":"/tmp/Été.psd","size":12,"modified":34,"saved":56,"upright":true})"));
        // Les restes d'une écriture coupée s'en vont après un jour ; pas les récents, ni les copies, ni les fichiers inconnus
        const QStringList old{QStringLiteral("doc-x-1.imagine.AbCd12"), QStringLiteral("doc-x-2.json"), QStringLiteral("doc-x-3.lock"), QStringLiteral("note.txt")};
        for (const QString& f : old) {
            QVERIFY(writeText(place + QLatin1Char('/') + f, "x"));
            QFile at(place + QLatin1Char('/') + f);
            QVERIFY(at.open(QIODevice::ReadWrite) && at.setFileTime(QDateTime::currentDateTime().addDays(-2), QFileDevice::FileModificationTime));
        }
        QVERIFY(writeText(place + QStringLiteral("/doc-y-1.imagine.AbCd12"), "x"));
        {
            RecoveryStore next(place);
            left = next.claim();
            QCOMPARE(left.size(), size_t(3));
            for (const auto& e : left) {
                const bool good = next.read(e.key, back, error), old = e.key == QLatin1String("doc-ancien-1");
                QCOMPARE(good, old || e.key == QLatin1String("doc-seul-1"));
                QCOMPARE(e.info.path, old ? QStringLiteral("/tmp/Été.psd") : QString());
                if (good && !old) QCOMPARE(e.info.name, QStringLiteral("Document récupéré"));
                if (!old) continue;
                QVERIFY(e.info.name == QStringLiteral("Été.psd") && e.info.size == 12 && e.info.modified == 34 && e.info.saved == 56 && e.info.upright);
                // Refaite, elle prend le nouveau format ; la suivante n'écrit que ce qui change
                img::CopyStats stats;
                QVERIFY2(next.write(e.key, back, e.info, error, &stats), qPrintable(error));
                QVERIFY(stats.written > 0 && !QFileInfo::exists(former + QStringLiteral(".json")));
                back.layer(0).pixels.fillRect({0, 0, 50, 50}, {1, 2, 3, 255});
                QVERIFY(next.write(e.key, back, e.info, error, &stats) && stats.written == 1);
                QVERIFY(next.write(e.key, back, e.info, error, &stats) && stats.written == 0);
                img::Document again;
                QVERIFY(next.read(e.key, again, error) && again.layer(0).pixels.pixel(5, 5) == (img::Rgba8{1, 2, 3, 255}));
                next.release(e.key);
                RecoveryStore after(place);
                const auto third = after.claim();
                QVERIFY(third.size() == 1 && third[0].info.path == e.info.path && third[0].info.upright);
                after.discard(e.key);
            }
        }
        for (const QString& f : old) QCOMPARE(QFileInfo::exists(place + QLatin1Char('/') + f), f == QLatin1String("note.txt"));
        // Une copie qui a fait planter deux lancements de suite est laissée de côté au troisième, puis essayée de nouveau
        QVERIFY(other.attempt(a) && other.attempt(a) && !other.attempt(a) && other.attempt(a));
        QVERIFY(QFileInfo::exists(other.copyPath(a)));
        other.survived(a);
        QVERIFY(other.attempt(a) && other.attempt(a));
        other.survived(a);
        QVERIFY(names(QStringLiteral("*.try")).isEmpty());
        QVERIFY(QFileInfo::exists(bad) && QFileInfo::exists(alone) && QFileInfo::exists(place + QStringLiteral("/doc-y-1.imagine.AbCd12")));
#ifdef Q_OS_LINUX
        // Disque plein : l'ancienne copie reste entière
        const QString copy = other.copyPath(a);
        const qint64 before = QFileInfo(copy).size();
        img::Document big(900, 700);
        big.addLayer("Bruit");
        for (int y = 0; y < 700; ++y)
            for (int x = 0; x < 900; ++x) {
                const uint32_t v = (uint32_t(x) * 2654435761u) ^ (uint32_t(y) * 1664525u);
                big.layer(0).pixels.writable(x / img::kTile, y / img::kTile).at(x % img::kTile, y % img::kTile)[0] = uint8_t(v >> 13);
            }
        rlimit was{};
        QCOMPARE(getrlimit(RLIMIT_FSIZE, &was), 0);
        const auto signal = std::signal(SIGXFSZ, SIG_IGN);
        rlimit small = was;
        small.rlim_cur = 20000;
        setrlimit(RLIMIT_FSIZE, &small);
        error.clear();
        const bool ok = other.write(a, big, {}, error);
        setrlimit(RLIMIT_FSIZE, &was);
        std::signal(SIGXFSZ, signal);
        QVERIFY(!ok && !error.isEmpty());
        img::Document kept;
        QCOMPARE(QFileInfo(copy).size(), before);
        QVERIFY(Session::readNative(copy, kept, error) && img::encodeDocument(kept) == img::encodeDocument(doc));
        // Le dossier disparaît : la copie suivante le refait, et le tient de nouveau
        QVERIFY(QDir(place).removeRecursively());
        QVERIFY2(other.write(a, doc, {}, error), qPrintable(error));
        QVERIFY(RecoveryStore(place).claim().empty());
#endif
    }

    // Les documents ouverts : quand la copie part, ce qu'elle contient, quand elle s'en va
    void recoveryCopies()
    {
        QTemporaryDir dir;
        const QString place = dir.filePath(QStringLiteral("Recovery")), file = dir.filePath(QStringLiteral("photo.imagine"));
        const auto copies = [&] { return QDir(place).entryInfoList({QStringLiteral("*.imagine")}, QDir::Files, QDir::Name); };
        const auto read = [](const QString& path) {
            img::Document d;
            QString error;
            return Session::readNative(path, d, error) ? std::optional(d) : std::nullopt;
        };
        const img::Rgba8 red{255, 0, 0, 255}, blue{0, 0, 255, 255};
        QByteArray original;
        QString key, name;
        {
            MainWindow w;
            w.resize(1000, 800);
            w.show();
            QVERIFY(w.recovery() == nullptr); // un essai ou imagine-cli n'en a pas
            w.startRecovery(place);
            Recovery& r = *w.recovery();
            const auto turn = [&] {
                r.saveNow();
                QTRY_VERIFY_WITH_TIMEOUT(!r.working(), 20000);
            };
            CanvasWidget* canvas = w.newDocument(400, 300, true);
            Session* s = canvas->session();
            const auto fill = [&](img::Rgba8 c) {
                s->doc().layer(0).pixels.fillRect({0, 0, 400, 300}, c);
                s->commit(QStringLiteral("Remplir"));
            };
            QString error;
            QVERIFY(s->writeNative(file, error));
            s->markSaved(file);
            original = readBytes(file);
            turn();
            QVERIFY(copies().isEmpty()); // rien à garder d'un document enregistré
            fill(red);
            const QString title = s->title(), tab = w.windowTitle();
            const int states = s->history().count();
            turn();
            QCOMPARE(copies().size(), 1);
            key = copies().first().completeBaseName();
            QVERIFY(read(copies().first().filePath())->layer(0).pixels.pixel(5, 5) == red);
            // Le document, son titre et son fichier n'ont rien vu
            QVERIFY(s->isModified() && s->title() == title && w.windowTitle() == tab && s->history().count() == states && s->path() == file);
            QVERIFY(readBytes(file) == original);
            // Sans modification, elle ne se réécrit pas
            const QDateTime written = copies().first().lastModified();
            QTest::qWait(30);
            turn();
            QCOMPARE(copies().first().lastModified(), written);
            // Un trait en cours se finit d'abord
            w.setTool(Tool::Brush);
            const auto at = [&](int x, int y) { return canvas->fromDoc(QPointF(x, y)).toPoint(); };
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(100, 100));
            QTest::mouseMove(canvas, at(200, 120));
            QVERIFY(canvas->isStroking());
            r.saveNow();
            QTest::qWait(700);
            QVERIFY(r.working() && canvas->isStroking());
            QCOMPARE(copies().first().lastModified(), written);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(200, 120));
            QTRY_VERIFY_WITH_TIMEOUT(!r.working(), 20000);
            QVERIFY(copies().first().lastModified() > written);
            QVERIFY(!(read(copies().first().filePath())->layer(0).pixels.pixel(100, 100) == red));
            // Un aperçu n'y est jamais : l'état validé, puis le document une fois l'aperçu refermé
            fill(red);
            s->previewAdjustment({.kind = img::Adjustment::Kind::Invert});
            QVERIFY(s->previewing() && !(s->doc().layer(0).pixels.pixel(5, 5) == red));
            turn();
            QVERIFY(s->previewing() && read(copies().first().filePath())->layer(0).pixels.pixel(5, 5) == red);
            s->endPreview(true, QStringLiteral("Filtre"));
            fill(blue);
            turn();
            QVERIFY(read(copies().first().filePath())->layer(0).pixels.pixel(5, 5) == blue);
            QCOMPARE(copies().size(), 1); // toujours la même
            // Enregistré : elle s'en va ; modifié de nouveau : il y en a une autre
            QVERIFY(s->writeNative(file, error));
            s->markSaved(file);
            QTRY_VERIFY(copies().isEmpty() && !r.working());
            original = readBytes(file);
            // Un document fermé sans l'enregistrer n'en laisse pas, même pendant que sa copie s'écrit
            fill(red);
            r.saveNow();
            s->setUnsaved(false);
            QVERIFY(w.closeDocumentView(canvas));
            QTRY_VERIFY(!r.working());
            QVERIFY(QDir(place).entryList(QDir::Files | QDir::Hidden).isEmpty());
            // Dossier interdit : un seul message, puis de nouveau une copie
            Session* t = w.newDocument(64, 64, true)->session();
            t->setUnsaved(true);
            name = t->title();
            QVERIFY(QDir(place).removeRecursively() && writeText(place, "un fichier à cette place"));
            turn();
            QVERIFY2(w.statusBar()->currentMessage().contains(QStringLiteral("récupération")), qPrintable(w.statusBar()->currentMessage()));
            w.statusBar()->clearMessage();
            turn();
            QVERIFY(w.statusBar()->currentMessage().isEmpty() && t->isModified());
            QVERIFY(QFile::remove(place));
            turn(); // sans autre modification
            QCOMPARE(copies().size(), 1);
            // Désactivé dans les Préférences, ou un autre intervalle
            Preferences p;
            for (const auto& [given, kept] : {std::pair{1, 5}, {10, 10}, {12, 10}, {20, 15}, {45, 60}, {900, 60}}) QCOMPARE(Preferences::nearestRecoveryMinutes(given), kept);
            QVERIFY(p.autoRecovery && p.recoverOnLaunch && p.recoveryMinutes == 10);
            // La fenêtre disparaît sans que l'utilisateur ait rien fermé : la copie reste
            Session* u = w.addDocument(*read(file), file)->session();
            u->doc().layer(0).pixels.fillRect({0, 0, 400, 300}, red);
            u->commit(QStringLiteral("Remplir"));
            turn();
            QCOMPARE(copies().size(), 2);
        }
        QCOMPARE(copies().size(), 2);
        QVERIFY(writeText(place + QStringLiteral("/doc-mauvais-1.imagine"), "x"));
        QSettings().remove(QStringLiteral("recovery/unreadable"));
        for (int launch = 0; launch < 2; ++launch) { // relire ne supprime rien : le deuxième lancement les retrouve
            MainWindow w;
            w.show();
            w.startRecovery(place);
            Session* mine = w.newDocument(32, 32, true)->session();
            QTRY_COMPARE_WITH_TIMEOUT(w.documentArea()->count(), 3, 20000);
            QCOMPARE(w.currentSession(), mine); // le document au premier plan le reste
            Session *photo = nullptr, *untitled = nullptr;
            for (int i = 0; i < 3; ++i)
                if (Session* s = w.canvasAt(i)->session(); s != mine) (s->path().isEmpty() ? untitled : photo) = s;
            QVERIFY(photo && untitled && photo->isModified() && untitled->isModified());
            QCOMPARE(photo->path(), file);
            QCOMPARE(photo->title(), QStringLiteral("photo.imagine"));
            QCOMPARE(photo->doc().layer(0).pixels.pixel(5, 5), red);
            QCOMPARE(untitled->title(), name);
            QVERIFY(w.newDocument(8, 8, true)->session()->title() != name); // les suivants n'en reprennent pas le nom
            QVERIFY(w.closeDocumentView(w.currentCanvas()));
            QVERIFY(!photo->changedOnDisk() && readBytes(file) == original);
            // La copie illisible est dite une fois, et reste
            const auto box = [&] { return w.findChild<QMessageBox*>(QStringLiteral("recoveryUnreadable")); };
            if (launch == 0) {
                QTRY_VERIFY(box());
                QVERIFY(box()->text().contains(QStringLiteral("doc-mauvais-1")));
                box()->accept();
            } else {
                QTest::qWait(600);
                QVERIFY(!box());
            }
            QCOMPARE(copies().size(), 3);
            // Les copies sont à jour : pas de réécriture
            const QDateTime written = QFileInfo(place + QLatin1Char('/') + copies().first().fileName()).lastModified();
            w.recovery()->saveNow();
            QTRY_VERIFY(!w.recovery()->working());
            QCOMPARE(copies().first().lastModified(), written);
            if (launch == 0) continue;
            // Le fichier a changé depuis que le document l'a lu : Enregistrer demandera, comme avant le plantage
            QVERIFY(writeText(file, "écrit par une autre application"));
            QVERIFY(photo->changedOnDisk());
            w.dropDocuments();
            QTRY_COMPARE(copies().size(), 1);
        }
        QCOMPARE(copies().first().completeBaseName(), QStringLiteral("doc-mauvais-1"));
        QSettings().remove(QStringLiteral("recovery/unreadable"));
    }

    // Un programme tué à n'importe quel moment de l'écriture (--copy-probe, plus bas) : la dernière copie complète se relit
    void recoveryCutShort()
    {
        QTemporaryDir dir;
        const QString place = dir.filePath(QStringLiteral("Recovery"));
        int last = 0;
        for (int turn = 0; turn < 12; ++turn) {
            QProcess p;
            p.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--copy-probe"), place, QString::number(last)});
            QVERIFY(p.waitForReadyRead(20000)); // une copie de ce lancement est complète
            QTest::qWait(3 + turn * 7 % 40);
            p.kill();
            QVERIFY(p.waitForFinished());
            const int said = p.readAllStandardOutput().trimmed().split('\n').last().toInt();
            RecoveryStore store(place);
            const auto left = store.claim();
            QCOMPARE(left.size(), size_t(1));
            img::Document d;
            QString error;
            QVERIFY2(store.read(left[0].key, d, error), qPrintable(error));
            const int found = QString::fromStdString(d.layer(0).name).toInt();
            QVERIFY2(found >= said && found <= said + 1 && found > last, qPrintable(QStringLiteral("%1 %2 %3").arg(found).arg(said).arg(last)));
            QCOMPARE(left[0].info.name, QString::number(found));
            const img::Document wanted = copyProbe(found);
            QVERIFY(img::encodeDocument(d) == img::encodeDocument(wanted));
            QVERIFY(QFileInfo(store.copyPath(left[0].key)).size() < 12000000);
            last = found;
        }
    }

    // Le contenu d'un objet dynamique ouvert à part retrouve son document
    void recoveryContents()
    {
        QTemporaryDir dir;
        const QString place = dir.filePath(QStringLiteral("Recovery"));
        const img::Rgba8 red{255, 0, 0, 255}, green{0, 255, 0, 255}, blue{0, 0, 255, 255};
        const auto turn = [](MainWindow& w) {
            w.recovery()->saveNow();
            QTRY_VERIFY_WITH_TIMEOUT(!w.recovery()->working(), 20000);
        };
        const auto paint = [](Session* s, img::Rgba8 c) {
            s->doc().layer(0).pixels.fillRect(s->doc().bounds(), c);
            s->commit(QStringLiteral("Remplir"));
        };
        const auto smartOf = [](Session* s) {
            for (const img::Layer& l : s->doc().layers())
                if (l.smart) return l;
            return img::Layer();
        };
        {
            MainWindow w;
            w.show();
            w.startRecovery(place);
            Session* parent = w.newDocument(80, 60, true)->session();
            paint(parent, red);
            QVERIFY(img::convertToSmartObject(parent->doc()));
            parent->commit(QStringLiteral("Convertir"));
            turn(w);
            w.command(QStringLiteral("layer.smartObjects.editContents"))->trigger();
            Session* child = w.currentSession();
            QVERIFY(child != parent && child->smartParent() == parent);
            const auto copies = [&] { return QDir(place).entryList({QStringLiteral("*.imagine")}, QDir::Files).size(); };
            turn(w);
            QCOMPARE(copies(), 1); // le contenu n'est pas modifié
            paint(child, green);
            turn(w); // celle du parent cite maintenant le contenu, sans que le parent ait changé
            QCOMPARE(copies(), 2);
        }
        for (int launch = 0; launch < 3; ++launch) {
            MainWindow w;
            w.show();
            w.startRecovery(place);
            QTRY_COMPARE_WITH_TIMEOUT(w.documentArea()->count(), 2, 20000);
            Session *parent = nullptr, *child = nullptr;
            for (int i = 0; i < 2; ++i) (smartOf(w.canvasAt(i)->session()).smart ? parent : child) = w.canvasAt(i)->session();
            QVERIFY(parent && child);
            QCOMPARE(child->smartParent(), parent);
            QCOMPARE(child->smartContentsId(), smartOf(parent).smart->contentsId);
            QVERIFY(!parent->smartParent() && child->isModified() && child->path().isEmpty());
            QCOMPARE(child->doc().layer(0).pixels.pixel(5, 5), green);
            if (launch == 0) { // le parent seul est recopié, par ce programme où les contenus ont d'autres identifiants
                parent->doc().addLayer("Dessus");
                parent->commit(QStringLiteral("Nouveau calque"));
                turn(w);
            }
            if (launch < 2) continue;
            // L'enregistrer met l'objet à jour, et enlève sa copie
            paint(child, blue);
            w.documentArea()->tabs()->setCurrentIndex(w.canvasAt(0)->session() == child ? 0 : 1);
            w.command(QStringLiteral("file.save"))->trigger();
            QVERIFY(!child->isModified());
            QCOMPARE(smartOf(parent).pixels.pixel(5, 5), blue);
            QTRY_VERIFY(!w.recovery()->working());
            turn(w);
        }
        // Le contenu est enregistré dans son parent : seul celui-ci revient
        {
            MainWindow w;
            w.show();
            w.startRecovery(place);
            QTRY_COMPARE_WITH_TIMEOUT(w.documentArea()->count(), 1, 20000);
            QCOMPARE(smartOf(w.currentSession()).pixels.pixel(5, 5), blue);
            // Sans son parent, un contenu revient seul, comme un document
            w.currentSession()->setActiveLayer(0);
            w.command(QStringLiteral("layer.smartObjects.editContents"))->trigger();
            Session *parent = w.canvasAt(0)->session(), *child = w.currentSession();
            QVERIFY(child != parent);
            paint(child, red);
            turn(w);
            parent->setUnsaved(false);
            QVERIFY(w.closeDocumentView(w.canvasAt(0)));
            QTRY_VERIFY(!w.recovery()->working());
        }
        MainWindow w;
        w.show();
        w.startRecovery(place);
        QTRY_COMPARE_WITH_TIMEOUT(w.documentArea()->count(), 1, 20000);
        QVERIFY(!w.currentSession()->smartParent() && w.currentSession()->isModified());
        QCOMPARE(w.currentSession()->doc().layer(0).pixels.pixel(5, 5), red);
        w.dropDocuments();
        QTRY_VERIFY(QDir(place).entryList(QDir::Files | QDir::Hidden).isEmpty());
    }

    // Le vrai programme, tué pendant que des documents sont modifiés, puis relancé
    void recoveryAfterKill()
    {
        QTemporaryDir dir;
        const QStringList home{QStringLiteral("HOME=") + dir.path(), QStringLiteral("XDG_CONFIG_HOME=") + dir.path(), QStringLiteral("XDG_DATA_HOME=") + dir.path(), QStringLiteral("XDG_CACHE_HOME=") + dir.path(),
                               QStringLiteral("XDG_STATE_HOME=") + dir.path() + QStringLiteral("/state"), QStringLiteral("IMAGINE_RECOVERY_SECONDS=1"),
                               QStringLiteral("IMAGINE_CONTROL_TOKEN=") + remote::newToken()};
        QStringList files;
        {
            MainWindow w;
            QString error;
            const auto keep = [&](Session* s, const char* name) {
                files << dir.filePath(QLatin1String(name));
                return s->writeNative(files.last(), error);
            };
            Session* video = w.newDocument(80, 60, true)->session();
            w.command(QStringLiteral("layer.videoLayers.newBlankVideoLayer"))->trigger();
            video->doc().activeLayer()->pixels.fillRect({0, 0, 40, 60}, {10, 200, 30, 255});
            video->commit(QStringLiteral("Remplir"));
            QVERIFY(keep(video, "vidéo.imagine"));
            Session* smart = w.newDocument(80, 60, false)->session();
            smart->doc().layer(0).pixels.fillRect({10, 10, 30, 30}, {200, 40, 30, 255});
            QVERIFY(img::convertToSmartObject(smart->doc()));
            smart->commit(QStringLiteral("Convertir"));
            QVERIFY(keep(smart, "objets.imagine"));
            img::Document hdr(80, 60);
            hdr.addLayer("Fond");
            hdr.layer(0).pixels.fillRect({0, 0, 80, 60}, {128, 128, 128, 255});
            QVERIFY(img::convertDepth(hdr, img::SampleType::F32, false, "", ""));
            QVERIFY(keep(w.addDocument(std::move(hdr), {}, QStringLiteral("hdr"))->session(), "hdr.imagine"));
            w.dropDocuments();
        }
        QList<QByteArray> originals;
        for (const QString& f : files) originals << readBytes(f);
        const QString place = dir.filePath(QStringLiteral("state/Imagine/Recovery"));
        const auto copies = [&] { return QDir(place).entryInfoList({QStringLiteral("*.imagine")}, QDir::Files); };
        // Un programme lancé, et sa connexion
        struct Run {
            Run(const QStringList& env, const QStringList& open = {}) : p(QStringList{QStringLiteral("--control"), QStringLiteral("0")} + open, env, QStringLiteral(IMAGINE_PROGRAM))
            {
                QByteArray line;
                for (int i = 0; i < 20 && !line.startsWith("control server on "); ++i) line = p.line(true);
                link = std::make_unique<ControlLink>(line.mid(28).trimmed().toUShort());
                link->ask("auth", {{QStringLiteral("token"), env.last().section(QLatin1Char('='), 1)}});
            }
            QJsonArray documents() { return link->ask("session.list").value(QLatin1String("result")).toObject().value(QLatin1String("documents")).toArray(); }
            void kill()
            {
                p.p.kill(); // SIGKILL
                p.p.waitForFinished();
            }
            Piloted p;
            std::unique_ptr<ControlLink> link;
        };
        const auto recovered = [&](Run& run) {
            const QJsonArray all = run.documents();
            QStringList found;
            for (const QJsonValue& d : all)
                if (d.toObject().value(QLatin1String("dirty")).toBool()) found << d.toObject().value(QLatin1String("path")).toString();
            found.sort();
            return all.size() == 3 ? found : QStringList();
        };
        QStringList sorted = files;
        sorted.sort();
        {
            Run run(home, files);
            QTRY_COMPARE_WITH_TIMEOUT(run.documents().size(), 3, 20000);
            for (int i = 0; i < 3; ++i) {
                QVERIFY(run.link->ask("doc.select", {{QStringLiteral("index"), i}}).value(QLatin1String("ok")).toBool());
                const QJsonObject done = run.link->ask("engine.execute", {{QStringLiteral("command"), QStringLiteral("layer.new.layer")}});
                QVERIFY2(done.value(QLatin1String("ok")).toBool(), QJsonDocument(done).toJson().constData());
            }
            QTRY_COMPARE_WITH_TIMEOUT(copies().size(), 3, 20000);
            run.kill();
        }
        for (int i = 0; i < 3; ++i) QVERIFY(readBytes(files[i]) == originals[i]);
        // Ce que contiennent les copies
        int videos = 0, smarts = 0, floats = 0;
        for (const QFileInfo& c : copies()) {
            img::Document d;
            QString error;
            QVERIFY2(Session::readNative(c.filePath(), d, error), qPrintable(error));
            QCOMPARE(d.layerCount() - (d.color.format.sample == img::SampleType::F32 || d.layer(0).smart ? 1 : 2), 1); // le calque ajouté
            for (const img::Layer& l : d.layers()) {
                videos += img::isVideo(l) && d.timeline && l.pixels.pixel(5, 5) == img::Rgba8{10, 200, 30, 255};
                smarts += l.smart && l.smart->contents && l.pixels.pixel(20, 20) == img::Rgba8{200, 40, 30, 255};
            }
            floats += d.color.format.sample == img::SampleType::F32 && d.layer(0).pixels.tile(0, 0)->native;
        }
        QCOMPARE((std::array{videos, smarts, floats}), (std::array{1, 1, 1}));
        {
            Run run(home);
            QTRY_COMPARE_WITH_TIMEOUT(recovered(run), sorted, 20000);
            // Un deuxième Imagine n'y touche pas
            Run second(home);
            QTest::qWait(2000);
            QCOMPARE(second.documents().size(), 0);
            QVERIFY(second.link->ask("app.quit").value(QLatin1String("ok")).toBool());
            QTRY_VERIFY_WITH_TIMEOUT(second.p.p.state() == QProcess::NotRunning, 20000);
            QCOMPARE(copies().size(), 3);
            run.kill(); // de nouveau, sans avoir rien modifié
        }
        QCOMPARE(copies().size(), 3);
        {
            Run run(home);
            QTRY_COMPARE_WITH_TIMEOUT(recovered(run), sorted, 20000);
            QVERIFY(run.link->ask("app.quit", {{QStringLiteral("discard"), true}}).value(QLatin1String("ok")).toBool());
            QTRY_VERIFY_WITH_TIMEOUT(run.p.p.state() == QProcess::NotRunning, 20000);
            QCOMPARE(run.p.p.exitCode(), 0);
        }
        QVERIFY(QDir(place).entryList(QDir::Files | QDir::Hidden).isEmpty());
        for (int i = 0; i < 3; ++i) QVERIFY(readBytes(files[i]) == originals[i]);
    }

    // Préférences › Gestion des fichiers : l'intervalle de PhotoCraft, 10 minutes au départ
    void recoveryPreferences()
    {
        const auto forget = qScopeGuard([] {
            for (const char* k : {"prefs/autoRecovery", "prefs/recoveryMinutes", "prefs/recoverOnLaunch"}) QSettings().remove(QLatin1String(k));
        });
        MainWindow w;
        const auto with = [&](const std::function<void(QCheckBox*, QComboBox*, QCheckBox*)>& work) {
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                work(dlg->findChild<QCheckBox*>(QStringLiteral("prefsAutoRecovery")), dlg->findChild<QComboBox*>(QStringLiteral("prefsRecoveryMinutes")), dlg->findChild<QCheckBox*>(QStringLiteral("prefsRecoverOnLaunch")));
                dlg->accept();
            });
            w.command(QStringLiteral("edit.preferences.fileHandling"))->trigger();
        };
        with([](QCheckBox* on, QComboBox* every, QCheckBox* reopen) {
            QVERIFY(on->isChecked() && reopen->isChecked() && every->isEnabled());
            QCOMPARE(every->count(), 5);
            QCOMPARE(every->currentText(), QStringLiteral("10 minutes"));
            QCOMPARE(every->itemText(4), QStringLiteral("1 heure"));
            every->setCurrentIndex(3);
            on->setChecked(false);
            QVERIFY(!every->isEnabled());
            reopen->setChecked(false);
        });
        const Preferences p = Preferences::load();
        QVERIFY(!p.autoRecovery && !p.recoverOnLaunch && p.recoveryMinutes == 30);
    }

    void jpegFileInfo()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        Session* s = canvas->session();
        const img::Document::FileInfo fields{"Matin & soir", "Élise", "Photographe", "Ligne 1\n<essai> 東京", "ciel; été", 1,
                                             "© 2026 Élise", "https://example.org/a?x=1&y=2"};
        s->doc().info = fields;
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("photo.jpeg"));
        QString error;
        QVERIFY2(w.writeFile(canvas, path, true, &error), qPrintable(error));
        QVERIFY(w.openFile(path));
        QVERIFY(w.currentCanvas()->session()->doc().info == fields);
        const auto read = [](const QString& name) {
            QFile f(name);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        const auto write = [](const QString& name, const QByteArray& data) {
            QFile f(name);
            return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
        };
        const QByteArray original = read(path);
        const auto tag = QByteArrayLiteral("http://ns.adobe.com/xap/1.0/\0");
        QCOMPARE(original.count(tag), 1);
        // Une autre section APP1 (EXIF), un octet de bourrage et un APP2 peuvent précéder le paquet.
        const QString other = dir.filePath(QStringLiteral("exif.jpg"));
        QByteArray withExif = original;
        withExif.insert(original.indexOf(tag) - 4, QByteArray::fromHex("ffffe10008457869660000ffe200040102"));
        QVERIFY(write(other, withExif));
        QVERIFY(fileInfoFromFile(other, {}) == fields);
        QImage fallback(1, 1, QImage::Format_RGB32);
        fallback.fill(Qt::red);
        fallback.setText(QStringLiteral("Title"), QStringLiteral("Confidentiel"));
        QVERIFY(write(other, QByteArray::fromHex("ffd8ffe1ffff") + tag));
        QCOMPARE(fileInfoFromFile(other, fallback).title, std::string("Confidentiel"));
        QVERIFY(write(other, jpegWithXmp(original.left(2) + QByteArray::fromHex("ffd9"), "<dc:title>", &error)));
        QCOMPARE(fileInfoFromFile(other, fallback).title, std::string("Confidentiel"));

        QSettings().remove(QStringLiteral("exportAs"));
        ExportAsDialog exporter(&w, s);
        auto* format = exporter.findChild<QComboBox*>(QStringLiteral("exportFormat"));
        format->setCurrentIndex(format->findData(QStringLiteral("jpg")));
        exporter.findChild<QRadioButton*>(QStringLiteral("exportCopyright"))->setChecked(true);
        exporter.findChild<QCheckBox*>(QStringLiteral("exportEmbed"))->setChecked(true);
        QVERIFY2(exporter.exportTo(other, &error), qPrintable(error));
        QVERIFY(fileInfoFromFile(other, QImage(other)) == copyrightAndContact(fields));
        QVERIFY(read(other).contains("ICC_PROFILE"));
        QVERIFY(!read(other).contains("Matin") && !read(other).contains("Ligne 1"));
        exporter.findChild<QRadioButton*>(QStringLiteral("exportNoMetadata"))->setChecked(true);
        QVERIFY(exporter.exportTo(other));
        QVERIFY(!read(other).contains(tag));
        QVERIFY(fileInfoFromFile(other, QImage(other)).empty());
        ExportEncoding options;
        options.format = QStringLiteral("jpg");
        const auto stripped = encodeExport(fallback, options);
        QVERIFY(!stripped.isEmpty() && !stripped.contains("Confidentiel"));

        img::web::Settings web;
        web.format = img::web::Format::Jpeg;
        web.metadata = img::web::Metadata::All;
        web.progressive = true;
        const WebEncoded encoded = encodeWebImage(s->render(), web, s->doc());
        QVERIFY(encoded.error.isEmpty() && encoded.bytes.contains("\xff\xc2"));
        QVERIFY(write(other, encoded.bytes));
        QVERIFY(fileInfoFromFile(other, {}) == fields);

        // Au-delà d'un APP1, signaler le refus sans tronquer le fichier déjà présent.
        s->doc().info.author.assign(66000, 'x');
        QVERIFY(!w.writeFile(canvas, path, true, &error));
        QVERIFY(error.contains(QStringLiteral("XMP")));
        QCOMPARE(read(path), original);
        exporter.findChild<QRadioButton*>(QStringLiteral("exportCopyright"))->setChecked(true);
        QVERIFY(!exporter.exportTo(other, &error));
        QVERIFY(error.contains(QStringLiteral("XMP")));
        QCOMPARE(read(other), encoded.bytes);
        QVERIFY(!encodeWebImage(s->render(), web, s->doc()).error.isEmpty());
        QSettings().remove(QStringLiteral("exportAs"));
    }

    // Un paquet XMP inconnu d'Imagine traverse l'ouverture, une modification des informations et l'enregistrement
    void fileInfoKeepsPacket()
    {
        QSettings().remove(QStringLiteral("fileInfo"));
        QTemporaryDir dir;
        const QByteArray property = "<mine:note mine:k=\"1 &lt; 2\"><mine:a>gardé</mine:a></mine:note>";
        const QByteArray history = "  Ouvert\n   Enregistré  ";
        const QByteArray packet = "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\"><rdf:Description rdf:about=\"\" "
                                  "xmlns:mine=\"https://exemple.invalid/\" xmlns:p=\"http://ns.adobe.com/photoshop/1.0/\" xmlns:tiff=\"http://ns.adobe.com/tiff/1.0/\" tiff:Model=\"Essai 1\">" +
                                  property + "<p:History>" + history + "</p:History></rdf:Description></rdf:RDF></x:xmpmeta>";
        QCOMPARE(xmpHistory(QString::fromUtf8(packet)), QString::fromUtf8(history));
        QCOMPARE(xmpHistory(QStringLiteral("<rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\" xmlns:p=\"http://ns.adobe.com/photoshop/1.0/\"><rdf:Description><p:History xmlns:p=\"urn:autre\">Autre</p:History>"
                                           "<p:x><rdf:Description p:History=\"Imbriqué\"/></p:x></rdf:Description></rdf:RDF>")), QString());
        QImage image(8, 6, QImage::Format_RGB32);
        image.fill(Qt::darkCyan);
        QByteArray jpeg;
        QBuffer buffer(&jpeg);
        buffer.open(QIODevice::WriteOnly);
        QVERIFY(image.save(&buffer, "JPEG"));
        QString error;
        const auto write = [](const QString& name, const QByteArray& data) {
            QFile f(name);
            return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
        };
        const QString source = dir.filePath(QStringLiteral("source.jpg"));
        QVERIFY(write(source, jpegWithXmp(jpeg, packet, &error)));
        MainWindow w;
        QVERIFY(w.openFile(source));
        Session* s = w.currentSession();
        QCOMPARE(QByteArray::fromStdString(s->doc().xmp), packet);
        bool done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<FileInfoDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            QCOMPARE(dlg->findChild<QLineEdit*>(QStringLiteral("fileInfoCamera1"))->text(), QStringLiteral("Essai 1"));
            auto* text = dlg->findChild<QPlainTextEdit*>(QStringLiteral("fileInfoHistory"));
            QVERIFY(text->isReadOnly());
            QCOMPARE(text->toPlainText(), QString::fromUtf8(history));
            dlg->findChild<QLineEdit*>(QStringLiteral("fileInfoTitle"))->setText(QStringLiteral("Titre neuf"));
            auto* categories = dlg->findChild<QListWidget*>(QStringLiteral("fileInfoCategories"));
            categories->setCurrentRow(11);
            const QString raw = dlg->findChild<QPlainTextEdit*>(QStringLiteral("fileInfoRaw"))->toPlainText();
            QVERIFY(raw.startsWith(QStringLiteral("<x:xmpmeta")) && raw.contains(QStringLiteral("\n         <mine:note")) && raw.contains(QStringLiteral("Titre neuf")));
            done = true;
            dlg->accept();
        });
        w.command(QStringLiteral("file.fileInfo"))->trigger();
        QVERIFY(done);
        QCOMPARE(QSettings().value(QStringLiteral("fileInfo/category")).toInt(), 11); // rouverte sur la dernière page
        for (const char* name : {"a.jpg", "a.png", "a.psd", "a.tif", "a.webp", "a.imagine"}) {
            const QString path = dir.filePath(QLatin1String(name));
            QVERIFY2(w.writeFile(w.currentCanvas(), path, true, &error), name);
            MainWindow other;
            QVERIFY2(other.openFile(path), name);
            const img::Document& d = other.currentSession()->doc();
            QVERIFY2(QByteArray::fromStdString(img::documentXmp(d)).contains(property), name);
            QCOMPARE(d.info.title, std::string("Titre neuf"));
            QCOMPARE(d.camera[1], std::string("Essai 1"));
            QCOMPARE(xmpHistory(QString::fromStdString(img::documentXmp(d))), QString::fromUtf8(history));
        }
        // Un paquet trop long pour un segment JPEG : il perd d'abord ce qui ne décrit que les calques
        img::Document d = s->doc();
        d.xmp.insert(d.xmp.find("<mine:note"), "<p:TextLayers>" + std::string(70000, 'x') + "</p:TextLayers>");
        QByteArray out = jpegWithDocumentXmp(jpeg, d, &error);
        QVERIFY(out.contains(property) && !out.contains("TextLayers"));
        d.xmp.insert(d.xmp.find("<mine:note"), "<p:Long>" + std::string(70000, 'x') + "</p:Long>");
        out = jpegWithDocumentXmp(jpeg, d, &error);
        QVERIFY(!out.contains(property) && out.contains("Titre neuf"));
        // Un nouveau document a son paquet de départ ; un fichier sans paquet n'en reçoit pas
        w.newDocument(5, 5, true);
        const std::string start = w.currentSession()->doc().xmp;
        QCOMPARE(img::xmpValue(start, "dc:format").value_or(""), std::string("image/vnd.adobe.photoshop"));
        QVERIFY(QDateTime::fromString(QString::fromStdString(img::xmpValue(start, "xmp:CreateDate").value_or("")), Qt::ISODate).isValid());
        s->markSaved(QString()); // sinon son onglet reviendrait
        QVERIFY(write(source, jpeg));
        QVERIFY(w.openFile(source));
        QVERIFY(w.currentSession()->doc().xmp.empty());
        QSettings().remove(QStringLiteral("fileInfo"));
    }

    void fileInfo()
    {
        QSettings().remove(QStringLiteral("fileInfo"));
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, true);
        Session* s = canvas->session();
        QVERIFY(!s->isModified());
        const int states = s->history().count();
        bool done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<FileInfoDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            QCOMPARE(dlg->windowTitle(), s->title());
            // Les douze catégories se choisissent (PhotoCraft)
            auto* categories = dlg->findChild<QListWidget*>(QStringLiteral("fileInfoCategories"));
            QCOMPARE(categories->count(), 12);
            for (int i = 0; i < 12; ++i) QVERIFY(categories->item(i)->flags() & Qt::ItemIsEnabled);
            // Données de l'appareil photo : dix lignes, sans les quatre qui demandent une valeur
            for (int i = 0; i < 14; ++i) QCOMPARE(dlg->findChild<QLineEdit*>(QStringLiteral("fileInfoCamera%1").arg(i)) != nullptr, i < 10);
            // Données GPS : treize lignes en lecture seule, vides sans données
            for (int i = 0; i < 13; ++i) {
                auto* gps = dlg->findChild<QLineEdit*>(QStringLiteral("fileInfoGps%1").arg(i));
                QVERIFY(gps && gps->isReadOnly() && gps->text().isEmpty());
            }
            dlg->findChild<QLineEdit*>(QStringLiteral("fileInfoTitle"))->setText(QStringLiteral("Lever de soleil"));
            dlg->findChild<QLineEdit*>(QStringLiteral("fileInfoAuthor"))->setText(QStringLiteral("Élise"));
            dlg->findChild<QPlainTextEdit*>(QStringLiteral("fileInfoDescription"))->setPlainText(QStringLiteral("Vue depuis la colline"));
            dlg->findChild<QPlainTextEdit*>(QStringLiteral("fileInfoKeywords"))->setPlainText(QStringLiteral("soleil; matin"));
            dlg->findChild<QComboBox*>(QStringLiteral("fileInfoCopyrightStatus"))->setCurrentIndex(1);
            dlg->findChild<QPlainTextEdit*>(QStringLiteral("fileInfoCopyright"))->setPlainText(QStringLiteral("© 2026 Élise"));
            categories->setCurrentRow(11);
            const QString raw = dlg->findChild<QPlainTextEdit*>(QStringLiteral("fileInfoRaw"))->toPlainText();
            QVERIFY(raw.contains(QStringLiteral("<dc:title>")) && raw.contains(QStringLiteral("<rdf:li>matin</rdf:li>")));
            QVERIFY(raw.contains(QStringLiteral("<xmpRights:Marked>True</xmpRights:Marked>")));
            done = true;
            dlg->accept();
        });
        w.command(QStringLiteral("file.fileInfo"))->trigger();
        QVERIFY(done);
        QCOMPARE(s->doc().info.title, std::string("Lever de soleil"));
        QCOMPARE(s->doc().info.copyrightStatus, 1);
        QVERIFY(s->isModified());
        QCOMPARE(s->history().count(), states + 1); // une étape de l'historique
        // Le paquet XMP se relit tel quel
        QVERIFY(fileInfoFromXmp(fileInfoXmp(s->doc().info)) == s->doc().info);
        QSettings().remove(QStringLiteral("fileInfo"));
        // Enregistré dans un PNG puis rouvert : les informations reviennent
        QTemporaryDir dir;
        const QString png = dir.filePath(QStringLiteral("soleil.png"));
        QVERIFY(w.writeFile(canvas, png, true));
        QVERIFY(w.openFile(png));
        QVERIFY(w.currentCanvas()->session()->doc().info == s->doc().info);
        // Exporter sous, « Copyright et coordonnées » : le copyright et l'auteur, pas la description
        QSettings().remove(QStringLiteral("exportAs"));
        ExportAsDialog exporter(&w, s);
        exporter.findChild<QRadioButton*>(QStringLiteral("exportCopyright"))->setChecked(true);
        QVERIFY(exporter.exportTo(dir.filePath(QStringLiteral("export.png"))));
        const img::Document::FileInfo exported = fileInfoFromFile(dir.filePath(QStringLiteral("export.png")), QImage());
        QCOMPARE(exported.copyright, s->doc().info.copyright);
        QCOMPARE(exported.author, s->doc().info.author);
        QVERIFY(exported.description.empty() && exported.title.empty());
        // Imprimer : la case Description est active, et la description est sous l'image
        PrintDialog printer(&w, s);
        auto* description = printer.findChild<QCheckBox*>(QStringLiteral("printDescription"));
        QVERIFY(description->isEnabled());
        description->setChecked(true);
        QVERIFY(printer.options().description);
        // Modifier… : le texte attend Imprimer ou Terminé ; Annuler le laisse, et des blancs autour ne changent rien
        const std::string first = s->doc().info.description;
        const auto type = [](PrintDialog& dlg, const QString& text) {
            QTimer::singleShot(0, [text] {
                auto* box = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
                QVERIFY(box);
                box->setTextValue(text);
                box->accept();
            });
            dlg.findChild<QPushButton*>(QStringLiteral("printEditDescription"))->click();
        };
        type(printer, QStringLiteral("Autre texte"));
        QCOMPARE(s->doc().info.description, first);
        printer.reject();
        QCOMPARE(s->doc().info.description, first);
        PrintDialog again(&w, s);
        type(again, QStringLiteral("  %1\n").arg(QString::fromStdString(first)));
        again.done(2);
        QCOMPARE(s->doc().info.description, first);
        PrintDialog last(&w, s);
        type(last, QStringLiteral("Autre texte"));
        last.done(2);
        QCOMPARE(s->doc().info.description, std::string("Autre texte"));
    }

    void print()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(720, 360, true); // 10 × 5 pouces à 72 ppp
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 360, 360}, {0, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 720, 360));
        s->commit(QStringLiteral("Noir"));
        QSettings().remove(QStringLiteral("print"));
        QTemporaryDir dir;
        QVERIFY(w.command(QStringLiteral("file.print"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("file.printOneCopy"))->isEnabled());
        bool done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<PrintDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { dlg->reject(); });
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Paramètres d'impression Photoshop"));
            // Centré à 100 % : 25,4 × 12,7 cm, résolution d'impression 72 ppp
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("printWidth"))->value(), 25.4);
            QCOMPARE(dlg->findChild<QLabel*>(QStringLiteral("printResolution"))->text(), QStringLiteral("72 ppp"));
            auto* warning = dlg->findChild<QLabel*>(QStringLiteral("printWarning"));
            QVERIFY(!warning->text().isEmpty()); // 25,4 cm ne tiennent pas sur un A4 en portrait
            // Echelle 50 % : la largeur suit, la résolution double, l'image tient
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("printScale"))->setValue(50);
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("printWidth"))->value(), 12.7);
            QCOMPARE(dlg->findChild<QLabel*>(QStringLiteral("printResolution"))->text(), QStringLiteral("144 ppp"));
            QVERIFY(warning->text().isEmpty());
            // Mise à l'échelle du support, en paysage, avec les repères
            dlg->findChild<QRadioButton*>(QStringLiteral("printLandscape"))->setChecked(true);
            dlg->findChild<QCheckBox*>(QStringLiteral("printFit"))->setChecked(true);
            dlg->findChild<QCheckBox*>(QStringLiteral("printCornerCrop"))->setChecked(true);
            dlg->findChild<QCheckBox*>(QStringLiteral("printRegistration"))->setChecked(true);
            dlg->findChild<QCheckBox*>(QStringLiteral("printLabels"))->setChecked(true);
            QVERIFY(!dlg->findChild<QDoubleSpinBox*>(QStringLiteral("printScale"))->isEnabled());
            const PrintOptions o = dlg->options();
            QVERIFY(o.orientation == QPageLayout::Landscape && o.settings.scaleToFit && o.settings.marks.cornerCrop && o.labels);
            // L'aperçu : la moitié gauche de l'image est noire, la feuille blanche autour
            const QImage page = dlg->pagePreview();
            QVERIFY(page.width() > page.height());
            QCOMPARE(QColor(page.pixel(page.width() / 3, page.height() / 2)), QColor(Qt::black));
            QCOMPARE(QColor(page.pixel(page.width() * 2 / 3, page.height() / 2)), QColor(Qt::white));
            QCOMPARE(QColor(page.pixel(2, 2)), QColor(Qt::white));
            if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty())
                dlg->grab().save(shots + QStringLiteral("/imprimer.png"));
            // Contour : largeur en millimètres, 3,5 au plus, noir à cheval sur le bord de l'image (PhotoCraft #14147)
            QTimer::singleShot(0, [&] {
                auto* input = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
                QVERIFY(input);
                QCOMPARE(input->doubleMaximum(), 3.5);
                input->setDoubleValue(3.5);
                input->accept();
            });
            dlg->findChild<QPushButton*>(QStringLiteral("printBorder"))->click();
            QVERIFY(std::abs(dlg->options().settings.border - 3.5 / 25.4 * 72) < 1e-6);
            // Fond : la couleur remplit la feuille autour de l'image (PhotoCraft #14145)
            PrintOptions tinted = dlg->options();
            tinted.background = QColor(200, 0, 0);
            QImage sheet(QSize(200, 200), QImage::Format_ARGB32_Premultiplied);
            QImage photo(10, 10, QImage::Format_RGB32);
            photo.fill(Qt::white);
            tinted.settings.marks = {};
            QPainter painter(&sheet);
            paintPrintPage(painter, QSizeF(200, 200), photo, {{50, 50, 100, 100}, 1}, tinted, QString());
            painter.end();
            QCOMPARE(QColor(sheet.pixel(5, 5)), QColor(200, 0, 0));
            QCOMPARE(QColor(sheet.pixel(47, 100)), QColor(Qt::black));
            QCOMPARE(QColor(sheet.pixel(52, 100)), QColor(Qt::black));
            QCOMPARE(QColor(sheet.pixel(100, 100)), QColor(Qt::white));
            // Terminé : les réglages sont retenus sans imprimer
            dlg->findChild<QPushButton*>(QStringLiteral("printDone"))->click();
            done = true;
        });
        QVERIFY(!w.command(QStringLiteral("file.print"))->isChecked());
        w.command(QStringLiteral("file.print"))->trigger();
        QVERIFY(done);
        QVERIFY(QSettings().value(QStringLiteral("print/scaleToFit")).toBool());
        QVERIFY(QSettings().value(QStringLiteral("print/landscape")).toBool());
        QVERIFY(QSettings().value(QStringLiteral("print/border")).toDouble() > 9.9);
        // Imprimer une copie : une imprimante disparue laisse la place à celle par défaut ; une liste vide ne décide de rien
        QCOMPARE(oneCopyPrinter(QStringLiteral("A"), {QStringLiteral("A"), QStringLiteral("B")}, QStringLiteral("B")), QStringLiteral("A"));
        QCOMPARE(oneCopyPrinter(QStringLiteral("C"), {QStringLiteral("A"), QStringLiteral("B")}, QStringLiteral("B")), QStringLiteral("B"));
        QCOMPARE(oneCopyPrinter(QStringLiteral("C"), {}, QString()), QStringLiteral("C"));
        QCOMPARE(oneCopyPrinter(QString(), {}, QString()), QString::fromLatin1(kPdfPrinter));
        // Impression dans un fichier PDF avec les réglages retenus
        PrintOptions o;
        o.load();
        o.printer = QString::fromLatin1(kPdfPrinter);
        const QString pdf = dir.filePath(QStringLiteral("page.pdf"));
        QString error;
        QVERIFY2(printDocument(&w, s, o, pdf, &error), qPrintable(error));
        QFile f(pdf);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray bytes = f.readAll();
        QVERIFY(bytes.startsWith("%PDF") && bytes.size() > 1000);
        QVERIFY(bytes.contains("/MediaBox [0 0 841") || bytes.contains("/MediaBox [0 0 842")); // A4 en paysage
        // Fond perdu impossible : l'impression est refusée avec un message
        o.settings.marks.bleed = 10000;
        QVERIFY(!printDocument(&w, s, o, pdf, &error) && !error.isEmpty());
        // Bouton Fond perdu… : une largeur trop grande est refusée, l'alerte nomme la plus grande acceptée, et cette
        // largeur-là passe (PhotoCraft)
        {
            PrintDialog dlg(&w, s);
            QString shown;
            QTimer::singleShot(0, [&] {
                auto* input = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
                QVERIFY(input);
                input->setDoubleValue(76.2);
                QTimer::singleShot(0, [&] {
                    auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                    QVERIFY(box && box->objectName() == QStringLiteral("bleedRefused"));
                    shown = box->text();
                    box->accept();
                });
                input->accept();
            });
            QPushButton* bleed = nullptr;
            for (QPushButton* b : dlg.findChildren<QPushButton*>())
                if (b->text() == QStringLiteral("Fond perdu…")) bleed = b;
            QVERIFY(bleed);
            bleed->click();
            QVERIFY2(shown.contains(QStringLiteral("mm au plus")), qPrintable(shown));
            QCOMPARE(dlg.options().settings.marks.bleed, 0.0); // le fond perdu d'avant reste
        }
    }

    // Gestion des couleurs de l'impression, sur des sorties PDF : l'imprimante, Imagine, les séparations ou personne
    void printColors()
    {
        const auto stream = [](const QByteArray& pdf, const QByteArray& marker) {
            const qsizetype at = pdf.indexOf(marker), from = at < 0 ? -1 : pdf.indexOf("stream\n", at) + 7, to = from < 0 ? -1 : pdf.indexOf("\nendstream", from);
            return at < 0 ? QByteArray() : qUncompress(QByteArray("\0\x10\0\0", 4) + pdf.mid(from, to - from));
        };
        QTemporaryDir dir;
        QSettings().remove(QStringLiteral("print"));
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(20, 10, true));
        Session* s = w.currentSession();
        img::Document doc(20, 10);
        doc.addLayer("Fond");
        doc.layer(0).pixels.fillRect({0, 0, 10, 10}, {30, 160, 70, 255});
        doc.layer(0).pixels.fillRect({10, 0, 5, 10}, {0, 0, 0, 255}); // le reste : du papier
        doc.color.setProfile(img::IccProfile::builtin("display-p3"));
        s->replaceColors(doc, QStringLiteral("P3"));
        PrintOptions o;
        o.printer = QString::fromLatin1(kPdfPrinter);
        const QString path = dir.filePath(QStringLiteral("page.pdf"));
        const auto print = [&](const PrintOptions& options) {
            QString error;
            if (!printDocument(&w, s, options, path, &error)) qWarning("%s", qPrintable(error));
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        const auto pixel = [](const QByteArray& px, int n, int x) { return px.mid(x * n, n); };
        const auto keep = [&](const char* name) { // la dernière sortie, pour les lecteurs de PDF extérieurs
            if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) QFile::copy(path, shots + QLatin1Char('/') + QLatin1String(name));
        };
        // L'imprimante gère : les valeurs du document et son profil ; personne : les valeurs seules
        const QByteArray byPrinter = print(o);
        const std::vector<uint8_t>& p3 = doc.color.profile->bytes();
        QCOMPARE(stream(byPrinter, "/Alternate /DeviceRGB"), QByteArray(reinterpret_cast<const char*>(p3.data()), qsizetype(p3.size())));
        QCOMPARE(pixel(stream(byPrinter, "/Subtype /Image"), 3, 0), QByteArray("\x1E\xA0\x46", 3));
        o.colors = PrintColors::None;
        const QByteArray raw = print(o);
        QVERIFY(raw.contains("/ColorSpace /DeviceRGB") && !raw.contains("ICCBased"));
        QCOMPARE(stream(raw, "/Subtype /Image"), stream(byPrinter, "/Subtype /Image"));
        // Imagine gère : convertie dans le profil choisi, avec le mode de rendu et le point noir, et ce profil incorporé
        o.colors = PrintColors::Application;
        for (const char* id : {"coated-fogra39", "srgb", "gray-gamma-2.2"})
            for (const auto intent : {img::RenderingIntent::RelativeColorimetric, img::RenderingIntent::AbsoluteColorimetric, img::RenderingIntent::Perceptual})
                for (const bool black : {true, false}) {
                    o.profile = QString::fromLatin1(id);
                    o.intent = intent;
                    o.blackPoint = black;
                    const img::IccProfilePtr to = img::IccProfile::builtin(id);
                    const auto t = img::ColorTransform::make(doc.color.profile, to, intent, black);
                    const QByteArray pdf = print(o), px = stream(pdf, "/Subtype /Image");
                    QCOMPARE(stream(pdf, "/Alternate"), QByteArray(reinterpret_cast<const char*>(to->bytes().data()), qsizetype(to->bytes().size())));
                    QCOMPARE(px.size(), qsizetype(20 * 10 * to->channels()));
                    for (const auto& [x, c] : {std::pair{0, std::array<float, 4>{30 / 255.f, 160 / 255.f, 70 / 255.f, 0}}, {12, {0, 0, 0, 0}}, {18, {1, 1, 1, 0}}}) {
                        float v[4] = {};
                        t->exact(c.data(), v);
                        for (int k = 0; k < to->channels(); ++k) QVERIFY(std::abs(int(uchar(px[x * to->channels() + k])) - std::clamp(v[k], 0.f, 1.f) * 255) <= 3);
                    }
                }
        // Le point noir et le mode de rendu changent bien la sortie
        const auto inkOf = [&](img::RenderingIntent intent, bool black, int x) {
            o.profile = QStringLiteral("coated-fogra39");
            o.intent = intent;
            o.blackPoint = black;
            return pixel(stream(print(o), "/Subtype /Image"), 4, x);
        };
        QVERIFY(inkOf(img::RenderingIntent::RelativeColorimetric, true, 12) != inkOf(img::RenderingIntent::RelativeColorimetric, false, 12));
        QCOMPARE(inkOf(img::RenderingIntent::RelativeColorimetric, true, 18), QByteArray(4, '\0')); // le papier reste sans encre
        // Le profil choisi manque : rien n'est imprimé
        PrintOptions missing = o;
        missing.profile = dir.filePath(QStringLiteral("absent.icc"));
        QFile::remove(path);
        QString error;
        QVERIFY(!printDocument(&w, s, missing, path, &error) && error.contains(QStringLiteral("profil d'imprimante")) && !QFileInfo::exists(path));
        // Fond, contour, repères, étiquette sélectionnable et négatif, dans l'espace de la page
        o.background = QColor(255, 0, 0);
        o.settings.border = 4;
        o.settings.marks.cornerCrop = true;
        o.labels = true;
        o.negative = true;
        o.emulsionDown = true;
        const QByteArray full = print(o), content = stream(full, "4 0 obj");
        keep("imprime-fogra.pdf");
        QVERIFY2(content.contains("/CS0 CS 0 0 0 1 SC\n4 w") && content.contains("/ActualText") && content.contains("q -1 0 0 1 ") && !content.contains(" rg\n"), content.left(400).constData());
        QCOMPARE(pixel(stream(full, "/Subtype /Image"), 4, 18), QByteArray(4, '\xFF'));
        if (img::pdfImportAvailable()) {
            img::PdfImportOptions in;
            in.dpi = 72;
            const auto back = img::importPdf(reinterpret_cast<const uint8_t*>(full.constData()), size_t(full.size()), in);
            QVERIFY(back.error.empty() && back.doc.width() == 595);
        }
        // Ce que reçoit une imprimante du système, sur le moteur PDF de Qt : l'image convertie, encres comprises
        const auto device = [&](const PrintOptions& options) {
            QFile::remove(path);
            QPrinter printer(QPrinter::HighResolution);
            printer.setOutputFormat(QPrinter::PdfFormat);
            printer.setOutputFileName(path);
            QString why;
            if (!printOnDevice(printer, s, options, &why)) qWarning("%s", qPrintable(why));
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        PrintOptions simple;
        simple.printer = o.printer;
        simple.colors = PrintColors::Application;
        simple.profile = QStringLiteral("coated-fogra39");
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0) && defined(Q_OS_LINUX)
        {
            const QByteArray sent = device(simple);
            QVERIFY(sent.contains("/DeviceCMYK") && !sent.contains("DCTDecode"));
        }
        keep("systeme-fogra.pdf");
#endif
        // Séparations : grisées et remplacées hors du CMJN ; en CMJN, quatre feuilles grises où l'encre pleine est noire
        o = simple;
        o.colors = PrintColors::Separations;
        QVERIFY(print(o).contains("/N 4 /Alternate /DeviceCMYK"));
        {
            PrintDialog dlg(&w, s);
            auto* colors = dlg.findChild<QComboBox*>(QStringLiteral("printColors"));
            QVERIFY(!(colors->model()->flags(colors->model()->index(2, 0)) & Qt::ItemIsEnabled));
        }
        img::Document inks = doc;
        img::convertToProfile(inks, img::IccProfile::builtin("coated-cmyk"), {});
        const float full4[] = {1.f, 0.4f, 0.f, 0.2f, 1.f};
        for (int x = 0; x < 10; ++x) img::writeNative(inks.layer(0).pixels, inks.color, {x, 0, 1, 1}, full4);
        s->replaceColors(inks, QStringLiteral("CMJN"));
        const QByteArray plates = print(o);
        keep("imprime-separations.pdf");
        QVERIFY(plates.contains("/Count 4") && plates.count("/ColorSpace /DeviceGray") == 4 && !plates.contains("ICCBased") && !plates.contains("DeviceCMYK"));
        qsizetype from = 0;
        for (const int light : {0, 153, 255, 204}) {
            from = plates.indexOf("/Subtype /Image", from);
            QCOMPARE(int(uchar(stream(plates.mid(from), "/Subtype /Image")[0])), light);
            ++from;
        }
        o.colors = PrintColors::None;
        QVERIFY(print(o).contains("/ColorSpace /DeviceCMYK"));
        o.colors = PrintColors::Separations;
        QVERIFY(device(o).contains("/Count 4"));
    }

    // La boîte Imprimer : les réglages de couleur suivent le choix, l'aperçu montre l'épreuve, et tout est retenu
    void printColorDialog()
    {
        QSettings().remove(QStringLiteral("print"));
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(200, 200, true));
        Session* s = w.currentSession();
        s->doc().layer(0).pixels.fillRect({0, 0, 200, 200}, {0, 255, 0, 255});
        s->pixelsChanged(QRect(0, 0, 200, 200));
        s->commit(QStringLiteral("Vert"));
        {
            PrintDialog dlg(&w, s);
            dlg.show();
            auto* colors = dlg.findChild<QComboBox*>(QStringLiteral("printColors"));
            auto* profile = dlg.findChild<QComboBox*>(QStringLiteral("printProfile"));
            auto* intent = dlg.findChild<QComboBox*>(QStringLiteral("printIntent"));
            auto* black = dlg.findChild<QCheckBox*>(QStringLiteral("printBlackPoint"));
            auto* match = dlg.findChild<QCheckBox*>(QStringLiteral("printMatch"));
            auto* gamut = dlg.findChild<QCheckBox*>(QStringLiteral("printGamut"));
            auto* white = dlg.findChild<QCheckBox*>(QStringLiteral("printPaperWhite"));
            QCOMPARE(colors->itemText(1), QStringLiteral("Imagine gère les couleurs"));
            QCOMPARE(profile->currentData().toString(), QStringLiteral("coated-cmyk"));
            QVERIFY(!profile->isEnabled() && !intent->isEnabled() && !black->isEnabled() && !black->isChecked() && !match->isEnabled() && !gamut->isEnabled());
            QVERIFY(dlg.options().blackPoint); // la case grisée est décochée, le choix gardé ne bouge pas
            const auto middle = [&] {
                const QImage page = dlg.pagePreview();
                return page.pixelColor(page.width() / 2, page.height() / 2);
            };
            QCOMPARE(middle(), QColor(0, 255, 0));
            colors->setCurrentIndex(1);
            QVERIFY(profile->isEnabled() && intent->isEnabled() && black->isEnabled() && black->isChecked() && match->isEnabled() && gamut->isEnabled() && white->isEnabled());
            const QColor proof = middle();
            QVERIFY2(proof.red() > 40 && proof.green() < 220, qPrintable(proof.name())); // le vert pur ne s'imprime pas
            if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) dlg.grab().save(shots + QStringLiteral("/imprimer-couleurs.png"));
            gamut->setChecked(true);
            QCOMPARE(middle(), QColor(128, 128, 128)); // la couleur d'avertissement
            gamut->setChecked(false);
            QCOMPARE(dlg.pagePreview().pixelColor(3, 3), QColor(Qt::white));
            white->setChecked(true);
            QVERIFY(dlg.pagePreview().pixelColor(3, 3) != QColor(Qt::white));
            match->setChecked(false);
            QVERIFY(!gamut->isEnabled() && !white->isEnabled());
            QCOMPARE(middle(), QColor(0, 255, 0));
            // Pas de gestion des couleurs : les réglages du profil disparaissent
            colors->setCurrentIndex(3);
            QVERIFY(!profile->isVisible() && !intent->isVisible() && !black->isVisible());
            colors->setCurrentIndex(1);
            QVERIFY(profile->isVisible());
            profile->setCurrentIndex(profile->findData(QStringLiteral("adobe-rgb-compat")));
            intent->setCurrentIndex(0);
            black->setChecked(false);
            dlg.findChild<QPushButton*>(QStringLiteral("printDone"))->click();
        }
        PrintOptions kept;
        kept.load();
        QVERIFY(kept.colors == PrintColors::Application && kept.profile == QStringLiteral("adobe-rgb-compat") && kept.intent == img::RenderingIntent::Perceptual && !kept.blackPoint);
        // Un profil installé qui a disparu reste nommé dans la liste
        kept.profile = QStringLiteral("/absent/Papier mat.icc");
        kept.save();
        PrintDialog again(&w, s);
        QCOMPARE(again.findChild<QComboBox*>(QStringLiteral("printProfile"))->currentText(), QStringLiteral("Papier mat"));
        QCOMPARE(again.options().profile, kept.profile);
        QSettings().remove(QStringLiteral("print"));
    }

    void exportAs()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(80, 60, false);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 40, 60}, {255, 0, 0, 255}); // moitié gauche rouge, droite transparente
        s->doc().resolution = 300;
        s->pixelsChanged(QRect(0, 0, 80, 60));
        s->commit(QStringLiteral("Rouge"));
        QSettings().remove(QStringLiteral("exportAs"));
        QTemporaryDir dir;
        QVERIFY(w.command(QStringLiteral("file.export.exportAs"))->isEnabled());
        bool done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<ExportAsDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { dlg->reject(); }); // la boîte se ferme même si une vérification échoue
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Exporter sous"));
            QVERIFY(dlg->findChild<QWidget*>(QStringLiteral("exportPreview"))->isVisible());
            QVERIFY(dlg->findChild<QLabel*>(QStringLiteral("exportInfo"))->text().contains(QStringLiteral("80 × 60")));
            if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty())
                dlg->grab().save(shots + QStringLiteral("/exporter-sous.png"));
            // PNG avec transparence, à 50 %
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("exportScale"))->setValue(50);
            QCOMPARE(dlg->findChild<QSpinBox*>(QStringLiteral("exportWidth"))->value(), 40);
            QVERIFY(dlg->exportTo(dir.filePath(QStringLiteral("a.png"))));
            QImage png(dir.filePath(QStringLiteral("a.png")));
            QCOMPARE(png.size(), QSize(40, 30));
            QCOMPARE(png.dotsPerMeterX(), 11811); // la résolution du document, sans métadonnées (PhotoCraft #10105)
            QCOMPARE(qAlpha(png.pixel(35, 15)), 0);
            QCOMPARE(QColor(png.pixel(5, 15)), QColor(255, 0, 0));
            // JPG : pas de transparence, fond blanc
            auto* format = dlg->findChild<QComboBox*>(QStringLiteral("exportFormat"));
            format->setCurrentIndex(format->findData(QStringLiteral("jpg")));
            auto* quality = dlg->findChild<QSpinBox*>(QStringLiteral("exportQuality"));
            QVERIFY(quality->isVisible() && quality->maximum() == 7 && quality->value() == 6); // crans de Photoshop
            QVERIFY(dlg->exportTo(dir.filePath(QStringLiteral("b"))));
            QImage jpg(dir.filePath(QStringLiteral("b.jpg")));
            QVERIFY(!jpg.isNull() && QColor(jpg.pixel(35, 15)).lightness() > 240);
            QCOMPARE(std::lround(jpg.dotsPerMeterX() * 0.0254), 300L);
            // GIF : la moitié transparente reste transparente
            format->setCurrentIndex(format->findData(QStringLiteral("gif")));
            QVERIFY(dlg->exportTo(dir.filePath(QStringLiteral("c.gif"))));
            QFile gf(dir.filePath(QStringLiteral("c.gif")));
            QVERIFY(gf.open(QIODevice::ReadOnly));
            const QByteArray g = gf.readAll();
            int gw = 0, gh = 0, tr = -1;
            std::vector<uint8_t> idx;
            std::vector<img::Rgba8> pal;
            QVERIFY(img::decodeGif(std::vector<uint8_t>(g.begin(), g.end()), gw, gh, idx, pal, tr));
            QVERIFY(gw == 40 && gh == 30 && tr >= 0);
            QCOMPARE(int(idx[15 * 40 + 35]), tr);
            QVERIFY(pal[idx[15 * 40 + 5]].r > 200);
            // Tout mettre à l'échelle : deux tailles dans un dossier, avec leur suffixe
            format->setCurrentIndex(format->findData(QStringLiteral("png")));
            dlg->findChild<QToolButton*>(QStringLiteral("addScale"))->click();
            QVERIFY(dlg->exportTo(dir.path()));
            const QString base = s->title();
            QCOMPARE(QImage(dir.filePath(base + QStringLiteral(".png"))).width(), 40);
            QCOMPARE(QImage(dir.filePath(base + QStringLiteral("@0.5x.png"))).width(), 20); // l'ordre d'ajout de Photoshop
            done = true;
        });
        w.command(QStringLiteral("file.export.exportAs"))->trigger();
        QVERIFY(done);
        // Calque › Exporter sous : le calque seul, rogné à ses pixels visibles (40 × 60), sous le nom du calque
        done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<ExportAsDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { dlg->reject(); });
            QCOMPARE(dlg->findChild<QSpinBox*>(QStringLiteral("exportWidth"))->value(), 40);
            // Les deux tailles d'avant sont retenues (PhotoCraft #13734) : une seule ici
            const auto rows = dlg->findChildren<QWidget*>(QStringLiteral("scaleRow"));
            QCOMPARE(rows.size(), 2);
            rows.last()->findChild<QToolButton*>()->click();
            QVERIFY(dlg->exportTo(dir.filePath(QStringLiteral("calque"))));
            QCOMPARE(QImage(dir.filePath(QStringLiteral("calque.png"))).size(), QSize(40, 60));
            done = true;
        });
        w.command(QStringLiteral("layer.exportAs"))->trigger();
        QVERIFY(done);
        QCOMPARE(QSettings().value(QStringLiteral("exportAs/format")).toString(), QStringLiteral("png"));
    }

    void exportWebp()
    {
        QSettings().remove("exportAs");
        const auto reset = qScopeGuard([] { QSettings().remove("exportAs"); });
        QTemporaryDir dir;
        MainWindow w;
        Session* s = w.newDocument(120, 80, false)->session();
        s->doc().layer(0).name = "Logo";
        s->doc().layer(0).pixels.fillRect({16, 10, 68, 42}, {16, 92, 123, 255});
        s->doc().layer(0).pixels.fillRect({32, 12, 16, 12}, {64, 0, 0, 128});
        s->doc().info.author = "Alix";
        s->doc().info.description = "Privé";
        {
            ExportAsDialog dlg(&w, s);
            dlg.show();
            auto* format = dlg.findChild<QComboBox*>("exportFormat");
            auto* quality = dlg.findChild<QSpinBox*>("exportWebpQuality");
            auto* lossless = dlg.findChild<QCheckBox*>("exportWebpLossless");
            auto* jpeg = dlg.findChild<QSpinBox*>("exportQuality");
            QVERIFY(format && lossless && quality && jpeg);
            format->setCurrentText("WebP");
            QVERIFY(lossless->isVisible() && lossless->isChecked() && quality->isVisible() && !quality->isEnabled());
            QVERIFY(!jpeg->isVisible());
            QImage preview;
            auto bytes = dlg.encoded(1, &preview);
            QVERIFY(bytes.contains("VP8L") && !bytes.contains("XMP ") && !bytes.contains("ICCP"));
            QCOMPARE(preview.convertToFormat(QImage::Format_RGBA8888_Premultiplied), s->render());
            lossless->click();
            QVERIFY(quality->isEnabled());
            quality->setValue(73);
            dlg.findChild<QRadioButton*>("exportCopyright")->setChecked(true);
            dlg.findChild<QCheckBox*>("exportEmbed")->setChecked(true);
            dlg.findChild<QDoubleSpinBox*>("exportScale")->setValue(200);
            dlg.findChild<QSpinBox*>("exportCanvasWidth")->setValue(280);
            bytes = dlg.encoded(1, &preview);
            QVERIFY(bytes.contains("VP8 ") && bytes.contains("XMP ") && bytes.contains("ICCP"));
            QVERIFY(bytes.contains("Alix") && !bytes.contains("Privé"));
            QCOMPARE(preview.size(), QSize(280, 160));
            QCOMPARE(preview.pixelColor(5, 5).alpha(), 0);
            QTRY_VERIFY(dlg.findChild<QLabel*>("exportInfo")->text().contains("280 × 160"));
            if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) dlg.grab().save(shots + "/export-webp.png");
            format->setCurrentText("JPG");
            jpeg->setValue(4);
            format->setCurrentText("WebP");
            QCOMPARE(quality->value(), 73);
            QVERIFY(dlg.exportTo(dir.filePath("mire")));
            QFile file(dir.filePath("mire.webp"));
            QVERIFY(file.open(QIODevice::ReadOnly));
            QCOMPARE(file.readAll(), bytes);
        }
        {
            ExportAsDialog dlg(&w, s, true);
            QCOMPARE(dlg.suffix(), "webp");
            QCOMPARE(dlg.findChild<QSpinBox*>("exportQuality")->value(), 4);
            QCOMPARE(dlg.findChild<QSpinBox*>("exportWebpQuality")->value(), 73);
            QVERIFY(!dlg.findChild<QCheckBox*>("exportWebpLossless")->isChecked());
            dlg.findChild<QCheckBox*>("exportTransparency")->setChecked(false);
            dlg.findChild<QToolButton*>("addScale")->click();
            QVERIFY(dlg.exportTo(dir.path()));
            const QImage a(dir.filePath("Logo.webp")), b(dir.filePath("Logo@0.5x.webp"));
            QCOMPARE(a.size(), QSize(68, 42));
            QCOMPARE(b.size(), QSize(34, 21));
            QCOMPARE(a.pixelColor(21, 7).alpha(), 255);
        }
    }

    void exportIndexed()
    {
        QImage source(80, 8, QImage::Format_RGBA8888);
        source.fill(QColor(64, 128, 255));
        source.setText("Title", "Privé");
        source.setPixelColor(2, 0, QColor(0, 0, 0, 0));
        source.setPixelColor(3, 0, QColor(0, 255, 0, 127));
        source.setPixelColor(4, 0, QColor(0, 160, 0, 128));
        source.setPixelColor(5, 0, QColor(140, 80, 40));
        ExportEncoding options;
        options.smaller = true;
        options.embed = true;
        options.metadata.copyright = "Atelier";
        for (const auto& format : {QString("gif"), QString("png")}) {
            const bool gif = format == "gif";
            options.format = format;
            options.transparency = true;
            QString error;
            QImage preview;
            const auto bytes = encodeExport(source, options, &preview, &error);
            QVERIFY2(!bytes.isEmpty(), qPrintable(error));
            QCOMPARE(preview.size(), source.size());
            QCOMPARE(preview.pixelColor(0, 0), QColor(64, 128, 255));
            QCOMPARE(preview.pixelColor(2, 0).alpha(), 0);
            QCOMPARE(preview.pixelColor(3, 0).alpha(), 0);
            QCOMPARE(preview.pixelColor(4, 0), gif ? QColor(127, 207, 127) : QColor(0, 160, 0));
            QCOMPARE(preview.pixelColor(5, 0), QColor(140, 80, 40));
            QVERIFY(!bytes.contains("Privé"));
            if (gif) {
                QVERIFY(bytes.startsWith("GIF89a"));
                int width = 0, height = 0, clear = -1;
                std::vector<uint8_t> indices;
                std::vector<img::Rgba8> palette;
                QVERIFY(img::decodeGif({bytes.begin(), bytes.end()}, width, height, indices, palette, clear));
                QVERIFY(clear >= 0);
                QCOMPARE(int(indices[2]), clear);
                QCOMPARE(int(indices[3]), clear);
                QVERIFY(int(indices[4]) != clear);
            } else {
                QCOMPARE(uchar(bytes[25]), 3); // PNG indexé
                QVERIFY(bytes.contains("tRNS") && bytes.contains("iCCP") && bytes.contains("Atelier"));
                QVERIFY(preview.colorSpace().isValid());
            }
            options.transparency = false;
            QVERIFY(!encodeExport(source, options, &preview, &error).isEmpty());
            QCOMPARE(preview.pixelColor(2, 0), QColor(Qt::white));
            QCOMPARE(preview.pixelColor(4, 0), QColor(127, 207, 127));
            QImage empty(13, 9, QImage::Format_RGBA8888);
            empty.fill(Qt::transparent);
            options.transparency = true;
            QVERIFY(!encodeExport(empty, options, &preview, &error).isEmpty());
            QCOMPARE(preview.pixelColor(7, 3).alpha(), 0);
        }
        options.format = "gif";
        // Premier écart de diffusion si la fusion normale ne garde pas les arrondis
        // flottants de PhotoCraft. La palette seule est identique dans les deux cas.
        QImage gradient(320, 256, QImage::Format_RGBA8888);
        for (int y = 0; y < gradient.height(); ++y)
            for (int x = 0; x < gradient.width(); ++x) {
                const int alpha = x * 255 / 319;
                gradient.setPixelColor(x, y, QColor(alpha, y, (x + y) / 3, alpha));
            }
        QImage gif;
        QVERIFY(!encodeExport(gradient, options, &gif).isEmpty());
        QCOMPARE(gif.pixelColor(197, 101), QColor(204, 153, 153));
        QImage wide(65536, 1, QImage::Format_RGB32);
        wide.fill(Qt::red);
        QString error;
        QVERIFY(encodeExport(wide, options, nullptr, &error).isEmpty());
        QVERIFY(error.contains("65 535"));
    }

    void exportSvg()
    {
        QSettings().remove("exportAs");
        const auto reset = qScopeGuard([] { QSettings().remove("exportAs"); });
        MainWindow w;
        Session* s = w.newDocument(120, 80, false)->session();
        const int rect = s->newShapeLayer(img::rectShape(10, 4, 36, 20), {255, 0, 0, 255}, "Rectangle");
        s->moveActiveLayerBy(10, 6);
        const int ellipse = s->newShapeLayer(img::ellipseShape(70, 30, 40, 30), {0, 160, 255, 255}, "Ellipse");
        s->doc().info.title = "Titre privé";
        s->doc().info.copyright = "A & B <2026>\x01";
        QTemporaryDir dir;
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        {
            ExportAsDialog dlg(&w, s);
            auto* format = dlg.findChild<QComboBox*>("exportFormat");
            const int svg = format->findData("svg");
            QVERIFY(svg >= 0 && format->model()->flags(format->model()->index(svg, 0)).testFlag(Qt::ItemIsEnabled));
            format->setCurrentIndex(svg);
            QVERIFY(dlg.findChild<QCheckBox*>("exportSrgb")->parentWidget()->isHidden());
            dlg.findChild<QDoubleSpinBox*>("exportScale")->setValue(200);
            dlg.findChild<QSpinBox*>("exportCanvasWidth")->setValue(280);
            dlg.findChild<QSpinBox*>("exportCanvasHeight")->setValue(200);
            QImage preview;
            const auto paths = dlg.encoded(1, &preview);
            QCOMPARE(paths.count("<path "), 2);
            QVERIFY(!paths.contains("<image") && paths.contains("C") && !paths.contains("<metadata>"));
            QCOMPARE(preview.size(), QSize(280, 200));
            QCOMPARE(preview.pixelColor(58, 50), QColor(Qt::transparent));
            QCOMPARE(preview.pixelColor(61, 41), QColor(Qt::red));
            QCOMPARE(preview.pixelColor(200, 110), QColor(0, 160, 255));
            dlg.findChild<QRadioButton*>("exportCopyright")->setChecked(true);
            dlg.findChild<QCheckBox*>("exportTransparency")->setChecked(false);
            const auto opaque = dlg.encoded(0.5, &preview);
            QVERIFY(opaque.contains("A &amp; B &lt;2026&gt;") && !opaque.contains("privé") && !opaque.contains('\x01'));
            QCOMPARE(preview.size(), QSize(140, 100));
            QCOMPARE(preview.pixelColor(1, 1), QColor(Qt::white));
            QCOMPARE(preview.pixelColor(32, 23), QColor(Qt::red));
            dlg.findChild<QCheckBox*>("exportTransparency")->setChecked(true);
            QVERIFY(dlg.exportTo(dir.filePath("formes")));
            QSvgRenderer reader(dir.filePath("formes.svg"));
            QVERIFY(reader.isValid());
            QCOMPARE(reader.defaultSize(), QSize(280, 200));
            if (!shots.isEmpty()) {
                dlg.show();
                QTRY_VERIFY(dlg.findChild<QLabel*>("exportInfo")->text().contains("280 × 200"));
                dlg.grab().save(shots + "/export-svg.png");
                QVERIFY(dlg.exportTo(shots + "/formes.svg"));
            }
        }
        // Un fichier par calque et par taille, coordonnées du tracé dans le repère du calque rogné.
        s->doc().setLayerSelected(rect, true);
        s->doc().setLayerSelected(ellipse, true);
        {
            ExportAsDialog dlg(&w, s, true);
            QCOMPARE(dlg.suffix(), "svg");
            QImage preview;
            QVERIFY(dlg.encoded(1, &preview).contains("<path "));
            QCOMPARE(preview.size(), QSize(40, 30));
            QCOMPARE(preview.pixelColor(20, 15), QColor(0, 160, 255));
            dlg.findChild<QToolButton*>("addScale")->click();
            QVERIFY(dlg.exportTo(dir.path()));
            for (const QString& name : {QString("Rectangle 1"), QString("Ellipse 1")}) {
                const bool first = name.startsWith("R");
                const QSize size = first ? QSize(36, 20) : QSize(40, 30);
                for (const QString& suffix : {QString(), QString("@0.5x")}) {
                    QFile file(dir.filePath(name + suffix + ".svg"));
                    QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.fileName()));
                    const auto bytes = file.readAll();
                    QCOMPARE(bytes.count("<path "), 1);
                    QVERIFY(bytes.contains(first ? "#ff0000" : "#00a0ff"));
                    QSvgRenderer svg(bytes);
                    QCOMPARE(svg.defaultSize(), suffix.isEmpty() ? size : size / 2);
                }
            }
        }

        // Les pixels du fond sont incorporés. Quand un masque est progressif, on garde le rendu fusionné.
        s->doc().layer(0).pixels.fillRect({0, 0, 10, 80}, {0, 255, 0, 255});
        QSettings().remove("exportAs/scaleAll"); // les deux tailles d'au-dessus demanderaient un dossier
        {
            ExportAsDialog dlg(&w, s);
            QImage preview;
            const auto mixed = dlg.encoded(1, &preview);
            QVERIFY(mixed.contains("xlink:href=\"data:image/png;base64,iVBOR") && mixed.count("<path ") == 2);
            QCOMPARE(preview.pixelColor(5, 40), QColor(Qt::green));
            QCOMPARE(preview.pixelColor(16, 40), QColor(Qt::transparent));
            QCOMPARE(preview.pixelColor(25, 16), QColor(Qt::red));
            if (!shots.isEmpty()) QVERIFY(dlg.exportTo(shots + "/mixte.svg"));
        }
        img::ShapeStroke stroke;
        stroke.width = 4;
        stroke.align = img::StrokeAlign::Center;
        stroke.color = {0, 0, 1};
        s->doc().layer(ellipse).stroke = stroke;
        {
            ExportAsDialog dlg(&w, s);
            QImage preview;
            QVERIFY(dlg.encoded(1, &preview).contains("stroke-width=\"4\""));
            QCOMPARE(preview.pixelColor(70, 45), QColor(Qt::blue));
            QCOMPARE(preview.pixelColor(73, 45), QColor(0, 160, 255));
        }
        s->doc().layer(ellipse).vmask->feather = 2;
        {
            ExportAsDialog dlg(&w, s);
            QImage preview;
            const auto flat = dlg.encoded(1, &preview);
            QVERIFY(flat.contains("data:image/png;base64,") && !flat.contains("<path "));
            QCOMPARE(preview.convertToFormat(QImage::Format_RGBA8888_Premultiplied), s->render());
            dlg.findChild<QSpinBox*>("exportCanvasWidth")->setValue(60);
            QVERIFY(!dlg.encoded(1, &preview).isEmpty());
            QCOMPARE(preview.convertToFormat(QImage::Format_RGBA8888_Premultiplied), s->render().copy(30, 0, 60, 80));
            if (!shots.isEmpty()) QVERIFY(dlg.exportTo(shots + "/rogne.svg"));
        }
    }


    void exportComparison()
    {
        MainWindow w;
        auto* s = w.newDocument(640, 320, false)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 320, 320}, {255, 0, 0, 255});
        s->doc().layer(0).pixels.fillRect({320, 0, 320, 320}, {0, 0, 255, 255});
        s->pixelsChanged(QRect(0, 0, 640, 320));
        s->commit(QStringLiteral("Deux couleurs"));
        QSettings().remove(QStringLiteral("exportAs"));
        ExportAsDialog dlg(&w, s);
        dlg.resize(1180, 760);
        dlg.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dlg));
        auto* before = dlg.findChild<QWidget*>("exportOriginal");
        auto* after = dlg.findChild<QWidget*>("exportPreview");
        auto* compare = dlg.findChild<QCheckBox*>("exportCompare");
        auto* actual = dlg.findChild<QPushButton*>("exportActual");
        auto* zoom = dlg.findChild<QComboBox*>("exportZoom");
        auto* scale = dlg.findChild<QComboBox*>("exportPreviewScale");
        auto* info = dlg.findChild<QLabel*>("exportInfo");
        QVERIFY(before && after && compare && actual && zoom && scale && info);
        QVERIFY(!before->isVisible() && !scale->isVisible());
        const auto initial = dlg.encoded(1);
        compare->click();
        actual->click();
        QTRY_VERIFY(before->isVisible() && before->width() > 160);
        const auto sample = [](QWidget* pane) { return pane->grab().toImage().pixelColor(pane->rect().center() + QPoint(14, 0)); };
        QCOMPARE(zoom->currentData().toDouble(), 1.);
        QCOMPARE(sample(before), QColor(Qt::blue));
        QCOMPARE(sample(after), QColor(Qt::blue));
        const QPoint from = before->rect().center(), to = from + QPoint(45, 0);
        QTest::mousePress(before, Qt::LeftButton, {}, from);
        QTest::mouseMove(before, to);
        QTest::mouseRelease(before, Qt::LeftButton, {}, to);
        QCOMPARE(sample(before), QColor(Qt::red));
        QCOMPARE(sample(after), QColor(Qt::red));
        const auto at = after->rect().center();
        QWheelEvent wheel(at, after->mapToGlobal(at), {}, {0, 120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(after, &wheel);
        QCOMPARE(zoom->currentData().toDouble(), 1.25);
        QCOMPARE(dlg.encoded(1), initial);
        QTest::mouseDClick(after, Qt::LeftButton);
        QCOMPARE(zoom->currentData().toDouble(), 0.);
        QCOMPARE(sample(before), QColor(Qt::blue));
        dlg.findChild<QToolButton*>("addScale")->click();
        QVERIFY(scale->isVisible() && scale->count() == 2);
        scale->setCurrentIndex(1);
        QVERIFY(info->text().contains(QStringLiteral("320 × 160")));
        auto* format = dlg.findChild<QComboBox*>("exportFormat");
        format->setCurrentIndex(format->findData(QStringLiteral("jpg")));
        dlg.findChild<QSpinBox*>("exportQuality")->setValue(1);
        QImage decoded;
        QVERIFY(!dlg.encoded(0.5, &decoded).isEmpty());
        actual->click();
        QTRY_COMPARE(sample(after), decoded.pixelColor(174, 80));
        QCOMPARE(sample(before), QColor(Qt::blue));
        if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
            dlg.grab().save(dir + QStringLiteral("/export-comparaison.png"));
        const auto rows = dlg.findChildren<QWidget*>("scaleRow");
        QCOMPARE(rows.size(), 2);
        rows.last()->findChild<QToolButton*>()->click();
        QVERIFY(!scale->isVisible());
        QVERIFY(info->text().contains(QStringLiteral("640 × 320")));
    }

    // Exporter sous : échelles prédéfinies, avertissement d'une taille arrondie ou bornée ; plusieurs calques dans un dossier ;
    // les pixels vides du PNG d'un calque sont blancs et transparents (PhotoCraft ccf5caeb88, 50c932a044, #14803, #14808)
    void fileExportFormats()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(44, 28, false)->session();
        s->renameLayer(0, QStringLiteral("Rouge"));
        s->doc().layer(0).pixels.fillRect({6, 5, 10, 8}, {255, 0, 0, 255});
        s->doc().layer(0).pixels.fillRect({6, 5, 1, 1}, {0, 0, 128, 128});
        s->notifyPixels(QRect(0, 0, 44, 28));
        s->commit(QStringLiteral("Couleurs"));
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto read = [](const QString& path) {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        // Exécuter le dialogue Calques. Les options suivent le format, la case ICC reprend son état.
        QTimer closer;
        connect(&closer, &QTimer::timeout, &w, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        closer.start(20);
        bool ran = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            dlg->findChild<QLineEdit*>("layersDir")->setText(dir.path());
            dlg->findChild<QLineEdit*>("layersPrefix")->setText(QStringLiteral("lot"));
            auto* type = dlg->findChild<QComboBox*>("layersType");
            auto* bits = dlg->findChild<QComboBox*>("layersTgaBits");
            auto* icc = dlg->findChild<QCheckBox*>("layersIcc");
            auto* transparency = dlg->findChild<QCheckBox*>("layersPngTransparency");
            auto* interlaced = dlg->findChild<QCheckBox*>("layersPngInterlaced");
            QVERIFY(type && bits && icc && transparency && interlaced);
            auto* compression = dlg->findChild<QComboBox*>("layersTiffCompression");
            auto* qualityOn = dlg->findChild<QCheckBox*>("layersQualityOn");
            auto* quality = dlg->findChild<QSpinBox*>("layersQuality");
            QVERIFY(compression && qualityOn && quality);
            type->setCurrentIndex(type->findData(QStringLiteral("tif")));
            QVERIFY(compression->isEnabled() && !qualityOn->isEnabled());
            compression->setCurrentIndex(compression->findData(int(img::TiffCompression::Jpeg)));
            QVERIFY(qualityOn->isEnabled() && !quality->isEnabled());
            qualityOn->click();
            QVERIFY(quality->isEnabled());
            compression->setCurrentIndex(compression->findData(int(img::TiffCompression::Lzw)));
            QVERIFY(!qualityOn->isEnabled() && !quality->isEnabled());
            compression->setCurrentIndex(compression->findData(int(img::TiffCompression::Jpeg)));
            type->setCurrentIndex(type->findData(QStringLiteral("tga")));
            QVERIFY(!compression->isEnabled() && !qualityOn->isEnabled() && !quality->isEnabled());
            QVERIFY(bits->isVisible() && !icc->isEnabled() && !transparency->isVisible());
            bits->setCurrentIndex(bits->findData(32));
            type->setCurrentIndex(type->findData(QStringLiteral("png8")));
            QVERIFY(!bits->isVisible() && icc->isEnabled() && transparency->isVisible() && interlaced->isVisible());
            icc->setChecked(true);
            transparency->setChecked(true);
            interlaced->setChecked(true);
            if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
                dlg->adjustSize();
                dlg->grab().save(shots + QStringLiteral("/calques-png8.png"));
            }
            ran = true;
            dlg->accept();
        });
        w.command(QStringLiteral("file.export.layersToFiles"))->trigger();
        closer.stop();
        QVERIFY(ran);
        QCOMPARE(QSettings().value(QStringLiteral("export/layersType")).toString(), QStringLiteral("png8"));
        QVERIFY(QSettings().value(QStringLiteral("export/layersPngInterlaced")).toBool());
        const QString path = dir.filePath(QStringLiteral("lot_0000_Rouge.png"));
        const QByteArray png = read(path);
        QVERIFY(png.size() > 33 && png.startsWith("\x89PNG") && png[25] == 3 && png[28] == 1);
        QVERIFY(png.contains("iCCP") && png.contains("PLTE") && png.contains("tRNS"));
        const QImage indexed(path);
        QCOMPARE(indexed.size(), QSize(44, 28));
        QCOMPARE(indexed.pixelColor(0, 0).alpha(), 0);
        QCOMPARE(indexed.pixelColor(8, 8), QColor(Qt::red));
        QVERIFY(!QFileInfo::exists(path + QLatin1Char('8')));

        // TIFF JPEG sur fond blanc, profil préservé et réglage de qualité propre à l'export.
        const QString tiff = dir.filePath(QStringLiteral("lot_0000_Rouge.tif"));
        QCOMPARE(w.exportLayers(s, dir.path(), "lot", "tif", true, false, true, 12, img::TiffCompression::Jpeg), 1);
        const QByteArray high = read(tiff);
        QVERIFY(high.contains(QByteArray::fromHex("ffd8ff")));
        img::FlatImage flat;
        std::string tiffError;
        QVERIFY(img::decodeTiff({high.begin(), high.end()}, flat, tiffError));
        QVERIFY(!flat.alpha && !flat.icc.empty() && flat.width == 44 && flat.height == 28);
        const auto* white = flat.at(0);
        QVERIFY(white[0] >= 253 && white[1] >= 253 && white[2] >= 253);
        const auto* red = flat.at(8 * 44 + 8);
        QVERIFY(red[0] >= 250 && red[1] <= 4 && red[2] <= 4);
        QCOMPARE(w.exportLayers(s, dir.path(), "lot", "tif", true, false, true, 1, img::TiffCompression::Jpeg), 1);
        const auto low = read(tiff);
        QVERIFY(low.size() < high.size() && img::decodeTiff({low.begin(), low.end()}, flat, tiffError));
        QCOMPARE(w.exportLayers(s, dir.path(), "lot", "tif", true, false, true, 1, img::TiffCompression::Deflate), 1);
        const auto zip = read(tiff);
        QVERIFY(img::decodeTiff({zip.begin(), zip.end()}, flat, tiffError) && flat.alpha && flat.at(0)[3] == 0);

        // Targa rogné avec un pixel semi-transparent, puis version 24 bits sur fond blanc.
        const QString tga = dir.filePath(QStringLiteral("lot_0000_Rouge.tga"));
        QCOMPARE(w.exportLayers(s, dir.path(), "lot", "tga", true, true), 1);
        img::RasterImage decoded;
        std::string why;
        const auto decode = [&](const QString& name) {
            const QByteArray data = read(name);
            return img::decodeTga(std::vector<uint8_t>(data.begin(), data.end()), decoded, why);
        };
        QVERIFY(decode(tga));
        QCOMPARE(decoded.layout, img::RasterImage::Layout::Rgba);
        QCOMPARE(QSize(decoded.width, decoded.height), QSize(10, 8));
        QCOMPARE(decoded.data[3], 128);
        fileexport::Options options;
        options.tgaBits = 24;
        QCOMPARE(w.exportLayers(s, dir.path(), "lot", "tga", true, false, false, -1, img::TiffCompression::None, options), 1);
        QVERIFY(decode(tga));
        QCOMPARE(decoded.layout, img::RasterImage::Layout::Rgb);
        QVERIFY(decoded.data[0] == 255 && decoded.data[1] == 255 && decoded.data[2] == 255);

        // Une composition sélectionnée. L'extension et les espaces du nom suivent les règles du PNG-24.
        const auto id = img::newLayerComp(s->doc(), "Ma vue", "", true, true, true);
        img::newLayerComp(s->doc(), "Autre", "", true, true, true);
        LayerCompExportOptions comp;
        comp.dir = dir.path();
        comp.prefix = "v";
        comp.comps = {id};
        comp.format = "png8";
        comp.icc = false;
        comp.options.transparency = false;
        QString error;
        auto files = exportLayerCompsToFiles(s, comp, &error);
        QVERIFY2(files.size() == 1, qPrintable(error));
        QVERIFY(files.front().endsWith("v_0000_Ma-vue.png"));
        const auto opaque = read(files.front());
        QVERIFY(opaque.size() > 33 && opaque[25] == 3 && !opaque.contains("tRNS") && !opaque.contains("iCCP"));
        QCOMPARE(QImage(files.front()).pixelColor(0, 0), QColor(Qt::white));
        comp.format = "tga";
        files = exportLayerCompsToFiles(s, comp, &error);
        QVERIFY2(files.size() == 1 && files.front().endsWith(".tga") && decode(files.front()), qPrintable(error));
        QCOMPARE(decoded.layout, img::RasterImage::Layout::Rgba);
        QCOMPARE(decoded.data[3], 0);

        // Un plan vide exporté sans son arrière-plan doit rester totalement transparent.
        img::Document doc(20, 15);
        QVERIFY(img::makeArtboard(doc, {0, 0, 20, 15}, {}, "Plan A", false) >= 0);
        Session boards(std::move(doc), QStringLiteral("Plans"));
        ArtboardExportOptions board;
        board.dir = dir.path();
        board.overlapping = false;
        board.background = false;
        board.format = "png8";
        files = exportArtboardsToFiles(&boards, board, &error);
        QVERIFY2(files.size() == 1 && files.front().endsWith("Plan-A.png"), qPrintable(error));
        QCOMPARE(QImage(files.front()).size(), QSize(20, 15));
        QCOMPARE(QImage(files.front()).pixelColor(5, 5).alpha(), 0);
        board.format = "tga";
        files = exportArtboardsToFiles(&boards, board, &error);
        QVERIFY2(files.size() == 1 && files.front().endsWith(".tga") && decode(files.front()), qPrintable(error));
        QCOMPARE(QSize(decoded.width, decoded.height), QSize(20, 15));
        QCOMPARE(decoded.layout, img::RasterImage::Layout::Rgba);
        QCOMPARE(decoded.data[3], 0);
    }

    // Compositions de calques vers fichiers : les options de chaque type de fichier
    void layerCompFileOptions()
    {
        QSettings().remove(QStringLiteral("export/layerComps"));
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        Session* s = w.newDocument(40, 30, false)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 10, 10}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Essai"));
        img::newLayerComp(s->doc(), "Vue", "", true, true, true);
        const auto read = [](const QString& path) {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        LayerCompExportOptions o;
        o.dir = dir.path();
        o.prefix = "v";
        QString error;
        QStringList warnings;
        const auto run = [&](const char* format) {
            o.format = QLatin1String(format);
            error.clear();
            warnings.clear();
            const QStringList files = exportLayerCompsToFiles(s, o, &error, &warnings);
            return files.size() == 1 ? read(files.front()) : QByteArray();
        };
        // BMP : 24 bits sur du blanc, ou 32 bits avec la transparence
        QByteArray bytes = run("bmp");
        QVERIFY(bytes.size() > 54 && bytes[28] == 24);
        QCOMPARE(QImage::fromData(bytes).pixelColor(20, 20), QColor(Qt::white));
        o.options.bmpBits = 32;
        bytes = run("bmp");
        QVERIFY(bytes.size() == 122 + 40 * 30 * 4 && bytes[28] == 32);
        QImage image = QImage::fromData(bytes);
        QCOMPARE(image.pixelColor(5, 5), QColor(Qt::red));
        QCOMPARE(image.pixelColor(20, 20).alpha(), 0);
        // PNG-24 : transparence et entrelacement
        bytes = run("png");
        QVERIFY(bytes.size() > 33 && bytes[25] == 6 && bytes[28] == 0);
        o.options.interlaced24 = true;
        bytes = run("png");
        QVERIFY(bytes[25] == 6 && bytes[28] == 1 && bytes.contains("iCCP"));
        QCOMPARE(QImage::fromData(bytes).pixelColor(20, 20).alpha(), 0);
        QCOMPARE(QImage::fromData(bytes).pixelColor(5, 5), QColor(Qt::red));
        o.options.transparency24 = false;
        bytes = run("png");
        QVERIFY(bytes[25] == 2 && bytes[28] == 1);
        QCOMPARE(QImage::fromData(bytes).pixelColor(20, 20), QColor(Qt::white));
        o.options.interlaced24 = false;
        bytes = run("png");
        QVERIFY(bytes[25] == 2 && bytes[28] == 0);
        QCOMPARE(QImage::fromData(bytes).pixelColor(20, 20), QColor(Qt::white));
        // TIFF : les calques et les compositions restent, la compression est celle demandée
        for (const auto c : {img::TiffCompression::None, img::TiffCompression::Lzw, img::TiffCompression::Jpeg}) {
            o.tiff = c;
            bytes = run("tif");
            QVERIFY2(!bytes.isEmpty(), qPrintable(error));
            QTemporaryDir copy;
            QFile f(copy.filePath("a.tif"));
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size());
            f.close();
            img::Document back(1, 1);
            QVERIFY2(imageio::read(f.fileName(), "tif", back, error), qPrintable(error));
            QCOMPARE(back.layerCount(), s->doc().layerCount());
            QCOMPARE(back.comps.list.size(), size_t(1));
        }
        // PDF : ZIP par défaut, JPEG sur demande, sauf pour ce qu'une page RVB changerait
        QVERIFY(!run("pdf").contains("DCTDecode"));
        o.pdfJpeg = true;
        o.quality = 12;
        const auto high = run("pdf");
        QVERIFY(high.contains("DCTDecode") && warnings.isEmpty());
        s->doc().color.format.mode = img::ColorMode::Grayscale;
        QVERIFY(!run("pdf").contains("DCTDecode"));
        QVERIFY(warnings.join(QString()).contains(QStringLiteral("niveaux de gris")));
        s->doc().color.format.mode = img::ColorMode::Rgb;
        // PSD : l'image fusionnée n'est écrite qu'avec Maximiser la compatibilité
        o.maximize = true;
        const auto full = run("psd");
        o.maximize = false;
        QVERIFY(!full.isEmpty() && run("psd") != full);
        // Sans le rang, deux noms qui ne diffèrent que par la casse sont refusés avant d'écrire
        img::newLayerComp(s->doc(), "VUE", "", true, true, true);
        o.index = false;
        o.prefix = "sans";
        QVERIFY(run("bmp").isEmpty() && !error.isEmpty());
        QVERIFY(QDir(dir.path()).entryList({QStringLiteral("sans*")}).isEmpty());

        // La boîte : les options suivent le type ; une destination absente n'est pas créée et la boîte revient
        const QString absent = dir.filePath(QStringLiteral("absent"));
        int shown = 0, alerts = 0;
        QTimer driver;
        connect(&driver, &QTimer::timeout, &w, [&] {
            auto* top = QApplication::activeModalWidget();
            if (auto* box = qobject_cast<QMessageBox*>(top)) {
                ++alerts;
                box->accept();
                return;
            }
            auto* dlg = qobject_cast<QDialog*>(top);
            if (!dlg || dlg->objectName() != QLatin1String("layerCompsToFilesDialog")) return;
            auto* dest = dlg->findChild<QLineEdit*>("compsDir");
            if (shown++) {
                dest->setText(dir.path());
                dlg->accept();
                return;
            }
            auto* type = dlg->findChild<QComboBox*>("compsType");
            const auto visible = [&](const char* name) { return dlg->findChild<QWidget*>(QLatin1String(name))->isVisible(); };
            type->setCurrentIndex(type->findData(QStringLiteral("pdf")));
            auto* encoding = dlg->findChild<QComboBox*>("compsEncoding");
            QVERIFY(visible("compsEncoding") && visible("compsPdfQuality") && !visible("compsQuality") && !visible("compsMaximize"));
            QVERIFY(!dlg->findChild<QWidget*>("compsPdfQuality")->isEnabled());
            encoding->setCurrentIndex(1);
            QVERIFY(dlg->findChild<QWidget*>("compsPdfQuality")->isEnabled());
            type->setCurrentIndex(type->findData(QStringLiteral("tif")));
            QVERIFY(visible("compsTiffCompression") && visible("compsTiffQuality") && !visible("compsEncoding"));
            type->setCurrentIndex(type->findData(QStringLiteral("bmp")));
            QVERIFY(visible("compsBmpBits") && !visible("compsTiffCompression"));
            type->setCurrentIndex(type->findData(QStringLiteral("psd")));
            QVERIFY(visible("compsMaximize") && !visible("compsBmpBits"));
            type->setCurrentIndex(type->findData(QStringLiteral("png")));
            QVERIFY(visible("compsPng24Transparency") && visible("compsPng24Interlaced") && !visible("compsPngTransparency"));
            dest->setText(absent);
            dlg->accept();
        });
        emit s->layersChanged();
        QTRY_VERIFY(w.command(QStringLiteral("file.export.layerCompsToFiles"))->isEnabled());
        driver.start(20);
        w.command(QStringLiteral("file.export.layerCompsToFiles"))->trigger();
        driver.stop();
        QCOMPARE(shown, 2);
        QCOMPARE(alerts, 2); // le dossier absent, puis le message de fin
        QVERIFY(!QFileInfo::exists(absent));
        QSettings().remove(QStringLiteral("export/layerComps"));
    }

    void exportLayersAndScales()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(80, 61, false)->session();
        s->doc().layer(0).name = "Logo";
        s->doc().layer(0).pixels.fillRect({0, 0, 40, 61}, {255, 0, 0, 255});
        s->doc().addLayer("logo");
        s->doc().layer(1).pixels.fillRect({10, 10, 10, 10}, {0, 255, 0, 255});
        s->doc().layer(1).pixels.fillRect({30, 30, 10, 10}, {0, 255, 0, 255});
        s->doc().addLayer("a/b");
        s->commit(QStringLiteral("Calques"));
        for (int i = 0; i < 3; ++i) s->doc().setLayerSelected(i, true);
        const auto assets = s->selectedAssets(); // le calque vide saute
        QCOMPARE(assets.size(), size_t(2));
        QCOMPARE(assets[0].name, QStringLiteral("logo"));
        QCOMPARE(assets[1].name, QStringLiteral("Logo-1"));
        QSettings().remove(QStringLiteral("exportAs"));
        QTemporaryDir dir;
        {
            ExportAsDialog dlg(&w, s, true);
            auto* scale = dlg.findChild<QDoubleSpinBox*>(QStringLiteral("exportScale"));
            auto* width = dlg.findChild<QSpinBox*>(QStringLiteral("exportWidth"));
            auto* warning = dlg.findChild<QLabel*>(QStringLiteral("exportSizeWarning"));
            QCOMPARE(width->value(), 30);
            auto* layer = dlg.findChild<QComboBox*>("exportPreviewLayer");
            auto* info = dlg.findChild<QLabel*>("exportInfo");
            QVERIFY(layer && info && layer->count() == 2);
            layer->setCurrentIndex(1);
            QVERIFY(info->text().contains(QStringLiteral("40 × 61")));
            layer->setCurrentIndex(0);
            QVERIFY(info->text().contains(QStringLiteral("30 × 30")));
            QVERIFY(warning->isHidden());
            const QList<QAction*> presets = dlg.findChild<QToolButton*>(QStringLiteral("exportScalePresets"))->menu()->actions();
            QCOMPARE(presets.size(), 12);
            presets[1]->trigger(); // 25 % de 30 : 7,5 arrondi
            QCOMPARE(scale->value(), 25.0);
            QVERIFY(!warning->isHidden());
            presets[8]->trigger();
            QCOMPARE(width->value(), 60);
            QVERIFY(warning->isHidden());
            QCOMPARE(width->maximum(), 2250); // 7500 %
            QVERIFY(dlg.exportTo(dir.path()));
        }
        const QImage top(dir.filePath(QStringLiteral("logo.png"))), under(dir.filePath(QStringLiteral("Logo-1.png")));
        QCOMPARE(top.size(), QSize(60, 60));
        QCOMPARE(under.size(), QSize(80, 122)); // chacun à 200 % de sa taille
        QCOMPARE(top.convertToFormat(QImage::Format_ARGB32).pixel(45, 5), qRgba(255, 255, 255, 0));
        // Exportation rapide : un fichier qui existe est gardé
        QVERIFY(w.quickExportPng(w.currentCanvas(), dir.path(), true));
        QCOMPARE(QImage(dir.filePath(QStringLiteral("logo.png"))).size(), QSize(60, 60));
        QCOMPARE(QImage(dir.filePath(QStringLiteral("logo-2.png"))).size(), QSize(30, 30));
        QCOMPARE(QImage(dir.filePath(QStringLiteral("Logo-1-1.png"))).size(), QSize(40, 61));
        s->markSaved(QStringLiteral("a.png"));
    }

    // Exporter sous, document à plusieurs plans de travail : la liste à cocher, un fichier par plan (PhotoCraft #18695)
    void exportArtboards()
    {
        QSettings().remove(QStringLiteral("exportAs"));
        img::Document d(400, 300);
        for (const auto& [name, r] : {std::pair("Banner", img::Rect{0, 0, 200, 50}), std::pair("Poster", img::Rect{250, 0, 60, 120}), std::pair("Loin", img::Rect{500, 0, 50, 50})}) {
            d.setActive(img::makeArtboard(d, r, {}, name, false));
        }
        d.setSize(400, 300); // « Loin » a agrandi le canevas : il en sort
        Session s(std::move(d), QStringLiteral("Plans"));
        QTemporaryDir dir;
        const auto sizeOf = [&](const char* name) { return QImage(dir.filePath(QString::fromUtf8(name))).size(); };
        QString state;
        {
            ExportAsDialog dlg(nullptr, &s);
            auto* list = dlg.findChild<QListWidget*>(QStringLiteral("exportBoards"));
            QVERIFY(list);
            QCOMPARE(list->count(), 2); // celui qui est hors du canevas n'y est pas
            QVERIFY(list->item(0)->text().startsWith(QStringLiteral("Poster (60 × 120")) && list->item(0)->checkState() == Qt::Checked);
            QVERIFY(list->item(1)->text().startsWith(QStringLiteral("Banner (200 × 50")) && list->item(1)->checkState() == Qt::Checked);
            auto* width = dlg.findChild<QSpinBox*>(QStringLiteral("exportWidth"));
            QCOMPARE(width->value(), 400); // la réunion des plans, dans le canevas
            QImage shown;
            dlg.encoded(1, &shown);
            QCOMPARE(shown.size(), QSize(60, 120)); // l'aperçu : le premier plan coché
            QString error;
            QVERIFY2(dlg.exportTo(dir.path(), &error), qPrintable(error));
            QCOMPARE(sizeOf("Poster.png"), QSize(60, 120));
            QCOMPARE(sizeOf("Banner.png"), QSize(200, 50));
            width->setValue(200); // la moitié de chacun
            QVERIFY(dlg.exportTo(dir.path(), &error));
            QCOMPARE(sizeOf("Poster.png"), QSize(30, 60));
            QCOMPARE(sizeOf("Banner.png"), QSize(100, 25));
            dlg.findChild<QDoubleSpinBox*>(QStringLiteral("exportScale"))->setValue(100);
            list->item(0)->setCheckState(Qt::Unchecked);
            QVERIFY(dlg.exportTo(dir.filePath(QStringLiteral("seul.png")), &error));
            QCOMPARE(sizeOf("seul.png"), QSize(200, 50));
            list->item(1)->setCheckState(Qt::Unchecked);
            for (auto* b : dlg.findChildren<QPushButton*>())
                if (b->text() == QStringLiteral("Exporter")) QVERIFY(!b->isEnabled());
            QVERIFY(!dlg.exportTo(dir.path(), &error));
            // L'étape d'une action retrouve ses plans ; celle d'un plan absent n'écrit rien
            auto* recorded = dlg.findChild<QLineEdit*>(QStringLiteral("recordedState"));
            recorded->setText(QStringLiteral(R"({"boards":[["Banner",0]],"scale":100,"sizes":[[1,""]]})"));
            QVERIFY(list->item(0)->checkState() == Qt::Unchecked && list->item(1)->checkState() == Qt::Checked);
            recorded->setText(QStringLiteral(R"({"boards":[["Banner",1]],"scale":100,"sizes":[[1,""]]})"));
            QVERIFY(!dlg.exportTo(dir.filePath(QStringLiteral("rien.png")), &error) && error.contains(QStringLiteral("Banner")));
            QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("rien.png"))));
        }
        {
            // Une étape d'avant la liste écrit la réunion des plans
            ExportAsDialog dlg(nullptr, &s);
            dlg.findChild<QLineEdit*>(QStringLiteral("recordedState"))->setText(QStringLiteral(R"({"scale":100,"sizes":[[1,""]]})"));
            QVERIFY(dlg.exportTo(dir.filePath(QStringLiteral("tout.png"))));
            QCOMPARE(sizeOf("tout.png"), QSize(400, 120));
        }
        {
            // Un suffixe trop long, ou deux tailles sans suffixe : rien n'est écrit
            for (const QString& suffix : {QString(260, QLatin1Char('x')), QString()}) {
                QTemporaryDir empty;
                ExportAsDialog dlg(nullptr, &s);
                dlg.findChild<QToolButton*>(QStringLiteral("addScale"))->click();
                dlg.findChildren<QLineEdit*>(QStringLiteral("scaleSuffix")).last()->setText(suffix);
                QString error;
                QVERIFY(!dlg.exportTo(empty.path(), &error) && !error.isEmpty());
                QVERIFY(QDir(empty.path()).entryList(QDir::Files).isEmpty());
            }
        }
        QCOMPARE(boardFileStems({QStringLiteral("Logo"), QStringLiteral("logo"), QStringLiteral("a/b"), QStringLiteral("nul"), QStringLiteral(" .")}, 5),
                 QStringList({QStringLiteral("Logo"), QStringLiteral("logo-1"), QStringLiteral("a_b"), QStringLiteral("nul_"), QStringLiteral("calque")}));
        const QString wide(90, QChar(0x754c)); // trois octets chacun
        const QStringList cut = boardFileStems({wide + QLatin1Char('1'), wide + QLatin1Char('2')}, 5);
        QVERIFY(cut[0].toUtf8().size() <= 195 && cut[1].toUtf8().size() <= 195 && cut[0] != cut[1]);
        QSettings().remove(QStringLiteral("exportAs"));
        s.setUnsaved(false);
    }
};

static const UiTestsIn<UiTest11> registered;

#include "test_11.moc"

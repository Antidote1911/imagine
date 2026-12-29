#include "common.h"

#include "core/colormode.h"
#include "core/gradientpresets.h"
#include "core/nativepixels.h"
#include "mainwindow_p.h"

class UiTest424Peinture : public UiTests {
    Q_OBJECT

    static CanvasWidget* open(MainWindow& w, int width, int height)
    {
        w.resize(1700, 1000);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* canvas = w.newDocument(width, height, true);
        return QTest::qWaitFor([&] { return canvas->width() > 300; }) ? canvas : nullptr;
    }
    static bool toCmyk(Session* s)
    {
        if (!img::convertMode(s->doc(), img::ColorMode::Cmyk, false, "Fond")) return false;
        s->commit(QStringLiteral("CMJN"));
        return s->doc().color.format.mode == img::ColorMode::Cmyk;
    }
    static std::array<int, 4> inksAt(Session* s, int x, int y)
    {
        const img::Layer& l = *s->doc().activeLayer();
        std::array<float, 5> px{};
        img::readNative(l.pixels, *l.pixels.color(), {x - l.x, y - l.y, 1, 1}, px.data());
        return {qRound(px[0] * 100), qRound(px[1] * 100), qRound(px[2] * 100), qRound(px[3] * 100)};
    }
    // Premier plan et arrière-plan d'encres que leur couleur d'écran ne redonne pas
    static void pick(ToolState& t)
    {
        t.foreground = QColor(204, 51, 51);
        t.background = QColor(51, 51, 204);
        t.picks[0] = ToolState::PickedValues{t.foreground, img::ColorMode::Cmyk, {0.2f, 0.8f, 0.6f, 0.4f}};
        t.picks[1] = ToolState::PickedValues{t.background, img::ColorMode::Cmyk, {0.8f, 0.6f, 0.0f, 0.4f}};
    }
    static constexpr std::array<int, 4> kFore{20, 80, 60, 40}, kBack{80, 60, 0, 40};
    static bool modal(MainWindow& w, const std::function<void(QDialog*)>& act)
    {
        QTimer::singleShot(0, &w, [act] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                const auto close = qScopeGuard([dlg = QPointer(dlg)] { if (dlg && dlg->isVisible()) dlg->reject(); });
                act(dlg);
            }
        });
        return true;
    }
    static void square(Session* s, double x, double y, double side)
    {
        const int index = s->newPath(QStringLiteral("Carré"));
        s->pathAt(index)->subpaths = {{true, {img::Knot::corner(x, y), img::Knot::corner(x + side, y), img::Knot::corner(x + side, y + side), img::Knot::corner(x, y + side)}}};
        s->commit(QStringLiteral("Carré"));
    }

private slots:
    // « Dégradés hérités » ajouté deux fois garde son nom, les dégradés par défaut sont numérotés ; le groupe fermé le reste
    // (PhotoCraft #17550)
    void legacyGradientsTwiceKeepTheirName()
    {
        GradientStore& store = GradientStore::instance();
        store.reset();
        const auto restore = qScopeGuard([&] { store.reset(); });
        const size_t defaults = store.groups().size();
        const std::string first = store.groups().front().name;
        store.append(img::builtinGradients());
        QCOMPARE(store.groups()[defaults].name, first + " 1");
        store.reset();
        MainWindow w;
        auto* panel = w.panel(QStringLiteral("gradients"))->findChild<GradientPicker*>();
        QVERIFY(panel);
        const auto append = [&] {
            QMenu menu;
            panel->fillMenu(menu);
            menu.findChild<QAction*>(QStringLiteral("gradientsAppendLegacy"))->trigger();
        };
        append();
        panel->topLevelItem(static_cast<int>(defaults))->setExpanded(true);
        append();
        QCOMPARE(store.groups().size(), defaults + 2);
        QCOMPARE(store.groups()[defaults].name, img::legacyGradients().name);
        QCOMPARE(store.groups()[defaults + 1].name, img::legacyGradients().name);
        QVERIFY(panel->topLevelItem(static_cast<int>(defaults))->isExpanded());
        QVERIFY(!panel->topLevelItem(static_cast<int>(defaults) + 1)->isExpanded());
        // Et d'une séance à l'autre, les deux groupes restent deux
        store.reload();
        QCOMPARE(store.groups().size(), defaults + 2);
        QCOMPARE(store.groups()[defaults + 1].name, img::legacyGradients().name);
    }

    // Un .act de 772 octets qui dit « 0 couleur » : une seule entrée, blanche, sans transparence (PhotoCraft #14374)
    void actWithoutColoursIsOneWhiteEntry()
    {
        const auto file = [](int count, int transparent) {
            QByteArray b(772, '\x20');
            b[768] = static_cast<char>(count >> 8), b[769] = static_cast<char>(count);
            b[770] = static_cast<char>(transparent >> 8), b[771] = static_cast<char>(transparent);
            return b;
        };
        for (const int transparent : {0, 0xffff}) {
            const auto t = colorui::readTable(file(0, transparent), QStringLiteral("act"));
            QVERIFY(t);
            QCOMPARE(t->colors.size(), size_t(1));
            QCOMPARE(t->colors[0], (std::array<uint8_t, 3>{255, 255, 255}));
            QCOMPARE(t->transparent, -1);
        }
        const auto three = colorui::readTable(file(3, 1), QStringLiteral("act"));
        QVERIFY(three && three->colors.size() == 3 && three->transparent == 1);
        QCOMPARE(colorui::readTable(file(3, 1).first(768), QStringLiteral("act"))->colors.size(), size_t(256));
    }

    // Un premier plan choisi en CMJN : le Pinceau, le Crayon, le Pot de peinture et Édition › Contour posent ses encres mêmes
    // (PhotoCraft #4344, #4351)
    void pickedInksArePaintedAsTheyAre()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 200, 120);
        QVERIFY(canvas);
        Session* s = canvas->session();
        QVERIFY(toCmyk(s));
        ToolState& t = w.tools();
        pick(t);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        for (const Tool tool : {Tool::Brush, Tool::Pencil}) {
            w.setTool(tool);
            t.activeBrush().size = 20;
            t.activeBrush().hardness = 1;
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 50));
            QCOMPARE(inksAt(s, 50, 50), kFore);
            s->undo();
        }
        w.setTool(Tool::PaintBucket);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(150, 60));
        QCOMPARE(inksAt(s, 150, 60), kFore);
        s->undo();
        s->doc().setSelection(img::Mask::rect(200, 120, {40, 30, 60, 40}));
        QVERIFY(s->stroke(4, 0, toRgba8(t.foreground), {}));
        QCOMPARE(inksAt(s, 42, 50), kFore);
        s->undo();
        // Une couleur qui n'est plus celle qui a été choisie passe par son profil
        t.foreground = QColor(204, 51, 52);
        w.setTool(Tool::Brush);
        s->deselect();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 50));
        QVERIFY(inksAt(s, 50, 50) != kFore);
        // Remplir de noir ne prend pas les encres d'un premier plan noir
        t.foreground = Qt::black;
        t.picks[0] = ToolState::PickedValues{t.foreground, img::ColorMode::Cmyk, {0.0f, 0.0f, 0.0f, 1.0f}};
        const QScopedValueRollback other(s->toolColors, false);
        QVERIFY(s->fill(img::Rgba8{0, 0, 0, 255}, {}, QStringLiteral("Remplir")));
        QVERIFY(inksAt(s, 150, 60) != (std::array<int, 4>{0, 0, 0, 100}));
    }

    // « Effacement automatique » reconnaît un trait posé avec ces encres et peint l'arrière-plan, avec les siennes (#13060)
    void autoEraseKnowsPickedInks()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 200, 120);
        QVERIFY(canvas);
        Session* s = canvas->session();
        QVERIFY(toCmyk(s));
        ToolState& t = w.tools();
        pick(t);
        w.setTool(Tool::Pencil);
        t.pencil.size = 20;
        t.autoErase = true;
        const QPoint at = canvas->fromDoc({50, 50}).toPoint();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at);
        QCOMPARE(inksAt(s, 50, 50), kFore);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at);
        QCOMPARE(inksAt(s, 50, 50), kBack);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at);
        QCOMPARE(inksAt(s, 50, 50), kFore);
    }

    // Dégradé classique du premier plan à l'arrière-plan : ses bouts ont les encres choisies (PhotoCraft #28532)
    void classicGradientEndsOnPickedInks()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 200, 120);
        QVERIFY(canvas);
        Session* s = canvas->session();
        QVERIFY(toCmyk(s));
        ToolState& t = w.tools();
        pick(t);
        w.setTool(Tool::Gradient);
        t.gradient = {};
        t.gradient.classic = true;
        t.gradient.dither = false;
        t.gradient.method = img::GradientMethod::Classic;
        QTest::mousePress(canvas, Qt::LeftButton, {}, canvas->fromDoc({60, 60}).toPoint());
        QTest::mouseMove(canvas, canvas->fromDoc({140, 60}).toPoint());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->fromDoc({140, 60}).toPoint());
        QCOMPARE(inksAt(s, 5, 60), kFore);
        QCOMPARE(inksAt(s, 195, 60), kBack);
    }

    // Fond du tracé : les encres du premier plan, de l'arrière-plan et de « Couleur… », même de même couleur d'écran (PhotoCraft #29204)
    void pathFillKeepsPickedInks()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 200, 120);
        QVERIFY(canvas);
        Session* s = canvas->session();
        QVERIFY(toCmyk(s));
        ToolState& t = w.tools();
        pick(t);
        t.background = t.foreground;
        t.picks[1]->shown = t.background;
        square(s, 20, 20, 60);
        auto* panel = qobject_cast<PathsPanel*>(w.panel(QStringLiteral("paths")));
        QVERIFY(panel);
        const auto fill = [&](int contents, const std::function<void(QDialog*)>& more = {}) {
            modal(w, [&, contents](QDialog* dlg) {
                auto* list = dlg->findChild<QComboBox*>(QStringLiteral("pathFillContents"));
                QVERIFY(list);
                list->setCurrentIndex(list->findData(contents));
                if (more) more(dlg);
                dlg->accept();
            });
            emit panel->actionRequested(PathsPanel::Action::Fill, true);
            const auto out = inksAt(s, 50, 50);
            s->undo();
            return out;
        };
        QCOMPARE(fill(PathFillChoice::Foreground), kFore);
        QCOMPARE(fill(PathFillChoice::Background), kBack);
        // Le sélecteur de « Couleur… » s'ouvre sur le premier plan du moment, puis sur la dernière couleur donnée
        QColor opened;
        const auto custom = [&](std::array<int, 4> inks) {
            return [&, inks](QDialog* dlg) {
                modal(w, [&, inks](QDialog* top) {
                    auto* chooser = qobject_cast<ColorPickerDialog*>(top);
                    QVERIFY(chooser);
                    opened = chooser->color();
                    const auto fields = chooser->findChildren<QSpinBox*>(); // les encres après TSL, RVB et Lab
                    QCOMPARE(fields.size(), 13);
                    for (int i = 0; i < 4; ++i) fields[9 + i]->setValue(inks[static_cast<size_t>(i)]);
                    chooser->accept();
                });
                auto* list = dlg->findChild<QComboBox*>(QStringLiteral("pathFillContents"));
                emit list->activated(list->currentIndex());
            };
        };
        QCOMPARE(fill(PathFillChoice::Custom, custom({10, 20, 70, 30})), (std::array<int, 4>{10, 20, 70, 30}));
        QCOMPARE(opened, t.foreground);
        QCOMPARE(fill(PathFillChoice::Custom, custom({10, 20, 70, 30})), (std::array<int, 4>{10, 20, 70, 30}));
        QVERIFY(opened != t.foreground);
        QCOMPARE(fill(PathFillChoice::Background), kBack);
        fill(PathFillChoice::Custom, custom({10, 20, 70, 30}));
        QCOMPARE(opened, t.foreground);
    }

    // Fond du tracé grise les mêmes modes qu'Édition › Remplir (PhotoCraft #29204)
    void pathFillGreysTheModesOfTheDocument()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 200, 120);
        QVERIFY(canvas);
        Session* s = canvas->session();
        QVERIFY(img::convertMode(s->doc(), img::ColorMode::Lab, false, "Fond"));
        s->commit(QStringLiteral("Lab"));
        const auto greyed = img::greyedModes(s->doc().color.format);
        QVERIFY(!greyed.empty());
        square(s, 20, 20, 60);
        auto* panel = qobject_cast<PathsPanel*>(w.panel(QStringLiteral("paths")));
        QVERIFY(panel);
        int seen = 0;
        modal(w, [&](QDialog* dlg) {
            auto* mode = dlg->findChild<QComboBox*>(QStringLiteral("pathFillMode"));
            QVERIFY(mode);
            auto* model = qobject_cast<QStandardItemModel*>(mode->model());
            for (const img::BlendMode m : greyed)
                if (const int i = mode->findData(static_cast<int>(m)); i >= 0 && !model->item(i)->isEnabled()) ++seen;
            QVERIFY(model->item(mode->findData(static_cast<int>(img::BlendMode::Normal)))->isEnabled());
            dlg->reject();
        });
        emit panel->actionRequested(PathsPanel::Action::Fill, true);
        QCOMPARE(seen, static_cast<int>(greyed.size()));
    }

    // Aperçu du motif : le Tampon et le Correcteur, seuls, passent d'un bord de l'image à l'autre, et leur source se répète
    // (PhotoCraft #8883, #4997)
    void cloneStrokesWrapInPatternPreview()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 96, 64);
        QVERIFY(canvas);
        Session* s = canvas->session();
        // Rouge à droite de 80, vert à gauche de 16, blanc entre les deux
        s->doc().layer(0).pixels.fillRect({80, 0, 16, 64}, {255, 0, 0, 255});
        s->doc().layer(0).pixels.fillRect({0, 0, 16, 64}, {0, 255, 0, 255});
        s->commit(QStringLiteral("Bandes"));
        ToolState& t = w.tools();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto pixel = [&](int x, int y) { return s->doc().layer(0).pixels.pixel(x, y); };
        const img::Rgba8 red{255, 0, 0, 255}, green{0, 255, 0, 255}, white{255, 255, 255, 255};
        const auto stroke = [&](Tool tool, bool wrap, QPointF from, QPointF to) {
            canvas->setPatternPreview(wrap);
            w.setTool(tool);
            t.activeBrush().size = 10;
            t.activeBrush().hardness = 1;
            t.activeBrush().smoothing.enabled = false; // il suit le temps : un seul mouvement n'irait pas au bout sur une machine lente
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(from.x(), from.y()));
            QTest::mouseMove(canvas, at(to.x(), to.y()));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(to.x(), to.y()));
        };
        const auto source = [&](double x, double y) {
            CloneSlot& slot = t.clone.slot();
            slot = {};
            slot.source = QPointF(x, y);
            slot.owner = s;
            t.clone.aligned = false;
        };
        // La source part du blanc à 50, la destination du bord droit : le trait revient à gauche, en blanc
        source(50, 30);
        stroke(Tool::CloneStamp, true, {88, 30}, {104, 30});
        QCOMPARE(pixel(88, 30), white);
        QCOMPARE(pixel(94, 30), white);
        QCOMPARE(pixel(2, 30), white);
        QCOMPARE(pixel(8, 30), white);
        QCOMPARE(pixel(15, 30), green);
        QCOMPARE(pixel(8, 40), green);
        s->undo();
        stroke(Tool::CloneStamp, false, {88, 30}, {104, 30});
        QCOMPARE(pixel(94, 30), white);
        QCOMPARE(pixel(8, 30), green);
        s->undo();
        // La source sort à droite : elle continue par le vert de la gauche
        source(90, 30);
        stroke(Tool::CloneStamp, true, {40, 30}, {56, 30});
        QCOMPARE(pixel(42, 30), red);
        QCOMPARE(pixel(54, 30), green);
        s->undo();
        // L'incrustation montre cette source répétée
        t.clone.brush.size = 20;
        t.clone.overlay = {};
        t.clone.overlay.opacity = 90;
        QTest::mouseMove(canvas, at(20, 50));
        QTest::mouseMove(canvas, at(50, 30));
        const auto shown = [&](double x, double y) { return canvas->grab().toImage().pixelColor(at(x, y)); };
        QTRY_VERIFY(shown(43, 30).red() > 200 && shown(43, 30).green() < 60);
        QVERIFY(shown(57, 30).green() > 200 && shown(57, 30).red() < 60);
        t.clone.overlay = {};
        // Un appui sur une copie voisine peint l'image
        source(50, 30);
        QVERIFY(QRect(canvas->rect()).contains(at(100, 30)));
        stroke(Tool::CloneStamp, true, {100, 30}, {100, 30});
        QCOMPARE(pixel(4, 30), white);
        s->undo();
        // Le Pinceau s'arrête au bord
        t.foreground = Qt::black;
        stroke(Tool::Brush, true, {88, 30}, {104, 30});
        QCOMPARE(pixel(94, 30), (img::Rgba8{0, 0, 0, 255}));
        QCOMPARE(pixel(8, 30), green);
        s->undo();
        // Correcteur, « Remplacer » : la source telle quelle, des deux côtés
        source(50, 30);
        t.heal.aligned = false;
        t.heal.usePattern = false;
        t.heal.replace = true;
        stroke(Tool::Healing, true, {88, 30}, {104, 30});
        QTRY_VERIFY(!s->healing());
        QCOMPARE(pixel(90, 30), white);
        QCOMPARE(pixel(6, 30), white);
        QCOMPARE(pixel(6, 45), green);
    }
};

static const UiTestsIn<UiTest424Peinture> registered;
#include "test_424_peinture.moc"

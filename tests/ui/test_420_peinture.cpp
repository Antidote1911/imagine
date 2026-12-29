#include "common.h"

#include "core/livegradient.h"
#include "mainwindow_p.h"

class UiTest420Peinture : public UiTests {
    Q_OBJECT

    // Ouvre un sélecteur de couleurs, y pose une couleur, regarde, puis valide ou annule
    static bool pick(const std::function<void()>& open, const QColor& color, bool accept, const std::function<void()>& during = {})
    {
        bool seen = false;
        QTimer::singleShot(0, qApp, [&] {
            auto* dlg = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            seen = true;
            dlg->setColor(color);
            if (during) during();
            accept ? dlg->accept() : dlg->reject();
        });
        open();
        return seen;
    }
    static QByteArray pixels(CanvasWidget* canvas)
    {
        QByteArray result;
        for (const auto& q : canvas->frame(canvas->rect()).tiles) result.append(reinterpret_cast<const char*>(q.tile->px.data()), img::kTile * img::kTile * 4);
        return result;
    }

private slots:
    // Sélecteur ouvert sur la couleur du texte : le texte la montre, tous les calques choisis ou les caractères sélectionnés ;
    // Annuler rend l'image, OK fait une seule étape (PhotoCraft #9886)
    void textShowsThePickedColour()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 240, true);
        w.setTool(Tool::Type);
        Session* s = canvas->session();
        img::TextContent t;
        t.family = defaultFontFamily().toStdString();
        t.text = "ABCD";
        t.size = 46;
        std::vector<int> layers;
        for (const double y : {90., 190.}) {
            t.m = {1, 0, 0, 1, 30, y};
            layers.push_back(s->newTextLayer(t));
            s->commitText(QStringLiteral("ABCD"));
        }
        s->setLayerSelection(layers, layers[1]);
        QCOMPARE(int(s->doc().selectedLayers().size()), 2);
        QTRY_VERIFY(!pixels(canvas).isEmpty());
        QTest::qWait(100);
        const QByteArray before = pixels(canvas);
        const auto first = s->doc().layer(layers[0]).text, second = s->doc().layer(layers[1]).text;
        const int history = s->history().index();
        const auto visible = [&w](const char* name) {
            QToolButton* found = nullptr;
            for (auto* b : w.findChildren<QToolButton*>(QLatin1String(name)))
                if (b->isVisible()) found = b;
            return found;
        };
        // Les deux calques : du rouge en haut et en bas
        const auto red = [&] {
            const QImage view = canvas->grab().toImage();
            const auto has = [&](QRectF area) {
                const QRect in = QRectF(canvas->fromDoc(area.topLeft()), canvas->fromDoc(area.bottomRight())).toRect();
                for (int y = in.top(); y < in.bottom(); ++y)
                    for (int x = in.left(); x < in.right(); ++x)
                        if (const QColor c = view.pixelColor((QPointF(x, y) * view.devicePixelRatio()).toPoint()); c.red() > 200 && c.green() < 40 && c.blue() < 40) return true;
                return false;
            };
            return std::pair(has({30, 50, 200, 40}), has({30, 150, 200, 40}));
        };
        QToolButton* bar = visible("textColor");
        QVERIFY(bar);
        QVERIFY(pick([&] { bar->click(); }, Qt::red, false, [&] {
            QTRY_COMPARE(red(), std::pair(true, true));
            QCOMPARE(s->doc().layer(layers[0]).text, first);
            QCOMPARE(s->history().index(), history);
        }));
        QTRY_VERIFY(pixels(canvas) == before);
        QCOMPARE(s->history().index(), history);
        // Un calque verrouillé : la couleur sera refusée, rien ne se montre
        s->doc().layer(layers[0]).locks = img::LockAll;
        QVERIFY(pick([&] { bar->click(); }, Qt::red, false, [&] {
            QTest::qWait(200);
            QVERIFY(pixels(canvas) == before);
        }));
        s->doc().layer(layers[0]).locks = 0;
        QVERIFY(pick([&] { bar->click(); }, Qt::red, true));
        QCOMPARE(s->history().index(), history + 1);
        QCOMPARE(s->doc().layer(layers[0]).text->color[0], 1.f);
        s->undo();
        QCOMPARE(s->doc().layer(layers[1]).text->color, second->color);

        // Pendant la saisie : les seuls caractères sélectionnés, depuis la barre des tâches et le panneau Caractère
        QVERIFY(canvas->editTextLayer(layers[0]));
        canvas->setTextSelection(1, 3);
        QTRY_VERIFY(w.typeTaskBar() && w.typeTaskBar()->isVisible());
        if (!w.characterPanel()->isVisible()) w.command(QStringLiteral("window.panel.character"))->trigger();
        QTRY_VERIFY(!pixels(canvas).isEmpty());
        const QByteArray typing = pixels(canvas);
        auto* task = w.typeTaskBar()->findChild<QToolButton*>(QStringLiteral("typeTaskBarColor"));
        auto* panel = w.characterPanel()->findChild<QToolButton*>(QStringLiteral("characterColor"));
        QVERIFY(task && panel);
        for (QToolButton* b : {task, panel}) {
            QVERIFY(pick([&] { b->click(); }, Qt::red, false, [&] {
                QTRY_VERIFY(pixels(canvas) != typing);
                QCOMPARE(s->doc().layer(layers[0]).text, first);
                QVERIFY(canvas->isEditingText());
            }));
            QTRY_VERIFY(pixels(canvas) == typing);
        }
        canvas->cancelText();
    }

    // De même pour le fond et le contour d'une forme, de la barre d'options et des Propriétés : une seule étape, et le calque
    // retrouve son fond, son opacité et son contour si le choix est annulé
    void shapeShowsThePickedColour()
    {
        MainWindow w;
        w.resize(1600, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 160, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.tools().shape = {};
        w.tools().foreground = Qt::blue;
        w.setTool(Tool::Rectangle);
        QTest::mousePress(canvas, Qt::LeftButton, {}, canvas->fromDoc({40, 40}).toPoint());
        QTest::mouseMove(canvas, canvas->fromDoc({90, 90}).toPoint());
        QTest::mouseMove(canvas, canvas->fromDoc({140, 120}).toPoint());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->fromDoc({140, 120}).toPoint());
        const int at = s->doc().active();
        const auto layer = [&]() -> const img::Layer& { return s->doc().layer(at); };
        QVERIFY(layer().shape && layer().fill);
        auto* page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
        auto* fillChip = page->findChild<QToolButton*>(QStringLiteral("shapeFill"));
        auto* strokeChip = page->findChild<QToolButton*>(QStringLiteral("shapeStroke"));
        QVERIFY(fillChip && strokeChip);
        const auto solid = [&](bool stroke, bool properties) -> std::function<void()> {
            if (!properties) return [=] { (stroke ? strokeChip : fillChip)->menu()->actions().at(1)->trigger(); };
            QAction* found = nullptr;
            for (auto* a : w.propertiesPanel()->findChildren<QAction*>(stroke ? QStringLiteral("shapeStrokeSolid") : QStringLiteral("shapeFillSolid"))) found = a;
            return [found] { if (found) found->trigger(); };
        };
        for (const bool none : {false, true}) {
            if (none) s->setShapeFill(at, std::nullopt); // sans fond : la couleur essayée lui en donne un
            for (const bool properties : {false, true}) {
                const int history = s->history().index();
                const auto fill = layer().fill;
                const auto opacity = layer().fillOpacity;
                const auto stroke = layer().stroke;
                QVERIFY(pick(solid(false, properties), Qt::green, false, [&] {
                    QCOMPARE(layer().fill->color[1], 1.f);
                    QCOMPARE(int(layer().fillOpacity), 255);
                    QCOMPARE(s->history().index(), history);
                }));
                QCOMPARE(layer().fill, fill);
                QCOMPARE(layer().fillOpacity, opacity);
                QCOMPARE(layer().noFill, none);
                QVERIFY(pick(solid(true, properties), Qt::red, false, [&] {
                    QVERIFY(layer().stroke && layer().stroke->color[0] == 1.f && layer().stroke->width > 0);
                    QCOMPARE(s->history().index(), history);
                }));
                QVERIFY(layer().stroke == stroke);
                QCOMPARE(s->history().index(), history);
            }
        }
        const int history = s->history().index();
        QVERIFY(pick(solid(false, false), Qt::green, true));
        QCOMPARE(s->history().index(), history + 1);
        QCOMPARE(layer().fill->color[1], 1.f);
        // Les pixels verrouillés : ni essai ni étape
        s->doc().layer(at).locks = img::LockPixels;
        QVERIFY(pick(solid(false, false), Qt::red, false, [&] { QCOMPARE(layer().fill->color[1], 1.f); }));
        QCOMPARE(layer().fill->color[1], 1.f);
        s->doc().layer(at).locks = 0;
    }

    // De même pour l'arrêt de couleur d'un calque de dégradé, de la barre des tâches
    void gradientStopShowsThePickedColour()
    {
        MainWindow w;
        w.resize(1350, 890);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        Session* s = c->session();
        s->addLayer();
        w.command(QStringLiteral("window.panel.contextualTaskBar"))->setChecked(true);
        w.tools().foreground = Qt::black;
        w.tools().background = Qt::white;
        w.tools().gradient.classic = false;
        w.setTool(Tool::Gradient);
        QTest::mousePress(c, Qt::LeftButton, {}, c->fromDoc({50, 150}).toPoint());
        QTest::mouseMove(c, c->fromDoc({350, 150}).toPoint());
        QTest::mouseRelease(c, Qt::LeftButton, {}, c->fromDoc({350, 150}).toPoint());
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("gradient"));
        QTest::mouseClick(c, Qt::LeftButton, {}, c->liveGradientPoint(1).toPoint());
        QCOMPARE(c->liveGradientSelection().index, 1);
        const auto fill = [&] { return s->doc().layer(s->doc().active()).fill; };
        const auto was = fill();
        const int history = s->history().index();
        auto* stop = w.taskBar()->findChild<QToolButton*>(QStringLiteral("gradientTaskStop"));
        QTRY_VERIFY(stop && stop->isVisible());
        const auto last = [&] { return img::liveStops(*fill())[1].color; };
        QVERIFY(pick([&] { stop->click(); }, Qt::red, false, [&] {
            QCOMPARE(last(), (std::array<float, 3>{1, 0, 0}));
            QCOMPARE(s->history().index(), history);
        }));
        QCOMPARE(fill(), was);
        QCOMPARE(s->history().index(), history);
        // Le double-clic sur l'arrêt fait de même
        QVERIFY(pick([&] { QTest::mouseDClick(c, Qt::LeftButton, {}, c->liveGradientPoint(1).toPoint()); }, Qt::green, false, [&] {
            QCOMPARE(last(), (std::array<float, 3>{0, 1, 0}));
        }));
        QCOMPARE(fill(), was);
        QVERIFY(pick([&] { stop->click(); }, Qt::red, true));
        QCOMPARE(last(), (std::array<float, 3>{1, 0, 0}));
        QCOMPARE(s->history().index(), history + 1);
    }

    // Onde : un curseur sous chacun des cinq premiers champs, à la piste proportionnelle (PhotoCraft, cf34cfd793) ; il emmène
    // l'autre borne comme le champ (#32444)
    void waveSlidersAreLinear()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, false)->session();
        s->doc().layer(0).pixels.fillRect({10, 10, 20, 20}, {200, 100, 50, 255});
        s->commit(QStringLiteral("Pixels"));
        bool seen = false;
        QTimer::singleShot(0, qApp, [&] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            const auto close = qScopeGuard([d] { d->reject(); });
            seen = true;
            const auto sliders = d->findChildren<ScaledSlider*>();
            QCOMPARE(int(sliders.size()), 5);
            for (ScaledSlider* one : sliders) {
                QCOMPARE(int(one->scale()), int(TrackScale::Linear));
                auto* field = one->parentWidget()->findChild<QSpinBox*>();
                QVERIFY(field);
                QCOMPARE(one->minimum(), field->minimum());
                QCOMPARE(one->maximum(), field->maximum());
                QVERIFY(!one->accessibleName().isEmpty());
                field->setValue(field->minimum() + 7);
                QCOMPARE(one->value(), field->value());
            }
            auto* low = d->findChild<ScaledSlider*>(QStringLiteral("waveLenMinSlider"));
            auto* high = d->findChild<ScaledSlider*>(QStringLiteral("waveLenMaxSlider"));
            low->setValue(10), high->setValue(50);
            low->setValue(300);
            QCOMPARE(high->value(), 301);
            high->setValue(100);
            QCOMPARE(low->value(), 99);
            QCOMPARE(low->parentWidget()->findChild<QSpinBox*>()->value(), 99);
        });
        w.command(QStringLiteral("filter.distort.wave"))->trigger();
        QVERIFY(seen);
    }

    // L'alerte de plage de ces filtres demande une valeur, celle des autres un entier ou un nombre, aux limites sans séparateur
    // de milliers (PhotoCraft, range_rows)
    void filterAlertsAskForAValue()
    {
        const QLocale was;
        const auto back = qScopeGuard([&] { QLocale::setDefault(was); });
        QLocale::setDefault(QLocale(QLocale::French, QLocale::France));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, false)->session();
        s->doc().layer(0).pixels.fillRect({10, 10, 20, 20}, {200, 100, 50, 255});
        s->commit(QStringLiteral("Pixels"));
        const struct {
            const char* command;
            int field;
            const char *typed, *want;
        } cases[] = {{"filter.distort.spherize", 0, "200", "Une valeur comprise entre -100 et 100 est requise."},
                     {"filter.distort.pinch", 0, "200", "Une valeur comprise entre -100 et 100 est requise."},
                     {"filter.distort.twirl", 0, "2000", "Une valeur comprise entre -999 et 999 est requise."},
                     {"filter.distort.ripple", 0, "2000", "Une valeur comprise entre -999 et 999 est requise."},
                     {"filter.render.fibers", 0, "90", "Une valeur comprise entre 1 et 64 est requise."},
                     {"filter.render.lensFlare", 0, "900", "Une valeur comprise entre 10 et 300 est requise."},
                     {"filter.blur.boxBlur", 0, "5000", "Un entier compris entre 1 et 2000 est requis."},
                     {"filter.sharpen.unsharpMask", 1, "5000", "Un nombre compris entre 0,1 et 1000,0 est requis."}};
        for (const auto& k : cases) {
            QString text;
            QTimer::singleShot(0, qApp, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                const auto close = qScopeGuard([d] { d->reject(); });
                const auto fields = d->findChildren<QDoubleSpinBox*>();
                QVERIFY(fields.size() > k.field);
                QDoubleSpinBox* field = fields[k.field];
                d->activateWindow();
                field->setFocus();
                QTRY_VERIFY(field->hasFocus());
                field->selectAll();
                QTest::keyClicks(field, QLatin1String(k.typed));
                QTest::keyClick(field, Qt::Key_Tab);
                QMessageBox* box = nullptr;
                QTRY_VERIFY((box = d->findChild<QMessageBox*>(QStringLiteral("rangeAlert"))));
                text = box->text();
                box->close();
            });
            w.command(QLatin1String(k.command))->trigger();
            QVERIFY2(text.replace(QChar(0x2212), QLatin1Char('-')).startsWith(QString::fromUtf8(k.want)), qPrintable(QLatin1String(k.command) + QLatin1Char(' ') + text));
        }
    }

    // Masque de texte en cours de saisie : les pastilles montrent « ? », noir sur blanc, et la couleur choisie ne change rien
    // (PhotoCraft #12081, #19548)
    void maskTextHasNoColour()
    {
        MainWindow w;
        w.resize(1600, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        if (!w.characterPanel()->isVisible()) w.command(QStringLiteral("window.panel.character"))->trigger();
        auto* panel = w.characterPanel()->findChild<QToolButton*>(QStringLiteral("characterColor"));
        QVERIFY(panel);
        for (const Tool tool : {Tool::HorizontalTypeMask, Tool::VerticalTypeMask}) {
            w.setTool(tool);
            QToolButton* bar = nullptr;
            for (auto* b : w.findChildren<QToolButton*>(QStringLiteral("textColor")))
                if (b->isVisible()) bar = b;
            QVERIFY(bar);
            QCOMPARE(bar->text(), QString());
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({150, 100}).toPoint());
            QVERIFY(canvas->isTypingMask());
            QTest::keyClicks(canvas, QStringLiteral("AB"));
            canvas->setTextSelection(0, 2);
            const auto content = *canvas->editedContent();
            const int history = canvas->session()->history().index();
            const QColor foreground = w.tools().foreground;
            for (QToolButton* well : {bar, panel}) {
                QTRY_COMPARE(well->text(), QStringLiteral("?"));
                QVERIFY(well->styleSheet().contains(QStringLiteral("#ffffff")));
                QVERIFY(pick([&] { well->click(); }, Qt::red, true));
                QVERIFY(*canvas->editedContent() == content);
                QCOMPARE(canvas->session()->history().index(), history);
                QCOMPARE(w.tools().foreground, foreground);
            }
            canvas->cancelText();
            QTRY_COMPARE(bar->text(), QString());
            QTRY_COMPARE(panel->text(), QString());
        }
    }

    // Un noir choisi en TSL garde sa teinte et sa saturation au sélecteur suivant ; validé en hexadécimal, il les oublie
    // (PhotoCraft #19690)
    void blackKeepsItsHue()
    {
        const auto hsb = [](const ColorPickerDialog& d) {
            std::array<int, 3> v{};
            const char* names[] = {"pickerH", "pickerS", "pickerB"};
            for (size_t i = 0; i < 3; ++i) v[i] = d.findChild<QSpinBox*>(QLatin1String(names[i]))->value();
            return v;
        };
        {
            ColorPickerDialog d(Qt::red, nullptr, {});
            d.findChild<QSpinBox*>(QStringLiteral("pickerH"))->setValue(220);
            d.findChild<QSpinBox*>(QStringLiteral("pickerB"))->setValue(0);
            QCOMPARE(d.color().rgb(), QColor(Qt::black).rgb());
            d.accept();
        }
        {
            ColorPickerDialog d(Qt::black, nullptr, {});
            QCOMPARE(hsb(d), (std::array{220, 100, 0}));
            d.reject();
        }
        {
            ColorPickerDialog d(Qt::white, nullptr, {});
            d.setColor(Qt::black);
            d.accept();
        }
        ColorPickerDialog d(Qt::black, nullptr, {});
        QVERIFY(hsb(d)[0] != 220 && hsb(d)[1] == 0);
    }

    // Déplacement basé sur le contenu : refusé en Couleurs indexées, sans étape (PhotoCraft #12181)
    void contentMoveRefusesIndexed()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 120, true);
        Session* s = canvas->session();
        const auto refused = [&](img::ColorMode mode) {
            return CanvasWidget::formatRefusal(Tool::ContentAwareMove, {mode, img::SampleType::U8});
        };
        QVERIFY(refused(img::ColorMode::Indexed).contains(QStringLiteral("couleurs indexées")));
        for (const auto mode : {img::ColorMode::Rgb, img::ColorMode::Bitmap, img::ColorMode::Duotone, img::ColorMode::Multichannel}) QVERIFY(refused(mode).isEmpty());
        s->doc().color.format.mode = img::ColorMode::Indexed;
        w.setTool(Tool::ContentAwareMove);
        w.tools().patch.transformOnDrop = false;
        s->combineSelection(img::Mask::rect(200, 120, {40, 40, 20, 20}), img::Mask::Op::Replace, {});
        const int steps = s->history().index();
        QSignalSpy said(canvas, &CanvasWidget::refused);
        const auto at = [canvas](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(50, 50));
        QTest::mouseMove(canvas, at(120, 50));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(120, 50));
        QCOMPARE(said.size(), 1);
        QCOMPARE(s->history().index(), steps);
    }
};

static const UiTestsIn<UiTest420Peinture> registered;
#include "test_420_peinture.moc"

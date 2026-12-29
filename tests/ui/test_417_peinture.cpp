#include "common.h"

#include "actionspanel.h"
#include "core/gradientpresets.h"
#include "core/nativepixels.h"
#include "gradientpicker.h"
#include "mainwindow_p.h"

class UiTest417Peinture : public UiTests {
    Q_OBJECT

    static QStringList names(const Session& s)
    {
        QStringList out;
        for (const img::AlphaChannel& c : s.doc().channels) out << QString::fromStdString(c.name);
        return out;
    }
    static int row(const Session& s, const char* name) { return img::alphaBase(s.doc()) + int(names(s).indexOf(QLatin1String(name))); }
    static std::unique_ptr<Session> alpha()
    {
        img::Document doc(20, 20);
        doc.addLayer("Image");
        doc.layer(0).pixels.fillRect({0, 0, 20, 20}, {200, 100, 50, 255});
        auto s = std::make_unique<Session>(std::move(doc), QStringLiteral("Image"));
        s->newChannel(QString());
        s->selectChannel(-1, false);
        return s;
    }

private slots:
    // Dispersion : une carte lue d'un fichier doit être en 8 bits par couche (PhotoCraft #29512)
    void displaceMapDepth()
    {
        QTemporaryDir dir;
        const auto file = [&](QImage::Format format, const char* name) {
            QImage im(32, 32, format);
            im.fill(Qt::white);
            const QString path = dir.filePath(QLatin1String(name));
            return im.save(path) ? path : QString();
        };
        const QString deep = file(QImage::Format_RGBA64, "seize.png"), eight = file(QImage::Format_ARGB32, "huit.png");
        QVERIFY(!deep.isEmpty() && !eight.isEmpty());
        MainWindow w;
        w.show();
        Session* s = w.newDocument(32, 32, false)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 16, 32}, {200, 100, 50, 255});
        s->commit(QStringLiteral("Pixels"));
        const int steps = s->history().count();
        QString said;
        QTimer::singleShot(0, &w, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) said = box->text(), box->accept();
        });
        QVERIFY(!w.displaceWith(deep));
        QVERIFY2(said.contains(QStringLiteral("8 bits par couche")), qPrintable(said));
        QCOMPARE(s->history().count(), steps);
        bool dispersion = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            dispersion = !qobject_cast<QMessageBox*>(dlg);
            dlg->reject();
        });
        w.displaceWith(eight);
        QVERIFY(dispersion);
    }

    // Remplir un masque à 50 % : la moitié exacte descend (PhotoCraft #17486)
    void maskFillHalfRoundsDown()
    {
        const auto s = alpha();
        s->selectChannel(row(*s, qPrintable(names(*s)[0])), false);
        QVERIFY(s->fill(img::Rgba8{255, 255, 255, 255}, {}, QStringLiteral("Remplir")));
        img::FillOptions half;
        half.opacity = 0.5f;
        QVERIFY(s->fill(img::Rgba8{0, 0, 0, 255}, half, QStringLiteral("Remplir")));
        float dose = 0;
        img::readMaskRow(s->doc().channels[0].plane, 5, 5, 1, &dose);
        QCOMPARE(qRound(dose * 255), 127);
    }

    // Dégradés hérités : onze sous-groupes ajoutés à la suite, une fois de plus à chaque appel (PhotoCraft #17550)
    void legacyGradientGroup()
    {
        const img::GradientGroup legacy = img::legacyGradients();
        std::vector<size_t> sizes;
        for (const auto& g : legacy.subgroups) sizes.push_back(g.items.size());
        QCOMPARE(sizes, (std::vector<size_t>{16, 16, 13, 5, 16, 11, 8, 38, 14, 5, 4}));
        QVERIFY(legacy.items.empty());
        for (const auto& g : legacy.subgroups)
            for (const auto& p : g.items) QVERIFY2(!p.name.empty() && p.colors.size() >= 2 && p.colors.front().location == 0 && p.colors.back().location == 1, p.name.c_str());
        GradientStore& store = GradientStore::instance();
        store.reset();
        const auto restore = qScopeGuard([&] { store.reset(); });
        const size_t before = store.groups().size();
        MainWindow w;
        auto* panel = w.panel(QStringLiteral("gradients"))->findChild<GradientPicker*>();
        QVERIFY(panel);
        for (size_t n = 1; n <= 2; ++n) {
            QMenu menu;
            panel->fillMenu(menu);
            auto* append = menu.findChild<QAction*>(QStringLiteral("gradientsAppendLegacy"));
            QVERIFY(append && append->isEnabled());
            append->trigger();
            QCOMPARE(store.groups().size(), before + n);
            QCOMPARE(store.groups().back().subgroups, legacy.subgroups);
            QCOMPARE(store.groups().back().name, legacy.name); // sans numéro, à la différence des dégradés par défaut
        }
        // Gardés d'une séance à l'autre, sous-groupes compris
        store.reload();
        QCOMPARE(store.groups().size(), before + 2);
        const auto& kept = store.groups()[before];
        QCOMPARE(kept.name, legacy.name);
        QCOMPARE(kept.subgroups.size(), size_t(11));
        for (size_t i = 0; i < 11; ++i) {
            QCOMPARE(kept.subgroups[i].name, legacy.subgroups[i].name);
            QCOMPARE(kept.subgroups[i].items.size(), sizes[i]);
        }
        QVERIFY(kept.subgroups[0].items[0].colors[0].source == img::GradientPreset::Source::Foreground);
    }

    // Doigt sous 100 % : le transport mesuré ne vaut que pour une pointe ronde simple et toutes les couches (PhotoCraft #12956)
    void smudgeDecayOnlyWhereMeasured()
    {
        const auto smear = [](const std::function<void(img::BrushSettings&, img::RetouchSettings&)>& change) {
            img::Document doc(120, 60);
            doc.addLayer("Image");
            doc.layer(0).pixels.fillRect({0, 0, 50, 60}, {220, 40, 20, 255});
            doc.layer(0).pixels.fillRect({50, 0, 70, 60}, {20, 60, 210, 255});
            img::BrushSettings b;
            b.size = 20;
            b.pressureSize = false;
            img::RetouchSettings r{.kind = img::RetouchKind::Smudge, .strength = 0.6f};
            change(b, r);
            img::RetouchStroke s(doc.layer(0), b, r, {0, 0, 120, 60});
            s.begin(40, 30, 1);
            s.lineTo(90, 30, 1);
            std::vector<img::Rgba8> out;
            for (int x = 0; x < 120; ++x) out.push_back(doc.layer(0).pixels.pixel(x, 30));
            return out;
        };
        const auto plain = smear([](auto&, auto&) {});
        QVERIFY(plain == smear([](auto&, auto&) {}));
        QVERIFY(plain != smear([](auto&, auto& r) { r.someChannels = true; }));
        const auto old = smear([](auto&, auto& r) { r.someChannels = true; });
        QVERIFY(old == smear([](auto& b, auto&) { b.wetEdges = true; }));
        QVERIFY(old == smear([](auto& b, auto&) { b.buildUp = true; }));
        QVERIFY(plain != smear([](auto& b, auto&) { b.noise = true; }));
        QVERIFY(plain != smear([](auto& b, auto&) { b.aliased = true; }));
        QVERIFY(plain != smear([](auto& b, auto&) { b.pressureOpacity = true; }));
    }

    // Le nom d'une forme définie s'arrête à 240 unités UTF-16 (PhotoCraft #18231)
    void brushNameLimit()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(40, 40, true)->session();
        s->doc().layer(0).pixels.fillRect({10, 10, 10, 10}, {0, 0, 0, 255});
        int length = 0;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            if (auto* edit = dlg->findChild<QLineEdit*>()) {
                edit->clear();
                QTest::keyClicks(edit, QString(300, QLatin1Char('a')));
                length = int(edit->text().size());
            }
            dlg->reject();
        });
        w.command(QStringLiteral("edit.defineBrushPreset"))->trigger();
        QCOMPARE(length, 240);
    }

    // Teinte/Saturation : sept pastilles choisissent la plage, son centre s'écrit au-dessus de Teinte (PhotoCraft #14753)
    void hueRangeSwatches()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        Session* s = w.newDocument(40, 40, true)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 40, 40}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Rouge"));
        bool seen = false;
        QTimer::singleShot(20, &w, [&] {
            auto* dlg = qobject_cast<AdjustDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            auto* range = dlg->findChild<QComboBox*>("range");
            auto* centre = dlg->findChild<QLabel*>("hueCentre");
            auto* disc = dlg->findChild<QToolButton*>("hueColorize");
            std::vector<QToolButton*> swatches;
            for (int i = 0; i < 7; ++i) swatches.push_back(dlg->findChild<QToolButton*>(QStringLiteral("hueRange%1").arg(i)));
            QVERIFY(range && centre && disc && std::ranges::all_of(swatches, [](auto* b) { return b && b->isVisible(); }));
            QVERIFY(!range->isVisible() && !disc->isVisible() && !centre->isVisible() && swatches[0]->isChecked());
            // Moitié gauche et moitié droite de la pastille, puis le point sous elle
            const auto at = [](QToolButton* b, int x, int y) {
                const QPixmap shot = b->grab();
                return shot.toImage().pixelColor(qRound(x * shot.devicePixelRatio()), qRound(y * shot.devicePixelRatio()));
            };
            const auto near = [](const QColor& a, const QColor& b) { return std::abs(a.red() - b.red()) < 6 && std::abs(a.green() - b.green()) < 6 && std::abs(a.blue() - b.blue()) < 6; };
            QVERIFY(near(at(swatches[1], 8, 11), Qt::red) && near(at(swatches[1], 14, 11), Qt::red));
            swatches[5]->click();
            QCOMPARE(range->currentIndex(), 5);
            QVERIFY(swatches[5]->isChecked() && !swatches[0]->isChecked() && centre->isVisible());
            QCOMPARE(centre->text(), QStringLiteral("240°"));
            swatches[1]->click();
            QCOMPARE(centre->text(), QStringLiteral("0°"));
            auto fields = dlg->findChildren<QDoubleSpinBox*>();
            QVERIFY(centre->mapTo(dlg, QPoint()).y() < fields[0]->mapTo(dlg, QPoint()).y());
            const QColor under = at(swatches[1], 11, 24);
            fields[0]->setValue(30);
            QCOMPARE(centre->text(), QStringLiteral("0° / 30°"));
            QVERIFY(near(at(swatches[1], 8, 11), Qt::red) && near(at(swatches[1], 14, 11), QColor(255, 128, 0)));
            QVERIFY(at(swatches[1], 11, 24) != under);
            fields[0]->setValue(-30);
            QCOMPARE(centre->text(), QStringLiteral("0° / 330°"));
            if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) dlg->grab().save(dir + QStringLiteral("/teinte-pastilles.png"));
            // Redéfinir : une seule pastille, dans sa couleur
            dlg->findChild<QCheckBox*>("colorize")->setChecked(true);
            QVERIFY(disc->isVisible() && !centre->isVisible() && std::ranges::none_of(swatches, [](auto* b) { return b->isVisible(); }));
            fields[0]->setValue(120);
            fields[1]->setValue(100);
            const QColor green = at(disc, 11, 11);
            QVERIFY(green.green() > green.red() + 64 && green.green() > green.blue() + 64);
            dlg->findChild<QCheckBox*>("colorize")->setChecked(false);
            QVERIFY(swatches[0]->isVisible() && swatches[0]->isChecked() && !disc->isVisible());
            seen = true;
        });
        w.command(QStringLiteral("image.adjustments.hueSaturation"))->trigger();
        QVERIFY(seen);
    }

    // Gomme magique en CMJN et Lab 8 bits : la Tolérance se compare sur les couches du document (PhotoCraft #18066, #23972)
    void magicEraserStoredLevels()
    {
        const auto erased = [](img::ColorMode mode, const std::vector<std::array<int, 4>>& patches, int tolerance) {
            const int n = static_cast<int>(patches.size());
            img::Document doc(n, 1);
            doc.color.format = {mode, img::SampleType::U8};
            doc.addLayer("Image");
            img::Layer& layer = doc.layer(0);
            layer.pixels.setColor(std::make_shared<const img::DocumentColor>(doc.color));
            std::vector<float> px;
            for (const auto& p : patches) {
                for (int c = 0; c < doc.color.format.colors(); ++c) px.push_back(static_cast<float>(p[static_cast<size_t>(c)]) / 255);
                px.push_back(1);
            }
            img::writeNative(layer.pixels, doc.color, {0, 0, n, 1}, px.data());
            Session s(std::move(doc), QStringLiteral("Image"));
            s.magicEraser({0, 0}, tolerance, false, false, false, 100, {255, 255, 255, 255});
            QString out;
            for (int x = 0; x < n; ++x) out += s.doc().layer(0).pixels.pixel(x, 0).a < 128 ? QLatin1Char('1') : QLatin1Char('0');
            return out;
        };
        // Encres autour de (100, 80, 60, 40) : une encre seule, 58 est pris et 62 ne l'est pas à 50
        QCOMPARE(erased(img::ColorMode::Cmyk, {{100, 80, 60, 40}, {100, 94, 60, 40}}, 10), QStringLiteral("10"));
        QCOMPARE(erased(img::ColorMode::Cmyk, {{100, 80, 60, 40}, {158, 80, 60, 40}, {162, 80, 60, 40}, {42, 80, 60, 40}, {38, 80, 60, 40}, {100, 138, 60, 40}, {100, 142, 60, 40},
                                               {100, 80, 118, 40}, {100, 80, 122, 40}, {100, 80, 2, 40}}, 50), QStringLiteral("1101010101"));
        // Lab : 10 niveaux de clarté pris à 10, 11 non ; deux couches opposées comptent par leur demi-écart
        QCOMPARE(erased(img::ColorMode::Lab, {{128, 128, 128, 0}, {138, 128, 128, 0}, {139, 128, 128, 0}, {128, 134, 122, 0}, {128, 132, 124, 0}}, 10), QStringLiteral("11001"));
    }

    // Crayon en 32 bits : disques mesurés, plus petits de 2,5 pixels de rayon ; 8 et 16 bits et les autres tailles inchangés (PhotoCraft #17560)
    void floatPencilTip()
    {
        const auto box = [](img::ColorMode mode, img::SampleType sample, float size) {
            img::Document doc(100, 100);
            doc.color.format = {mode, sample};
            doc.addLayer("Image");
            doc.layer(0).pixels.setColor(std::make_shared<const img::DocumentColor>(doc.color));
            img::BrushSettings b;
            b.size = size;
            b.hardness = 1;
            b.aliased = true;
            b.pressureSize = false;
            {
                img::BrushStroke s(doc.layer(0), b, img::Rgba8{0, 0, 0, 255}, false, {0, 0, 100, 100});
                s.begin(49.4f, 49.4f, 1);
            }
            QRect out;
            for (int y = 0; y < 100; ++y)
                for (int x = 0; x < 100; ++x)
                    if (doc.layer(0).pixels.pixel(x, y).a) out |= QRect(x, y, 1, 1);
            return out;
        };
        using enum img::ColorMode;
        for (const auto mode : {Rgb, Grayscale}) {
            const std::pair<float, QRect> measured[] = {{1, {49, 49, 1, 1}}, {2, {}}, {3, {49, 49, 1, 1}}, {4, {}}, {9, {47, 47, 5, 5}}, {13, {45, 45, 9, 9}}, {21, {41, 41, 17, 17}}, {50, {27, 27, 44, 44}}};
            for (const auto& [size, want] : measured) QCOMPARE(box(mode, img::SampleType::F32, size), want);
            QCOMPARE(box(mode, img::SampleType::F32, 11), QRect(44, 44, 11, 11));
            QCOMPARE(box(mode, img::SampleType::U16, 9), QRect(45, 45, 9, 9));
        }
    }

    // Un changement d'outil fait oublier la fin du trait : Maj + clic efface seul, sans ligne (PhotoCraft #17669)
    void toolSwitchForgetsTheLine()
    {
        MainWindow w;
        w.resize(1000, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(200, 100, true);
        QTRY_VERIFY(c->width() > 50);
        Session* s = c->session();
        s->addLayer();
        s->doc().layer(1).pixels.fillRect({0, 0, 200, 100}, {220, 30, 30, 255});
        s->notifyPixels(QRect(0, 0, 200, 100));
        s->commit(QStringLiteral("Remplir"));
        w.setTool(Tool::Eraser);
        w.tools().eraser.size = 10;
        w.tools().eraser.hardness = 1;
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        const auto alpha = [&](int x, int y) { return int(s->doc().layer(1).pixels.pixel(x, y).a); };
        QTest::mouseClick(c, Qt::LeftButton, {}, at(40, 30));
        QTest::mouseClick(c, Qt::LeftButton, Qt::ShiftModifier, at(140, 30));
        QVERIFY(alpha(40, 30) == 0 && alpha(90, 30) == 0);
        QTest::mouseClick(c, Qt::LeftButton, {}, at(40, 70));
        w.setTool(Tool::Brush);
        w.setTool(Tool::Eraser);
        QTest::mouseClick(c, Qt::LeftButton, Qt::ShiftModifier, at(140, 70));
        QVERIFY(alpha(40, 70) == 0 && alpha(140, 70) == 0);
        QCOMPARE(alpha(90, 70), 255);
    }

    // Sélecteur de dégradé de l'outil : roue dentée, bouton Nouveau et cinq vues gardées (PhotoCraft #18646)
    void gradientPickerGear()
    {
        QSettings().remove(QStringLiteral("gradientPickerView"));
        GradientStore& store = GradientStore::instance();
        store.reset();
        const auto restore = qScopeGuard([&] { store.reset(); QSettings().remove(QStringLiteral("gradientPickerView")); });
        MainWindow w;
        w.resize(1220, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(100, 80, true);
        w.setTool(Tool::Gradient);
        auto* options = w.findChild<OptionsBar*>();
        auto* picker = options->findChild<GradientPicker*>(QStringLiteral("gradientPicker"));
        auto* gear = options->findChild<QToolButton*>(QStringLiteral("gradientPickerGear"));
        auto* popup = options->findChild<QToolButton*>(QStringLiteral("gradientPreview"))->menu();
        QVERIFY(picker && gear && gear->menu() && popup);
        const auto row = [&](const char* name) { return options->findChild<QAction*>(QStringLiteral("gradientPicker") + QLatin1String(name)); };
        const auto opens = [&] { emit gear->menu()->aboutToShow(); };
        // Un dégradé choisi : Renommer, Supprimer et Exporter s'ouvrent
        picker->clearSelection();
        picker->setCurrentItem(nullptr);
        opens();
        QVERIFY(!row("Rename")->isEnabled() && !row("Delete")->isEnabled() && !row("Export")->isEnabled() && row("Import")->isEnabled());
        const QString third = QString::fromStdString(store.groups()[0].items[2].name);
        picker->showPreset(third);
        opens();
        QVERIFY(row("Rename")->isEnabled() && row("Delete")->isEnabled() && row("Export")->isEnabled());
        // Vues : la grille ou la liste, retenue
        popup->popup(w.mapToGlobal(QPoint(50, 50)));
        QTRY_VERIFY(picker->isVisible());
        auto* grid = options->findChild<QAbstractItemView*>(QStringLiteral("presetGrid"));
        QVERIFY(grid && row("View3")->isChecked());
        for (int k : {1, 2, 0, 4, 3}) {
            row(qPrintable(QStringLiteral("View%1").arg(k)))->trigger();
            QCOMPARE(grid->isVisible(), k == 1 || k == 2);
            QCOMPARE(picker->isVisible(), k != 1 && k != 2);
            QCOMPARE(QSettings().value(QStringLiteral("gradientPickerView")).toInt(), k);
            QCOMPARE(picker->currentItem()->icon(0).isNull(), k == 0);
        }
        // Renommer, Nouveau, Supprimer, Ajouter les dégradés par défaut : la liste se ferme avant la question
        const auto answers = [&](const std::function<void(QDialog*)>& act) {
            QTimer::singleShot(0, &w, [&, act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                QVERIFY(!popup->isVisible());
                act(dlg);
            });
        };
        answers([](QDialog* d) { d->findChild<QLineEdit*>()->setText(QStringLiteral("Encre et papier")); d->accept(); });
        row("Rename")->trigger();
        QCOMPARE(store.groups()[0].items[2].name, std::string("Encre et papier"));
        const size_t before = store.groups()[0].items.size();
        answers([](QDialog* d) { d->findChild<QLineEdit*>()->setText(QStringLiteral("Mon dégradé")); d->accept(); });
        options->findChild<QToolButton*>(QStringLiteral("gradientPickerNew"))->click();
        QCOMPARE(store.groups()[0].items.size(), before + 1);
        QCOMPARE(store.groups()[0].items.back().name, std::string("Mon dégradé"));
        QCOMPARE(picker->currentItem()->text(0), QStringLiteral("Mon dégradé"));
        answers([](QDialog* d) { qobject_cast<QMessageBox*>(d)->button(QMessageBox::Yes)->click(); });
        row("Delete")->trigger();
        QCOMPARE(store.groups()[0].items.size(), before);
        const size_t groups = store.groups().size();
        answers([](QDialog* d) { d->reject(); });
        row("Defaults")->trigger();
        QCOMPARE(store.groups().size(), groups);
        answers([](QDialog* d) { qobject_cast<QMessageBox*>(d)->button(QMessageBox::Ok)->click(); });
        row("Defaults")->trigger();
        QCOMPARE(store.groups().size(), 2 * groups);
        QCOMPARE(store.groups()[groups].name, store.groups()[0].name + " 1");
    }

    // Incrustation en dégradé : Nouveau garde le dégradé de l'effet, Ajouter complète la bibliothèque (PhotoCraft #14911)
    void overlayGradientGear()
    {
        GradientStore& store = GradientStore::instance();
        store.reset();
        const auto restore = qScopeGuard([&] { store.reset(); });
        LayerStyleDialog::State state;
        auto style = std::make_shared<img::LayerStyle>();
        style->items.push_back(img::defaultEffect(img::FxKind::GradientOverlay));
        style->items.front().gradient.stops.front().second = {1, 0, 0};
        state.style = *style;
        LayerStyleDialog dialog(nullptr, state, img::FxKind::GradientOverlay, {});
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        const size_t items = store.groups()[0].items.size(), groups = store.groups().size();
        QTimer::singleShot(0, &dialog, [&] {
            auto* ask = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            QVERIFY(ask);
            ask->setTextValue(QStringLiteral("De l'effet"));
            ask->accept();
        });
        auto* create = dialog.findChild<QAction*>(QStringLiteral("overlayGradientNewRow"));
        QVERIFY(create);
        create->trigger();
        QCOMPARE(store.groups()[0].items.size(), items + 1);
        const img::GradientPreset& made = store.groups()[0].items.back();
        QCOMPARE(made.name, std::string("De l'effet"));
        QCOMPARE(made.colors.front().rgb, (std::array<float, 3>{1, 0, 0}));
        QTimer::singleShot(0, &dialog, [&] {
            auto* ask = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(ask);
            ask->button(QMessageBox::Ok)->click();
        });
        dialog.findChild<QAction*>(QStringLiteral("overlayGradientDefaults"))->trigger();
        QCOMPARE(store.groups().size(), 2 * groups);
    }

    // Soufflerie, Extrusion, Pointillisme, Mezzo-tinto et Carrelage se rouvrent sur leur dernier passage, même joué par une action
    // (PhotoCraft #29822, #31661, #32176, #30880, #27720)
    void seededFiltersFollowActions()
    {
        QSettings().remove(QStringLiteral("filter"));
        MainWindow w;
        w.show();
        Session* s = w.newDocument(60, 40, false)->session();
        s->doc().layer(0).pixels.fillRect({10, 5, 30, 20}, {200, 90, 30, 255});
        s->commit(QStringLiteral("Motif"));
        auto* panel = w.findChild<ActionsPanel*>();
        const auto sets = panel->sets();
        const auto restore = qScopeGuard([&] {
            panel->stop();
            panel->setSets(sets);
            QSettings().remove(QStringLiteral("filter"));
        });
        // Les réglages de la boîte ouverte ; « shift » les change tous d'un nombre de crans
        const auto fields = [](QDialog* dlg, int shift) {
            QStringList out;
            for (auto* f : dlg->findChildren<QDoubleSpinBox*>()) {
                if (f->objectName() == QLatin1String("filterPaneZoom")) continue;
                if (shift) f->setValue(f->minimum() + 10 + shift);
                out << QString::number(f->value());
            }
            for (auto* f : dlg->findChildren<QSpinBox*>()) {
                if (shift) f->setValue(f->minimum() + 10 + shift);
                out << QString::number(f->value());
            }
            for (auto* f : dlg->findChildren<QComboBox*>()) {
                if (f->objectName().startsWith(QLatin1String("filterPane"))) continue;
                if (shift) f->setCurrentIndex(shift % f->count());
                out << QString::number(f->currentIndex());
            }
            QHash<QObject*, QList<QRadioButton*>> choices;
            for (auto* b : dlg->findChildren<QRadioButton*>()) choices[b->group() ? static_cast<QObject*>(b->group()) : b->parent()] << b;
            if (shift)
                for (const auto& group : std::as_const(choices)) group[shift % group.size()]->setChecked(true);
            for (auto* b : dlg->findChildren<QRadioButton*>()) out << QString::number(b->isChecked());
            return out;
        };
        for (const char* id : {"filter.stylize.wind", "filter.stylize.extrude", "filter.pixelate.pointillize", "filter.pixelate.mezzotint", "filter.stylize.tiles"}) {
            const auto answer = [&](int shift, bool ok, QStringList* shown) {
                QTimer::singleShot(100, &w, [&fields, shift, ok, shown] {
                    auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    QVERIFY(dlg);
                    *shown = fields(dlg, shift);
                    if (ok) dlg->accept();
                    else dlg->reject();
                });
            };
            const auto run = [&](int shift, bool ok) {
                QStringList shown;
                answer(shift, ok, &shown);
                w.command(QLatin1String(id))->trigger();
                return shown;
            };
            panel->setSets({img::ActionSet{.name = "Essai", .actions = {img::Action{.name = "Filtre"}}}});
            panel->select({0, 0, -1});
            panel->startRecording();
            const QStringList recorded = run(1, true);
            panel->stop();
            const QStringList last = run(2, true);
            QVERIFY2(!recorded.isEmpty() && last != recorded, id);
            run(3, false); // annulé : ne compte pas
            QCOMPARE(run(0, false), last);
            QVERIFY(panel->playAction(0, 0));
            QCOMPARE(run(0, false), recorded);
        }
    }
};

static const UiTestsIn<UiTest417Peinture> registered;

#include "test_417_peinture.moc"

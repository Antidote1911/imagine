#include "common.h"

class UiTest10 : public UiTests {
    Q_OBJECT
private slots:
    void curvesPresetMenu()
    {
        const bool previousDialogs = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restoreDialogs = qScopeGuard([&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previousDialogs); });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto key = QStringLiteral("curves/presets");
        QSettings settings;
        const auto previous = settings.value(key);
        settings.remove(key);
        const auto cleanup = qScopeGuard([&] {
            if (previous.isValid()) settings.setValue(key, previous);
            else settings.remove(key);
        });
        MainWindow w;
        w.resize(1350, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* session = w.newDocument(80, 60, false)->session();
        auto& doc = session->doc();
        doc.layer(0).pixels.fillRect({0, 0, 80, 60}, {128, 128, 128, 255});
        session->pixelsChanged(QRect(0, 0, 80, 60));
        session->commit(QStringLiteral("Remplir"));
        const auto path = dir.filePath(QStringLiteral("Lumière.pcrv"));
        const auto saved = dir.filePath(QStringLiteral("Copie.pcrv"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(R"({"photoCraftCurvePreset":1,"curves":{"points":[[0,0],[128,200],[255,255]]}})");
        f.close();
        const auto choose = [&w](const QString& name) {
            QTimer::singleShot(0, &w, [name] {
                auto* dlg = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                QTimer::singleShot(3000, dlg, &QDialog::reject);
                auto* edit = dlg->findChild<QLineEdit*>("fileNameEdit");
                QVERIFY(edit);
                edit->setText(name);
                QMetaObject::invokeMethod(dlg, "accept", Qt::QueuedConnection);
            });
        };
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { dialog->reject(); });
            auto* presets = dialog->findChild<QComboBox*>("curvePreset");
            auto* remove = dialog->findChild<QAction*>("curvePresetDelete");
            auto* load = dialog->findChild<QAction*>("curvePresetLoad");
            auto* save = dialog->findChild<QAction*>("curvePresetSave");
            QVERIFY(presets && remove && load && save && !remove->isEnabled());
            choose(path);
            load->trigger();
            QCOMPARE(presets->currentText(), QStringLiteral("Lumière"));
            QTRY_COMPARE(doc.layer(0).pixels.pixel(25, 30).r, 200);
            QVERIFY(remove->isEnabled());
            choose(saved);
            save->trigger();
            QCOMPARE(presets->currentText(), QStringLiteral("Copie"));
            QVERIFY(QFileInfo::exists(saved));
            presets->setCurrentIndex(0);
            QTRY_COMPARE(doc.layer(0).pixels.pixel(25, 30).r, 128);
            presets->setCurrentIndex(2);
            QTRY_COMPARE(doc.layer(0).pixels.pixel(25, 30).r, 200);
            if (const auto out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty())
                dialog->grab().save(out + QStringLiteral("/courbes-parametres.png"));
            remove->trigger();
            QCOMPARE(presets->currentIndex(), 1);
            QVERIFY(QFileInfo::exists(path));
            QVERIFY(!remove->isEnabled());
        });
        const auto curves = w.command(QStringLiteral("image.adjustments.curves"));
        curves->trigger();
        QCOMPARE(doc.layer(0).pixels.pixel(25, 30).r, 128);
        QCOMPARE(settings.value(key).toList().size(), 1);
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            auto* presets = dialog->findChild<QComboBox*>("curvePreset");
            QCOMPARE(presets->count(), 3);
            presets->setCurrentIndex(2);
            QCOMPARE(presets->currentText(), QStringLiteral("Copie"));
            dialog->accept();
        });
        curves->trigger();
        QCOMPARE(doc.layer(0).pixels.pixel(25, 30).r, 200);
        session->undo();
        QCOMPARE(doc.layer(0).pixels.pixel(25, 30).r, 128);

        // Le fichier de Photoshop 28.1 est en version 5. Les coordonnées sont les mêmes qu'en version 4.
        img::CurveRecords channels{};
        channels[1] = {{0, 0}, {128 / 255.f, 182 / 255.f}, {1, 1}};
        channels[2] = {{0, 0}, {128 / 255.f, 86 / 255.f}, {1, 1}};
        channels[3] = {{0, 1}, {1, 0}};
        const auto acv = img::writeAcv(channels);
        QByteArray data(reinterpret_cast<const char*>(acv.data()), qsizetype(acv.size()));
        QVERIFY(!data.isEmpty());
        data[1] = 5;
        const auto v5 = dir.filePath(QStringLiteral("Croisé.ACV"));
        const auto v4 = dir.filePath(QStringLiteral("Retour.acv"));
        QFile input(v5);
        QVERIFY(input.open(QIODevice::WriteOnly));
        QCOMPARE(input.write(data), data.size());
        input.close();
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        auto sets = ActionsPanel::defaultSets();
        sets[0].actions.push_back(img::Action{.name = "Courbes"});
        panel->setSets(std::move(sets));
        panel->select({0, 0, -1});
        panel->startRecording();
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            auto* names = dialog->findChild<QComboBox*>("curvePreset");
            choose(v5);
            dialog->findChild<QAction*>("curvePresetLoad")->trigger();
            QCOMPARE(names->currentText(), QStringLiteral("Croisé"));
            dialog->findChild<QComboBox*>("channel")->setCurrentIndex(1);
            QTRY_COMPARE(doc.layer(0).pixels.pixel(25, 30), (img::Rgba8{182, 86, 127, 255}));
            choose(v4);
            dialog->findChild<QAction*>("curvePresetSave")->trigger();
            QCOMPARE(names->currentText(), QStringLiteral("Retour"));
            dialog->accept();
        });
        curves->trigger();
        panel->stop();
        QCOMPARE(doc.layer(0).pixels.pixel(25, 30), (img::Rgba8{182, 86, 127, 255}));
        QFile output(v4);
        QVERIFY(output.open(QIODevice::ReadOnly));
        data[1] = 4;
        QCOMPARE(output.readAll(), data);
        QCOMPARE(settings.value(key).toList().size(), 3);
        session->undo();
        settings.remove(key);
        panel->select({0, 0, -1});
        panel->play();
        QCOMPARE(doc.layer(0).pixels.pixel(25, 30), (img::Rgba8{182, 86, 127, 255}));
        session->undo();
        QCOMPARE(doc.layer(0).pixels.pixel(25, 30).r, 128);

        // Trois tables AMP distinctes, sans courbe composite. La relecture de la liste reste au crayon.
        QByteArray tables(768, '\0');
        for (int i = 0; i < 256; ++i) {
            tables[i] = static_cast<char>(255 - i);
            tables[i + 256] = static_cast<char>(i / 2);
            tables[i + 512] = static_cast<char>((i % 64) * 4);
        }
        const auto amp = dir.filePath(QStringLiteral("Crayon.amp"));
        const auto exported = dir.filePath(QStringLiteral("Copie.amp"));
        QFile map(amp);
        QVERIFY(map.open(QIODevice::WriteOnly));
        QCOMPARE(map.write(tables), tables.size());
        map.close();
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { dialog->reject(); });
            choose(amp);
            dialog->findChild<QAction*>("curvePresetLoad")->trigger();
            QVERIFY(dialog->findChild<QToolButton*>("curvePencilMode")->isChecked());
            QCOMPARE(dialog->findChild<QComboBox*>("curvePreset")->currentText(), QStringLiteral("Crayon"));
            dialog->findChild<QComboBox*>("channel")->setCurrentIndex(3);
            QTRY_COMPARE(doc.layer(0).pixels.pixel(25, 30), (img::Rgba8{127, 64, 0, 255}));
            if (qEnvironmentVariableIsSet("IMAGINE_CAPTURES"))
                dialog->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/courbes-amp.png"));
            choose(exported);
            dialog->findChild<QAction*>("curvePresetSave")->trigger();
        });
        curves->trigger();
        QCOMPARE(doc.layer(0).pixels.pixel(25, 30).r, 128);
        QFile result(exported);
        QVERIFY(result.open(QIODevice::ReadOnly));
        QCOMPARE(result.readAll(), tables);
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            auto* names = dialog->findChild<QComboBox*>("curvePreset");
            names->setCurrentIndex(names->findText(QStringLiteral("Crayon")));
            QVERIFY(dialog->findChild<QToolButton*>("curvePencilMode")->isChecked());
            dialog->accept();
        });
        curves->trigger();
        QCOMPARE(doc.layer(0).pixels.pixel(25, 30), (img::Rgba8{127, 64, 0, 255}));
        session->undo();
    }

    void clippingPreview()
    {
        MainWindow w;
        w.resize(1350, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(180, 90, false);
        canvas->zoomActual();
        auto* s = canvas->session();
        auto& doc = s->doc();
        doc.layer(0).pixels.fillRect({0, 0, 90, 90}, {0, 124, 255, 255});
        doc.layer(0).pixels.fillRect({90, 0, 90, 90}, {128, 128, 128, 255});
        s->pixelsChanged(QRect(0, 0, 180, 90));
        s->commit(QStringLiteral("Remplir"));
        const int before = s->history().count();
        const auto color = [&](int x) {
            const auto view = canvas->grab().toImage();
            return view.pixelColor((canvas->fromDoc({double(x), 45}) * view.devicePixelRatio()).toPoint());
        };
        const auto capture = [&](const QString& name) {
            if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
                canvas->grab().save(dir + QLatin1Char('/') + name + QStringLiteral(".png"));
        };
        const auto drag = [](QWidget* view, QPoint a, QPoint b, Qt::KeyboardModifiers mods) {
            QTest::mousePress(view, Qt::LeftButton, mods, a);
            QMouseEvent move(QEvent::MouseMove, b, view->mapToGlobal(b), Qt::NoButton, Qt::LeftButton, mods);
            QApplication::sendEvent(view, &move);
        };
        QTRY_COMPARE(color(30), QColor(0, 124, 255));
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { dialog->reject(); });
            auto* option = dialog->findChild<QCheckBox*>("curvesClipping");
            auto* curve = dialog->findChild<QWidget*>("curve");
            QVERIFY(curve && option && option->isEnabled());
            option->setChecked(true);
            const int left = (curve->width() - curve->height()) / 2; // le tracé, carré, est au milieu
            QVERIFY(left >= 0 && curve->height() == 258);
            drag(curve, {left + 1, 257}, {left + 26, 257}, {});
            QTRY_COMPARE(color(30), QColor(0, 255, 255));
            QCOMPARE(color(130), QColor(Qt::white));
            capture(QStringLiteral("courbes-noirs"));
            QTest::mouseRelease(curve, Qt::LeftButton, {}, {left + 26, 257});
            QTRY_VERIFY(color(30).green() < 200);
            drag(curve, {left + 257, 1}, {left + 232, 1}, {});
            QTRY_COMPARE(color(30), QColor(0, 0, 255));
            QCOMPARE(color(130), QColor(Qt::black));
            capture(QStringLiteral("courbes-blancs"));
            QTest::mouseRelease(curve, Qt::LeftButton, {}, {left + 232, 1});
            QTRY_VERIFY(color(30).green() > 0);
            QVERIFY(doc.layer(0).pixels.pixel(30, 45).g > 0 && doc.layer(0).pixels.pixel(30, 45).g < 255);
        });
        w.command(QStringLiteral("image.adjustments.curves"))->trigger();
        QCOMPARE(s->history().count(), before);
        QTRY_COMPARE(color(30), QColor(0, 124, 255));
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            auto* input = dialog->findChild<QWidget*>("levelsInputBar");
            QVERIFY(input);
            drag(input, {6, 105}, {38, 105}, Qt::AltModifier);
            QTRY_COMPARE(color(30), QColor(0, 255, 255));
            QTest::mouseRelease(input, Qt::LeftButton, Qt::AltModifier, {38, 105});
            QTRY_VERIFY(color(30).green() < 120);
            dialog->accept();
        });
        w.command(QStringLiteral("image.adjustments.levels"))->trigger();
        QCOMPARE(s->history().count(), before + 1);
        const auto pixel = doc.layer(0).pixels.pixel(30, 45);
        QVERIFY(pixel.g > 0 && pixel.g < 120);
        QCOMPARE(color(30), QColor(0, pixel.g, 255));
        s->undo();
        QTRY_COMPARE(color(30), QColor(0, 124, 255));
    }

    void curvesPencil()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(20, 10, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 20, 10}, {200, 100, 0, 255});
        s->pixelsChanged(QRect(0, 0, 20, 10));
        s->commit(QStringLiteral("Remplir"));
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto closeAnyway = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            auto* smooth = dlg->findChild<QPushButton*>(QStringLiteral("curvesSmooth"));
            QVERIFY(smooth && !smooth->isEnabled());
            dlg->findChild<QToolButton*>(QStringLiteral("curvePencilMode"))->click();
            QVERIFY(smooth->isEnabled());
            QWidget* curve = dlg->findChild<QWidget*>(QStringLiteral("curve"));
            // Un trait de gauche à droite, tout en haut : tout devient blanc
            QTest::mousePress(curve, Qt::LeftButton, {}, QPoint(1, 1));
            for (int x = 20; x < curve->width(); x += 20) {
                QMouseEvent move(QEvent::MouseMove, QPointF(x, 1), curve->mapToGlobal(QPointF(x, 1)), Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(curve, &move);
            }
            QTest::mouseRelease(curve, Qt::LeftButton, {}, QPoint(curve->width() - 2, 1));
            QTRY_COMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{255, 255, 255, 255}));
            // Maj + clic en bas à droite : un segment droit, du blanc au noir ; 200 descend
            QTest::mouseClick(curve, Qt::LeftButton, {}, QPoint(curve->width() / 2, 1));
            QTest::mouseClick(curve, Qt::LeftButton, Qt::ShiftModifier, QPoint(curve->width() - 2, curve->height() - 2));
            QTRY_VERIFY(d.layer(0).pixels.pixel(5, 5).r < 150);
            const int before = d.layer(0).pixels.pixel(5, 5).r;
            smooth->click(); // 200 est sur la partie droite du segment : il ne bouge pas
            QTest::qWait(20);
            QVERIFY(std::abs(d.layer(0).pixels.pixel(5, 5).r - before) <= 1);
            // Retour aux points : la courbe garde à peu près la même forme
            dlg->findChild<QToolButton*>(QStringLiteral("curvePointsMode"))->click();
            QVERIFY(!smooth->isEnabled());
            QTRY_VERIFY(std::abs(d.layer(0).pixels.pixel(5, 5).r - before) <= 8);
            if (qEnvironmentVariableIsSet("IMAGINE_CAPTURES")) {
                dlg->findChild<QToolButton*>(QStringLiteral("curvePencilMode"))->click();
                dlg->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/courbes-crayon.png"));
            }
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.curves"))->trigger();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Courbes"));
        QVERIFY(d.layer(0).pixels.pixel(5, 5).r < 150);
    }

    // Éditeur de dégradé : ouvert depuis l'outil Dégradé, la Courbe de transfert et le remplissage en dégradé
    void gradientEditor()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        QTest::keyClick(&w, Qt::Key_G);
        w.tools().tool = Tool::Gradient;
        w.tools().foreground = Qt::black;
        w.tools().background = Qt::white;
        auto* preview = w.findChild<OptionsBar*>()->findChild<QToolButton*>(QStringLiteral("gradientPreview"));
        QVERIFY(preview);
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("gradientEditor"));
            const auto closeAnyway = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            if (qEnvironmentVariableIsSet("IMAGINE_CAPTURES"))
                dlg->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/editeur-degrade.png"));
            auto* bar = dlg->findChild<GradientBar*>(QStringLiteral("gradientBar"));
            QVERIFY(bar);
            QCOMPARE(bar->gradient().colors.size(), size_t{2});
            // Un clic sous la barre, aux deux tiers (au milieu se trouve le losange du milieu) : un arrêt de couleur
            const QRect r = bar->barRect();
            QTest::mouseClick(bar, Qt::LeftButton, {}, QPoint(r.left() + r.width() * 2 / 3, r.bottom() + 8));
            QCOMPARE(bar->gradient().colors.size(), size_t{3});
            QCOMPARE(bar->selection().index, 1);
            static_cast<ColorSwatch*>(dlg->findChild<QPushButton*>(QStringLiteral("stopColor")))->setColor(QColor(255, 0, 0));
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("colorLocation"))->setValue(25);
            QCOMPARE(bar->gradient().colors[1].source, img::GradientPreset::Source::Rgb);
            QVERIFY(std::abs(bar->gradient().colors[1].location - 0.25f) < 1e-4f);
            // Milieu du premier segment à 30 %
            bar->select({GradientBar::Row::Color, 0, true});
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("colorLocation"))->setValue(30);
            QVERIFY(std::abs(bar->gradient().colorMidpoints[0] - 0.3f) < 1e-4f);
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("gradientSmoothness"))->setValue(50);
            // Un arrêt d'opacité à 40 % au milieu, puis tiré loin de la barre : supprimé
            QTest::mouseClick(bar, Qt::LeftButton, {}, QPoint(r.left() + r.width() * 2 / 3, r.top() - 6));
            QCOMPARE(bar->gradient().opacity.size(), size_t{3});
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("stopOpacity"))->setValue(40);
            QVERIFY(std::abs(bar->gradient().opacity[1].second - 0.4f) < 1e-4f);
            const QPoint at = bar->markerPoint(bar->selection());
            QTest::mousePress(bar, Qt::LeftButton, {}, at);
            QMouseEvent move(QEvent::MouseMove, QPointF(at.x(), at.y() - 60), bar->mapToGlobal(QPointF(at.x(), at.y() - 60)), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(bar, &move);
            QTest::mouseRelease(bar, Qt::LeftButton, {}, QPoint(at.x(), at.y() - 60));
            QCOMPARE(bar->gradient().opacity.size(), size_t{2});
            dlg->accept();
        });
        w.tools().gradient.classic = true; // en mode Dégradé, un clic seul ouvre le sélecteur (PhotoCraft #28938)
        preview->click();
        w.tools().gradient.classic = false;
        const img::GradientPreset& g = w.tools().gradient.preset;
        QCOMPARE(g.colors.size(), size_t{3});
        QCOMPARE(g.colors[1].rgb, (std::array<float, 3>{1, 0, 0}));
        QVERIFY(std::abs(g.smoothness - 0.5f) < 1e-4f && std::abs(g.colorMidpoints[0] - 0.3f) < 1e-4f);
        // Courbe de transfert : un dégradé prédéfini choisi dans l'éditeur, puis la méthode Perceptive
        d.layer(0).pixels.fillRect({0, 0, 40, 30}, {128, 128, 128, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto closeAnyway = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            QTRY_VERIFY(std::abs(d.layer(0).pixels.pixel(5, 5).r - 128) <= 2); // noir → blanc : le gris reste
            auto* method = dlg->findChild<QComboBox*>(QStringLiteral("gradientMethod"));
            QVERIFY(method && method->isEnabled() && method->count() == 4);
            method->setCurrentIndex(0); // Perceptive : plus sombre au milieu
            QTRY_VERIFY(d.layer(0).pixels.pixel(5, 5).r < 110);
            method->setCurrentIndex(2);
            QTRY_VERIFY(std::abs(d.layer(0).pixels.pixel(5, 5).r - 128) <= 2);
            QTimer::singleShot(0, [&] {
                auto* editor = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(editor && editor->objectName() == QStringLiteral("gradientEditor"));
                const auto closeEditor = qScopeGuard([editor] {
                    if (editor->isVisible()) editor->reject();
                });
                auto* bar = editor->findChild<GradientBar*>(QStringLiteral("gradientBar"));
                bar->select({GradientBar::Row::Color, 0, true});
                editor->findChild<QDoubleSpinBox*>(QStringLiteral("colorLocation"))->setValue(25); // le gris du milieu s'éclaircit
                QTRY_VERIFY(d.layer(0).pixels.pixel(5, 5).r > 150);
                editor->accept();
            });
            dlg->findChild<QWidget*>(QStringLiteral("gradientStrip"))->setFocus();
            QTest::mouseClick(dlg->findChild<QWidget*>(QStringLiteral("gradientStrip")), Qt::LeftButton);
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.gradientMap"))->trigger();
        QVERIFY(d.layer(0).pixels.pixel(5, 5).r > 150);
    }

    // Noir et blanc › Auto : le rouge et le vert, du même gris avec les poids par défaut, sont séparés
    void blackWhiteAuto()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 20, 30}, {204, 51, 51, 255});
        d.layer(0).pixels.fillRect({20, 0, 20, 30}, {51, 204, 51, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        const auto grays = [&] { return std::pair(d.layer(0).pixels.pixel(5, 5).r, d.layer(0).pixels.pixel(30, 5).r); };
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto closeAnyway = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            QTRY_COMPARE(grays().first, grays().second); // même gris avec les poids par défaut
            auto* autoButton = dlg->findChild<QPushButton*>(QStringLiteral("bwAuto"));
            QVERIFY(autoButton && autoButton->isEnabled());
            autoButton->click();
            QTRY_VERIFY(std::abs(grays().first - grays().second) > 8);
            // Deuxième clic : même résultat (l'image d'avant l'aperçu)
            const auto first = grays();
            autoButton->click();
            QTest::qWait(20);
            QCOMPARE(grays(), first);
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.blackWhite"))->trigger();
        QVERIFY(std::abs(grays().first - grays().second) > 8);
    }

    void clippingMask()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        s->addLayer();
        d.layer(1).pixels.fillRect({0, 0, 20, 30}, {0, 0, 255, 255});
        s->addLayer();
        d.layer(2).pixels.fillRect({0, 0, 40, 30}, {255, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        QAction* clip = w.command(QStringLiteral("layer.createClippingMask"));
        QVERIFY(clip->isEnabled());
        QCOMPARE(clip->text(), QStringLiteral("Créer un masque d'écrêtage"));
        QTest::keyClick(&w, Qt::Key_G, Qt::ControlModifier | Qt::AltModifier);
        QVERIFY(d.layer(2).clipped);
        QCOMPARE(clip->text(), QStringLiteral("Annuler le masque d'écrêtage"));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Créer un masque d'écrêtage"));
        const QImage shown = s->render();
        QCOMPARE(shown.pixelColor(5, 5), QColor(255, 0, 0));
        QCOMPARE(shown.pixelColor(30, 5).alpha(), 0); // hors de la base : rien
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
            QTest::qWait(50);
            w.findChild<QListWidget*>()->parentWidget()->grab().save(shots + QStringLiteral("/ecretage.png"));
        }
        // Alt + clic sur la ligne entre deux calques (Photoshop) : annule, puis écrête de nouveau ; sur le nom : rien
        auto* list = w.findChild<QListWidget*>();
        QTest::qWait(20);
        const QRect row = list->visualItemRect(list->item(0));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::AltModifier, QPoint(row.left() + 160, row.bottom() - 1));
        QTRY_VERIFY(!d.layer(2).clipped);
        const QRect below = list->visualItemRect(list->item(1));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::AltModifier, QPoint(below.left() + 160, below.top() + 1));
        QTRY_VERIFY(d.layer(2).clipped);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::AltModifier, QPoint(row.left() + 160, row.center().y()));
        QTest::qWait(20);
        QVERIFY(d.layer(2).clipped);
        s->setActiveLayer(2);
        s->toggleClipping();
        QVERIFY(!d.layer(2).clipped);
        // Le calque le plus bas ne peut pas être écrêté
        s->setActiveLayer(0);
        QVERIFY(!clip->isEnabled());

        // Fond du panneau Calques : opacité de fond du calque actif, un état « Opacité du fond »
        s->setActiveLayer(2);
        QTest::qWait(20);
        auto* fill = w.findChild<QSpinBox*>(QStringLiteral("fill"));
        QVERIFY(fill && fill->isEnabled());
        fill->setValue(50);
        QCOMPARE(int(d.layer(2).fillOpacity), 127);
        QTRY_COMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Opacité du fond"));
        QCOMPARE(int(d.layer(2).opacity), 255);
    }

    void hdrPresetMenu()
    {
        const auto key = QStringLiteral("adjust/hdrPresets");
        QSettings prefs;
        const auto saved = prefs.value(key);
        prefs.remove(key);
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        auto cleanup = qScopeGuard([&] {
            QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous);
            if (saved.isValid()) prefs.setValue(key, saved);
            else prefs.remove(key);
        });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath(QStringLiteral("Soirée.hdt")), out = dir.filePath(QStringLiteral("Retour.hdt"));
        img::HdrPreset p;
        p.tone.radius = 71;
        p.tone.gamma = 1.27f;
        p.tone.exposure = .91f;
        p.tone.smoothEdges = true;
        p.tone.curve = {{0, 0}, {48 / 255.f, 98 / 255.f}, {182 / 255.f, 155 / 255.f}, {1, 1}};
        p.tone.corners = {0, 1, 1, 0};
        p.globalExposure = 2.5f;
        p.globalGamma = .8f;
        const auto data = img::writeHdt(p);
        QFile input(path);
        QVERIFY(input.open(QIODevice::WriteOnly));
        QCOMPARE(input.write(reinterpret_cast<const char*>(data.data()), qint64(data.size())), qint64(data.size()));
        input.close();
        MainWindow w;
        w.show();
        auto* session = w.newDocument(120, 80, false)->session();
        const int before = session->history().count();
        const auto choose = [&w](const QString& name) {
            QTimer::singleShot(0, &w, [name] {
                auto* dlg = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                QTimer::singleShot(3000, dlg, &QDialog::reject);
                auto* field = dlg->findChild<QLineEdit*>("fileNameEdit");
                QVERIFY(field);
                field->setText(name);
                QMetaObject::invokeMethod(dlg, "accept", Qt::QueuedConnection);
            });
        };
        auto* action = w.command(QStringLiteral("image.adjustments.hdrToning"));
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { dlg->reject(); });
            auto* names = dlg->findChild<QComboBox*>("hdrPresets");
            auto* load = dlg->findChild<QAction*>("hdrPresetLoad");
            auto* save = dlg->findChild<QAction*>("hdrPresetSave");
            auto* method = dlg->findChild<QComboBox*>("method");
            auto* smooth = dlg->findChild<QCheckBox*>("hdrSmooth");
            QVERIFY(names && load && save && method && smooth);
            QCOMPARE(names->count(), 2);
            choose(path);
            load->trigger();
            QCOMPARE(names->currentText(), QStringLiteral("Soirée"));
            QVERIFY(smooth->isChecked() && smooth->isEnabled());
            auto* editor = dlg->findChild<QWidget*>("hdrCurve");
            QVERIFY(editor);
            auto* box = qobject_cast<QGroupBox*>(editor->parentWidget());
            QVERIFY(box);
            box->setChecked(true);
            QTest::mouseClick(editor, Qt::LeftButton, Qt::NoModifier, QPoint(49, 159));
            auto* corner = dlg->findChild<QCheckBox*>("hdrCorner");
            QVERIFY(corner && corner->isEnabled() && corner->isChecked());
            if (const auto dest = qEnvironmentVariable("IMAGINE_CAPTURES"); !dest.isEmpty())
                dlg->grab().save(dest + QStringLiteral("/hdr-parametres.png"));
            const auto gamma = [&] {
                for (auto* field : dlg->findChildren<QDoubleSpinBox*>())
                    if (field->accessibleName() == QStringLiteral("Gamma :")) return field->value();
                return -1.;
            };
            QCOMPARE(gamma(), 1.27);
            method->setCurrentIndex(0);
            QCOMPARE(gamma(), .8);
            QCOMPARE(names->currentIndex(), 1);
            method->setCurrentIndex(3);
            QCOMPARE(gamma(), 1.27);
            choose(out);
            save->trigger();
            QCOMPARE(names->count(), 3); // un préréglage identique ne dédouble pas la liste
        });
        action->trigger();
        QCOMPARE(session->history().count(), before);
        QFile returned(out);
        QVERIFY(returned.open(QIODevice::ReadOnly));
        QCOMPARE(returned.readAll(), QByteArray(reinterpret_cast<const char*>(data.data()), qsizetype(data.size())));
        // La fusion retrouve le préréglage de Virage HDR, y compris les deux couples exposition/gamma.
        {
            MergeHdrSettingsDialog merge(&w, {});
            auto* presets = merge.findChild<QComboBox*>("hdrPresets");
            auto* methods = merge.findChild<QComboBox*>("hdrMethod");
            auto* tabs = merge.findChild<QTabWidget*>("hdrTabs");
            QVERIFY(presets && methods && tabs);
            QCOMPARE(presets->count(), 3);
            presets->setCurrentIndex(2);
            QCOMPARE(presets->currentText(), QStringLiteral("Soirée"));
            QCOMPARE(img::writeHdt(merge.settings().preset()), data);
            QVERIFY(merge.findChild<QCheckBox*>("hdrSmooth")->isChecked());
            tabs->setCurrentIndex(1);
            auto* curve = merge.findChild<QWidget*>("hdrCurve");
            QTest::mouseClick(curve, Qt::LeftButton, Qt::NoModifier, QPoint(49, 159));
            auto* corner = merge.findChild<QCheckBox*>("hdrCorner");
            QVERIFY(corner->isEnabled() && corner->isChecked());
            corner->click();
            QCOMPARE(merge.settings().tone.corners[1], 0);
            QCOMPARE(presets->currentIndex(), 1);
            methods->setCurrentIndex(2);
            QVERIFY(!tabs->isTabEnabled(1));
            QCOMPARE(merge.settings().tone.exposure, 2.5f);
            QCOMPARE(merge.settings().tone.gamma, .8f);
            merge.findChild<QDoubleSpinBox*>("hdrGamma")->setValue(1.13);
            methods->setCurrentIndex(0);
            QCOMPARE(merge.settings().tone.gamma, 1.27f);
            QCOMPARE(merge.settings().preset().globalGamma, 1.13f);
            presets->setCurrentIndex(0);
            QCOMPARE(merge.settings().tone.radius, 6.f);
            QVERIFY(!merge.settings().tone.smoothEdges);
        }
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { dlg->reject(); });
            auto* names = dlg->findChild<QComboBox*>("hdrPresets");
            QCOMPARE(names->count(), 3);
            names->setCurrentIndex(2);
            dlg->findChild<QAction*>("hdrPresetDelete")->trigger();
            QCOMPARE(names->count(), 2);
            QVERIFY(QFileInfo::exists(path));
        });
        action->trigger();
        QCOMPARE(session->history().count(), before);
    }

    void matchColorStatistics()
    {
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto cleanup = qScopeGuard([&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath(QStringLiteral("Forêt.json"));
        const auto choose = [](QDialog* owner, const QString& fileName) {
            QTimer::singleShot(0, owner, [fileName] {
                auto* dlg = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                QTimer::singleShot(3000, dlg, &QDialog::reject);
                auto* field = dlg->findChild<QLineEdit*>("fileNameEdit");
                QVERIFY(field);
                field->setText(fileName);
                QMetaObject::invokeMethod(dlg, "accept", Qt::QueuedConnection);
            });
        };
        const img::Rgba8 green{33, 176, 86, 255};
        {
            MainWindow w;
            w.show();
            auto* s = w.newDocument(40, 20, false)->session();
            auto& doc = s->doc();
            doc.layer(0).pixels.fillRect(doc.bounds(), {15, 20, 200, 255});
            doc.layer(0).pixels.fillRect({0, 0, 20, 20}, green);
            doc.setSelection(img::Mask::rect(40, 20, {0, 0, 20, 20}));
            s->pixelsChanged(QRect(0, 0, 40, 20));
            s->commit(QStringLiteral("Deux couleurs"));
            const auto stats = img::labStats(doc.layer(0), doc.bounds(), &doc.selection());
            QVERIFY(stats);
            const int count = s->history().count();
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { dlg->reject(); });
                auto* source = dlg->findChild<QComboBox*>("source");
                auto* layer = dlg->findChild<QComboBox*>("layer");
                auto* save = dlg->findChild<QPushButton*>("matchSave");
                auto* selection = dlg->findChild<QCheckBox*>("matchSourceSelection");
                QVERIFY(source && layer && save && selection);
                dlg->findChild<QCheckBox*>("matchTargetSelection")->setChecked(true);
                dlg->findChild<QCheckBox*>("neutralize")->setChecked(true);
                QTRY_VERIFY(doc.layer(0).pixels.pixel(2, 2) != green);
                source->setCurrentIndex(1);
                layer->setCurrentIndex(1);
                QVERIFY(selection->isEnabled());
                selection->setChecked(true);
                choose(dlg, path);
                save->click();
                QVERIFY(QFileInfo::exists(path));
            });
            w.command(QStringLiteral("image.adjustments.matchColor"))->trigger();
            QCOMPARE(s->history().count(), count);
            QVERIFY(doc.layer(0).pixels.pixel(2, 2) == green);
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const auto data = QJsonDocument::fromJson(file.readAll()).object();
            QCOMPARE(data.size(), 7); // avec les deux mesures de l’espace opposé (PhotoCraft #25763) et le RVB 8 bits (#25759)
            QVERIFY(data.value("opponentMean").toArray().size() == 3 && data.value("opponentStddev").toArray().size() == 3);
            for (int c = 0; c < 3; ++c) {
                QCOMPARE(float(data.value("mean").toArray()[c].toDouble()), stats->mean[c]);
                QCOMPARE(data.value("stddev").toArray()[c].toDouble(), 0.);
            }
            if (const auto out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty())
                file.copy(out + QStringLiteral("/statistiques.json"));
        }
        // La source est fermée. Même une erreur de chargement ultérieure doit préserver les mesures.
        const auto invalid = dir.filePath(QStringLiteral("invalide.json"));
        QFile broken(invalid);
        QVERIFY(broken.open(QIODevice::WriteOnly));
        broken.write(R"({"format":"imagine.matchColor","version":1,"mean":[0,0,0],"stddev":[0,-1,2]})");
        broken.close();
        MainWindow w;
        w.show();
        auto* s = w.newDocument(16, 16, false)->session();
        auto& doc = s->doc();
        doc.layer(0).pixels.fillRect(doc.bounds(), {128, 128, 128, 255});
        s->pixelsChanged(QRect(0, 0, 16, 16));
        s->commit(QStringLiteral("Gris"));
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto close = qScopeGuard([&] { dlg->reject(); });
            auto* load = dlg->findChild<QPushButton*>("matchLoad");
            auto* source = dlg->findChild<QComboBox*>("source");
            QVERIFY(load && source);
            choose(dlg, path);
            load->click();
            QCOMPARE(source->currentText(), QStringLiteral("Forêt.json"));
            QVERIFY(!dlg->findChild<QComboBox*>("layer")->isEnabled());
            QVERIFY(!dlg->findChild<QCheckBox*>("matchSourceSelection")->isEnabled());
            if (const auto out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty())
                dlg->grab().save(out + QStringLiteral("/statistiques.png"));
            QTimer dismiss;
            bool warning = false;
            QObject::connect(&dismiss, &QTimer::timeout, &w, [&] {
                if (auto* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    warning = true;
                    message->accept();
                }
            });
            dismiss.start(10);
            choose(dlg, invalid);
            load->click();
            QVERIFY(warning);
            QCOMPARE(source->currentText(), QStringLiteral("Forêt.json"));
            close.dismiss();
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.matchColor"))->trigger();
        const auto result = doc.layer(0).pixels.pixel(4, 4);
        QVERIFY(std::abs(result.r - green.r) <= 1 && std::abs(result.g - green.g) <= 1 && std::abs(result.b - green.b) <= 1);
        s->undo();
        QCOMPARE(doc.layer(0).pixels.pixel(4, 4).r, 128);
    }

    // Calques refusés selon le mode et la profondeur (PhotoCraft #25590, #25598, #25639, #26631, #26728), et
    // Tons foncés/Tons clairs (#26564)
    void adjustmentLayerModes()
    {
        using enum img::ColorMode;
        using D = img::SampleType;
        MainWindow w;
        w.show();
        const QStringList all{"brightnessContrast", "levels", "curves", "exposure", "vibrance", "colorBalance", "photoFilter", "channelMixer", "invert",
                              "clarityDehaze", "grain", "rawDevelop", "hueSaturation", "blackWhite", "posterize", "threshold", "gradientMap", "selectiveColor", "colorLookup"};
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto refused = [&](Session* s) {
            if (!s) return QStringList{"pas de document"};
            w.command(QStringLiteral("select.all"))->trigger(); // remet les commandes à jour
            QApplication::processEvents();
            QStringList out;
            for (const QString& id : all)
                if (!w.command(QStringLiteral("layer.newAdjustmentLayer.") + id)->isEnabled()) out << id;
            return out;
        };
        int files = 0; // un nom par fichier : un document ouvert montrerait son onglet
        const auto open = [&](img::ColorMode mode, D depth) {
            img::Document doc(24, 16);
            doc.color.format = {mode, depth};
            doc.addLayer("Calque");
            const QString path = dir.filePath(QStringLiteral("mode-%1.imagine").arg(++files));
            QString error;
            if (!Session(std::move(doc), QStringLiteral("mode")).writeNative(path, error) || !w.openFile(path)) return static_cast<Session*>(nullptr);
            return w.currentSession();
        };
        QCOMPARE(refused(open(Rgb, D::U8)), QStringList());
        QCOMPARE(refused(open(Rgb, D::U16)), QStringList());
        QCOMPARE(refused(open(Rgb, D::F32)), (QStringList{"vibrance", "invert", "threshold", "gradientMap"}));
        QCOMPARE(refused(open(Grayscale, D::U8)), (QStringList{"vibrance", "colorBalance", "photoFilter", "channelMixer", "hueSaturation", "blackWhite", "colorLookup"}));
        {
            // Le menu du panneau Calques grise les mêmes et dit pourquoi (PhotoCraft #26481)
            QMenu* menu = w.findChild<LayersPanel*>()->adjustmentMenu();
            QVERIFY(menu && menu->toolTipsVisible());
            emit menu->aboutToShow();
            int greyed = 0;
            for (QAction* a : menu->actions()) {
                if (a->text().isEmpty()) continue;
                greyed += !a->isEnabled();
                QCOMPARE(a->toolTip().contains(QStringLiteral("mode colorimétrique")), !a->isEnabled());
            }
            QCOMPARE(greyed, 8); // Correction sélective (PhotoCraft #31870) et Teinte/Saturation (#25661) aussi
        }
        QCOMPARE(refused(open(Cmyk, D::U8)), (QStringList{"exposure", "vibrance", "rawDevelop", "blackWhite"}));
        QCOMPARE(refused(open(Lab, D::U8)), (QStringList{"exposure", "vibrance", "channelMixer", "rawDevelop", "blackWhite"}));
        // Gris 32 bits (PhotoCraft #28271)
        QCOMPARE(refused(open(Grayscale, D::F32)),
                 (QStringList{"vibrance", "colorBalance", "photoFilter", "channelMixer", "invert", "blackWhite", "posterize", "threshold", "gradientMap", "colorLookup"}));

        auto* tones = w.command(QStringLiteral("image.adjustments.shadowsHighlights"));
        auto* solid = w.command(QStringLiteral("layer.newFillLayer.solidColor"));
        {
            // Motif n'existe ni en Bitmap ni en Couleurs indexées, comme Couleur unie et Dégradé (PhotoCraft #25811) ; le menu du
            // panneau Calques le grise aussi
            auto* pattern = w.command(QStringLiteral("layer.newFillLayer.pattern"));
            QMenu* menu = w.findChild<LayersPanel*>()->adjustmentMenu();
            const auto live = [&](Session* of) {
                refused(of);
                emit menu->aboutToShow();
                const auto actions = menu->actions();
                const auto row = std::find_if(actions.begin(), actions.end(), [](const QAction* a) { return a->text() == QStringLiteral("Motif…"); });
                return QStringLiteral("%1%2").arg(pattern->isEnabled()).arg(row != actions.end() && (*row)->isEnabled());
            };
            Session* gray = open(Grayscale, D::U8);
            QCOMPARE(live(gray), QStringLiteral("11"));
            gray->doc().color.format.mode = img::ColorMode::Indexed;
            QCOMPARE(live(gray), QStringLiteral("00"));
            gray->doc().color.format.mode = img::ColorMode::Bitmap;
            QCOMPARE(live(gray), QStringLiteral("00"));
            gray->doc().color.format.mode = img::ColorMode::Grayscale;
            QCOMPARE(live(gray), QStringLiteral("11"));
        }
        refused(open(Rgb, D::F32));
        QVERIFY(!tones->isEnabled() && solid->isEnabled());
        Session* s = open(Rgb, D::U8);
        refused(s);
        QVERIFY(tones->isEnabled() && solid->isEnabled());
        w.command(QStringLiteral("layer.hideLayers"))->trigger();
        refused(s);
        QVERIFY(!s->doc().layer(0).visible && !tones->isEnabled());
        // Calque de pixels vide : une alerte au lieu de la boîte
        s = open(Rgb, D::U8);
        s->doc().layer(0).pixels.clear();
        refused(s);
        QVERIFY(tones->isEnabled());
        QString alert;
        QTimer::singleShot(0, &w, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) alert = box->text();
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->reject();
        });
        tones->trigger();
        QVERIFY2(alert.contains(QStringLiteral("le calque actif est vide")), qPrintable(alert));

        // Remplacement de couleur : mêmes refus, sauf sur une seule couche (PhotoCraft #26054)
        auto* replaced = w.command(QStringLiteral("image.adjustments.replaceColor"));
        alert.clear();
        QTimer::singleShot(0, &w, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) alert = box->text();
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->reject();
        });
        QVERIFY(replaced->isEnabled());
        replaced->trigger();
        QVERIFY2(alert.contains(QStringLiteral("Remplacement de couleur : le calque actif est vide")), qPrintable(alert));
        // Isohélie : la même alerte ; grisée sur un calque de pixels masqué et en 32 bits, pas sur son masque (PhotoCraft #25893)
        auto* posterize = w.command(QStringLiteral("image.adjustments.posterize"));
        QVERIFY(posterize->isEnabled());
        alert.clear();
        QTimer::singleShot(0, &w, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) alert = box->text();
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->reject();
        });
        posterize->trigger();
        QVERIFY2(alert.contains(QStringLiteral("Isohélie : le calque actif est vide")), qPrintable(alert));
        s->setLayerVisible(0, false);
        refused(s);
        QVERIFY(!posterize->isEnabled());
        s->setLayerVisible(0, true);
        refused(s);
        QVERIFY(posterize->isEnabled());
        refused(open(Rgb, D::F32));
        QVERIFY(!posterize->isEnabled());
        QVERIFY(!replaced->isEnabled());
        w.currentSession()->selectChannel(0, false);
        refused(w.currentSession());
        QVERIFY(replaced->isEnabled());
        s = open(Rgb, D::U8);
        refused(s);
        QVERIFY(replaced->isEnabled());
        w.command(QStringLiteral("layer.hideLayers"))->trigger();
        refused(s);
        QVERIFY(!s->doc().layer(0).visible && !replaced->isEnabled());

        // Correction sélective : RVB et CMJN seulement, ni masque, ni une seule couche, ni calque masqué (PhotoCraft #26545)
        auto* selective = w.command(QStringLiteral("image.adjustments.selectiveColor"));
        const auto offered = [&](img::ColorMode mode, D depth) {
            refused(open(mode, depth));
            return selective->isEnabled();
        };
        QVERIFY(offered(Rgb, D::U8) && offered(Rgb, D::F32) && offered(Cmyk, D::U8));
        QVERIFY(!offered(Lab, D::U8) && !offered(Grayscale, D::U8));
        s = open(Rgb, D::U8);
        s->selectChannel(0, false);
        refused(s);
        QVERIFY(!selective->isEnabled());
        s->selectChannel(-1, false);
        refused(s);
        QVERIFY(selective->isEnabled());
        s->setLayerVisible(0, false);
        refused(s);
        QVERIFY(!selective->isEnabled());
        s->setLayerVisible(0, true);
        s->addMask(Session::MaskKind::RevealAll);
        s->setEditingMask(true);
        refused(s);
        QVERIFY(!selective->isEnabled() && w.command(QStringLiteral("image.adjustments.brightnessContrast"))->isEnabled());
        s->setEditingMask(false);
        refused(s);
        QVERIFY(selective->isEnabled());
        // Calque vide : Correction sélective et vingt-six filtres (#30265, #27719, #27243, #31760, #30223, #32197) alertent sans ouvrir leur boîte
        const char* why18 = "commande : la zone sélectionnée est vide";
        s->doc().layer(0).pixels.clear();
        const int states = s->history().count();
        for (const auto& [id, why] : {std::pair{"image.adjustments.selectiveColor", "le calque actif est vide"}, {"filter.pixelate.crystallize", "commande : la zone sélectionnée est vide"},
                                      {"filter.pixelate.facet", "commande : la zone sélectionnée est vide"}, {"filter.pixelate.fragment", "commande : la zone sélectionnée est vide"},
                                      {"filter.noise.reduceNoise", "commande : la zone sélectionnée est vide"}, {"filter.video.deInterlace", "commande : la zone sélectionnée est vide"}, {"filter.blur.boxBlur", "Flou uniforme : la zone sélectionnée est vide"},
                                      {"filter.other.minimum", "Minimum : la zone sélectionnée est vide"},
                                      {"filter.blur.radialBlur", why18}, {"filter.blur.smartBlur", why18}, {"filter.distort.pinch", why18}, {"filter.distort.ripple", why18},
                                      {"filter.distort.spherize", why18}, {"filter.distort.twirl", why18}, {"filter.distort.wave", why18}, {"filter.distort.zigZag", why18},
                                      {"filter.noise.median", why18}, {"filter.other.hsbHsl", why18}, {"filter.pixelate.mezzotint", why18}, {"filter.pixelate.pointillize", why18},
                                      {"filter.render.differenceClouds", why18}, {"filter.render.lensFlare", why18}, {"filter.sharpen.unsharpMask", why18}, {"filter.stylize.tiles", why18},
                                      {"filter.stylize.wind", why18}, {"filter.stylize.findEdges", why18}, {"filter.stylize.solarize", why18}, {"filter.video.ntscColors", why18}}) {
            alert.clear();
            QTimer::singleShot(0, &w, [&] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) alert = box->text();
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->reject();
            });
            w.command(QLatin1String(id))->trigger();
            QVERIFY2(alert.contains(QString::fromUtf8(why)), qPrintable(alert));
        }
        QCOMPARE(s->history().count(), states);
        // Un calque peint, même là où la sélection n'a rien, passe comme avant
        s->doc().layer(0).pixels.fillRect({0, 0, 4, 4}, {200, 20, 20, 255});
        s->combineSelection(img::Mask::rect(24, 16, {10, 10, 5, 5}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        bool opened = false;
        QTimer::singleShot(0, &w, [&] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                opened = !qobject_cast<QMessageBox*>(dlg);
                dlg->reject();
            }
        });
        w.command(QStringLiteral("filter.pixelate.crystallize"))->trigger();
        QVERIFY(opened);
    }

    void shadowsHighlightsSettings()
    {
        const auto key = QStringLiteral("adjustments/shadowsHighlights");
        QSettings settings;
        const auto saved = settings.value(key);
        settings.setValue(key, QByteArray(R"({"shadowAmount":82,"whiteClip":1000})"));
        const auto moreKey = QStringLiteral("adjustments/shadowsHighlightsMore");
        settings.remove(moreKey);
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto cleanup = qScopeGuard([&] {
            QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous);
            if (saved.isValid()) settings.setValue(key, saved);
            else settings.remove(key);
            settings.remove(moreKey);
        });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto path = dir.filePath(QStringLiteral("Forêt.json"));
        MainWindow w;
        w.show();
        auto* session = w.newDocument(60, 40, true)->session();
        const int before = session->history().count();
        const auto choose = [&] {
            QTimer::singleShot(0, &w, [path = path] {
                auto* dlg = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                QTimer::singleShot(3000, dlg, &QDialog::reject);
                auto* field = dlg->findChild<QLineEdit*>("fileNameEdit");
                QVERIFY(field);
                field->setText(path);
                QMetaObject::invokeMethod(dlg, "accept", Qt::QueuedConnection);
            });
        };
        auto* cmd = w.command(QStringLiteral("image.adjustments.shadowsHighlights"));
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { dialog->reject(); });
            auto* amount = dialog->findChild<QDoubleSpinBox*>("shadowAmount");
            auto* clip = dialog->findChild<QDoubleSpinBox*>("whiteClip");
            auto* radius = dialog->findChild<QDoubleSpinBox*>("highlightRadius");
            auto* defaults = dialog->findChild<QPushButton*>("shadowsMakeDefault");
            QVERIFY(amount && clip && radius && defaults);
            QCOMPARE(amount->value(), 35.);
            QCOMPARE(clip->value(), .01);
            QVERIFY(defaults->isHidden());
            dialog->findChild<QCheckBox*>("more")->setChecked(true);
            QVERIFY(defaults->isEnabled() && !defaults->isHidden());
            amount->setValue(61);
            clip->setValue(.125);
            radius->setValue(258);
            // Écrêtages au millième, sans zéros de fin, un pas de 0,001 ou de 0,01 avec Maj (PhotoCraft #26556)
            for (const char* name : {"blackClip", "whiteClip"}) {
                auto* f = dialog->findChild<QDoubleSpinBox*>(QLatin1String(name));
                auto* edit = f->findChild<QLineEdit*>();
                const QString point = f->locale().decimalPoint();
                const auto shown = [&] { return f->cleanText().replace(point, QStringLiteral(".")); };
                const auto type = [&](QString text) {
                    edit->selectAll();
                    QTest::keyClicks(edit, text.replace(QLatin1Char('.'), point));
                    f->interpretText();
                };
                QVERIFY(edit->text().endsWith(QLatin1Char('%')));
                type(QStringLiteral("1.2345"));
                QCOMPARE(f->value(), 1.235);
                QCOMPARE(shown(), QStringLiteral("1.235"));
                type(QStringLiteral("0.005"));
                QCOMPARE(shown(), QStringLiteral("0.005"));
                type(QStringLiteral("50"));
                QCOMPARE(shown(), QStringLiteral("50"));
                f->setValue(.01);
                QCOMPARE(shown(), QStringLiteral("0.01"));
                QTest::keyClick(f, Qt::Key_Up);
                QCOMPARE(f->value(), .011);
                QTest::keyClick(f, Qt::Key_Down);
                QCOMPARE(f->value(), .01);
                QTest::keyClick(f, Qt::Key_Up, Qt::ShiftModifier);
                QCOMPARE(f->value(), .02);
                QTest::keyClick(f, Qt::Key_Down, Qt::ShiftModifier);
                QCOMPARE(f->value(), .01);
            }
            clip->setValue(.125);
            defaults->click();
            choose();
            dialog->findChild<QPushButton*>("shadowsSave")->click();
            QVERIFY(QFileInfo::exists(path));
            amount->setValue(5);
            radius->setValue(300);
            clip->setValue(2.5);
            choose();
            dialog->findChild<QPushButton*>("shadowsLoad")->click();
            QCOMPARE(amount->value(), 61.);
            QCOMPARE(clip->value(), .125);
            QCOMPARE(radius->value(), 258.);
            // Fichier .SHH de Photoshop : 56 octets, relus à l'identique ; un fichier tronqué ou hors bornes ne change rien
            path = dir.filePath(QStringLiteral("Forêt.SHH"));
            choose();
            dialog->findChild<QPushButton*>("shadowsSave")->click();
            QFile shh(path);
            QVERIFY(shh.open(QIODevice::ReadOnly));
            const QByteArray raw = shh.readAll();
            shh.close();
            const auto start = QByteArray::fromHex("000a010000003d000000320000003200" "00001e00000000000000320000003200" "000102" "3c23d70a3e000000" "0000000000000014" "0000000000");
            QCOMPARE(raw.toHex(), start.toHex());
            amount->setValue(5);
            radius->setValue(300);
            clip->setValue(2.5);
            choose();
            dialog->findChild<QPushButton*>("shadowsLoad")->click();
            QCOMPARE(amount->value(), 61.);
            QCOMPARE(clip->value(), .125);
            QCOMPARE(radius->value(), 258.);
            QByteArray outside = raw;
            outside[6] = 101; // Quantité des tons foncés
            for (const QByteArray& bad : {raw.left(55), outside}) {
                QVERIFY(shh.open(QIODevice::WriteOnly) && shh.write(bad) == bad.size());
                shh.close();
                amount->setValue(7);
                choose();
                // L'alerte peut tarder sur une machine chargée : attendue, pas seulement cherchée une fois
                QTimer alert;
                connect(&alert, &QTimer::timeout, &w, [] {
                    if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
                });
                alert.start(50);
                dialog->findChild<QPushButton*>("shadowsLoad")->click();
                QCOMPARE(amount->value(), 7.);
            }
            amount->setValue(61);
            path = dir.filePath(QStringLiteral("Forêt.json"));
            // Rayon : 30 px vers 17 % de la piste ; la forme étendue revient à l'ouverture suivante
            QVERIFY(std::abs(trackPosition(TrackScale::Radius, 30, 0, 2500) - .17) < .01);
            if (const auto out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty())
                dialog->grab().save(out + QStringLiteral("/tons-reglages.png"));
        });
        cmd->trigger();
        QCOMPARE(session->history().count(), before);
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        const auto params = QJsonDocument::fromJson(bytes).object();
        QCOMPARE(params.size(), 10);
        QCOMPARE(params.value("whiteClip").toDouble(), .125);
        if (const auto out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty())
            file.copy(out + QStringLiteral("/tons-reglages.json"));
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { dialog->reject(); });
            QVERIFY(dialog->findChild<QCheckBox*>("more")->isChecked());
            QCOMPARE(dialog->findChild<QDoubleSpinBox*>("shadowAmount")->value(), 61.);
            QCOMPARE(dialog->findChild<QDoubleSpinBox*>("whiteClip")->value(), .125);
            QCOMPARE(dialog->findChild<QDoubleSpinBox*>("highlightRadius")->value(), 258.);
            auto* cancel = dialog->findChild<QPushButton*>("adjustCancel");
            QVERIFY(cancel);
            QTest::keyPress(dialog, Qt::Key_Alt);
            cancel->click();
            QTest::keyRelease(dialog, Qt::Key_Alt);
            QCOMPARE(dialog->findChild<QDoubleSpinBox*>("shadowAmount")->value(), 35.);
            QCOMPARE(dialog->findChild<QDoubleSpinBox*>("whiteClip")->value(), .01);
            QCOMPARE(dialog->findChild<QDoubleSpinBox*>("highlightRadius")->value(), 30.);
        });
        cmd->trigger();
        QCOMPARE(session->history().count(), before);
    }

    void adjustments()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 40, 30}, {200, 100, 0, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        QVERIFY(w.command(QStringLiteral("image.adjustments.invert"))->isEnabled());
        QTest::keyClick(&w, Qt::Key_I, Qt::ControlModifier);
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{55, 155, 255, 255}));
        QCOMPARE(label(), QStringLiteral("Négatif"));
        w.command(QStringLiteral("image.adjustments.desaturate"))->trigger();
        const img::Rgba8 grey = d.layer(0).pixels.pixel(5, 5);
        QVERIFY(grey.r == grey.g && grey.g == grey.b);
        QCOMPARE(label(), QStringLiteral("Désaturation"));
        s->undo();
        s->undo();
        const int states = s->history().count();

        // Teinte/Saturation : « Redéfinir » et le global gardent chacun leurs valeurs et leurs bornes
        QTimer::singleShot(0, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto f = dlg->findChildren<QDoubleSpinBox*>();
            auto* colorize = dlg->findChild<QCheckBox*>(QStringLiteral("colorize"));
            f[0]->setValue(-40);
            colorize->click();
            QCOMPARE(f[0]->value(), 320.0);
            QCOMPARE(f[1]->value(), 25.0);
            QCOMPARE(f[0]->maximum(), 360.0);
            f[0]->setValue(200);
            colorize->click();
            QCOMPARE(f[0]->value(), -40.0);
            QCOMPARE(f[1]->value(), 0.0);
            colorize->click();
            QCOMPARE(f[0]->value(), 200.0);
            dlg->reject();
        });
        w.command(QStringLiteral("image.adjustments.hueSaturation"))->trigger();
        QCOMPARE(s->history().count(), states);

        // Isohélie : l'aperçu suit le champ ; Annuler rend les pixels sans état d'historique
        const auto inDialog = [](std::function<void(QDialog*)> act) {
            QTimer::singleShot(0, [act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                act(dlg);
            });
        };
        inDialog([&](QDialog* dlg) {
            auto* levels = dlg->findChild<QDoubleSpinBox*>();
            levels->setValue(2);
            QTest::qWait(20); // l'aperçu part au tour de boucle suivant
            QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{255, 0, 0, 255})); // aperçu : 200 → 255, 100 → 0
            dlg->reject();
        });
        w.command(QStringLiteral("image.adjustments.posterize"))->trigger();
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{200, 100, 0, 255}));
        QCOMPARE(s->history().count(), states);
        QVERIFY(!s->previewing());

        // Teinte/Saturation validée : un état « Teinte/Saturation »
        inDialog([&](QDialog* dlg) {
            for (QDoubleSpinBox* f : dlg->findChildren<QDoubleSpinBox*>())
                if (f->accessibleName() == QStringLiteral("Saturation :")) f->setValue(-100);
            const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
            if (!shots.isEmpty()) dlg->grab().save(shots + QStringLiteral("/teinte-saturation.png"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.hueSaturation"))->trigger();
        const img::Rgba8 hs = d.layer(0).pixels.pixel(5, 5);
        QVERIFY(hs.r == hs.g && hs.g == hs.b);
        QCOMPARE(label(), QStringLiteral("Teinte/Saturation"));

        // Niveaux : noir d'entrée à 100, le rouge 200 baisse, le vert 100 devient noir
        s->undo();
        inDialog([&](QDialog* dlg) {
            dlg->findChildren<QSpinBox*>().at(0)->setValue(100);
            const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
            if (!shots.isEmpty()) dlg->grab().save(shots + QStringLiteral("/niveaux.png"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.levels"))->trigger();
        QCOMPARE(label(), QStringLiteral("Niveaux"));
        QVERIFY(std::abs(d.layer(0).pixels.pixel(5, 5).r - 165) <= 1 && d.layer(0).pixels.pixel(5, 5).g == 0);
        s->undo();
        // Courbes : un point au milieu, tiré vers le haut, éclaircit
        inDialog([&](QDialog* dlg) {
            auto* curve = dlg->findChild<QWidget*>(QStringLiteral("curve"));
            QTest::mousePress(curve, Qt::LeftButton, {}, QPoint(129, 129));
            QTest::mouseMove(curve, QPoint(129, 60));
            QTest::mouseRelease(curve, Qt::LeftButton, {}, QPoint(129, 60));
            const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
            if (!shots.isEmpty()) dlg->grab().save(shots + QStringLiteral("/courbes.png"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.curves"))->trigger();
        QCOMPARE(label(), QStringLiteral("Courbes"));
        QVERIFY(d.layer(0).pixels.pixel(5, 5).g > 150);
        s->undo();
        s->commit(QStringLiteral("Remplir"));

        // Les cinq boîtes suivantes : chacune valide un état à son nom ; capture de chaque boîte
        const auto shoot = [](QDialog* dlg, const QString& name) {
            const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
            if (!shots.isEmpty()) dlg->grab().save(shots + QLatin1Char('/') + name + QStringLiteral(".png"));
        };
        // Mélangeur de couches monochrome : gris d'après le rouge seul
        inDialog([&](QDialog* dlg) {
            dlg->findChild<QCheckBox*>(QStringLiteral("monochrome"))->setChecked(true);
            shoot(dlg, QStringLiteral("melangeur"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.channelMixer"))->trigger();
        QCOMPARE(label(), QStringLiteral("Mélangeur de couches"));
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{200, 200, 200, 255}));
        s->undo();
        // Balance des couleurs : tons moyens, Cyan–Rouge +50 relève le rouge… mais le préserve de luminosité
        // baisse le vert et le bleu
        inDialog([&](QDialog* dlg) {
            dlg->findChild<QSpinBox*>(QStringLiteral("balance2"))->setValue(100);
            shoot(dlg, QStringLiteral("balance"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.colorBalance"))->trigger();
        QCOMPARE(label(), QStringLiteral("Balance des couleurs"));
        QVERIFY(d.layer(0).pixels.pixel(5, 5) != (img::Rgba8{200, 100, 0, 255}));
        s->undo();
        // Noir et blanc, Filtre photo, Vibrance : un état chacun
        const std::pair<const char*, const char*> others[] = {{"image.adjustments.blackWhite", "noir-et-blanc"},
                                                              {"image.adjustments.photoFilter", "filtre-photo"},
                                                              {"image.adjustments.vibrance", "vibrance"}};
        for (const auto& [id, shot] : others) {
            const QString name = QString::fromLatin1(shot);
            inDialog([&, name](QDialog* dlg) {
                if (auto* tint = dlg->findChild<QCheckBox*>(QStringLiteral("tint"))) tint->setChecked(true);
                for (QDoubleSpinBox* f : dlg->findChildren<QDoubleSpinBox*>())
                    if (f->accessibleName() == QStringLiteral("Vibrance :")) f->setValue(-100);
                shoot(dlg, name);
                dlg->accept();
            });
            w.command(QLatin1String(id))->trigger();
            QVERIFY2(d.layer(0).pixels.pixel(5, 5) != (img::Rgba8{200, 100, 0, 255}), id);
            s->undo();
        }
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{200, 100, 0, 255}));
        // Noir vers blanc, Classique à 100 % : la spline de tangentes 0,5 donne 117 pour une luminosité
        // de 119 (0,5 t + 1,5 t² − t³, t = 119/255).
        inDialog([&](QDialog* dlg) {
            shoot(dlg, QStringLiteral("degrade"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.gradientMap"))->trigger();
        QCOMPARE(label(), QStringLiteral("Courbe de transfert de dégradé"));
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{117, 117, 117, 255}));
        s->undo();
        // Correction sélective : Rouges, Cyan +100 en absolu retire du rouge
        inDialog([&](QDialog* dlg) {
            dlg->findChild<QRadioButton*>(QStringLiteral("absolute"))->setChecked(true);
            for (QDoubleSpinBox* f : dlg->findChildren<QDoubleSpinBox*>())
                if (f->accessibleName() == QStringLiteral("Cyan :")) f->setValue(100);
            shoot(dlg, QStringLiteral("selective"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.selectiveColor"))->trigger();
        QCOMPARE(label(), QStringLiteral("Correction sélective"));
        QVERIFY(d.layer(0).pixels.pixel(5, 5).r < 200);
        s->undo();

        // Tons foncés/Tons clairs : par défaut, éclaircit les tons foncés (le vert 100 remonte) ; plus d'options
        inDialog([&](QDialog* dlg) {
            shoot(dlg, QStringLiteral("tons-reduit"));
            dlg->findChild<QCheckBox*>(QStringLiteral("more"))->setChecked(true);
            shoot(dlg, QStringLiteral("tons"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.shadowsHighlights"))->trigger();
        QCOMPARE(label(), QStringLiteral("Tons foncés/Tons clairs"));
        QVERIFY(d.layer(0).pixels.pixel(5, 5) != (img::Rgba8{200, 100, 0, 255}));
        s->undo();
        // Aperçu décoché : les pixels d'avant pendant la boîte
        inDialog([&](QDialog* dlg) {
            dlg->findChild<QCheckBox*>(QStringLiteral("preview"))->setChecked(false);
            QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{200, 100, 0, 255}));
            dlg->reject();
        });
        w.command(QStringLiteral("image.adjustments.vibrance"))->trigger();

        // Correspondance de couleurs : une table .cube chargée (négatif), retenue dans la liste
        {
            const QString cube = QDir::temp().filePath(QStringLiteral("imagine-negatif.cube"));
            QFile f(cube);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("LUT_3D_SIZE 2\n1 1 1\n0 1 1\n1 0 1\n0 0 1\n1 1 0\n0 1 0\n1 0 0\n0 0 0\n");
            f.close();
            QSettings().setValue(QStringLiteral("adjust/luts"), QStringList{cube});
            inDialog([&](QDialog* dlg) {
                auto* luts = dlg->findChild<QComboBox*>(QStringLiteral("luts"));
                QCOMPARE(luts->count(), 12); // Charger…, séparateur, Aucun, les huit looks intégrés, le fichier
                auto* modes = dlg->findChild<QButtonGroup*>("lookupType");
                QVERIFY(modes && modes->buttons().size() == 3 && modes->checkedId() == 0);
                emit luts->activated(11);
                for (QCheckBox* c : dlg->findChildren<QCheckBox*>())
                    if (c->text() == QStringLiteral("Simuler")) c->setChecked(false);
                shoot(dlg, QStringLiteral("lut"));
                dlg->accept();
            });
            w.command(QStringLiteral("image.adjustments.colorLookup"))->trigger();
            QCOMPARE(label(), QStringLiteral("Correspondance de couleurs"));
            QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{55, 155, 255, 255}));
            QVERIFY(!QSettings().value(QStringLiteral("adjust/lookupDither")).toBool()); // Simuler est retenu
            QSettings().remove(QStringLiteral("adjust/lookupDither"));
            s->undo();
            QFile::remove(cube);
            QSettings().remove(QStringLiteral("adjust/luts"));
        }
        // Remplacement de couleur : la couleur de premier plan est la couleur choisie ; Teinte +120°
        w.tools().foreground = QColor(200, 100, 0);
        inDialog([&](QDialog* dlg) {
            for (QDoubleSpinBox* f : dlg->findChildren<QDoubleSpinBox*>())
                if (f->accessibleName() == QStringLiteral("Teinte :")) f->setValue(120);
            shoot(dlg, QStringLiteral("remplacement"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.replaceColor"))->trigger();
        QCOMPARE(label(), QStringLiteral("Remplacement de couleur"));
        {
            const img::Rgba8 q = d.layer(0).pixels.pixel(5, 5);
            QVERIFY(q.g > q.r && q.g > q.b); // orange → vert
        }
        s->undo();
        w.tools().foreground = Qt::black;
        // Correspondance de la couleur : Neutraliser retire la dominante orange
        inDialog([&](QDialog* dlg) {
            QCOMPARE(dlg->findChild<QComboBox*>(QStringLiteral("source"))->count(), 2); // Aucun, ce document
            dlg->findChild<QCheckBox*>(QStringLiteral("neutralize"))->setChecked(true);
            shoot(dlg, QStringLiteral("correspondance"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.matchColor"))->trigger();
        QCOMPARE(label(), QStringLiteral("Correspondance de la couleur"));
        {
            const img::Rgba8 q = d.layer(0).pixels.pixel(5, 5);
            QVERIFY(std::abs(q.r - q.g) <= 3 && std::abs(q.g - q.b) <= 3);
        }
        s->undo();

        // Virage HDR : annulé, le calque revient ; validé, l'image est aplatie en un seul état « Virage HDR »
        {
            const int before = s->history().index();
            inDialog([&](QDialog* dlg) {
                QVERIFY(d.layer(0).background); // aperçu sur l'image aplatie
                dlg->reject();
            });
            w.command(QStringLiteral("image.adjustments.hdrToning"))->trigger();
            QVERIFY(!d.layer(0).background);
            QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{200, 100, 0, 255}));
            inDialog([&](QDialog* dlg) {
                shoot(dlg, QStringLiteral("hdr"));
                // Méthodes : Exposition et gamma ne garde que ces deux réglages, gamma jusqu'à 9,99 ; Égaliser aucun
                const auto shown = [dlg] {
                    QStringList names;
                    for (QDoubleSpinBox* f : dlg->findChildren<QDoubleSpinBox*>())
                        if (!f->isHidden()) names << f->accessibleName();
                    return names;
                };
                QCOMPARE(shown().size(), 9);
                auto* method = dlg->findChild<QComboBox*>(QStringLiteral("method"));
                method->setCurrentIndex(0); // l'ordre de Photoshop, Adaptation locale en dernier (PhotoCraft #14725)
                QCOMPARE(shown(), (QStringList{QStringLiteral("Gamma :"), QStringLiteral("Exposition :")}));
                for (QDoubleSpinBox* f : dlg->findChildren<QDoubleSpinBox*>())
                    if (f->accessibleName() == QStringLiteral("Gamma :")) QCOMPARE(f->maximum(), 9.99);
                method->setCurrentIndex(1);
                QVERIFY(shown().isEmpty());
                method->setCurrentIndex(3);
                QCOMPARE(shown().size(), 9);
                dlg->accept();
            });
            w.command(QStringLiteral("image.adjustments.hdrToning"))->trigger();
            QCOMPARE(label(), QStringLiteral("Virage HDR"));
            QCOMPARE(s->history().index(), before + 1);
            QVERIFY(d.layer(0).background && d.layerCount() == 1);
            QVERIFY(d.layer(0).pixels.pixel(5, 5) != (img::Rgba8{200, 100, 0, 255}));
            s->undo();
            QVERIFY(!d.layer(0).background);
            // Grisé avec une sélection
            s->selectAll();
            QVERIFY(!w.command(QStringLiteral("image.adjustments.hdrToning"))->isEnabled());
            s->deselect();
        }

        // Egaliser avec une sélection : la boîte demande la zone
        d.layer(0).pixels.fillRect({0, 0, 20, 30}, {50, 50, 50, 255});
        s->deselect();
        auto* equalize = w.command(QStringLiteral("image.adjustments.equalize"));
        QTRY_COMPARE(equalize->text(), QStringLiteral("Egaliser"));
        s->selectAll();
        QTRY_COMPARE(equalize->text(), QStringLiteral("Egaliser…")); // PhotoCraft #30382
        // Toute l'image d'abord, puis le choix du dernier OK ; Annuler ne change rien (PhotoCraft #30381)
        for (const auto& [opens, choice, ok] : {std::tuple{1, 0, false}, {1, 0, true}, {0, 1, true}, {1, 1, true}}) {
            int shown = -1;
            inDialog([&shown, choice, ok](QDialog* dlg) {
                const auto radios = dlg->findChildren<QRadioButton*>();
                shown = radios[1]->isChecked();
                radios[choice]->setChecked(true);
                ok ? dlg->accept() : dlg->reject();
            });
            equalize->trigger();
            QCOMPARE(shown, opens);
        }
        QCOMPARE(label(), QStringLiteral("Egaliser"));

        // Un groupe n'a pas de pixels : les réglages sont grisés
        s->newGroup(QStringLiteral("Groupe 1"));
        QVERIFY(!w.command(QStringLiteral("image.adjustments.invert"))->isEnabled());
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Fenêtre comme PhotoCraft : barre de titre d'Imagine (menus, titre du document, boutons), colonne de panneaux
    // réduits en icônes à la place des onglets du bord, ombre sous l'image.
    void windowChrome()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QVERIFY(w.windowFlags() & Qt::FramelessWindowHint);
        QCOMPARE(w.menuWidget(), static_cast<QWidget*>(w.titleBar()));
        QVERIFY(w.titleBar()->isAncestorOf(w.menuBar()));
        QCOMPARE(w.findChildren<CaptionButton*>().size(), 3);
        QCOMPARE(w.windowTitle(), QStringLiteral("Imagine"));
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        QCOMPARE(w.windowTitle(), canvas->session()->title());
        canvas->session()->addLayer();
        QVERIFY(w.windowTitle().endsWith(QStringLiteral("  \u2022"))); // modifié : un point, comme PhotoCraft

        // Fenêtre › Historique ouvre le volet de son groupe à gauche de la colonne ; Échap le referme
        PanelIcons* icons = w.panelIcons();
        QVERIFY(icons->isVisible());
        QVERIFY(icons->width() <= 40);
        QVERIFY(w.findChildren<ads::CAutoHideTab*>().isEmpty()); // plus d'onglets verticaux sur le bord
        w.command(QStringLiteral("window.panel.history"))->trigger();
        QCOMPARE(icons->openPanel(), QStringLiteral("history"));
        QWidget* flyout = icons->flyout();
        QVERIFY(flyout && flyout->isVisible());
        QVERIFY(w.command(QStringLiteral("window.panel.history"))->isChecked());
        QVERIFY(flyout->geometry().right() < icons->mapTo(&w, QPoint(0, 0)).x());
        auto* tabs = flyout->findChild<QTabBar*>();
        QCOMPARE(tabs->count(), 3); // Historique, Actions, Compositions de calques
        QCOMPARE(tabs->tabText(tabs->currentIndex()), QStringLiteral("Historique"));
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) w.grab().save(shots + QStringLiteral("/volet.png"));
        QTest::keyClick(&w, Qt::Key_Escape);
        QVERIFY(!icons->flyout());
        QVERIFY(!w.command(QStringLiteral("window.panel.history"))->isChecked());
        // Un clic ailleurs laisse le volet ouvert (« Réduire automatiquement les panneaux d'icônes » est désactivé par
        // défaut, comme dans Photoshop et PhotoCraft) ; un clic sur son icône le referme
        QVERIFY(!Preferences().autoCollapseIconPanels);
        w.command(QStringLiteral("window.panel.navigator"))->trigger();
        QVERIFY(icons->flyout());
        QTest::mouseClick(canvas, Qt::LeftButton, {}, QPoint(5, 5));
        QVERIFY(icons->flyout());
        w.command(QStringLiteral("window.panel.navigator"))->trigger();
        QVERIFY(!icons->flyout());
        // Préférence activée : un clic ailleurs le referme
        icons->setAutoCollapse(true);
        w.command(QStringLiteral("window.panel.navigator"))->trigger();
        QVERIFY(icons->flyout());
        QTest::mouseClick(canvas, Qt::LeftButton, {}, QPoint(5, 5));
        QVERIFY(!icons->flyout());
        icons->setAutoCollapse(false);
        // Groupe masqué (un espace qui ne le montre pas) : Fenêtre › Navigation fait reparaître son icône et ouvre
        // le volet à côté d'elle
        icons->setShown({QStringLiteral("history")});
        QVERIFY(!icons->isRevealed(QStringLiteral("navigator")));
        w.command(QStringLiteral("window.panel.navigator"))->trigger();
        QVERIFY(icons->isRevealed(QStringLiteral("navigator")));
        QCOMPARE(icons->openPanel(), QStringLiteral("navigator"));
        QTest::keyClick(&w, Qt::Key_Escape);
        QVERIFY(!icons->flyout());

        // La colonne occupe toute la place que le séparateur lui réserve : pas d'espace vide à sa droite
        {
            QWidget* area = icons->parentWidget();
            while (area && !qobject_cast<ads::CDockAreaWidget*>(area)) area = area->parentWidget();
            QVERIFY(area);
            auto* splitter = qobject_cast<QSplitter*>(area->parentWidget());
            QVERIFY(splitter);
            QTRY_COMPARE(splitter->sizes()[splitter->indexOf(area)], area->width());
        }
        // Glisser l'icône Navigation hors de la colonne : le panneau devient un panneau ordinaire (flottant) ;
        // l'icône disparaît, ses voisines restent. Fermé, il quitte la colonne ; Fenêtre l'y ramène.
        // (une fenêtre flottante n'est pas une enfant de la fenêtre : on passe par le gestionnaire)
        const auto dockOf = [&](const char* id) { return w.findChild<ads::CDockManager*>()->findDockWidget(QLatin1String(id)); };
        const auto iconOf = [&](const QString& title) -> QToolButton* {
            for (auto* b : icons->findChildren<QToolButton*>())
                if (b->accessibleName() == title) return b;
            return nullptr;
        };
        const auto drag = [&](QWidget* from, QPoint at) {
            QTest::mousePress(from, Qt::LeftButton, {}, at);
            QTest::mouseMove(from, at + QPoint(-40, 10));
            QTest::mouseMove(icons, icons->mapFromGlobal(from->mapToGlobal(at + QPoint(-200, 60))));
            QTest::mouseRelease(icons, Qt::LeftButton, {}, icons->mapFromGlobal(from->mapToGlobal(at + QPoint(-200, 60))));
        };
        ads::CDockWidget* navigatorDock = dockOf("navigator");
        QVERIFY(navigatorDock && navigatorDock->isClosed());
        for (QWidget* top : QApplication::topLevelWidgets()) QVERIFY(!qobject_cast<ads::CFloatingDockContainer*>(top) || !top->isVisible());
        QToolButton* navigatorIcon = iconOf(QStringLiteral("Navigation"));
        QVERIFY(navigatorIcon && navigatorIcon->isVisible());
        QCursor::setPos(10, 10); // le panneau se pose d'après le pointeur, qu'un essai précédent a pu laisser sur l'image
        drag(navigatorIcon, QPoint(15, 15));
        QVERIFY(icons->isDetached(QStringLiteral("navigator")));
        QVERIFY(!navigatorDock->isClosed());
        QVERIFY(navigatorDock->isFloating());
        QVERIFY(navigatorDock->widget() && qobject_cast<NavigatorPanel*>(navigatorDock->widget()));
        QVERIFY(navigatorDock->widget()->isVisibleTo(navigatorDock)); // pas un panneau vide
        QVERIFY(navigatorDock->widget()->isVisible());
        // Tab deux fois : les panneaux reviennent, Navigation toujours hors de la colonne, avec son contenu
        w.togglePanels(false);
        w.togglePanels(false);
        QVERIFY(icons->isDetached(QStringLiteral("navigator")));
        QVERIFY(!navigatorDock->isClosed());
        QVERIFY(navigatorDock->widget()->isVisibleTo(navigatorDock));
        QVERIFY(!navigatorIcon->isVisible());
        QVERIFY(iconOf(QStringLiteral("Histogramme"))->isVisible());
        QVERIFY(w.command(QStringLiteral("window.panel.navigator"))->isChecked());
        w.command(QStringLiteral("window.panel.histogram"))->trigger(); // le volet n'a plus que ses deux voisins
        QCOMPARE(icons->flyout()->findChild<QTabBar*>()->count(), 2);
        // Un onglet du volet se tire aussi : Informations sort à son tour
        {
            auto* bar = icons->flyout()->findChild<QTabBar*>();
            drag(bar, bar->tabRect(1).center());
            QVERIFY(icons->isDetached(QStringLiteral("info")));
            QVERIFY(!icons->flyout());
            QVERIFY(!dockOf("info")->isClosed());
        }
        navigatorDock->toggleView(false); // fermé : il quitte l'espace de travail, et son icône avec lui
        QVERIFY(!icons->isDetached(QStringLiteral("navigator")));
        QVERIFY(!navigatorIcon->isVisible());
        QVERIFY(!w.command(QStringLiteral("window.panel.navigator"))->isChecked());
        w.command(QStringLiteral("window.panel.navigator"))->trigger(); // rouvert, il revient où il flottait
        QVERIFY(navigatorDock->isFloating() && !navigatorDock->isClosed() && navigatorDock->widget()->isVisible());
        navigatorDock->toggleView(false);
        icons->reveal(QStringLiteral("navigator")); // son icône a reparu : il s'ouvre à côté d'elle
        w.command(QStringLiteral("window.panel.navigator"))->trigger();
        QCOMPARE(icons->openPanel(), QStringLiteral("navigator"));
        QCOMPARE(icons->flyout()->findChild<QTabBar*>()->count(), 2); // Navigation, Histogramme
        QTest::keyClick(&w, Qt::Key_Escape);
        // Espace verrouillé : rien ne sort de la colonne
        w.command(QStringLiteral("workspace.lock"))->trigger();
        drag(navigatorIcon, QPoint(15, 15));
        QVERIFY(!icons->isDetached(QStringLiteral("navigator")));
        w.command(QStringLiteral("workspace.lock"))->trigger();
        // Réinitialiser l'espace remet tout dans la colonne
        w.command(QStringLiteral("workspace.reset"))->trigger();
        QVERIFY(!icons->isDetached(QStringLiteral("info")));
        QVERIFY(dockOf("info")->isClosed());
        QVERIFY(iconOf(QStringLiteral("Informations"))->isVisible());

        // Ombre : nulle loin de l'image, 27 % environ au milieu d'un côté, plus forte dessous que dessus
        const QRectF doc(100, 100, 400, 300);
        QVERIFY(CanvasWidget::shadowAlpha(doc, 60, 250) < 0.01);
        QVERIFY(std::abs(CanvasWidget::shadowAlpha(doc, 500.5, 250) - 0.27) < 0.03);
        QVERIFY(CanvasWidget::shadowAlpha(doc, 300, 401) > 2 * CanvasWidget::shadowAlpha(doc, 300, 99));
        canvas->session()->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Préférences › Interface › Bordure : une ligne noire juste autour de l'image, sans couvrir ses pixels (PhotoCraft #25949)
    void canvasBorderLine()
    {
        const QString key = QStringLiteral("prefs/canvasBorder");
        const auto restore = qScopeGuard([&] { QSettings().remove(key); });
        QSettings().setValue(key, 7); // hors des choix : sans bordure
        QCOMPARE(Preferences::load().canvasBorder[0], 2);
        for (const int choice : {0, 1, 2}) {
            Preferences p = Preferences::load();
            p.canvasBorder[0] = choice;
            p.save();
            QCOMPARE(Preferences::load().canvasBorder[0], choice);
            MainWindow w;
            w.resize(1000, 700);
            w.show();
            CanvasWidget* c = w.newDocument(120, 90, true);
            c->setExtras([&] { auto e = c->extras(); e.rulers = false; return e; }());
            QCoreApplication::processEvents();
            c->zoomTo(1, QPointF(c->rect().center()));
            QCoreApplication::processEvents();
            const QImage shot = canvasView(c);
            const double ratio = shot.devicePixelRatio();
            const auto pixel = [&](QPointF doc, int dx, int dy) {
                const QPointF v = c->fromDoc(doc) * ratio;
                return shot.pixelColor(static_cast<int>(std::lround(v.x())) + dx, static_cast<int>(std::lround(v.y())) + dy);
            };
            const std::pair<QColor, QColor> sides[] = {{pixel({0, 45}, -1, 0), pixel({0, 45}, 0, 0)}, {pixel({120, 45}, 0, 0), pixel({120, 45}, -1, 0)},
                                                       {pixel({60, 0}, 0, -1), pixel({60, 0}, 0, 0)}, {pixel({60, 90}, 0, 0), pixel({60, 90}, 0, -1)}};
            for (const auto& [outside, inside] : sides) {
                QCOMPARE(inside, QColor(Qt::white));
                QCOMPARE(outside == QColor(Qt::black), choice == 1);
            }
            const QColor board = pixel({120, 45}, 120, 0); // loin de l'image : la zone de travail, sans ombre
            QCOMPARE(sides[1].first == board, choice == 2);
            QVERIFY(pixel({120, 45}, 1, 0) == board || choice == 0);
        }
    }

    // La bordure est celle du mode d'écran affiché (PhotoCraft #25948)
    void canvasBorderPerScreen()
    {
        const Preferences saved = Preferences::load();
        const auto restore = qScopeGuard([saved] { restorePreferences(saved); });
        Preferences p = saved;
        p.canvasBorder = {1, 2, 0, 1};
        p.save();
        QCOMPARE(Preferences::load().canvasBorder, p.canvasBorder);
        MainWindow w;
        w.resize(1000, 700);
        w.show();
        CanvasWidget* c = w.newDocument(120, 90, true);
        QVERIFY(!c->showsShadow()); // ligne
        QSettings().setValue(QStringLiteral("dialogs/fullScreenSkip"), true); // sans l'annonce
        const auto notice = qScopeGuard([] { QSettings().remove(QStringLiteral("dialogs/fullScreenSkip")); });
        w.command(QStringLiteral("view.screenMode.fullScreen"))->trigger();
        QVERIFY(c->showsShadow());
        w.command(QStringLiteral("view.screenMode.standard"))->trigger();
        QVERIFY(!c->showsShadow());
    }

    // Double flèche en tête d'une colonne : ses groupes deviennent des icônes, et retour ; un panneau flottant lâché sur
    // une colonne d'icônes y entre ; le tout se relit (espace de travail, lancement suivant)
    void panelColumnsCollapse()
    {
        const auto forget = [] {
            for (const char* k : {"window/docks", "window/icons", "window/iconColumns", "workspace/current", "workspace/modified", "workspace/custom", "workspace/saved"})
                QSettings().remove(QLatin1String(k));
        };
        forget();
        const auto dockOf = [](MainWindow& w, const char* id) { return w.findChild<ads::CDockManager*>()->findDockWidget(QLatin1String(id)); };
        const auto headers = [](MainWindow& w) {
            QList<QToolButton*> out;
            for (auto* b : w.findChild<ads::CDockManager*>()->findChildren<QToolButton*>(QStringLiteral("collapseColumn")))
                if (b->isVisible()) out << b;
            return out;
        };
        {
            MainWindow w;
            w.resize(1400, 850);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            CanvasWidget* canvas = w.newDocument(100, 80, true);
            QTRY_COMPARE(headers(w).size(), 1); // une seule bande, sur la zone du haut de la colonne
            QTest::qWait(50);
            const int before = canvas->width(), columnWidth = dockOf(w, "layers")->dockAreaWidget()->width();
            const int layersHeight = dockOf(w, "layers")->dockAreaWidget()->height();
            dockOf(w, "paths")->setAsCurrentTab();
            QTest::mouseClick(headers(w).first(), Qt::LeftButton);
            PanelIcons* column = w.iconColumn(1);
            QTRY_VERIFY(column->isVisible());
            QCOMPARE(column->shown(), (QStringList{QStringLiteral("color"), QStringLiteral("swatches"), QStringLiteral("gradients"), QStringLiteral("patterns"),
                                                   QStringLiteral("properties"), QStringLiteral("adjustments"), QStringLiteral("layers"), QStringLiteral("channels"),
                                                   QStringLiteral("paths")}));
            QCOMPARE(column->groups().size(), size_t(3));
            QVERIFY(dockOf(w, "layers")->isClosed());
            QTRY_VERIFY(std::abs(canvas->width() - (before + columnWidth - column->width())) < 12); // la vue prend la largeur libérée
            QVERIFY(column->mapTo(&w, QPoint()).x() > w.panelIcons()->mapTo(&w, QPoint()).x());
            // La commande et les autres accès ouvrent le volet, sans faire revenir la colonne
            QAction* layers = w.command(QStringLiteral("window.panel.layers"));
            QVERIFY(!layers->isChecked());
            layers->trigger();
            QCOMPARE(column->openPanel(), QStringLiteral("layers"));
            QVERIFY(layers->isChecked());
            QVERIFY(qobject_cast<LayersPanel*>(w.panel(QStringLiteral("layers"))));
            QVERIFY(w.panel(QStringLiteral("layers"))->isVisible());
            QVERIFY(dockOf(w, "layers")->isClosed());
            w.command(QStringLiteral("window.panel.history"))->trigger(); // un seul volet à la fois
            QVERIFY(!column->flyout());
            QCOMPARE(w.panelIcons()->openPanel(), QStringLiteral("history"));
            w.panelIcons()->close();
            // Un espace de travail enregistré garde les colonnes ; « Les indispensables » remis à zéro les rend
            w.newWorkspace(QStringLiteral("Icônes"));
            w.selectWorkspace(QStringLiteral("essentials"));
            w.resetWorkspace();
            QVERIFY(!column->isVisible());
            QVERIFY(!dockOf(w, "layers")->isClosed());
            QVERIFY(qobject_cast<LayersPanel*>(dockOf(w, "layers")->widget()));
            w.selectWorkspace(QStringLiteral("custom:Icônes"));
            QVERIFY(column->isVisible());
            QCOMPARE(column->shown().size(), 9);
            // Retour : mêmes groupes, mêmes onglets actifs, même largeur
            QTest::mouseClick(column->expandButton(), Qt::LeftButton);
            QTRY_VERIFY(!column->isVisible());
            QVERIFY(!dockOf(w, "layers")->isClosed());
            QCOMPARE(dockOf(w, "layers")->dockAreaWidget(), dockOf(w, "paths")->dockAreaWidget());
            QVERIFY(dockOf(w, "paths")->isCurrentTab());
            QVERIFY(dockOf(w, "color")->isCurrentTab());
            QVERIFY(layers->isChecked());
            QTRY_VERIFY(std::abs(dockOf(w, "layers")->dockAreaWidget()->width() - columnWidth) < 12);
            QTRY_VERIFY(std::abs(dockOf(w, "layers")->dockAreaWidget()->height() - layersHeight) < 25);
            QTRY_VERIFY(std::abs(canvas->width() - before) < 12);
            QTRY_COMPARE(headers(w).size(), 1);

            // La colonne de départ se développe aussi, à côté de l'autre
            QTest::mouseClick(w.panelIcons()->expandButton(), Qt::LeftButton);
            QTRY_VERIFY(!dockOf(w, "history")->isClosed());
            QVERIFY(qobject_cast<HistoryPanel*>(dockOf(w, "history")->widget()));
            QTRY_COMPARE(headers(w).size(), 2);
            QVERIFY(dockOf(w, "history")->dockAreaWidget()->mapTo(&w, QPoint()).x() < dockOf(w, "layers")->dockAreaWidget()->mapTo(&w, QPoint()).x());
            // Réduite de nouveau, elle reprend sa place
            w.collapseColumn(dockOf(w, "history")->dockAreaWidget()->parentWidget());
            QCOMPARE(w.panelIcons()->shown().size(), 8);
            QVERIFY(w.panelIcons()->isVisible());

            // Une fenêtre flottante lâchée sur les icônes : dans le groupe sous le pointeur
            dockOf(w, "swatches")->setFloating();
            auto* floating = dockOf(w, "swatches")->dockContainer()->floatingWidget();
            PanelIcons* home = w.panelIcons();
            QToolButton* history = nullptr;
            for (auto* b : home->findChildren<QToolButton*>())
                if (b->accessibleName() == QStringLiteral("Historique")) history = b;
            QVERIFY(history && history->isVisible());
            const QPoint at = history->mapToGlobal(QPoint(15, 26));
            QCursor::setPos(at);
            w.trackPanelDrag(floating);
            auto* mark = home->findChild<QFrame*>(QStringLiteral("dropMark"));
            QVERIFY(mark->isVisible());
            QTest::mouseRelease(&w, Qt::LeftButton, {}, w.mapFromGlobal(at));
            QVERIFY(!mark->isVisible());
            QTRY_VERIFY(home->contains(QStringLiteral("swatches")));
            QCOMPARE(home->groups()[1], (QStringList{QStringLiteral("history"), QStringLiteral("swatches"), QStringLiteral("actions"), QStringLiteral("layerComps")}));
            QVERIFY(dockOf(w, "swatches")->isClosed());
            // Et un panneau sorti de sa colonne y revient par le même geste, dans un nouveau groupe au-dessous
            QTest::mousePress(history, Qt::LeftButton, {}, QPoint(15, 15));
            QTest::mouseMove(history, QPoint(-30, 25));
            QVERIFY(home->isDetached(QStringLiteral("history")));
            const QPoint below = home->mapToGlobal(QPoint(15, home->height() - 40));
            QCursor::setPos(below);
            QTest::mouseMove(home, home->mapFromGlobal(below));
            QTest::mouseRelease(home, Qt::LeftButton, {}, home->mapFromGlobal(below));
            QTRY_VERIFY(!home->isDetached(QStringLiteral("history")));
            QCOMPARE(home->groups().back(), QStringList{QStringLiteral("history")});
            QVERIFY(dockOf(w, "history")->isClosed());
            w.collapseColumn(dockOf(w, "layers")->dockAreaWidget()->parentWidget());
            canvas->session()->markSaved(QStringLiteral("/tmp/essai.png"));
            w.close();
        }
        {
            MainWindow w;
            w.resize(1400, 850);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            w.newDocument(100, 80, true)->session()->markSaved(QStringLiteral("/tmp/essai.png"));
            QCOMPARE(w.panelIcons()->groups().back(), QStringList{QStringLiteral("history")});
            QVERIFY(w.panelIcons()->contains(QStringLiteral("swatches")));
            QVERIFY(w.iconColumn(1)->isVisible());
            QCOMPARE(w.iconColumn(1)->shown().size(), 8);
            QCOMPARE(w.iconColumn(1)->width(), w.iconColumn(1)->parentWidget()->width());
            w.expandStrip(1);
            QVERIFY(qobject_cast<LayersPanel*>(dockOf(w, "layers")->widget()));
            QVERIFY(dockOf(w, "paths")->widget()->isVisibleTo(&w));
            w.close();
        }
        // Disposition enregistrée avant les colonnes de réserve : deux ou trois champs, sans « iconColumns »
        QVariantMap saved = QSettings().value(QStringLiteral("workspace/saved")).toMap();
        QVariantList old;
        {
            forget();
            MainWindow w;
            w.newWorkspace(QStringLiteral("Avant"));
            saved = QSettings().value(QStringLiteral("workspace/saved")).toMap();
            old = saved[QStringLiteral("Avant")].toList().mid(0, 2);
            saved[QStringLiteral("Avant")] = old;
            QSettings().setValue(QStringLiteral("workspace/saved"), saved);
            w.resize(1400, 850);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            w.newDocument(100, 80, true)->session()->markSaved(QStringLiteral("/tmp/essai.png"));
            w.collapseColumn(dockOf(w, "layers")->dockAreaWidget()->parentWidget());
            w.expandStrip(0);
            w.resetWorkspace();
            QCOMPARE(w.panelIcons()->shown().size(), 8);
            QVERIFY(!w.iconColumn(1)->isVisible());
            QVERIFY(!dockOf(w, "layers")->isClosed());
            w.close();
        }
        forget();
    }

    // Glyphes : sa propre icône à la première ouverture dans « Les indispensables », une fenêtre flottante ailleurs (PhotoCraft #30298)
    void glyphsIcon()
    {
        const auto forget = [] {
            for (const char* k : {"window/docks", "window/icons", "window/iconColumns", "workspace/current", "workspace/modified", "workspace/custom", "workspace/saved"})
                QSettings().remove(QLatin1String(k));
        };
        forget();
        const auto dockOf = [](MainWindow& w, const char* id) { return w.findChild<ads::CDockManager*>()->findDockWidget(QLatin1String(id)); };
        const QString id = QStringLiteral("glyphs");
        {
            MainWindow w;
            w.resize(1400, 850);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            w.newDocument(100, 80, true)->session()->markSaved(QStringLiteral("/tmp/essai.png"));
            PanelIcons* column = w.panelIcons();
            QAction* a = w.command(QStringLiteral("window.panel.glyphs"));
            QVERIFY(!column->contains(id) && !a->isChecked());
            a->trigger();
            QCOMPARE(column->openPanel(), id);
            QCOMPARE(column->groups().back(), QStringList{id});
            QCOMPARE(column->groups().size(), size_t(4));
            QVERIFY(a->isChecked() && w.glyphsPanel()->isVisible() && dockOf(w, "glyphs")->isClosed());
            // La même commande referme le volet, et l'icône reste
            a->trigger();
            QVERIFY(column->openPanel().isEmpty() && !a->isChecked() && column->isRevealed(id));
            w.command(QStringLiteral("type.panels.glyphs"))->trigger();
            QCOMPARE(column->openPanel(), id);
            // Peinture : flottant, et la colonne n'y change pas
            w.command(QStringLiteral("window.workspace.painting"))->trigger();
            QVERIFY(!column->contains(id) && dockOf(w, "glyphs")->isClosed());
            a->trigger();
            QVERIFY(!column->contains(id) && dockOf(w, "glyphs")->isFloating() && w.glyphsPanel()->isVisible());
            // De retour, l'icône est là ; Réinitialiser l'ôte, et la commande la rend
            w.command(QStringLiteral("window.workspace.essentials"))->trigger();
            QVERIFY(column->isRevealed(id) && dockOf(w, "glyphs")->isClosed());
            w.resetWorkspace();
            QVERIFY(!column->contains(id));
            a->trigger();
            QCOMPARE(column->openPanel(), id);
            w.close();
        }
        {
            // Relancé : l'icône est gardée. Posé à part puis fermé, le panneau se rouvre à part
            MainWindow w;
            w.resize(1400, 850);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            w.newDocument(100, 80, true)->session()->markSaved(QStringLiteral("/tmp/essai.png"));
            QVERIFY(w.panelIcons()->isRevealed(id));
            dockOf(w, "glyphs")->toggleView(true);
            QVERIFY(!w.panelIcons()->contains(id) && w.glyphsPanel()->isVisible());
            QAction* a = w.command(QStringLiteral("window.panel.glyphs"));
            a->trigger();
            QVERIFY(dockOf(w, "glyphs")->isClosed());
            a->trigger();
            QVERIFY(!w.panelIcons()->contains(id) && !dockOf(w, "glyphs")->isClosed());
            w.close();
        }
        forget();
    }

    // Entre les panneaux et la colonne où l'Historique est réduit, rien que des gris sombres : la barre d'ADS qui le portait
    // au début y laissait un trait blanc
    void noLightLineByIconColumn()
    {
        const auto forget = [] {
            for (const char* k : {"window/docks", "window/icons", "window/iconColumns", "workspace/current", "workspace/modified", "workspace/custom", "workspace/saved"})
                QSettings().remove(QLatin1String(k));
        };
        forget();
        {
            MainWindow w;
            w.resize(1400, 850);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            CanvasWidget* canvas = w.newDocument(100, 80, true);
            QTRY_VERIFY(w.panelIcons()->isVisible() && w.panelIcons()->shown().contains(QStringLiteral("history")));
            QTest::qWait(50);
            // La colonne d'icônes et ses deux bords, sur toute la hauteur : aucune colonne claire
            const auto lightest = [&] {
                const QRect icons(w.panelIcons()->mapTo(&w, QPoint(0, 0)), w.panelIcons()->size());
                const QImage shot = w.grab().toImage();
                const double r = shot.devicePixelRatio();
                const int right = std::min(shot.width(), int((icons.right() + 1 + 6) * r)), from = int((canvas->mapTo(&w, QPoint(0, 0)).x() + canvas->width()) * r);
                int longest = 0;
                for (int x = from; x < right; ++x)
                    for (int y = int(icons.top() * r), run = 0; y < int(icons.bottom() * r); ++y) {
                        run = qGray(shot.pixel(x, y)) > 80 ? run + 1 : 0;
                        longest = std::max(longest, run);
                    }
                return from < right ? int(longest / r) : 1000;
            };
            QVERIFY2(lightest() < 40, qPrintable(QString::number(lightest()))); // les icônes seules
            w.collapseColumn(w.findChild<ads::CDockManager*>()->findDockWidget(QStringLiteral("layers"))->dockAreaWidget()->parentWidget());
            QTest::qWait(50);
            QVERIFY2(lightest() < 40, qPrintable(QString::number(lightest())));
            canvas->session()->markSaved(QStringLiteral("/tmp/essai.png"));
            w.close();
        }
        forget();
    }

    // Un panneau tiré hors de la colonne d'icônes y reste au lancement suivant, avec son contenu
    void detachedIconPanelPersists()
    {
        QSettings().remove(QStringLiteral("window/docks"));
        {
            MainWindow w;
            w.resize(1300, 850);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            PanelIcons* icons = w.panelIcons();
            QToolButton* icon = nullptr;
            for (auto* b : icons->findChildren<QToolButton*>())
                if (b->accessibleName() == QStringLiteral("Historique")) icon = b;
            QVERIFY(icon);
            QTest::mousePress(icon, Qt::LeftButton, {}, QPoint(15, 15));
            QTest::mouseMove(icon, QPoint(-30, 25));
            QTest::mouseRelease(icons, Qt::LeftButton, {}, QPoint(-150, 80));
            QVERIFY(icons->isDetached(QStringLiteral("history")));
            w.close();
        }
        MainWindow w;
        w.resize(1300, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        ads::CDockWidget* d = w.findChild<ads::CDockManager*>()->findDockWidget(QStringLiteral("history"));
        QVERIFY(d && !d->isClosed());
        QVERIFY(w.panelIcons()->isDetached(QStringLiteral("history")));
        QVERIFY(qobject_cast<HistoryPanel*>(d->widget()));
        QVERIFY(d->widget()->isVisibleTo(d));
        // Sa fenêtre flottante le contient bien, ouvert (sans contenu au relancement, ADS le laissait caché). La
        // fenêtre elle-même n'est pas contrôlée : hors écran, ADS la cache en la mettant au premier plan.
        QVERIFY(d->dockContainer()->isFloating());
        QCOMPARE(d->dockContainer()->openedDockWidgets().size(), 1);
        QVERIFY(d->isVisibleTo(d->dockContainer()->floatingWidget()));
        QVERIFY(w.command(QStringLiteral("window.panel.history"))->isChecked());
        QVERIFY(d->widget()->minimumHeight() >= 100); // ancré, il ne peut pas être écrasé à zéro
        w.command(QStringLiteral("workspace.reset"))->trigger();
        QVERIFY(!w.panelIcons()->isDetached(QStringLiteral("history")));
        w.close();
    }

    // Panneaux flottants rattachés à la fenêtre principale (xdg_toplevel.set_parent sous Wayland) : ils
    // restent devant elle, comme dans Photoshop, même quand elle est activée
    // Un panneau flottant qui a le clavier laisse agir les raccourcis de la fenêtre principale, sauf dans ses champs
    void floatingPanelShortcuts()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, true)->session();
        w.setTool(Tool::Brush);
        auto* layers = w.findChild<LayersPanel*>();
        QVERIFY(layers);
        ads::CDockWidget* dock = nullptr;
        for (QWidget* p = layers; p && !dock; p = p->parentWidget()) dock = qobject_cast<ads::CDockWidget*>(p);
        QVERIFY(dock);
        dock->setFloating();
        QTRY_VERIFY(dock->isInFloatingContainer() && layers->window() != &w && layers->isVisible());
        auto* list = layers->findChild<QListWidget*>();
        QVERIFY(list);
        layers->window()->activateWindow();
        list->setFocus();
        QTRY_VERIFY(list->hasFocus());
        const int before = s->doc().layerCount();
        QTest::keyClick(list, Qt::Key_J, Qt::ControlModifier);
        QCOMPARE(s->doc().layerCount(), before + 1);
        QTest::keyClick(list, Qt::Key_V);
        QCOMPARE(w.tools().tool, Tool::Move);
        // Dans un champ du panneau, les lettres et les touches d'édition restent au champ
        auto* field = layers->findChild<QAbstractSpinBox*>();
        QVERIFY(field);
        field->setFocus();
        field->selectAll();
        QTest::keyClicks(field, QStringLiteral("5"));
        QTest::keyClick(field, Qt::Key_A, Qt::ControlModifier);
        QVERIFY(!s->doc().hasSelection());
        // Ctrl+Q ferme la fenêtre
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        list->setFocus();
        QTest::keyClick(list, Qt::Key_Q, Qt::ControlModifier);
        QVERIFY(!w.isVisible());
    }

    // Modes d'écran depuis une fenêtre de panneaux flottante : F, Maj+F et les commandes du menu ; F dans un champ est du
    // texte (PhotoCraft #27051)
    void screenModeFromFloatingPanel()
    {
        const QString key = QStringLiteral("dialogs/fullScreenSkip");
        QSettings().remove(key);
        QSettings().remove(QStringLiteral("window/docks"));
        MainWindow w;
        w.resize(1300, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, true)->session();
        auto* dm = w.findChild<ads::CDockManager*>();
        ads::CDockWidget* color = dm->findDockWidget(QStringLiteral("color"));
        QVERIFY(color);
        color->toggleView(true);
        color->setFloating();
        QTRY_VERIFY(color->isInFloatingContainer() && color->isVisible());
        QWidget* floating = color->window();
        QVERIFY(floating != &w);
        const auto front = [&] {
            floating->show(); // « offscreen » : ADS la cache en changeant ses attributs quand la fenêtre principale s'active
            floating->activateWindow();
            QVERIFY(QTest::qWaitForWindowActive(floating));
        };
        color->widget()->setFocusPolicy(Qt::StrongFocus);
        front();
        color->widget()->setFocus();
        QTest::keyClick(color->widget(), Qt::Key_F);
        QCOMPARE(w.screenMode(), 1);
        front();
        QTest::keyClick(color->widget(), Qt::Key_F, Qt::ShiftModifier);
        QCOMPARE(w.screenMode(), 0);
        front();
        w.command(QStringLiteral("view.screenMode.fullScreenWithMenuBar"))->trigger();
        QCOMPARE(w.screenMode(), 1);
        QVERIFY(w.command(QStringLiteral("view.screenMode.fullScreenWithMenuBar"))->isChecked());
        front();
        w.command(QStringLiteral("view.screenMode.standard"))->trigger();
        QCOMPARE(w.screenMode(), 0);
        // Plein écran depuis le menu demande toujours
        front();
        int asked = 0;
        QTimer::singleShot(0, &w, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                ++asked;
                box->button(QMessageBox::Cancel)->click();
            }
        });
        w.command(QStringLiteral("view.screenMode.fullScreen"))->trigger();
        QCOMPARE(asked, 1);
        QCOMPARE(w.screenMode(), 0);
        // Dans un champ, F s'écrit et le mode reste
        auto* panel = color->findChild<ColorPanel*>();
        QVERIFY(panel);
        const auto shown = panel->mode();
        const auto restore = qScopeGuard([&] { panel->setMode(shown); });
        panel->setMode(ColorPanel::HueCube);
        front();
        QTRY_VERIFY(panel->findChild<QLineEdit*>(QStringLiteral("colorHex")) && panel->findChild<QLineEdit*>(QStringLiteral("colorHex"))->isVisible());
        auto* field = panel->findChild<QLineEdit*>(QStringLiteral("colorHex"));
        front();
        field->setFocus();
        field->clear();
        QTest::keyClick(field, Qt::Key_F);
        QCOMPARE(field->text().toLower(), QStringLiteral("f"));
        QCOMPARE(w.screenMode(), 0);
        s->setUnsaved(false);
    }

    // Le nom d'un plan de travail se lit sur toute table de montage, et le plan choisi se distingue (PhotoCraft #25943)
    void boardNamesReadable()
    {
        const auto light = [](const QColor& c) {
            const auto linear = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
            return 0.2126 * linear(c.redF()) + 0.7152 * linear(c.greenF()) + 0.0722 * linear(c.blueF());
        };
        for (int gray = 0; gray < 256; ++gray) {
            const QColor ground(gray, gray, gray);
            for (const bool chosen : {false, true}) {
                const double a = light(boardNameInk(ground, chosen)), b = light(ground);
                QVERIFY2((std::max(a, b) + .05) / (std::min(a, b) + .05) >= 4.5, qPrintable(QString::number(gray)));
            }
            if (gray != 117 && gray != 118) QVERIFY2(boardNameInk(ground, true) != boardNameInk(ground, false), qPrintable(QString::number(gray)));
        }
        QCOMPARE(boardNameInk(QColor(25, 25, 25), true), QColor(230, 230, 230));
        QCOMPARE(boardNameInk(QColor(25, 25, 25), false), QColor(170, 170, 170));
    }

    void floatingPanelsStayInFront()
    {
        QSettings().remove(QStringLiteral("window/docks"));
        MainWindow w;
        w.resize(1300, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* dm = w.findChild<ads::CDockManager*>();
        ads::CDockWidget* d = dm->findDockWidget(QStringLiteral("history"));
        QVERIFY(d);
        d->setFloating();
        ads::CFloatingDockContainer* floating = d->dockContainer()->floatingWidget();
        QVERIFY(floating);
        floating->show();
        QVERIFY(floating->windowHandle());
        QCOMPARE(floating->windowHandle()->transientParent(), w.windowHandle());
        // Panneau tiré de la colonne d'icônes : fenêtre flottante neuve, rattachée elle aussi
        PanelIcons* icons = w.panelIcons();
        QToolButton* icon = nullptr;
        for (auto* b : icons->findChildren<QToolButton*>())
            if (b->accessibleName() == QStringLiteral("Navigation")) icon = b;
        QVERIFY(icon);
        QTest::mousePress(icon, Qt::LeftButton, {}, QPoint(15, 15));
        QTest::mouseMove(icon, QPoint(-30, 25));
        QTest::mouseRelease(icons, Qt::LeftButton, {}, QPoint(-150, 80));
        ads::CDockWidget* nav = dm->findDockWidget(QStringLiteral("navigator"));
        QVERIFY(nav && nav->dockContainer()->isFloating());
        QWindow* navWindow = nav->dockContainer()->floatingWidget()->windowHandle();
        QVERIFY(navWindow);
        QCOMPARE(navWindow->transientParent(), w.windowHandle());
        w.close();
    }

    // Crayon (B) : bord net, effacement automatique ; gomme : modes Pinceau, Crayon et Pavé.
    // Paramètres de forme (F5) : sections de Photoshop, réglages de la forme de l'outil actif, trait elliptique
    // Pages Texture, Forme double et Pose du pinceau, cadenas des sections et menu du panneau
    void brushTextureDualPosePanel()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        Session* s = canvas->session();
        s->addLayer();
        QTRY_VERIFY(canvas->width() > 50);
        w.setTool(Tool::Brush);
        auto& b = w.tools().brush;
        b = startBrush(60, 1, 0);
        w.tools().foreground = QColor(0, 0, 0);
        w.command(QStringLiteral("window.panel.brushSettings"))->trigger();
        auto* panel = w.findChild<BrushSettingsPanel*>();
        QVERIFY(panel && panel->isVisible());
        panel->refresh();
        auto* sections = panel->findChild<QListWidget*>(QStringLiteral("brushSettingsSections"));
        const auto spin = [&](const char* name) { return panel->findChild<QSpinBox*>(QLatin1String(name)); };
        const auto combo = [&](const char* name) { return panel->findChild<QComboBox*>(QLatin1String(name)); };
        const auto box = [&](const char* name) { return panel->findChild<QCheckBox*>(QLatin1String(name)); };
        auto* preview = panel->findChild<QLabel*>(QStringLiteral("brushSettingsPreview"));
        const auto shown = [&] { return preview->pixmap().toImage(); };
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto alpha = [&](int x, int y) { return int(s->doc().layer(1).pixels.pixel(x, y).a); };
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");

        // Texture : un motif calculé, puis un motif de la bibliothèque
        QImage before = shown();
        sections->item(3)->setCheckState(Qt::Checked);
        panel->showSection(3);
        QVERIFY(b.texture.enabled && shown() != before);
        QCOMPARE(combo("textureStyle")->count(), 5);
        QCOMPARE(combo("textureStyle")->currentText(), QStringLiteral("Papier"));
        combo("textureStyle")->setCurrentIndex(3);
        QVERIFY(b.texture.pattern.style == img::BrushPatternStyle::Dots && b.texture.pattern.size == 128);
        spin("texturePatternSize")->setValue(32);
        spin("textureScale")->setValue(150);
        spin("textureBrightness")->setValue(30);
        spin("textureContrast")->setValue(-25);
        spin("textureDepth")->setValue(80);
        box("textureInvert")->setChecked(true);
        combo("textureMode")->setCurrentIndex(static_cast<int>(img::MaskMode::Height));
        QVERIFY(b.texture.pattern.size == 32 && b.texture.scale == 1.5f && b.texture.brightness == 0.2f && b.texture.contrast == -0.5f && b.texture.depth == 0.8f &&
                b.texture.invert && b.texture.mode == img::MaskMode::Height);
        QVERIFY(!spin("textureDepthJitter")->isEnabled());
        box("textureEachTip")->setChecked(true);
        QVERIFY(spin("textureDepthJitter")->isEnabled() && combo("textureDepthControl")->isEnabled());
        // Profondeur minimale : grisée tant que rien ne change la profondeur (PhotoCraft #27447)
        QVERIFY(!spin("textureMinimumDepth")->isEnabled());
        combo("textureDepthControl")->setCurrentIndex(combo("textureDepthControl")->findData(static_cast<int>(img::BrushControl::PenPressure)));
        QVERIFY(spin("textureMinimumDepth")->isEnabled());
        combo("textureDepthControl")->setCurrentIndex(0);
        QVERIFY(!spin("textureMinimumDepth")->isEnabled());
        spin("textureDepthJitter")->setValue(40);
        QVERIFY(spin("textureMinimumDepth")->isEnabled());
        spin("textureMinimumDepth")->setValue(10);
        QVERIFY(b.texture.depthJitter.jitter == 0.4f && b.texture.depthJitter.minimum == 0.1f);
        auto* patterns = panel->findChild<PatternPicker*>(QStringLiteral("texturePatterns"));
        QVERIFY(patterns);
        if (!shots.isEmpty()) w.grab().save(shots + QStringLiteral("/texture-calculee.png"));
        patterns->choose(0, 1);
        const img::Pattern& chosen = PatternLibrary::instance().groups()[0].items[1];
        QVERIFY(b.texture.pattern.tile && b.texture.pattern.id == chosen.id);
        QCOMPARE(combo("textureStyle")->currentText(), QStringLiteral("Personnalisé"));
        QVERIFY(!spin("texturePatternSize")->isVisibleTo(panel));
        QCOMPARE(patterns->selectedItems().size(), 1);
        combo("textureStyle")->setCurrentIndex(1);
        QVERIFY(!b.texture.pattern.tile && b.texture.pattern.id.empty() && b.texture.pattern.size == 128 && combo("textureStyle")->count() == 5);
        QVERIFY(patterns->selectedItems().isEmpty());
        // Sur l'image : le motif troue la pointe pleine
        b.texture = {};
        b.texture.enabled = true;
        b.texture.mode = img::MaskMode::Subtract;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(60.5, 60.5));
        std::set<int> levels;
        for (int x = 45; x < 75; ++x) levels.insert(alpha(x, 60));
        QVERIFY(levels.size() > 5);

        // Forme double : la seconde pointe vient des formes et garde sa proportion avec la première
        b.texture.enabled = false;
        before = shown();
        sections->item(4)->setCheckState(Qt::Checked);
        panel->showSection(4);
        QVERIFY(b.dualBrush.enabled && shown() != before);
        auto* tips = panel->findChild<QListWidget*>(QStringLiteral("dualTips"));
        // Chaque pointe une seule fois (PhotoCraft #28352)
        QVERIFY(tips->count() > 9 && tips->count() < BrushLibrary::instance().count());
        for (int i = 1; i < tips->count(); ++i) // ni voisines ni lointaines, deux lignes ne donnent la même pointe
            for (int k = 0; k < i; ++k) {
                if (tips->item(i)->data(Qt::UserRole + 1).toBool() || tips->item(k)->data(Qt::UserRole + 1).toBool()) continue;
                const img::BrushSettings &one = BrushLibrary::instance().at(tips->item(i)->data(Qt::UserRole).toInt())->brush,
                                         &two = BrushLibrary::instance().at(tips->item(k)->data(Qt::UserRole).toInt())->brush;
                QVERIFY(one.tip != two.tip || one.size != two.size || one.hardness != two.hardness || one.angle != two.angle || one.roundness != two.roundness || one.spacing != two.spacing);
            }
        emit tips->itemClicked(tips->item(9));
        const img::BrushSettings& source = BrushLibrary::instance().at(tips->item(9)->data(Qt::UserRole).toInt())->brush;
        QVERIFY(b.dualBrush.size == source.size && b.dualBrush.angle == source.angle && b.dualBrush.roundness == source.roundness && b.dualBrush.spacing == source.spacing);
        spin("dualSize")->setValue(20);
        spin("dualSpacing")->setValue(300);
        spin("dualScatter")->setValue(120);
        spin("dualCount")->setValue(4);
        box("dualBothAxes")->setChecked(true);
        box("dualFlip")->setChecked(true);
        QVERIFY(combo("dualMode")->findData(int(img::MaskMode::Subtract)) < 0 && combo("dualMode")->findData(int(img::MaskMode::Height)) < 0); // PhotoCraft #27450
        combo("dualMode")->setCurrentIndex(combo("dualMode")->findData(static_cast<int>(img::MaskMode::ColorBurn)));
        QVERIFY(b.dualBrush.size == 20 && b.dualBrush.spacing == 3 && b.dualBrush.scatter == 1.2f && b.dualBrush.count == 4 && b.dualBrush.bothAxes && b.dualBrush.flip &&
                b.dualBrush.mode == img::MaskMode::ColorBurn);
        if (!shots.isEmpty()) w.grab().save(shots + QStringLiteral("/forme-double.png"));
        spin("tipSize")->setValue(30);
        QVERIFY(b.size == 30 && b.dualBrush.size == 10);
        QTest::keyClick(&w, Qt::Key_BracketRight);
        QVERIFY(b.size == 35 && std::abs(b.dualBrush.size - 35 / 3.0f) < 1e-3f);

        // Pose : une souris prend la pression réglée ; un stylet garde la sienne sauf « Remplacer »
        b = startBrush(40, 1, 0);
        b.shapeDynamics.enabled = true;
        b.shapeDynamics.size.control = img::BrushControl::PenPressure;
        panel->refresh();
        sections->item(7)->setCheckState(Qt::Checked);
        panel->showSection(7);
        spin("posePressure")->setValue(0);
        QCOMPARE(b.pose.pressure, 0.01f); // 1 % au moins
        spin("posePressure")->setValue(50);
        spin("poseTiltX")->setValue(50);
        spin("poseTiltY")->setValue(-100);
        spin("poseRotation")->setValue(120);
        QVERIFY(b.pose.enabled && b.pose.tiltX == 45 && b.pose.tiltY == -90 && b.pose.rotation == 120 && b.pose.pressure == 0.5f);
        if (!shots.isEmpty()) w.grab().save(shots + QStringLiteral("/pose.png"));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(150.5, 50.5));
        QVERIFY(alpha(158, 50) == 255 && alpha(164, 50) == 0);
        const auto pen = [&](double x, double y, float pressure, float tiltX, Qt::KeyboardModifiers mods = {}) {
            for (QEvent::Type type : {QEvent::TabletPress, QEvent::TabletRelease}) {
                QTabletEvent event(type, QPointingDevice::primaryPointingDevice(), at(x, y), canvas->mapToGlobal(at(x, y)), pressure, tiltX, 0, 0, 0, 0, mods,
                                   Qt::LeftButton, type == QEvent::TabletPress ? Qt::LeftButton : Qt::NoButton);
                QApplication::sendEvent(canvas, &event);
            }
        };
        pen(150.5, 100.5, 1, 0);
        QVERIFY(alpha(168, 100) == 255);
        box("poseOverridePressure")->setChecked(true);
        pen(150.5, 150.5, 1, 0);
        QVERIFY(alpha(158, 150) == 255 && alpha(164, 150) == 0);
        // L'inclinaison du stylet arrive au trait : arrondi piloté
        b = startBrush(40, 1, 0);
        b.shapeDynamics.enabled = true;
        b.shapeDynamics.roundness.control = img::BrushControl::PenTilt;
        pen(50.5, 140.5, 1, 60);
        QVERIFY(alpha(50, 140) == 255 && alpha(50, 156) == 0);
        // La ligne du Maj + clic part avec l'inclinaison où le stylet a fini, droite ici, et finit avec celle du clic (PhotoCraft #28524)
        pen(60.5, 40.5, 1, 0);
        pen(200.5, 40.5, 1, 60, Qt::ShiftModifier);
        QVERIFY(alpha(90, 54) == 255 && alpha(200, 56) == 0);
        // Echelle d'inclinaison : seulement quand l'inclinaison pilote la taille
        panel->refresh();
        QVERIFY(!spin("tiltScale")->isEnabled());
        combo("sizeControl")->setCurrentIndex(combo("sizeControl")->findData(static_cast<int>(img::BrushControl::PenTilt)));
        panel->refresh();
        QVERIFY(spin("tiltScale")->isEnabled());
        spin("tiltScale")->setValue(120);
        box("brushProjection")->setChecked(true);
        QVERIFY(b.shapeDynamics.tiltScale == 1.2f && b.shapeDynamics.brushProjection);

        // Cadenas : un clic à droite du nom ; la section reste quand une autre forme est choisie
        const auto actionOf = [&](const char* name) {
            auto* menu = new QMenu(panel);
            panel->fillMenu(*menu);
            return menu->findChild<QAction*>(QLatin1String(name));
        };
        QVERIFY(!actionOf("brushSettingsResetLocks")->isEnabled() && !actionOf("brushSettingsCopyTexture")->isEnabled());
        const QRect row = sections->visualItemRect(sections->item(9));
        QTest::mouseClick(sections->viewport(), Qt::LeftButton, {}, {row.right() - 9, row.center().y()});
        QVERIFY(b.locked(img::BrushSection::WetEdges) && !b.wetEdges);
        b.wetEdges = true;
        w.tools().pickBrushPreset(*BrushLibrary::instance().at(1));
        QVERIFY(b.wetEdges && !b.shapeDynamics.enabled && b.locked(img::BrushSection::WetEdges));
        panel->refresh();
        actionOf("brushSettingsResetLocks")->trigger();
        QCOMPARE(b.locks, uint16_t(0));
        // Copier la texture : seulement vers les outils dont la Texture est activée
        b.texture.enabled = w.tools().eraser.texture.enabled = true;
        b.texture.scale = 4;
        actionOf("brushSettingsCopyTexture")->trigger();
        QVERIFY(w.tools().eraser.texture.scale == 4 && w.tools().pencil.texture.scale == 1 && !w.tools().pencil.texture.enabled);

        // Tout revient d'un enregistrement à l'autre, valeurs 16 bits des pointes comprises
        img::BrushSettings full = b;
        auto tip = std::make_shared<img::BrushTip>();
        tip->width = 2, tip->height = 1;
        tip->data = {1000, 65535};
        full.tip = full.texture.pattern.tile = full.dualBrush.tip = tip;
        full.texture.pattern.id = "motif";
        full.texture.mode = img::MaskMode::LinearHeight;
        full.dualBrush.mode = img::MaskMode::Subtract;
        full.dualBrush.count = 7;
        full.pose = {true, 10, -20, 30, 0.4f, true, false, true, false};
        full.protectTexture = true;
        full.setLocked(img::BrushSection::Texture, true);
        img::BrushSettings back;
        brushFromMap(brushToMap(full), back);
        QVERIFY(back.tip->data == tip->data && back.dualBrush.tip->data == tip->data && back.texture.pattern.tile->data == tip->data);
        back.dualBrush.tip = back.texture.pattern.tile = tip;
        QVERIFY(back.texture == full.texture && back.dualBrush == full.dualBrush && back.pose == full.pose && back.protectTexture && back.locks == full.locks);
    }

    void brushSettingsPanel()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        Session* s = canvas->session();
        s->addLayer();
        QTRY_VERIFY(canvas->width() > 50);
        QTest::keyClick(&w, Qt::Key_B);
        for (int i = 0; i < 5 && w.tools().tool != Tool::Brush; ++i) QTest::keyClick(&w, Qt::Key_B, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::Brush);
        // F5 ouvre le volet ; il est rangé avec Formes
        QAction* f5 = w.command(QStringLiteral("window.panel.brushSettings"));
        QVERIFY(f5 && f5->isEnabled());
        QCOMPARE(f5->shortcut(), QKeySequence(Qt::Key_F5));
        f5->trigger();
        QCOMPARE(w.panelIcons()->openPanel(), QStringLiteral("brushSettings"));
        auto* panel = w.findChild<BrushSettingsPanel*>();
        QVERIFY(panel && panel->isVisible());
        auto* sections = panel->findChild<QListWidget*>(QStringLiteral("brushSettingsSections"));
        QCOMPARE(sections->count(), 13);
        QCOMPARE(sections->item(0)->text(), QStringLiteral("Forme de la pointe"));
        QCOMPARE(sections->item(12)->text(), QStringLiteral("Protéger la texture"));
        for (int i = 0; i < 13; ++i) QVERIFY(sections->item(i)->flags() & Qt::ItemIsEnabled);
        // Sections grisées selon l'outil (PhotoCraft #27445)
        const auto greyed = [&](Tool tool, EraserMode mode = EraserMode::Brush) {
            w.tools().eraserMode = mode;
            w.setTool(tool);
            panel->refresh();
            QString out;
            for (int i = 0; i < 13; ++i)
                if (!(sections->item(i)->flags() & Qt::ItemIsEnabled)) out += QString::number(i) + QLatin1Char(' ');
            return out;
        };
        const QString all = QStringLiteral("0 1 2 3 4 5 6 7 8 9 10 11 12 ");
        QCOMPARE(greyed(Tool::Move), all);
        QVERIFY(panel->findChild<QLabel*>(QStringLiteral("brushSettingsPreview"))->pixmap().isNull());
        QCOMPARE(panel->findChild<QSpinBox*>(QStringLiteral("tipSize"))->text().trimmed(), QString());
        QCOMPARE(greyed(Tool::MixerBrush), QStringLiteral("4 5 8 9 "));
        QCOMPARE(greyed(Tool::Eraser), QStringLiteral("5 9 "));
        QCOMPARE(greyed(Tool::Eraser, EraserMode::Pencil), QStringLiteral("5 9 10 "));
        QCOMPARE(greyed(Tool::Eraser, EraserMode::Block), all);
        QCOMPARE(greyed(Tool::CloneStamp), QStringLiteral("5 11 "));
        QCOMPARE(greyed(Tool::Pencil), QStringLiteral("9 "));
        panel->inBitmap = [] { return true; };
        QCOMPARE(greyed(Tool::Brush), QStringLiteral("9 "));
        panel->inBitmap = [] { return false; };
        QCOMPARE(greyed(Tool::Brush), QString());
        // Forme de la pointe : la taille suit la barre d'options ; l'angle et l'arrondi vont à la forme du pinceau
        w.tools().brush.size = 40;
        w.tools().brush.hardness = 1;
        w.tools().brush.pressureSize = false;
        panel->refresh();
        QCOMPARE(panel->findChild<QSpinBox*>(QStringLiteral("tipSize"))->value(), 40);
        panel->findChild<QSpinBox*>(QStringLiteral("tipRoundness"))->setValue(25);
        panel->findChild<QSpinBox*>(QStringLiteral("tipAngle"))->setValue(90);
        QCOMPARE(w.tools().brush.roundness, 0.25f);
        QCOMPARE(w.tools().brush.angle, 90.0f);
        // Un clic : pointe verticale (axe long vertical)
        w.tools().foreground = QColor(0, 0, 0);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(100.5, 100.5));
        const img::Layer& l = s->doc().layer(1);
        QVERIFY(l.pixels.pixel(100, 115).a == 255 && l.pixels.pixel(110, 100).a == 0);
        // Les sections à case : cocher Dynamique de forme active ses réglages ; le pinceau les garde
        sections->item(1)->setCheckState(Qt::Checked);
        QVERIFY(w.tools().brush.shapeDynamics.enabled);
        panel->showSection(1);
        panel->findChild<QSpinBox*>(QStringLiteral("sizeJitter"))->setValue(80);
        auto* control = panel->findChild<QComboBox*>(QStringLiteral("sizeControl"));
        control->setCurrentIndex(control->findText(QStringLiteral("Fondu")));
        QCOMPARE(w.tools().brush.shapeDynamics.size.control, img::BrushControl::Fade);
        QCOMPARE(w.tools().brush.shapeDynamics.size.jitter, 0.8f);
        QVERIFY(panel->findChild<QSpinBox*>(QStringLiteral("sizeControlSteps"))->isEnabled());
        QVERIFY(!panel->findChild<QLabel*>(QStringLiteral("sizeControlOverride"))->isVisibleTo(panel) && control->isEnabled());
        // Courbe de réponse : son bouton l'ouvre sous la ligne ; ni pour l'angle, ni sans pilotage
        {
            auto* open = panel->findChild<QToolButton*>(QStringLiteral("sizeControlCurveButton"));
            auto* editor = panel->findChild<QWidget*>(QStringLiteral("sizeControlCurve"));
            auto* graph = static_cast<CurveEditor*>(panel->findChild<QWidget*>(QStringLiteral("sizeControlCurveGraph")));
            QVERIFY(open && editor && graph && !panel->findChild<QToolButton*>(QStringLiteral("angleControlCurveButton")));
            QVERIFY(open->isVisibleTo(panel) && !open->isChecked() && !editor->isVisibleTo(panel));
            open->click();
            QVERIFY(open->isChecked() && editor->isVisibleTo(panel));
            const auto& d = w.tools().brush.shapeDynamics.size;
            editor->findChildren<QPushButton*>().at(1)->click(); // Douce
            QCOMPARE(d.curve.points(), (std::vector<std::pair<float, float>>{{0, 0}, {.3f, .6f}, {1, 1}}));
            QCOMPARE(graph->points().size(), size_t(3));
            QTest::mouseClick(graph, Qt::LeftButton, {}, QPoint(140, 60)); // un point de plus, sur la courbe
            QCOMPARE(d.curve.points().size(), size_t(4));
            QVERIFY(d.curve.points()[2].first > .7f && d.curve.points()[2].second > .6f);
            open->click();
            QVERIFY(open->isChecked() && !editor->isVisibleTo(panel)); // allumé : la courbe n'est pas droite
            control->setCurrentIndex(control->findText(QStringLiteral("Désactivé")));
            QVERIFY(!open->isVisibleTo(panel) && d.curve.points().size() == 4);
            QVERIFY(control->findText(QStringLiteral("Rotation")) < 0); // la Taille ne la propose pas (PhotoCraft #27448)
            control->setCurrentIndex(control->findText(QStringLiteral("Fondu")));
            // Transfert ne propose pas la Rotation, mais garde celle d'une forme importée
            auto* opacity = panel->findChild<QComboBox*>(QStringLiteral("opacityControl"));
            QVERIFY(opacity->findText(QStringLiteral("Rotation")) < 0);
            w.tools().brush.transfer.opacity.control = img::BrushControl::Rotation;
            panel->refresh();
            QCOMPARE(opacity->currentText(), QStringLiteral("Rotation"));
            opacity->setCurrentIndex(0);
            QVERIFY(opacity->findText(QStringLiteral("Rotation")) < 0 && w.tools().brush.transfer.opacity.control == img::BrushControl::Off);
        }
        // Crayon avec la pression pour la taille : triangle, Pression de la plume grisée, le réglage gardé (PhotoCraft)
        w.tools().pencil.shapeDynamics = w.tools().brush.shapeDynamics;
        w.tools().pencil.pressureSize = true;
        w.tools().pencil.pressureOpacity = true;
        w.setTool(Tool::Pencil);
        panel->refresh();
        QVERIFY(panel->findChild<QLabel*>(QStringLiteral("sizeControlOverride"))->isVisibleTo(panel) && !control->isEnabled());
        QCOMPARE(control->currentText(), QStringLiteral("Pression de la plume"));
        QCOMPARE(w.tools().pencil.shapeDynamics.size.control, img::BrushControl::Fade);
        QVERIFY(panel->findChild<QWidget*>(QStringLiteral("sizeMinimum"))->isEnabled()); // variation de la taille : 80 %
        QVERIFY(!panel->findChild<QComboBox*>(QStringLiteral("opacityControl"))->isEnabled());
        QVERIFY(!panel->findChild<QWidget*>(QStringLiteral("opacityMinimum"))->isEnabled());
        {
            // Dynamique de forme et Transfert se montrent cochés, pour le Pinceau aussi, sans changer les réglages (PhotoCraft #25342)
            auto* list = panel->findChild<QListWidget*>(QStringLiteral("brushSettingsSections"));
            const img::BrushSettings kept = w.tools().brush;
            for (const Tool tool : {Tool::Pencil, Tool::Brush}) {
                w.setTool(tool);
                img::BrushSettings& b = w.tools().activeBrush();
                b.shapeDynamics.enabled = b.transfer.enabled = false;
                b.pressureSize = b.pressureOpacity = true;
                panel->refresh();
                for (const int row : {1, 6}) {
                    QCOMPARE(list->item(row)->checkState(), Qt::Checked);
                    list->item(row)->setCheckState(Qt::Unchecked);
                    QCOMPARE(list->item(row)->checkState(), Qt::Checked);
                }
                QVERIFY(!b.shapeDynamics.enabled && !b.transfer.enabled);
                QVERIFY(!control->isEnabled());
                b.pressureSize = b.pressureOpacity = false;
                panel->refresh();
                for (const int row : {1, 6}) QCOMPARE(list->item(row)->checkState(), Qt::Unchecked);
            }
            w.tools().brush = kept;
            w.setTool(Tool::Pencil);
            w.tools().pencil.pressureOpacity = true;
        }
        w.tools().pencil.pressureSize = false;
        panel->refresh();
        QVERIFY(!panel->findChild<QLabel*>(QStringLiteral("sizeControlOverride"))->isVisibleTo(panel) && control->isEnabled());
        // Transfert : Humidité et Mélange pour le seul Pinceau mélangeur, qui n'a pas d'opacité (PhotoCraft)
        {
            const auto usable = [panel](const char* name) { return panel->findChild<QWidget*>(QLatin1String(name))->isEnabled(); };
            QVERIFY(!usable("wetnessControl") && !usable("mixJitter"));
            w.setTool(Tool::MixerBrush);
            panel->refresh();
            QVERIFY(usable("wetnessControl") && usable("wetnessMinimum") && usable("mixJitter") && usable("flowControl"));
            QVERIFY(!usable("opacityJitter") && !usable("opacityControl"));
            auto* wetness = panel->findChild<QComboBox*>(QStringLiteral("wetnessControl"));
            wetness->setCurrentIndex(wetness->findText(QStringLiteral("Rotation")));
            QCOMPARE(w.tools().mixerBrush.transfer.wetness.control, img::BrushControl::Rotation);
            panel->findChild<QSpinBox*>(QStringLiteral("mixJitter"))->setValue(35);
            QCOMPARE(w.tools().mixerBrush.transfer.mix.jitter, 0.35f);
            w.setTool(Tool::Pencil);
            panel->refresh();
            QApplication::processEvents(); // la barre d'options reprend sa place
        }
        QCOMPARE(control->currentText(), QStringLiteral("Fondu"));
        w.setTool(Tool::Brush);
        // Un autre outil : le panneau relit sa forme (la gomme n'a pas de dynamique)
        w.tools().eraser.shapeDynamics.enabled = false;
        QTest::keyClick(&w, Qt::Key_E);
        QVERIFY(sections->item(1)->checkState() == Qt::Unchecked);
        QCOMPARE(panel->findChild<QSpinBox*>(QStringLiteral("tipRoundness"))->value(), 100);
        QTest::keyClick(&w, Qt::Key_B);
        QVERIFY(sections->item(1)->checkState() == Qt::Checked);
        // Diffusion et Transfert
        sections->item(2)->setCheckState(Qt::Checked);
        panel->showSection(2);
        panel->findChild<QSpinBox*>(QStringLiteral("scatterCount"))->setValue(3);
        QCOMPARE(w.tools().brush.scattering.count, 3);
        sections->item(6)->setCheckState(Qt::Checked);
        QVERIFY(w.tools().brush.transfer.enabled);
        // Le bouton de la barre d'options ouvre et referme le volet
        if (w.panelIcons()->openPanel() == QStringLiteral("brushSettings")) f5->trigger();
        QToolButton* toggle = nullptr;
        for (QToolButton* b : w.findChild<OptionsBar*>()->findChildren<QToolButton*>(QStringLiteral("brushSettingsToggle")))
            if (b->isVisible()) toggle = b;
        QVERIFY(toggle && toggle->isEnabled());
        toggle->click();
        QCOMPARE(w.panelIcons()->openPanel(), QStringLiteral("brushSettings"));
        // Aérographe : la case du panneau et le bouton de la barre d'options vont ensemble
        QVERIFY(sections->item(10)->flags() & Qt::ItemIsEnabled);
        sections->item(10)->setCheckState(Qt::Checked);
        QVERIFY(w.tools().brush.buildUp);
        QToolButton* air = nullptr;
        for (QToolButton* b : w.findChild<OptionsBar*>()->findChildren<QToolButton*>(QStringLiteral("airbrush")))
            if (b->isVisible()) air = b;
        QVERIFY(air && air->isEnabled() && air->isChecked());
        air->click();
        QVERIFY(!w.tools().brush.buildUp && sections->item(10)->checkState() == Qt::Unchecked);
        // Maintenu sans bouger, l'aérographe accumule : flux 10 %, la couleur fonce avec le temps
        air->click();
        w.tools().brush.flow = 0.1f;
        w.tools().brush.roundness = 1;
        w.tools().brush.shapeDynamics.enabled = w.tools().brush.scattering.enabled = w.tools().brush.transfer.enabled = false;
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(50.5, 50.5));
        const int first = l.pixels.pixel(50, 50).a;
        QTRY_VERIFY_WITH_TIMEOUT(l.pixels.pixel(50, 50).a > first + 60, 3000);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(50.5, 50.5));
        // Lissage : la case du panneau coupe le lissage de la barre d'options sans changer son taux
        QVERIFY(sections->item(11)->checkState() == Qt::Checked);
        sections->item(11)->setCheckState(Qt::Unchecked);
        QVERIFY(!w.tools().brush.smoothing.enabled && w.tools().brush.smoothing.amount == 0.1f);
        sections->item(11)->setCheckState(Qt::Checked);
        // Aperçu du trait dessiné
        QVERIFY(!panel->findChild<QLabel*>(QStringLiteral("brushSettingsPreview"))->pixmap().isNull());
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            if (!panel->isVisible()) f5->trigger();
            panel->showSection(1);
            w.grab().save(shots + QStringLiteral("/parametres-forme.png"));
        }
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Mettre à jour la forme prédéfinie avec ces réglages, et avec les options de l'outil (PhotoCraft #20093)
    void brushPresetUpdate()
    {
        auto& lib = BrushLibrary::instance();
        lib.reset();
        MainWindow w;
        w.newDocument(100, 100, true);
        w.setTool(Tool::Brush);
        auto* panel = w.findChild<BrushSettingsPanel*>();
        auto* brushes = w.findChild<BrushesPanel*>();
        QVERIFY(panel && brushes);
        auto* button = panel->findChild<QToolButton*>(QStringLiteral("brushPresetUpdate"));
        auto* include = panel->findChild<QAction*>(QStringLiteral("brushPresetUpdateTool"));
        QVERIFY(button && include);
        w.tools().brushPresets.erase(Tool::Brush);
        panel->refresh();
        QVERIFY(!button->isEnabled()); // aucune forme choisie
        const QString name = QString::fromStdString(lib.at(1)->name), other = QString::fromStdString(lib.at(0)->name);
        const std::string group = lib.at(1)->group;
        const int count = lib.count();
        QVERIFY(brushes->choose(name));
        panel->refresh();
        QVERIFY(button->isEnabled() && !include->isChecked());
        auto& brush = w.tools().brush;
        brush.scattering.enabled = true;
        brush.opacity = 0.5f;
        button->click();
        QVERIFY(lib.count() == count && lib.at(1)->name == name.toStdString() && lib.at(1)->group == group);
        QVERIFY(lib.at(1)->brush.scattering.enabled && !lib.at(1)->capturesToolSettings);
        // Sans les options de l'outil, l'opacité de la barre reste ; avec elles, la choisir rend l'opacité
        QVERIFY(brushes->choose(other));
        QVERIFY(!brush.scattering.enabled);
        brush.opacity = 0.9f;
        QVERIFY(brushes->choose(name));
        QVERIFY(brush.scattering.enabled && brush.opacity == 0.9f);
        brush.opacity = 0.5f;
        panel->refresh();
        include->trigger();
        QVERIFY(include->isChecked() && lib.at(1)->capturesToolSettings);
        QVERIFY(brushes->choose(other));
        brush.opacity = 0.9f;
        QVERIFY(brushes->choose(name));
        QCOMPARE(brush.opacity, 0.5f);
        // Une nouvelle mise à jour garde ce choix, et la bibliothèque le retient d'une séance à l'autre
        brush.opacity = 0.25f;
        button->click();
        QVERIFY(lib.at(1)->capturesToolSettings);
        lib.reload();
        QVERIFY(lib.count() == count && lib.at(1)->capturesToolSettings && lib.at(1)->brush.opacity == 0.25f && lib.at(1)->brush.scattering.enabled);
        lib.reset();
    }

    // Panneau Formes : groupe « Formes générales » ; un clic choisit la forme de l'outil actif, sa taille reste pour
    // les formes rondes ; le bouton du bas ouvre Paramètres de forme
    void brushLibraries()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([previous] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
        auto& lib = BrushLibrary::instance();
        lib.reset();
        const auto reset = qScopeGuard([&lib] { lib.reset(); });
        const int base = lib.count();
        const QString path = dir.filePath(QStringLiteral("Peinture.abr"));
        const QString exported = dir.filePath(QStringLiteral("Sélection.abr"));
        const QString first = QStringLiteral("Encre fine");
        img::BrushPreset ink;
        ink.name = first.toStdString();
        ink.folder = {"Aquarelle", "Fines"};
        ink.brush.tip = img::BrushTip::from8(3, 2, std::array<uint8_t, 6>{0, 100, 255, 255, 50, 0}.data());
        ink.brush.angle = 45;
        ink.brush.size = 37;
        ink.brush.flow = 0.6f;
        ink.brush.shapeDynamics.enabled = true;
        ink.brush.shapeDynamics.size.control = img::BrushControl::PenPressure;
        ink.capturesToolSettings = true;
        auto second = ink;
        second.name = "Encre large";
        second.brush.size = 75;
        const std::vector<img::BrushPreset> presets{ink, second, *lib.at(0)};
        img::abr::Report report;
        const auto bytes = img::abr::write(presets, report);
        QVERIFY(!bytes.empty());
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<qint64>(bytes.size())), static_cast<qint64>(bytes.size()));
        file.close();

        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(300, 200, true);
        w.setTool(Tool::Brush);
        w.tools().brushPresets.clear();
        w.command(QStringLiteral("window.panel.brushes"))->trigger();
        auto* panel = w.findChild<BrushesPanel*>();
        QVERIFY(panel);
        panel->refresh();
        QMenu empty;
        panel->fillMenu(empty);
        const auto row = [](QMenu& menu, const char* id) {
            for (QAction* a : menu.actions())
                if (a->objectName() == QLatin1String(id)) return a;
            return static_cast<QAction*>(nullptr);
        };
        QVERIFY(row(empty, "brushesNew")->isEnabled() && !row(empty, "brushesDelete")->isEnabled());
        QVERIFY(row(empty, "brushesImport")->isEnabled() && !row(empty, "brushesExport")->isEnabled());
        const auto choose = [&](const QString& name) {
            QTimer::singleShot(0, &w, [name] {
                auto* dlg = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                QTimer::singleShot(3000, dlg, &QDialog::reject);
                auto* edit = dlg->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"));
                QVERIFY(edit);
                edit->setText(name);
                QMetaObject::invokeMethod(dlg, "accept", Qt::QueuedConnection);
            });
        };
        QSignalSpy changed(&lib, &BrushLibrary::changed);
        choose(path);
        row(empty, "brushesImport")->trigger();
        QCOMPARE(changed.count(), 1);
        QCOMPARE(lib.count(), base + 3);
        QVERIFY(lib.at(base + 2)->name != lib.at(0)->name);
        lib.reload(); // même lecture qu’au lancement suivant
        QCOMPARE(lib.count(), base + 3);
        QCOMPARE(lib.at(base)->folder, ink.folder);
        QCOMPARE(lib.at(base)->brush.shapeDynamics, ink.brush.shapeDynamics);
        QVERIFY(lib.at(base)->brush.tip && lib.at(base)->brush.tip == lib.at(base + 1)->brush.tip);
        QCOMPARE(lib.at(base)->brush.tip->data, ink.brush.tip->data);
        QVERIFY(!lib.at(base + 2)->brush.tip);
        auto* group = panel->list()->topLevelItem(4); // après les quatre groupes intégrés
        QVERIFY(group && group->text(0) == QStringLiteral("Peinture"));
        QVERIFY(group->child(0) && group->child(0)->text(0) == QStringLiteral("Aquarelle"));
        auto* folder = group->child(0)->child(0);
        QVERIFY(folder && folder->childCount() == 2 && folder->text(0) == QStringLiteral("Fines"));
        QVERIFY(panel->choose(first));
        QCOMPARE(w.tools().brush.size, 37.0f);
        QCOMPARE(w.tools().brush.flow, 0.6f);
        QCOMPARE(w.tools().brush.angle, 45.0f);
        auto* selector = w.findChild<OptionsBar*>()->findChild<QToolButton*>(QStringLiteral("brushPresetGear"));
        QVERIFY(selector && selector->menu());
        auto* picker = selector->parentWidget()->findChild<QTreeWidget*>(QStringLiteral("brushPresetList"));
        QVERIFY(picker);
        markBrushPreset(picker, ink.name);
        emit selector->menu()->aboutToShow();
        QVERIFY(row(*selector->menu(), "brushesExport")->isEnabled());
        folder->child(1)->setSelected(true);
        QMenu selected;
        panel->fillMenu(selected);
        QVERIFY(row(selected, "brushesExport")->isEnabled());
        choose(exported.chopped(4)); // le dialogue ajoute .abr avant de demander un éventuel remplacement
        row(selected, "brushesExport")->trigger();
        QFile saved(exported);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        const auto raw = saved.readAll();
        const auto back = img::abr::read({reinterpret_cast<const uint8_t*>(raw.constData()), static_cast<size_t>(raw.size())}, "Retour", report);
        QCOMPARE(back.size(), size_t(2));
        QCOMPARE(back[0].folder, (std::vector<std::string>{"Peinture", "Aquarelle", "Fines"}));
        QCOMPARE(back[0].name, ink.name);
        QCOMPARE(back[1].name, second.name);
        QVERIFY(back[0].brush.tip && back[0].brush.tip->data == ink.brush.tip->data);
        // Une erreur ne remplace ni le fichier ni la liste des formes.
        QString message;
        QVERIFY(!lib.exportAbr(exported, {-1}, message) && !message.isEmpty());
        QVERIFY(saved.seek(0));
        QCOMPARE(saved.readAll(), raw);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write("ABR");
        file.close();
        const auto failed = lib.importAbr(path);
        QCOMPARE(failed.count, 0);
        QVERIFY(!failed.error.isEmpty());
        QCOMPARE(lib.count(), base + 3);
        PresetManagerDialog manager(&w);
        auto* load = manager.findChild<QPushButton*>(QStringLiteral("presetLoadBrushes"));
        QVERIFY(load && load->isEnabled());
        choose(exported);
        load->click();
        QCOMPARE(manager.list()->count(), base + 5);
        QCOMPARE(QString::fromStdString(lib.at(base + 3)->name), first + QStringLiteral(" 2"));
        QCOMPARE(QString::fromStdString(lib.at(base + 3)->group), QStringLiteral("Sélection"));
    }

    void brushesPanel()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(200, 200, true);
        w.setTool(Tool::Brush);
        QAction* cmd = w.command(QStringLiteral("window.panel.brushes"));
        QVERIFY(cmd && cmd->isEnabled());
        cmd->trigger();
        QCOMPARE(w.panelIcons()->openPanel(), QStringLiteral("brushes"));
        auto* panel = w.findChild<BrushesPanel*>();
        QVERIFY(panel && panel->isVisible());
        QTreeWidget* list = panel->list();
        QVERIFY(list->topLevelItemCount() >= 1); // puis les formes définies par l'utilisateur
        QTreeWidgetItem* general = list->topLevelItem(0);
        QCOMPARE(general->text(0), QStringLiteral("Formes générales"));
        QCOMPARE(general->childCount(), 13);
        QCOMPARE(general->child(0)->text(0), QStringLiteral("Rond flou"));
        QVERIFY(list->topLevelItemCount() >= 4 && list->topLevelItem(1)->childCount() == 8 && list->topLevelItem(2)->childCount() == 8 && list->topLevelItem(3)->childCount() == 10);
        QVERIFY(!general->child(0)->icon(0).isNull());
        w.tools().brush.size = 64;
        w.tools().brush.opacity = 0.5f;
        // Clic sur Rond dur : dureté 100 %, pas de 5 %, taille et opacité gardées
        QVERIFY(!general->isExpanded()); // les groupes intégrés partent fermés (PhotoCraft #27093)
        general->setExpanded(true);
        const QRect r = list->visualItemRect(general->child(1));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, r.center());
        QCOMPARE(w.tools().brush.hardness, 1.0f);
        QCOMPARE(w.tools().brush.spacing, 0.05f);
        QCOMPARE(w.tools().brush.size, 64.0f);
        QCOMPARE(w.tools().brush.opacity, 0.5f);
        // La taille du panneau change celle de l'outil ; la barre d'options suit
        panel->findChild<QSpinBox*>(QStringLiteral("brushesSize"))->setValue(120);
        QCOMPARE(w.tools().brush.size, 120.0f);
        // Calligraphie plate : sa taille et son angle
        QVERIFY(panel->choose(QStringLiteral("Calligraphie plate")));
        QCOMPARE(w.tools().brush.angle, 45.0f);
        QCOMPARE(panel->findChild<QSpinBox*>(QStringLiteral("brushesSize"))->value(), 28);
        // Le sélecteur de la barre d'options montre les mêmes formes ; un clic choisit Rond flou
        QTreeWidget* picker = nullptr;
        for (QTreeWidget* t : w.findChild<OptionsBar*>()->findChildren<QTreeWidget*>(QStringLiteral("brushPresetList")))
            if (t->topLevelItemCount() >= 1) picker = t;
        QVERIFY(picker);
        QCOMPARE(picker->topLevelItem(0)->childCount(), 13);
        emit picker->itemClicked(picker->topLevelItem(0)->child(0), 0);
        QCOMPARE(w.tools().brush.hardness, 0.0f);
        QCOMPARE(w.tools().brush.roundness, 1.0f);
        // Crayon dur : bord net avec le Pinceau, gardé d'une séance à l'autre ; le Crayon reste net avec toute forme
        QVERIFY(panel->choose(QStringLiteral("Crayon dur")));
        QVERIFY(w.tools().brush.aliased);
        {
            QSettings settings;
            saveToolSettings(settings, w.tools());
            ToolState back;
            loadToolSettings(settings, back);
            QVERIFY(back.brush.aliased);
        }
        w.setTool(Tool::Pencil);
        QVERIFY(panel->choose(QStringLiteral("Craie")) && w.tools().pencil.aliased && w.tools().pencil.texture.enabled);
        w.setTool(Tool::Brush);
        QVERIFY(panel->choose(QStringLiteral("Calligraphie plate")));
        QVERIFY(!w.tools().brush.aliased);
        {
            // Une liste enregistrée quand il n'y avait que les Formes générales reçoit les nouveaux groupes, une seule fois
            QSettings settings;
            auto& lib = BrushLibrary::instance();
            const auto restore = qScopeGuard([&lib] { lib.reset(); });
            lib.reset();
            QVariantList old;
            for (int i = 0; i < 13; ++i) old << QVariantMap{{QStringLiteral("name"), QString::fromStdString(lib.at(i)->name)}, {QStringLiteral("builtin"), QString::fromStdString(lib.at(i)->name)}};
            old.removeFirst();
            settings.setValue(QStringLiteral("brushes/library"), old);
            settings.remove(QStringLiteral("brushes/builtinSet"));
            lib.reload();
            QCOMPARE(lib.count(), 12 + 26);
            lib.remove(lib.count() - 1);
            lib.reload();
            QCOMPARE(lib.count(), 12 + 25);
        }
        // Le bouton du bas ouvre Paramètres de forme, qui montre l'arrondi de la forme choisie
        panel->findChild<QToolButton*>(QStringLiteral("brushesSettings"))->click();
        QCOMPARE(w.panelIcons()->openPanel(), QStringLiteral("brushSettings"));
        QCOMPARE(w.findChild<BrushSettingsPanel*>()->findChild<QSpinBox*>(QStringLiteral("tipRoundness"))->value(), 20);
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            cmd->trigger();
            w.grab().save(shots + QStringLiteral("/formes.png"));
        }
        w.close();
    }

    // Chaque outil retient sa forme prédéfinie (PhotoCraft #9014) ; , . et Maj les parcourent ; [ ] sans effet sur le pavé ;
    // ← et → tournent la pointe ; carrés de couleur avec la Pipette ; motifs des barres d'options
    void brushKeysAndSwatches()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        canvas->setFocus();
        w.setTool(Tool::Brush);
        auto* panel = w.findChild<BrushesPanel*>();
        w.command(QStringLiteral("window.panel.brushes"))->trigger();
        const auto marked = [&] { return panel->list()->currentItem() ? panel->list()->currentItem()->text(0) : QString(); };
        const auto typed = [&](Qt::Key k, Qt::KeyboardModifiers m = {}) {
            canvas->setFocus();
            QTest::keyClick(canvas, k, m);
        };
        QCOMPARE(marked(), QString());
        typed(Qt::Key_Period); // aucune forme choisie : rien
        QCOMPARE(w.tools().brushPreset(), std::string());
        QVERIFY(panel->choose(QStringLiteral("Rond flou")));
        typed(Qt::Key_Period);
        QCOMPARE(marked(), QStringLiteral("Rond dur"));
        QCOMPARE(w.tools().brush.hardness, 1.0f);
        w.setTool(Tool::Eraser);
        QCOMPARE(marked(), QString());
        w.setTool(Tool::Brush);
        QCOMPARE(marked(), QStringLiteral("Rond dur"));
        typed(Qt::Key_Comma);
        typed(Qt::Key_Comma); // au bout : rien de plus
        QCOMPARE(marked(), QStringLiteral("Rond flou"));
        typed(Qt::Key_Period, Qt::ShiftModifier);
        QCOMPARE(w.tools().brushPreset(), BrushLibrary::instance().at(BrushLibrary::instance().count() - 1)->name);
        typed(Qt::Key_Comma, Qt::ShiftModifier);
        QCOMPARE(marked(), QStringLiteral("Rond flou"));
        {
            QSettings settings;
            saveToolSettings(settings, w.tools());
            ToolState back;
            loadToolSettings(settings, back);
            back.tool = Tool::Brush;
            QCOMPARE(back.brushPreset(), std::string("Rond flou"));
        }
        // ← et → : un degré, quinze avec Maj, de −180 à 180
        w.tools().brush.angle = 0;
        typed(Qt::Key_Left);
        QCOMPARE(w.tools().brush.angle, 1.0f);
        typed(Qt::Key_Right, Qt::ShiftModifier);
        QCOMPARE(w.tools().brush.angle, -14.0f);
        w.tools().brush.angle = 180;
        typed(Qt::Key_Left);
        QCOMPARE(w.tools().brush.angle, -179.0f);
        w.tools().arrowsRotateTip = false;
        typed(Qt::Key_Left);
        QCOMPARE(w.tools().brush.angle, -179.0f);
        w.tools().arrowsRotateTip = true;
        // Le pavé de la Gomme ignore [ ] et Maj + [ ]
        w.setTool(Tool::Eraser);
        w.tools().eraser.size = 40;
        w.tools().eraser.hardness = 0.5f;
        w.tools().eraserMode = EraserMode::Block;
        typed(Qt::Key_BracketRight);
        typed(Qt::Key_BracketRight, Qt::ShiftModifier);
        QVERIFY(w.tools().eraser.size == 40 && w.tools().eraser.hardness == 0.5f);
        w.tools().eraserMode = EraserMode::Brush;
        typed(Qt::Key_BracketRight);
        typed(Qt::Key_BracketRight, Qt::ShiftModifier);
        QVERIFY(w.tools().eraser.size == 45 && w.tools().eraser.hardness == 0.75f);
        // Paramètres de forme : le flux est grisé pour le Crayon et la Gomme en mode Crayon ou Pavé
        auto* settings = w.findChild<BrushSettingsPanel*>();
        auto* flow = settings->findChild<QSpinBox*>(QStringLiteral("flowJitter"));
        const auto flowOn = [&](Tool tool, EraserMode mode) {
            w.setTool(tool);
            w.tools().eraserMode = mode;
            settings->refresh();
            return flow->isEnabled();
        };
        QVERIFY(flowOn(Tool::Brush, EraserMode::Block) && flowOn(Tool::Eraser, EraserMode::Brush));
        QVERIFY(!flowOn(Tool::Pencil, EraserMode::Brush) && !flowOn(Tool::Eraser, EraserMode::Pencil) && !flowOn(Tool::Eraser, EraserMode::Block));
        w.tools().eraserMode = EraserMode::Brush;
        // Yeux rouges : croix et œil, point actif au centre de la croix
        w.setTool(Tool::RedEye);
        QCOMPARE(canvas->cursor().shape(), Qt::BitmapCursor);
        QCOMPARE(canvas->cursor().hotSpot(), QPoint(7, 7));
        // Pipette : le carré d'arrière-plan passe au premier plan, celui de premier plan ne change rien
        w.setTool(Tool::Eyedropper);
        w.tools().foreground = Qt::red;
        w.tools().background = Qt::blue;
        ColorWell* well = nullptr;
        for (ColorWell* c : w.findChildren<ColorWell*>())
            if (c->isVisible()) well = c;
        QVERIFY(well);
        QTest::mouseClick(well, Qt::LeftButton, {}, QPoint(6, 6));
        QCOMPARE(w.tools().foreground, QColor(Qt::red));
        QTest::mouseClick(well, Qt::LeftButton, {}, QPoint(35, 35));
        QVERIFY(w.tools().foreground == QColor(Qt::blue) && w.tools().background == QColor(Qt::red));
        // Pot de peinture : le motif reste montré, grisé avec le premier plan ; info-bulle avec la taille
        w.setTool(Tool::PaintBucket);
        auto* swatch = w.findChild<QToolButton*>(QStringLiteral("bucketPattern"));
        auto* source = w.findChild<QComboBox*>(QStringLiteral("bucketSource"));
        source->setCurrentIndex(0);
        QVERIFY(swatch->isVisible() && !swatch->isEnabled());
        source->setCurrentIndex(1);
        QVERIFY(swatch->isEnabled());
        const img::Pattern first = img::builtinPatterns()[0].items[0];
        QCOMPARE(swatch->toolTip(), QStringLiteral("%1 (%2 x %3 pixels)").arg(QString::fromStdString(first.name)).arg(first.width).arg(first.height));
        source->setCurrentIndex(0);
        // « Utiliser le motif » : seulement avec une sélection
        w.setTool(Tool::Patch);
        auto* use = w.findChild<QPushButton*>(QStringLiteral("usePattern"));
        QVERIFY(!use->isEnabled());
        w.command(QStringLiteral("select.all"))->trigger();
        QVERIFY(use->isEnabled());
        w.command(QStringLiteral("select.deselect"))->trigger();
        QVERIFY(!use->isEnabled());
        // Panneau Motifs avec le Tampon de motif : son motif à lui suit
        auto* patterns = w.panel(QStringLiteral("patterns"))->findChild<PatternPicker*>();
        QVERIFY(patterns);
        w.setTool(Tool::PatternStamp);
        emit patterns->chosen(img::builtinPatterns()[0].items[1]);
        QCOMPARE(w.tools().stampPattern().name, img::builtinPatterns()[0].items[1].name);
        // … quel que soit l'outil (PhotoCraft #31574)
        w.setTool(Tool::PaintBucket);
        emit patterns->chosen(first);
        QCOMPARE(w.tools().stampPattern().name, first.name);
    }

    // Le bord droit d'un sélecteur l'élargit, sans bouger son bord gauche ; la taille est retenue (PhotoCraft #26408)
    void pickerResize()
    {
        for (const char* key : {"brushes/pickerSize", "shapes/pickerSize"}) QSettings().remove(QLatin1String(key));
        MainWindow w;
        w.resize(1000, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(200, 200, true);
        const auto drag = [](QWidget* edge, QPoint by) {
            const QPointF from(2, 2), to = from + by;
            QTest::mousePress(edge, Qt::LeftButton, {}, from.toPoint());
            QMouseEvent move(QEvent::MouseMove, to, edge->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(edge, &move);
            QTest::mouseRelease(edge, Qt::LeftButton, {}, from.toPoint());
        };
        const auto check = [&](QToolButton* button, const char* key) {
            auto* menu = button->menu();
            menu->popup(w.mapToGlobal(QPoint(20, 40)));
            QTRY_VERIFY(menu->isVisible());
            auto* right = menu->findChild<QWidget*>(QStringLiteral("popupRightEdge"));
            QVERIFY(right && right->isVisible());
            QWidget* content = right->parentWidget();
            const int left = menu->x(), width = content->width(), height = content->height(), outer = menu->width();
            drag(right, QPoint(120, 40));
            QCOMPARE(content->size(), QSize(width + 120, height));
            QCOMPARE(menu->width(), outer + 120);
            QCOMPARE(menu->x(), left);
            drag(menu->findChild<QWidget*>(QStringLiteral("popupBottomEdge")), QPoint(50, 30));
            QCOMPARE(content->size(), QSize(width + 120, height + 30));
            menu->close();
            QCOMPARE(QSettings().value(QLatin1String(key)).toSize(), content->size());
            const QSize kept = content->size();
            menu->popup(w.mapToGlobal(QPoint(20, 40)));
            QTRY_VERIFY(menu->isVisible());
            QCOMPARE(content->size(), kept);
            // Jamais plus petit que son contenu, ni hors de l'écran
            drag(right, QPoint(-5000, 0));
            QVERIFY(content->width() >= 180 && content->width() < width + 120);
            drag(right, QPoint(9000, 0));
            QVERIFY(menu->geometry().right() <= menu->screen()->availableGeometry().right() + 4);
            menu->close();
            QSettings().remove(QLatin1String(key));
        };
        w.setTool(Tool::Brush);
        QToolButton* brush = nullptr;
        for (auto* b : w.findChild<OptionsBar*>()->findChildren<QToolButton*>(QStringLiteral("brushPresetButton")))
            if (b->isVisible()) brush = b;
        QVERIFY(brush);
        check(brush, "brushes/pickerSize");
        if (QTest::currentTestFailed()) return;
        w.setTool(Tool::CustomShape);
        check(w.findChild<QToolButton*>(QStringLiteral("customShapeButton")), "shapes/pickerSize");
        if (QTest::currentTestFailed()) return;
        // Le sélecteur compact des outils à forme ronde garde la taille de son contenu
        w.setTool(Tool::Healing);
        for (auto* b : w.findChild<OptionsBar*>()->findChildren<QToolButton*>(QStringLiteral("brushPresetButton")))
            if (b->isVisible()) brush = b;
        brush->menu()->popup(w.mapToGlobal(QPoint(20, 40)));
        QTRY_VERIFY(brush->menu()->isVisible());
        QVERIFY(!brush->menu()->findChild<QWidget*>(QStringLiteral("popupRightEdge"))->isVisible());
        brush->menu()->close();
    }

    // Sélecteur de formes, barre et canevas (PhotoCraft #25070 à #25072, #25074 et #25075).
    void brushPickerInteraction()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* session = w.newDocument(200, 200, true)->session();
        const int before = session->history().count();
        w.setTool(Tool::Brush);
        auto* bar = w.findChild<OptionsBar*>();
        auto& tools = w.tools();
        tools.brushPresets.erase(Tool::Brush);
        tools.brush.size = 93;
        tools.brush.hardness = 0.43f;
        tools.brush.spacing = 0.37f;
        bar->refresh();
        QToolButton* button = nullptr;
        for (auto* b : bar->findChildren<QToolButton*>(QStringLiteral("brushPresetButton")))
            if (b->isVisible()) button = b;
        QVERIFY(button && button->menu());
        auto* menu = button->menu();
        auto* list = menu->findChild<QTreeWidget*>(QStringLiteral("brushPresetList"));
        auto* search = menu->findChild<QLineEdit*>(QStringLiteral("brushPresetSearch"));
        auto* size = menu->findChild<QSpinBox*>(QStringLiteral("brushPresetSize"));
        QVERIFY(list && search && size);
        const QRect screen = button->screen()->availableGeometry();
        const QPoint anchor = button->mapToGlobal(QPoint(button->width() / 2, button->height()));
        menu->popup(button->mapToGlobal(QPoint(0, button->height())));
        QTRY_VERIFY(menu->isVisible());
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) menu->grab().save(shots + QStringLiteral("/brush-picker.png"));
        QVERIFY(menu->width() < 340 && menu->height() < 420);
        const int left = std::clamp(anchor.x() - menu->width() / 2, screen.x(), screen.right() + 1 - menu->width());
        QTRY_VERIFY((menu->pos() - QPoint(left, anchor.y())).manhattanLength() < 3);
        auto* folder = list->topLevelItem(0);
        auto* soft = folder->child(0);
        auto* hard = folder->child(1);
        const auto click = [&](QTreeWidgetItem* item) {
            list->scrollToItem(item);
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualItemRect(item).center());
        };
        click(hard);
        QVERIFY(menu->isVisible());
        QCOMPARE(tools.brush.hardness, 1.f);
        size->setValue(340);
        QCOMPARE(tools.brush.size, 340.f);
        search->setFocus();
        QTest::keyClicks(search, "fLoU");
        QVERIFY(!folder->isHidden() && !soft->isHidden() && hard->isHidden());
        QTest::keyClick(search, Qt::Key_Escape);
        QVERIFY(!menu->isVisible());
        QVERIFY(tools.brushPreset().empty());
        QCOMPARE(tools.brush.size, 93.f);
        QCOMPARE(tools.brush.hardness, 0.43f);
        QCOMPARE(tools.brush.spacing, 0.37f);

        const QPoint pointer = screen.topLeft() + QPoint(100, 100);
        QVERIFY(bar->popupBrushPreset(pointer));
        QTRY_COMPARE(menu->pos(), pointer + QPoint(8, 0));
        QVERIFY(search->text().isEmpty() && !hard->isHidden());
        click(hard);
        QTest::keyClick(list, Qt::Key_Return);
        QVERIFY(!menu->isVisible());
        QCOMPARE(tools.brushPreset(), std::string("Rond dur"));
        QVERIFY(bar->popupBrushPreset(QPoint(pointer.x(), screen.bottom() - 3)));
        QTRY_COMPARE(menu->geometry().bottom(), screen.bottom());
        QCOMPARE(menu->x(), pointer.x() + 8);
        click(soft);
        QCOMPARE(tools.brush.hardness, 0.f);
        QTest::keyClick(search, Qt::Key_Escape); // recherche vide
        QVERIFY(!menu->isVisible());
        QCOMPARE(tools.brushPreset(), std::string("Rond dur"));
        QCOMPARE(tools.brush.hardness, 1.f);
        QCOMPARE(list->currentItem(), hard);
        QVERIFY(bar->popupBrushPreset(pointer));
        click(soft);
        QTest::mouseDClick(list->viewport(), Qt::LeftButton, {}, list->visualItemRect(soft).center());
        QVERIFY(!menu->isVisible());
        QCOMPARE(tools.brushPreset(), std::string("Rond flou"));
        QCOMPARE(session->history().count(), before);
    }

    // Une saisie incorrecte annule le champ. Un dépassement insère la borne et laisse continuer (#25073, #11817).
    void brushPickerEntry()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(200, 200, true);
        w.setTool(Tool::Brush);
        auto* bar = w.findChild<OptionsBar*>();
        auto& b = w.tools().brush;
        b.size = 93;
        b.hardness = 0.43f;
        bar->refresh();
        QVERIFY(bar->popupBrushPreset(QPoint(90, 90)));
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        QVERIFY(menu);
        auto* size = menu->findChild<QSpinBox*>(QStringLiteral("brushPresetSize"));
        auto* hardness = menu->findChild<QSpinBox*>(QStringLiteral("brushPresetHardness"));
        QVERIFY(size && hardness);
        const auto enter = [](QSpinBox* box, const char* text, Qt::Key key = Qt::Key_Tab) {
            box->setFocus();
            box->selectAll();
            QTest::keyClicks(box, QLatin1String(text));
            QTest::keyClick(box, key);
            QCoreApplication::processEvents();
        };
        const auto alert = [&]() -> QMessageBox* {
            for (auto* box : w.findChildren<QMessageBox*>(QStringLiteral("brushEntryWarning")))
                if (box->isVisible()) return box;
            return nullptr;
        };
        enter(size, "2.5");
        QCOMPARE(b.size, 2.f);
        QVERIFY(menu->isVisible() && !alert());
        enter(size, "40");
        QCOMPARE(b.size, 40.f);
        enter(size, "9999");
        QCOMPARE(b.size, 5000.f);
        QTRY_VERIFY(alert());
        QVERIFY(alert()->text().contains(QStringLiteral("5000")));
        QVERIFY(menu->isVisible());
        QTest::keyClick(alert(), Qt::Key_Return);
        QTRY_VERIFY(menu->isVisible() && !alert());
        enter(hardness, "150", Qt::Key_Return);
        QCOMPARE(b.hardness, 1.f);
        QTRY_VERIFY(alert());
        QVERIFY(menu->isVisible());
        alert()->accept();
        QTRY_VERIFY(menu->isVisible() && !alert());
        enter(size, "0");
        QCOMPARE(b.size, 1.f);
        QTRY_VERIFY(alert());
        alert()->accept();
        QTRY_VERIFY(menu->isVisible() && !alert());
        enter(size, "abc", Qt::Key_Escape);
        QVERIFY(!menu->isVisible() && !alert());
        QCOMPARE(b.size, 93.f);
        QCOMPARE(b.hardness, 0.43f);
        for (auto* field : {size, hardness}) {
            for (const char* text : {"8 30", "8x", "abc"}) {
                QVERIFY(bar->popupBrushPreset(QPoint(90, 90)));
                enter(field, text);
                QTRY_VERIFY2_WITH_TIMEOUT(alert(), qPrintable(QStringLiteral("%1 %2 ➜ %3").arg(field->objectName(), QLatin1String(text), field->text())), 1000);
                QVERIFY(alert()->text().contains(QStringLiteral("incorrecte")));
                QVERIFY(!menu->isVisible());
                alert()->accept();
                QTRY_VERIFY(!menu->isVisible() && !alert());
                QCOMPARE(b.size, 93.f);
                QCOMPARE(b.hardness, 0.43f);
            }
        }
        QVERIFY(bar->popupBrushPreset(QPoint(90, 90)));
        enter(size, "24", Qt::Key_Return);
        QCOMPARE(b.size, 24.f);
        QVERIFY(!menu->isVisible() && !alert());
        // La fermeture valide aussi le nombre resté en cours de saisie, une seule fois.
        QVERIFY(bar->popupBrushPreset(QPoint(90, 90)));
        size->setFocus();
        size->selectAll();
        QTest::keyClicks(size, QStringLiteral("9999"));
        menu->close();
        QTRY_VERIFY(alert());
        alert()->accept();
        QCOMPARE(b.size, 5000.f);
        QVERIFY(!menu->isVisible());
        QVERIFY(bar->popupBrushPreset(QPoint(90, 90)));
        size->setFocus();
        QTest::keyClick(size, Qt::Key_Tab);
        QCoreApplication::processEvents();
        QVERIFY(!alert());
        menu->close();
    }

    // Sélecteur de forme réduit du Correcteur, de la Gomme d'arrière-plan… : Pas, Angle, Arrondi, Taille au lieu de la liste ;
    // Entrée ferme le sélecteur (PhotoCraft fc0044fb89 #12107, b5f21008fa)
    void compactBrushPicker()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(200, 200, true);
        const auto open = [&](Tool tool) -> QMenu* {
            w.setTool(tool);
            for (QToolButton* b : w.findChildren<QToolButton*>())
                if (b->isVisible() && b->menu() && b->menu()->findChild<QWidget*>(QStringLiteral("compactBrush"))) {
                    b->menu()->popup(b->mapToGlobal(QPoint(0, b->height())));
                    return b->menu();
                }
            return nullptr;
        };
        for (const auto& [tool, list, compact] : std::initializer_list<std::tuple<Tool, bool, bool>>{{Tool::Brush, true, false},
                                                                                                      {Tool::Healing, false, true},
                                                                                                      {Tool::SpotHealing, false, true},
                                                                                                      {Tool::BackgroundEraser, false, true},
                                                                                                      {Tool::ColorReplacement, false, true},
                                                                                                      {Tool::QuickSelection, false, true},
                                                                                                      {Tool::SelectionBrush, false, false}}) {
            QMenu* menu = open(tool);
            QVERIFY(menu);
            QCOMPARE(menu->findChild<QTreeWidget*>()->isVisible(), list);
            QCOMPARE(menu->findChild<QWidget*>(QStringLiteral("compactBrush"))->isVisible(), compact);
            if (compact) {
                const bool healing = tool == Tool::Healing;
                QCOMPARE(menu->findChild<QSpinBox*>(QStringLiteral("compactRoundness"))->minimum(), healing ? 0 : 1);
                QCOMPARE(menu->findChild<QLabel*>(QStringLiteral("compactPressureWarning"))->isVisible(), healing || tool == Tool::ColorReplacement);
            }
            menu->close();
        }
        QMenu* menu = open(Tool::Healing);
        img::BrushSettings& b = w.tools().heal.brush;
        auto* size = menu->findChild<QComboBox*>(QStringLiteral("compactSize"));
        QCOMPARE(size->currentData().toInt(), int(img::BrushControl::PenPressure));
        QVERIFY(!b.pressureSize);
        size->setCurrentIndex(0);
        QVERIFY(!menu->findChild<QLabel*>(QStringLiteral("compactPressureWarning"))->isVisible());
        menu->findChild<QSpinBox*>(QStringLiteral("compactRoundness"))->setValue(0);
        QCOMPARE(b.roundness, 0.f);
        img::BrushSettings saved;
        brushFromMap(brushToMap(b), saved);
        QCOMPARE(saved.roundness, 0.f);
        auto* spacing = menu->findChild<QSpinBox*>(QStringLiteral("compactSpacing"));
        QCOMPARE(spacing->value(), static_cast<int>(std::lround(b.spacing * 100)));
        spacing->setValue(60);
        menu->findChild<QSpinBox*>(QStringLiteral("compactAngle"))->setValue(-45);
        menu->findChild<QSpinBox*>(QStringLiteral("compactRoundness"))->setValue(30);
        menu->findChild<QComboBox*>(QStringLiteral("compactSize"))->setCurrentIndex(1);
        QVERIFY(b.spacing == 0.6f && b.angle == -45 && b.roundness == 0.3f);
        QVERIFY(b.shapeDynamics.enabled && b.shapeDynamics.size.control == img::BrushControl::PenPressure);
        QVERIFY(menu->isVisible());
        QTest::keyClick(spacing, Qt::Key_Return);
        QVERIFY(!menu->isVisible());
    }

    // Fichier › Scripts › Parcourir… (PhotoCraft) : un script s'exécute ; enregistré dans une action, il est une étape
    // qui nomme le fichier ; une commande inconnue ou de l'ExtendScript sont refusés
    void browseScript()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(16, 16, true);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 16, 16}, {200, 10, 10, 255});
        s->notifyPixels(QRect(0, 0, 16, 16));
        s->commit(QStringLiteral("Remplir"));
        QTemporaryDir dir;
        const auto write = [&](const QString& name, const QByteArray& text) {
            QFile f(dir.filePath(name));
            if (f.open(QIODevice::WriteOnly)) f.write(text);
            return dir.filePath(name);
        };
        const QString script = write(QStringLiteral("negatif.txt"), "# négatif\nimage.adjustments.invert\n");
        QVERIFY(w.command(QStringLiteral("file.scripts.browse"))->isEnabled());
        QVERIFY(w.browseScript(script));
        QCOMPARE(s->doc().layer(0).pixelAt(3, 3), (img::Rgba8{55, 245, 245, 255}));
        // Refus : commande inconnue, ExtendScript (un message, rien d'exécuté)
        const auto refused = [&](const QString& path, const QString& part) {
            bool told = false;
            QTimer::singleShot(0, [&] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    told = box->text().contains(part);
                    box->accept();
                }
            });
            QVERIFY(!w.browseScript(path));
            QVERIFY(told);
        };
        refused(write(QStringLiteral("faux.txt"), "image.adjustments.invert\nnope.command\n"), QStringLiteral("nope.command"));
        refused(write(QStringLiteral("ps.jsx"), "app.activeDocument.flatten();"), QStringLiteral("ExtendScript"));
        QCOMPARE(s->doc().layer(0).pixelAt(3, 3), (img::Rgba8{55, 245, 245, 255}));
        // Enregistré : une étape Parcourir… qui nomme le fichier ; rejouée, elle relance le script sans boîte
        ActionsPanel* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        panel->setSets(ActionsPanel::defaultSets());
        panel->select({0, -1, -1});
        QTimer::singleShot(0, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
        });
        QVERIFY(panel->newAction());
        w.browseScriptPath_ = script;
        w.command(QStringLiteral("file.scripts.browse"))->trigger();
        w.browseScriptPath_.clear();
        panel->stop();
        const img::Action& action = panel->sets()[0].actions.back();
        QCOMPARE(action.steps.size(), size_t(1));
        QCOMPARE(QString::fromStdString(action.steps[0].command), QStringLiteral("file.scripts.browse"));
        QCOMPARE(QString::fromStdString(action.steps[0].values.at(0)), script);
        QCOMPARE(s->doc().layer(0).pixelAt(3, 3), (img::Rgba8{200, 10, 10, 255})); // inversé deux fois
        QVERIFY(panel->playAction(0, static_cast<int>(panel->sets()[0].actions.size()) - 1));
        QCOMPARE(s->doc().layer(0).pixelAt(3, 3), (img::Rgba8{55, 245, 245, 255}));
    }

    // Options d'aperçu 32 bits : une étape d'action avec ses trois réglages, rejouée sur un autre document (PhotoCraft #27409)
    void hdrPreviewActionStep()
    {
        MainWindow w;
        const auto open = [&](bool deep) {
            Session* s = w.newDocument(20, 16, true)->session();
            if (deep) w.command(QStringLiteral("image.mode.bits32"))->trigger();
            return s;
        };
        QCOMPARE(open(true)->doc().color.format.sample, img::SampleType::F32);
        auto* panel = w.findChild<ActionsPanel*>();
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Aperçu"}}}});
        panel->select({0, 0, -1});
        const auto answer = [&](bool ok) {
            QTimer::singleShot(0, &w, [ok] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                dlg->findChild<QDoubleSpinBox*>(QStringLiteral("exposure"))->setValue(2);
                dlg->findChild<QDoubleSpinBox*>(QStringLiteral("gamma"))->setValue(1.5);
                ok ? dlg->accept() : dlg->reject();
            });
            w.command(QStringLiteral("view.thirtyTwoBitPreviewOptions"))->trigger();
        };
        panel->startRecording();
        answer(false);
        answer(true);
        panel->stop();
        const auto& steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(steps.size(), size_t(1));
        QCOMPARE(QString::fromStdString(steps[0].label), QStringLiteral("Options d'aperçu 32 bits"));
        open(true);
        const auto shown = [&] { return w.currentCanvas()->viewColor().hdr; };
        QCOMPARE(shown().exposure, 0.f);
        QVERIFY(panel->playAction(0, 0));
        QVERIFY(!shown().highlights && shown().exposure == 2.f && shown().gamma == 1.5f);
        // Un document qui n'est pas en 32 bits : la lecture s'arrête, son aperçu ne change pas
        open(false);
        QString refusal;
        panel->askContinue = [&](const QString& why) { return refusal = why, false; };
        QVERIFY(!panel->playAction(0, 0));
        QVERIFY(!refusal.isEmpty());
        QCOMPARE(shown().exposure, 0.f);
    }

    // Fichier › Automatisation › Modules externes Generator › Fichiers d'image (PhotoCraft) : avec « Activer le générateur », les calques nommés comme des
    // fichiers sont écrits (taille, format, variantes « default »), maintenant puis à chaque enregistrement
    void imageAssets()
    {
        Preferences p = Preferences::load();
        const Preferences saved = p;
        const auto restore = qScopeGuard([saved] { restorePreferences(saved); });
        p.generatorEnabled = false;
        p.save();
        {
            MainWindow w;
            w.newDocument(20, 10, true);
            QVERIFY(!w.command(QStringLiteral("file.generate.imageAssets"))->isEnabled()); // générateur désactivé
        }
        p.generatorEnabled = true;
        p.save();
        MainWindow w;
        Session* s = w.newDocument(40, 20, true)->session();
        QVERIFY(w.command(QStringLiteral("file.generate.imageAssets"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("file.generate.imageAssets"))->isChecked());
        // Un calque rouge de 10 × 6 : « rouge.png, 200% grand.jpg8 » ; un calque vide « vide.gif »
        s->addLayer();
        s->doc().layer(s->doc().active()).pixels.fillRect({5, 2, 10, 6}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 40, 20));
        s->renameLayer(s->doc().active(), QStringLiteral("rouge.png, 200% grand.jpg8"));
        s->addLayer();
        s->renameLayer(s->doc().active(), QStringLiteral("vide.gif"));
        QTemporaryDir dir;
        QStringList errors;
        QStringList files = w.generateImageAssets(s, dir.path(), &errors);
        QCOMPARE(files.size(), qsizetype(2));
        QCOMPARE(errors, QStringList()); // un calque vide ne demande rien (PhotoCraft #29972) ; avec un effet, ou hors de l'image, il est signalé
        const int last = s->doc().active();
        s->doc().layer(last).pixels.fillRect({500, 500, 10, 6}, {255, 0, 0, 255});
        w.generateImageAssets(s, dir.path(), &errors);
        QCOMPARE(errors.size(), qsizetype(1));
        s->doc().layer(last).pixels.clear();
        auto style = std::make_shared<img::LayerStyle>();
        style->items.emplace_back();
        s->doc().layer(last).style = style;
        w.generateImageAssets(s, dir.path(), &errors);
        QCOMPARE(errors.size(), qsizetype(1));
        QVERIFY(errors[0].startsWith(QStringLiteral("vide.gif")));
        QImage red(dir.filePath(QStringLiteral("rouge.png")));
        QCOMPARE(red.size(), QSize(10, 6));
        QCOMPARE(red.pixelColor(3, 3), QColor(255, 0, 0));
        QImage big(dir.filePath(QStringLiteral("grand.jpg")));
        QCOMPARE(big.size(), QSize(20, 12));
        // Variantes : « default 50% bas/ + @2x »
        s->addLayer();
        s->renameLayer(s->doc().active(), QStringLiteral("default 50% bas/ + 200% @2x"));
        s->renameLayer(s->doc().active() - 1, QStringLiteral("x.gif"));
        QTemporaryDir dir2;
        files = w.generateImageAssets(s, dir2.path(), &errors);
        QVERIFY(QFile::exists(dir2.filePath(QStringLiteral("bas/rouge.png"))));
        QCOMPARE(QImage(dir2.filePath(QStringLiteral("bas/rouge.png"))).size(), QSize(5, 3));
        QCOMPARE(QImage(dir2.filePath(QStringLiteral("rouge@2x.png"))).size(), QSize(20, 12));
        // « 200% grand.jpg » a sa propre taille : les variantes ne la changent pas (PhotoCraft #29966)
        QCOMPARE(QImage(dir2.filePath(QStringLiteral("bas/grand.jpg"))).size(), QSize(20, 12));
        QCOMPARE(QImage(dir2.filePath(QStringLiteral("grand@2x.jpg"))).size(), QSize(20, 12));
        // Deux calques qui écrivent le même fichier : le plus bas le garde (PhotoCraft #29971)
        s->renameLayer(s->doc().active(), QStringLiteral("Calque"));
        s->doc().layer(s->doc().active() - 1).pixels.fillRect({0, 0, 4, 4}, {0, 0, 255, 255});
        s->notifyPixels(QRect(0, 0, 40, 20));
        s->renameLayer(s->doc().active() - 1, QStringLiteral("Rouge.PNG"));
        files = w.generateImageAssets(s, dir2.path(), &errors);
        QVERIFY(errors.size() == 1 && errors[0].contains(QStringLiteral("un autre calque")));
        QCOMPARE(QImage(dir2.filePath(QStringLiteral("rouge.png"))).size(), QSize(10, 6));
        QCOMPARE(QImage(dir2.filePath(QStringLiteral("rouge.png"))).pixelColor(3, 3), QColor(255, 0, 0));
        // Un nom qui sort du dossier : refusé
        s->renameLayer(s->doc().active() - 1, QStringLiteral("../dehors.png"));
        files = w.generateImageAssets(s, dir2.path(), &errors);
        QVERIFY(!QFile::exists(QFileInfo(dir2.path()).dir().filePath(QStringLiteral("dehors.png"))));
        // Activé : écrit à l'enregistrement, dans « <document>-assets »
        s->renameLayer(s->doc().active() - 1, QStringLiteral("enregistre.png"));
        w.command(QStringLiteral("file.generate.imageAssets"))->trigger();
        QVERIFY(s->imageAssets());
        QTemporaryDir dir3;
        const QString doc = dir3.filePath(QStringLiteral("affiche.imagine"));
        QVERIFY(w.writeFile(w.currentCanvas(), doc));
        QVERIFY(QFile::exists(dir3.filePath(QStringLiteral("affiche-assets/enregistre.png"))));
    }

    // Fichier › Automatisation › Fusion HDR Pro… (PhotoCraft) : trois expositions sans EXIF, IL donnés ; 16 bits par
    // défaut, puis 32 bits linéaire ; boîtes des sources et des IL manuels
    void mergeToHdrPro()
    {
        QTemporaryDir dir;
        QStringList paths;
        for (const auto& [name, k] : std::vector<std::pair<QString, double>>{{QStringLiteral("sombre.png"), 0.25}, {QStringLiteral("moyen.png"), 1},
                                                                             {QStringLiteral("clair.png"), 4}}) {
            QImage im(64, 48, QImage::Format_RGB32);
            for (int y = 0; y < 48; ++y)
                for (int x = 0; x < 64; ++x) {
                    const double r = 0.004 * std::pow(2.0, 8.0 * x / 63) * k;
                    const int v = static_cast<int>(std::lround(img::linearToSrgb(static_cast<float>(std::min(r, 1.0))) * 255));
                    im.setPixel(x, y, qRgb(v, v, v));
                }
            QVERIFY(im.save(dir.filePath(name)));
            paths << dir.filePath(name);
        }
        MainWindow w;
        QVERIFY(w.command(QStringLiteral("file.automate.mergeToHdrPro"))->isEnabled()); // sans document
        // Lecture : pas d'EXIF, aperçus et luminosités dans l'ordre
        std::vector<MainWindow::HdrSourceImage> sources;
        QString error;
        QVERIFY(w.loadHdrSources(paths, sources, error));
        QCOMPARE(sources.size(), size_t(3));
        QVERIFY(!sources[0].exifEv && sources[0].brightness < sources[1].brightness && sources[1].brightness < sources[2].brightness);
        QVERIFY(!w.loadHdrSources(paths.mid(0, 1), sources, error));
        // Tailles différentes : refusé avec le message de PhotoCraft
        QImage(10, 10, QImage::Format_RGB32).save(dir.filePath(QStringLiteral("petit.png")));
        QVERIFY(!w.loadHdrSources({paths[0], dir.filePath(QStringLiteral("petit.png"))}, sources, error));
        QCOMPARE(error, QStringLiteral("Les images à fusionner doivent avoir la même taille"));
        // La commande, sans boîte : IL -2, 0, 2 ; réglages enregistrés par défaut (16 bits, Adaptation locale)
        QSettings().remove(QStringLiteral("mergeHdr"));
        QSettings().setValue(QStringLiteral("mergeHdr/align"), false); // exactement le même cadrage que l’aperçu ci-dessous
        w.mergeHdrPaths_ = paths;
        w.mergeHdrEvs_ = std::vector<double>{-2, 0, 2};
        QVERIFY(!w.currentCanvas());
        w.command(QStringLiteral("file.automate.mergeToHdrPro"))->trigger();
        QVERIFY(w.currentCanvas());
        Session* s = w.currentCanvas()->session();
        QCOMPARE(s->doc().width(), 64);
        QVERIFY(s->doc().color.format.sample == img::SampleType::U16);
        QCOMPARE(s->doc().layerCount(), 1);
        QVERIFY(s->doc().hasBackground());
        std::vector<uint8_t> out(64 * 48 * 4);
        s->doc().composite({0, 0, 64, 48}, out.data(), 64 * 4);
        QVERIFY(out[(20 * 64 + 60) * 4] > out[(20 * 64 + 3) * 4] + 60);
        // 32 bits : radiance linéaire, profil linéaire
        mergehdr::Settings st;
        st.mode = 32;
        st.save();
        w.command(QStringLiteral("file.automate.mergeToHdrPro"))->trigger();
        s = w.currentCanvas()->session();
        QVERIFY(s->doc().color.format.sample == img::SampleType::F32);
        std::vector<float> px(64 * 48 * 4);
        s->doc().compositeNative(s->doc().bounds(), px.data());
        QVERIFY(px[(20 * 64 + 60) * 4] / std::max(px[(20 * 64 + 3) * 4], 1e-6f) > 32);
        QSettings().remove(QStringLiteral("mergeHdr"));
        w.mergeHdrPaths_.clear();
        w.mergeHdrEvs_.reset();

        // Les réglages de la fusion voient la radiance des fichiers, avant de créer le document.
        QVERIFY(w.loadHdrSources(paths, sources, error));
        std::vector<const mergehdr::Preview::Pixels*> refs;
        for (const auto& source : sources) refs.push_back(&source.px);
        mergehdr::Preview preview(64, 48, refs, {0.25, 1, 4});
        const QImage local = preview.render({});
        QCOMPARE(local.size(), QSize(64, 48));
        for (int y = 0; y < 48; ++y)
            for (int x = 0; x < 64; ++x)
                QVERIFY(std::abs(qRed(local.pixel(x, y)) - out[(y * 64 + x) * 4]) <= 1);
        mergehdr::Settings radiance;
        radiance.mode = 32;
        const QImage linear = preview.render(radiance);
        QVERIFY(local != linear);
        radiance.tone.exposure = 4;
        QCOMPARE(preview.render(radiance), linear);
        radiance.removeGhosts = true;
        QVERIFY(!preview.render(radiance).isNull());
        QCOMPARE(preview.render({}), local);
        const auto* original = w.currentSession();
        const auto oldSettings = QSettings().value(QStringLiteral("mergeHdr/mode"));
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<MergeHdrSettingsDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { dlg->reject(); });
            auto* label = dlg->findChild<QLabel*>("hdrPreview");
            QVERIFY(label);
            QTRY_VERIFY(!label->pixmap().isNull());
            const QImage start = label->pixmap().toImage();
            dlg->findChild<QDoubleSpinBox*>("hdrExposure")->setValue(2);
            QTRY_VERIFY(label->pixmap().toImage() != start);
            const QString dest = qEnvironmentVariable("IMAGINE_CAPTURES");
            if (!dest.isEmpty()) dlg->grab().save(dest + QStringLiteral("/fusion-hdr.png"));
            dlg->findChild<QComboBox*>("hdrMode")->setCurrentIndex(0);
            QTRY_COMPARE(label->pixmap().toImage(), linear.scaled(label->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
            dlg->findChild<QComboBox*>("hdrMode")->setCurrentIndex(1);
            dlg->findChild<QDoubleSpinBox*>("hdrExposure")->setValue(0);
            QTRY_COMPARE(label->pixmap().toImage(), start);
            auto* tabs = dlg->findChild<QTabWidget*>("hdrTabs");
            tabs->setCurrentIndex(1);
            auto* editor = dlg->findChild<QWidget*>("hdrCurve");
            QTest::mousePress(editor, Qt::LeftButton, Qt::NoModifier, QPoint(120, 138));
            const QPoint end(120, 63);
            QMouseEvent move(QEvent::MouseMove, end, editor->mapToGlobal(end), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(editor, &move);
            QTest::mouseRelease(editor, Qt::LeftButton, Qt::NoModifier, end);
            auto* corner = dlg->findChild<QCheckBox*>("hdrCorner");
            QVERIFY(corner->isEnabled());
            corner->click();
            QTRY_VERIFY(label->pixmap().toImage() != start);
            QCOMPARE(dlg->settings().tone.curve.size(), size_t(3));
            QVERIFY(dlg->settings().tone.curve[1].second > .7f);
            QCOMPARE(dlg->settings().tone.corners[1], 1);
            QVERIFY(qRed(label->pixmap().toImage().pixel(280, 100)) > qRed(start.pixel(280, 100)) + 15);
            if (!dest.isEmpty()) dlg->grab().save(dest + QStringLiteral("/fusion-courbe.png"));
        });
        QVERIFY(!w.mergeToHdr(sources, false, std::vector<double>{-2, 0, 2}, {}, error, true));
        QVERIFY(error.isEmpty());
        QCOMPARE(w.currentSession(), original);
        QCOMPARE(QSettings().value(QStringLiteral("mergeHdr/mode")), oldSettings);
        QVERIFY(!QApplication::overrideCursor());
        std::vector<img::hdr::Px> wide(1024 * 3, {.5f, .4f, .3f, 1.f});
        mergehdr::Preview reduced(1024, 3, {&wide, &wide}, {1, 2});
        QCOMPARE(reduced.render({}).size(), QSize(512, 1));
        mergehdr::Settings stored;
        stored.tone.smoothEdges = true;
        stored.tone.curve = {{0, 0}, {100 / 255.f, 180 / 255.f}, {1, 1}};
        stored.tone.corners = {0, 1, 0};
        stored.otherGamma = 1.35f;
        stored.save();
        const auto restored = mergehdr::Settings::load();
        QCOMPARE(img::writeHdt(restored.preset()), img::writeHdt(stored.preset()));
        QVERIFY(preview.render(restored) != local);
        QSettings().remove(QStringLiteral("mergeHdr"));

        // Boîte des sources : OK et l'alignement attendent deux fichiers ; pas de doublon
        HdrSourcesDialog src(&w, false, {});
        auto* ok = src.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
        QVERIFY(!ok->isEnabled() && !src.findChild<QPushButton*>(QStringLiteral("hdrAddOpen"))->isEnabled());
        src.addFiles({paths[0], paths[0]});
        QVERIFY(!ok->isEnabled() && !src.findChild<QCheckBox*>(QStringLiteral("hdrAlign"))->isEnabled());
        src.addFolder(dir.path()); // par nom : clair, moyen, petit, sombre (déjà là)
        QCOMPARE(src.files().size(), qsizetype(4));
        QVERIFY(ok->isEnabled());

        // IL manuels : de la plus claire à la plus sombre ; OK attend que chaque image ait été vue
        std::vector<HdrManualEvDialog::Source> shown;
        for (const auto& b : {0.2, 0.8, 0.5}) shown.push_back({QStringLiteral("x"), QImage(4, 4, QImage::Format_RGB32), b});
        HdrManualEvDialog ev(&w, shown);
        auto* evOk = ev.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
        QCOMPARE(ev.findChild<QLabel*>(QStringLiteral("hdrEvCaption"))->text(), QStringLiteral("Image 1 sur 3"));
        QVERIFY(!evOk->isEnabled() && !ev.findChild<QPushButton*>(QStringLiteral("hdrEvPrevious"))->isEnabled());
        // La plus claire (source 1) : 1/60 s, f/4, ISO 100 ; la suivante (source 2) : IL -1 ; la dernière (source 0) : IL -3
        ev.step(1);
        ev.findChild<QRadioButton*>(QStringLiteral("hdrEvByEv"))->setChecked(true);
        ev.findChild<QDoubleSpinBox*>(QStringLiteral("hdrEvValue"))->setValue(-1);
        ev.step(1);
        QVERIFY(!ev.findChild<QPushButton*>(QStringLiteral("hdrEvNext"))->isEnabled());
        ev.findChild<QDoubleSpinBox*>(QStringLiteral("hdrEvValue"))->setValue(-3);
        QVERIFY(evOk->isEnabled());
        evOk->click();
        const auto evs = ev.evs();
        QCOMPARE(evs.size(), size_t(3));
        QVERIFY(std::abs(evs[1] - *mergehdr::evOf(1.0 / 60, 4, 100)) < 1e-9);
        QCOMPARE(evs[2], -1.0);
        QCOMPARE(evs[0], -3.0);
        QVERIFY(mergehdr::seconds(QStringLiteral("1/250")) && std::abs(*mergehdr::seconds(QStringLiteral("0,5")) - 0.5) < 1e-12);
        QVERIFY(!mergehdr::seconds(QStringLiteral("0")));

        // Réglages : 32 bits grise la méthode ; Égaliser l'histogramme n'a pas de réglage
        MergeHdrSettingsDialog set(&w, mergehdr::Settings{});
        auto* mode = set.findChild<QComboBox*>(QStringLiteral("hdrMode"));
        QCOMPARE(mode->currentData().toInt(), 16);
        QVERIFY(set.findChild<QDoubleSpinBox*>(QStringLiteral("hdrRadius"))->isEnabled());
        QCOMPARE(set.findChild<QDoubleSpinBox*>(QStringLiteral("hdrRadius"))->value(), 6.0);
        mode->setCurrentIndex(0);
        QVERIFY(!set.findChild<QComboBox*>(QStringLiteral("hdrMethod"))->isEnabled());
        mode->setCurrentIndex(1);
        set.findChild<QComboBox*>(QStringLiteral("hdrMethod"))->setCurrentIndex(1);
        QVERIFY(!set.findChild<QDoubleSpinBox*>(QStringLiteral("hdrGamma"))->isEnabled());
        set.findChild<QComboBox*>(QStringLiteral("hdrMethod"))->setCurrentIndex(2);
        QVERIFY(set.findChild<QDoubleSpinBox*>(QStringLiteral("hdrGamma"))->isEnabled());
        QVERIFY(!set.findChild<QDoubleSpinBox*>(QStringLiteral("hdrRadius"))->isEnabled());
        QVERIFY(set.settings().tone.method == img::HdrToning::Method::ExposureGamma);
    }

    // Fichier › Importation › Images vidéo dans des calques… (PhotoCraft) : les images d'un dossier, dans l'ordre des noms,
    // en calques « Image n » au-dessus du calque actif, en un état d'historique
    void videoFramesToLayers()
    {
        MainWindow w;
        Session* s = w.newDocument(8, 8, true)->session();
        QTemporaryDir dir;
        const auto png = [&](const QString& name, QColor c) {
            QImage im(8, 8, QImage::Format_RGB32);
            im.fill(c);
            QVERIFY(im.save(dir.filePath(name)));
        };
        png(QStringLiteral("a.png"), QColor(255, 0, 0));
        png(QStringLiteral("c.png"), QColor(0, 0, 255));
        {
            // b.gif : une image fixe verte
            const auto gif = img::encodeGif(8, 8, std::vector<uint8_t>(64, 0), {img::Rgba8{0, 255, 0, 255}}, -1);
            QFile f(dir.filePath(QStringLiteral("b.gif")));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(reinterpret_cast<const char*>(gif.data()), qsizetype(gif.size()));
        }
        {
            QFile f(dir.filePath(QStringLiteral("notes.txt")));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("pas une image");
        }
        {
            // d.hdr : du blanc en lumière linéaire (PhotoCraft #30032)
            img::FlatImage light;
            light.width = light.height = 8;
            light.format = {img::ColorMode::Rgb, img::SampleType::F32};
            const std::vector<float> ones(8 * 8 * 4, 1.f);
            light.px.resize(ones.size() * sizeof(float));
            std::memcpy(light.px.data(), ones.data(), light.px.size());
            const auto bytes = img::encodeHdr(light);
            QFile f(dir.filePath(QStringLiteral("d.hdr")));
            QVERIFY(!bytes.empty() && f.open(QIODevice::WriteOnly));
            f.write(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()));
        }
        QVERIFY(w.command(QStringLiteral("file.import.videoFramesToLayers"))->isEnabled());
        const int before = s->doc().layerCount();
        QVERIFY(w.videoFramesToLayers(dir.path()));
        QCOMPARE(s->doc().layerCount(), before + 4);
        QCOMPARE(s->doc().layer(before + 3).pixelAt(2, 2), (img::Rgba8{255, 255, 255, 255}));
        QCOMPARE(QString::fromStdString(s->doc().layer(before).name), QStringLiteral("Image 1"));
        QCOMPARE(QString::fromStdString(s->doc().layer(before + 2).name), QStringLiteral("Image 3"));
        QCOMPARE(s->doc().layer(before).pixelAt(2, 2), (img::Rgba8{255, 0, 0, 255}));
        QCOMPARE(s->doc().layer(before + 1).pixelAt(2, 2), (img::Rgba8{0, 255, 0, 255}));
        QCOMPARE(s->doc().layer(before + 2).pixelAt(2, 2), (img::Rgba8{0, 0, 255, 255}));
        QCOMPARE(s->doc().active(), before + 3);
        s->undo();
        QCOMPARE(s->doc().layerCount(), before);
        // Un dossier sans image : refusé
        QTemporaryDir empty;
        QTimer::singleShot(0, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        QVERIFY(!w.videoFramesToLayers(empty.path()));
    }


    // Lecture d'un métrage : fichier seul ou dossier, GIF, TIFF de plusieurs pages, Targa, limites et chemins gardés
    void footageFiles()
    {
        QTemporaryDir dir;
        const auto read = [](const QString& path, img::Document& doc, QString* why) {
            QString error;
            const bool ok = imageio::read(path, {}, doc, error);
            if (why) *why = error;
            return ok;
        };
        const auto colour = [](const img::VideoFrame& f) { return f->pixels.pixel(1, 1); };
        const QString gif = dir.filePath(QStringLiteral("anim.gif")), tiff = dir.filePath(QStringLiteral("pages.dat"));
        QVERIFY(writeFile(gif, footageGif()));
        QVERIFY(writeFile(tiff, footageTiff()));
        img::Footage f;
        QString error;
        QVERIFY2(footage::load(gif, nullptr, read, f, error), qPrintable(error));
        QCOMPARE(f.frames.size(), size_t(3));
        QCOMPARE(colour(f.frames[0]), (img::Rgba8{255, 0, 0, 255}));
        QCOMPARE(colour(f.frames[2]), (img::Rgba8{0, 0, 255, 255}));
        QVERIFY(f.fps && std::abs(*f.fps - 25.f) < 0.01f && f.warnings.empty());
        // Tronqué : les images lisibles, et un avertissement
        const QString cut = dir.filePath(QStringLiteral("coupe.gif"));
        QVERIFY(writeFile(cut, footageGif().left(130)));
        QVERIFY2(footage::load(cut, nullptr, read, f, error), qPrintable(error));
        QCOMPARE(f.frames.size(), size_t(2));
        QCOMPARE(f.warnings.size(), size_t(1));
        // Les pages d'un TIFF, reconnu à son contenu ; une suite de pages qui tourne en rond est refusée
        QVERIFY2(footage::load(tiff, nullptr, read, f, error), qPrintable(error));
        QCOMPARE(f.frames.size(), size_t(3));
        QCOMPARE(colour(f.frames[1]), (img::Rgba8{0, 255, 0, 255}));
        QVERIFY(!f.fps);
        QByteArray loop = footageTiff();
        QCOMPARE(loop.sliced(8 + 2 + 120, 4), QByteArray::fromHex("c8000000")); // le deuxième répertoire est en 200
        const QByteArray last = QByteArray::fromHex("08000000");
        loop.replace(200 + 2 + 120, 4, last); // la deuxième page renvoie à la première
        QVERIFY(writeFile(tiff, loop));
        QVERIFY(!footage::load(tiff, nullptr, read, f, error));
        QCOMPARE(f.frames.size(), size_t(3)); // un échec ne change rien
        // Dossier : dans l'ordre des noms, sans cadence ; l'alpha d'un Targa est de la transparence
        QTemporaryDir mixed;
        QVERIFY(writeFile(mixed.filePath(QStringLiteral("b.gif")), footageGif()));
        img::RasterImage tga;
        tga.width = tga.height = 2;
        tga.layout = img::RasterImage::Layout::Rgba;
        for (int i = 0; i < 4; ++i)
            for (const uint8_t v : {uint8_t(200), uint8_t(100), uint8_t(0), uint8_t(i == 0 ? 0 : 128)}) tga.data.push_back(v);
        std::string why;
        const auto bytes = img::encodeTga(tga, why);
        QVERIFY(writeFile(mixed.filePath(QStringLiteral("a.tga")), QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()))));
        QVERIFY(writeFile(mixed.filePath(QStringLiteral("lisez.txt")), "texte"));
        QVERIFY2(footage::load(mixed.path(), nullptr, read, f, error), qPrintable(error));
        QCOMPARE(f.frames.size(), size_t(4));
        QVERIFY(!f.fps);
        QCOMPARE(int(f.frames[0]->pixels.pixel(0, 0).a), 0);
        QCOMPARE(int(f.frames[0]->pixels.pixel(1, 1).a), 128);
        // Au format du document
        img::DocumentColor deep;
        deep.format = {img::ColorMode::Rgb, img::SampleType::U16};
        QVERIFY(footage::load(gif, std::make_shared<const img::DocumentColor>(deep), read, f, error));
        QVERIFY(f.frames[0]->pixels.tiles().begin()->second->native);
        // Limite de mémoire, dossier sans image, fichier absent
        QVERIFY(!footage::load(gif, nullptr, read, f, error, quint64{img::kTile} * img::kTile * 4 * 2));
        QVERIFY(error.contains(QStringLiteral("Mio")));
        QTemporaryDir empty;
        QVERIFY(!footage::load(empty.path(), nullptr, read, f, error) && error.contains(QStringLiteral("Aucune image")));
        QVERIFY(!footage::load(dir.filePath(QStringLiteral("rien.png")), nullptr, read, f, error));
        QCOMPARE(footage::resolve(QStringLiteral("suite/a.gif"), QStringLiteral("/docs/projet.imagine")), QStringLiteral("/docs/suite/a.gif"));
        QCOMPARE(footage::resolve(QStringLiteral("/x/a.gif"), {}), QStringLiteral("/x/a.gif"));
        QVERIFY(footage::resolve(QStringLiteral("a.gif"), {}).isEmpty());
        QVERIFY(footage::resolve(QStringLiteral("//serveur/a.gif"), {}).isEmpty() && footage::resolve(QStringLiteral("\\\\serveur\\a.gif"), {}).isEmpty());
    }

    // Calque › Calques vidéo : chaque commande, un état d'historique, annulée et rétablie
    void videoLayerCommands()
    {
        MainWindow w;
        const auto cmd = [&](const char* id) { return w.command(QStringLiteral("layer.videoLayers.") + QLatin1String(id)); };
        QVERIFY(!cmd("newBlankVideoLayer")->isEnabled());
        Session* s = w.newDocument(8, 8, true)->session();
        QVERIFY(cmd("newBlankVideoLayer")->isEnabled() && cmd("newVideoLayerFromFile")->isEnabled());
        for (const char* id : {"insertBlankFrame", "duplicateFrame", "deleteFrame", "replaceFootage", "interpretFootage", "showAlteredVideo", "restoreFrame",
                               "restoreAllFrames", "reloadFrame", "rasterize"})
            QVERIFY2(!cmd(id)->isEnabled(), id);
        QVERIFY(!w.command(QStringLiteral("layer.rasterize.video"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("file.export.renderVideo"))->isEnabled()); // l'arrière-plan seul
        const int start = s->history().index();
        cmd("newBlankVideoLayer")->trigger();
        const auto video = [&]() -> const img::VideoData& { return *s->doc().activeLayer()->video; };
        QVERIFY(img::isVideo(*s->doc().activeLayer()) && s->doc().timeline);
        QCOMPARE(QString::fromStdString(s->doc().activeLayer()->name), QStringLiteral("Calque vidéo 1"));
        QCOMPARE(s->history().index(), start + 1);
        for (const char* id : {"insertBlankFrame", "rasterize", "replaceFootage"}) QVERIFY2(cmd(id)->isEnabled(), id);
        QVERIFY(w.command(QStringLiteral("file.export.renderVideo"))->isEnabled());
        // Remplacer le métrage : un seul calque choisi (PhotoCraft #31792)
        const int only = s->doc().active();
        s->setLayerSelection({0, only}, only);
        QTRY_VERIFY(!cmd("replaceFootage")->isEnabled() && !cmd("insertBlankFrame")->isEnabled()); // PhotoCraft #30678
        s->setLayerSelection({only}, only);
        QTRY_VERIFY(cmd("replaceFootage")->isEnabled());
        const auto paint = [&](img::Rgba8 c) {
            s->doc().activeLayer()->pixels.fillRect({0, 0, 8, 8}, c);
            s->commit(QStringLiteral("Remplir"));
        };
        const auto shown = [&] { return s->doc().activeLayer()->pixelAt(3, 3); };
        const img::Rgba8 red{255, 0, 0, 255}, none{};
        paint(red);
        // La tête de lecture va sur l'image ajoutée (PhotoCraft #30673)
        cmd("insertBlankFrame")->trigger();
        QCOMPARE(video().count(), 2);
        QCOMPARE(s->doc().timeline->duration, 2);
        QCOMPARE(s->doc().timeline->current, 1);
        QCOMPARE(shown(), none);
        s->undo();
        QCOMPARE(s->doc().timeline->current, 0);
        QCOMPARE(shown(), red);
        s->redo();
        QCOMPARE(s->doc().timeline->current, 1);
        QVERIFY(s->changeTimeline([](img::Document& d) { return img::setTimelineFrame(d, 0); }));
        QCOMPARE(shown(), red);
        cmd("duplicateFrame")->trigger();
        QCOMPARE(video().count(), 3);
        QCOMPARE(s->doc().timeline->current, 1);
        QVERIFY(s->changeTimeline([](img::Document& d) { return img::setTimelineFrame(d, 1); }));
        QCOMPARE(shown(), red);
        QVERIFY(s->changeTimeline([](img::Document& d) { return img::setTimelineFrame(d, 2); }));
        QCOMPARE(shown(), none);
        cmd("deleteFrame")->trigger();
        QCOMPARE(video().count(), 2);
        s->undo();
        QCOMPARE(video().count(), 3);
        QCOMPARE(s->doc().timeline->current, 2); // la tête de lecture revient avec l'état
        s->redo();
        QCOMPARE(video().count(), 2);
        s->changeTimeline([](img::Document& d) { return img::setTimelineFrame(d, 0); });
        cmd("restoreFrame")->trigger(); // sans métrage, l'image redevient vide
        QCOMPARE(shown(), none);
        s->changeTimeline([](img::Document& d) { return img::setTimelineFrame(d, 1); });
        QCOMPARE(shown(), red);
        cmd("restoreAllFrames")->trigger();
        QCOMPARE(shown(), none);
        s->undo();
        QCOMPARE(shown(), red);
        QCOMPARE(cmd("showAlteredVideo")->text(), QStringLiteral("Masquer la vidéo modifiée")); // PhotoCraft #30676
        cmd("showAlteredVideo")->trigger();
        QVERIFY(!video().showAltered);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Masquer la vidéo modifiée"));
        QTRY_COMPARE(cmd("showAlteredVideo")->text(), QStringLiteral("Afficher la vidéo modifiée"));
        s->undo();
        QVERIFY(video().showAltered);
        // Recharger un calque vide : refusé, sans état d'historique
        const int before = s->history().index();
        QVERIFY(!cmd("reloadFrame")->isEnabled());
        cmd("reloadFrame")->trigger();
        QCOMPARE(s->history().index(), before);
        w.command(QStringLiteral("layer.rasterize.video"))->trigger();
        QVERIFY(!s->doc().activeLayer()->video);
        QCOMPARE(shown(), red);
        QVERIFY(!cmd("rasterize")->isEnabled());
        s->undo();
        QVERIFY(img::isVideo(*s->doc().activeLayer()));
        cmd("rasterize")->trigger();
        QVERIFY(!s->doc().activeLayer()->video);
    }

    // Outil Déplacement, Options de transf. : un seul calque vidéo a le canevas pour cadre, et ses pixels suivent (PhotoCraft #27189)
    void videoTransformControls()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(80, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.command(QStringLiteral("layer.videoLayers.newBlankVideoLayer"))->trigger();
        w.setTool(Tool::Move);
        w.tools().move.transformControls = true;
        w.tools().move.autoSelect = false;
        QVERIFY(!canvas->moveControlsRect()); // une image vide n'a pas de cadre
        s->doc().activeLayer()->pixels.fillRect({44, 30, 20, 16}, {0, 120, 200, 255});
        s->commit(QStringLiteral("Remplir"));
        const auto framed = [&](const QRectF& r) {
            const auto shown = canvas->moveControlsRect();
            return shown && QLineF(shown->topLeft(), canvas->fromDoc(r.topLeft())).length() < 0.01 && QLineF(shown->bottomRight(), canvas->fromDoc(r.bottomRight())).length() < 0.01;
        };
        QVERIFY(framed(QRectF(0, 0, 80, 60)));
        // Une sélection, ou un métrage : le cadre d'avant
        s->combineSelection(img::Mask::rect(80, 60, {46, 32, 5, 4}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        QVERIFY(framed(QRectF(46, 32, 5, 4)));
        s->deselect();
        const auto blank = s->doc().activeLayer()->video;
        auto footage = std::make_shared<img::VideoData>(*blank);
        footage->path = "film.gif";
        s->doc().activeLayer()->video = footage;
        QVERIFY(framed(QRectF(44, 30, 20, 16)));
        s->doc().activeLayer()->video = blank;
        // La poignée du coin, glissée au milieu : la boîte et les pixels sont à la moitié, sans conversion en objet dynamique
        const auto move = [&](QPointF doc) {
            const QPointF p = canvas->fromDoc(doc);
            QMouseEvent e(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(canvas, &e);
        };
        const int steps = s->history().index();
        QTest::mousePress(canvas, Qt::LeftButton, {}, canvas->fromDoc({80, 60}).toPoint());
        move({60, 45});
        QVERIFY(canvas->isTransforming());
        move({40, 30});
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->fromDoc({40, 30}).toPoint());
        QCOMPARE(w.tools().transform.box, QRectF(0, 0, 80, 60));
        QVERIFY(canvas->applyTransform());
        QCOMPARE(s->history().index(), steps + 1);
        QVERIFY(img::isVideo(*s->doc().activeLayer()));
        const img::Rect half = img::contentBounds(*s->doc().activeLayer());
        QVERIFY(std::abs(half.x - 22) <= 1 && std::abs(half.y - 15) <= 1 && std::abs(half.w - 10) <= 1 && std::abs(half.h - 8) <= 1);
        s->undo();
        // Des pixels hors du canevas : la grille de Déformation les prend, sans les resserrer ; la boîte revient au canevas
        s->doc().activeLayer()->x += 30;
        s->commit(QStringLiteral("Déplacer"));
        QVERIFY(framed(QRectF(0, 0, 80, 60)));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({0, 0}).toPoint());
        QVERIFY(canvas->isTransforming());
        QVERIFY(canvas->beginTransform(CanvasWidget::TransformMode::Warp));
        QCOMPARE(w.tools().transform.warp->bounds, (std::array<double, 4>{0, 0, 94, 60}));
        QVERIFY(canvas->beginTransform());
        QVERIFY(!w.tools().transform.warp && !w.tools().transform.held && w.tools().transform.box == QRectF(0, 0, 80, 60));
        canvas->cancelTransform();
    }

    // Nouveau calque vidéo d'après un fichier…, Remplacer le métrage…, Recharger l'image, Interpréter le métrage…
    void videoLayerFromFile()
    {
        QTemporaryDir dir;
        const QString gif = dir.filePath(QStringLiteral("anim.gif")), still = dir.filePath(QStringLiteral("fixe.png"));
        QVERIFY(writeFile(gif, footageGif()));
        QImage grey(4, 4, QImage::Format_RGB32);
        grey.fill(QColor(90, 90, 90));
        QVERIFY(grey.save(still));
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        Session* s = w.newDocument(4, 4, true)->session();
        QAction* panel = w.command(QStringLiteral("window.panel.timeline"));
        QVERIFY(panel && !panel->isChecked()); // fermé par défaut
        {
            QString said; // un dossier n'est pas lu comme une suite (PhotoCraft bb6f324cc8)
            expectBox(w, &said);
            QVERIFY(!w.newVideoLayerFromFile(dir.path()));
            QVERIFY(said.contains(QStringLiteral("n'a pas pu être lu comme métrage")));
            QCOMPARE(s->doc().layerCount(), 1);
        }
        QVERIFY(w.newVideoLayerFromFile(gif));
        QCOMPARE(w.currentSession()->history().label(w.currentSession()->history().index()), QStringLiteral("Ajouter un calque vidéo")); // PhotoCraft #31250
        QVERIFY(!panel->isChecked()); // le panneau Montage garde sa visibilité (PhotoCraft 7d8ea2ad34)
        const auto layer = [&]() -> const img::Layer& { return *s->doc().activeLayer(); };
        QCOMPARE(QString::fromStdString(layer().name), QStringLiteral("anim 1"));
        QCOMPARE(layer().video->count(), 3);
        QCOMPARE(QString::fromStdString(layer().video->path), gif);
        QCOMPARE(s->doc().timeline->duration, 3);
        QVERIFY(std::abs(s->doc().timeline->fps - 25.f) < 0.01f);
        s->changeTimeline([](img::Document& d) { return img::setTimelineFrame(d, 1); });
        QCOMPARE(layer().pixelAt(1, 1), (img::Rgba8{0, 255, 0, 255}));
        // Recharger l'image : le fichier a changé, seule l'image de la tête de lecture le suit
        QByteArray changed = footageGif();
        const qsizetype table = changed.indexOf(QByteArray::fromHex("8100ff00"));
        QVERIFY(table > 0);
        changed.replace(table, 4, QByteArray::fromHex("81ffff00"));
        QVERIFY(writeFile(gif, changed));
        QVERIFY(w.reloadVideoFrame());
        QCOMPARE(layer().pixelAt(1, 1), (img::Rgba8{255, 255, 0, 255}));
        s->undo();
        QCOMPARE(layer().pixelAt(1, 1), (img::Rgba8{0, 255, 0, 255}));
        // Interpréter le métrage : la cadence du calque
        QTimer::singleShot(0, this, [] {
            auto* dialog = QApplication::activeModalWidget();
            QVERIFY(dialog && dialog->objectName() == QLatin1String("interpretFootage"));
            auto* fps = dialog->findChild<QDoubleSpinBox*>(QStringLiteral("footageFps"));
            QCOMPARE(fps->value(), 25.0);
            QCOMPARE(fps->minimum(), 0.01);
            QCOMPARE(fps->maximum(), 1000.0);
            fps->setValue(12.5);
            qobject_cast<QDialog*>(dialog)->accept();
        });
        w.command(QStringLiteral("layer.videoLayers.interpretFootage"))->trigger();
        QCOMPARE(layer().video->fps, 12.5f);
        QVERIFY(w.replaceFootage(still));
        QCOMPARE(layer().video->count(), 1);
        QCOMPARE(s->doc().timeline->duration, 3); // la durée ne diminue pas
        QCOMPARE(layer().pixelAt(1, 1), (img::Rgba8{90, 90, 90, 255}));
        // Un métrage illisible ne change rien
        const int before = s->history().index();
        QString said;
        answerBox(&said);
        QVERIFY(!w.replaceFootage(dir.filePath(QStringLiteral("absent.gif"))));
        QVERIFY(said.contains(QStringLiteral("absent.gif")));
        QCOMPARE(s->history().index(), before);
        // La Lecture du fichier d'Imagine garde le calque et le montage
        QString why;
        const QString kept = dir.filePath(QStringLiteral("doc.imagine"));
        QVERIFY2(s->writeNative(kept, why), qPrintable(why));
        MainWindow again;
        QVERIFY(again.openFile(kept));
        QVERIFY(img::isVideo(*again.currentSession()->doc().activeLayer()));
        QCOMPARE(again.currentSession()->doc().timeline, s->doc().timeline);
    }

    // Fichier › Exportation › Rendu vidéo… : une suite PNG numérotée depuis 0, sur du noir ; le document ne change pas
    void renderVideoFrames()
    {
        MainWindow w;
        Session* s = w.newDocument(8, 4, false)->session();
        w.command(QStringLiteral("layer.videoLayers.newBlankVideoLayer"))->trigger();
        w.command(QStringLiteral("layer.videoLayers.insertBlankFrame"))->trigger();
        QVERIFY(s->changeTimeline([](img::Document& d) { return img::setTimelineFrame(d, 0); }));
        s->doc().activeLayer()->pixels.fillRect({0, 0, 4, 4}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Remplir"));
        for (int i = 0; i < s->doc().layerCount(); ++i)
            if (s->doc().layer(i).background) s->setLayerVisible(i, false);
        const int step = s->history().index();
        QTemporaryDir dir;
        const QString out = dir.filePath(QStringLiteral("rendu"));
        QCOMPARE(w.renderVideo(out), 2);
        const QStringList files = QDir(out).entryList(QDir::Files, QDir::Name);
        QCOMPARE(files.size(), 2);
        QVERIFY(files[0].endsWith(QStringLiteral("_0000.png")) && files[1].endsWith(QStringLiteral("_0001.png")));
        const QImage first(QDir(out).filePath(files[0])), second(QDir(out).filePath(files[1]));
        QCOMPARE(first.size(), QSize(8, 4));
        QVERIFY(!first.hasAlphaChannel());
        QCOMPARE(first.pixelColor(1, 1), QColor(255, 0, 0));
        QCOMPARE(first.pixelColor(6, 1), QColor(0, 0, 0));
        QCOMPARE(second.pixelColor(1, 1), QColor(0, 0, 0));
        QCOMPARE(s->history().index(), step);
        QCOMPARE(s->doc().timeline->current, 0);
        // Sans montage : une seule image
        QVERIFY(s->changeTimeline(&img::deleteTimeline));
        QCOMPARE(w.renderVideo(dir.filePath(QStringLiteral("une"))), 1);
    }

    // Fenêtre › Montage : créer, lire en boucle, arrêter, reculer, avancer, déplacer, supprimer, sans état d'historique
    // Pas de montage dans les modes sans calques : le bouton est grisé, et le texte dit pourquoi (PhotoCraft #32230)
    void timelineModesWithoutLayers()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(40, 30, true)->session();
        auto* panel = w.findChild<TimelinePanel*>();
        QVERIFY(panel);
        auto* create = panel->findChild<QPushButton*>(QStringLiteral("timelineCreate"));
        const auto says = [&](const QString& text) {
            return std::ranges::any_of(panel->findChildren<QLabel*>(), [&](QLabel* l) { return l->text().contains(text); });
        };
        const auto rgb = s->doc().color.format.mode;
        for (const auto& [mode, why] : {std::pair{img::ColorMode::Indexed, "Couleurs indexées"}, std::pair{img::ColorMode::Bitmap, "Bitmap"}}) {
            s->doc().color.format.mode = mode;
            emit s->historyChanged();
            QVERIFY(!create->isEnabled() && says(QString::fromUtf8(why)));
            QVERIFY(!s->changeTimeline([](img::Document& d) { return img::createTimeline(d); }) && !s->doc().timeline);
        }
        s->doc().color.format.mode = rgb;
        emit s->historyChanged();
        QVERIFY(create->isEnabled() && says(QStringLiteral("30 i/s")));
    }

    void timelinePanel()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QAction* shown = w.command(QStringLiteral("window.panel.timeline"));
        QVERIFY(shown->isEnabled() && !shown->isChecked());
        shown->trigger();
        auto* panel = w.findChild<TimelinePanel*>();
        QTRY_VERIFY(panel && panel->isVisible());
        QVERIFY(panel->findChild<QLabel*>(QStringLiteral("timelineNotice"))->isVisible());
        Session* s = w.newDocument(100, 80, true)->session();
        QVERIFY(panel->height() < w.currentCanvas()->height()); // sous les documents, moins haut qu'eux
        QVERIFY(panel->mapToGlobal(QPoint()).y() > w.currentCanvas()->mapToGlobal(QPoint()).y());
        const auto button = [&](const char* name) { return panel->findChild<QToolButton*>(QLatin1String(name)); };
        const auto text = [&](const char* name) { return panel->findChild<QLabel*>(QLatin1String(name))->text(); };
        const int step = s->history().index();
        auto* create = panel->findChild<QPushButton*>(QStringLiteral("timelineCreate"));
        QVERIFY(create->isVisible() && !button("timelinePlay")->isVisible());
        create->click();
        QVERIFY(s->doc().timeline && s->isModified());
        const auto frame = [&] { return s->doc().timeline->current; };
        QCOMPARE(s->doc().timeline->duration, 150); // cinq secondes (PhotoCraft #32228)
        s->changeTimeline([](img::Document& d) { return d.timeline->duration = 30, true; }); // une seule, pour la suite
        QVERIFY(button("timelinePlay")->isVisible());
        QCOMPARE(text("timelineFrame"), QStringLiteral("Image 1 / 30"));
        QCOMPARE(button("timelineFps")->text(), QStringLiteral("30 i/s"));
        // Un clic change la cadence, d'un pas annulable : la seconde reste une seconde
        const auto rate = [&](double fps, bool accept) {
            bool shownOnce = false;
            QTimer::singleShot(0, this, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dialog && dialog->objectName() == QLatin1String("timelineRate"));
                shownOnce = true;
                dialog->findChild<QDoubleSpinBox*>(QStringLiteral("footageFps"))->setValue(fps);
                accept ? dialog->accept() : dialog->reject();
            });
            button("timelineFps")->click();
            return shownOnce;
        };
        const int beforeRate = s->history().index();
        QVERIFY(rate(24, false) && s->doc().timeline->fps == 30 && s->history().index() == beforeRate);
        QVERIFY(rate(12.5, true));
        QVERIFY(s->doc().timeline->fps == 12.5f && s->doc().timeline->duration == 13 && s->history().index() == beforeRate + 1);
        QCOMPARE(button("timelineFps")->text(), QStringLiteral("12.50 i/s"));
        s->undo();
        QVERIFY(s->doc().timeline->fps == 30 && s->doc().timeline->duration == 30);
        QCOMPARE(button("timelineFps")->text(), QStringLiteral("30 i/s"));
        // Pistes : l'arrière-plan n'en a pas ; la piste audio est toujours là
        QCOMPARE(panel->tracks()->count(), 1);
        QCOMPARE(panel->tracks()->describe(0), QStringLiteral("Piste audio : aucun plan"));
        s->addLayer();
        s->renameLayer(s->doc().active(), QStringLiteral("Haut"));
        QCOMPARE(panel->tracks()->count(), 2);
        QCOMPARE(panel->tracks()->describe(0), QStringLiteral("Haut : plan de l'image 1 à l'image 30"));
        QCOMPARE(panel->tracks()->clipRect(0).left(), TimelineTracks::kNameWidth);
        QVERIFY(panel->tracks()->clipRect(1).isEmpty());
        const int added = s->history().index();
        QCOMPARE(added, step + 2); // seuls l'ajout et le nom du calque font des états
        // Pas à pas, aux bords aussi
        button("timelineBack")->click();
        QCOMPARE(frame(), 0);
        button("timelineForward")->click();
        QCOMPARE(frame(), 1);
        QCOMPARE(text("timelineFrame"), QStringLiteral("Image 2 / 30"));
        // Lecture, d'après l'horloge : saute des images en retard et reprend au début
        qint64 now = 0;
        panel->clock = [&now] { return now; };
        button("timelinePlay")->click();
        QVERIFY(panel->playing());
        now = 500'000'000;
        panel->advance();
        QCOMPARE(frame(), 16);
        now = 1'000'000'000; // 31 images après le départ de la deuxième
        panel->advance();
        QCOMPARE(frame(), 1);
        // Sous une boîte ouverte, la tête attend sur son image et repart de là, sans rattraper le temps passé
        {
            QDialog box;
            box.setModal(true);
            box.show();
            QCOMPARE(QApplication::activeModalWidget(), &box);
            now = 1'400'000'000;
            panel->advance();
            QVERIFY(panel->playing());
            QCOMPARE(frame(), 1);
        }
        now = 1'450'000'000;
        panel->advance();
        QCOMPARE(frame(), 2);
        // Arrêter une fois arrête, deux fois revient au début
        now = 1'600'000'000;
        panel->advance();
        const int at = frame();
        QVERIFY(at > 1);
        button("timelineStop")->click();
        QVERIFY(!panel->playing());
        QCOMPARE(frame(), at);
        button("timelineStop")->click();
        QCOMPARE(frame(), 0);
        // Aller à la première image, d'un seul appui (PhotoCraft #32234)
        button("timelineForward")->click();
        button("timelinePlay")->click();
        button("timelineFirst")->click();
        QVERIFY(!panel->playing() && frame() == 0);
        // Un pas, un déplacement de la tête ou la fermeture du panneau arrêtent la lecture
        button("timelinePlay")->click();
        button("timelineForward")->click();
        QVERIFY(!panel->playing() && frame() == 1);
        button("timelinePlay")->click();
        panel->findChild<QSlider*>(QStringLiteral("timelinePlayhead"))->setValue(12);
        QVERIFY(!panel->playing() && frame() == 12);
        QCOMPARE(text("timelineTime"), QLocale().toString(0.4, 'f', 2) + QStringLiteral(" s"));
        // Clavier, le panneau ayant la saisie
        panel->setFocus();
        QTest::keyClick(panel, Qt::Key_Left);
        QCOMPARE(frame(), 11);
        QTest::keyClick(panel, Qt::Key_Right);
        QTest::keyClick(panel, Qt::Key_Right);
        QCOMPARE(frame(), 13);
        QTest::keyClick(panel, Qt::Key_Space);
        QVERIFY(panel->playing());
        shown->trigger();
        QVERIFY(!panel->isVisible() && !panel->playing());
        shown->trigger();
        QCOMPARE(s->history().index(), added);
        // Avec un calque vidéo : sa piste a la longueur de son métrage, la toile suit la tête
        s->changeTimeline([](img::Document& d) { return img::setTimelineFrame(d, 0); });
        w.command(QStringLiteral("layer.videoLayers.newBlankVideoLayer"))->trigger();
        s->doc().activeLayer()->pixels.fillRect({10, 10, 50, 40}, {220, 90, 30, 255});
        s->commit(QStringLiteral("Remplir"));
        button("timelineForward")->click();
        QVERIFY(s->doc().activeLayer()->bounds().empty());
        button("timelineBack")->click();
        QCOMPARE(s->doc().activeLayer()->pixelAt(20, 20), (img::Rgba8{220, 90, 30, 255}));
        // La session d'un autre document, puis plus de montage
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
            s->changeTimeline([](img::Document& d) { return img::setTimelineFrame(d, 9); });
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/montage.png"));
            panel->grab().save(shots + QStringLiteral("/montage-panneau.png"));
        }
        w.newDocument(20, 20, true);
        QVERIFY(create->isVisible());
        w.findChild<QTabWidget*>(QStringLiteral("documentTabs"))->setCurrentIndex(0);
        QVERIFY(button("timelinePlay")->isVisible());
        button("timelinePlay")->click();
        button("timelineDelete")->click();
        QVERIFY(!s->doc().timeline && !panel->playing() && create->isVisible());
    }

    // L'espace de travail Animation montre le Montage avec Propriétés et Calques (PhotoCraft)
    void motionWorkspace()
    {
        QSettings().remove(QStringLiteral("workspace"));
        MainWindow w;
        w.show();
        QAction* timeline = w.command(QStringLiteral("window.panel.timeline"));
        w.selectWorkspace(QStringLiteral("motion"));
        QVERIFY(timeline->isChecked() && w.command(QStringLiteral("window.panel.layers"))->isChecked());
        QVERIFY(!w.command(QStringLiteral("window.panel.color"))->isChecked());
        // Réduire puis développer la colonne avec Montage sous les documents, deux fois : rien ne se perd
        const auto dockOf = [&](const char* id) { return w.findChild<ads::CDockManager*>()->findDockWidget(QLatin1String(id)); };
        for (int i = 0; i < 2; ++i) {
            QWidget* column = dockOf("layers")->dockAreaWidget();
            while (qobject_cast<QSplitter*>(column->parentWidget())->orientation() == Qt::Vertical) column = column->parentWidget();
            w.collapseColumn(column);
            PanelIcons* icons = w.panelIcons(); // l'espace n'a pas de colonne d'icônes : la première est libre
            QTRY_VERIFY(icons->isVisible());
            QVERIFY(dockOf("layers")->isClosed() && !dockOf("timeline")->isClosed());
            QVERIFY(icons->mapTo(&w, QPoint()).x() > dockOf("timeline")->mapTo(&w, QPoint()).x() + dockOf("timeline")->width() / 2);
            QTest::mouseClick(icons->expandButton(), Qt::LeftButton);
            QTRY_VERIFY(!icons->isVisible());
            QVERIFY(!dockOf("layers")->isClosed() && dockOf("timeline")->isVisible());
        }
        w.selectWorkspace(QStringLiteral("essentials"));
        QVERIFY(!timeline->isChecked());
        QSettings().remove(QStringLiteral("workspace"));
    }

    // Un calque vidéo dans le reste de l'interface : sélection par la vignette, transformation, menu, Propriétés, barre
    void videoLayerElsewhere()
    {
        QSettings().remove(QStringLiteral("layers/skipBlankVideoNoPixels"));
        QSettings().remove(QStringLiteral("dialogs/videoTransformSkip"));
        QSettings().remove(QStringLiteral("taskBar"));
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        Session* s = canvas->session();
        w.command(QStringLiteral("layer.videoLayers.newBlankVideoLayer"))->trigger();
        const int index = s->doc().active();
        // Ctrl + clic sur la vignette vide : « Aucun pixel n'est sélectionné. », avec « Ne plus afficher »
        auto* layers = w.findChild<LayersPanel*>();
        auto* list = layers->findChild<QListWidget*>();
        QVERIFY(list);
        QTRY_COMPARE(list->count(), s->doc().layerCount());
        const auto thumb = [&] { // premier point de la ligne qui répond au Ctrl + clic de la vignette
            const QRect r = list->visualItemRect(list->item(0));
            return QPoint(r.left() + 45, r.center().y());
        };
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::ControlModifier, thumb());
        QPointer<QMessageBox> box;
        QTRY_VERIFY((box = w.findChild<QMessageBox*>(QStringLiteral("blankVideoNoPixels")))); // l'action suit le clic
        QVERIFY(!s->doc().hasSelection());
        box->checkBox()->setChecked(true);
        box->accept();
        QTRY_VERIFY(!box);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::ControlModifier, thumb());
        QTest::qWait(50);
        QVERIFY(!w.findChild<QMessageBox*>(QStringLiteral("blankVideoNoPixels")));
        // Un dégradé dynamique ne prend pas la place du calque vide
        QCOMPARE(img::liveGradientConvertTarget(s->doc()), -1);
        s->doc().activeLayer()->pixels.fillRect({10, 10, 20, 15}, {0, 120, 200, 255});
        s->commit(QStringLiteral("Remplir"));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::ControlModifier, thumb());
        QTRY_VERIFY(s->doc().hasSelection());
        s->deselect();
        // Pas d'Actions rapides, et le menu court de PhotoCraft
        QTRY_VERIFY(!w.propertiesPanel()->findChild<QPushButton*>(QStringLiteral("select.subject")));
        const auto has = [&](const char* id) {
            const auto items = w.layerContextItems(index, int(LayersPanel::MenuPart::Layer));
            return std::ranges::any_of(items, [&](const auto& item) { return item.id == QLatin1String(id); });
        };
        QVERIFY(has("layer.duplicate") && !has("layer.new.layer") && !has("layer.lockLayers") && !has("layer.new.artboard"));
        // Sa barre des tâches est celle d'une image ; Tout verrouiller et l'œil fermé n'y grisent que la Transformation manuelle
        const auto held = [&] {
            for (auto* b : w.taskBar()->findChildren<QToolButton*>())
                if (b->toolTip().startsWith(QStringLiteral("Transformation manuelle"))) return !b->isEnabled();
            return false;
        };
        QTRY_VERIFY(w.taskBar() && w.taskBar()->findChild<QToolButton*>(QStringLiteral("imageTaskBarRemoveBackground")));
        QVERIFY(!held());
        s->setLayerVisible(index, false);
        QTRY_VERIFY(held());
        s->setLayerVisible(index, true);
        QTRY_VERIFY(!held());
        // OpenRaster garde l'image actuelle, et le dit
        QString error;
        QStringList warnings;
        QVERIFY(!orafile::encode(s->doc(), error, &warnings).isEmpty());
        QVERIFY(warnings.join(QLatin1Char('\n')).contains(QStringLiteral("image actuelle")));
        // La Transformation manuelle demande de convertir ; Annuler ne change rien
        const int step = s->history().index();
        QString said;
        answerBox(&said, QStringLiteral("Annuler"));
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(said.contains(QStringLiteral("objet dynamique")));
        QVERIFY(!canvas->isTransforming() && s->history().index() == step);
        answerBox(&said, QStringLiteral("Convertir"), true);
        w.command(QStringLiteral("edit.transform.scale"))->trigger();
        QVERIFY(canvas->isTransforming());
        canvas->cancelTransform();
        QVERIFY(s->doc().activeLayer()->smart && !s->doc().activeLayer()->video);
        s->undo();
        QVERIFY(img::isVideo(*s->doc().activeLayer()));
        // « Ne plus afficher » : convertit sans demander
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(canvas->isTransforming());
        canvas->cancelTransform();
        QVERIFY(s->doc().activeLayer()->smart);
        QSettings().remove(QStringLiteral("layers/skipBlankVideoNoPixels"));
        QSettings().remove(QStringLiteral("dialogs/videoTransformSkip"));
    }

    // Enregistrer pour le web d'un document animé : les aperçus lisent le montage, le fichier garde l'image actuelle
    void saveForWebAnimation()
    {
        QSettings().remove(QStringLiteral("saveForWeb"));
        MainWindow w;
        Session* s = w.newDocument(16, 12, true)->session();
        {
            SaveForWebDialog still(&w, s);
            QVERIFY(!still.findChild<QToolButton*>(QStringLiteral("webFramePlay")));
        }
        QVERIFY(s->changeTimeline([](img::Document& d) { return img::createTimeline(d, 2, 5); }));
        w.command(QStringLiteral("layer.videoLayers.newBlankVideoLayer"))->trigger();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 16, 12}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Remplir"));
        s->changeTimeline([](img::Document& d) { return img::stepTimeline(d, 1); });
        s->doc().activeLayer()->pixels.fillRect({0, 0, 16, 12}, {0, 0, 255, 255});
        s->commit(QStringLiteral("Remplir"));
        s->changeTimeline([](img::Document& d) { return img::stepTimeline(d, -1); });
        SaveForWebDialog d(&w, s);
        auto* play = d.findChild<QToolButton*>(QStringLiteral("webFramePlay"));
        auto* label = d.findChild<QLabel*>(QStringLiteral("webFrame"));
        QVERIFY(play && label);
        QCOMPARE(label->text(), QStringLiteral("1 / 2"));
        QCOMPARE(d.encode(d.settings()).look.pixelColor(3, 3), QColor(255, 0, 0));
        play->click();
        QTRY_COMPARE(label->text(), QStringLiteral("2 / 2"));
        play->click();
        QCOMPARE(d.encode(d.settings()).look.pixelColor(3, 3), QColor(0, 0, 255));
        QCOMPARE(s->doc().timeline->current, 0);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.png"));
        QVERIFY(d.saveTo(path));
        QCOMPARE(QImage(path).pixelColor(3, 3), QColor(255, 0, 0));
        QSettings().remove(QStringLiteral("saveForWeb"));
    }

    // Fichier › Automatisation › Créer un droplet… (PhotoCraft) : la boîte de Photoshop, le fichier du droplet et son
    // lanceur ; le droplet exécute son action sur les fichiers déposés
    void createDroplet()
    {
        QSettings().remove(QStringLiteral("droplet"));
        MainWindow w;
        ActionsPanel* panel = w.findChild<ActionsPanel*>();
        std::vector<img::ActionSet> sets = ActionsPanel::defaultSets();
        sets[0].actions.push_back(img::Action{"Négatif", 0, false, false, 0, {img::ActionStep{"image.adjustments.invert", "Négatif"}}});
        panel->setSets(sets);
        QTemporaryDir dir;
        const QString out = dir.filePath(QStringLiteral("sortie"));
        const QString dropletPath = dir.filePath(QStringLiteral("Négatif.imaginedroplet"));
        {
            BatchDialog dlg(&w, panel->sets(), false, true);
            QCOMPARE(dlg.objectName(), QStringLiteral("dropletDialog"));
            QCOMPARE(dlg.windowTitle(), QStringLiteral("Créer un droplet"));
            auto* ok = dlg.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            QVERIFY(!ok->isEnabled()); // pas encore de fichier
            QVERIFY(!dlg.findChild<QComboBox*>(QStringLiteral("batchSource"))->isVisibleTo(&dlg));
            QVERIFY(dlg.findChild<QCheckBox*>(QStringLiteral("batchOverrideOpen"))->isEnabled());
            dlg.setDropletPath(dropletPath);
            QVERIFY(ok->isEnabled());
            const BatchSettings st = dlg.settings();
            QVERIFY(st.source == BatchSettings::Source::Files && st.dropletPath == dropletPath);
            // Destination Dossier : vide à l'ouverture, OK attend un dossier (PhotoCraft #15872)
            dlg.findChild<QComboBox*>(QStringLiteral("batchDestination"))->setCurrentIndex(2);
            QVERIFY(dlg.settings().outputDir.isEmpty() && !ok->isEnabled());
        }
        BatchSettings st;
        st.dropletPath = dropletPath;
        st.destination = BatchSettings::Destination::Folder;
        st.outputDir = out;
        QString launcher, error;
        QVERIFY(writeDroplet(st, panel->sets()[0].actions[0], QStringLiteral("/opt/imagine/imagine"), launcher, error));
        QVERIFY(error.isEmpty());
        QVERIFY(QFile::exists(dropletPath));
#if defined(Q_OS_LINUX)
        QCOMPARE(QFileInfo(launcher).fileName(), QStringLiteral("Négatif.desktop"));
        QFile shim(launcher);
        QVERIFY(shim.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(shim.readAll());
        QVERIFY(text.contains(QStringLiteral("Exec=\"/opt/imagine/imagine\" --droplet \"%1\" %F").arg(QFileInfo(dropletPath).absoluteFilePath())));
        QVERIFY(QFileInfo(launcher).isExecutable());
#endif
        // Relu : l'action et les réglages
        const std::optional<BatchSettings> back = readDroplet(dropletPath, error);
        QVERIFY(back && back->droplet && back->droplet->steps.size() == 1 && back->outputDir == out && back->destination == BatchSettings::Destination::Folder);
        QVERIFY(!readDroplet(launcher, error) && !error.isEmpty());
        // Exécuté sur un fichier déposé : l'image inversée dans le dossier de destination
        const QString image = dir.filePath(QStringLiteral("rouge.png"));
        QImage im(4, 4, QImage::Format_RGB32);
        im.fill(QColor(200, 10, 10));
        QVERIFY(im.save(image));
        QCOMPARE(w.runDroplet(dropletPath, {image}), 1);
        QImage done(QDir(out).filePath(QStringLiteral("rouge.png")));
        QVERIFY(!done.isNull());
        QCOMPARE(done.pixelColor(1, 1), QColor(55, 245, 245));
    }

    // Fichier › Exporter › Ensembles de données : une image introuvable demande s'il faut continuer (PhotoCraft #13767) ; les
    // variables d'un calque disparu ne sont pas montrées (#26707)
    void dataSetsMissingImage()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(20, 20, false)->session();
        QTemporaryDir dir;
        QImage blue(5, 5, QImage::Format_RGB32);
        blue.fill(Qt::blue);
        QVERIFY(blue.save(dir.filePath(QStringLiteral("ok.png"))));
        s->doc().layer(0).pixels.fillRect({0, 0, 10, 10}, {255, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 20, 20));
        s->commit(QStringLiteral("Rouge"));
        img::Variables vars;
        vars.defs = {{"photo", s->doc().layer(0).uid, img::VarKind::Pixels}, {"perdue", 987654321, img::VarKind::Visibility}};
        for (const char* file : {"ok.png", "absent.png", "ok.png"})
            vars.dataSets.push_back({"E" + std::to_string(vars.dataSets.size() + 1),
                                     {{"photo", img::VarKind::Pixels, true, dir.filePath(QLatin1String(file)).toStdString()}, {"perdue", img::VarKind::Visibility, false, {}}}});
        s->setVariables(vars);
        {
            VariablesDialog d(&w, s, VariablesDialog::Page::Define, {});
            QCOMPARE(d.state().defs.size(), size_t(1));
            QCOMPARE(d.state().dataSets[0].values.size(), size_t(1));
            // Description : le texte général, puis celui de la méthode survolée, avec son dessin
            auto* help = d.findChild<QLabel*>(QStringLiteral("variablesHelp"));
            auto* picture = d.findChild<QLabel*>(QStringLiteral("variablesHelpPicture"));
            QVERIFY(help->text().startsWith(QStringLiteral("Avec les variables")) && picture->isHidden());
            emit d.findChild<QComboBox*>(QStringLiteral("variablesMethod"))->highlighted(1);
            QVERIFY(help->text().startsWith(QStringLiteral("Remplir")) && !picture->isHidden());
        }
        const auto run = [&](QMessageBox::StandardButton answer, const QString& folder) {
            QTimer timer;
            int asked = 0;
            connect(&timer, &QTimer::timeout, &w, [&] {
                QWidget* modal = QApplication::activeModalWidget();
                if (auto* box = qobject_cast<QMessageBox*>(modal)) {
                    ++asked;
                    QVERIFY(box->text().contains(QStringLiteral("E2")));
                    box->button(answer)->click();
                } else if (auto* d = dynamic_cast<ExportDataSetsDialog*>(modal)) {
                    d->setFolder(folder);
                    d->setNaming(QStringLiteral("{name}"), false, false, false, false);
                    d->accept();
                }
            });
            timer.start(10);
            w.command(QStringLiteral("file.export.dataSetsAsFiles"))->trigger();
            return asked;
        };
        QTRY_VERIFY(w.command(QStringLiteral("file.export.dataSetsAsFiles"))->isEnabled());
        const QString yes = dir.filePath(QStringLiteral("oui")), no = dir.filePath(QStringLiteral("non"));
        QVERIFY(QDir().mkpath(yes) && QDir().mkpath(no));
        QCOMPARE(run(QMessageBox::Yes, yes), 1);
        QCOMPARE(QDir(yes).entryList(QDir::Files), (QStringList{QStringLiteral("E1.psd"), QStringLiteral("E3.psd")}));
        QCOMPARE(run(QMessageBox::No, no), 1);
        QCOMPARE(QDir(no).entryList(QDir::Files), QStringList{QStringLiteral("E1.psd")});
    }

    // Fichier › Scripts › Gestionnaire d'événements de script… (PhotoCraft) : un script ou une action lié à un événement
    // s'exécute quand il arrive, si les événements sont activés ; « Tout » suit chaque événement
    void scriptEventsManager()
    {
        QSettings().remove(QStringLiteral("scriptEvents"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("scriptEvents")); });
        MainWindow w;
        QTemporaryDir dir;
        const QString script = dir.filePath(QStringLiteral("negatif.txt"));
        {
            QFile f(script);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("image.adjustments.invert\n");
        }
        const QString image = dir.filePath(QStringLiteral("rouge.png"));
        {
            QImage im(8, 8, QImage::Format_RGB32);
            im.fill(QColor(200, 10, 10));
            QVERIFY(im.save(image));
        }
        QVERIFY(w.command(QStringLiteral("file.scripts.scriptEventsManager"))->isEnabled());
        ActionsPanel* panel = w.findChild<ActionsPanel*>();
        std::vector<img::ActionSet> sets = ActionsPanel::defaultSets();
        sets[0].actions.push_back(img::Action{"Négatif", 0, false, false, 0, {img::ActionStep{"image.adjustments.invert", "Négatif"}}});
        panel->setSets(sets);
        {
            ScriptEventsDialog dlg(&w, panel->sets());
            auto* enabled = dlg.findChild<QCheckBox*>(QStringLiteral("scriptEventsEnabled"));
            QVERIFY(!enabled->isChecked());
            QVERIFY(!dlg.findChild<QPushButton*>(QStringLiteral("scriptEventsAdd"))->isEnabled()); // désactivé : rien à régler
            enabled->setChecked(true);
            auto* event = dlg.findChild<QComboBox*>(QStringLiteral("scriptEvent"));
            QCOMPARE(event->currentData().toString(), QStringLiteral("startApplication")); // la première de la liste (PhotoCraft)
            event->setCurrentIndex(event->findData(QStringLiteral("openDocument")));
            QVERIFY(!dlg.add()); // pas de script
            auto* choice = dlg.findChild<QComboBox*>(QStringLiteral("scriptEventScript"));
            QVERIFY(choice->count() == 1 && choice->currentIndex() == -1); // « Parcourir… » seul, et pas choisi
            dlg.setScript(script);
            QVERIFY(choice->currentText() == QStringLiteral("negatif.txt") && choice->count() == 3);
            QVERIFY(dlg.add());
            // La même liaison est refusée, même par une autre écriture du chemin
            dlg.setScript(dir.path() + QStringLiteral("/./negatif.txt"));
            bool told = false;
            QTimer::singleShot(0, &dlg, [&] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    told = true;
                    box->accept();
                }
            });
            QVERIFY(!dlg.add());
            QVERIFY(told);
            QCOMPARE(dlg.list()->count(), 1);
            QCOMPARE(dlg.list()->item(0)->text(), QStringLiteral("Ouvrir un document : negatif.txt"));
            // Une action du panneau, sur Fermer le document
            event->setCurrentIndex(event->findData(QStringLiteral("closeDocument")));
            dlg.findChild<QRadioButton*>(QStringLiteral("scriptEventUseAction"))->setChecked(true);
            QVERIFY(dlg.findChild<QComboBox*>(QStringLiteral("scriptEventAction"))->count() > 0);
            QVERIFY(dlg.add());
            QCOMPARE(dlg.list()->count(), 2);
        }
        ScriptEvents ev = ScriptEvents::load();
        QVERIFY(ev.enabled && ev.bindings.size() == 2 && ev.bindings[0].script == script && ev.bindings[1].action == QStringLiteral("Négatif"));
        QCOMPARE(ev.forEvent(QStringLiteral("openDocument")).size(), size_t(1));
        QVERIFY(ev.forEvent(QStringLiteral("print")).empty());
        // Ouvrir : le script inverse l'image ouverte
        QVERIFY(w.openFile(image));
        QCOMPARE(w.currentSession()->doc().layer(0).pixelAt(2, 2), (img::Rgba8{55, 245, 245, 255}));
        // Fermer : l'action s'exécute (sur le document qui reste) ; le format nommé ouvre une seconde copie du fichier
        QVERIFY(w.openFile(image, QStringLiteral("png")));
        QCOMPARE(w.currentSession()->doc().layer(0).pixelAt(2, 2), (img::Rgba8{55, 245, 245, 255}));
        w.currentSession()->markSaved(image); // pas de question à la fermeture
        QVERIFY(w.closeDocumentView(w.currentCanvas()));
        QCOMPARE(w.currentSession()->doc().layer(0).pixelAt(2, 2), (img::Rgba8{200, 10, 10, 255}));
        // Désactivés : rien ne s'exécute
        ev.enabled = false;
        ev.save();
        QCOMPARE(w.fireScriptEvent(QStringLiteral("openDocument")), 0);
        // « Tout » suit chaque événement
        ev.enabled = true;
        ev.bindings = {ScriptBinding{QStringLiteral("everything"), script, {}, {}, QStringLiteral("negatif.txt")}};
        ev.save();
        QCOMPARE(w.fireScriptEvent(QStringLiteral("export")), 1);
        QCOMPARE(w.currentSession()->doc().layer(0).pixelAt(2, 2), (img::Rgba8{55, 245, 245, 255}));
        // Supprimer, Tout supprimer
        ScriptEventsDialog dlg(&w, panel->sets());
        QCOMPARE(dlg.list()->count(), 1);
        dlg.list()->setCurrentRow(0);
        dlg.removeSelected();
        QVERIFY(ScriptEvents::load().bindings.empty());
    }

    // Fichier › Importation › Annotations… (PhotoCraft) : les annotations d'un autre document, à l'échelle des hauteurs,
    // en un état d'historique ; une source sans annotation n'importe rien
    void importNotes()
    {
        MainWindow w;
        Session* src = w.newDocument(200, 100, true)->session();
        src->addNote(QPointF(40, 20), QStringLiteral("Moi"), {255, 255, 130, 255});
        src->setNoteText(0, QStringLiteral("Bonjour"));
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("notes.imagine"));
        QString error;
        QVERIFY2(src->writeNative(path, error), qPrintable(error));
        const QString empty = dir.filePath(QStringLiteral("vide.imagine"));
        Session* target = w.newDocument(100, 50, true)->session();
        QVERIFY2(target->writeNative(empty, error), qPrintable(error));
        QVERIFY(w.command(QStringLiteral("file.import.notes"))->isEnabled());
        w.command(QStringLiteral("view.show.notes"))->setChecked(false);
        QVERIFY(w.importNotes(path));
        QCOMPARE(target->doc().notes.size(), size_t(1));
        QCOMPARE(target->doc().notes[0].text, std::string("Bonjour"));
        QCOMPARE(target->doc().notes[0].position.x, 20.f);
        QCOMPARE(target->doc().notes[0].position.y, 10.f);
        QVERIFY(w.command(QStringLiteral("view.show.notes"))->isChecked());
        target->undo();
        QVERIFY(target->doc().notes.empty());
        bool told = false;
        QTimer::singleShot(0, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                told = box->text().contains(QStringLiteral("Aucune annotation"));
                box->accept();
            }
        });
        QVERIFY(!w.importNotes(empty));
        QVERIFY(told);
        QVERIFY(target->doc().notes.empty());
        // Enregistré en PDF, le document y laisse ses annotations : importables, et jamais dessinées dans l'image rouverte ;
        // un PDF de plans de travail les laisse de côté et le dit (PhotoCraft #11796)
        if (img::pdfImportAvailable()) {
            src->doc().color.setProfile(img::IccProfile::builtin("srgb"));
            const PdfSaveResult saved = documentToPdf(src->doc());
            QVERIFY(saved.error.isEmpty() && saved.bytes.contains("/Subtype /Text"));
            const QString pdf = dir.filePath(QStringLiteral("notes.pdf"));
            QFile file(pdf);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(saved.bytes) == saved.bytes.size());
            file.close();
            QVERIFY(w.importNotes(pdf));
            QCOMPARE(target->doc().notes.size(), size_t(1));
            QCOMPARE(target->doc().notes[0].text, std::string("Bonjour"));
            QVERIFY(std::abs(target->doc().notes[0].position.x - 20) < 0.1 && std::abs(target->doc().notes[0].position.y - 10) < 0.1);
            QVERIFY(w.openFile(pdf));
            const img::Document& back = w.currentSession()->doc();
            std::vector<uint8_t> px(static_cast<size_t>(back.width()) * static_cast<size_t>(back.height()) * 4);
            back.composite(back.bounds(), px.data(), back.width() * 4);
            QVERIFY(std::ranges::all_of(px, [](uint8_t v) { return v >= 254; }));
        }
    }

    // Fichier › Ouvrir les parties EXR… (PhotoCraft) : la boîte liste les parties, la première en couleurs cochée ;
    // les parties choisies s'ouvrent en calques d'un document RVB 32 bits
    void openExrParts()
    {
        img::FlatImage f;
        QVERIFY(f.allocate(8, 6, {img::ColorMode::Rgb, img::SampleType::F32}));
        f.alpha = true;
        for (size_t i = 0; i < f.pixels(); ++i)
            for (int k = 0; k < 4; ++k) img::writeSample(f.at(i), f.format.sample, k, k == 3 ? 1.f : 2.5f);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("rendu.exr"));
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            const auto bytes = img::encodeExr(f);
            file.write(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()));
        }
        MainWindow w;
        QVERIFY(w.command(QStringLiteral("file.openExrParts"))->isEnabled()); // sans document
        bool seen = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("openExrPartsDialog"));
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            auto* part = dlg->findChild<QCheckBox*>(QStringLiteral("part/part 0"));
            QVERIFY(part && part->isChecked());
            QVERIFY(part->text().contains(QStringLiteral("8 × 6")));
            QVERIFY(dlg->findChild<QComboBox*>(QStringLiteral("exrView")));
            QVERIFY(!dlg->findChild<QCheckBox*>(QStringLiteral("exrPrecomp"))->isChecked());
            seen = true;
            dlg->accept();
        });
        QVERIFY(w.openExrParts(path));
        QVERIFY(seen);
        CanvasWidget* canvas = w.currentCanvas();
        QVERIFY(canvas);
        const img::Document& doc = canvas->session()->doc();
        QCOMPARE(doc.layerCount(), 1);
        QCOMPARE(QString::fromStdString(doc.layer(0).name), QStringLiteral("part 0"));
        QCOMPARE(doc.width(), 8);
        QVERIFY(doc.color.format.sample == img::SampleType::F32 && doc.color.format.mode == img::ColorMode::Rgb);
        // Rien de coché : refusé avec un message, pas de document de plus
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QCheckBox*>(QStringLiteral("part/part 0"))->setChecked(false);
            QTimer::singleShot(0, [] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
            });
            dlg->accept();
        });
        QVERIFY(!w.openExrParts(path));
        QCOMPARE(w.findChildren<CanvasWidget*>().size(), qsizetype(1));
    }

    // Fichier › Exportation › Enregistrer pour le web (hérité)… (PhotoCraft) : formats, paramètres prédéfinis, aperçus et
    // légendes, 4 vignettes, table des couleurs décalée, taille de l'image, fichier écrit, tranches et page HTML
    void saveForWeb()
    {
        QSettings().remove(QStringLiteral("saveForWeb"));
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(120, 80, true);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 60, 80}, {255, 0, 0, 255});
        s->doc().layer(0).pixels.fillRect({60, 0, 60, 80}, {0, 0, 255, 255});
        s->notifyPixels(QRect(0, 0, 120, 80));
        QVERIFY(w.command(QStringLiteral("file.export.saveForWebLegacy"))->isEnabled());
        SaveForWebDialog d(&w, s);
        QCOMPARE(d.view(), SaveForWebDialog::TwoUp);
        QCOMPARE(d.outputSize(), QSize(120, 80));
        auto* formats = d.findChild<QComboBox*>(QStringLiteral("webFormat"));
        QVERIFY(formats && formats->count() == 6);
        QCOMPARE(formats->currentText(), QStringLiteral("PNG-24"));
        int row = 0;
        using F = img::web::Format;
        for (const auto& [label, format] : {std::pair{"GIF", F::Gif}, {"JPEG", F::Jpeg}, {"PNG-8", F::Png8}, {"PNG-24", F::Png24}, {"WBMP", F::Wbmp}, {"WebP", F::Webp}}) {
            formats->setCurrentIndex(row++);
            QCOMPARE(formats->currentText(), QLatin1String(label));
            QCOMPARE(d.settings().format, format);
        }
        formats->setCurrentIndex(3);
        // PNG-24 par défaut : un PNG
        SaveForWebDialog::Encoded e = d.encode(d.settings());
        QVERIFY(e.bytes.startsWith("\x89PNG"));
        QCOMPARE(e.look.pixelColor(10, 10), QColor(255, 0, 0));
        auto webp = d.settings();
        webp.format = img::web::Format::Webp;
        webp.lossless = true;
        const auto webImage = d.encode(webp);
        QVERIFY(webImage.bytes.startsWith("RIFF") && webImage.bytes.contains("VP8L"));
        QCOMPARE(webImage.look.pixelColor(10, 10), QColor(255, 0, 0));
        // GIF 32 sans simulation : deux couleurs, légende avec le poids et le nombre de couleurs
        auto* preset = d.findChild<QComboBox*>(QStringLiteral("webPreset"));
        preset->setCurrentIndex(preset->findData(QStringLiteral("GIF 32 No Dither")));
        emit preset->activated(preset->currentIndex());
        QCOMPARE(d.settings().format, img::web::Format::Gif);
        QCOMPARE(d.settings().colors, 32);
        e = d.encode(d.settings());
        QVERIFY(e.bytes.startsWith("GIF89a"));
        QCOMPARE(e.colors, 2);
        QVERIFY(d.caption(1).startsWith(QStringLiteral("GIF")));
        QVERIFY(d.caption(1).contains(QStringLiteral("2 couleurs")));
        QCOMPARE(d.shownTable().size(), size_t(2));
        // Couleur décalée : le rouge devient vert dans le fichier, effacée par un changement de palette
        d.shiftColors({img::Rgb8{255, 0, 0}}, img::Rgb8{0, 255, 0});
        QCOMPARE(d.encode(d.settings()).look.pixelColor(10, 10), QColor(0, 255, 0));
        auto* colors = d.findChild<QSpinBox*>(QStringLiteral("webColors"));
        colors->setValue(16);
        QVERIFY(d.shifted().empty());
        QCOMPARE(d.encode(d.settings()).look.pixelColor(10, 10), QColor(255, 0, 0));
        // 4 vignettes : moitié et quart des couleurs ; JPEG : moitié et quart de la qualité ; PNG-24 : PNG-8 128 et GIF 64
        d.setView(SaveForWebDialog::FourUp);
        auto variants = SaveForWebDialog::fourUpVariants(d.settings());
        QCOMPARE(variants[0].colors, 8);
        QCOMPARE(variants[1].colors, 4);
        QVERIFY(d.caption(3).startsWith(QStringLiteral("GIF")));
        img::web::Settings jpeg;
        jpeg.format = img::web::Format::Jpeg;
        jpeg.quality = 60;
        variants = SaveForWebDialog::fourUpVariants(jpeg);
        QVERIFY(variants[0].quality == 30 && variants[1].quality == 15);
        variants = SaveForWebDialog::fourUpVariants(img::web::Settings{});
        QVERIFY(variants[0].format == img::web::Format::Png8 && variants[0].colors == 128 && variants[1].format == img::web::Format::Gif && variants[1].colors == 64);
        QCOMPARE(SaveForWebDialog::downloadSeconds(56600 / 8 * 3, 56.6), 3);
        // JPEG progressif : marque SOF2 ; WBMP
        jpeg.progressive = true;
        d.setSettings(jpeg);
        e = d.encode(d.settings());
        QVERIFY(e.bytes.startsWith("\xff\xd8") && e.bytes.contains("\xff\xc2"));
        img::web::Settings wbmp;
        wbmp.format = img::web::Format::Wbmp;
        d.setSettings(wbmp);
        e = d.encode(d.settings());
        QVERIFY(e.bytes.startsWith(QByteArray("\0\0", 2)) && e.colors == 2);
        // Taille de l'image : moitié, proportions gardées
        d.setSettings(img::web::Settings{});
        d.findChild<QDoubleSpinBox*>(QStringLiteral("webPercent"))->setValue(50);
        QCOMPARE(d.outputSize(), QSize(60, 40));
        d.findChild<QSpinBox*>(QStringLiteral("webWidth"))->setValue(30);
        QCOMPARE(d.outputSize(), QSize(30, 20));
        // Enregistrer : le fichier à la taille de sortie
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("essai.png"));
        QVERIFY(d.saveTo(path));
        QImage back(path);
        QCOMPARE(back.size(), QSize(30, 20));
        // Tranches : deux tranches utilisateur, la page HTML et les images
        s->addSlice(QRect(0, 0, 60, 80), QStringLiteral("Tranche"));
        QVERIFY(!s->doc().slices.empty());
        SaveForWebDialog sliced(&w, s);
        sliced.findChild<QCheckBox*>(QStringLiteral("webHtml"))->setChecked(true);
        QVERIFY(sliced.saveTo(dir.filePath(QStringLiteral("page.html"))));
        QVERIFY(QFile::exists(dir.filePath(QStringLiteral("page.html"))));
        QVERIFY(!QFile::exists(dir.filePath(QStringLiteral("images/spacer.gif")))); // chaque colonne a son image (PhotoCraft #28224)
        QVERIFY(QFile::exists(dir.filePath(QStringLiteral("images/page_01.png"))));
        QVERIFY(QFile::exists(dir.filePath(QStringLiteral("images/page_02.png"))));
        QFile html(dir.filePath(QStringLiteral("page.html")));
        QVERIFY(html.open(QIODevice::ReadOnly));
        const QByteArray page = html.readAll();
        QVERIFY(page.contains("images/page_01.png"));
        // Une tranche sans image : les espaceurs reviennent
        {
            auto slices = s->doc().slices;
            s->doc().slices[0].kind = img::Slice::Kind::NoImage;
            QVERIFY(sliced.saveTo(dir.filePath(QStringLiteral("sans.html"))));
            QVERIFY(QFile::exists(dir.filePath(QStringLiteral("images/spacer.gif"))));
            s->doc().slices = slices;
        }
        // Le titre est celui du document, pas le nom de fichier tapé (PhotoCraft #28225)
        QVERIFY2(page.contains("<title>" + s->title().toUtf8() + "</title>"), page.constData());
        if (const QByteArray out = qgetenv("IMAGINE_CAPTURES"); !out.isEmpty()) {
            d.setSettings(*img::web::preset("GIF 64 Dithered"));
            d.show();
            QTest::qWait(50);
            d.grab().save(QString::fromLocal8Bit(out) + QStringLiteral("/enregistrer-web.png"));
        }
        QSettings().remove(QStringLiteral("saveForWeb"));
        s->markSaved(QStringLiteral("/tmp/essai.png"));
    }

    // Double-clic sur le nom d'une forme ou d'un dossier (PhotoCraft #17655).
    void brushInlineRename()
    {
        BrushLibrary& lib = BrushLibrary::instance();
        lib.reset();
        const int base = lib.count();
        img::BrushPreset ink, dry, other;
        ink.name = "Plume";
        ink.folder = {"Encres", "Fines"};
        ink.brush.tip = img::makeBrushTip({1, 0, 0, 1}, 2, 2);
        dry.name = "Craie";
        dry.folder = {"Sec"};
        other.name = "Pinceau fin";
        other.folder = {"Encres", "Larges"};
        lib.addConverted({ink, dry, other}, QStringLiteral("Croquis"));
        ToolState tools;
        tools.tool = Tool::Brush;
        tools.brushPresets[Tool::Eraser] = ink.name;
        BrushesPanel panel(&tools);
        panel.resize(550, 630);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* list = panel.findChild<QTreeWidget*>(QStringLiteral("brushesList"));
        QVERIFY(list);
        const auto group = [&] { return list->topLevelItem(list->topLevelItemCount() - 1); };
        const auto first = [&] { return group()->child(0)->child(0)->child(0); };
        const auto dbl = [&](QTreeWidgetItem* item, int dx) {
            list->scrollToItem(item);
            const QRect rect = list->visualItemRect(item);
            const QPoint at(rect.left() + dx, rect.center().y());
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, at);
            QTest::mouseDClick(list->viewport(), Qt::LeftButton, {}, at);
        };
        const auto rename = [&](QTreeWidgetItem* item, const QString& text, Qt::Key key = Qt::Key_Return) {
            dbl(item, list->iconSize().width() + 14);
            QTRY_VERIFY(list->findChild<QLineEdit*>());
            auto* edit = list->findChild<QLineEdit*>();
            edit->setText(text);
            QTest::keyClick(edit, key);
            QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        };
        dbl(first(), 35);
        QVERIFY(!list->findChild<QLineEdit*>());
        QCOMPARE(tools.brushPreset(), ink.name);
        rename(first(), QStringLiteral("  Trait  "));
        QCOMPARE(lib.at(base)->name, std::string("Trait"));
        QCOMPARE(tools.brushPreset(), std::string("Trait"));
        QCOMPARE(tools.brushPresets.at(Tool::Eraser), std::string("Trait"));
        QCOMPARE(tools.brush.tip, ink.brush.tip);
        rename(first(), QStringLiteral("Annulé"), Qt::Key_Escape);
        rename(first(), QStringLiteral("    "));
        rename(first(), QStringLiteral("CRAIE"));
        QCOMPARE(first()->text(0), QStringLiteral("Trait"));
        rename(group()->child(0), QStringLiteral("Sec"));
        QCOMPARE(group()->child(0)->text(0), QStringLiteral("Encres"));
        rename(group()->child(0), QStringLiteral("Noirs"));
        rename(group(), QStringLiteral("Dessin"));
        rename(list->topLevelItem(0), QStringLiteral("Mes formes"));
        lib.reload();
        QCOMPARE(lib.at(0)->group, std::string("Mes formes"));
        QCOMPARE(lib.at(base)->name, std::string("Trait"));
        QCOMPARE(lib.at(base)->group, std::string("Dessin"));
        QCOMPARE(lib.at(base)->folder, (std::vector<std::string>{"Noirs", "Fines"}));
        QCOMPARE(lib.at(base + 1)->folder, (std::vector<std::string>{"Sec"}));
        QCOMPARE(lib.at(base + 2)->folder, (std::vector<std::string>{"Noirs", "Larges"}));
        QVERIFY(lib.at(base)->brush.tip && lib.at(base)->brush.tip->data == ink.brush.tip->data);
        lib.reset();
    }

    // Une forme faite avec la Gomme et ses réglages en rend le mode (PhotoCraft #28241)
    void eraserModeInABrushPreset()
    {
        QSettings().remove(QStringLiteral("newBrush"));
        const auto forget = qScopeGuard([] { QSettings().remove(QStringLiteral("newBrush")); });
        ToolState t;
        t.tool = Tool::Eraser;
        t.eraserMode = EraserMode::Pencil;
        img::BrushPreset kept;
        {
            NewBrushDialog d(t);
            d.findChild<QLineEdit*>(QStringLiteral("newBrushName"))->setText(QStringLiteral("Gomme nette"));
            d.findChild<QCheckBox*>(QStringLiteral("newBrushOptions"))->setChecked(true);
            kept = d.preset();
            QCOMPARE(kept.eraserPencil, std::optional(true));
            d.findChild<QCheckBox*>(QStringLiteral("newBrushOptions"))->setChecked(false);
            QVERIFY(!d.preset().eraserPencil);
        }
        BrushLibrary& lib = BrushLibrary::instance();
        lib.reset();
        lib.add(kept);
        lib.reload(); // le fichier de la bibliothèque le garde
        const img::BrushPreset read = *lib.at(lib.count() - 1);
        lib.reset();
        QCOMPARE(read.name, std::string("Gomme nette"));
        QCOMPARE(read.eraserPencil, std::optional(true));
        for (const EraserMode mode : {EraserMode::Brush, EraserMode::Block}) {
            t.eraserMode = mode;
            t.pickBrushPreset(read);
            QCOMPARE(t.eraserMode, EraserMode::Pencil);
        }
        t.tool = Tool::Brush; // un autre outil la prend sans toucher à la gomme
        t.eraserMode = EraserMode::Brush;
        t.pickBrushPreset(read);
        QCOMPARE(t.eraserMode, EraserMode::Brush);
    }

    // Boîte Nouvelle forme prédéfinie (PhotoCraft, brush_preset_dialog.rs) : nom proposé, noms refusés, ce que la forme
    // retient ; puis Créer un groupe et Supprimer
    void newBrushPresetPlace()
    {
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(300, 200, true);
        ToolState& t = w.tools();
        auto* panel = w.findChild<BrushesPanel*>();
        auto* settings = w.findChild<BrushSettingsPanel*>();
        QVERIFY(panel && settings);
        // Nouvelle forme prédéfinie est grisée quand l'outil n'a pas de forme prédéfinie à lui, et suit l'outil et le mode de la
        // Gomme (PhotoCraft #28237)
        const auto live = [&] {
            QString out;
            for (const auto& [in, id] : {std::pair<QWidget*, const char*>{panel, "brushesCreate"}, {settings, "brushSettingsCreate"}})
                out += QString::number(in->findChild<QToolButton*>(QLatin1String(id))->isEnabled());
            QMenu brushes, options;
            panel->fillMenu(brushes);
            settings->fillMenu(options);
            for (const auto& [menu, id] : {std::pair<QMenu*, const char*>{&brushes, "brushesNew"}, {&options, "brushSettingsNew"}})
                for (const QAction* a : menu->actions())
                    if (a->objectName() == QLatin1String(id)) out += QString::number(a->isEnabled());
            return out;
        };
        const auto erase = [&](EraserMode m) {
            w.setTool(Tool::Eraser);
            for (QComboBox* mode : w.findChild<OptionsBar*>()->findChildren<QComboBox*>()) // la liste Mode de sa barre
                if (mode->count() == 3 && mode->itemText(2) == QStringLiteral("Carré")) mode->setCurrentIndex(static_cast<int>(m));
            return t.eraserMode == m ? live() : QStringLiteral("mode");
        };
        for (const auto& [tool, enabled] : {std::pair{Tool::Brush, true}, {Tool::Move, false}, {Tool::Smudge, true}, {Tool::QuickSelection, false}, {Tool::CloneStamp, true},
                                            {Tool::SpotHealing, false}, {Tool::ColorReplacement, false}, {Tool::Remove, false}, {Tool::HistoryBrush, true}}) {
            w.setTool(tool);
            QCOMPARE(live(), enabled ? QStringLiteral("1111") : QStringLiteral("0000"));
        }
        QCOMPARE(erase(EraserMode::Brush), QStringLiteral("1111"));
        QCOMPARE(erase(EraserMode::Block), QStringLiteral("0000"));
        QCOMPARE(erase(EraserMode::Pencil), QStringLiteral("1111"));

        // Une forme créée depuis le menu du panneau y est choisie, et la liste défile jusqu'à elle (PhotoCraft #28239)
        w.setTool(Tool::Brush);
        QTreeWidget* list = panel->list();
        list->resize(200, 120);
        list->scrollToTop();
        BrushLibrary& lib = BrushLibrary::instance();
        const int base = lib.count();
        QTimer::singleShot(0, [&] {
            auto* d = qobject_cast<NewBrushDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            d->findChild<QLineEdit*>(QStringLiteral("newBrushName"))->setText(QStringLiteral("Toute neuve"));
            d->accept();
        });
        QMenu menu;
        panel->fillMenu(menu);
        for (QAction* a : menu.actions())
            if (a->objectName() == QStringLiteral("brushesNew")) a->trigger();
        QCOMPARE(lib.count(), base + 1);
        QVERIFY(list->currentItem());
        QCOMPARE(list->currentItem()->text(0), QStringLiteral("Toute neuve"));
        if (list->isVisible()) QVERIFY(list->viewport()->rect().intersects(list->visualItemRect(list->currentItem())));
        lib.remove(base);
        QSettings().remove(QStringLiteral("newBrush"));
    }

    // Réinitialiser l'outil : les sections éteintes du Pinceau reprennent leurs valeurs, la texture le premier motif de la
    // bibliothèque ; les autres outils gardent les valeurs générales (PhotoCraft #27447)
    void resetBrushSections()
    {
        ToolState t;
        t.brush.scattering = {.enabled = true, .count = 7};
        t.brush.texture.enabled = true;
        t.brush.texture.scale = 3;
        t.brush.dualBrush.enabled = t.brush.colorDynamics.enabled = true;
        resetTool(t, Tool::Brush);
        const img::BrushSettings& b = t.brush;
        QVERIFY(!b.scattering.enabled && !b.texture.enabled && !b.dualBrush.enabled && !b.colorDynamics.enabled);
        QVERIFY(b.scattering.scatter.jitter == 0.3f && b.scattering.scatter.control == img::BrushControl::Off && !b.scattering.bothAxes && b.scattering.count == 1);
        QVERIFY(b.texture.eachTip && b.texture.mode == img::MaskMode::Height && b.texture.depth == 1 && b.texture.scale == 1 && !b.texture.invert);
        QVERIFY(b.dualBrush.mode == img::MaskMode::ColorBurn && b.dualBrush.flip && b.dualBrush.size == 25 && b.dualBrush.spacing == 0.25f && !b.dualBrush.tip);
        QVERIFY(!b.colorDynamics.perTip && b.colorDynamics.hueJitter == 0);
        const auto& groups = PatternLibrary::instance().groups();
        const auto group = std::find_if(groups.begin(), groups.end(), [](const img::PatternGroup& g) { return !g.items.empty(); });
        QVERIFY(group != groups.end() && b.texture.pattern.tile);
        QCOMPARE(b.texture.pattern.id, img::brushPatternFrom(group->items.front()).id);
        QVERIFY(b.texture.pattern.tile->data == img::brushPatternFrom(group->items.front()).tile->data);
        // Ces valeurs, texture comprise, reviennent au lancement suivant
        QTemporaryDir dir;
        QSettings kept(dir.filePath(QStringLiteral("outils.ini")), QSettings::IniFormat);
        saveToolSettings(kept, t);
        ToolState back;
        loadToolSettings(kept, back);
        QVERIFY(back.brush.texture.eachTip && back.brush.texture.pattern.id == b.texture.pattern.id && back.brush.texture.pattern.tile && back.brush.texture.pattern.tile->data == b.texture.pattern.tile->data);
        const img::BrushSettings general;
        for (const Tool tool : {Tool::Pencil, Tool::Eraser, Tool::CloneStamp, Tool::MixerBrush}) {
            t.tool = tool;
            resetTool(t, tool);
            const img::BrushSettings& own = t.activeBrush();
            QVERIFY(own.scattering == general.scattering && own.texture == general.texture && own.dualBrush == general.dualBrush && own.colorDynamics == general.colorDynamics);
        }
    }

    void brushCreateGroupDelete()
    {
        QSettings().remove(QStringLiteral("newBrush"));
        const auto forget = qScopeGuard([] { QSettings().remove(QStringLiteral("newBrush")); });
        BrushLibrary& lib = BrushLibrary::instance();
        lib.reset();
        const int base = lib.count();
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(300, 200, true);
        w.setTool(Tool::Brush);
        ToolState& t = w.tools();
        t.brushPresets.clear();
        t.brush.tip = img::makeBrushTip({1, 0, 0, 1}, 2, 2);
        t.brush.tipName.clear();
        t.brush.size = 37;
        t.brush.opacity = 0.4f;
        t.foreground = QColor(10, 200, 30);
        {
            // Le nom de la pointe elle-même, jamais celui de la forme choisie (PhotoCraft #20184)
            img::BrushSettings tip;
            tip.size = 40.4f;
            tip.hardness = 1;
            QCOMPARE(NewBrushDialog::suggestedName(tip), QStringLiteral("Rond dur 40 1"));
            tip.hardness = 0;
            QCOMPARE(NewBrushDialog::suggestedName(tip), QStringLiteral("Rond flou 40 1"));
            tip.roundness = 0.5f;
            QCOMPARE(NewBrushDialog::suggestedName(tip), QStringLiteral("Elliptique flou 40 1"));
            tip.hardness = 1;
            QCOMPARE(NewBrushDialog::suggestedName(tip), QStringLiteral("Elliptique dur 40 1"));
            tip.tip = t.brush.tip;
            tip.tipName = "Plume";
            QCOMPARE(NewBrushDialog::suggestedName(tip), QStringLiteral("Plume 1"));
            // La pointe garde son nom dans les réglages de l'outil
            QTemporaryDir dir;
            QSettings kept(dir.filePath(QStringLiteral("outils.ini")), QSettings::IniFormat);
            ToolState from, back;
            from.brush = tip;
            saveToolSettings(kept, from);
            loadToolSettings(kept, back);
            QCOMPARE(back.brush.tipName, std::string("Plume"));
        }
        auto* panel = w.findChild<BrushesPanel*>();
        auto* settings = w.findChild<BrushSettingsPanel*>();
        QVERIFY(panel && settings);
        panel->refresh();
        settings->refresh();
        // Ouvre la boîte par trigger, la remplit, puis l'accepte ou l'annule
        const auto ask = [&](const std::function<void()>& trigger, const std::function<bool(NewBrushDialog&)>& fill) {
            bool seen = false;
            QTimer::singleShot(0, [&] {
                auto* d = qobject_cast<NewBrushDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                seen = true;
                if (fill(*d)) d->accept();
                else d->reject();
            });
            trigger();
            return seen;
        };
        const auto click = [&](QWidget* in, const char* id) {
            auto* b = in->findChild<QToolButton*>(QLatin1String(id));
            return [b] { b->click(); };
        };
        const auto check = [](NewBrushDialog& d, const char* id) { return d.findChild<QCheckBox*>(QLatin1String(id)); };
        QVERIFY(ask(click(settings, "brushSettingsCreate"), [&](NewBrushDialog& d) {
            auto* name = d.findChild<QLineEdit*>(QStringLiteral("newBrushName"));
            auto* ok = d.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            [&] {
                QCOMPARE(name->text(), QStringLiteral("Forme échantillon 1")); // sans la taille (PhotoCraft #28227)
                QVERIFY(!check(d, "newBrushSize")->isChecked() && check(d, "newBrushOptions")->isChecked() && !check(d, "newBrushColor")->isChecked());
                // Sans nom, une alerte et la boîte reste (#28231)
                name->setText(QStringLiteral("   "));
                bool warned = false;
                QTimer::singleShot(0, [&] {
                    if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                        warned = true;
                        box->accept();
                    }
                });
                ok->click();
                QVERIFY(warned && d.isVisible());
                name->setText(QStringLiteral(" Encre "));
                QCOMPARE(d.preset().name, std::string(" Encre ")); // ses espaces restent (#28232)
                name->setText(QStringLiteral("Encre"));
                check(d, "newBrushOptions")->setChecked(false);
                QVERIFY(check(d, "newBrushColor")->isHidden()); // montrée seulement avec les réglages de l'outil
            }();
            return true;
        }));
        QCOMPARE(lib.count(), base + 1);
        QCOMPARE(lib.at(base)->name, std::string("Encre"));
        QVERIFY(!lib.at(base)->capturesSize && !lib.at(base)->capturesToolSettings && !lib.at(base)->foreground);
        QCOMPARE(t.brushPreset(), std::string("Encre"));
        // Depuis le panneau Formes : une pointe sans nom prend celui de la forme qui la porte ; tout est retenu, puis relu
        QVERIFY(ask(click(panel, "brushesCreate"), [&](NewBrushDialog& d) {
            [&] { QCOMPARE(d.findChild<QLineEdit*>(QStringLiteral("newBrushName"))->text(), QStringLiteral("Encre 1")); }();
            [&] { QVERIFY(!check(d, "newBrushOptions")->isChecked()); }(); // les cases du dernier OK (#28234)
            check(d, "newBrushOptions")->setChecked(true);
            check(d, "newBrushSize")->setChecked(true);
            check(d, "newBrushColor")->setChecked(true);
            return true;
        }));
        QCOMPARE(NewBrushDialog::suggestedName([&] { img::BrushSettings b = t.brush; b.size = 40.4f; return b; }()), QStringLiteral("Encre 2"));
        QCOMPARE(NewBrushDialog::suggestedName(t.brush), QStringLiteral("Encre 2"));
        lib.reload();
        QCOMPARE(lib.count(), base + 2);
        const img::BrushPreset kept = *lib.at(base + 1);
        QVERIFY(kept.capturesSize && kept.capturesToolSettings && kept.foreground && *kept.foreground == (img::Rgba8{10, 200, 30, 255}));
        QCOMPARE(kept.brush.size, 37.0f);
        QCOMPARE(kept.brush.opacity, 0.4f);
        // Annuler n'enregistre rien ; la ligne du menu de Paramètres de forme ouvre la même boîte
        QMenu menu;
        settings->fillMenu(menu);
        QAction* row = nullptr;
        for (QAction* a : menu.actions())
            if (a->objectName() == QStringLiteral("brushSettingsNew")) row = a;
        QVERIFY(row);
        QVERIFY(ask([&] { row->trigger(); }, [](NewBrushDialog&) { return false; }));
        QCOMPARE(lib.count(), base + 2);

        // Créer un groupe : les formes choisies y vont, à la fin de la liste
        QTreeWidget* list = panel->list();
        const auto item = [&](const QString& name) { return list->findItems(name, Qt::MatchExactly | Qt::MatchRecursive).value(0); };
        list->clearSelection();
        QVERIFY(!panel->findChild<QToolButton*>(QStringLiteral("brushesRemove"))->isEnabled() && !panel->findChild<QToolButton*>(QStringLiteral("brushesGroup"))->isEnabled());
        item(QStringLiteral("Encre"))->setSelected(true);
        item(QString::fromStdString(lib.at(0)->name))->setSelected(true);
        const std::string moved = lib.at(0)->name;
        QTimer::singleShot(0, [&] {
            auto* d = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            QCOMPARE(d->textValue(), QStringLiteral("Groupe 1"));
            d->setTextValue(QStringLiteral("Dessin"));
            d->accept();
        });
        click(panel, "brushesGroup")();
        lib.reload();
        QCOMPARE(lib.count(), base + 2);
        QCOMPARE(lib.at(base)->group, std::string("Dessin"));
        QCOMPARE(lib.at(base)->name, moved);
        QCOMPARE(lib.at(base + 1)->name, std::string("Encre"));
        QVERIFY(!lib.group({0}, QStringLiteral("dessin")) && !lib.group({0}, QStringLiteral(" ")) && !lib.group({}, QStringLiteral("Vide")));

        // Supprimer : une forme part aussitôt, un groupe après confirmation ; les outils oublient leur forme
        t.brushPresets[Tool::Eraser] = "Encre";
        list->clearSelection();
        item(QStringLiteral("Encre 1"))->setSelected(true);
        click(panel, "brushesRemove")();
        QCOMPARE(lib.count(), base + 1);
        QVERIFY(t.brushPreset().empty());
        const auto answer = [&](QMessageBox::StandardButton b) {
            QTimer::singleShot(0, [b] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box && box->text().contains(QStringLiteral("Dessin")));
                box->button(b)->click();
            });
            list->clearSelection();
            item(QStringLiteral("Dessin"))->setSelected(true);
            click(panel, "brushesRemove")();
        };
        answer(QMessageBox::Cancel);
        QCOMPARE(lib.count(), base + 1);
        answer(QMessageBox::Ok);
        QCOMPARE(lib.count(), base - 1);
        QVERIFY(!lib.hasGroup(QStringLiteral("Dessin")) && !t.brushPresets.contains(Tool::Eraser));
        lib.reset();
    }

    // Edition › Paramètres prédéfinis › Gestionnaire des paramètres prédéfinis… (PhotoCraft) : formes, formes
    // personnalisées et motifs renommés et supprimés ; un nom de forme déjà pris est refusé, l'outil suit la forme renommée
    void presetManager()
    {
        BrushLibrary& brushes = BrushLibrary::instance();
        brushes.reset();
        ShapeLibrary::instance().reset();
        PatternLibrary::instance().reset();
        MainWindow w;
        QVERIFY(w.command(QStringLiteral("edit.presets.presetManager"))->isEnabled());
        const int count = brushes.count();
        QVERIFY(count > 2);
        const QString first = QString::fromStdString(brushes.at(0)->name), second = QString::fromStdString(brushes.at(1)->name);
        w.setTool(Tool::Brush);
        w.tools().pickBrushPreset(*brushes.at(0));
        bool checked = false;
        QTimer::singleShot(0, [&] {
            auto* d = qobject_cast<PresetManagerDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            QCOMPARE(d->list()->count(), count);
            QCOMPARE(d->list()->item(0)->text(), first);
            QVERIFY(!d->renameAt(0, second.toUpper())); // nom pris, sans tenir compte de la casse
            QCOMPARE(QString::fromStdString(brushes.at(0)->name), first);
            QVERIFY(d->renameAt(0, QStringLiteral("Ma forme")));
            QCOMPARE(d->list()->item(0)->text(), QStringLiteral("Ma forme"));
            d->removeAt(1);
            QCOMPARE(brushes.count(), count - 1);
            // Formes personnalisées et motifs
            d->setKind(PresetManagerDialog::CustomShapes);
            const int shapes = static_cast<int>(ShapeLibrary::instance().names().size());
            QCOMPARE(d->list()->count(), shapes);
            QVERIFY(d->renameAt(0, QStringLiteral("Cœur")));
            QCOMPARE(ShapeLibrary::instance().names().front(), QStringLiteral("Cœur"));
            d->removeAt(0);
            QCOMPARE(static_cast<int>(ShapeLibrary::instance().names().size()), shapes - 1);
            d->setKind(PresetManagerDialog::Patterns);
            const int patterns = static_cast<int>(PatternLibrary::instance().names().size());
            QVERIFY(d->renameAt(patterns - 1, QStringLiteral("Dernier")));
            QCOMPARE(PatternLibrary::instance().names().back(), QStringLiteral("Dernier"));
            d->list()->setCurrentRow(0);
            QTest::keyClick(d->list(), Qt::Key_Delete);
            QCOMPARE(static_cast<int>(PatternLibrary::instance().names().size()), patterns - 1);
            // Contours : les standards ne bougent pas, ceux d'un fichier .shc se renomment et se suppriment (PhotoCraft #26023)
            ContourLibrary& contours = ContourLibrary::instance();
            contours.reset();
            QVERIFY(QTest::qWaitForWindowActive(d));
            QTest::keyClick(d, Qt::Key_4, Qt::ControlModifier);
            const int standard = static_cast<int>(img::builtinContours().size());
            QCOMPARE(d->list()->count(), standard);
            d->removeAt(1);
            QVERIFY(!d->renameAt(1, QStringLiteral("Autre")));
            QVERIFY(!(d->list()->item(1)->flags() & Qt::ItemIsEditable));
            QCOMPARE(d->list()->count(), standard);
            QTemporaryDir dir;
            const img::FxContour wave{"Vague", {{0.f, 0.f}, {51 / 255.f, 1.f}, {1.f, 102 / 255.f}}, false};
            const auto shc = img::psd::writeShc({wave, {"Vague", {{0.f, 1.f}, {1.f, 0.f}}, true}, {"", {{0.f, 1.f}, {1.f, 1.f}}, true}});
            QFile file(dir.filePath(QStringLiteral("a.shc")));
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(reinterpret_cast<const char*>(shc.data()), qint64(shc.size())) == qint64(shc.size()));
            file.close();
            QString error;
            QVERIFY2(contours.importFile(file.fileName(), error), qPrintable(error));
            d->setKind(PresetManagerDialog::Patterns);
            d->setKind(PresetManagerDialog::Contours);
            QCOMPARE(d->list()->count(), standard + 3);
            QCOMPARE(d->list()->item(standard)->text(), QStringLiteral("Vague"));
            QCOMPARE(d->list()->item(standard + 1)->text(), QStringLiteral("Vague 2")); // des noms uniques
            QCOMPARE(d->list()->item(standard + 2)->text(), QStringLiteral("Contour"));
            QVERIFY(d->renameAt(standard + 1, QStringLiteral("vague")));
            QCOMPARE(d->list()->item(standard + 1)->text(), QStringLiteral("vague 2"));
            QVERIFY(d->renameAt(standard, QString(300, QLatin1Char('x'))));
            QCOMPARE(d->list()->item(standard)->text().size(), 255);
            d->removeAt(standard + 2);
            contours.reload(); // gardés sur disque
            QCOMPARE(contours.contours().size(), size_t(2));
            QCOMPARE(contours.contours()[0].points, wave.points);
            QVERIFY(!contours.contours()[0].corners && contours.contours()[1].corners);
            contours.reset();
            // Outils prédéfinis (PhotoCraft #26023)
            ToolPresetLibrary& tools = ToolPresetLibrary::instance();
            const size_t before = tools.presets().size();
            tools.add({QStringLiteral("Zzz mon pinceau"), Tool::Brush, {}, {}});
            d->setKind(PresetManagerDialog::Tools);
            QCOMPARE(d->list()->count(), int(before + 1));
            const auto mine = d->list()->findItems(QStringLiteral("Zzz mon pinceau"), Qt::MatchExactly);
            QCOMPARE(mine.size(), 1);
            QVERIFY(d->renameAt(d->list()->row(mine[0]), QStringLiteral("Zzz autre")));
            const auto renamed = d->list()->findItems(QStringLiteral("Zzz autre"), Qt::MatchExactly);
            QCOMPARE(renamed.size(), 1);
            d->removeAt(d->list()->row(renamed[0]));
            QCOMPARE(tools.presets().size(), before);
            checked = true;
            d->accept();
        });
        w.command(QStringLiteral("edit.presets.presetManager"))->trigger();
        QVERIFY(checked);
        QCOMPARE(w.tools().brushPreset(), std::string("Ma forme"));
        // Liste gardée : la forme intégrée renommée garde sa pointe, la forme supprimée ne revient pas
        QVERIFY(QSettings().contains(QStringLiteral("brushes/library")));
        QVERIFY(QSettings().contains(QStringLiteral("shapes/library")));
        brushes.reset();
        ShapeLibrary::instance().reset();
        PatternLibrary::instance().reset();
        QCOMPARE(brushes.count(), count);
    }

    // Edition › Paramètres prédéfinis › Migrer les paramètres prédéfinis (PhotoCraft) : les groupes d'un autre fichier de
    // réglages dont le nom manque sont ajoutés à la fin ; les autres et les outils prédéfinis déjà nommés ainsi restent
    void migratePresets()
    {
        ShapeLibrary::instance().reset();
        StyleLibrary::instance().resetForTests();
        const QString path = QDir::temp().filePath(QStringLiteral("imagine-migrer-%1.conf").arg(QCoreApplication::applicationPid()));
        QFile::remove(path);
        const size_t shapeGroups = ShapeLibrary::instance().groups().size();
        const size_t styleGroups = StyleLibrary::instance().groups().size();
        QString toolName;
        {
            QSettings other(path, QSettings::IniFormat);
            const QString existing = QString::fromStdString(ShapeLibrary::instance().groups().front().name);
            const QString heart = QString::fromStdString(img::shapeToText(ShapeLibrary::instance().groups().front().items.front().path));
            other.setValue(QStringLiteral("shapes/library"), QStringList{existing + QStringLiteral("\tA\t") + heart, QStringLiteral("Importées\tB\t") + heart,
                                                                         QStringLiteral("Importées\tC\t") + heart});
            QVariantList styles;
            styles << QVariantMap{{QStringLiteral("name"), QStringLiteral("Styles migrés")}, {QStringLiteral("items"), QStringList{}}};
            other.setValue(QStringLiteral("styles/groups"), styles);
            toolName = QStringLiteral("Outil migré %1").arg(QDateTime::currentMSecsSinceEpoch());
            // Deux du même nom : un seul est déjà ici, avec ses options (PhotoCraft #28405)
            const auto row = [&](int size) {
                return QVariantMap{{QStringLiteral("name"), toolName}, {QStringLiteral("tool"), static_cast<int>(Tool::Brush)},
                                   {QStringLiteral("options"), QVariantMap{{QStringLiteral("essai"), size}}}};
            };
            other.setValue(QStringLiteral("toolPresets/list"), QVariantList{row(80), row(20)});
            ToolPresetLibrary::instance().add({toolName, Tool::Brush, {{QStringLiteral("essai"), 20}}, {}});
        }
        MainWindow w;
        w.migratePresetsPath_ = path;
        QAction* migrate = w.command(QStringLiteral("edit.presets.migratePresets"));
        QVERIFY(migrate && migrate->isEnabled());
        const auto run = [&] {
            QTimer::singleShot(0, [] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
            });
            migrate->trigger();
        };
        run();
        QCOMPARE(w.lastMigration_, (std::array<int, 4>{0, 1, 1, 1}));
        QCOMPARE(ShapeLibrary::instance().groups().size(), shapeGroups + 1);
        QCOMPARE(ShapeLibrary::instance().groups().back().name, std::string("Importées"));
        QCOMPARE(ShapeLibrary::instance().groups().back().items.size(), size_t(2));
        QCOMPARE(StyleLibrary::instance().groups().size(), styleGroups + 1);
        // Une seconde fois : rien de nouveau
        run();
        QCOMPARE(w.lastMigration_, (std::array<int, 4>{0, 0, 0, 0}));
        const auto& tools = ToolPresetLibrary::instance().presets();
        QList<int> migrated;
        for (size_t i = tools.size(); i-- > 0;)
            if (tools[i].name == toolName) {
                migrated.prepend(tools[i].options.value(QStringLiteral("essai")).toInt());
                ToolPresetLibrary::instance().remove(static_cast<int>(i));
            }
        QCOMPARE(migrated, QList<int>({20, 80}));
        ShapeLibrary::instance().reset();
        StyleLibrary::instance().resetForTests();
        QFile::remove(path);
    }

    // Edition › Définir une forme prédéfinie… : la sélection devient une pointe (noir = peinture), choisie pour l'outil
    // et ajoutée en fin de liste du panneau Formes
    void defineBrushPreset()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        Session* s = canvas->session();
        QTRY_VERIFY(canvas->width() > 50);
        // Un carré noir de 20 px dans la sélection de 60 px : la pointe fait 20 × 20
        s->doc().layer(0).pixels.fillRect({50, 50, 20, 20}, {0, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 200, 200));
        s->combineSelection(img::Mask::rect(200, 200, {30, 30, 60, 60}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        QAction* define = w.command(QStringLiteral("edit.defineBrushPreset"));
        QVERIFY(define && define->isEnabled());
        w.setTool(Tool::Brush);
        const QString name = QStringLiteral("Carré essai %1").arg(QDateTime::currentMSecsSinceEpoch());
        w.defineBrushName_ = name;
        define->trigger();
        const img::BrushSettings& b = w.tools().brush;
        QVERIFY(b.tip && b.tip->width == 20 && b.tip->height == 20);
        QCOMPARE(b.size, 20.0f);
        QCOMPARE(b.spacing, 0.10f); // pas d'une forme définie dans PhotoCraft
        QCOMPARE(BrushLibrary::instance().nextName(QStringLiteral("image.png")), QStringLiteral("image.png"));
        QCOMPARE(BrushLibrary::instance().nextName(name), name + QStringLiteral(" 2")); // nom déjà pris
        QCOMPARE(QString::fromStdString(BrushLibrary::instance().at(BrushLibrary::instance().count() - 1)->name), name);
        auto* panel = w.findChild<BrushesPanel*>();
        QTreeWidgetItem* last = panel->list()->topLevelItem(panel->list()->topLevelItemCount() - 1);
        QCOMPARE(last->text(0), name);
        // Couche rouge ciblée : un carré rouge n'y compte pas ; couche alpha : elle seule sert ; masque ciblé : grisé
        s->deselect();
        s->doc().layer(0).pixels.fillRect({100, 50, 20, 20}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 200, 200));
        define->trigger();
        QCOMPARE(w.tools().brush.tip->width, 70);
        s->selectChannel(0, false);
        define->trigger();
        QCOMPARE(w.tools().brush.tip->width, 20);
        s->selectChannel(1, false);
        define->trigger();
        QCOMPARE(w.tools().brush.tip->width, 70);
        s->selectChannel(-1, false);
        s->combineSelection(img::Mask::rect(200, 200, {0, 0, 100, 150}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        s->toggleQuickMask();
        define->trigger();
        QCOMPARE(w.tools().brush.tip->width, 200); // le noir du mode Masque : hors de la sélection
        QCOMPARE(w.tools().brush.tip->data[0], uint16_t(0));
        s->toggleQuickMask();
        s->deselect();
        // Outil sans pointe échantillonnée : le Pinceau prend la forme ; Gomme en mode Pavé : mode Pinceau
        const float healed = w.tools().heal.brush.size;
        w.setTool(Tool::Healing);
        define->trigger();
        QCOMPARE(w.tools().tool, Tool::Brush);
        QCOMPARE(w.tools().heal.brush.size, healed);
        w.setTool(Tool::Eraser);
        w.tools().eraserMode = EraserMode::Block;
        define->trigger();
        QCOMPARE(w.tools().tool, Tool::Eraser);
        QCOMPARE(w.tools().eraserMode, EraserMode::Brush);
        // Choisir une forme du panneau avec l'outil Main : le Pinceau devient actif ; la Sélection rapide reste
        w.setTool(Tool::Hand);
        QVERIFY(panel->choose(name));
        QCOMPARE(w.tools().tool, Tool::Eraser); // le dernier outil de peinture employé (PhotoCraft #28240)
        w.setTool(Tool::Brush);
        w.setTool(Tool::Hand);
        QVERIFY(panel->choose(name));
        QCOMPARE(w.tools().tool, Tool::Brush);
        QCOMPARE(w.tools().brush.tip->width, 20);
        w.setTool(Tool::QuickSelection);
        QVERIFY(panel->choose(name));
        QCOMPARE(w.tools().tool, Tool::QuickSelection);
        w.setTool(Tool::Brush);
        // Peindre avec : un tampon carré plein
        s->deselect();
        s->addLayer();
        w.tools().brush.smoothing.amount = 0;
        w.tools().foreground = QColor(255, 0, 0);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(150, 150));
        const img::Layer& l = s->doc().layer(1);
        QVERIFY(l.pixels.pixel(142, 142).a > 200 && l.pixels.pixel(157, 157).a > 200 && l.pixels.pixel(163, 150).a == 0);
        // Rien de peint (tout blanc) : refusé, la forme ne change pas
        s->combineSelection(img::Mask::rect(200, 200, {0, 0, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        const int before = BrushLibrary::instance().count();
        QTimer::singleShot(0, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        define->trigger();
        QCOMPARE(BrushLibrary::instance().count(), before);
        // CMJN et Lab : l'encre de la forme est le gris de l'image convertie en niveaux de gris (PhotoCraft #21405)
        for (const img::ColorMode mode : {img::ColorMode::Cmyk, img::ColorMode::Lab}) {
            CanvasWidget* other = w.newDocument(60, 20, true);
            Session* inks = other->session();
            const img::Rgba8 colors[] = {{230, 40, 60, 255}, {40, 160, 220, 255}, {30, 120, 50, 255}, {128, 128, 128, 255}};
            for (int i = 0; i < 4; ++i) inks->doc().layer(0).pixels.fillRect({i * 10, 0, 10, 20}, colors[i]);
            inks->addLayer();
            inks->doc().activeLayer()->pixels.fillRect({0, 10, 60, 10}, {250, 200, 40, 255});
            inks->doc().activeLayer()->blend = img::BlendMode::Multiply;
            inks->doc().activeLayer()->opacity = 128;
            QVERIFY(img::convertMode(inks->doc(), mode, false, "Arrière-plan"));
            inks->notifyPixels(QRect(0, 0, 60, 20));
            inks->commit(QStringLiteral("Mode"));
            img::Document gray = inks->doc();
            QVERIFY(img::convertMode(gray, img::ColorMode::Grayscale, false, "Arrière-plan"));
            QImage expected(60, 20, QImage::Format_RGBA8888_Premultiplied);
            gray.composite(gray.bounds(), expected.bits(), expected.bytesPerLine());
            w.setTool(Tool::Brush);
            define->trigger();
            const auto tip = w.tools().brush.tip;
            QVERIFY(tip && tip->width == 60 && tip->height == 20);
            double apart = 0;
            for (const QPoint p : {QPoint(5, 5), QPoint(15, 5), QPoint(25, 5), QPoint(35, 5), QPoint(5, 15), QPoint(15, 15), QPoint(55, 15)}) {
                const double ink = tip->data[static_cast<size_t>(p.y() * 60 + p.x())] / 65535.0;
                QVERIFY2(std::abs(ink - (1 - qRed(expected.pixel(p)) / 255.0)) <= 1.01 / 255, qPrintable(QStringLiteral("%1,%2 : %3").arg(p.x()).arg(p.y()).arg(ink)));
                const QColor shown = inks->render().pixelColor(p);
                apart = std::max(apart, std::abs(ink - (1 - img::workingGray({float(shown.redF()), float(shown.greenF()), float(shown.blueF())}))));
            }
            inks->markSaved(QStringLiteral("/tmp/essai.png"));
            QVERIFY(apart > 0.02); // le gris de ses couleurs à l'écran en est loin
        }
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    void mixerSymmetryTablet()
    {
        const QString key = QStringLiteral("symmetry/skipUnsupportedTool");
        QSettings().remove(key);
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(240, 150, false);
        QTRY_VERIFY(canvas->width() > 100);
        w.setTool(Tool::Brush);
        w.chooseSymmetry(static_cast<int>(img::SymmetryMode::Vertical), 2, false);
        w.setTool(Tool::MixerBrush);
        const auto alert = [&] { return canvas->findChild<QMessageBox*>(QStringLiteral("symmetryUnsupported")); };
        const auto pen = [&](QEvent::Type type, int x, Qt::KeyboardModifiers mods = {}) {
            const QPointF pos = canvas->fromDoc({double(x), 75});
            QTabletEvent event(type, QPointingDevice::primaryPointingDevice(), pos, canvas->mapToGlobal(pos), 1, 0, 0, 0, 0, 0, mods,
                               type == QEvent::TabletMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::TabletRelease ? Qt::NoButton : Qt::LeftButton);
            QApplication::sendEvent(canvas, &event);
        };
        // Alt échantillonne la couleur sans consommer l'alerte.
        pen(QEvent::TabletPress, 25, Qt::AltModifier);
        pen(QEvent::TabletRelease, 25, Qt::AltModifier);
        QVERIFY(!alert());
        const int before = canvas->session()->history().count();
        pen(QEvent::TabletPress, 35);
        QTRY_VERIFY(alert() && alert()->isVisible());
        pen(QEvent::TabletMove, 64);
        pen(QEvent::TabletRelease, 64);
        QCOMPARE(canvas->session()->history().count(), before + 1);
        QTRY_VERIFY(alert() && alert()->isModal());
        alert()->checkBox()->setChecked(true);
        alert()->accept();
        QTRY_VERIFY(!alert());
        QVERIFY(QSettings().value(key).toBool());
        w.tools().mixerSymmetryWarned = false; // nouvelle session, même préférence
        pen(QEvent::TabletPress, 80);
        pen(QEvent::TabletRelease, 80);
        QVERIFY(!alert());
        QSettings().remove(key);
    }

    // Stylet, par le chemin complet de Qt : évènement de la plateforme, fenêtre, vue, trait. Les mesures sont simulées
    void tabletPen()
    {
#ifndef IMAGINE_TEST_QPA
        QSKIP("en-têtes privés de Qt absents");
#else
        using Window = QWindowSystemInterface;
        QWindowSystemInterfacePrivate::TabletEvent::setPlatformSynthesizesMouse(false); // comme X11 et Wayland
        using Cap = QInputDevice::Capability;
        const auto caps = Cap::Position | Cap::Pressure | Cap::XTilt | Cap::YTilt | Cap::Rotation | Cap::TangentialPressure;
        QPointingDevice tip(QStringLiteral("Stylet"), 71, QInputDevice::DeviceType::Stylus, QPointingDevice::PointerType::Pen, caps, 1, 3);
        QPointingDevice rubber(QStringLiteral("Gomme"), 72, QInputDevice::DeviceType::Stylus, QPointingDevice::PointerType::Eraser, caps, 1, 3);
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(240, 150, false);
        QTRY_VERIFY(canvas->width() > 100);
        canvas->zoomActual();
        auto* s = canvas->session();
        s->addLayer();
        ulong clock = 100000;
        struct Pose {
            double tiltX = 0, tiltY = 0, wheel = 0, rotation = 0;
        } pose;
        const auto sendAt = [&](QPointF global, Qt::MouseButtons buttons, double pressure, const QPointingDevice& device) {
            Window::handleTabletEvent(w.windowHandle(), clock += 10, &device, w.mapFromGlobal(global), global, buttons, pressure, pose.tiltX, pose.tiltY, pose.wheel,
                                      pose.rotation, 0, {});
            QCoreApplication::processEvents();
        };
        const auto pen = [&](double x, double y, Qt::MouseButtons buttons, double pressure) { sendAt(canvas->mapToGlobal(canvas->fromDoc({x, y})), buttons, pressure, tip); };
        const auto rest = [&] { clock += 5000; }; // pas de double-clic avec l'appui d'avant
        const auto pixels = [&] { return s->doc().activeLayer()->pixels; };
        const auto alpha = [&](int x, int y) { return int(pixels().pixel(x, y).a); };
        const auto clean = [&] {
            rest();
            while (s->history().index() > 1) s->undo();
        };
        const auto close = [](const img::TileBuffer& a, const img::TileBuffer& b) {
            for (int y = 0; y < 150; ++y)
                for (int x = 0; x < 240; ++x) {
                    const img::Rgba8 p = a.pixel(x, y), q = b.pixel(x, y);
                    if (std::max({std::abs(p.r - q.r), std::abs(p.g - q.g), std::abs(p.b - q.b), std::abs(p.a - q.a)}) > 1) return false;
                }
            return true;
        };

        // Le survol fait entrer le pointeur dans la vue en quittant un panneau, puis en sortir
        QSignalSpy hovers(canvas, &CanvasWidget::hoverChanged);
        auto* bar = w.findChild<OptionsBar*>();
        QVERIFY(bar);
        const QPointF outside = bar->mapToGlobal(QPointF(bar->width() - 5, 5));
        sendAt(outside, {}, 0, tip);
        pen(60, 60, {}, 0);
        QVERIFY(canvas->underMouse());
        QVERIFY(!hovers.isEmpty() && hovers.last().first().value<std::optional<QPointF>>());
        sendAt(outside, {}, 0, tip);
        QVERIFY(!canvas->underMouse());
        QVERIFY(!hovers.last().first().value<std::optional<QPointF>>());

        // Pression qui monte : chaque tampon a la largeur de la pression du chemin, positions en fraction de pixel comprises
        w.setTool(Tool::Brush);
        w.tools().foreground = Qt::black;
        w.tools().brush = {.size = 40, .hardness = 1, .spacing = 0.05f, .pressureSize = true};
        w.tools().brush.smoothing.enabled = false;
        const auto widthAt = [&](int x) {
            int n = 0;
            for (int y = 0; y < 150; ++y) n += alpha(x, y) > 127;
            return n;
        };
        pen(30.25, 75.5, {}, 0);
        pen(30.25, 75.5, Qt::LeftButton, 0);
        for (int i = 1; i <= 40; ++i) pen(30.25 + 4.0 * i, 75.5, Qt::LeftButton, i / 40.0);
        pen(190.25, 75.5, {}, 0);
        for (const int x : {70, 110, 150}) QVERIFY2(std::abs(widthAt(x) - (x - 30) / 4) <= 3, qPrintable(QStringLiteral("%1 : %2").arg(x).arg(widthAt(x))));
        for (int x = 60; x < 180; ++x) QVERIFY(widthAt(x + 1) >= widthAt(x) - 1); // sans à-coup
        QVERIFY(widthAt(190) >= 38); // la pression nulle du relâchement n'amincit pas la fin
        clean();

        // La position du relâchement compte, à la pression du dernier point
        pen(40, 75, Qt::LeftButton, 0.5);
        pen(80, 75, Qt::LeftButton, 0.5);
        pen(120, 75, {}, 0);
        QVERIFY(std::abs(widthAt(100) - 20) <= 1);
        clean();

        // Un appui sur place peint un seul tampon, à la pression la plus forte, quel que soit l'outil
        const auto tap = [&](std::initializer_list<double> pressures) {
            bool first = true;
            for (const double p : pressures) {
                pen(first ? 90 : 90.1, 70, Qt::LeftButton, p);
                first = false;
            }
            pen(90, 70, {}, 0);
        };
        s->fill(img::Rgba8{200, 60, 30, 255}, {}, QStringLiteral("Fond"));
        const int base = s->history().index();
        w.tools().brush.pressureOpacity = true;
        w.tools().retouchSettings(Tool::Dodge).brush = w.tools().brush;
        w.tools().mixerBrush = w.tools().brush;
        w.tools().mixer = {.wet = 0.5f, .load = 1, .mix = 0.5f, .flow = 1};
        w.tools().eraser = w.tools().brush;
        for (const Tool tool : {Tool::Brush, Tool::Eraser, Tool::Dodge, Tool::MixerBrush}) {
            w.setTool(tool);
            w.tools().mixerState = {};
            tap({0.8});
            const auto once = pixels();
            QCOMPARE(s->history().index(), base + 1);
            s->undo();
            rest();
            QVERIFY(!close(once, pixels()));
            w.tools().mixerState = {};
            tap({0.1, 0.5, 0.8, 0.3});
            QCOMPARE(s->history().index(), base + 1);
            // Le tramage dépend de la graine du trait : deux appuis identiques diffèrent déjà d'un niveau
            QVERIFY2(close(once, pixels()), qPrintable(QString::number(int(tool))));
            s->undo();
            rest();
            w.tools().mixerState = {};
        }
        clean();
        w.setTool(Tool::Brush);
        w.tools().brush.pressureOpacity = false;

        // Souris et stylet mêlés : une souris bousculée ne dévie pas le trait, un stylet ne finit pas celui de la souris
        const auto mouse = [&](QEvent::Type type, double x, double y, Qt::MouseButton button, Qt::MouseButtons buttons) {
            const QPointF at = canvas->fromDoc({x, y});
            QMouseEvent e(type, at, canvas->mapToGlobal(at), button, buttons, {});
            QApplication::sendEvent(canvas, &e);
        };
        pen(40, 75, Qt::LeftButton, 0.5);
        mouse(QEvent::MouseMove, 40, 20, Qt::NoButton, Qt::NoButton);
        mouse(QEvent::MouseButtonRelease, 40, 20, Qt::LeftButton, Qt::NoButton);
        pen(80, 75, Qt::LeftButton, 0.5);
        pen(80, 75, {}, 0);
        QCOMPARE(alpha(40, 40), 0);
        QVERIFY(std::abs(widthAt(60) - 20) <= 1);
        clean();
        mouse(QEvent::MouseButtonPress, 40, 75, Qt::LeftButton, Qt::LeftButton);
        pen(80, 20, Qt::LeftButton, 0.5);
        pen(80, 20, {}, 0);
        QVERIFY(canvas->pointerBusy());
        mouse(QEvent::MouseButtonRelease, 40, 75, Qt::LeftButton, Qt::NoButton);
        QVERIFY(!canvas->pointerBusy());
        QCOMPARE(alpha(80, 20), 0);
        clean();
        // Stylet éloigné sans relâchement : le survol suivant finit le trait
        pen(40, 75, Qt::LeftButton, 0.5);
        pen(60, 75, Qt::LeftButton, 0.5);
        QVERIFY(canvas->pointerBusy());
        Window::handleTabletEvent(w.windowHandle(), clock += 10, &tip, w.mapFromGlobal(canvas->mapToGlobal(QPointF(60, 75))), canvas->mapToGlobal(QPointF(60, 75)), {}, 0, 0, 0, 0,
                                  0, 0, {});
        QCoreApplication::processEvents();
        QVERIFY(!canvas->pointerBusy());
        clean();

        // Bouton du corps : le clic droit de la souris, menu compris ; pendant un trait, il ne dévie rien
        QSignalSpy menus(canvas, &CanvasWidget::contextMenuRequested);
        w.setTool(Tool::RectMarquee);
        pen(60, 60, {}, 0);
        QTimer::singleShot(100, [] {
            if (QWidget* menu = QApplication::activePopupWidget()) menu->close();
        });
        pen(60, 60, Qt::RightButton, 0);
        pen(60, 60, {}, 0);
        QCOMPARE(menus.count(), 1);
        QVERIFY(!QApplication::activePopupWidget());
        w.setTool(Tool::Brush);
        rest();
        pen(40, 75, Qt::LeftButton, 0.5);
        pen(60, 75, Qt::LeftButton | Qt::RightButton, 0.5);
        pen(80, 75, Qt::LeftButton, 0.5);
        QVERIFY(canvas->pointerBusy());
        pen(80, 75, {}, 0);
        QCOMPARE(menus.count(), 1);
        QVERIFY(std::abs(widthAt(60) - 20) <= 1);
        clean();

        // Double-clic, avec le jeu d'une pointe : le Lasso polygonal se ferme
        w.setTool(Tool::PolygonLasso);
        for (const QPointF p : {QPointF(20, 20), QPointF(100, 20), QPointF(100, 100)}) {
            rest();
            pen(p.x(), p.y(), {}, 0);
            pen(p.x(), p.y(), Qt::LeftButton, 0.4);
            pen(p.x(), p.y(), {}, 0);
        }
        QVERIFY(s->doc().selection().empty());
        pen(97, 98, Qt::LeftButton, 0.4);
        pen(97, 98, {}, 0);
        QVERIFY(!s->doc().selection().empty());
        s->deselect();

        // Le bout gomme choisit la Gomme en survolant, la pointe rend l'outil ; un choix explicite reste
        const auto hover = [&](const QPointingDevice& d) { sendAt(canvas->mapToGlobal(canvas->fromDoc({90, 70})), {}, 0, d); };
        w.setTool(Tool::Move);
        hover(tip);
        QCOMPARE(w.tools().tool, Tool::Move);
        hover(rubber);
        QCOMPARE(w.tools().tool, Tool::Eraser);
        hover(tip);
        QCOMPARE(w.tools().tool, Tool::Move);
        hover(rubber);
        w.setTool(Tool::Pencil);
        hover(rubber);
        QCOMPARE(w.tools().tool, Tool::Pencil);
        hover(tip);
        QCOMPARE(w.tools().tool, Tool::Pencil);
        // Préférence : la gomme prend la pointe de l'outil qu'elle remplace, et garde ses autres réglages
        w.setTool(Tool::Brush);
        w.tools().brush.size = 60;
        w.tools().eraser = {.size = 10, .hardness = 1, .flow = 0.6f, .pressureSize = false};
        QCOMPARE(w.tools().strokeBrush().size, 60.f);
        hover(rubber);
        QCOMPARE(w.tools().strokeBrush().size, 10.f);
        w.tools().eraserTipFromBrush = true;
        QCOMPARE(w.tools().strokeBrush().size, 60.f);
        QCOMPARE(w.tools().strokeBrush().flow, 0.6f);
        QCOMPARE(w.tools().eraser.size, 10.f);
        hover(tip);
        QCOMPARE(w.tools().tool, Tool::Brush);
        w.setTool(Tool::Eraser);
        QCOMPARE(w.tools().strokeBrush().size, 10.f); // la Gomme choisie à la main garde sa pointe
        w.tools().eraserTipFromBrush = false;
        w.setTool(Tool::Brush);

        // Courbe de pression, et « Utiliser la pression de la tablette » décoché : une souris, sans inclinaison
        w.tools().brush = {.size = 40, .hardness = 1, .pressureSize = true};
        w.tools().brush.smoothing.enabled = false;
        w.tools().pressureCurve = img::ResponseCurve(img::CurvePoints{{0, 0}, {.5f, .9f}, {1, 1}});
        rest();
        tap({0.5});
        QVERIFY2(std::abs(widthAt(90) - 36) <= 1, qPrintable(QString::number(widthAt(90))));
        clean();
        w.tools().pressureCurve = {};
        w.tools().brush.shapeDynamics.enabled = true;
        w.tools().brush.shapeDynamics.roundness.control = img::BrushControl::PenTilt;
        pose.tiltX = 60;
        const auto lengthAt = [&](int y) {
            int n = 0;
            for (int x = 0; x < 240; ++x) n += alpha(x, y) > 127;
            return n;
        };
        tap({1});
        QVERIFY(lengthAt(70) >= 39 && widthAt(90) < 20);
        clean();
        w.tools().tabletPressure = false;
        tap({0.2});
        QVERIFY(lengthAt(70) >= 39 && widthAt(90) >= 39);
        w.tools().tabletPressure = true;
        clean();

        // Rotation et molette, de l'évènement jusqu'au tampon ; de 350° à 10°, la forme passe par 0 et non par 180
        pose = {};
        w.tools().brush = {.size = 40, .hardness = 1, .spacing = 0.05f, .pressureSize = false};
        w.tools().brush.smoothing.enabled = false;
        w.tools().brush.shapeDynamics.enabled = true;
        w.tools().brush.roundness = 0.1f;
        w.tools().brush.shapeDynamics.angle.control = img::BrushControl::Rotation;
        pose.rotation = 90;
        tap({1});
        QVERIFY(widthAt(90) >= 36 && lengthAt(70) <= 6);
        clean();
        pose.rotation = 350;
        pen(60, 75, Qt::LeftButton, 1);
        pose.rotation = 10;
        pen(160, 75, Qt::LeftButton, 1);
        pen(160, 75, {}, 0);
        for (int x = 60; x < 160; ++x) QVERIFY2(widthAt(x) < 16, qPrintable(QStringLiteral("%1 : %2").arg(x).arg(widthAt(x))));
        clean();
        pose = {.wheel = -0.5}; // un quart de la course
        w.tools().brush = {.size = 40, .hardness = 1, .pressureSize = false};
        w.tools().brush.smoothing.enabled = false;
        w.tools().brush.shapeDynamics.enabled = true;
        w.tools().brush.shapeDynamics.size.control = img::BrushControl::StylusWheel;
        tap({1});
        QVERIFY2(std::abs(widthAt(90) - 10) <= 1, qPrintable(QString::number(widthAt(90))));
        QWindowSystemInterfacePrivate::TabletEvent::setPlatformSynthesizesMouse(true);
#endif
    }

    // Préférences › Outils : stylet
    void tabletPreferences()
    {
        QSettings settings;
        for (const char* key : {"tabletPressure", "pressureCurve", "eraserTipFromBrush"}) settings.remove(QStringLiteral("prefs/") + QLatin1String(key));
        Preferences prefs = Preferences::load();
        QVERIFY(prefs.tabletPressure && prefs.pressureCurve.linear() && !prefs.eraserTipFromBrush);
        QTimer::singleShot(0, [] {
            auto* dlg = QApplication::activeModalWidget();
            QVERIFY(dlg);
            auto* on = dlg->findChild<QCheckBox*>(QStringLiteral("tabletPressure"));
            auto* row = dlg->findChild<QWidget*>(QStringLiteral("pressureCurveRow"));
            auto* tip = dlg->findChild<QCheckBox*>(QStringLiteral("eraserTipFromBrush"));
            QVERIFY(on && row && tip);
            on->setChecked(false);
            QVERIFY(row->isHidden());
            on->setChecked(true);
            QVERIFY(!row->isHidden());
            tip->setChecked(true);
            for (auto* b : row->findChildren<QPushButton*>())
                if (b->text() == QStringLiteral("Douce")) b->click();
            dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        QVERIFY(askPreferences(nullptr, prefs, int(preferencePageIds().indexOf(QStringLiteral("edit.preferences.tools")))));
        QVERIFY(prefs.eraserTipFromBrush && prefs.tabletPressure);
        QVERIFY(std::abs(prefs.pressureCurve.eval(0.3f) - 0.6f) < 1e-4f);
        prefs.save();
        QCOMPARE(Preferences::load().pressureCurve, prefs.pressureCurve);
        QVERIFY(Preferences::load().eraserTipFromBrush);
        settings.setValue(QStringLiteral("prefs/pressureCurve"), QVariantList{0.5, 1}); // liste abîmée : la droite
        QVERIFY(Preferences::load().pressureCurve.linear());
        for (const char* key : {"tabletPressure", "pressureCurve", "eraserTipFromBrush"}) settings.remove(QStringLiteral("prefs/") + QLatin1String(key));
    }

    // Pinceau en Couleurs indexées et Bitmap : seules les couleurs de la table, à pleine largeur ; le Produit y peint en
    // Normal (PhotoCraft #19259). Gomme, forme Carré : 47 pixels à 33,33 % (#21054)
    void thresholdTipWidths()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        Session* s = canvas->session();
        QTRY_VERIFY(canvas->width() > 50);
        const auto dark = [&] {
            int count = 0;
            for (int x = 0; x < 200; ++x) count += s->doc().layer(0).pixels.pixel(x, 100).r == 0;
            return count;
        };
        for (const img::ColorMode mode : {img::ColorMode::Indexed, img::ColorMode::Bitmap}) {
            s->doc().color = img::DocumentColor{.format = {mode, img::SampleType::U8}};
            if (mode == img::ColorMode::Indexed) {
                img::ColorTable table;
                table.colors = {{255, 255, 255}, {128, 128, 128}, {0, 0, 0}};
                s->doc().color.table = std::make_shared<const img::ColorTable>(table);
            }
            s->doc().layer(0).pixels.fillRect({0, 0, 200, 200}, {255, 255, 255, 255});
            s->notifyPixels(s->docRect());
            w.setTool(Tool::Brush);
            img::BrushSettings& b = w.tools().brush;
            b = img::BrushSettings{};
            b.size = 21;
            b.hardness = 0;
            b.pressureSize = false;
            b.mode = img::BlendMode::Multiply;
            w.tools().foreground = Qt::black;
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({100.25, 100.25}).toPoint());
            QCOMPARE(dark(), 21);
            QCOMPARE(b.mode, img::BlendMode::Multiply); // le réglage de l'outil reste
        }
        CanvasWidget* wide = w.newDocument(600, 600, true);
        Session* t = wide->session();
        t->addLayer();
        t->doc().activeLayer()->pixels.fillRect({0, 0, 600, 600}, {200, 0, 0, 255});
        wide->zoomTo(1.0 / 3, wide->rect().center());
        w.setTool(Tool::Eraser);
        w.tools().eraserMode = EraserMode::Block;
        QTest::mouseClick(wide, Qt::LeftButton, {}, wide->fromDoc({300, 300}).toPoint());
        int gone = 0;
        for (int x = 0; x < 600; ++x) gone += t->doc().activeLayer()->pixels.pixel(x, 300).a == 0;
        QCOMPARE(gone, 47);
        w.tools().eraserMode = EraserMode::Brush;
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        t->markSaved(QStringLiteral("/tmp/essai2.png"));
        w.close();
    }

    // Symétrie de peinture : menu du papillon (ordre de Photoshop), trait copié de l'autre côté de l'axe, radial à 4
    // segments, désactivation
    void paintSymmetry()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        Session* s = canvas->session();
        s->addLayer();
        QTRY_VERIFY(canvas->width() > 50);
        w.setTool(Tool::Brush);
        QToolButton* butterfly = nullptr;
        for (QToolButton* b : w.findChild<OptionsBar*>()->findChildren<QToolButton*>(QStringLiteral("symmetry")))
            if (b->isVisible()) butterfly = b;
        QVERIFY(butterfly && butterfly->isEnabled() && butterfly->menu());
        const QList<QAction*> acts = butterfly->menu()->actions();
        QCOMPARE(acts[0]->text(), QStringLiteral("Vertical"));
        QCOMPARE(acts[9]->text(), QStringLiteral("Mandala…"));
        QVERIFY(acts[4]->isEnabled()); // Ondulation
        acts[0]->trigger();
        // Un nouveau tracé dans le panneau, et la boîte de transformation ouverte sur l'axe
        QVERIFY(s->symmetry() && s->symmetry()->mode == img::SymmetryMode::Vertical);
        QVERIFY(s->paths().size() == 1 && s->paths()[0].name == "Symétrie verticale 1" && s->activePath() == -1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Nouveau tracé de symétrie"));
        QVERIFY(canvas->isTransforming() && s->transformingStraightSymmetry());
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(s->history().count(), 3);
        QVERIFY(butterfly->isChecked());
        w.tools().brush.size = 10;
        w.tools().brush.hardness = 1;
        w.tools().brush.smoothing.amount = 0;
        w.tools().foreground = QColor(0, 0, 0);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(40.5, 60.5));
        const img::Layer& l = s->doc().layer(1);
        QVERIFY(l.pixels.pixel(40, 60).a == 255 && l.pixels.pixel(159, 60).a == 255);
        QCOMPARE(s->history().count(), 4); // un seul état pour le trait et sa copie
        // Radial à 4 segments : quatre tampons autour du centre
        w.chooseSymmetry(static_cast<int>(img::SymmetryMode::Radial), 4, false);
        QCOMPARE(s->symmetry()->axes, 4);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(100.5, 30.5));
        QVERIFY(l.pixels.pixel(100, 30).a == 255 && l.pixels.pixel(169, 100).a == 255 && l.pixels.pixel(100, 169).a == 255 && l.pixels.pixel(30, 100).a == 255);
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) w.grab().save(shots + QStringLiteral("/symetrie.png"));
        // Alerte dès le premier tampon, sans interrompre le trait (PhotoCraft #17385, #21614).
        QSettings().remove(QStringLiteral("symmetry/skipUnsupportedTool"));
        w.chooseSymmetry(static_cast<int>(img::SymmetryMode::Vertical), 2, false);
        w.setTool(Tool::MixerBrush);
        w.tools().mixerBrush.size = 6;
        w.tools().mixerBrush.hardness = 1;
        const auto alert = [&] { return canvas->findChild<QMessageBox*>(QStringLiteral("symmetryUnsupported")); };
        const int before = s->history().count();
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(60.5, 150.5));
        QTRY_VERIFY(alert() && alert()->isVisible());
        QVERIFY(!alert()->isModal() && alert()->windowFlags().testFlag(Qt::WindowTransparentForInput));
        QCOMPARE(s->history().count(), before);
        const QPoint end = at(84.5, 150.5);
        QMouseEvent move(QEvent::MouseMove, QPointF(end), canvas->mapToGlobal(QPointF(end)), Qt::NoButton, Qt::LeftButton, {});
        QApplication::sendEvent(canvas, &move);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, end);
        QTRY_VERIFY(alert() && QApplication::activeModalWidget() == alert());
        QVERIFY(!alert()->windowFlags().testFlag(Qt::WindowTransparentForInput));
        QCOMPARE(s->history().count(), before + 1);
        QVERIFY(l.pixelAt(60, 150).a > 0 && l.pixelAt(76, 150).a > 0 && !l.pixelAt(139, 150).a);
        alert()->accept();
        QTRY_VERIFY(!alert());
        QVERIFY(!QSettings().contains(QStringLiteral("symmetry/skipUnsupportedTool")));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(70.5, 150.5));
        QVERIFY(!alert());
        QCOMPARE(s->history().count(), before + 2);
        w.setTool(Tool::Brush);
        // Masquer la symétrie (PhotoCraft #17380) : l'axe quitte le canevas, sans état ; le trait reste reflété
        {
            const auto axis = [&] { // du bleu de l'axe au milieu du document ?
                const QImage view = canvas->grab().toImage();
                const QPoint mid = (QPointF(at(100, 120)) * view.devicePixelRatio()).toPoint();
                for (int x = mid.x() - 4; x <= mid.x() + 4; ++x)
                    if (const QColor c = view.pixelColor(x, mid.y()); c.blue() > c.red() + 60) return true;
                return false;
            };
            QMenu* menu = butterfly->menu();
            auto* hide = menu->findChild<QAction*>(QStringLiteral("symmetryHide"));
            QVERIFY(hide);
            const int states = s->history().count();
            QVERIFY(axis());
            emit menu->aboutToShow();
            QVERIFY(hide->isEnabled() && hide->text() == QStringLiteral("Masquer la symétrie"));
            hide->trigger();
            QVERIFY(s->symmetryHidden() && s->symmetry() && !axis());
            QCOMPARE(s->history().count(), states);
            emit menu->aboutToShow();
            QCOMPARE(hide->text(), QStringLiteral("Afficher la symétrie"));
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20.5, 100.5));
            QVERIFY(s->doc().layer(1).pixels.pixel(20, 100).a == 255 && s->doc().layer(1).pixels.pixel(179, 100).a == 255);
            s->undo();
            hide->trigger();
            QVERIFY(!s->symmetryHidden() && axis());
            // Dernière symétrie utilisée montre l'axe à nouveau ; sans symétrie, rien à masquer
            hide->trigger();
            QVERIFY(s->disableSymmetry());
            emit menu->aboutToShow();
            QVERIFY(!hide->isEnabled());
            QVERIFY(s->restoreSymmetry() && !s->symmetryHidden() && axis());
            s->undo();
            s->undo();
        }
        // Désactiver : la gomme et le pinceau peignent seuls
        const auto off = std::ranges::find_if(acts, [](const QAction* act) { return act->text() == QStringLiteral("Désactiver la symétrie"); });
        QVERIFY(off != acts.end());
        (*off)->trigger();
        QVERIFY(!s->symmetry() && !butterfly->isChecked());
        QVERIFY(s->paths().size() == 3); // les tracés de symétrie restent
        s->undo();
        QVERIFY(s->symmetry() && butterfly->isChecked());
        // Transformer la symétrie : la boîte tourne et déplace l'axe, son tracé suit, un seul état ; pas de Déformation
        auto* transform = butterfly->menu()->findChild<QAction*>(QStringLiteral("symmetryTransform"));
        QVERIFY(transform && transform->isEnabled());
        transform->trigger();
        QVERIFY(canvas->isTransforming() && std::abs(w.tools().transform.box.width() - 1) < 1e-9);
        canvas->beginTransform(CanvasWidget::TransformMode::Warp);
        QVERIFY(!w.tools().transform.warp);
        const int states = s->history().count();
        w.tools().transform.angle = 90;
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Transformer le tracé"));
        QCOMPARE(s->history().count(), states); // l'état « Tracé de symétrie » annulé est remplacé
        QVERIFY(std::abs(s->symmetry()->rotation - 90) < 1e-6 && std::abs(s->symmetry()->cx - 100) < 1e-6);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20.5, 20.5));
        QVERIFY(s->doc().layer(1).pixels.pixel(20, 20).a == 255 && s->doc().layer(1).pixels.pixel(20, 179).a == 255);
        s->undo();
        s->undo();
        QVERIFY(std::abs(s->symmetry()->rotation) < 1e-6);
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Lissage (barre d'options) : 10 % par défaut ; le pinceau suit le pointeur avec retard, puis le rattrape quand le
    // pointeur s'arrête ; « Rattrapage à la fin du trait » finit au point relâché ; Corde tendue
    void strokeSmoothing()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 200, true);
        Session* s = canvas->session();
        s->addLayer();
        QTRY_VERIFY(canvas->width() > 50);
        w.setTool(Tool::Brush);
        QCOMPARE(w.tools().brush.smoothing.amount, 0.1f);
        QCOMPARE(w.tools().eraser.smoothing.amount, 0.0f); // gomme : sans lissage au départ (règle de PhotoCraft)
        QSpinBox* amount = nullptr;
        for (QSpinBox* b : w.findChild<OptionsBar*>()->findChildren<QSpinBox*>(QStringLiteral("smoothing")))
            if (b->isVisible()) amount = b;
        QVERIFY(amount && amount->isEnabled());
        QCOMPARE(amount->value(), 10);
        amount->setValue(50);
        QCOMPARE(w.tools().brush.smoothing.amount, 0.5f);
        QToolButton* options = nullptr;
        for (QToolButton* b : w.findChild<OptionsBar*>()->findChildren<QToolButton*>(QStringLiteral("smoothingOptions")))
            if (b->isVisible()) options = b;
        QVERIFY(options && options->menu());
        const QList<QAction*> acts = options->menu()->actions();
        QCOMPARE(acts.size(), 4);
        QCOMPARE(acts[0]->text(), QStringLiteral("Mode corde tendue"));
        QVERIFY(!acts[0]->isChecked() && acts[1]->isChecked() && !acts[2]->isChecked() && acts[3]->isChecked());

        w.tools().brush.size = 10;
        w.tools().brush.hardness = 1;
        w.tools().foreground = QColor(0, 0, 0);
        const img::Layer& l = s->doc().layer(1);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        // Un trait rapide : le pinceau reste en arrière ; maintenu, il rattrape le pointeur
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(50, 100));
        QTest::qWait(20);
        QTest::mouseMove(canvas, at(350, 100));
        QVERIFY(l.pixels.pixel(345, 100).a == 0);
        QTRY_VERIFY_WITH_TIMEOUT(l.pixels.pixel(345, 100).a == 255, 5000);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(350, 100));
        // Rattrapage à la fin du trait : relâché tout de suite, le trait finit au point relâché
        acts[2]->setChecked(true);
        QVERIFY(w.tools().brush.smoothing.catchUpOnEnd);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(50, 150));
        QTest::qWait(20);
        QTest::mouseMove(canvas, at(350, 150));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(350, 150));
        QVERIFY(l.pixels.pixel(345, 150).a == 255);
        // Corde tendue à 50 % (150 px à 100 %) : un mouvement plus court ne peint pas
        acts[0]->setChecked(true);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(50, 50));
        QTest::mouseMove(canvas, at(150, 50));
        QVERIFY(l.pixels.pixel(100, 50).a == 0);
        QTest::mouseMove(canvas, at(300, 50)); // tendue : le pinceau va jusqu'à 150 px du pointeur
        QVERIFY(l.pixels.pixel(140, 50).a == 255 && l.pixels.pixel(160, 50).a == 0);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(300, 50));
        // La Gomme en mode Pavé ignore le lissage, avec « Effacer de l'historique » aussi (PhotoCraft #28496)
        w.setTool(Tool::Eraser);
        w.tools().eraser.smoothing.enabled = true;
        w.tools().eraser.smoothing.amount = 0.9f;
        for (const bool history : {false, true}) {
            w.tools().eraserMode = EraserMode::Block;
            w.tools().eraseToHistory = history;
            s->doc().layer(1).pixels.fillRect({0, 0, 400, 200}, {0, 0, 0, 255});
            s->commit(QStringLiteral("Noir"));
            QVERIFY(s->setHistorySource(1)); // le calque encore vide
            const int step = s->history().index();
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(50, 100));
            QTest::mouseMove(canvas, at(300, 100));
            QCOMPARE(s->doc().layer(1).pixels.pixel(300, 100).a, 0); // aussitôt sous le pointeur
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(300, 100));
            QCOMPARE(s->history().index(), step + 1);
            s->undo();
        }
        w.tools().eraserMode = EraserMode::Brush;
        w.tools().eraseToHistory = false;
        w.setTool(Tool::Brush);
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    void toolRefusals()
    {
        // Un outil qui ne peut pas peindre le dit en se nommant (PhotoCraft, brush_refusal.rs)
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        Session* s = canvas->session();
        QTRY_VERIFY(canvas->width() > 50);
        s->addLayer();
        const auto press = [&](Tool tool) {
            w.setTool(tool);
            const QPoint at = canvas->fromDoc({100, 50}).toPoint();
            const int step = s->history().index();
            w.statusBar()->clearMessage();
            QTest::mousePress(canvas, Qt::LeftButton, {}, at);
            QString text;
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                text = QStringLiteral("alerte ") + box->text();
                box->accept();
                QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            } else text = w.statusBar()->currentMessage();
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at);
            return s->history().index() == step ? text : QStringLiteral("peint");
        };
        s->setLayerVisible(s->doc().active(), false);
        QCOMPARE(press(Tool::Brush), QStringLiteral("alerte Impossible d'utiliser l'outil Pinceau, car le calque cible est masqué."));
        QCOMPARE(press(Tool::PaintBucket), QStringLiteral("alerte Impossible d'utiliser l'outil Pot de peinture, car le calque cible est masqué."));
        QCOMPARE(press(Tool::Pencil), QStringLiteral("alerte Impossible d'utiliser l'outil Crayon, car le calque cible est masqué."));
        // La Gomme alerte quand l'œil du calque lui-même est éteint (PhotoCraft #28506)
        QCOMPARE(press(Tool::Eraser), QStringLiteral("alerte Impossible d'utiliser l'outil Gomme, car le calque cible est masqué."));
        s->setLayerVisible(s->doc().active(), true);
        s->doc().activeLayer()->locks = img::LockPixels;
        QCOMPARE(press(Tool::Eraser), QStringLiteral("Impossible d'utiliser l'outil Gomme, car le calque est verrouillé."));
        s->doc().activeLayer()->locks = img::LockAll;
        QCOMPARE(press(Tool::Eraser), QStringLiteral("alerte Impossible d'utiliser l'outil Gomme, car le calque est verrouillé."));
        s->doc().activeLayer()->locks = 0;
        s->newGroup(QStringLiteral("Groupe"));
        QVERIFY(s->doc().activeLayer()->group);
        QCOMPARE(press(Tool::Dodge), QStringLiteral("alerte Impossible d'utiliser l'outil Éclaircir, car les pixels d'un groupe ne peuvent pas être modifiés sans fusionner le groupe."));
        QCOMPARE(press(Tool::CloneStamp), QStringLiteral("alerte Impossible d'utiliser l'outil Tampon de clonage, car la source est un groupe."));
        QCOMPARE(press(Tool::ColorReplacement), QStringLiteral("alerte Impossible d'utiliser l'outil Remplacement de couleur, car la cible est un groupe."));
        // Curseur « interdit » sur un groupe, sauf si son masque est la cible ; le Crayon et la Gomme alertent aussi, le
        // Correcteur nomme la source quand il en lit les pixels (PhotoCraft #13090)
        const QString merged = QStringLiteral("alerte Impossible d'utiliser l'outil %1, car les pixels d'un groupe ne peuvent pas être modifiés sans fusionner le groupe.");
        QCOMPARE(press(Tool::Pencil), merged.arg(QStringLiteral("Crayon")));
        QCOMPARE(press(Tool::Eraser), merged.arg(QStringLiteral("Gomme")));
        w.setTool(Tool::Remove);
        w.tools().remove.allLayers = false;
        QVERIFY(press(Tool::Remove).endsWith(QStringLiteral("Le calque cible n'est pas pris en charge. Créez un nouveau calque, sélectionnez Échantillonner tous les calques, puis réessayez.")));
        w.setTool(Tool::Healing);
        w.tools().heal.usePattern = false;
        w.tools().heal.sample = CloneSample::Current;
        w.tools().clone.slot().source.reset();
        QCOMPARE(press(Tool::Healing), merged.arg(QStringLiteral("Pinceau correcteur")));
        w.tools().clone.slot().source = QPointF(10, 10);
        w.tools().clone.slot().owner = s;
        QCOMPARE(press(Tool::Healing), QStringLiteral("alerte Impossible d'utiliser l'outil Pinceau correcteur, car la source est un groupe."));
        w.tools().heal.usePattern = true;
        QCOMPARE(press(Tool::Healing), merged.arg(QStringLiteral("Pinceau correcteur")));
        w.tools().heal.usePattern = false;
        w.tools().clone.slot() = {};
        for (const Tool tool : {Tool::Brush, Tool::Pencil, Tool::Eraser, Tool::CloneStamp, Tool::Healing, Tool::PaintBucket, Tool::RedEye}) {
            w.setTool(tool);
            QCOMPARE(canvas->cursor().shape(), Qt::ForbiddenCursor);
        }
        s->addMask(Session::MaskKind::RevealAll);
        QVERIFY(s->editingMask());
        w.setTool(Tool::Brush);
        QVERIFY(canvas->cursor().shape() != Qt::ForbiddenCursor);
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    void lineAfterUndo()
    {
        // Un pas en arrière dans l'historique défait la ligne du Maj + clic de la Gomme, du Crayon et du Tampon de duplication
        // (PhotoCraft #28495, #33044, #33103, #33271)
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 100, true);
        Session* s = canvas->session();
        QTRY_VERIFY(canvas->width() > 50);
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect(s->doc().bounds(), {200, 40, 30, 255});
        s->commit(QStringLiteral("Remplir"));
        w.setTool(Tool::Eraser);
        w.tools().eraser.size = 20;
        const auto trace = [&](const std::function<bool(int, int)>& painted, const std::function<void()>& between) {
            const int step = s->history().index();
            const auto click = [&](double x, Qt::KeyboardModifiers mods) { QTest::mouseClick(canvas, Qt::LeftButton, mods, canvas->fromDoc({x, 50.75}).toPoint()); };
            click(60.75, {});
            between();
            click(340.75, Qt::ShiftModifier);
            const bool line = painted(200, 50), mark = painted(340, 50);
            s->jumpTo(step);
            return mark ? QString::number(line) : QStringLiteral("rien");
        };
        const auto joins = [&](EraserMode mode, const std::function<void()>& between) {
            w.tools().eraserMode = mode;
            return trace([&](int x, int y) { return s->doc().activeLayer()->pixelAt(x, y).a == 0; }, between);
        };
        QCOMPARE(joins(EraserMode::Block, [] {}), QStringLiteral("1"));
        QCOMPARE(joins(EraserMode::Block, [&] { s->selectAll(); }), QStringLiteral("1"));
        QCOMPARE(joins(EraserMode::Block, [&] { s->undo(); }), QStringLiteral("0"));
        QCOMPARE(joins(EraserMode::Block, [&] { s->undo(); s->redo(); }), QStringLiteral("0"));
        QCOMPARE(joins(EraserMode::Block, [&] { s->selectAll(); s->undo(); s->redo(); }), QStringLiteral("0"));
        for (const EraserMode mode : {EraserMode::Brush, EraserMode::Pencil}) {
            QCOMPARE(joins(mode, [] {}), QStringLiteral("1"));
            QCOMPARE(joins(mode, [&] { s->undo(); }), QStringLiteral("0"));
        }
        w.setTool(Tool::Pencil);
        w.tools().pencil = {.size = 20, .hardness = 1};
        w.tools().foreground = Qt::blue;
        const auto blue = [&](int x, int y) { return s->doc().activeLayer()->pixelAt(x, y).b == 255; };
        QCOMPARE(trace(blue, [] {}), QStringLiteral("1"));
        QCOMPARE(trace(blue, [&] { s->undo(); }), QStringLiteral("0"));
        QCOMPARE(trace(blue, [&] { s->undo(); s->redo(); }), QStringLiteral("0"));
        // Le Tampon lit une bande bleue, 40 px plus haut
        s->doc().activeLayer()->pixels.fillRect({0, 0, 400, 25}, {0, 0, 255, 255});
        s->commit(QStringLiteral("Bande"));
        w.setTool(Tool::CloneStamp);
        CloneSettings& clone = w.tools().clone;
        clone.brush = {.size = 20, .hardness = 1};
        clone.aligned = true;
        const auto sampled = [&](const std::function<void()>& between) {
            clone.slot() = {};
            clone.slot().source = QPointF(60.75, 10.75);
            clone.slot().owner = s;
            return trace(blue, between);
        };
        QCOMPARE(sampled([] {}), QStringLiteral("1"));
        QCOMPARE(sampled([&] { s->undo(); }), QStringLiteral("0"));
        // Le Correcteur aussi (PhotoCraft #33993), avec la source sans correction
        w.setTool(Tool::Healing);
        w.tools().heal.brush = {.size = 20, .hardness = 1};
        w.tools().heal.replace = true;
        w.tools().heal.aligned = true;
        const auto healed = [&](const std::function<void()>& between) {
            w.tools().heal.offset.reset();
            return sampled(between);
        };
        QCOMPARE(healed([] {}), QStringLiteral("1"));
        QCOMPARE(healed([&] { s->undo(); }), QStringLiteral("0"));
        // La Forme d'historique repart de son dernier trait encore en vigueur, pas de celui du Pinceau (PhotoCraft #33985)
        const int red = s->history().index();
        QVERIFY(s->setHistorySource(red));
        s->doc().activeLayer()->pixels.fillRect(s->doc().bounds(), {0, 200, 0, 255});
        s->commit(QStringLiteral("Vert"));
        const int green = s->history().index();
        const auto at = [&](double x, Qt::KeyboardModifiers mods = {}) {
            QTest::mouseClick(canvas, Qt::LeftButton, mods, canvas->fromDoc({x, 50.75}).toPoint());
            QApplication::processEvents();
        };
        const auto back = [&](int x) { return s->doc().activeLayer()->pixelAt(x, 50).g != 200; };
        w.setTool(Tool::HistoryBrush);
        w.tools().historyBrush = {.size = 20, .hardness = 1};
        at(200.75); // reste
        at(380.75); // annulé
        QVERIFY(back(200) && back(380) && s->history().index() == green + 2);
        s->undo();
        at(300.75, Qt::ShiftModifier);
        QVERIFY(back(250) && back(300) && !back(340) && !back(150));
        s->jumpTo(green); // plus aucun trait : un seul tampon
        at(100.75, Qt::ShiftModifier);
        QVERIFY(back(100) && !back(150) && !back(200));
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    void cloneSourceClosed()
    {
        // Fermer le document d'une source de duplication remet cette source à neuf, transformation comprise (PhotoCraft #27622)
        MainWindow w;
        CanvasWidget* a = w.newDocument(40, 30, true);
        CanvasWidget* b = w.newDocument(40, 30, true);
        CloneSettings& clone = w.tools().clone;
        for (size_t i = 0; i < 2; ++i) {
            clone.sources[i].source = QPointF(5, 5);
            clone.sources[i].owner = (i == 0 ? a : b)->session();
            clone.sources[i].rotation = 30;
        }
        QVERIFY(w.closeDocumentView(a));
        QVERIFY(!clone.sources[0].source && !clone.sources[0].owner);
        QCOMPARE(clone.sources[0].rotation, 0.0);
        QVERIFY(clone.sources[1].source && clone.sources[1].owner == b->session());
        QCOMPARE(clone.sources[1].rotation, 30.0);
    }

    void channelLimit()
    {
        // Au plus 56 couches dans un document, couleurs et mode Masque compris (PhotoCraft #29077)
        img::Document doc(8, 8);
        doc.addLayer("Calque");
        doc.layer(0).pixels.fillRect({0, 0, 4, 8}, {200, 40, 30, 255});
        for (int i = 0; i < 52; ++i) doc.channels.push_back({"c" + std::to_string(i), img::LayerMask(0)});
        Session s(std::move(doc), QStringLiteral("Nouveau"));
        QSignalSpy refused(&s, &Session::refused);
        s.selectAll();
        QVERIFY(s.newChannel(QString())); // la 56e
        QCOMPARE(int(s.doc().channels.size()), 53);
        const int step = s.history().index();
        QVERIFY(!s.newChannel(QString()) && !s.newSpotChannel({}) && !s.saveSelection(-1, QString(), img::Mask::Op::Replace));
        QVERIFY(!s.duplicateChannel(0, QStringLiteral("copie")));
        s.toggleQuickMask();
        QVERIFY(!s.inQuickMask());
        QCOMPARE(int(refused.size()), 5);
        QCOMPARE(refused[0][0].toString(), QStringLiteral("Le document a déjà le maximum de 56 couches."));
        QCOMPARE(s.history().index(), step);
        QVERIFY(s.saveSelection(0, QString(), img::Mask::Op::Replace)); // dans une couche présente
        QVERIFY(!s.admitMode(img::ColorMode::Cmyk));
        QVERIFY(s.admitMode(img::ColorMode::Lab) && s.admitMode(img::ColorMode::Grayscale) && s.admitMode(img::ColorMode::Multichannel));
        // Le PSD les garde toutes, la transparence de l'image fusionnée en plus
        const img::Document back = [&] {
            std::string error;
            img::Document read;
            const auto bytes = img::writePsd(s.doc(), error);
            img::readPsd(bytes, read, error);
            return read;
        }();
        QCOMPARE(int(back.channels.size()), 53);
        QCOMPARE(back.channels[52].name, s.doc().channels[52].name);
    }

    void pasteIntoChannel()
    {
        // Coller dans une couche alpha : la luminosité s'y pose, et les pixels collés restent sélectionnés (PhotoCraft #29072)
        img::Document doc(40, 30);
        doc.addLayer("Calque");
        doc.channels.push_back({"Alpha 1", img::LayerMask(0)});
        doc.channels.push_back({"Encre", img::LayerMask(0)});
        doc.channels[1].spot = true;
        Session s(std::move(doc), QStringLiteral("Nouveau"));
        QImage image(10, 10, QImage::Format_RGBA8888_Premultiplied);
        image.fill(Qt::transparent);
        for (int y = 0; y < 10; ++y)
            for (int x = 2; x < 10; ++x) image.setPixelColor(x, y, x < 6 ? QColor(255, 255, 255) : QColor(255, 255, 255, 128));
        Session::PastePlacement at;
        at.origin = QPoint(5, 5);
        at.inPlace = true;
        s.selectChannel(img::alphaBase(s.doc()), false);
        s.pasteImage(image, at);
        QCOMPARE(s.doc().layerCount(), 1);
        const auto value = [&](int k, int x) { return int(s.doc().channels[size_t(k)].plane.value(x, 8)); };
        QCOMPARE(value(0, 6), 0);
        QCOMPARE(value(0, 8), 255);
        QCOMPARE(value(0, 12), 128);
        QCOMPARE(int(s.doc().selection().at(6, 8)), 0);
        QCOMPARE(int(s.doc().selection().at(8, 8)), 255);
        QCOMPARE(int(s.doc().selection().at(12, 8)), 128);
        // Coller dedans cache des pixels sans les ôter de la sélection
        s.undo();
        s.selectMask(img::Mask::rect(40, 30, {0, 0, 9, 30}), QStringLiteral("Sélection"));
        s.pasteImage(image, at, 1);
        QCOMPARE(value(0, 8), 255);
        QCOMPARE(value(0, 10), 0);
        QCOMPARE(int(s.doc().selection().at(10, 8)), 255);
        // Un ton direct garde de l'encre : le noir en met
        s.selectChannel(img::alphaBase(s.doc()) + 1, false);
        image.fill(Qt::black);
        s.pasteImage(image, at);
        QCOMPARE(value(1, 8), 255);
    }

    void maskLockAll()
    {
        // « Tout verrouiller » garde aussi le masque, le verrou des pixels non ; un masque va à tous les calques choisis (PhotoCraft)
        img::Document doc(40, 30);
        for (const char* name : {"A", "B"}) {
            doc.addLayer(name);
            doc.layer(doc.active()).pixels.fillRect({0, 0, 40, 30}, {200, 40, 90, 255});
        }
        Session s(std::move(doc), QStringLiteral("Nouveau"));
        QVERIFY(s.addMask(Session::MaskKind::RevealAll));
        s.setEditingMask(true);
        s.selectMask(img::Mask::rect(40, 30, {2, 2, 20, 15}), QStringLiteral("Sélection"));
        const int at = s.doc().active();
        s.setLayerLocks(at, img::LockPixels);
        QVERIFY(!s.targetLocked());
        s.setLayerLocks(at, img::LockAll);
        QVERIFY(s.targetLocked() && s.maskLocked());
        const int step = s.history().index();
        QImage image(10, 10, QImage::Format_RGBA8888_Premultiplied);
        image.fill(Qt::black);
        s.pasteImage(image, QPoint(5, 5));
        QVERIFY(!s.fill({0, 0, 0, 255}, {}, QStringLiteral("Remplir")));
        QVERIFY(!s.clearSelected(QStringLiteral("Effacer"), {0, 0, 0, 255}));
        s.deleteMask();
        s.resetMask();
        s.applyMask();
        QCOMPARE(s.history().index(), step);
        QCOMPARE(s.doc().layerCount(), 2);
        QCOMPARE(int(s.doc().layer(at).mask->value(8, 8)), 255);
        s.setLayerLocks(at, 0);
        s.pasteImage(image, QPoint(5, 5));
        QCOMPARE(int(s.doc().layer(at).mask->value(8, 8)), 0);
        s.deleteMask();
        // Les deux calques choisis reçoivent le masque, en une étape ; l'un verrouillé, aucun
        s.doc().setActive(0);
        s.doc().setLayerSelected(1, true);
        QCOMPARE(int(s.doc().selectedLayers().size()), 2);
        s.setLayerLocks(0, img::LockAll);
        QVERIFY(s.maskTargets().empty() && !s.addMask(Session::MaskKind::HideAll));
        s.setLayerLocks(0, 0);
        const int before = s.history().index();
        QVERIFY(s.addMask(Session::MaskKind::HideAll));
        QCOMPARE(s.history().index(), before + 1);
        QVERIFY(s.doc().layer(0).mask && s.doc().layer(1).mask);
        // Coller dedans à côté d'un calque d'un groupe tout verrouillé : refusé avant de coller
        s.undo();
        s.doc().setActive(1);
        s.doc().layer(1).groupLocks = img::LockAll;
        s.selectMask(img::Mask::rect(40, 30, {2, 2, 20, 15}), QStringLiteral("Sélection"));
        s.doc().layer(1).groupLocks = img::LockAll;
        QSignalSpy refused(&s, &Session::refused);
        s.pasteImage(image, Session::PastePlacement{{}, QPoint(5, 5), false, true}, 1);
        QCOMPARE(int(refused.size()), 1);
        QCOMPARE(s.doc().layerCount(), 2);
    }

    // Masques composés : ajouter, choisir, peindre, régler, ordonner et retirer un masque de plus, en 8, 16 et 32 bits
    void composedMaskCommands()
    {
        for (const img::SampleType depth : {img::SampleType::U8, img::SampleType::U16, img::SampleType::F32}) {
            MainWindow w;
            CanvasWidget* canvas = w.newDocument(60, 40, false);
            Session* s = canvas->session();
            if (depth != img::SampleType::U8) w.command(depth == img::SampleType::U16 ? QStringLiteral("image.mode.bits16") : QStringLiteral("image.mode.bits32"))->trigger();
            QCOMPARE(s->doc().color.format.sample, depth);
            QVERIFY(s->fill({255, 0, 0, 255}, {}, QStringLiteral("Remplir")));
            const auto alpha = [](const img::Document& d, int x, int y) {
                float px[4];
                d.compositeNative({x, y, 1, 1}, px);
                return px[3];
            };
            const float eps = depth == img::SampleType::U8 ? .0021f : depth == img::SampleType::U16 ? 4e-5f : 1e-6f;
            const auto shows = [&](int x, int y, double want) {
                const float got = alpha(s->doc(), x, y);
                return std::abs(got - want) < eps || (qWarning("%d, %d : %f au lieu de %f", x, y, double(got), want), false);
            };
            const auto count = [&] { return s->hasMask() ? s->doc().activeLayer()->mask->count() : 0; };
            const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
            const auto select = [&](img::Rect r) { s->selectMask(img::Mask::rect(60, 40, r), QStringLiteral("Sélection")); };
            const auto grey = [&](float v) { // une valeur que 8 bits n'ont pas
                std::vector<float> row(20 * 40, v);
                img::writeCoverage(s->paintTarget()->pixels, depth, {20, 0, 20, 40}, row.data());
                s->commit(QStringLiteral("Gris"));
            };
            QVERIFY(!s->canAddExtraMask() && !s->addExtraMask()); // il faut un premier masque
            select({0, 0, 40, 40});
            QVERIFY(s->addMask(Session::MaskKind::RevealSelection));
            select({20, 0, 40, 40});
            QVERIFY(s->addExtraMask());
            QCOMPARE(count(), 2);
            QCOMPARE(label(), QStringLiteral("Ajouter un masque de plus"));
            QVERIFY(!s->doc().hasSelection() && s->editingMask());
            QCOMPARE(s->doc().chosenMaskIndex(), 1);
            QCOMPARE(static_cast<const img::Plane*>(s->paintTarget()), static_cast<const img::Plane*>(&s->doc().activeLayer()->mask->at(1)));
            QVERIFY(shows(10, 5, 0) && shows(30, 5, 1) && shows(50, 5, 0)); // croiser
            // Peindre dans le masque choisi laisse l'autre tel quel
            const float v = 300 / 1024.f;
            const double g = depth == img::SampleType::U8 ? std::round(v * 255) / 255 : v;
            grey(v);
            QVERIFY(shows(30, 5, g));
            QVERIFY(s->doc().activeLayer()->mask->value(30, 5) == 255);
            // Le choix n'est pas une étape, et l'annulation le garde
            const int step = s->history().index(), states = s->history().count();
            s->chooseMask(0);
            QCOMPARE(s->doc().chosenMaskIndex(), 0);
            QCOMPARE(static_cast<const img::Plane*>(s->paintTarget()), static_cast<const img::Plane*>(&*s->doc().activeLayer()->mask));
            QVERIFY(s->history().index() == step && s->history().count() == states);
            s->chooseMask(1);
            // Opérations : le premier masque montre 0 à 40, le second g de 20 à 40 et 1 de 40 à 60
            QVERIFY(s->setMaskOp(img::MaskOp::Add));
            QVERIFY(shows(10, 5, 1) && shows(30, 5, 1) && shows(50, 5, 1));
            QVERIFY(s->setMaskOp(img::MaskOp::Subtract));
            QVERIFY(shows(10, 5, 1) && shows(30, 5, 1 - g) && shows(50, 5, 0));
            QVERIFY(s->setMaskOp(img::MaskOp::Exclude));
            QVERIFY(shows(10, 5, 1) && shows(30, 5, 1 - g) && shows(50, 5, 1));
            QVERIFY(!s->setMaskOp(img::MaskOp::Exclude)); // rien ne change : pas d'étape
            s->undo();
            QCOMPARE(int(s->chosenMask()->op), int(img::MaskOp::Subtract));
            QCOMPARE(s->doc().chosenMaskIndex(), 1);
            QVERIFY(s->setMaskInverted(true)); // soustraire l'inverse : a b
            QVERIFY(shows(10, 5, 0) && shows(30, 5, g) && shows(50, 5, 0));
            // Densité du seul masque choisi : 1 - 1/2 (1 - (1 - g))
            QVERIFY(s->setMaskProperties(.5f, 0, true));
            QVERIFY(shows(30, 5, .5 * g) && shows(10, 5, 0));
            QCOMPARE(s->doc().activeLayer()->mask->density, 1.f);
            s->undo();
            // L'ordre compte : le second d'abord, puis soustraire... le premier croise
            QVERIFY(s->canMoveMask(-1) && !s->canMoveMask(1) && s->moveMask(-1));
            QCOMPARE(s->doc().chosenMaskIndex(), 0);
            QVERIFY(s->chosenMask()->inverted && shows(30, 5, g) && shows(50, 5, 0));
            s->undo();
            QCOMPARE(s->doc().chosenMaskIndex(), 1);
            QVERIFY(s->renameMask(QStringLiteral(" Ciel ")));
            QCOMPARE(Session::maskName(*s->chosenMask(), 1), QStringLiteral("Ciel"));
            QCOMPARE(Session::maskName(*s->doc().activeLayer()->mask, 0), QStringLiteral("Masque 1"));
            // Désactivé : ignoré ; de même par son rang
            s->setMaskEnabled(false);
            QVERIFY(shows(10, 5, 1) && shows(30, 5, 1) && shows(50, 5, 0));
            s->setMaskEnabled(true, s->doc().active(), 1);
            QVERIFY(shows(30, 5, g));
            s->setMaskLinked(false);
            QVERIFY(!s->chosenMask()->linked && s->doc().activeLayer()->mask->linked);
            // Sélection d'après un masque, inversion comprise, ou d'après le résultat
            s->selectFromLayer(s->doc().active(), true);
            QCOMPARE(int(s->doc().selection().at(50, 5)), 0);
            QCOMPARE(int(s->doc().selection().at(10, 5)), 255);
            s->selectFromLayer(s->doc().active(), true, img::Mask::Op::Replace, 0);
            QCOMPARE(int(s->doc().selection().at(30, 5)), 255);
            s->selectFromLayer(s->doc().active(), true, img::Mask::Op::Replace, Session::kAllMasks);
            QCOMPARE(int(s->doc().selection().at(30, 5)), int(std::lround(g * 255)));
            QCOMPARE(int(s->doc().selection().at(10, 5)), 0);
            s->deselect();
            // La couche du masque dupliquée : ce que fait ce masque, sans la liste
            const auto channel = s->channelCopy(Session::kMaskChannel, QStringLiteral("Copie"), false);
            QVERIFY(channel && channel->plane.more.empty() && !channel->plane.inverted && channel->plane.op == img::MaskOp::Intersect);
            QCOMPARE(int(channel->plane.value(50, 5)), 0);
            // Forme d'historique : le même masque dans l'état source
            QVERIFY(s->setHistorySource(s->history().index()));
            QVERIFY(s->fill({255, 255, 255, 255}, {}, QStringLiteral("Remplir")));
            QVERIFY(shows(30, 5, 1)); // inversé et soustrait : son blanc laisse le premier masque tel quel
            QVERIFY(s->fadeable().has_value());
            QCOMPARE(s->fillHistory({}, QStringLiteral("Historique")), QString());
            QVERIFY(shows(30, 5, g));

            // Objet dynamique : les masques vont dans son contenu ou restent au calque, au même aspect
            w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
            QVERIFY(s->doc().activeLayer()->smart);
            QVERIFY(shows(30, 5, g) && shows(10, 5, 0) && shows(50, 5, 0));
            s->undo();
            // Dupliquer le calque, le recevoir dans un document d'une autre profondeur, le convertir : tous les masques suivent
            const img::Document before = s->doc();
            QVERIFY(s->duplicateLayer());
            QVERIFY(count() == 2 && s->doc().activeLayer()->mask->at(1).name == "Ciel" && s->doc().activeLayer()->mask->at(1).op == img::MaskOp::Subtract);
            s->undo();
            {
                CanvasWidget* other = w.newDocument(60, 40, false);
                Session* o = other->session();
                w.command(depth == img::SampleType::U16 ? QStringLiteral("image.mode.bits32") : QStringLiteral("image.mode.bits16"))->trigger();
                QVERIFY(o->receiveLayers(before, QStringLiteral("Dupliquer")));
                const img::Layer& got = *o->doc().activeLayer();
                QVERIFY(got.mask && got.mask->count() == 2 && got.mask->at(1).inverted && !got.mask->at(1).linked);
                QVERIFY(got.mask->at(1).pixels.color() == img::coverageColor(o->doc().color.format.sample));
                QVERIFY(std::abs(alpha(o->doc(), 30, 5) - g) < std::max(eps, 4e-5f));
            }
            // Appliquer : le résultat de tous, puis plus aucun masque
            s->applyMask();
            QVERIFY(!s->hasMask() && shows(10, 5, 0) && shows(30, 5, g) && shows(50, 5, 0));
            s->undo();
            QCOMPARE(count(), 2);
            // Fusionner avec le calque du dessous : le même aspect
            s->doc().addLayer("dessus");
            s->doc().activeLayer()->mask = before.activeLayer()->mask;
            s->doc().activeLayer()->pixels = before.activeLayer()->pixels;
            s->doc().layer(0).mask.reset();
            s->doc().layer(0).pixels.clear();
            s->commit(QStringLiteral("Deux calques"));
            s->mergeDown();
            QVERIFY(s->doc().layerCount() == 1 && !s->hasMask() && shows(30, 5, g) && shows(50, 5, 0));
            s->undo();
            // Tout verrouiller garde les masques
            const int at = s->doc().active(), kept = s->history().index();
            s->setLayerLocks(at, img::LockAll);
            const int locked = s->history().index();
            QVERIFY(!s->canAddExtraMask() && !s->addExtraMask() && !s->setMaskOp(img::MaskOp::Add) && !s->setMaskInverted(false) && !s->moveMask(-1) &&
                    !s->renameMask(QStringLiteral("x")) && !s->setMaskProperties(.2f, 0, true));
            s->deleteMask();
            QCOMPARE(s->history().index(), locked);
            QCOMPARE(count(), 2);
            s->setLayerLocks(at, 0);
            QVERIFY(kept <= locked);
            // Supprimer le premier : le second prend sa place ; puis le dernier
            s->chooseMask(0);
            s->deleteMask();
            QVERIFY(count() == 1 && s->editingMask() && s->chosenMask()->name == "Ciel" && shows(30, 5, g) && shows(50, 5, 1));
            s->deleteMask();
            QVERIFY(!s->hasMask() && !s->editingMask() && shows(10, 5, 1));
        }
    }

    // Masques composés dans les panneaux Calques et Propriétés, et dans le menu
    void composedMaskPanels()
    {
        QSettings().remove(QStringLiteral("layers/thumbnailSize"));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        Session* s = canvas->session();
        s->addLayer();
        QVERIFY(s->fill({255, 0, 0, 255}, {}, QStringLiteral("Remplir")));
        auto* panel = w.findChild<LayersPanel*>();
        auto* list = panel->findChild<QListWidget*>();
        auto* another = w.command(QStringLiteral("layer.layerMask.addAnother"));
        QCOMPARE(another->text(), QStringLiteral("Ajouter un masque de plus"));
        QTRY_COMPARE(list->count(), 2);
        QVERIFY(!another->isEnabled());
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        QTRY_VERIFY(another->isEnabled());
        s->selectMask(img::Mask::rect(300, 200, {0, 0, 150, 200}), QStringLiteral("Sélection"));
        another->trigger();
        another->trigger();
        // Le calque, une ligne par masque après le premier, puis l'arrière-plan
        QTRY_COMPARE(list->count(), 4);
        QCOMPARE(list->item(1)->text(), QStringLiteral("Masque 2"));
        QCOMPARE(list->item(2)->text(), QStringLiteral("Masque 3"));
        QCOMPARE(list->item(1)->toolTip(), QStringLiteral("Masque 2 (Croiser)"));
        QCOMPARE(s->doc().chosenMaskIndex(), 2);
        const int first = list->sizeHintForRow(0);
        const auto rect = [&](int row) { return list->visualItemRect(list->item(row)); };
        const auto thumb = [&](int row) { return QPoint(rect(row).left() + 65, rect(row).center().y()); };
        const int step = s->history().index();
        // Clic : le masque de la ligne est choisi, sans étape d'historique ; le premier par sa vignette
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, thumb(1));
        QTRY_COMPARE(s->doc().chosenMaskIndex(), 1);
        QVERIFY(s->editingMask());
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(rect(0).left() + 58 + 56, rect(0).center().y()));
        QTRY_COMPARE(s->doc().chosenMaskIndex(), 0);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(rect(2).center().x(), rect(2).center().y())); // le nom aussi
        QTRY_COMPARE(s->doc().chosenMaskIndex(), 2);
        QCOMPARE(s->history().index(), step);
        // Œil, Maj + clic et chaînon : sur le masque de la ligne, qui n'a pas à être choisi
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(rect(1).left() + 8, rect(1).center().y()));
        QTRY_VERIFY(!s->doc().activeLayer()->mask->at(1).enabled);
        QCOMPARE(s->render().pixelColor(250, 100), QColor(255, 0, 0));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::ShiftModifier, thumb(1));
        QTRY_VERIFY(s->doc().activeLayer()->mask->at(1).enabled);
        QCOMPARE(s->render().pixelColor(250, 100), QColor(255, 255, 255));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(rect(1).right() - 13, rect(1).center().y()));
        QTRY_VERIFY(!s->doc().activeLayer()->mask->at(1).linked);
        QVERIFY(s->doc().activeLayer()->mask->linked && s->doc().activeLayer()->mask->at(2).linked);
        // Ctrl + clic : sélection d'après ce masque
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::ControlModifier, thumb(1));
        QTRY_VERIFY(s->doc().hasSelection());
        QCOMPARE(toQRect(s->doc().selection().bounds()), QRect(0, 0, 150, 200));
        s->deselect();
        // Alt + clic : ce masque seul à l'écran ; sur un autre masque, la vue passe à lui
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::AltModifier, thumb(1));
        QTRY_COMPARE(s->maskView(), 1);
        QCOMPARE(s->doc().chosenMaskIndex(), 1);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::AltModifier, thumb(2));
        QTRY_COMPARE(s->doc().chosenMaskIndex(), 2);
        QCOMPARE(s->maskView(), 1);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::AltModifier, thumb(2));
        QTRY_COMPARE(s->maskView(), 0);
        QTest::keyRelease(list, Qt::Key_Alt);

        // Propriétés : la liste, l'opération, l'inversion, l'ordre
        s->chooseMask(1);
        const auto find = [&](const char* name) { return w.findChild<QWidget*>(QLatin1String(name)); };
        QTRY_VERIFY(find("maskList") && w.findChild<QListWidget*>(QStringLiteral("maskList"))->currentRow() == 1);
        QCOMPARE(w.findChild<QListWidget*>(QStringLiteral("maskList"))->count(), 3);
        auto* ops = w.findChild<QComboBox*>(QStringLiteral("maskOp"));
        QVERIFY(ops && ops->currentText() == QStringLiteral("Croiser"));
        ops->setCurrentIndex(1);
        emit ops->activated(1);
        QTRY_COMPARE(int(s->chosenMask()->op), int(img::MaskOp::Subtract));
        QCOMPARE(s->render().pixelColor(50, 100), QColor(255, 255, 255));
        QCOMPARE(s->render().pixelColor(250, 100), QColor(255, 0, 0));
        QTRY_COMPARE(list->item(1)->toolTip(), QStringLiteral("Masque 2 (Soustraire)"));
        QTest::mouseClick(find("maskInverted"), Qt::LeftButton);
        QTRY_VERIFY(s->chosenMask()->inverted);
        QCOMPARE(s->render().pixelColor(50, 100), QColor(255, 0, 0));
        QTRY_VERIFY(find("maskInverted") && qobject_cast<QToolButton*>(find("maskInverted"))->isChecked());
        QTest::mouseClick(find("maskDown"), Qt::LeftButton);
        QTRY_COMPARE(s->doc().chosenMaskIndex(), 2);
        QTRY_VERIFY(find("maskDown") && !find("maskDown")->isEnabled() && find("maskUp")->isEnabled());
        QTest::mouseClick(find("maskUp"), Qt::LeftButton);
        QTRY_COMPARE(s->doc().chosenMaskIndex(), 1);
        // La liste choisit et désactive
        QTRY_COMPARE(w.findChild<QListWidget*>(QStringLiteral("maskList"))->currentRow(), 1);
        w.findChild<QListWidget*>(QStringLiteral("maskList"))->setCurrentRow(0);
        QTRY_COMPARE(s->doc().chosenMaskIndex(), 0);
        QTRY_COMPARE(w.findChild<QListWidget*>(QStringLiteral("maskList"))->currentRow(), 0);
        w.findChild<QListWidget*>(QStringLiteral("maskList"))->item(1)->setCheckState(Qt::Unchecked);
        QTRY_VERIFY(!s->doc().activeLayer()->mask->at(1).enabled);
        s->undo();

        // Menu contextuel d'un masque
        s->chooseMask(1);
        const auto item = [&](const QString& label) {
            for (const auto& one : w.layerContextItems(s->doc().active(), int(LayersPanel::MenuPart::Mask)))
                if (one.label == label) return one;
            return MainWindow::ContextItem{};
        };
        QVERIFY(item(QStringLiteral("Soustraire")).checked == 1 && item(QStringLiteral("Croiser")).checked == 0);
        QVERIFY(item(QStringLiteral("Inverser le masque de fusion")).checked == 1);
        item(QStringLiteral("Exclure")).run();
        QCOMPARE(int(s->chosenMask()->op), int(img::MaskOp::Exclude));
        item(QStringLiteral("Monter le masque")).run();
        QCOMPARE(s->doc().chosenMaskIndex(), 0);
        QVERIFY(!item(QStringLiteral("Monter le masque")).enabled && item(QStringLiteral("Descendre le masque")).enabled);
        s->undo();
        s->undo();
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            QTest::qWait(150);
            w.grab().save(shots + QStringLiteral("/masques.png"));
        }
        // Beaucoup de masques : les lignes gardent leur hauteur, celle du calque aussi, et le triangle les replie
        for (int k = 0; k < 20; ++k) QVERIFY(s->addExtraMask());
        QTRY_COMPARE(list->count(), 24);
        QVERIFY(list->sizeHintForRow(0) == first && list->sizeHintForRow(5) == 30);
        QVERIFY(w.findChild<QListWidget*>(QStringLiteral("maskList"))->height() < 160);
        if (!shots.isEmpty()) {
            QTest::qWait(150);
            w.grab().save(shots + QStringLiteral("/masques-nombreux.png"));
        }
        list->scrollToTop();
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(rect(0).right() - 22 - 12, rect(0).center().y()));
        QTRY_COMPARE(list->count(), 2);
        // Supprimer retire le masque choisi ; un calque de réglage et un groupe ont les mêmes lignes
        w.command(QStringLiteral("layer.layerMask.delete"))->trigger();
        QCOMPARE(s->doc().activeLayer()->mask->count(), 22);
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
        QVERIFY(s->addExtraMask());
        QTRY_COMPARE(list->item(1)->text(), QStringLiteral("Masque 2"));
        s->newGroup(QStringLiteral("Groupe"));
        QVERIFY(s->addMask(Session::MaskKind::HideAll) && s->addExtraMask() && s->setMaskOp(img::MaskOp::Add));
        QTRY_COMPARE(list->item(1)->toolTip(), QStringLiteral("Masque 2 (Ajouter)"));
    }

    // Un trait dans un masque composé : la même image que recomposée en entier, et seule la zone peinte est annoncée
    void composedMaskStroke()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(600, 400, false);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        QVERIFY(s->fill({255, 0, 0, 255}, {}, QStringLiteral("Remplir")));
        QVERIFY(s->addMask(Session::MaskKind::RevealAll) && s->addExtraMask() && s->addExtraMask());
        QVERIFY(s->setMaskOp(img::MaskOp::Subtract) && s->setMaskInverted(true));
        s->chooseMask(1);
        QVERIFY(s->setMaskProperties(.75f, 0, true));
        w.tools().foreground = Qt::black;
        w.tools().brush.size = 20;
        w.tools().brush.hardness = 1;
        w.tools().brush.smoothing.amount = 0; // trait exact : les événements du test arrivent sans délai
        w.setTool(Tool::Brush);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        for (const int k : {1, 2, 0}) {
            s->chooseMask(k);
            QSignalSpy changed(s, &Session::pixelsChanged);
            const int y = 100 + 80 * k;
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(100, y));
            QTest::mouseMove(canvas, at(130, y));
            QTest::mouseMove(canvas, at(160, y));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(160, y));
            const auto zone = [&] {
                QRect all;
                for (const auto& one : changed) all |= one.at(0).toRect();
                return all;
            };
            QTRY_VERIFY(zone().contains(130, y));
            const QRect all = zone();
            QVERIFY2(all.width() < 200 && all.height() < 80, qPrintable(QStringLiteral("%1, %2 : %3 × %4").arg(all.x()).arg(all.y()).arg(all.width()).arg(all.height())));
            QCOMPARE(int(s->chosenMask()->value(130, y)), 0);
        }
        // Le masque 1 a une densité de 75 % : 1 - 0,75 ; le masque 2, inversé et soustrait, cache là où il est noir
        const auto shown = [&](int x, int y) { return s->render().pixelColor(x, y).alpha(); };
        QCOMPARE(shown(130, 180), 64);
        QCOMPARE(shown(130, 260), 0);
        QCOMPARE(shown(130, 100), 0);
        QCOMPARE(shown(300, 300), 255);
        img::Document fresh(600, 400);
        fresh.restore(std::vector<img::Layer>(s->doc().layers().begin(), s->doc().layers().end()), 0);
        std::vector<uint8_t> a(600 * 400 * 4), b(a.size());
        s->doc().composite({0, 0, 600, 400}, a.data(), 600 * 4);
        fresh.composite({0, 0, 600, 400}, b.data(), 600 * 4);
        QVERIFY(a == b);
    }

    // Masques dynamiques : les commandes de la session, aux trois profondeurs
    void dynamicMaskCommands()
    {
        using Kind = img::DynamicMask::Kind;
        using Source = img::DynamicMask::Source;
        for (const img::SampleType depth : {img::SampleType::U8, img::SampleType::U16, img::SampleType::F32}) {
            MainWindow w;
            CanvasWidget* canvas = w.newDocument(60, 40, false);
            Session* s = canvas->session();
            if (depth != img::SampleType::U8) w.command(depth == img::SampleType::U16 ? QStringLiteral("image.mode.bits16") : QStringLiteral("image.mode.bits32"))->trigger();
            QCOMPARE(s->doc().color.format.sample, depth);
            QVERIFY(s->fill({255, 0, 0, 255}, {}, QStringLiteral("Rouge")));
            const auto select = [&](img::Rect r) { s->selectMask(img::Mask::rect(60, 40, r), QStringLiteral("Sélection")); };
            select({30, 0, 30, 40});
            QVERIFY(s->fill({255, 255, 255, 255}, {}, QStringLiteral("Blanc")));
            s->deselect();
            const float eps = depth == img::SampleType::U8 ? .0021f : 1e-4f;
            const auto value = [&](int x, int y) {
                float v = -1;
                const img::LayerMask& m = *s->chosenMask();
                img::readCoverage(m.pixels, x - m.x, y - m.y, 1, &v);
                return v;
            };
            const auto is = [&](int x, int y, double want) {
                const float got = value(x, y);
                return std::abs(got - want) < eps || (qWarning("%d, %d : %f au lieu de %f", x, y, double(got), want), false);
            };
            const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
            const auto settled = [&] { return img::staleDynamicMasks(s->doc()).which.empty(); };

            // Ajouter : le premier masque, choisi, calculé d'après le calque ; une étape
            auto* add = w.command(QStringLiteral("layer.layerMask.dynamicLuminosity"));
            auto* paint = w.command(QStringLiteral("layer.layerMask.paintDynamic"));
            QTRY_VERIFY(add->isEnabled() && !paint->isEnabled());
            const int step = s->history().index();
            add->trigger();
            QVERIFY(s->hasMask() && s->editingDynamicMask() && s->history().index() == step + 1);
            QCOMPARE(label(), QStringLiteral("Masque dynamique : Luminosité"));
            QVERIFY(is(5, 5, .3) && is(45, 5, 1) && settled());
            QCOMPARE(Session::maskName(*s->chosenMask(), 0), QStringLiteral("Luminosité"));
            QVERIFY(paint->isEnabled());
            QVERIFY(s->chosenMask()->dynamic->source == Source::Own && s->chosenMask()->linked);
            // Rien ne le peint, et le collage fait un calque
            QVERIFY(s->targetLocked() && !s->canAdjust() && !s->fill({0, 0, 0, 255}, {}, QStringLiteral("Remplir")));
            const uint64_t kept = s->chosenMask()->pixels.revision();
            QImage pasted(10, 10, QImage::Format_ARGB32_Premultiplied);
            pasted.fill(Qt::blue);
            s->pasteImage(pasted, QPoint(0, 0));
            QVERIFY(s->doc().layerCount() == 2 && s->doc().layer(0).mask->pixels.revision() == kept);
            s->undo();
            // Une courbe : aperçu sans étape, puis une seule
            img::DynamicMask d = *s->chosenMask()->dynamic;
            d.curve = {{0.f, 1.f}, {1.f, 0.f}};
            const int before = s->history().index();
            QCOMPARE(s->setDynamicMask(d, false), QString());
            QVERIFY(is(5, 5, .7) && is(45, 5, 0) && s->history().index() == before);
            s->commitMaskEdit();
            QVERIFY(s->history().index() == before + 1 && label() == QStringLiteral("Modifier le masque de fusion"));
            s->undo();
            QVERIFY(is(5, 5, .3) && s->chosenMask()->dynamic->curve.empty());
            s->redo();
            QVERIFY(is(5, 5, .7) && settled());
            s->undo();
            // La source change : le masque la suit dans la même étape, et l'annuler le rend
            s->setEditingMask(false);
            select({0, 0, 10, 40});
            QVERIFY(s->fill({0, 0, 0, 255}, {}, QStringLiteral("Noir")));
            s->deselect();
            QVERIFY(is(5, 5, 0) && is(15, 5, .3) && settled());
            s->undo(), s->undo(), s->undo();
            QVERIFY(is(5, 5, .3) && settled());
            // Composé avec un masque peint : croiser, soustraire, densité, inversion
            QVERIFY(s->addDynamicMask(Kind::Hue));
            QVERIFY(s->doc().activeLayer()->mask->count() == 2 && s->doc().chosenMaskIndex() == 1 && is(5, 5, 1) && is(45, 5, 0));
            const auto alpha = [&](int x) {
                float px[4];
                s->doc().compositeNative({x, 5, 1, 1}, px);
                return px[3];
            };
            QVERIFY(std::abs(alpha(5) - .3f) < eps && alpha(45) == 0);
            QVERIFY(s->setMaskOp(img::MaskOp::Subtract));
            QVERIFY(alpha(5) == 0 && std::abs(alpha(45) - 1) < eps);
            QVERIFY(s->setMaskInverted(true) && s->setMaskProperties(.5f, 0, true) && s->moveMask(-1));
            QVERIFY(s->chosenMask()->dynamic && s->chosenMask()->dynamic->kind == Kind::Hue && settled());
            QVERIFY(s->moveMask(1));
            // Déplacer le calque : le masque le suit et reste à jour
            s->setEditingMask(false);
            s->moveActiveLayerBy(-10, 0);
            s->commitMove(QStringLiteral("Déplacer"));
            QVERIFY(settled() && is(15, 5, 1) && is(25, 5, 0) && is(55, 5, 0));
            s->undo();
            // Converti : les mêmes valeurs, qui ne suivent plus
            s->chooseMask(1);
            const float was = value(5, 5);
            QVERIFY(s->paintDynamicMask() && !s->chosenMask()->dynamic && !s->targetLocked() && value(5, 5) == was);
            QCOMPARE(label(), QStringLiteral("Convertir en masque peint"));
            s->undo();
            QVERIFY(s->editingDynamicMask());
            // Réinitialiser le rend blanc, donc peint
            s->resetMask();
            QVERIFY(!s->chosenMask()->dynamic && is(45, 5, 1));
            s->undo();

            // Un calque de réglage lit ce qui est dessous ; un masque délié, choisi, ne se déplace pas seul
            const int under = s->doc().active();
            s->doc().layer(under).mask.reset();
            s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
            s->deleteMask();
            QVERIFY(s->addDynamicMask(Kind::Luminosity) && s->chosenMask()->dynamic->source == Source::Below && !s->chosenMask()->linked);
            QVERIFY(is(5, 5, .3) && is(45, 5, 1));
            s->moveActiveLayerBy(7, 3);
            s->commitMove(QStringLiteral("Déplacer"));
            QVERIFY(s->chosenMask()->x == 0 && is(31, 5, 1) && is(29, 5, .3) && !s->maskTransformTarget());
            // La source « ce calque » n'y a pas de sens ; celle d'un calque de pixels tout en bas, « dessous », est refusée
            d = *s->chosenMask()->dynamic;
            s->setActiveLayer(0);
            QVERIFY(s->addDynamicMask(Kind::Luminosity));
            d.source = Source::Below;
            QVERIFY(!s->setDynamicMask(d, true).isEmpty() && s->chosenMask()->dynamic->source == Source::Own);
            // Tout verrouiller le garde
            s->setLayerLocks(0, img::LockAll);
            QVERIFY(!s->paintDynamicMask() && !s->canAddDynamicMask(Kind::Band));
            s->setLayerLocks(0, 0);
            // En gris : ni teinte, ni commande pour en ajouter une
            if (depth == img::SampleType::F32) continue;
            QVERIFY(s->canAddDynamicMask(Kind::Hue));
            img::Document gray = s->doc();
            QVERIFY(img::convertMode(gray, img::ColorMode::Grayscale, false, "f"));
            Session g(std::move(gray), QStringLiteral("Gris"));
            g.setActiveLayer(0);
            QVERIFY(!g.canAddDynamicMask(Kind::Hue) && g.canAddDynamicMask(Kind::Band));
        }
    }

    // Masques dynamiques dans les panneaux, le menu, et devant un outil qui peint
    void dynamicMaskPanels()
    {
        QSettings().remove(QStringLiteral("layers/thumbnailSize"));
        MainWindow w;
        w.resize(1400, 1000);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        Session* s = canvas->session();
        s->addLayer();
        QVERIFY(s->fill({255, 0, 0, 255}, {}, QStringLiteral("Remplir")));
        s->selectMask(img::Mask::rect(300, 200, {150, 0, 150, 200}), QStringLiteral("Sélection"));
        QVERIFY(s->fill({255, 255, 255, 255}, {}, QStringLiteral("Remplir")));
        s->deselect();
        w.command(QStringLiteral("layer.layerMask.dynamicLuminosity"))->trigger();
        w.command(QStringLiteral("layer.layerMask.dynamicHue"))->trigger();
        w.command(QStringLiteral("layer.layerMask.dynamicBand"))->trigger();
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 4);
        QCOMPARE(list->item(1)->text(), QStringLiteral("Plage de teintes"));
        QCOMPARE(list->item(2)->toolTip(), QStringLiteral("Bande de fréquences (Croiser, dynamique)"));
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        const auto shot = [&](const char* name) {
            if (shots.isEmpty()) return;
            QTest::qWait(150);
            w.grab().save(shots + QLatin1Char('/') + QLatin1String(name));
            w.findChild<PropertiesPanel*>()->findChild<QScrollArea*>()->widget()->grab().save(shots + QStringLiteral("/champs-") + QLatin1String(name));
        };
        shot("dynamique-bande.png");
        // Bande de fréquences : le rayon fin entraîne le rayon large
        const auto field = [&](const char* name) { return w.findChild<QDoubleSpinBox*>(QLatin1String(name)); };
        QTRY_VERIFY(field("dynamicMaskFineField"));
        field("dynamicMaskFineField")->setValue(30);
        QVERIFY(s->chosenMask()->dynamic->fine == 30 && s->chosenMask()->dynamic->coarse == 30);
        QTRY_COMPARE(field("dynamicMaskCoarseField")->value(), 30.0);
        // Teinte : un glisser du curseur règle en direct, sans refaire le panneau, et fait une étape
        s->chooseMask(1);
        QTRY_VERIFY(w.findChild<QSlider*>(QStringLiteral("dynamicMaskHue")));
        QTRY_VERIFY(!w.findChild<QSlider*>(QStringLiteral("dynamicMaskFine")));
        shot("dynamique-teinte.png");
        QPointer<QSlider> hue = w.findChild<QSlider*>(QStringLiteral("dynamicMaskHue"));
        const int step = s->history().index();
        QCOMPARE(int(s->chosenMask()->value(50, 50)), 255);
        hue->setSliderDown(true);
        hue->setValue(90);
        hue->setValue(180);
        QVERIFY(s->chosenMask()->dynamic->hue == 180 && s->history().index() == step);
        QCOMPARE(int(s->chosenMask()->value(50, 50)), 0);
        hue->setSliderDown(false);
        QTRY_COMPARE(s->history().index(), step + 1);
        QTest::qWait(20);
        QVERIFY(hue && hue->isVisible());
        s->undo();
        QTRY_COMPARE(hue->value(), 0); // le même curseur suit l'annulation
        QCOMPARE(field("dynamicMaskHueField")->value(), 0.0);
        // Pipette : le clic donne sa teinte à la plage, en une étape ; un gris n'en a pas ; un autre masque choisi la désarme
        {
            auto* pick = w.findChild<QToolButton*>(QStringLiteral("dynamicMaskPick"));
            QVERIFY(pick && pick->isEnabled());
            const auto on = [&](int x, int y) { return canvas->mapToGlobal(canvas->fromDoc({x + .5, y + .5}).toPoint()); };
            s->undo(); // la plage d'origine, puis une teinte et une saturation où le rouge n'est pas
            hue->setValue(200);
            field("dynamicMaskSaturationField")->setValue(100);
            QTRY_COMPARE(int(s->chosenMask()->value(50, 50)), 0);
            const int before = s->history().index();
            pick->click();
            QVERIFY(imagepick::active());
            imagepick::clickAt(on(50, 50));
            QTRY_COMPARE(s->history().index(), before + 1);
            QCOMPARE(s->chosenMask()->dynamic->hue, 0.f);
            QCOMPARE(s->chosenMask()->dynamic->saturation, 1.f);
            QCOMPARE(int(s->chosenMask()->value(50, 50)), 255);
            QTRY_COMPARE(hue->value(), 0);
            QSignalSpy refused(s, &Session::refused);
            imagepick::clickAt(on(200, 50));
            QCOMPARE(refused.count(), 1);
            QCOMPARE(s->history().index(), before + 1);
            QVERIFY(imagepick::active() && pick->isChecked());
            shot("dynamique-pipette.png");
            pick->click();
            QVERIFY(!imagepick::active());
            pick->click();
            QVERIFY(imagepick::active());
            s->chooseMask(0);
            QTRY_VERIFY(!w.findChild<QToolButton*>(QStringLiteral("dynamicMaskPick")));
            QTRY_VERIFY(!imagepick::active());
        }
        // Luminosité : la courbe, un point tiré à la souris, une étape au relâchement ; le point reste choisi
        s->chooseMask(0);
        const auto curveOf = [&] { return w.findChild<QWidget*>(QStringLiteral("dynamicMaskCurve")); };
        QTRY_VERIFY(curveOf());
        QPointer<QWidget> curve = curveOf();
        const int at = s->history().index();
        QTest::mousePress(curve, Qt::LeftButton, {}, {129, 129});
        QTest::mouseMove(curve, {129, 40});
        QVERIFY(s->chosenMask()->dynamic->curve.size() == 3 && s->history().index() == at);
        const int lifted = s->chosenMask()->value(50, 50);
        QVERIFY(lifted > 76 + 40); // rouge, 30 %, relevé par la courbe
        QTest::mouseRelease(curve, Qt::LeftButton, {}, {129, 40});
        QTRY_COMPARE(s->history().index(), at + 1);
        QTest::qWait(20);
        QVERIFY(curve && curve == curveOf());
        QTRY_COMPARE(static_cast<CurveEditor*>(curve.data())->histogram()[255], 150 * 200); // le blanc de l'image
        shot("dynamique-luminosite.png");
        QTest::keyClick(curve, Qt::Key_Delete);
        QTRY_COMPARE(s->history().index(), at + 2);
        QCOMPARE(s->chosenMask()->dynamic->curve.size(), size_t(2));
        QCOMPARE(int(s->chosenMask()->value(50, 50)), 77);
        s->undo();
        QCOMPARE(int(s->chosenMask()->value(50, 50)), lifted);
        // La source : ce qui est dessous, l'arrière-plan blanc
        auto* source = w.findChild<QComboBox*>(QStringLiteral("dynamicMaskSource"));
        QVERIFY(source && source->currentIndex() == 0);
        source->setCurrentIndex(1);
        emit source->activated(1);
        QTRY_VERIFY(s->chosenMask()->dynamic->source == img::DynamicMask::Source::Below);
        QCOMPARE(int(s->chosenMask()->value(50, 50)), 255);
        s->undo();

        // Menu contextuel : la conversion, sur un masque dynamique seulement
        const auto convertible = [&] {
            return std::ranges::any_of(w.layerContextItems(s->doc().active(), int(LayersPanel::MenuPart::Mask)), [](const auto& one) { return one.id == QStringLiteral("layer.layerMask.paintDynamic"); });
        };
        QVERIFY(convertible());
        // Le Pinceau : la question ; Annuler garde le masque, OK le convertit et l'appui suivant le peint
        w.tools().foreground = Qt::black;
        w.tools().brush.size = 20;
        w.setTool(Tool::Brush);
        const auto press = [&](QMessageBox::StandardButton answer) {
            QString asked;
            QTimer::singleShot(0, [&] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    asked = box->text();
                    box->button(answer)->click();
                }
            });
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({200, 100}).toPoint());
            return asked;
        };
        const int quiet = s->history().index();
        QVERIFY(press(QMessageBox::Cancel).contains(QStringLiteral("calculé d'après l'image")));
        QVERIFY(s->editingDynamicMask() && s->history().index() == quiet);
        QVERIFY(!press(QMessageBox::Ok).isEmpty());
        QVERIFY(!s->chosenMask()->dynamic && s->history().index() == quiet + 1 && s->chosenMask()->value(200, 100) == 255);
        QVERIFY(!convertible());
        QTRY_VERIFY(!curveOf());
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({200, 100}).toPoint());
        QVERIFY(s->chosenMask()->value(200, 100) < 10); // presque noir : le bord du Pinceau est doux
        // Un calque de réglage : sa page Masque règle ce qu'il lit dessous
        s->deselect();
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
        s->deleteMask();
        w.command(QStringLiteral("layer.layerMask.dynamicLuminosity"))->trigger();
        QVERIFY(s->chosenMask()->dynamic && s->chosenMask()->dynamic->source == img::DynamicMask::Source::Below);
        w.findChild<PropertiesPanel*>()->showLayerMask(s->doc().active(), true);
        QTRY_VERIFY(curveOf());
        source = w.findChild<QComboBox*>(QStringLiteral("dynamicMaskSource"));
        QCOMPARE(source->currentIndex(), 1);
        QVERIFY(!(source->model()->flags(source->model()->index(0, 0)) & Qt::ItemIsEnabled)); // seul, il ne montre rien
        QVERIFY(source->model()->flags(source->model()->index(1, 0)) & Qt::ItemIsEnabled);
        shot("dynamique-reglage.png");
    }

    // Peindre la source : le masque attend la fin du trait ; un grand document le refait juste après, dans un autre fil
    void dynamicMaskStroke()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(2000, 1500, false);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        QVERIFY(s->fill({255, 255, 255, 255}, {}, QStringLiteral("Remplir")));
        QVERIFY(s->addDynamicMask(img::DynamicMask::Kind::Luminosity));
        s->setEditingMask(false);
        w.tools().foreground = QColor(255, 0, 0);
        w.tools().brush.size = 60;
        w.tools().brush.hardness = 1;
        w.tools().brush.smoothing.amount = 0; // les évènements arrivent sans délai : lissé, le trait s'arrêterait en chemin
        w.setTool(Tool::Brush);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto mask = [&] { return &*std::as_const(s->doc()).activeLayer()->mask; };
        const auto far = mask()->pixels.tiles().at(img::tileKey(6, 5));
        const auto stroke = [&] {
            const uint64_t before = mask()->pixels.revision();
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(300, 300));
            QTest::mouseMove(canvas, at(340, 300));
            QTest::mouseMove(canvas, at(400, 300));
            const bool waited = mask()->pixels.revision() == before;
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(400, 300));
            return waited;
        };
        QVERIFY(stroke());
        QCOMPARE(int(mask()->value(350, 300)), 77);
        QCOMPARE(int(mask()->value(350, 500)), 255);
        QVERIFY(!s->isLate() && mask()->pixels.tiles().at(img::tileKey(6, 5)) == far); // une tuile loin du trait reste la même
        s->undo();
        QCOMPARE(int(mask()->value(350, 300)), 255);
        // Une bande de fréquences aux longs rayons : plus de travail, dans un autre fil, dans la même étape
        s->chooseMask(0);
        img::DynamicMask d;
        d.kind = img::DynamicMask::Kind::Band;
        d.fine = 2;
        d.coarse = 150;
        s->setDynamicMask(d, true);
        s->setEditingMask(false);
        const int step = s->history().index();
        QVERIFY(stroke());
        QVERIFY(s->history().index() == step + 1);
        QVERIFY(s->isLate());
        QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
        QVERIFY(s->history().index() == step + 1 && img::staleDynamicMasks(s->doc()).which.empty());
        QVERIFY(mask()->value(350, 300) > 200);
        const uint64_t made = mask()->pixels.revision();
        s->undo();
        QCOMPARE(int(mask()->value(350, 300)), 0);
        s->redo(); // l'état a reçu le masque refait
        QCOMPARE(mask()->pixels.revision(), made);
    }

    // Calques liés par propriété : ce qui change sur l'un change sur les autres, dans le même état d'historique
    void propertyLinkCommands()
    {
        MainWindow w;
        w.resize(1300, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        for (const int x : {20, 220}) {
            s->addLayer();
            d.activeLayer()->pixels.fillRect({x, 40, 100, 100}, {200, 60, 20, 255});
            d.activeLayer()->name = x == 20 ? "gauche" : "droite";
            s->commit(QStringLiteral("Carré"));
        }
        auto* layers = w.findChild<LayersPanel*>();
        auto* list = layers->findChild<QListWidget*>();
        QAction* link = w.command(QStringLiteral("layer.linkByProperty"));
        QTRY_VERIFY(!link->isEnabled()); // un seul calque choisi
        const auto offered = [&](int layer) {
            for (const auto& item : w.layerContextItems(layer, int(LayersPanel::MenuPart::Layer)))
                if (item.id == QLatin1String("layer.linkByProperty")) return true;
            return false;
        };
        QVERIFY(!offered(1));
        s->setLayerSelection({1, 2}, 1);
        QTRY_VERIFY(link->isEnabled());
        QVERIFY(offered(1));
        const auto open = [&](const std::function<void(QDialog*)>& use) {
            bool seen = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                seen = true;
                use(dlg);
            });
            link->trigger();
            QVERIFY(seen);
        };
        const auto box = [](QDialog* dlg, const char* name) { return dlg->findChild<QCheckBox*>(QLatin1String("propertyLink.") + QLatin1String(name)); };
        const int start = s->history().index();
        open([&](QDialog* dlg) {
            // Ce que ces calques n'ont pas est grisé ; ce qui remplacerait un contenu n'est pas coché d'avance
            QVERIFY(!box(dlg, "settings")->isEnabled() && !box(dlg, "filters")->isEnabled() && box(dlg, "pixels")->isEnabled() && !box(dlg, "pixels")->isChecked());
            QVERIFY(box(dlg, "transform")->isChecked() && box(dlg, "opacity")->isChecked());
            QVERIFY(dlg->findChild<QLabel*>()->text().contains(QStringLiteral("gauche")));
            QVERIFY(!dlg->findChild<QPushButton*>(QStringLiteral("propertyLinkNone")));
            for (QCheckBox* b : dlg->findChildren<QCheckBox*>()) b->setChecked(false);
            QVERIFY(!dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled());
            dlg->reject();
        });
        QCOMPARE(s->history().index(), start);
        open([&](QDialog* dlg) {
            box(dlg, "pixels")->setChecked(true);
            box(dlg, "masks")->setChecked(true);
            dlg->accept();
        });
        QCOMPARE(s->history().index(), start + 1);
        QVERIFY(d.layer(1).shared.group && d.layer(1).shared == d.layer(2).shared);

        // Le signe du panneau et son infobulle
        QTRY_COMPARE(list->count(), 3);
        const auto hint = [&](int row) { return list->item(row)->data(Qt::UserRole + 74).toString(); };
        QTRY_VERIFY(hint(0).contains(QStringLiteral("gauche")) && hint(0).contains(QStringLiteral("Opacité et fond")));
        QVERIFY(hint(1).contains(QStringLiteral("droite")) && hint(2).isEmpty());

        // Un trait sur l'un : une étape, les mêmes tuiles, chacun à sa place ; annulé et rétabli d'un coup
        s->setLayerSelection({1}, 1);
        w.tools().foreground = QColor(0, 0, 255);
        w.tools().brush.size = 20;
        w.tools().brush.hardness = 1;
        w.tools().brush.smoothing.amount = 0;
        w.setTool(Tool::Brush);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        };
        const auto blue = [&](int x, int y) { return qBlue(s->render().pixel(x, y)); };
        int step = s->history().index();
        drag(at(50, 80), at(90, 80));
        QCOMPARE(s->history().index(), step + 1);
        QVERIFY(d.layer(1).pixels.sameTiles(d.layer(2).pixels));
        QVERIFY(blue(70, 80) > 240 && blue(270, 80) > 240 && blue(270, 120) < 40);
        s->undo();
        QVERIFY(blue(70, 80) < 40 && blue(270, 80) < 40);
        s->redo();
        QVERIFY(blue(70, 80) > 240 && blue(270, 80) > 240);

        // Déplacés ensemble pendant le geste ; opacité à la fin
        w.setTool(Tool::Move);
        const int x1 = d.layer(1).x, x2 = d.layer(2).x;
        drag(at(60, 60), at(75, 70));
        QCOMPARE(d.layer(1).x, x1 + 15);
        QCOMPARE(d.layer(2).x, x2 + 15);
        s->setLayerOpacity(1, 40);
        s->commitLayerOpacity();
        QCOMPARE(int(d.layer(2).opacity), int(d.layer(1).opacity));
        s->setLayerOpacity(1, 100);
        s->commitLayerOpacity();

        // Transformation : chacun une seule fois, autour du centre commun
        const QImage flat = s->render();
        s->turnLayer(img::Turn::Rotate180);
        QCOMPARE(img::contentBounds(d.layer(1)).x - img::contentBounds(d.layer(2)).x, 200);
        s->turnLayer(img::Turn::Rotate180);
        QCOMPARE(s->render(), flat);
        s->undo();
        s->undo();

        // Un masque peint
        s->addMask(Session::MaskKind::RevealAll);
        QVERIFY(d.layer(2).mask.has_value());

        // Verrouillé : rien ne change, et la barre d'état le dit
        QSignalSpy refused(s, &Session::refused);
        d.layer(2).locks = img::LockAll;
        s->commit(QStringLiteral("Verrou"));
        s->setLayerOpacity(1, 20);
        s->commitLayerOpacity();
        QCOMPARE(int(d.layer(2).opacity), 255);
        QCOMPARE(refused.size(), 1);
        QVERIFY(refused[0][0].toString().contains(QStringLiteral("droite")));
        s->undo();
        s->undo();

        // Le document entier : une seule fois sur chaque calque
        img::Document plain = d;
        img::resizeDocument(plain, 200, 150, img::Resample::Bilinear);
        step = s->history().index();
        s->resizeImage(200, 150, img::Resample::Bilinear, 0, true);
        QCOMPARE(img::contentBounds(d.layer(2)), img::contentBounds(plain.layer(2)));
        QCOMPARE(d.layer(2).pixels.pixel(100, 40), plain.layer(2).pixels.pixel(100, 40));
        s->undo();
        img::turnDocument(plain = d, img::Turn::Rotate90Cw);
        s->turn(img::Turn::Rotate90Cw);
        QCOMPARE(img::contentBounds(d.layer(2)), img::contentBounds(plain.layer(2)));
        s->undo();
        QCOMPARE(s->history().index(), step);

        // Passé en 16 bits puis retouché : chacun sa place ; une composition de calques rend à chacun sa valeur
        img::convertDepth(plain = d, img::SampleType::U16, false, "a", "b");
        s->replaceColors(plain, QStringLiteral("16 bits"));
        QCOMPARE(s->render(), QImage(Session(img::Document(plain), QStringLiteral("a")).render()));
        s->setActiveLayer(1);
        QVERIFY(s->adjust({}, QStringLiteral("Négatif")));
        QVERIFY(d.layer(1).pixels.sameTiles(d.layer(2).pixels) && blue(270, 60) > 200 && blue(70, 60) > 200);
        s->undo();
        s->undo();
        s->editLayers([](img::Document& x) { x.layer(1).opacity = 30, x.layer(2).opacity = 90; return true; }, QStringLiteral("Composition"), true);
        QVERIFY(d.layer(1).opacity == 30 && d.layer(2).opacity == 90);
        s->undo();
        QCOMPARE(s->history().index(), step);

        // Vers un autre document : le lien suit deux calques copiés ensemble, pas un seul
        {
            Session other(img::Document(400, 300), QStringLiteral("Autre"));
            s->setLayerSelection({1, 2}, 1);
            QVERIFY(other.receiveLayers(d, {}));
            const int n = other.doc().layerCount();
            QVERIFY(n == 2 && other.doc().layer(0).shared && other.doc().layer(0).shared == other.doc().layer(1).shared);
            s->setActiveLayer(2);
            QVERIFY(other.receiveLayers(d, {}));
            QVERIFY(!other.doc().activeLayer()->shared);
        }

        // Copié seul : plus de lien. La boîte rouverte montre les choix, retire une propriété, délie
        s->setActiveLayer(2);
        QVERIFY(s->duplicateLayer({}));
        QVERIFY(!d.activeLayer()->shared && d.layer(2).shared);
        s->undo();
        s->setActiveLayer(2);
        open([&](QDialog* dlg) {
            QVERIFY(box(dlg, "pixels")->isChecked() && box(dlg, "masks")->isChecked());
            box(dlg, "transform")->setChecked(false);
            dlg->accept();
        });
        QVERIFY(d.layer(1).shared == d.layer(2).shared && !(d.layer(1).shared.parts & img::ShareTransform));
        const int still = d.layer(1).x;
        s->moveActiveLayerBy(9, 0);
        s->commitMove(QStringLiteral("Déplacement"));
        QCOMPARE(d.layer(1).x, still);
        open([](QDialog* dlg) { dlg->findChild<QPushButton*>(QStringLiteral("propertyLinkNone"))->click(); });
        QVERIFY(!d.layer(1).shared && !d.layer(2).shared);
        QTRY_VERIFY(hint(0).isEmpty());
        s->undo();
        open([](QDialog* dlg) { dlg->findChild<QPushButton*>(QStringLiteral("propertyLinkLeave"))->click(); }); // un lien d'un seul calque disparaît
        QVERIFY(!d.layer(1).shared && !d.layer(2).shared);
        s->undo();
        // Supprimé : de même
        QVERIFY(d.layer(1).shared.group);
        s->removeLayer();
        QVERIFY(!d.layer(1).shared.group);
        s->setUnsaved(false);
    }

    // Pendant un geste, les calques liés par propriété et les masques dynamiques se montrent déjà tels qu'il les rendra
    void liveSharedLayers_data()
    {
        QTest::addColumn<int>("bits");
        for (const int bits : {8, 16, 32}) QTest::addRow("%d bits", bits) << bits;
    }
    void liveSharedLayers()
    {
        QFETCH(int, bits);
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        QSettings().setValue(QStringLiteral("prefs/brushResultPreview"), false);
        MainWindow w;
        w.resize(1400, 1000);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.command(QStringLiteral("view.snap"))->trigger();
        CanvasWidget* canvas = w.newDocument(900, 700, false);
        Session* s = canvas->session();
        // Deux carrés liés, puis un réglage dont le masque dynamique lit ce qui est dessous
        s->editLayers([&](img::Document& d) {
            for (const int x : {20, 520}) {
                const int i = d.addLayer(x == 20 ? "gauche" : "droite");
                d.layer(i).pixels.fillRect({0, 0, 300, 300}, {200, 60, 20, 255});
                d.layer(i).x = x;
                d.layer(i).y = 40;
            }
            const int i = d.addLayer("Réglage");
            if (bits != 8 && !img::convertDepth(d, bits == 16 ? img::SampleType::U16 : img::SampleType::F32, false, "Arrière-plan", "Calque")) return false; // le 32 bits jette un Négatif déjà là
            d.layer(i).adjustment = std::make_shared<const img::Adjustment>(img::Adjustment{.kind = img::Adjustment::Kind::Invert});
            d.layer(i).mask = img::LayerMask(0);
            img::setDynamicMask(*d.layer(i).mask, {});
            return true;
        }, QStringLiteral("Scène"));
        const img::Document& d = s->doc();
        const int top = d.layerCount() - 1, right = top - 1, left = top - 2;
        canvas->fitToWindow(); // la même place dans la vue, quel que soit le zoom d'ouverture
        canvas->zoomTo(1, QPointF());
        s->setLayerSelection({left, right}, left);
        QVERIFY(s->linkByProperty(img::SharePixels | img::ShareOpacity | img::ShareMasks));
        s->finishLate();
        s->setLayerSelection({left}, left);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const QRect around(at(500, 30), at(840, 350)); // l'autre calque
        const auto picture = [&] { return canvas->grab().toImage().copy(around); };
        const auto settled = [&] { return s->showsLive() && !s->computesLive(); };
        const auto rest = [&] { return !s->showsLive() && !s->computesLive() && !s->isLate(); };
        const img::Layer still = d.layer(right), mask = d.layer(top);
        const auto untouched = [&] {
            return d.layer(right).pixels.revision() == still.pixels.revision() && d.layer(right).opacity == still.opacity && !d.layer(right).mask == !still.mask &&
                   d.layer(top).mask->pixels.revision() == mask.mask->pixels.revision();
        };
        // Ce que l'enregistrement donnerait maintenant
        const auto exact = [&] {
            img::Document made = d;
            const std::vector<img::Layer>& before = *s->history().layersAt(s->history().index());
            img::settle(made, &before);
            img::spreadLinks(made, before);
            img::refreshFollowers(made);
            return made;
        };
        const QImage idle = picture();
        const int start = s->history().index();

        // Le trait : l'autre calque et le masque changent avant le relâchement, le document non
        w.tools().brush = startBrush(60, 1);
        w.tools().brush.smoothing.amount = 0;
        w.tools().foreground = QColor(20, 200, 250);
        w.setTool(Tool::Brush);
        const auto stroke = [&](bool pressed = true) {
            if (pressed) QTest::mousePress(canvas, Qt::LeftButton, {}, at(80, 100));
            for (int k = 1; k <= 5; ++k) QTest::mouseMove(canvas, at(80 + 30 * k, 100 + 30 * k));
        };
        stroke();
        QTRY_VERIFY_WITH_TIMEOUT(settled(), 60000);
        QTRY_VERIFY(picture() != idle);
        QVERIFY(untouched() && s->history().index() == start);
        QTRY_VERIFY(!s->computesLive());
        {
            const img::Document made = exact(), shown = s->shownDocument();
            QVERIFY(shown.layer(right).pixels.sameTiles(d.layer(left).pixels)); // les tuiles déjà peintes
            if (bits == 8) QVERIFY(sameValues(made.layer(right), shown.layer(right)));
            for (const QPoint p : {QPoint(600, 120), QPoint(730, 250), QPoint(100, 120), QPoint(560, 300)})
                QVERIFY(std::abs(int(made.layer(top).mask->value(p.x(), p.y())) - int(shown.layer(top).mask->value(p.x(), p.y()))) <= 1);
        }
        const QImage during = picture();
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(230, 250));
        QTRY_VERIFY_WITH_TIMEOUT(rest(), 60000);
        QCOMPARE(s->history().index(), start + 1);
        QVERIFY(d.layer(right).pixels.sameTiles(d.layer(left).pixels) && img::staleDynamicMasks(d).which.empty());
        if (bits == 8) QTRY_COMPARE(picture(), during);
        // Annuler juste après, puis Annuler pendant un calcul
        s->undo();
        QTRY_COMPARE(picture(), idle);
        QVERIFY(untouched() && !s->showsLive());
        stroke();
        QTRY_VERIFY(s->computesLive() || s->showsLive());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(230, 250));
        s->undo();
        QTRY_VERIFY_WITH_TIMEOUT(rest(), 60000);
        QVERIFY(untouched());
        QTRY_COMPARE(picture(), idle);

        // La seule couche Rouge visée : l'autre calque garde aussi ses autres couches
        s->selectChannel(0, false);
        stroke();
        const auto red = [&] { return s->shownDocument().layer(right).pixelAt(620, 140); };
        QTRY_VERIFY_WITH_TIMEOUT(settled() && red().r < 190, 60000);
        QVERIFY(std::abs(red().g - still.pixelAt(620, 140).g) <= 1 && std::abs(red().b - still.pixelAt(620, 140).b) <= 1);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(230, 250));
        s->undo();
        s->selectChannel(-1, false);
        QTRY_VERIFY_WITH_TIMEOUT(rest(), 60000);
        QTRY_COMPARE(picture(), idle);

        // L'opacité : avec le geste même, sans attendre un calcul ; puis revenue
        s->setLayerOpacity(left, 40);
        QCoreApplication::processEvents();
        QCOMPARE(int(s->shownDocument().layer(right).opacity), int(d.layer(left).opacity));
        QTRY_VERIFY(picture() != idle);
        QVERIFY(untouched());
        s->setLayerOpacity(left, 100);
        QTRY_VERIFY_WITH_TIMEOUT(rest(), 60000);
        QTRY_COMPARE(picture(), idle);

        // La transformation, abandonnée par Échap puis validée
        for (const bool valid : {false, true}) {
            w.setTool(Tool::Move);
            s->setLayerSelection({left}, left); // Annuler rend aussi les calques choisis
            QVERIFY(canvas->beginTransform());
            w.tools().transform.scaleX = w.tools().transform.scaleY = 0.5;
            emit canvas->transformChanged();
            QTRY_VERIFY_WITH_TIMEOUT(settled(), 60000);
            QTRY_VERIFY(img::contentBounds(s->shownDocument().layer(right)).w < 200);
            QTRY_VERIFY(picture() != idle);
            QVERIFY(untouched() && s->history().index() == start);
            const img::Rect live = img::contentBounds(s->shownDocument().layer(right));
            if (valid) {
                QVERIFY(canvas->commitTransform());
                QTRY_VERIFY_WITH_TIMEOUT(rest(), 60000);
                QCOMPARE(img::contentBounds(d.layer(right)), live);
                s->undo();
            } else QTest::keyClick(canvas, Qt::Key_Escape);
            QTRY_VERIFY_WITH_TIMEOUT(rest(), 60000);
            QVERIFY(untouched());
            QTRY_COMPARE(picture(), idle);
        }

        // Déplacé : le masque dynamique suit la source ; l'autre, qui ne partage pas la place, reste
        const QPoint from = at(60, 60);
        const auto live = [&](int x, int y) { return int(s->shownDocument().layer(top).mask->value(x, y)); };
        s->setLayerSelection({left}, left);
        QCOMPARE(live(340, 100), 0);
        QTest::mousePress(canvas, Qt::LeftButton, {}, from);
        QTest::mouseMove(canvas, from + QPoint(20, 0));
        QTest::mouseMove(canvas, from + QPoint(60, 0));
        QTRY_VERIFY_WITH_TIMEOUT(live(340, 100) > 60, 60000);
        QVERIFY(untouched() && s->shownDocument().layer(right).x == still.x);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, from + QPoint(60, 0));
        QTRY_VERIFY_WITH_TIMEOUT(rest(), 60000);
        QVERIFY(int(d.layer(top).mask->value(340, 100)) > 60);
        s->undo();
        QTRY_VERIFY_WITH_TIMEOUT(rest(), 60000);

        // Verrouillé : il ne reçoit rien. Aucun lien ni masque dynamique : aucun calcul
        s->editLayers([&](img::Document& e) { return e.layer(right).locks = img::LockAll, img::paintedMask(*e.layer(top).mask), true; }, QStringLiteral("Verrou"));
        w.setTool(Tool::Brush);
        s->setActiveLayer(left);
        stroke();
        QTRY_VERIFY_WITH_TIMEOUT(!s->computesLive(), 60000);
        QVERIFY(!s->showsLive());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(230, 250));
        s->setLayerSelection({left, right}, left);
        QVERIFY(s->linkByProperty(0));
        s->setLayerSelection({left}, left);
        QTRY_VERIFY(!s->computesLive());
        const int runs = s->liveRuns();
        stroke();
        QVERIFY(!s->computesLive() && !s->showsLive() && s->liveRuns() == runs);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(230, 250));
        s->setUnsaved(false);
    }

    // Les gestes que le document ne reçoit qu'à leur fin : ce qui les suit se montre déjà tel qu'elle le rendra
    void liveUnseenGestures_data()
    {
        QTest::addColumn<int>("bits");
        for (const int bits : {8, 16, 32}) QTest::addRow("%d bits", bits) << bits;
    }
    void liveUnseenGestures()
    {
        QFETCH(int, bits);
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        QSettings().setValue(QStringLiteral("prefs/brushResultPreview"), false);
        MainWindow w;
        w.resize(1400, 1000);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.command(QStringLiteral("view.snap"))->trigger();
        CanvasWidget* canvas = w.newDocument(900, 700, false);
        Session* s = canvas->session();
        // Deux calques liés, un réglage dont le masque dynamique lit ce qui est dessous, et un calque au-dessus de lui
        s->editLayers([&](img::Document& d) {
            for (const int x : {20, 520}) {
                const int i = d.addLayer(x == 20 ? "gauche" : "droite");
                d.layer(i).pixels.fillRect({0, 0, 300, 300}, {200, 60, 20, 255});
                d.layer(i).pixels.fillRect({40, 40, 60, 60}, {30, 220, 90, 255});
                d.layer(i).x = x;
                d.layer(i).y = 40;
            }
            const int i = d.addLayer("Réglage");
            const int over = d.addLayer("Dessus");
            d.layer(over).pixels.fillRect({100, 500, 300, 100}, {250, 250, 250, 255});
            if (bits != 8 && !img::convertDepth(d, bits == 16 ? img::SampleType::U16 : img::SampleType::F32, false, "Arrière-plan", "Calque")) return false; // le 32 bits jette un Négatif déjà là
            d.layer(i).adjustment = std::make_shared<const img::Adjustment>(img::Adjustment{.kind = img::Adjustment::Kind::Invert});
            d.layer(i).mask = img::LayerMask(0);
            img::setDynamicMask(*d.layer(i).mask, {});
            return true;
        }, QStringLiteral("Scène"));
        const img::Document& d = s->doc();
        const int over = d.layerCount() - 1, top = over - 1, right = top - 1, left = right - 1;
        canvas->fitToWindow(); // la même place dans la vue, quel que soit le zoom d'ouverture
        canvas->zoomTo(1, QPointF());
        s->setLayerSelection({left, right}, left);
        QVERIFY(s->linkByProperty(img::SharePixels | img::ShareMasks | img::ShareFilters));
        s->finishLate();
        s->setLayerSelection({left}, left);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto to = [&](double x, double y) {
            QMouseEvent move(QEvent::MouseMove, QPointF(at(x, y)), canvas->mapToGlobal(QPointF(at(x, y))), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(canvas, &move);
        };
        const auto press = [&](double x, double y) { QTest::mousePress(canvas, Qt::LeftButton, {}, at(x, y)); };
        const auto release = [&](double x, double y) { QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(x, y)); };
        const QRect around(at(500, 30), at(840, 350)); // l'autre calque
        const auto picture = [&] { return canvas->grab().toImage().copy(around); };
        const auto settled = [&] { return s->showsLive() && !s->computesLive(); };
        const auto rest = [&] { return !s->showsLive() && !s->computesLive() && !s->isLate(); };
        const QImage idle = picture();
        const int start = s->history().index();
        const img::Layer still = d.layer(right), mask = d.layer(top);
        const auto untouched = [&] {
            return s->history().index() == start && d.layer(right).pixels.revision() == still.pixels.revision() &&
                   d.layer(top).mask->pixels.revision() == mask.mask->pixels.revision();
        };
        // Ce que montrent les vues pendant le geste, puis ce que rend sa fin
        img::Document shown;
        QImage during;
        const auto follows = [&](const char* what) {
            QTRY_VERIFY2_WITH_TIMEOUT(settled(), what, 60000);
            QTRY_VERIFY2(picture() != idle, what);
            QTRY_VERIFY2_WITH_TIMEOUT(settled(), what, 60000);
            QVERIFY2(untouched(), what);
            shown = s->shownDocument();
            during = picture();
        };
        const auto kept = [&](const char* what) {
            QTRY_VERIFY2_WITH_TIMEOUT(rest(), what, 60000);
            QVERIFY2(s->history().index() == start + 1, what);
            QVERIFY2(sameValues(d.layer(right), shown.layer(right)), what);
            for (const QPoint p : {QPoint(600, 120), QPoint(730, 250), QPoint(100, 120), QPoint(560, 300), QPoint(300, 300), QPoint(340, 100)})
                QVERIFY2(std::abs(int(d.layer(top).mask->value(p.x(), p.y())) - int(shown.layer(top).mask->value(p.x(), p.y()))) <= 1, what);
            if (bits == 8) QTRY_COMPARE(picture(), during);
            s->undo();
            QTRY_VERIFY2_WITH_TIMEOUT(rest(), what, 60000);
            s->setLayerSelection({left}, left);
            QTRY_COMPARE(picture(), idle);
        };
        const auto gone = [&](const char* what) {
            QTRY_VERIFY2_WITH_TIMEOUT(rest(), what, 60000);
            QVERIFY2(untouched(), what);
            QTRY_COMPARE(picture(), idle);
        };

        // Dégradé classique : validé, puis abandonné par Échap. Le calque peint se montre avec l'autre
        w.setTool(Tool::Gradient);
        w.tools().gradient.classic = true;
        w.tools().foreground = QColor(10, 40, 200);
        w.tools().background = QColor(240, 230, 10);
        for (const bool valid : {true, false}) {
            press(60, 80);
            to(120, 120);
            to(260, 280);
            follows("dégradé");
            if (QTest::currentTestFailed()) return;
            QVERIFY(!shown.layer(left).pixels.sameTiles(d.layer(left).pixels));
            if (valid) {
                release(260, 280);
                QVERIFY(sameValues(d.layer(left), shown.layer(left)));
                kept("dégradé");
            } else {
                QTest::keyClick(canvas, Qt::Key_Escape);
                gone("dégradé abandonné");
                release(260, 280);
            }
            if (QTest::currentTestFailed()) return;
        }
        // Verrouillé : rien ne bouge, le refus vient au relâchement ; sur un calque que rien ne suit non plus
        const auto alone = [&](const char* what) {
            press(60, 80);
            to(120, 120);
            to(260, 280);
            QCoreApplication::processEvents();
            QTRY_VERIFY2_WITH_TIMEOUT(!s->computesLive(), what, 60000);
            QVERIFY2(!s->showsLive() && picture() == idle, what);
            QTest::keyClick(canvas, Qt::Key_Escape);
            release(260, 280);
        };
        s->doc().layer(left).locks = img::LockPixels;
        alone("verrouillé");
        if (QTest::currentTestFailed()) return;
        s->doc().layer(left).locks = 0;
        s->setLayerSelection({over}, over);
        alone("sans suite");
        if (QTest::currentTestFailed()) return;
        s->setLayerSelection({left}, left);

        // Pièce : la réparation suivait déjà le pointeur, les autres calques avec elle
        s->doc().setSelection(img::Mask::rect(900, 700, {60, 80, 60, 60}));
        w.setTool(Tool::Patch);
        w.tools().patch.contentAware = false;
        w.tools().patch.destination = true;
        if (bits < 32) {
            press(90, 110);
            to(150, 160);
            to(230, 240);
            follows("pièce");
            if (QTest::currentTestFailed()) return;
            release(230, 240);
            QTRY_VERIFY_WITH_TIMEOUT(rest(), 60000);
            QVERIFY(s->history().index() == start + 1 && d.layer(right).pixels.sameTiles(d.layer(left).pixels)); // l'aperçu de la réparation est approché
            s->undo();
        }
        s->doc().clearSelection();
        s->setLayerSelection({left}, left);
        QTRY_VERIFY_WITH_TIMEOUT(rest(), 60000);
        QTRY_COMPARE(picture(), idle);

        // Marionnette et Perspective, en pixels
        for (const bool valid : {true, false}) {
            w.setTool(Tool::Move);
            QVERIFY(canvas->beginPuppetWarp());
            for (const QPoint p : {QPoint(60, 80), QPoint(280, 80), QPoint(170, 300)}) QTest::mouseClick(canvas, Qt::LeftButton, {}, at(p.x(), p.y()));
            press(170, 300);
            to(200, 270);
            to(230, 230);
            follows("marionnette");
            if (QTest::currentTestFailed()) return;
            release(230, 230);
            QTRY_VERIFY_WITH_TIMEOUT(settled(), 60000);
            shown = s->shownDocument();
            during = picture();
            if (valid) {
                QVERIFY(canvas->commitTransform());
                kept("marionnette");
            } else {
                canvas->cancelTransform();
                gone("marionnette abandonnée");
            }
            if (QTest::currentTestFailed()) return;
        }
        for (const bool valid : {true, false}) {
            QVERIFY(canvas->beginPerspectiveWarp());
            img::PerspectivePlane plane;
            plane.src = plane.dst = {{{20, 40}, {320, 40}, {320, 340}, {20, 340}}};
            auto& t = *w.tools().transform.perspective;
            t.planes = {plane};
            emit canvas->transformChanged();
            QTRY_VERIFY(!s->computesLive());
            QVERIFY(!s->showsLive());
            t.warping = true;
            t.planes[0].dst[2] = {240, 260};
            emit canvas->transformChanged();
            follows("perspective");
            if (QTest::currentTestFailed()) return;
            if (valid) {
                QVERIFY(canvas->commitTransform());
                kept("perspective");
            } else {
                canvas->cancelTransform();
                gone("perspective abandonnée");
            }
            if (QTest::currentTestFailed()) return;
        }

        // Échelle basée sur le contenu : comme les vues, un aperçu réduit ; la fin fait le calcul exact
        w.command(QStringLiteral("edit.contentAwareScale"))->trigger();
        QVERIFY(canvas->isTransforming() && w.tools().transform.contentAware);
        w.tools().transform.scaleX = 0.6;
        emit canvas->transformChanged();
        follows("échelle");
        if (QTest::currentTestFailed()) return;
        const img::Rect scaled = img::contentBounds(shown.layer(right));
        QVERIFY(canvas->commitTransform());
        QTRY_VERIFY_WITH_TIMEOUT(rest(), 60000);
        QCOMPARE(img::contentBounds(d.layer(right)), scaled);
        s->undo();
        QTRY_VERIFY_WITH_TIMEOUT(rest(), 60000);
        QTRY_COMPARE(picture(), idle);

        // Glissé dans la pile : passé sous le réglage, le calque du dessus entre dans son masque
        const auto value = [&](const img::Document& e) {
            for (const img::Layer& l : e.layers())
                if (l.name == "Réglage") return int(l.mask->value(200, 550));
            return -1;
        };
        QCOMPARE(value(d), 0);
        s->previewLayerDrop(over, right, false, 0, false);
        QTRY_VERIFY_WITH_TIMEOUT(settled(), 60000);
        QVERIFY(value(s->shownDocument()) > 200);
        QVERIFY(untouched());
        s->clearLayerDrop();
        gone("dépôt abandonné");
        if (QTest::currentTestFailed()) return;
        for (const bool copy : {false, true}) {
            s->previewLayerDrop(over, right, false, 0, copy);
            QTRY_VERIFY_WITH_TIMEOUT(settled(), 60000);
            const int now = value(s->shownDocument());
            QVERIFY(now > 200);
            const QImage dropped = canvas->grab().toImage().copy(QRect(at(90, 490), at(410, 610)));
            s->setLayerSelection({over}, over);
            QVERIFY(s->moveSelectedBlocks(right, false, 0, copy));
            QTRY_VERIFY_WITH_TIMEOUT(rest(), 60000);
            QCOMPARE(s->history().index(), start + 1);
            QVERIFY(std::abs(value(d) - now) <= 1);
            if (bits == 8) QTRY_COMPARE(canvas->grab().toImage().copy(QRect(at(90, 490), at(410, 610))), dropped);
            s->undo();
            QTRY_VERIFY_WITH_TIMEOUT(rest(), 60000);
        }

        // Dégradé dans un masque de fusion partagé
        s->setLayerSelection({left}, left);
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        s->finishLate();
        QVERIFY(d.layer(right).mask);
        s->setEditingMask(true);
        const QImage masked = picture();
        const int step = s->history().index();
        w.setTool(Tool::Gradient);
        press(60, 80);
        to(120, 120);
        to(260, 280);
        QTRY_VERIFY_WITH_TIMEOUT(settled(), 60000);
        QTRY_VERIFY(picture() != masked);
        shown = s->shownDocument();
        const img::LayerMask& white = *d.layer(right).mask;
        QCOMPARE(int(white.value(560, 60)), 255);
        release(260, 280);
        QTRY_VERIFY_WITH_TIMEOUT(rest(), 60000);
        QCOMPARE(s->history().index(), step + 1);
        for (const int i : {left, right}) { // les valeurs, non les tuiles
            int apart = 0;
            for (int y = 0; y < 700; ++y)
                for (int x = 0; x < 900; ++x) apart += d.layer(i).mask->value(x, y) != shown.layer(i).mask->value(x, y);
            QCOMPARE(apart, 0);
        }
        s->setUnsaved(false);
    }

    // Les mêmes, pour une carte de Dispersion liée et pour un objet dynamique que la déformation garde modifiable
    void liveUnseenFollowers()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        MainWindow w;
        w.resize(1400, 1000);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        {
            LiveScene scene = liveScene(w, 1100);
            Session* s = scene.s;
            CanvasWidget* canvas = scene.canvas;
            s->setActiveLayer(scene.indexOf(scene.map));
            const int idle = scene.x(), start = s->history().index();
            w.setTool(Tool::Gradient);
            w.tools().gradient.classic = true;
            w.tools().foreground = w.tools().background = QColor(108, 128, 0); // vers la gauche au lieu de la droite
            const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(50, 50));
            QTest::mouseMove(canvas, at(200, 200));
            QTest::mouseMove(canvas, at(400, 420));
            QTRY_VERIFY_WITH_TIMEOUT(s->showsLive() && !s->computesLive(), 60000);
            const int shown = scene.shownX();
            QVERIFY(shown != idle);
            QCOMPARE(scene.x(), idle);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(400, 420));
            QTRY_VERIFY_WITH_TIMEOUT(!s->isLate() && !s->showsLive(), 60000);
            QCOMPARE(s->history().index(), start + 1);
            QCOMPARE(scene.x(), shown);
            s->undo();
            QCOMPARE(scene.x(), idle);
            s->markSaved(QStringLiteral("x.png"));
        }
        // Un objet dynamique garde sa déformation en filtre : le masque dynamique du dessus la lit déjà pendant le geste
        CanvasWidget* canvas = w.newDocument(1200, 800, false);
        Session* s = canvas->session();
        const img::Document& d = s->doc();
        s->editLayers([&](img::Document& e) {
            const int i = e.addLayer("Objet");
            e.layer(i).pixels.fillRect({100, 200, 300, 300}, {250, 250, 250, 255});
            e.setActive(i);
            if (!img::convertToSmartObject(e)) return false;
            const int top = e.addLayer("Réglage");
            e.layer(top).adjustment = std::make_shared<const img::Adjustment>(img::Adjustment{.kind = img::Adjustment::Kind::Invert});
            e.layer(top).mask = img::LayerMask(0);
            img::setDynamicMask(*e.layer(top).mask, {});
            return true;
        }, QStringLiteral("Scène"));
        s->finishLate();
        const int top = d.layerCount() - 1, object = top - 1;
        s->setLayerSelection({object}, object);
        const auto values = [&](const img::Document& e) {
            std::vector<int> out;
            for (int y = 210; y < 500; y += 20)
                for (int x = 110; x < 400; x += 20) out.push_back(e.layer(top).mask->value(x, y));
            return out;
        };
        const int start = s->history().index();
        const std::vector<int> idle = values(d);
        for (const bool again : {false, true}) { // un nouveau filtre, puis le même rouvert
            QVERIFY(canvas->beginPerspectiveWarp(again ? 0 : -1));
            img::PerspectivePlane plane;
            plane.src = plane.dst = {{{100, 200}, {400, 200}, {400, 500}, {100, 500}}};
            auto& t = *w.tools().transform.perspective;
            t.planes = {plane};
            t.warping = true;
            for (const double x : {380., again ? 300. : 340.}) {
                t.planes[0].dst[2] = {x, again ? 420. : 460.};
                emit canvas->transformChanged();
                QTRY_VERIFY_WITH_TIMEOUT(s->showsLive() && !s->computesLive(), 60000);
            }
            const std::vector<int> before = values(d), shown = values(s->shownDocument());
            QVERIFY(shown != before);
            QCOMPARE(s->history().index(), start + again);
            QVERIFY(canvas->commitTransform());
            QTRY_VERIFY_WITH_TIMEOUT(!s->isLate() && !s->showsLive() && !s->computesLive(), 60000);
            QCOMPARE(s->history().index(), start + 1 + again);
            QCOMPARE(d.layer(object).smart->filters.size(), size_t(1));
            const std::vector<int> made = values(d);
            for (size_t k = 0; k < made.size(); ++k) QVERIFY(std::abs(made[k] - shown[k]) <= 1);
        }
        s->undo();
        s->undo();
        QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
        QCOMPARE(values(d), idle);
        s->setUnsaved(false);
    }

    // Déformation gardée en filtre et masque filtrant : partagés, chacun à la place de son objet, et montrés pendant le geste
    void propertyLinkPlacedFilters()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        QSettings().setValue(QStringLiteral("prefs/brushResultPreview"), false);
        MainWindow w;
        w.resize(1400, 1000);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.command(QStringLiteral("view.snap"))->trigger();
        CanvasWidget* canvas = w.newDocument(1200, 800, true);
        Session* s = canvas->session();
        const img::Document& d = s->doc();
        for (const int x : {100, 700}) {
            s->addLayer();
            s->doc().activeLayer()->pixels.fillRect({x, 200, 300, 300}, {200, 60, 20, 255});
            s->commit(QStringLiteral("Carré"));
            w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        }
        s->setLayerSelection({1, 2}, 1);
        bool opened = false;
        QTimer::singleShot(20, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            for (const char* key : {"filters", "filterMask"}) {
                auto* box = dlg->findChild<QCheckBox*>(QStringLiteral("propertyLink.") + QLatin1String(key));
                QVERIFY(box && box->isEnabled() && !box->isChecked()); // ils remplacent ceux des autres : à demander
                box->setChecked(true);
            }
            opened = true;
            dlg->accept();
        });
        w.command(QStringLiteral("layer.linkByProperty"))->trigger();
        QVERIFY(opened);
        s->finishLate();
        QVERIFY((d.layer(2).shared.parts & (img::ShareFilters | img::ShareFilterMask)) == (img::ShareFilters | img::ShareFilterMask));
        s->setLayerSelection({1}, 1);
        const img::Layer other = d.layer(2);
        const int start = s->history().index();
        const auto rest = [&] { return !s->isLate() && !s->showsLive() && !s->computesLive(); };
        QVERIFY(canvas->beginPerspectiveWarp());
        img::PerspectivePlane plane;
        plane.src = plane.dst = {{{100, 200}, {400, 200}, {400, 500}, {100, 500}}};
        auto& t = *w.tools().transform.perspective;
        t.planes = {plane};
        t.warping = true;
        for (const double x : {380., 320.}) { // deux réglages de suite : le dernier compte
            t.planes[0].dst[2] = {x, 420};
            emit canvas->transformChanged();
            QTRY_VERIFY_WITH_TIMEOUT(s->showsLive() && !s->computesLive(), 60000);
        }
        const img::Layer shown = s->shownDocument().layer(2);
        QVERIFY(!sameValues(shown, d.layer(2)) && sameValues(d.layer(2), other));
        QCOMPARE(s->history().index(), start);
        QVERIFY(canvas->commitTransform());
        QTRY_VERIFY_WITH_TIMEOUT(rest(), 60000);
        QCOMPARE(s->history().index(), start + 1);
        QCOMPARE(d.layer(2).smart->filters.size(), size_t(1));
        QVERIFY(sameValues(d.layer(2), shown));
        const auto alike = [&] {
            for (int y = 190; y < 510; y += 10)
                for (int x = 90; x < 410; x += 10)
                    if (!(d.layer(1).pixelAt(x, y) == d.layer(2).pixelAt(x + 600, y))) return false;
            return true;
        };
        QVERIFY(alike());

        // Un trait sur le masque filtrant : l'autre objet le montre pendant le trait, et le reçoit au relâchement
        s->setEditingFilterMask(true);
        QVERIFY(s->editingFilterMask());
        w.tools().brush = startBrush(80, 1);
        w.tools().brush.smoothing.amount = 0;
        w.tools().foreground = Qt::black;
        w.setTool(Tool::Brush);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const img::Layer bent = d.layer(2);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(300, 450));
        QTRY_VERIFY_WITH_TIMEOUT(s->showsLive() && !s->computesLive(), 60000);
        const img::Layer begun = s->shownDocument().layer(2);
        QVERIFY(!sameValues(begun, bent) && sameValues(d.layer(2), bent));
        QTest::mouseMove(canvas, at(360, 480));
        QTRY_VERIFY_WITH_TIMEOUT(!sameValues(s->shownDocument().layer(2), begun) && !s->computesLive(), 60000);
        const img::Layer dosed = s->shownDocument().layer(2);
        QCOMPARE(s->history().index(), start + 1);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(360, 480));
        QTRY_VERIFY_WITH_TIMEOUT(rest(), 60000);
        QCOMPARE(s->history().index(), start + 2);
        QVERIFY(!sameValues(d.layer(2), bent) && alike());
        QVERIFY(sameValues(d.layer(2), dosed)); // ce que le trait montrait
        QCOMPARE(int(img::placedFilterMask(d.layer(2)).value(960, 480)), 0);
        s->setEditingFilterMask(false);
        s->undo();
        QVERIFY(sameValues(d.layer(2), bent));
        s->undo();
        QVERIFY(sameValues(d.layer(2), other));
        s->setUnsaved(false);
    }

    // Les filtres dynamiques d'un grand objet lié se calculent après l'état, et l'y rejoignent
    void propertyLinkFilters()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(1200, 800, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        for (const int x : {100, 700}) {
            s->addLayer();
            d.activeLayer()->pixels.fillRect({x, 200, 300, 300}, {200, 60, 20, 255});
            s->commit(QStringLiteral("Carré"));
            w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        }
        s->setLayerSelection({1, 2}, 1);
        QVERIFY(s->linkByProperty(img::ShareFilters));
        s->setActiveLayer(1);
        const int step = s->history().index();
        w.command(QStringLiteral("image.adjustments.invert"))->trigger();
        QTRY_COMPARE_WITH_TIMEOUT(s->history().index(), step + 1, 60000);
        QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
        QCOMPARE(d.layer(2).smart->filters.size(), size_t(1));
        QCOMPARE(d.layer(2).pixelAt(800, 300), d.layer(1).pixelAt(200, 300));
        QVERIFY(d.layer(2).pixelAt(800, 300).r < 60);
        s->undo();
        QVERIFY(d.layer(2).smart->filters.empty() && d.layer(2).pixelAt(800, 300).r == 200);
        s->redo(); // l'état a reçu le rendu
        QCOMPARE(d.layer(2).smart->filters.size(), size_t(1));
        QVERIFY(d.layer(2).pixelAt(800, 300).r < 60);
        // Un réglage en cours, comme celui d'une boîte : l'autre objet se montre déjà avec, l'état le reçoit ensuite
        QTRY_VERIFY(!s->computesLive() && !s->showsLive());
        QVERIFY(img::editSmartFilters(d.layer(1), d.bounds(), [](img::SmartObject& sm) { sm.filters.clear(); }));
        emit s->pixelsChanged(s->docRect());
        QTRY_VERIFY_WITH_TIMEOUT(s->showsLive() && !s->computesLive(), 60000);
        const img::Layer shown = s->shownDocument().layer(2);
        QVERIFY(shown.smart->filters.empty() && shown.pixelAt(800, 300).r == 200 && d.layer(2).smart->filters.size() == 1 && d.layer(2).pixelAt(800, 300).r < 60);
        s->commit(QStringLiteral("Filtres"));
        QTRY_VERIFY_WITH_TIMEOUT(!s->isLate() && !s->showsLive(), 60000);
        QVERIFY(d.layer(2).smart->filters.empty() && sameValues(d.layer(2), shown));
        s->setUnsaved(false);
    }

    void copyOneColorChannel()
    {
        // Rouge, Vert ou Bleu ciblé : Copier, Couper et Coller ne touchent que cette couche (PhotoCraft #2307, #2698, #29072, #29304)
        for (const auto mode : {img::ColorMode::Rgb, img::ColorMode::Cmyk})
            for (const auto sample : {img::SampleType::U8, img::SampleType::U16, img::SampleType::F32}) {
                if (mode == img::ColorMode::Cmyk && sample == img::SampleType::F32) continue;
                const QByteArray where = QByteArray::number(int(mode)) + '/' + QByteArray::number(int(sample));
                img::Document doc(40, 30);
                doc.addLayer("Calque");
                doc.layer(0).pixels.fillRect({0, 0, 20, 30}, {200, 40, 90, 255});
                doc.layer(0).pixels.fillRect({20, 0, 10, 30}, {100, 20, 45, 128}); // le même, à moitié opaque
                if (mode != img::ColorMode::Rgb) QVERIFY(img::convertMode(doc, mode, false, "Arrière-plan"));
                if (sample != img::SampleType::U8) QVERIFY(img::convertDepth(doc, sample, false, "Arrière-plan", "Fusion"));
                const int n = doc.color.format.channels();
                Session s(std::move(doc), QStringLiteral("Nouveau"));
                const auto px = [&](int x, int y) {
                    std::vector<float> v(size_t(n), 0.f);
                    img::readNative(s.doc().layer(0).pixels, s.doc().color, {x, y, 1, 1}, v.data());
                    return v;
                };
                const auto near = [](float a, float b) { return std::abs(a - b) < 0.01f; };
                const std::vector<float> was = px(5, 5), half = px(25, 5);
                s.selectChannel(0, false);
                s.selectMask(img::Mask::rect(40, 30, {0, 0, 40, 10}), QStringLiteral("Sélection"));
                QImage image;
                QPoint origin;
                const img::PixelClip clip = s.copyChannels(&image, &origin);
                QVERIFY2(!clip.empty() && clip.components.empty(), where);
                QCOMPARE(image.size(), QSize(40, 10));
                QCOMPARE(qAlpha(image.pixel(5, 5)), 255);
                QVERIFY2(std::abs(qAlpha(image.pixel(25, 5)) - 128) <= 1, where);
                QCOMPARE(qAlpha(image.pixel(35, 5)), 0);
                QCOMPARE(image.pixelColor(5, 5).red(), image.pixelColor(5, 5).blue());
                // Collée dans la deuxième couche : elle seule change, à moitié là où la copie est à moitié opaque
                s.selectChannel(1, false);
                Session::PastePlacement at;
                at.origin = QPoint(0, 0);
                at.inPlace = true;
                s.pasteImage(image, at, 0, &clip);
                QCOMPARE(s.doc().layerCount(), 1);
                const std::vector<float> now = px(5, 5), mid = px(25, 5);
                QVERIFY2(near(now[1], was[0]), where + QByteArray::number(now[1]) + ' ' + QByteArray::number(was[0]));
                QVERIFY2(near(mid[1], (half[0] + half[1]) / 2), where + QByteArray::number(mid[1]));
                for (int k = 0; k < n; ++k)
                    if (k != 1) QVERIFY2(near(now[size_t(k)], was[size_t(k)]) && near(mid[size_t(k)], half[size_t(k)]), where + QByteArray::number(k));
                QCOMPARE(px(5, 20), was); // hors de la copie
                QCOMPARE(int(s.doc().selection().at(5, 5)), 255);
                QVERIFY(std::abs(int(s.doc().selection().at(25, 5)) - 128) <= 1);
                QCOMPARE(int(s.doc().selection().at(35, 5)), 0);
                // Effacer : l'arrière-plan dans cette couche, sans rendre le calque transparent
                s.selectMask(img::Mask::rect(40, 30, {0, 0, 10, 10}), QStringLiteral("Sélection"));
                QVERIFY(s.clearSelected(QStringLiteral("Effacer"), {255, 255, 255, 255}));
                const std::vector<float> cut = px(5, 5);
                QVERIFY2(near(cut[1], mode == img::ColorMode::Cmyk ? 0.f : 1.f), where + QByteArray::number(cut[1]));
                QVERIFY2(near(cut[0], was[0]) && near(cut[size_t(n) - 1], 1.f), where);
                // Deux couches : chacune la sienne, et leur nombre doit être le même
                s.selectChannel(0, false);
                s.selectChannel(1, true);
                const std::vector<float> from = px(5, 5);
                const img::PixelClip two = s.copyChannels(&image, &origin);
                QCOMPARE(two.components, (std::vector<int>{0, 1}));
                s.selectChannel(1, false);
                s.selectChannel(2, true);
                s.pasteImage(image, at, 0, &two);
                const std::vector<float> moved = px(5, 5);
                QVERIFY2(near(moved[1], from[0]) && near(moved[2], from[1]) && near(moved[0], from[0]), where);
                QSignalSpy refused(&s, &Session::refused);
                const int step = s.history().index();
                s.selectChannel(1, false);
                s.pasteImage(image, at, 0, &two);
                QCOMPARE(int(refused.size()), 1);
                QCOMPARE(s.history().index(), step);
                // Rien d'opaque : rien à copier
                s.selectMask(img::Mask::rect(40, 30, {32, 0, 5, 5}), QStringLiteral("Sélection"));
                QVERIFY(s.copyChannels(&image, &origin).empty());
            }
    }

    // Encres et couches : l'étape des options d'un ton direct, et la longueur des noms
    void spotChannelOptions()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        Session* s = w.newDocument(40, 30, true)->session();
        img::AlphaChannel ink;
        ink.name = "Encre";
        ink.spot = true;
        ink.color = {1, 0, 0};
        ink.plane = img::LayerMask(255);
        s->doc().channels = {ink};
        s->commit(QStringLiteral("Encre"));
        const auto ask = [&](const QString& name, int* limit = nullptr) {
            QTimer::singleShot(0, &w, [name, limit] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg && dlg->objectName() == QStringLiteral("channelOptions"));
                auto* line = dlg->findChild<QLineEdit*>(QStringLiteral("channelName"));
                if (limit) *limit = line->maxLength();
                line->setText(name);
                dlg->accept();
            });
            w.channelOptions(0);
        };
        // Rien de changé : aucune étape ; sinon la sienne (PhotoCraft #32123)
        const int before = s->history().index();
        int limit = 0;
        ask(QStringLiteral("Encre"), &limit);
        QCOMPARE(s->history().index(), before);
        QCOMPARE(limit, 255); // PhotoCraft #31188
        ask(QStringLiteral("Vernis"));
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(QString::fromStdString(s->history().label(before + 1)), QStringLiteral("Options de couche de ton direct"));
        // Devenue une couche alpha, ou l'inverse, elle montre le même gris (PhotoCraft #23040)
        img::AlphaChannel kind = s->doc().channels[0];
        s->doc().channels[0].plane.pixels.fillRect({0, 0, 10, 10}, {40, 40, 40, 255});
        kind.spot = false;
        QVERIFY(s->setChannelOptions(0, kind, QStringLiteral("Options de couche")));
        QCOMPARE(int(s->doc().channels[0].plane.value(5, 5)), 215);
        QCOMPARE(int(s->doc().channels[0].plane.value(30, 20)), 0);
        kind.spot = true;
        QVERIFY(s->setChannelOptions(0, kind, QStringLiteral("Options de couche")));
        QCOMPARE(int(s->doc().channels[0].plane.value(5, 5)), 40);
        QCOMPARE(int(s->doc().channels[0].plane.value(30, 20)), 255);
        s->jumpTo(before + 1);
        // Historique › Nouveau document : son premier état dit d'où il vient (PhotoCraft #30371)
        w.command(QStringLiteral("history.newDocument"))->trigger();
        QVERIFY(w.currentSession() != s);
        QCOMPARE(QString::fromStdString(w.currentSession()->history().label(0)), QStringLiteral("Dupliquer l'état"));
    }

    // Nouvelle disposition de repères : les paramètres prédéfinis (craft-libs), et le dernier validé qui revient (PhotoCraft 4fd852cdde)
    void guideLayoutPreset()
    {
        const auto forget = qScopeGuard([] { QSettings().remove(QStringLiteral("dialogs/guideLayout")); });
        QSettings().remove(QStringLiteral("dialogs/guideLayout"));
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        Session* s = w.newDocument(400, 300, true)->session();
        const auto open = [&](const std::function<void(QDialog*, QComboBox*)>& act) {
            QTimer::singleShot(0, &w, [act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { dlg->accept(); });
                auto* preset = dlg->findChild<QComboBox*>(QStringLiteral("guidePreset"));
                QVERIFY(preset && preset->isEnabled());
                act(dlg, preset);
            });
            w.command(QStringLiteral("view.newGuideLayout"))->trigger();
        };
        open([](QDialog* dlg, QComboBox* preset) {
            QCOMPARE(preset->currentIndex(), 0);
            preset->setCurrentIndex(1);
            QCOMPARE(dlg->findChild<QSpinBox*>(QStringLiteral("rowsCount"))->value(), 3);
        });
        QCOMPARE(s->doc().guides.size(), size_t(10)); // 5 colonnes : 6 repères ; 3 lignes : 4
        open([](QDialog* dlg, QComboBox* preset) {
            QCOMPARE(preset->currentIndex(), 1);
            QCOMPARE(dlg->findChild<QSpinBox*>(QStringLiteral("columnsCount"))->value(), 5);
            preset->setCurrentIndex(3);
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("columnsGutter"))->value(), 24.0);
            dlg->findChild<QSpinBox*>(QStringLiteral("columnsCount"))->setValue(6);
            QCOMPARE(preset->currentIndex(), 0); // un réglage à la main
        });
        open([](QDialog* dlg, QComboBox* preset) {
            QCOMPARE(preset->currentIndex(), 0);
            QCOMPARE(dlg->findChild<QSpinBox*>(QStringLiteral("columnsCount"))->value(), 6);
        });
    }

    void multichannelTargets()
    {
        // Multicouche : la couche suivante devient la cible, et la seule qui reste ne se cache pas (PhotoCraft #28413, #28414)
        const auto open = [] {
            img::Document doc(8, 8);
            doc.addLayer("Calque");
            doc.layer(0).pixels.fillRect({0, 0, 8, 8}, {200, 40, 30, 255});
            img::convertToMultichannel(doc, {"C", "M", "J", "N", "Alpha"}, "Arrière-plan");
            return doc;
        };
        Session s(open(), QStringLiteral("Nouveau"));
        const int base = img::alphaBase(s.doc());
        const auto names = [&] {
            QString out;
            for (const auto& c : s.doc().channels) out += QString::fromStdString(c.name);
            return out;
        };
        QCOMPARE(names(), QStringLiteral("CMJ"));
        s.selectChannel(base + 1, false);
        QVERIFY(s.deleteChannel(1));
        QCOMPARE(names(), QStringLiteral("CJ"));
        QCOMPARE(s.alphaTarget(), 1); // celle qui a pris sa place
        QVERIFY(s.doc().channels[1].visible);
        QVERIFY(s.deleteChannel(1));
        QCOMPARE(s.alphaTarget(), 0); // sinon la dernière
        QVERIFY(s.doc().channels[0].visible);
        QVERIFY(!s.canDeleteChannel(0) && !s.deleteChannel(0)); // la seule encre reste (PhotoCraft #28412)
        QCOMPARE(names(), QStringLiteral("C"));
        s.setChannelVisible(base, false);
        QVERIFY(s.doc().channels[0].visible);
        s.toggleQuickMask();
        s.setChannelVisible(base, false);
        QVERIFY(!s.doc().channels[0].visible);
        // Choisir la seule couche ou le masque ne change pas les yeux (PhotoCraft #28411)
        s.selectChannel(base, false);
        QCOMPARE(s.alphaTarget(), 0);
        QVERIFY(!s.doc().channels[0].visible && s.doc().channels[1].visible);
        QVERIFY(s.doc().alphaPicture);
        s.selectChannel(base + 1, false);
        QCOMPARE(s.alphaTarget(), 1);
        QVERIFY(!s.doc().channels[0].visible && s.doc().channels[1].visible);
        QVERIFY(!s.doc().alphaPicture);
        // Quitter puis revenir au mode Masque la montre sous le voile (PhotoCraft #28416), et le quitter suffit (#28415)
        s.toggleQuickMask();
        QVERIFY(s.doc().channels[0].visible);
        s.toggleQuickMask();
        QVERIFY(s.doc().channels[0].visible);
    }

    // Maj + clic ajoute une couche alpha à la composite sur l'Arrière-plan ; un trait peint les deux en un état (PhotoCraft #28560)
    void jointChannelTarget()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        QVERIFY(d.hasBackground());
        const int base = img::alphaBase(d);
        QVERIFY(s->newChannel(QStringLiteral("A")));
        QVERIFY(s->newChannel(QStringLiteral("B")));
        for (img::AlphaChannel& c : d.channels) c.plane = img::LayerMask(255);
        // La composite puis B, et B quitte la cible au second Maj + clic ; une deuxième couche alpha se choisit seule
        s->selectChannel(-1, false);
        QCOMPARE(s->jointAlpha(), -1);
        s->selectChannel(base + 1, true);
        QCOMPARE(s->jointAlpha(), 1);
        QVERIFY(s->allColorsTargeted() && d.channels[1].visible && !d.channels[0].visible && img::allColorsShown(d));
        s->selectChannel(base + 1, true);
        QCOMPARE(s->jointAlpha(), -1);
        QVERIFY(s->allColorsTargeted() && !d.channels[1].visible);
        s->selectChannel(base + 1, true);
        s->selectChannel(base, true);
        QCOMPARE(s->alphaTarget(), 0);
        QCOMPARE(s->jointAlpha(), -1);
        // Depuis la couche alpha, Maj + clic sur la composite ; le retirer laisse la couche alpha
        s->selectChannel(-1, true);
        QCOMPARE(s->jointAlpha(), 0);
        QVERIFY(s->allColorsTargeted());
        s->selectChannel(-1, true);
        QCOMPARE(s->alphaTarget(), 0);
        s->selectChannel(-1, true);
        // Le rang suit l'ordre des couches
        QVERIFY(s->moveChannel(0, 1));
        QCOMPARE(s->jointAlpha(), 1);
        canvas->zoomActual();
        w.setTool(Tool::Brush);
        w.tools().foreground = QColor(200, 30, 10);
        w.tools().background = QColor(20, 90, 200);
        img::BrushSettings& b = w.tools().activeBrush();
        b = img::BrushSettings{};
        b.size = 12;
        b.hardness = 1;
        b.smoothing.enabled = false;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto stroke = [&](double y) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(60, y));
            QTest::mouseMove(canvas, at(140, y));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(140, y));
        };
        const auto px = [&](int x, int y) { return d.layer(0).pixels.pixel(x, y); };
        const auto alpha = [&](size_t k, int x, int y) { return int(d.channels[k].plane.value(x, y)); };
        int step = s->history().index();
        stroke(50);
        QCOMPARE(s->history().index(), step + 1);
        QCOMPARE(int(px(100, 50).r), 200);
        QCOMPARE(alpha(1, 100, 50), 0); // noir, pas le gris du nuancier
        QCOMPARE(alpha(0, 100, 50), 255);
        s->undo();
        QCOMPARE(int(px(100, 50).g), 255);
        QCOMPARE(alpha(1, 100, 50), 255);
        s->redo();
        QCOMPARE(alpha(1, 100, 50), 0);
        // La Gomme : l'arrière-plan sur l'image, du blanc sur la couche alpha
        w.setTool(Tool::Eraser);
        w.tools().eraser = b;
        step = s->history().index();
        stroke(50);
        QCOMPARE(s->history().index(), step + 1);
        QCOMPARE(int(px(100, 50).b), 200);
        QCOMPARE(alpha(1, 100, 50), 255);
        // Un autre calque : l'image seule, et la cible jointe est oubliée
        s->addLayer();
        QCOMPARE(s->jointAlpha(), -1);
        s->selectChannel(base, true); // refusé hors de l'Arrière-plan : la couche seule
        QCOMPARE(s->alphaTarget(), 0);
        s->setActiveLayer(0);
        s->selectChannel(-1, false);
        QCOMPARE(s->jointAlpha(), -1);
    }

    // Toutes les encres d'un document Multicouche ciblées ensemble : la cible, ses couleurs, les commandes d'une seule couche
    // (PhotoCraft #28469, #19850)
    void allInksTarget()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        Session* s = canvas->session();
        const img::Document& d = s->doc();
        QVERIFY(s->newChannel(QStringLiteral("A")));
        s->selectChannel(-1, false);
        w.command(QStringLiteral("image.mode.multichannel"))->trigger();
        QCOMPARE(d.color.format.mode, img::ColorMode::Multichannel);
        QVERIFY(s->allInks());
        QCOMPARE(s->inkCount(), 3);
        QVERIFY(d.channels[0].visible && d.channels[1].visible && d.channels[2].visible && !d.channels[3].visible);
        const auto rows = [&] {
            QString out;
            QListWidget* list = nullptr; // le panneau peut flotter hors de la fenêtre
            for (QWidget* x : QApplication::allWidgets())
                if (x->objectName() == QStringLiteral("channelList")) list = qobject_cast<QListWidget*>(x);
            for (int i = 0; list && i < list->count(); ++i) out += list->item(i)->data(Qt::UserRole + 3).toBool() ? QLatin1Char('1') : QLatin1Char('0');
            return out;
        };
        QTRY_COMPARE(rows(), QStringLiteral("1110"));
        // Leur propre paire de couleurs : noir sur blanc
        QTRY_COMPARE(w.tools().colorPair, ToolState::ColorPair::Inks);
        QCOMPARE(w.tools().foreground, QColor(Qt::black));
        w.tools().foreground = QColor(10, 20, 30);
        for (const char* id : {"image.adjustments.levels", "image.adjustments.invert", "image.autoColor", "edit.freeTransform", "edit.copy", "image.applyImage", "filter.stylize.solarize"})
            QVERIFY2(!w.command(QLatin1String(id))->isEnabled(), id);
        // Une encre seule : la paire des couches, et les commandes reviennent
        const int base = img::alphaBase(d);
        s->selectChannel(base + 1, false);
        QVERIFY(!s->allInks());
        QTRY_COMPARE(w.tools().colorPair, ToolState::ColorPair::Mask);
        QVERIFY(w.command(QStringLiteral("image.adjustments.levels"))->isEnabled());
        w.command(QStringLiteral("channel.target.composite"))->trigger();
        QVERIFY(s->allInks());
        QVERIFY(d.channels[0].visible && d.channels[2].visible && !d.channels[3].visible);
        QTRY_COMPARE(w.tools().foreground, QColor(10, 20, 30));
        // Le mode Masque la suspend ; une seule encre n'est plus qu'une couche
        s->toggleQuickMask();
        QVERIFY(!s->allInks());
        s->toggleQuickMask();
        QVERIFY(s->allInks());
        QVERIFY(s->deleteChannel(2) && s->allInks());
        QVERIFY(s->deleteChannel(1) && !s->allInks());
        QCOMPARE(s->alphaTarget(), 0);
        s->undo();
        s->undo();
        QVERIFY(s->allInks());
        // Convertir garde la couche de couleur ciblée, son encre, et la couche alpha
        while (d.color.format.mode != img::ColorMode::Rgb && s->history().canUndo()) s->undo();
        QCOMPARE(d.color.format.mode, img::ColorMode::Rgb);
        s->selectChannel(2, false);
        w.command(QStringLiteral("image.mode.multichannel"))->trigger();
        QCOMPARE(s->alphaTarget(), 2);
        QVERIFY(!s->allInks());
        s->undo();
        s->selectChannel(img::alphaBase(d), false);
        w.command(QStringLiteral("image.mode.multichannel"))->trigger();
        QCOMPARE(s->alphaTarget(), 3);
    }

    // Peindre et remplir toutes les encres : le même gris dans chacune, en un seul état (PhotoCraft #17479, #17684, #25358, #27178)
    void allInksPaintAndFill()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        Session* s = canvas->session();
        const img::Document& d = s->doc();
        w.command(QStringLiteral("image.mode.multichannel"))->trigger();
        QVERIFY(s->allInks());
        const auto ink = [&](int x, int y) { return QList<int>{d.channels[0].plane.value(x, y), d.channels[1].plane.value(x, y), d.channels[2].plane.value(x, y)}; };
        const auto all = [](int v) { return QList<int>{v, v, v}; };
        int step = s->history().index();
        const auto one = [&] { return s->history().index() == ++step; };
        QVERIFY(s->fill(toToolColor(QColor(200, 30, 30)), {}, QStringLiteral("Remplir")) && one());
        QCOMPARE(ink(100, 80), all(255 - 81)); // 82 mesuré, à un niveau près
        QVERIFY(!w.command(QStringLiteral("edit.fade"))->isEnabled());
        img::FillOptions half;
        half.halfGray = true;
        QVERIFY(s->fill(toToolColor(QColor(128, 128, 128)), half, QStringLiteral("Remplir")) && one());
        QCOMPARE(ink(100, 80), all(127));
        img::FillOptions multiply;
        multiply.mode = img::BlendMode::Multiply; // sur le ton : 128 × 82 / 255
        QVERIFY(s->fill(toToolColor(QColor(200, 30, 30)), multiply, QStringLiteral("Remplir")) && one());
        QCOMPARE(ink(100, 80), all(255 - 41));
        // Un motif : la première encre, les autres blanches
        const img::Pattern black{.name = "n", .width = 1, .height = 1, .rgba = {0, 0, 0, 255}};
        QVERIFY(s->fill({}, {}, QStringLiteral("Remplir"), &black) && one());
        QCOMPARE(ink(100, 80), (QList<int>{255, 0, 0}));
        QVERIFY(!s->fillHistory({}, QStringLiteral("Remplir")).isEmpty());
        QVERIFY(s->fill(toToolColor(Qt::white), {}, QStringLiteral("Remplir")) && one());

        canvas->zoomActual();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto press = [&](double y) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(60, y));
            QTest::mouseMove(canvas, at(140, y));
        };
        const auto release = [&](double y) { QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(140, y)); };
        const auto plain = [&](img::BrushSettings& b) {
            b = img::BrushSettings{};
            b.size = 12;
            b.hardness = 1;
            b.smoothing.enabled = false;
        };
        w.setTool(Tool::Brush);
        plain(w.tools().activeBrush());
        w.tools().foreground = QColor(255, 0, 0);
        w.tools().background = QColor(128, 128, 128);
        press(30);
        QCOMPARE(ink(100, 30), all(255 - 107)); // toutes se voient avant le relâchement
        release(30);
        QVERIFY(one());
        QCOMPARE(ink(100, 30), all(255 - 107));
        w.setTool(Tool::Eraser);
        plain(w.tools().eraser);
        press(50);
        release(50);
        QVERIFY(one());
        QCOMPARE(ink(100, 50), all(255 - 105));
        s->undo();
        QCOMPARE(ink(100, 50), all(0));
        s->redo();
        // Un outil de retouche se rejoue sur les autres encres au relâchement
        w.setTool(Tool::Smudge);
        plain(w.tools().activeBrush());
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(100, 30));
        QTest::mouseMove(canvas, at(100, 45));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(100, 45));
        QVERIFY(one());
        QVERIFY(ink(100, 40)[0] > 0);
        QCOMPARE(ink(100, 40), all(ink(100, 40)[0]));
        // Refus : la Forme d'historique artistique ; la Gomme en 16 bits
        QSignalSpy refused(canvas, &CanvasWidget::refused);
        w.setTool(Tool::ArtHistoryBrush);
        press(70);
        release(70);
        QCOMPARE(refused.count(), 1);
        w.command(QStringLiteral("image.mode.bits16"))->trigger();
        QVERIFY(s->allInks());
        w.setTool(Tool::Eraser);
        press(70);
        release(70);
        QCOMPARE(refused.count(), 2);
        QVERIFY(s->fill(toToolColor(QColor(200, 30, 30)), {}, QStringLiteral("Remplir")));
        QCOMPARE(ink(100, 80), all(255 - 81));
    }

    // Coller avec toutes les encres ciblées fait un calque et laisse les encres ; une seule encre ciblée reçoit le collage (PhotoCraft)
    void allInksPaste()
    {
        MainWindow w;
        const auto red = [] {
            QImage image(10, 8, QImage::Format_ARGB32);
            image.fill(QColor(200, 40, 30));
            return image;
        };
        for (const char* depth : {"image.mode.bits8", "image.mode.bits16"}) {
            Session* s = w.newDocument(60, 40, true)->session();
            const img::Document& d = s->doc();
            w.command(QLatin1String(depth))->trigger();
            w.command(QStringLiteral("image.mode.multichannel"))->trigger();
            QVERIFY(s->allInks());
            QPoint at(30, 20); // un point du collage, posé au milieu de la vue
            const auto inks = [&] { return QList<int>{d.channels[0].plane.value(at.x(), at.y()), d.channels[1].plane.value(at.x(), at.y()), d.channels[2].plane.value(at.x(), at.y())}; };
            const QList<int> none{0, 0, 0};
            QApplication::clipboard()->setImage(red());
            QTRY_VERIFY(w.command(QStringLiteral("edit.paste"))->isEnabled());
            const int step = s->history().index(), layers = d.layerCount();
            w.command(QStringLiteral("edit.paste"))->trigger();
            QCOMPARE(s->history().index(), step + 1);
            QCOMPARE(d.layerCount(), layers + 1);
            at = {d.activeLayer()->x + 5, d.activeLayer()->y + 4};
            QCOMPARE(inks(), none);
            QVERIFY(s->allInks());
            const QColor seen = s->render().pixelColor(at);
            QVERIFY(std::abs(seen.red() - 200) <= 1 && std::abs(seen.green() - 40) <= 1 && std::abs(seen.blue() - 30) <= 1);
            s->undo();
            QCOMPARE(d.layerCount(), layers);
            // Coller dedans : un calque masqué
            s->selectMask(img::Mask::rect(60, 40, {25, 16, 5, 8}), QStringLiteral("Sélection"));
            QTRY_VERIFY(w.command(QStringLiteral("edit.pasteSpecial.pasteInto"))->isEnabled());
            w.command(QStringLiteral("edit.pasteSpecial.pasteInto"))->trigger();
            QCOMPARE(d.layerCount(), layers + 1);
            QVERIFY(d.activeLayer()->mask);
            at = {27, 20};
            QCOMPARE(inks(), none);
            s->undo();
            // Une seule encre, au milieu de la sélection
            s->selectChannel(img::alphaBase(d) + 1, false);
            w.command(QStringLiteral("edit.paste"))->trigger();
            QCOMPARE(d.layerCount(), layers);
            QVERIFY(inks()[0] == 0 && inks()[1] > 0 && inks()[2] == 0);
        }
    }

    // Huit filtres prennent toutes les encres en un seul état (PhotoCraft #27246)
    void allInksFilters()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        Session* s = canvas->session();
        const img::Document& d = s->doc();
        w.command(QStringLiteral("image.mode.multichannel"))->trigger();
        for (const char* id : {"filter.blur.boxBlur", "filter.blur.gaussianBlur", "filter.blur.motionBlur", "filter.blur.radialBlur", "filter.blur.shapeBlur",
                               "filter.blur.surfaceBlur", "filter.distort.displace", "filter.distort.pinch"})
            QVERIFY2(w.command(QLatin1String(id))->isEnabled(), id);
        QVERIFY(!w.command(QStringLiteral("filter.noise.addNoise"))->isEnabled());
        s->doc().setSelection(img::Mask::rect(60, 40, {0, 0, 30, 40}));
        QVERIFY(s->fill(toToolColor(Qt::black), {}, QStringLiteral("Remplir")));
        s->deselect();
        const auto ink = [&](size_t k) { return int(d.channels[k].plane.value(29, 20)); };
        QCOMPARE(ink(2), 255);
        const int step = s->history().index();
        bool shown = false;
        const auto answer = [&](bool ok) {
            QTimer::singleShot(0, &w, [&, ok] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                QTRY_VERIFY(ink(0) < 255);
                shown = ink(1) == ink(0) && ink(2) == ink(0);
                ok ? dlg->accept() : dlg->reject();
            });
            w.command(QStringLiteral("filter.blur.boxBlur"))->trigger();
        };
        answer(false);
        QVERIFY(shown);
        QCOMPARE(ink(0), 255);
        QCOMPARE(ink(2), 255);
        QCOMPARE(s->history().index(), step);
        answer(true);
        QCOMPARE(s->history().index(), step + 1);
        const int once = ink(0);
        QVERIFY(once < 255);
        QCOMPARE(ink(1), once);
        QCOMPARE(ink(2), once);
        const auto row = [&](size_t k) {
            QList<int> v;
            for (int x = 0; x < 60; ++x) v += d.channels[k].plane.value(x, 20);
            return v;
        };
        const QList<int> first = row(0);
        QVERIFY(!w.command(QStringLiteral("edit.fade"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("filter.noise.median"))->isEnabled()); // depuis, sur toutes les encres aussi
        QVERIFY(!w.command(QStringLiteral("filter.noise.despeckle"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("filter.lastFilter"))->isEnabled());
        w.command(QStringLiteral("filter.lastFilter"))->trigger();
        QCOMPARE(s->history().index(), step + 2);
        QVERIFY(row(0) != first);
        QCOMPARE(row(1), row(0));
        QCOMPARE(row(2), row(0));
        s->undo();
        s->undo();
        QCOMPARE(ink(2), 255);
        // Soufflerie aussi (PhotoCraft #32467) : un seul état, et la même graine pour chaque encre
        const int still = s->history().index();
        const auto whole = [&](size_t k) { // seules quelques lignes sont soufflées
            QList<int> v;
            for (int y = 0; y < 40; ++y)
                for (int x = 0; x < 60; ++x) v += d.channels[k].plane.value(x, y);
            return v;
        };
        const QList<int> before = whole(0);
        const auto forget = qScopeGuard([] { QSettings().remove(QStringLiteral("filter/windDirection")); });
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            for (auto* b : dlg->findChildren<QRadioButton*>()) // le bord ne s'assombrit que de ce côté
                if (b->text() == QStringLiteral("De la gauche")) b->setChecked(true);
            dlg->accept();
        });
        w.command(QStringLiteral("filter.stylize.wind"))->trigger();
        QCOMPARE(s->history().index(), still + 1);
        QVERIFY(whole(0) != before);
        QCOMPARE(whole(1), whole(0));
        QCOMPARE(whole(2), whole(0));
    }

    // Vignettes des calques de pixels : à la largeur des pixels tant que la correction du format est active (PhotoCraft #27931)
    void layerThumbnailsFollowPixelAspect()
    {
        QSettings().remove(QStringLiteral("layers/thumbnailSize"));
        QSettings().remove(QStringLiteral("layers/clipThumbnails"));
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        Session* s = canvas->session();
        auto* panel = w.findChild<LayersPanel*>();
        auto* list = panel->findChild<QListWidget*>();
        QVERIFY(list && list->count() == 1);
        const auto size = [&] { return list->item(0)->data(Qt::DecorationRole).value<QPixmap>().size(); };
        const QSize square = size();
        QVERIFY(std::abs(square.width() * 3 - square.height() * 4) <= 2); // arrondie au pixel
        s->setPixelAspect(2, {}, QStringLiteral("Format des pixels"));
        QTRY_VERIFY(size().width() * 3 >= size().height() * 7);
        QCOMPARE(size().width(), square.width());
        s->setPixelAspect(.1, {}, QStringLiteral("Format des pixels"));
        QTRY_VERIFY(size().width() * 7 < size().height() * 1 + 7);
        panel->setThumbnails(panel->thumbnailSize(), true); // aux limites du calque : pixels carrés
        QCOMPARE(size(), square);
        panel->setThumbnails(panel->thumbnailSize(), false);
        panel->setPixelStretch(1); // Affichage › Correction du format des pixels, désactivée
        QCOMPARE(size(), square);
        QSettings().remove(QStringLiteral("layers/thumbnailSize"));
        QSettings().remove(QStringLiteral("layers/clipThumbnails"));
    }

    // Sur le canevas, un pixel semi-transparent se mêle au damier en lumière linéaire (PhotoCraft #25999)
    void checkerLinearLight()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(64, 32, false);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 16, 32}, {255, 0, 0, 128});
        s->doc().layer(0).pixels.fillRect({32, 0, 48, 32}, {255, 0, 0, 255});
        emit s->pixelsChanged(QRect(0, 0, 64, 32));
        const auto kept = Checkerboard::current;
        const auto restore = qScopeGuard([&] { Checkerboard::current = kept; });
        Checkerboard::current = {};
        for (const double ratio : {1.0, 1.25, 2.0}) {
            QImage im(QSize(int(80 * ratio), int(80 * ratio)), QImage::Format_ARGB32_Premultiplied);
            im.setDevicePixelRatio(ratio);
            im.fill(Qt::black);
            for (const bool turned : {false, true}) {
                {
                    QPainter p(&im);
                    if (turned) {
                        p.translate(32, 0);
                        p.rotate(90);
                    }
                    canvas->paintPictureAt(p, QPointF(0, 0), 1, QRect(0, 0, 64, 32));
                }
                const auto at = [&](double x, double y) { return im.pixelColor((turned ? QPointF(32 - y, x) * ratio : QPointF(x, y) * ratio).toPoint()); };
                const auto near = [](QColor c, int r, int v) { return std::abs(c.red() - r) <= 2 && std::abs(c.green() - v) <= 1 && c.green() == c.blue(); };
                QVERIFY(near(at(4, 4), 255, 187));  // case blanche ; 127 en mélangeant les valeurs codées
                QVERIFY(near(at(12, 4), 231, 149)); // case grise, 204
                QCOMPARE(at(20, 4), QColor(Qt::white));
                QCOMPARE(at(28, 4), QColor(204, 204, 204));
                QCOMPARE(at(40, 4), QColor(255, 0, 0));
            }
            QCOMPARE(im.pixelColor(QPoint(int(72 * ratio), int(72 * ratio))), QColor(Qt::black));
        }
    }

    // Remplir le tracé en mode Bitmap : noir ou blanc seulement, à partir de 50 % (PhotoCraft #29262)
    void bitmapFillPath()
    {
        img::Document doc(32, 8);
        doc.color.format = {img::ColorMode::Bitmap, img::SampleType::U8};
        doc.addLayer("Arrière-plan");
        doc.layer(0).pixels.fillRect(doc.bounds(), {255, 255, 255, 255});
        img::Path path;
        img::Subpath box;
        box.closed = true;
        box.knots = {img::Knot::corner(10.3, 0), img::Knot::corner(20, 0), img::Knot::corner(20, 8), img::Knot::corner(10.3, 8)};
        path.subpaths = {box};
        doc.paths.push_back({"Tracé 1", path, false});
        Session s(std::move(doc), QStringLiteral("Nouveau"));
        const auto gray = [&](int x) { return int(s.doc().layer(0).pixels.pixel(x, 4).r); };
        img::FillOptions o;
        o.opacity = 0.4f;
        s.fillPath(0, img::Rgba8{0, 0, 0, 255}, o, 0, true);
        QVERIFY(gray(9) == 255 && gray(10) == 255 && gray(15) == 255);
        o.opacity = 0.6f;
        QVERIFY(s.fillPath(0, img::Rgba8{0, 0, 0, 255}, o, 0, true));
        QVERIFY(gray(9) == 255 && gray(10) == 0 && gray(19) == 0 && gray(20) == 255);
        // Edition › Remplir suit la même règle, sélection adoucie comprise
        img::Mask soft = img::Mask::rect(32, 8, {24, 0, 4, 8});
        soft = img::featherSelection(soft, 1, false);
        s.selectMask(soft, QStringLiteral("Sélection"));
        QVERIFY(s.fill(img::Rgba8{0, 0, 0, 255}, o, QStringLiteral("Remplir")));
        for (int x = 0; x < 32; ++x) QVERIFY(gray(x) == 0 || gray(x) == 255);
        QCOMPARE(gray(25), 0);
        QCOMPARE(gray(31), 255);
    }

    // Options de fusion d'un filtre dynamique : les modes grisés suivent le document (PhotoCraft #26619)
    void smartFilterModes()
    {
        MainWindow w;
        Session* s = w.newDocument(16, 16, false)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 16, 16}, {60, 60, 60, 255});
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        const int at = s->doc().active();
        QVERIFY(s->doc().layer(at).smart);
        img::SmartFilter f;
        f.name = "Négatif";
        f.blend = img::BlendMode::Luminosity;
        auto smart = std::make_shared<img::SmartObject>(*s->doc().layer(at).smart);
        smart->filters.push_back(f);
        s->doc().layer(at).smart = smart;
        const auto greyed = [&] {
            int count = -1;
            bool normal = false;
            QTimer::singleShot(0, this, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                auto* mode = dlg ? dlg->findChild<QComboBox*>(QStringLiteral("smartFilterMode")) : nullptr;
                if (!mode) return;
                count = 0;
                const auto* items = qobject_cast<const QStandardItemModel*>(mode->model());
                for (int i = 0; i < mode->count(); ++i)
                    if (mode->itemData(i).isValid() && !items->item(i)->isEnabled()) ++count;
                normal = blendModeOf(mode) == img::BlendMode::Normal;
                dlg->reject();
            });
            w.smartFilterBlendingOptions(at, 0);
            return std::pair(count, normal);
        };
        using Mode = img::ColorMode;
        using Depth = img::SampleType;
        for (const auto& [format, count, normal] : std::initializer_list<std::tuple<img::PixelFormat, int, bool>>{
                 {{Mode::Rgb, Depth::U8}, 0, false}, {{Mode::Grayscale, Depth::U8}, 6, true}, {{Mode::Lab, Depth::U8}, 8, false},
                 {{Mode::Rgb, Depth::F32}, 12, false}, {{Mode::Grayscale, Depth::U16}, 0, false}, {{Mode::Lab, Depth::U16}, 0, false}}) {
            s->doc().color.format = format;
            const auto shown = greyed();
            QCOMPARE(shown.first, count);
            QCOMPARE(shown.second, normal);
        }
        QVERIFY(s->doc().layer(at).smart->filters[0].blend == img::BlendMode::Luminosity); // Annuler garde le mode
        s->doc().color.format = {};
    }

    void spotGradientTone()
    {
        // Une couche de ton direct garde de l'encre : le dégradé se pose sur son ton (PhotoCraft #27163)
        img::Document doc(800, 20);
        doc.addLayer("Arrière-plan");
        doc.layer(0).pixels.fillRect(doc.bounds(), {255, 255, 255, 255});
        Session s(std::move(doc), QStringLiteral("Nouveau"));
        img::AlphaChannel c;
        c.name = "Encre";
        c.spot = true;
        c.plane.pixels.fillRect({0, 0, 800, 20}, {128, 128, 128, 255});
        s.doc().channels.push_back(c);
        s.selectChannel(img::alphaBase(s.doc()), false);
        QVERIFY(s.spotTarget());
        const auto ink = [&](int x) { return int(s.doc().channels[0].plane.value(x, 10)); };
        img::GradientOptions o;
        o.from = {0, 0, 0, 255};
        o.to = {255, 255, 255, 255};
        o.dither = false;
        o.fill.mode = img::BlendMode::Multiply;
        s.selectMask(img::Mask::rect(800, 20, {20, 0, 780, 20}), QStringLiteral("Sélection"));
        QVERIFY(s.gradient({100, 10}, {700, 10}, o));
        QCOMPARE(ink(50), 255);  // produit avec du noir : encre pleine
        QCOMPARE(ink(750), 128); // avec du blanc : rien ne change
        QCOMPARE(ink(10), 128);  // hors de la sélection
        o.fill.mode = img::BlendMode::Normal;
        QVERIFY(s.gradient({100, 10}, {700, 10}, o));
        QCOMPARE(ink(50), 255);
        QCOMPARE(ink(750), 0);
        QVERIFY(std::abs(ink(400) - 128) <= 1);
    }

    // Le noir est de l'encre pleine : modes de fusion et motifs se posent sur le ton d'un ton direct (PhotoCraft #28466)
    void spotPaintTone()
    {
        for (const img::SampleType sample : {img::SampleType::U8, img::SampleType::U16}) {
            MainWindow w;
            w.resize(1200, 800);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            CanvasWidget* canvas = w.newDocument(80, 40, false);
            Session* s = canvas->session();
            if (sample == img::SampleType::U16) {
                w.command(QStringLiteral("image.mode.bits16"))->trigger();
                QCOMPARE(s->doc().color.format.sample, sample);
            }
            QVERIFY(s->newChannel(QStringLiteral("Encre")));
            s->doc().channels[0].spot = true;
            s->selectChannel(img::alphaBase(s->doc()), false);
            QVERIFY(s->spotTarget());
            const auto ink = [&](int x = 40, int y = 20) { return int(s->doc().channels[0].plane.value(x, y)); };
            constexpr img::Rgba8 black{0, 0, 0, 255}, white{255, 255, 255, 255}, light{191, 191, 191, 255};
            const auto start = [&] { return s->fill(light, {}, QStringLiteral("Départ")) && std::abs(ink() - 64) <= 1; };
            using M = img::BlendMode;
            struct Case { M mode; img::Rgba8 color; int want; };
            const Case cases[] = {{M::Darken, black, 255}, {M::Darken, white, 64}, {M::Lighten, white, 0}, {M::Lighten, black, 64}, {M::Multiply, black, 255}, {M::Screen, white, 0}, {M::Normal, black, 255}};
            for (const Case& c : cases) {
                QVERIFY(start());
                img::FillOptions o;
                o.mode = c.mode;
                s->fill(c.color, o, QStringLiteral("Remplir"));
                QVERIFY2(std::abs(ink() - c.want) <= 1, qPrintable(QStringLiteral("remplir %1 : %2, attendu %3").arg(int(c.mode)).arg(ink()).arg(c.want)));
                QVERIFY(start());
                w.setTool(Tool::Brush);
                w.tools().brush = {.size = 20, .hardness = 1};
                w.tools().brush.mode = c.mode;
                w.tools().foreground = QColor(c.color.r, c.color.g, c.color.b);
                QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({40, 20}).toPoint());
                QVERIFY2(std::abs(ink() - c.want) <= 1, qPrintable(QStringLiteral("pinceau %1 : %2, attendu %3").arg(int(c.mode)).arg(ink()).arg(c.want)));
                QVERIFY(std::abs(ink(5, 5) - 64) <= 1);
            }
            // Un motif noir et blanc : le noir en encre pleine
            img::Pattern p;
            p.width = 2;
            p.height = 1;
            p.rgba = {0, 0, 0, 255, 255, 255, 255, 255};
            QVERIFY(start());
            QVERIFY(s->fill(black, {}, QStringLiteral("Motif"), &p));
            QCOMPARE(ink(40), 255);
            QCOMPARE(ink(41), 0);
            // Le Tampon de motif aussi, en Normal comme en Obscurcir
            for (const M mode : {M::Normal, M::Darken}) {
                QVERIFY(start());
                w.setTool(Tool::PatternStamp);
                w.tools().patternStampPattern = p;
                w.tools().patternStamp = {.size = 20, .hardness = 1};
                w.tools().patternStamp.mode = mode;
                QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({40, 20}).toPoint());
                QCOMPARE(ink(40), 255);
                QVERIFY(std::abs(ink(41) - (mode == M::Normal ? 0 : 64)) <= 1);
            }
            s->markSaved({});
        }
    }

    void brushGestures()
    {
        // Alt + glisser droit règle la taille et la dureté ; Maj + Alt + clic droit maintenu ouvre le sélecteur de couleurs
        // (PhotoCraft brush_resize.rs, color_hud.rs)
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        Session* s = canvas->session();
        QTRY_VERIFY(canvas->width() > 50);
        const int step = s->history().index();
        const auto send = [&](QEvent::Type type, QPointF at, Qt::MouseButton button, Qt::KeyboardModifiers mods) {
            QMouseEvent e(type, at, canvas->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : button,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : button, mods);
            QApplication::sendEvent(canvas, &e);
        };
        const QPointF c = canvas->fromDoc({200, 150});
        w.setTool(Tool::Eraser);
        img::BrushSettings& b = w.tools().eraser;
        b.size = 20;
        b.hardness = 0;
        send(QEvent::MouseButtonPress, c, Qt::RightButton, Qt::AltModifier);
        send(QEvent::MouseMove, c + QPointF(40, 50), Qt::RightButton, Qt::AltModifier);
        QCOMPARE(b.size, static_cast<float>(20 + 80 / canvas->zoom())); // avec sa fraction (PhotoCraft #16793)
        QCOMPARE(b.hardness, 0.13f); // 0,25 % par point d'écran
        QVERIFY(canvas->resizeText().contains(QStringLiteral("Dureté : 13 %")));
        QContextMenuEvent menu(QContextMenuEvent::Mouse, c.toPoint(), canvas->mapToGlobal(c.toPoint()));
        send(QEvent::MouseButtonRelease, c + QPointF(40, 50), Qt::RightButton, Qt::AltModifier);
        QApplication::sendEvent(canvas, &menu); // pas de menu ni de liste des formes après le geste
        QVERIFY(!QApplication::activePopupWidget());
        const float reached = b.size;
        send(QEvent::MouseMove, c, Qt::NoButton, Qt::AltModifier);
        QCOMPARE(b.size, reached);
        w.tools().eraserMode = EraserMode::Block; // un pavé ne change pas
        send(QEvent::MouseButtonPress, c, Qt::RightButton, Qt::AltModifier);
        send(QEvent::MouseMove, c + QPointF(40, 0), Qt::RightButton, Qt::AltModifier);
        send(QEvent::MouseButtonRelease, c, Qt::RightButton, Qt::AltModifier);
        QCOMPARE(b.size, reached);
        w.tools().eraserMode = EraserMode::Brush;

        // Sélecteur : la couleur de départ sous le pointeur ; on choisit en passant dessus
        w.setTool(Tool::Brush);
        w.tools().foreground = QColor(0, 0, 255);
        const Qt::KeyboardModifiers chord = Qt::ShiftModifier | Qt::AltModifier;
        send(QEvent::MouseButtonPress, c, Qt::RightButton, chord);
        auto* hud = w.findChild<QWidget*>(QStringLiteral("colorHud"));
        QVERIFY(hud && hud->isVisible());
        const auto over = [&](QPoint p) { return QPointF(canvas->mapFrom(&w, hud->pos() + p)); };
        send(QEvent::MouseMove, over({9, 160}), Qt::RightButton, chord); // en bas à gauche : noir
        QVERIFY(w.tools().foreground.value() < 5);
        send(QEvent::MouseMove, over({159, 9}), Qt::RightButton, chord); // en haut à droite : la teinte pure
        QVERIFY(w.tools().foreground.blue() > 250 && w.tools().foreground.red() < 5);
        // Espace tenu fige le sélecteur ; relâché, la couleur sous le pointeur est prise
        QTest::keyPress(canvas, Qt::Key_Space);
        send(QEvent::MouseMove, over({200, 85}), Qt::RightButton, chord); // milieu de la bande : 180°
        QVERIFY(w.tools().foreground.blue() > 250 && w.tools().foreground.green() < 5);
        QTest::keyRelease(canvas, Qt::Key_Space);
        QVERIFY(w.tools().foreground.green() > 250 && w.tools().foreground.red() < 5);
        send(QEvent::MouseButtonRelease, over({200, 85}), Qt::RightButton, chord);
        QVERIFY(!w.findChild<QWidget*>(QStringLiteral("colorHud")));
        QCOMPARE(s->history().index(), step);
        // Un gris prend la teinte montrée la dernière fois ; au bord, le sélecteur est coupé et non déplacé (PhotoCraft #25923)
        w.tools().foreground = QColor(0, 0, 0);
        const QPointF corner = canvas->fromDoc({1, 299});
        send(QEvent::MouseButtonPress, corner, Qt::RightButton, chord);
        hud = w.findChild<QWidget*>(QStringLiteral("colorHud"));
        QVERIFY(hud);
        QCOMPARE(hud->pos() + QPoint(8, 162), canvas->mapTo(&w, corner.toPoint()));
        send(QEvent::MouseMove, over({159, 9}), Qt::RightButton, chord);
        QVERIFY(w.tools().foreground.green() > 250 && w.tools().foreground.blue() > 250 && w.tools().foreground.red() < 5);
        send(QEvent::MouseButtonRelease, over({159, 9}), Qt::RightButton, chord);
        // Roue : la teinte suit l'angle depuis le haut ; sortir du carré prend la couleur du bord, le creux ne change rien
        w.tools().hudColorPicker = 4;
        w.tools().foreground = QColor::fromHsvF(0, 0.5f, 0.5f);
        send(QEvent::MouseButtonPress, c, Qt::RightButton, chord);
        hud = w.findChild<QWidget*>(QStringLiteral("colorHud"));
        QVERIFY(hud);
        QCOMPARE(hud->size(), QSize(434, 434));
        send(QEvent::MouseMove, over({330, 217}), Qt::RightButton, chord); // droit vers la droite, dans le creux
        QVERIFY(w.tools().foreground.saturation() > 250 && std::abs(w.tools().foreground.value() - 128) <= 2);
        const QColor edge = w.tools().foreground;
        send(QEvent::MouseMove, over({217, 330}), Qt::RightButton, chord);
        QCOMPARE(w.tools().foreground, edge);
        send(QEvent::MouseMove, over({404, 217}), Qt::RightButton, chord); // à 3 heures
        QVERIFY(std::abs(w.tools().foreground.hsvHue() - 90) <= 1);
        send(QEvent::MouseMove, over({217, 404}), Qt::RightButton, chord); // à 6 heures
        QVERIFY(std::abs(w.tools().foreground.hsvHue() - 180) <= 1);
        send(QEvent::MouseButtonRelease, over({217, 404}), Qt::RightButton, chord);
        w.tools().hudColorPicker = 0;
        // Déplacement : ni sélecteur ni menu
        w.setTool(Tool::Move);
        send(QEvent::MouseButtonPress, c, Qt::RightButton, chord);
        QVERIFY(!w.findChild<QWidget*>(QStringLiteral("colorHud")));
        send(QEvent::MouseButtonRelease, c, Qt::RightButton, chord);
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    void retouchSmoothing()
    {
        // Les outils de retouche prennent le lissage de leur forme (10 %) sans l'afficher ; il suit le chemin, pas le
        // temps. Les correcteurs et le tampon n'en ont pas (PhotoCraft, has_smoothing et parse_brush_timed).
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 200, true);
        Session* s = canvas->session();
        QTRY_VERIFY(canvas->width() > 50);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto stroke = [&](Tool tool, float amount) {
            s->doc().layer(0).pixels.fillRect({0, 0, 400, 200}, {128, 128, 128, 255});
            s->notifyPixels(QRect(0, 0, 400, 200));
            w.setTool(tool);
            img::BrushSettings& b = w.tools().activeBrush();
            b.size = 10;
            b.hardness = 1;
            const float kept = b.smoothing.amount;
            if (amount >= 0) b.smoothing.amount = amount;
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(50, 100));
            QTest::mouseMove(canvas, at(350, 100));
            QTest::qWait(80); // immobile : rien ne rattrape
            const int end = s->doc().layer(0).pixels.pixel(345, 100).r;
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(350, 100));
            b.smoothing.amount = kept;
            return end;
        };
        QCOMPARE(w.tools().retouchSettings(Tool::Burn).brush.smoothing.amount, 0.1f);
        QVERIFY(stroke(Tool::Burn, 0) < 128);    // sans lissage, jusqu'au bout
        QCOMPARE(stroke(Tool::Burn, 0.9f), 128); // en retard, et il le reste
        w.tools().foreground = QColor(0, 0, 255);
        QVERIFY(stroke(Tool::ColorReplacement, 0.9f) != 128); // aucun lissage
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Maj avec un outil de peinture : Maj + clic relie les traits par une droite, Maj en glissant garde un axe ; les
    // angles d'un trait rapide sont arrondis, sauf case Lissage décochée (règles de PhotoCraft)
    void shiftStrokesAndCorners()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 200, true);
        Session* s = canvas->session();
        s->addLayer();
        QTRY_VERIFY(canvas->width() > 50);
        w.setTool(Tool::Brush);
        img::BrushSettings& b = w.tools().brush;
        b.size = 8;
        b.hardness = 1;
        b.pressureSize = false;
        b.shapeDynamics.enabled = false;
        b.smoothing.amount = 0.6f;
        w.tools().foreground = QColor(0, 0, 0);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto alpha = [&](int x, int y) { return static_cast<int>(s->doc().layer(1).pixels.pixel(x, y).a); };
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(40, 40));
        const int before = s->history().index();
        // Maj tenue : la ligne que tracera le clic se voit, de la fin du trait au pointeur (PhotoCraft 4da0746e15)
        const QPoint end = at(200, 120);
        QEnterEvent enter(end, end, canvas->mapToGlobal(QPointF(end)));
        QApplication::sendEvent(canvas, &enter);
        QTest::mouseMove(canvas, end);
        QVERIFY(!canvas->linePreview());
        QTest::keyPress(canvas, Qt::Key_Shift);
        QVERIFY(canvas->linePreview() && QLineF(canvas->linePreview()->p1(), at(40, 40)).length() < 2 && canvas->linePreview()->p2() == QPointF(end));
        QTest::keyRelease(canvas, Qt::Key_Shift);
        QVERIFY(!canvas->linePreview());
        QCOMPARE(s->history().index(), before);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(200, 120)); // droite, sans lissage, un seul état
        QVERIFY(alpha(120, 80) == 255 && alpha(200, 120) == 255 && alpha(120, 100) == 0);
        QCOMPARE(s->history().index(), before + 1);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(300, 120)); // continue de là
        QVERIFY(alpha(250, 120) == 255);
        // Maj en glissant : l'axe dominant
        b.smoothing.amount = 0;
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(40, 160));
        for (const QPoint& q : {at(60, 162), at(150, 180)}) {
            QMouseEvent move(QEvent::MouseMove, q, canvas->mapToGlobal(q), Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
            QApplication::sendEvent(canvas, &move);
        }
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(150, 180));
        QVERIFY(alpha(145, 160) == 255 && alpha(145, 178) == 0);
        // Un virage à angle droit : arrondi (le chemin passe par le point), ou net sans lissage
        const auto corner = [&](double x) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(x, 20));
            QTest::mouseMove(canvas, at(x + 40, 20));
            QTest::mouseMove(canvas, at(x + 40, 60));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(x + 40, 60));
            return alpha(static_cast<int>(x) + 20, 14); // le chemin arrondi passe au-dessus de la droite
        };
        const int rounded = corner(320);
        QVERIFY(rounded > 20);
        b.smoothing.enabled = false;
        QVERIFY(corner(230) < 8); // le bord lissé de la pointe, sans plus
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }
};

static const UiTestsIn<UiTest10> registered;

#include "test_10.moc"

#include "common.h"

#include "mainwindow_p.h"

#include "adjustdialogs.h"
#include "angledial.h"
#include "core/colormanage.h"
#include "core/colormode.h"
#include "core/exif.h"
#include "paintcursors.h"

// Règles reprises de PhotoCraft : alertes des Yeux rouges, cadran des angles de filtre, balise EXIF sRVB, Annuler dans une boîte
class UiTest441Peinture : public UiTests {
    Q_OBJECT

    static CanvasWidget* open(MainWindow& w, int width = 200, int height = 150)
    {
        w.resize(1500, 1000);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true);
        c->zoomTo(1., QRectF(c->rect()).center());
        return c;
    }

    // Lance la commande et fait agir body sur sa boîte, une fois les valeurs d'ouverture posées ; faux si elle n'est pas venue
    static bool withDialog(MainWindow& w, const char* id, const std::function<void(AdjustDialog*)>& body)
    {
        bool seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<AdjustDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            if (!stepsKept(dlg)) return dlg->reject();
            body(dlg);
            seen = true;
            if (dlg->isVisible()) dlg->reject();
        });
        w.command(QLatin1String(id))->trigger();
        return seen;
    }

    static QDoubleSpinBox* number(QDialog* dlg, const char* label)
    {
        for (auto* f : dlg->findChildren<QDoubleSpinBox*>())
            if (f->accessibleName() == QString::fromUtf8(label)) return f;
        return nullptr;
    }

private slots:
    // Yeux rouges sur un masque, un calque de réglage ou plusieurs calques : une alerte, et rien ne change (PhotoCraft #12574, #15964)
    void redEyeRefusedTargets441()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({90, 65, 20, 20}, {240, 20, 20, 255});
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::RedEye);
        const auto told = [&] {
            const int states = s->history().count();
            const QPoint at = c->fromDoc({100, 75}).toPoint();
            QTest::mouseClick(c, Qt::LeftButton, {}, at);
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            const QString text = box ? box->text() : QString();
            const QPointer<QMessageBox> gone(box);
            if (box) box->accept();
            return QTest::qWaitFor([&] { return !gone; }) && s->history().count() == states ? text : QStringLiteral("l'historique a changé");
        };
        const int hue = s->doc().addLayer("teinte");
        s->doc().layer(hue).adjustment = std::make_shared<const img::Adjustment>(img::Adjustment{.kind = img::Adjustment::Kind::HueSaturation, .hue = 20});
        s->doc().setActive(hue);
        s->commit(QStringLiteral("Teinte/Saturation"));
        QCOMPARE(told(), QStringLiteral("Impossible d'utiliser l'outil Yeux rouges : la cible n'est pas un calque de pixels."));
        s->doc().removeLayer(hue);
        s->doc().addLayer("dessus");
        s->doc().setLayerSelected(0, true);
        s->commit(QStringLiteral("Calque"));
        QCOMPARE(told(), QStringLiteral("Impossible d'utiliser l'outil Yeux rouges : plusieurs calques sont sélectionnés."));
        s->doc().setActive(0);
        s->doc().layer(0).mask.emplace(255);
        s->commit(QStringLiteral("Masque"));
        s->setEditingMask(true);
        QCOMPARE(told(), QStringLiteral("Impossible d'utiliser l'outil Yeux rouges : la cible n'est pas un calque de pixels."));
        s->setUnsaved(false);
    }

    // L'angle de quatre filtres se règle au cadran, comme dans Photoshop, et les flèches gardent le tour du champ (PhotoCraft #3152, #3407)
    void filterAngleDials441()
    {
        QSettings().remove(QStringLiteral("filter"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("filter")); });
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        for (const char* id : {"filter.blur.motionBlur", "filter.stylize.emboss", "filter.stylize.oilPaint", "filter.render.relight"}) {
            const bool seen = withDialog(w, id, [&](AdjustDialog* dlg) {
                auto* dial = dlg->findChild<AngleDial*>(QStringLiteral("filterAngleDial"));
                QDoubleSpinBox* angle = number(dlg, "Angle :");
                QVERIFY2(dial && dial->isVisible() && angle, id);
                for (auto* slider : dlg->findChildren<QSlider*>())
                    if (slider->accessibleName() == angle->accessibleName()) QVERIFY2(!slider->isVisible(), id);
                // Le haut du cadran : 90 degrés
                QTest::mouseClick(dial, Qt::LeftButton, {}, {dial->width() / 2, 3});
                QVERIFY2(qAbs(angle->value() - 90) <= 3, qPrintable(QString::number(angle->value())));
                const double wide = angle->maximum() > 180 ? 270 : -90;
                angle->setValue(wide);
                QTest::keyClick(dial, Qt::Key_Right);
                QCOMPARE(angle->value(), wide + 1);
                QTest::keyClick(dial, Qt::Key_Down, Qt::ShiftModifier);
                QCOMPARE(angle->value(), wide - 9);
                angle->setValue(angle->maximum());
                QTest::keyClick(dial, Qt::Key_Right);
                QVERIFY(angle->value() < angle->maximum()); // au bout, le même angle un tour plus bas
            });
            QVERIFY2(seen, id);
        }
        // Peinture à l'huile sans éclairage : le cadran s'éteint avec le champ
        QVERIFY(withDialog(w, "filter.stylize.oilPaint", [&](AdjustDialog* dlg) {
            auto* dial = dlg->findChild<AngleDial*>(QStringLiteral("filterAngleDial"));
            QCheckBox* lighting = nullptr;
            for (auto* box : dlg->findChildren<QCheckBox*>())
                if (box->text() == QStringLiteral("Éclairage")) lighting = box;
            QVERIFY(lighting);
            lighting->setChecked(false);
            QVERIFY(!dial->isEnabled());
            lighting->setChecked(true);
            QVERIFY(dial->isEnabled());
        }));
        c->session()->setUnsaved(false);
    }

    // Une photo sans profil dite sRVB par ses données EXIF s'ouvre en sRVB, sauf si la préférence l'ignore (PhotoCraft #204)
    void exifProfileTag441()
    {
        const img::ColorSettings kept = img::colorSettings();
        const Preferences prefs = Preferences::load();
        const auto restore = qScopeGuard([&] {
            img::colorSettings() = kept;
            restorePreferences(prefs);
        });
        img::colorSettings() = {};
        img::colorSettings().rgb = "display-p3";
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("photo.jpg"));
        {
            QImage image(12, 8, QImage::Format_RGB32);
            image.fill(QColor(200, 60, 40));
            QByteArray jpeg;
            QBuffer buffer(&jpeg);
            QVERIFY(buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "jpeg"));
            img::ExifFields fields;
            fields.photo.push_back({0xA001, 3, 1, {1, 0}});
            const std::vector<uint8_t> block = img::exifBlock(fields);
            QByteArray app(reinterpret_cast<const char*>(block.data()), qsizetype(block.size()));
            if (!app.startsWith("Exif")) app.prepend(QByteArray("Exif\0\0", 6));
            const int size = int(app.size()) + 2;
            jpeg.insert(2, QByteArray("\xff\xe1", 2) + char(size >> 8) + char(size & 255) + app);
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(jpeg) == jpeg.size());
        }
        const auto profile = [](MainWindow& w) { return w.currentSession()->doc().color.profile; };
        {
            MainWindow w;
            QVERIFY(w.openFile(path));
            QVERIFY(profile(w) == img::IccProfile::builtin("srgb"));
            w.command(QStringLiteral("file.revert"))->trigger();
            QVERIFY(profile(w) == img::IccProfile::builtin("srgb"));
        }
        Preferences edited = prefs;
        QTimer::singleShot(0, this, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* box = dlg->findChild<QCheckBox*>(QStringLiteral("prefsIgnoreExifProfile"));
            QVERIFY(box && !box->isChecked());
            box->setChecked(true);
            dlg->accept();
        });
        QVERIFY(askPreferences(nullptr, edited, 0) && edited.ignoreExifProfile);
        edited.save();
        MainWindow w;
        QVERIFY(w.openFile(path));
        QVERIFY(profile(w) != img::IccProfile::builtin("srgb"));
    }

    // Ctrl+Z et Maj+Ctrl+Z remontent les réglages de la boîte ouverte, pas l'historique du document (PhotoCraft #4697)
    void undoInsideDialogs441()
    {
        QSettings().remove(QStringLiteral("filter"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("filter")); });
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({20, 20, 60, 60}, {240, 20, 20, 255});
        s->commit(QStringLiteral("Pinceau"));
        const int state = s->history().index();
        const auto settled = [] { QTest::qWait(20); };
        QVERIFY(withDialog(w, "filter.blur.motionBlur", [&](AdjustDialog* dlg) {
            QDoubleSpinBox *angle = number(dlg, "Angle :"), *distance = number(dlg, "Distance :");
            const double was = angle->value(), far = distance->value();
            dlg->previewBox()->setChecked(false); // pas un réglage
            settled();
            angle->setValue(30);
            settled();
            distance->setValue(50);
            settled();
            distance->setFocus();
            QTest::keyClick(distance, Qt::Key_Z, Qt::ControlModifier);
            QCOMPARE(distance->value(), far);
            QCOMPARE(angle->value(), 30.);
            settled();
            QTest::keyClick(distance, Qt::Key_Z, Qt::ControlModifier);
            QCOMPARE(angle->value(), was);
            QTest::keyClick(distance, Qt::Key_Z, Qt::ControlModifier); // plus rien à défaire
            QCOMPARE(angle->value(), was);
            QTest::keyClick(distance, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
            QCOMPARE(angle->value(), 30.);
            QCOMPARE(distance->value(), far);
            distance->setValue(70); // un nouveau réglage oublie ce qui était défait
            settled();
            QTest::keyClick(distance, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
            QCOMPARE(distance->value(), 70.);
            QVERIFY(!dlg->previewBox()->isChecked());
            QVERIFY(!dlg->property("recordedValues").toBool());
        }));
        QVERIFY(withDialog(w, "image.adjustments.brightnessContrast", [&](AdjustDialog* dlg) {
            auto* field = dlg->findChild<QDoubleSpinBox*>();
            const double was = field->value();
            field->setValue(was + 20);
            settled();
            QTest::keyClick(field, Qt::Key_Z, Qt::ControlModifier);
            QCOMPARE(field->value(), was);
        }));
        QCOMPARE(s->history().index(), state);
        s->setUnsaved(false);
    }

    // La pipette d'une boîte prend la croix avec « Autres curseurs : Précis », et Verr. maj inverse (PhotoCraft #9836)
    void dialogPickCursor441()
    {
        const Preferences prefs = Preferences::load();
        const auto restore = qScopeGuard([&] {
            restorePreferences(prefs);
            CapsLock::instance().force(std::nullopt);
        });
        const auto kinds = [](bool precise) {
            Preferences p = Preferences::load();
            p.otherCursors = precise ? 1 : 0;
            p.save();
            CapsLock::instance().force(false);
            MainWindow w;
            CanvasWidget* c = open(w);
            std::pair<QImage, QImage> out;
            QTimer::singleShot(50, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { dlg->reject(); });
                auto* pick = dlg->findChild<QWidget*>(QStringLiteral("canvasPick"));
                QVERIFY(pick);
                out.first = pick->cursor().pixmap().toImage();
                CapsLock::instance().force(true);
                out.second = pick->cursor().pixmap().toImage();
                CapsLock::instance().force(false);
                QVERIFY(pick->cursor().pixmap().toImage() == out.first);
            });
            w.command(QStringLiteral("select.colorRange"))->trigger();
            if (c) c->session()->setUnsaved(false);
            return out;
        };
        const auto standard = kinds(false), precise = kinds(true);
        QVERIFY(!standard.first.isNull() && !standard.second.isNull() && standard.first != standard.second);
        QVERIFY(precise.first == standard.second && precise.second == standard.first);
    }

    // En mode Bitmap, filtres, réglages et modules sont grisés, sauf Négatif (PhotoCraft #10484)
    void bitmapGreysFilters441()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const auto on = [&](const char* id) { return w.command(QLatin1String(id))->isEnabled(); };
        QVERIFY(on("filter.blur.gaussianBlur") && on("image.adjustments.levels"));
        for (const bool bitmap : {true, false}) {
            s->doc().color.format.mode = bitmap ? img::ColorMode::Bitmap : img::ColorMode::Grayscale;
            s->commit(QStringLiteral("Mode"));
            QTRY_COMPARE(on("filter.blur.gaussianBlur"), !bitmap);
            for (const char* id : {"filter.noise.addNoise", "image.adjustments.levels", "image.adjustments.brightnessContrast", "image.adjustments.posterize"})
                QVERIFY2(on(id) != bitmap, id);
            QVERIFY(on("image.adjustments.invert"));
        }
        s->doc().color.format.mode = img::ColorMode::Bitmap;
        s->commit(QStringLiteral("Mode"));
        QTRY_VERIFY(!on("image.adjustments.levels"));
        c->setFocus();
        QTest::keyClick(c, Qt::Key_L, Qt::ControlModifier);
        QVERIFY2(w.statusBar()->currentMessage().contains(QStringLiteral("mode Bitmap")), qPrintable(w.statusBar()->currentMessage()));
        s->setUnsaved(false);
    }

    // À 100 % et en dessous, la moyenne de la Pipette couvre (N + 1) × (N + 1) pixels de l'écran (PhotoCraft #11751)
    void eyedropperAverageFollowsZoom441()
    {
        const auto box = [](int size, double zoom) { return Session::SampleBox(size, zoom).around({50, 50}); };
        QCOMPARE(box(3, 2), QRect(49, 49, 3, 3));
        QCOMPARE(box(3, 0), QRect(49, 49, 3, 3));
        QCOMPARE(box(1, .5), QRect(50, 50, 1, 1));
        QCOMPARE(box(3, 1), QRect(49, 49, 4, 4));
        QCOMPARE(box(3, .5), QRect(47, 47, 8, 8));
        QCOMPARE(box(101, .01).width(), 4096);
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 200, 150}, {255, 255, 255, 255});
        s->doc().layer(0).pixels.fillRect({52, 40, 100, 100}, {0, 0, 0, 255});
        s->commit(QStringLiteral("Bord"));
        w.tools().eyedropperSize = 3;
        w.setTool(Tool::Eyedropper);
        const auto pick = [&](double zoom) {
            c->zoomToShown(zoom, QRectF(c->rect()).center());
            QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({50.25, 60.25}).toPoint());
            return w.tools().foreground;
        };
        QCOMPARE(pick(2), QColor(255, 255, 255)); // de 49 à 51 : tout blanc
        QCOMPARE(pick(1), QColor(191, 191, 191)); // de 49 à 52 : une colonne noire sur quatre
        s->setUnsaved(false);
    }

    // En Bitmap, la Gomme peint l'arrière-plan en noir ou en blanc, sans gris au bord, dès 50 % d'opacité (PhotoCraft #17702, #17703)
    void bitmapEraser441()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 80, 60);
        QVERIFY(c);
        Session* s = c->session();
        QVERIFY(img::convertMode(s->doc(), img::ColorMode::Grayscale, false, "Fond"));
        img::convertToBitmap(s->doc(), img::BitmapScreen{}, "Fond");
        s->commit(QStringLiteral("Mode"));
        w.setTool(Tool::Eraser);
        w.tools().background = QColor(148, 148, 148); // du noir, au seuil de 50 %
        img::BrushSettings& tip = w.tools().activeBrush();
        const img::BrushSettings kept = tip;
        const auto restore = qScopeGuard([&] { w.tools().activeBrush() = kept; });
        tip.size = 21;
        tip.hardness = 0;
        tip.flow = .6f;
        const auto tones = [&](float opacity) {
            w.tools().activeBrush().opacity = opacity;
            QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({40.5, 30.5}).toPoint());
            std::set<int> seen;
            const QImage image = s->render();
            for (int y = 0; y < image.height(); ++y)
                for (int x = 0; x < image.width(); ++x) seen.insert(qGray(image.pixel(x, y)));
            return seen;
        };
        QCOMPARE(tones(.4f), std::set<int>{255});
        QCOMPARE(tones(.5f), (std::set<int>{0, 255}));
        w.tools().background = QColor(149, 149, 149); // du blanc
        QCOMPARE(tones(.5f), std::set<int>{255});
        s->setUnsaved(false);
    }

    // Opacité ou Fond : les valeurs tapées de suite sur un même calque ne font qu'un état (PhotoCraft #20305)
    void typedOpacityJoins441()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        s->doc().addLayer("un");
        s->doc().addLayer("deux");
        s->commit(QStringLiteral("Calques"));
        auto *opacity = w.findChild<QSpinBox*>(QStringLiteral("panelOpacity")), *fill = w.findChild<QSpinBox*>(QStringLiteral("fill"));
        QVERIFY(opacity && fill);
        const auto type = [&](QSpinBox* field, int percent) {
            field->setFocus();
            field->selectAll();
            QTest::keyClicks(field, QString::number(percent));
            QTest::keyClick(field, Qt::Key_Return);
            QApplication::processEvents();
        };
        const auto steps = [&] { return s->history().index(); };
        const int upper = s->doc().active();
        const auto level = [&](QSpinBox* field) { return field == fill ? s->doc().layer(upper).fillOpacity : s->doc().layer(upper).opacity; };
        for (QSpinBox* field : {opacity, fill}) {
            const int before = steps();
            for (const int v : {75, 50, 25}) type(field, v);
            QCOMPARE(steps(), before + 1);
            s->undo();
            QCOMPARE(int(level(field)), 255);
            s->redo();
            QCOMPARE(int(level(field)), 63);
            type(field, 50); // après Rétablir : un nouvel état
            QCOMPARE(steps(), before + 2);
        }
        // Un autre calque choisi, puis le même : un nouvel état
        const int before = steps();
        type(opacity, 30);
        s->setActiveLayer(upper - 1);
        s->setActiveLayer(upper);
        type(opacity, 40);
        QCOMPARE(steps(), before + 2);
        // L'autre propriété aussi, et un glissement garde le sien
        type(fill, 40);
        type(opacity, 45);
        QCOMPARE(steps(), before + 4);
        opacity->clearFocus();
        opacity->setValue(60);
        QTRY_COMPARE(steps(), before + 5);
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest441Peinture> registered;
#include "test_441_peinture.moc"

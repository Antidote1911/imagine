#include "common.h"

class UiTest12 : public UiTests {
    Q_OBJECT
private slots:
    void saveDuringTransform()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([previous] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({40, 50, 45, 20}, {255, 0, 0, 255});
        s->notifyPixels(QRect(40, 50, 45, 20));
        s->commit(QStringLiteral("Pinceau"));
        const QString first = dir.filePath(QStringLiteral("initial.imagine"));
        const QString second = dir.filePath(QStringLiteral("autre.imagine"));
        const QString copy = dir.filePath(QStringLiteral("copie.imagine"));
        int history = s->history().index();
        const auto move = [&] {
            w.command(QStringLiteral("edit.freeTransform"))->trigger();
            QVERIFY(c->isTransforming());
            w.tools().transform.x += 20;
        };
        const auto check = [&](const QString& path, int x) {
            QVERIFY(!c->isTransforming());
            QCOMPARE(s->history().index(), ++history);
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QByteArray bytes = file.readAll();
            img::Document saved(1, 1);
            std::string error;
            QVERIFY2(img::decodeDocument(reinterpret_cast<const uint8_t*>(bytes.constData()), bytes.size(), saved, error), error.c_str());
            QVERIFY(saved.activeLayer());
            QCOMPARE(img::contentBounds(*saved.activeLayer()).x, x);
        };
        const auto choose = [&](const QString& target) {
            QTimer::singleShot(0, &w, [&, target] {
                auto* dlg = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                QTimer::singleShot(3000, dlg, &QDialog::reject);
                QVERIFY(!c->isTransforming());
                auto* name = dlg->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"));
                QVERIFY(name);
                name->setText(target);
                QMetaObject::invokeMethod(dlg, "accept", Qt::QueuedConnection);
            });
        };
        move();
        QVERIFY(w.writeFile(c, first));
        check(first, 60);
        move();
        QTest::keyClick(&w, Qt::Key_S, Qt::ControlModifier);
        check(first, 80);
        QVERIFY(!s->isModified());
        move();
        choose(second);
        w.command(QStringLiteral("file.saveAs"))->trigger();
        check(second, 100);
        QCOMPARE(s->path(), second);
        QVERIFY(!s->isModified());
        move();
        choose(copy);
        w.command(QStringLiteral("file.saveACopy"))->trigger();
        check(copy, 120);
        QCOMPARE(s->path(), second);
        QVERIFY(s->isModified());
    }

    void freeTransformBounds()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(400, 300, false);
        Session* s = canvas->session();
        const img::Rect area{100, 75, 200, 150};
        s->doc().activeLayer()->pixels.fillRect(area, {128, 128, 128, 255});
        s->commit(QStringLiteral("Grille"));
        const int base = s->history().index();
        for (auto method : {img::Resample::Bilinear, img::Resample::Bicubic}) {
            QVERIFY(canvas->beginTransform());
            TransformState& t = w.tools().transform;
            QCOMPARE(t.box, QRectF(100, 75, 200, 150));
            t.scaleX = 0.913;
            t.scaleY = 0.871;
            t.x += 0.37;
            t.y += 0.21;
            t.method = method;
            canvas->commitTransform();
            const auto& layer = *s->doc().activeLayer();
            QCOMPARE(img::contentBounds(layer), (img::Rect{109, 85, 183, 131}));
            QCOMPARE(layer.pixelAt(291, 215).a, 255);
            QCOMPARE(layer.pixelAt(200, 84).a, 0);
            QCOMPARE(s->history().index(), base + 1);
            s->undo();
            QCOMPARE(img::contentBounds(*s->doc().activeLayer()), area);
            QVERIFY(canvas->beginTransform());
            t.angle = 30;
            t.method = method;
            canvas->commitTransform();
            const img::Rect b = img::contentBounds(*s->doc().activeLayer());
            QCOMPARE(b.x, 76);
            QCOMPARE(b.right(), 324);
            s->undo();
        }
    }

    // Barre d'options de la Transformation manuelle : les six méthodes d'interpolation dans l'ordre de la référence, au
    // départ celle de la préférence (Bicubique automatique) ; la validation applique la méthode choisie. En RVB 32 bits,
    // Bicubique, Bicubique plus lisse et Bicubique plus net sont grisés, et un tel choix se montre et s'applique en
    // Bilinéaire sans être remplacé (PhotoCraft #15898, #17881).
    void freeTransformInterpolation()
    {
        using R = img::Resample;
        MainWindow w;
        w.resize(1500, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(120, 90, false);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        TransformState& t = w.tools().transform;
        QVERIFY(t.method == R::BicubicAutomatic);
        // Des bandes de 12 pixels et une colonne claire : les filtres s'y distinguent
        for (int i = 0; i < 4; ++i) s->doc().activeLayer()->pixels.fillRect({30 + 12 * i, 30, 12, 30}, i % 2 ? img::Rgba8{128, 128, 128, 255} : img::Rgba8{30, 90, 200, 255});
        s->doc().activeLayer()->pixels.fillRect({47, 30, 1, 30}, {255, 255, 255, 255});
        s->notifyPixels(QRect(0, 0, 120, 90));
        s->commit(QStringLiteral("Bandes"));
        const img::Layer source = *s->doc().activeLayer();
        auto* menu = w.findChild<QComboBox*>(QStringLiteral("transformMethod"));
        QVERIFY(menu);
        const auto enabled = [&] {
            QList<bool> on;
            for (int i = 0; i < menu->count(); ++i) on << bool(menu->model()->flags(menu->model()->index(i, 0)) & Qt::ItemIsEnabled);
            return on;
        };
        const auto same = [](const img::Layer& a, const img::Layer& b) {
            const img::Rect ba = img::contentBounds(a), bb = img::contentBounds(b);
            if (ba != bb) return false;
            for (int y = ba.y; y < ba.bottom(); ++y)
                for (int x = ba.x; x < ba.right(); ++x)
                    if (a.pixelAt(x, y) != b.pixelAt(x, y)) return false;
            return true;
        };
        QVERIFY(canvas->beginTransform());
        QTRY_VERIFY(menu->isVisible());
        QStringList entries;
        for (int i = 0; i < menu->count(); ++i) entries << menu->itemText(i);
        QCOMPARE(entries, (QStringList{QStringLiteral("Au plus proche"), QStringLiteral("Bilinéaire"), QStringLiteral("Bicubique"), QStringLiteral("Bicubique plus lisse"),
                                       QStringLiteral("Bicubique plus net"), QStringLiteral("Bicubique automatique")}));
        QCOMPARE(menu->currentText(), QStringLiteral("Bicubique automatique"));
        // Le nom le plus long se lit en entier dans la barre
        QStyleOptionComboBox box;
        box.initFrom(menu);
        const int room = menu->style()->subControlRect(QStyle::CC_ComboBox, &box, QStyle::SC_ComboBoxEditField, menu).width();
        QVERIFY2(menu->fontMetrics().horizontalAdvance(menu->currentText()) <= room, qPrintable(QString::number(room)));
        QCOMPARE(enabled(), (QList<bool>{true, true, true, true, true, true}));
        canvas->cancelTransform();
        // Chaque méthode choisie dans le menu est celle que la validation applique, agrandie comme réduite
        std::map<R, img::Layer> grown;
        for (const double scale : {1.73, 0.57})
            for (const R method : {R::Nearest, R::Bilinear, R::Bicubic, R::BicubicSmoother, R::BicubicSharper, R::BicubicAutomatic}) {
                QVERIFY(canvas->beginTransform());
                menu->setCurrentIndex(menu->findData(int(method)));
                QVERIFY(t.method == method && canvas->transformMethod() == method);
                t.scaleX = t.scaleY = scale;
                const img::Affine m = t.matrix();
                emit canvas->transformChanged();
                canvas->commitTransform();
                QVERIFY(!canvas->isTransforming());
                const img::Layer& done = *s->doc().activeLayer();
                QVERIFY2(same(done, img::transformedLayer(source, m, method)), qPrintable(QStringLiteral("%1 à %2").arg(menu->currentText()).arg(scale)));
                if (scale > 1) grown.emplace(method, done);
                s->undo();
            }
        // Automatique agrandit comme Bicubique plus lisse ; les trois variantes ne sont pas le Bicubique
        QVERIFY(same(grown.at(R::BicubicAutomatic), grown.at(R::BicubicSmoother)));
        QVERIFY(!same(grown.at(R::BicubicSmoother), grown.at(R::Bicubic)));
        QVERIFY(!same(grown.at(R::BicubicSharper), grown.at(R::Bicubic)));
        QVERIFY(!same(grown.at(R::BicubicSharper), grown.at(R::BicubicSmoother)));
        // Le choix reste pour la transformation suivante
        QVERIFY(canvas->beginTransform());
        QCOMPARE(menu->currentText(), QStringLiteral("Bicubique automatique"));
        menu->setCurrentIndex(menu->findData(int(R::Bicubic)));
        canvas->cancelTransform();
        // RVB 32 bits : les trois bicubiques fixes sont grisés ; Bicubique mémorisé se montre et s'applique en Bilinéaire
        w.command(QStringLiteral("image.mode.bits32"))->trigger();
        QVERIFY(s->doc().color.format.sample == img::SampleType::F32);
        const img::Layer deep = *s->doc().activeLayer();
        QVERIFY(canvas->beginTransform());
        QCOMPARE(enabled(), (QList<bool>{true, true, false, false, false, true}));
        QCOMPARE(menu->currentText(), QStringLiteral("Bilinéaire"));
        QVERIFY(t.method == R::Bicubic && canvas->transformMethod() == R::Bilinear);
        t.scaleX = t.scaleY = 1.73;
        const img::Affine m = t.matrix();
        emit canvas->transformChanged();
        canvas->commitTransform();
        QVERIFY(same(*s->doc().activeLayer(), img::transformedLayer(deep, m, R::Bilinear)));
        QVERIFY(t.method == R::Bicubic);
        s->undo();
        // Un choix fait en 32 bits reste pour le document suivant ; en 8 bits tout est proposé de nouveau
        QVERIFY(canvas->beginTransform());
        menu->setCurrentIndex(menu->findData(int(R::Nearest)));
        QVERIFY(t.method == R::Nearest);
        canvas->cancelTransform();
        t.method = R::BicubicSharper;
        CanvasWidget* other = w.newDocument(60, 40, true);
        other->session()->addLayer();
        other->session()->doc().activeLayer()->pixels.fillRect({10, 10, 20, 20}, {0, 0, 0, 255});
        other->session()->commit(QStringLiteral("Carré"));
        QVERIFY(other->beginTransform());
        QCOMPARE(enabled(), (QList<bool>{true, true, true, true, true, true}));
        QCOMPARE(menu->currentText(), QStringLiteral("Bicubique plus net"));
        other->cancelTransform();
    }

    // Préférences › Général › Interpolation de l'image : les sept choix de Photoshop, Bicubique automatique au départ,
    // enregistré. Transformation manuelle, Taille de l'image, Rotation, Recadrage, Recadrage de perspective, Déformation
    // et champs L et H des Propriétés en partent (PhotoCraft general.imageInterpolation)
    void imageInterpolationPreference()
    {
        using R = img::Resample;
        const auto reset = qScopeGuard([] { QSettings().remove(QStringLiteral("prefs/imageInterpolation")); });
        QSettings().remove(QStringLiteral("prefs/imageInterpolation"));
        QVERIFY(Preferences::load().interpolation() == R::BicubicAutomatic);
        MainWindow w;
        w.resize(1500, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        TransformState& t = w.tools().transform;
        const auto prefer = [&](int row, bool accept = true) {
            QTimer::singleShot(0, &w, [=] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                auto* menu = dlg->findChild<QComboBox*>(QStringLiteral("prefsImageInterpolation"));
                QVERIFY(menu && menu->isEnabled());
                QStringList entries;
                for (int i = 0; i < menu->count(); ++i) entries << menu->itemText(i);
                QCOMPARE(entries, (QStringList{QStringLiteral("Au plus proche (contours nets)"), QStringLiteral("Bilinéaire"),
                                               QStringLiteral("Bicubique (dégradés lisses)"), QStringLiteral("Bicubique plus lisse (agrandissement)"),
                                               QStringLiteral("Bicubique plus net (réduction)"), QStringLiteral("Bicubique automatique")}));
                menu->setCurrentIndex(menu->findData(row));
                if (accept) dlg->accept();
            });
            w.command(QStringLiteral("edit.preferences.general"))->trigger();
        };
        const auto same = [](const img::Layer& a, const img::Layer& b) {
            const img::Rect ba = img::contentBounds(a);
            if (ba != img::contentBounds(b)) return false;
            for (int y = ba.y; y < ba.bottom(); ++y)
                for (int x = ba.x; x < ba.right(); ++x)
                    if (a.pixelAt(x, y) != b.pixelAt(x, y)) return false;
            return true;
        };
        // « Conserver les détails », offert avant PhotoCraft #25919, devient Automatique
        QSettings().setValue(QStringLiteral("prefs/imageInterpolation"), 6);
        QVERIFY(Preferences::load().interpolation() == R::BicubicAutomatic);
        QSettings().remove(QStringLiteral("prefs/imageInterpolation"));
        prefer(1, false); // annulée : rien ne change
        QVERIFY(Preferences::load().interpolation() == R::BicubicAutomatic && t.method == R::BicubicAutomatic);

        // Rotation de l'image de 30° (PhotoCraft, paint_in_rotate_canvas_interpolation_pref.rs) : le bord d'un rectangle vert
        // est net en Au plus proche ; les trois variantes sont le Bicubique
        s->doc().layer(0).pixels.fillRect({174, 100, 100, 160}, {0, 255, 0, 255});
        s->notifyPixels(QRect(0, 0, 400, 300));
        s->commit(QStringLiteral("Rectangle"));
        const auto rotated = [&] {
            QTimer::singleShot(0, &w, [] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                dlg->findChild<QDoubleSpinBox*>()->setValue(30);
                dlg->accept();
            });
            w.command(QStringLiteral("image.rotation.arbitrary"))->trigger();
            QList<int> row;
            for (int x = 205; x <= 236; ++x) row << s->doc().layer(0).pixelAt(x, 230).r;
            s->undo();
            return row;
        };
        const auto soft = [](const QList<int>& row) { return std::ranges::count_if(row, [](int v) { return v > 0 && v < 255; }); };
        prefer(1);
        QVERIFY(Preferences::load().interpolation() == R::Nearest);
        const QList<int> hard = rotated();
        QVERIFY(soft(hard) == 0 && hard.contains(0) && hard.contains(255));
        prefer(3);
        const QList<int> cubic = rotated();
        QVERIFY(soft(cubic) > 0);
        prefer(2);
        QVERIFY(rotated() != cubic && soft(rotated()) > 0);
        for (const int row : {0, 4, 5}) {
            prefer(row);
            QCOMPARE(rotated(), cubic);
        }

        // Taille de l'image s'ouvre toujours sur Automatique (PhotoCraft #31667)
        const auto opened = [&](img::ColorMode mode) {
            img::Document d(20, 20);
            d.color.format.mode = mode;
            int method = -1, count = 0;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { dlg->reject(); });
                auto* menu = dlg->findChild<QComboBox*>(QStringLiteral("imageMethod"));
                method = menu->currentData().toInt();
                for (int i = 0; i < menu->count(); ++i) count += menu->itemData(i).isValid();
            });
            askImageSize(nullptr, d, Preferences::load());
            if (count != (mode == img::ColorMode::Rgb ? 7 : 2)) return R(-1);
            return R(method);
        };
        for (int row = 0; row < 6; ++row) {
            prefer(row);
            for (const auto mode : {img::ColorMode::Rgb, img::ColorMode::Indexed, img::ColorMode::Bitmap}) QVERIFY(opened(mode) == R::Automatic);
        }

        // Réduire le bruit : pour Conserver les détails seulement, valeur retenue après OK ; une étape montre la sienne (PhotoCraft #14792)
        const auto noise = [&](R method, int typed, bool ok, const std::optional<img::atn::ImageSize>& given = {}) {
            std::pair<int, int> out{-1, -1}; // montrée (−1 : cachée), demandée
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { ok ? dlg->accept() : dlg->reject(); });
                auto* menu = dlg->findChild<QComboBox*>(QStringLiteral("imageMethod"));
                auto* field = dlg->findChild<QSpinBox*>(QStringLiteral("imageNoise"));
                if (!given) menu->setCurrentIndex(menu->findData(static_cast<int>(method)));
                if (!field->isHidden()) out.first = field->value();
                if (typed >= 0) field->setValue(typed);
            });
            if (const auto choice = askImageSize(nullptr, img::Document(20, 20), Preferences::load(), given)) out.second = choice->asked.noise;
            return out;
        };
        using Pair = std::pair<int, int>;
        QSettings().remove(QStringLiteral("imageSize/noise"));
        QVERIFY((noise(R::Bicubic, -1, true) == Pair{-1, 0}));
        QVERIFY((noise(R::PreserveDetails, 40, true) == Pair{0, 40}));
        QVERIFY((noise(R::PreserveDetails, 90, false) == Pair{40, -1}));
        QVERIFY((noise(R::Bilinear, -1, true) == Pair{-1, 0}));
        QVERIFY((noise(R::PreserveDetails, -1, true, img::atn::ImageSize{.width = 40, .method = R::PreserveDetails, .noise = 70}) == Pair{70, 70}));
        QVERIFY((noise(R::PreserveDetails, -1, true, img::atn::ImageSize{.width = 40, .method = R::PreserveDetails}) == Pair{0, 0}));
        QSettings().remove(QStringLiteral("imageSize/noise"));

        // Transformation manuelle : la méthode de départ suit la préférence, tant que rien n'est choisi dans la barre
        auto* menu = w.findChild<QComboBox*>(QStringLiteral("transformMethod"));
        QVERIFY(canvas->beginTransform());
        QCOMPARE(menu->currentText(), QStringLiteral("Bicubique plus net"));
        canvas->cancelTransform();
        prefer(4);
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({100, 75, 200, 150}, {128, 128, 128, 255});
        for (int x = 100; x < 300; x += 10) s->doc().activeLayer()->pixels.fillRect({x, 75, 1, 150}, {0, 0, 0, 255});
        for (int y = 75; y < 225; y += 10) s->doc().activeLayer()->pixels.fillRect({100, y, 200, 1}, {0, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 400, 300));
        s->commit(QStringLiteral("Quadrillage"));
        const img::Layer source = *s->doc().activeLayer();
        QVERIFY(canvas->beginTransform());
        QCOMPARE(menu->currentText(), QStringLiteral("Bicubique plus lisse"));
        t.scaleX = t.scaleY = 0.57;
        img::Affine m = t.matrix();
        emit canvas->transformChanged();
        canvas->commitTransform();
        QVERIFY(same(*s->doc().activeLayer(), img::transformedLayer(source, m, R::BicubicSmoother)));
        s->undo();
        QVERIFY(canvas->beginTransform());
        menu->setCurrentIndex(menu->findData(int(R::Bilinear)));
        canvas->cancelTransform();
        prefer(5);
        QVERIFY(canvas->beginTransform());
        QCOMPARE(menu->currentText(), QStringLiteral("Bilinéaire"));
        canvas->cancelTransform();
        resetTool(w.tools(), Tool::Move);
        QVERIFY(t.method == R::BicubicSharper);
        // Répéter la dernière transformation garde sa méthode à elle, sans changer celle de la prochaine boîte
        TransformState last = t;
        last.box = QRectF(100, 75, 200, 150), last.x = 200, last.y = 150, last.scaleX = last.scaleY = 0.5, last.method = R::Nearest;
        QVERIFY(canvas->repeatTransform(last));
        QVERIFY(same(*s->doc().activeLayer(), img::transformedLayer(source, {0.5, 0, 0, 0.5, 100, 75}, R::Nearest)));
        QVERIFY(t.method == R::BicubicSharper && !t.methodPicked);
        s->undo();

        // L et H des Propriétés
        prefer(1);
        w.propertiesPanel()->field(QStringLiteral("width"))->setValue(100);
        QMetaObject::invokeMethod(w.propertiesPanel()->field(QStringLiteral("width")), "editingFinished");
        QTRY_VERIFY(img::contentBounds(*s->doc().activeLayer()).w == 100);
        QVERIFY(same(*s->doc().activeLayer(), img::transformedLayer(source, {0.5, 0, 0, 0.5, 50, 37.5}, R::Nearest)));
        s->undo();

        // Déformation : contour net avec Au plus proche, quelle que soit la méthode de la barre
        const auto partial = [&] {
            int count = 0;
            for (int y = 0; y < 300; ++y)
                for (int x = 0; x < 400; ++x) {
                    const int a = s->doc().activeLayer()->pixelAt(x, y).a;
                    count += a > 0 && a < 255;
                }
            return count;
        };
        for (const int row : {1, 2}) {
            prefer(row);
            QVERIFY(canvas->beginTransform(CanvasWidget::TransformMode::Warp));
            menu->setCurrentIndex(menu->findData(int(R::Bilinear)));
            t.warp->mesh->points[0][0] -= 15, t.warp->mesh->points[0][1] -= 12;
            emit canvas->transformChanged();
            canvas->commitTransform();
            QVERIFY2(row == 1 ? partial() == 0 : partial() > 0, qPrintable(QString::number(partial())));
            s->undo();
        }

        // Redresser le calque sans recadrer suit la préférence ; avec recadrage, toujours le Bicubique
        s->setActiveLayer(1);
        for (const int row : {1, 3, 5}) {
            prefer(row);
            const R method = Preferences::kInterpolations[size_t(row)];
            img::Document kept = s->doc();
            QVERIFY(s->straighten({100, 100}, {200, 120}, false, w.tools().transformInterpolation()));
            const double turn = -std::atan2(20, 100), cs = std::cos(turn), sn = std::sin(turn);
            QVERIFY(same(s->doc().layer(1), img::transformedLayer(kept.layer(1), {cs, sn, -sn, cs, 200 - (cs * 200 - sn * 150), 150 - (sn * 200 + cs * 150)}, method)));
            s->undo();
        }
        QImage straight;
        for (const R method : {R::Bicubic, R::Nearest}) {
            QVERIFY(s->straighten({100, 100}, {200, 120}, true, method));
            if (straight.isNull()) straight = s->render();
            QCOMPARE(s->render(), straight);
            s->undo();
        }
        // Une étape de Transformation sans méthode suit la préférence, sans en faire celle d'un choix
        s->setActiveLayer(1);
        prefer(5);
        img::atn::Op half{.kind = img::atn::Op::Kind::Transform, .v = {50, 50, 0, 0, 0, 0}};
        QVERIFY(w.findChild<ActionsPanel*>()->playSteps({{.command = std::string(img::kActionPhotoshopStep), .values = {img::atn::value(half)}}}));
        QVERIFY(same(s->doc().layer(1), img::transformedLayer(source, {0.5, 0, 0, 0.5, 100, 75}, R::BicubicSharper)));
        s->undo();

        // Recadrage vers une taille, et Recadrage de perspective : la même méthode que Taille de l'image et que le noyau
        for (const int row : {0, 1, 5}) {
            prefer(row);
            const R method = Preferences::kInterpolations[size_t(row)];
            s->combineSelection(img::Mask::rect(400, 300, {100, 75, 180, 120}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
            w.setTool(Tool::Crop);
            QCOMPARE(canvas->cropRect(), QRect(100, 75, 180, 120));
            canvas->takeCropSelection(); // sur le cadre intact, la taille prendrait toute l'image (PhotoCraft #11011)
            w.tools().crop.ratio = CropSettings::Size;
            w.tools().crop.width = {90, 0}, w.tools().crop.height = {60, 0};
            canvas->refitCrop(); // la taille choisie sur le cadre de la sélection ; gardée seulement, elle n'y compte pas (PhotoCraft #27222)
            img::Document expected = s->doc();
            img::cropDocument(expected, {100, 75, 180, 120}, true);
            img::resizeDocument(expected, 90, 60, method);
            canvas->commitCrop();
            QCOMPARE(QSize(s->doc().width(), s->doc().height()), QSize(90, 60));
            QVERIFY(same(s->doc().layer(1), expected.layer(1)));
            s->undo();
            s->undo();
            w.setTool(Tool::PerspectiveCrop);
            w.tools().perspective.width = {60, 0}, w.tools().perspective.height = {40, 0};
            for (const QPointF at : {QPointF(110, 90), QPointF(200, 90), QPointF(200, 150), QPointF(110, 150)}) QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc(at).toPoint());
            QVERIFY(canvas->perspectiveQuad());
            expected = s->doc();
            QVERIFY(img::perspectiveCrop(expected, *canvas->perspectiveQuad(), 60, 40, method));
            canvas->commitCrop();
            QCOMPARE(s->doc().width(), 60);
            QVERIFY(same(s->doc().layer(1), expected.layer(1)));
            s->undo();
        }
        w.setTool(Tool::Move);
    }

    // La boîte d'un objet dynamique est le cadre de son contenu : elle se rouvre tournée avec lui, ses champs comptés depuis
    // le contenu (PhotoCraft, placed_box)
    // Déformation rouvre celle d'un objet dynamique, la remplace, et Réinitialiser la retire (PhotoCraft #27783, #12491)
    void storedWarpReopens()
    {
        MainWindow w;
        w.resize(1500, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, false);
        Session* s = canvas->session();
        TransformState& t = w.tools().transform;
        const auto layer = [&]() -> img::Layer& { return s->doc().layer(0); };
        const auto warps = [&] {
            int n = 0;
            for (const auto& step : layer().smart->steps) n += std::holds_alternative<img::Warp>(step);
            return n;
        };
        const auto image = [&](const img::Layer& l) {
            QImage out(400, 300, QImage::Format_RGBA8888_Premultiplied);
            out.fill(Qt::transparent);
            l.pixels.readRect({-l.x, -l.y, 400, 300}, out.bits(), out.bytesPerLine());
            return out;
        };
        // La plus grande différence d'une image à l'autre
        const auto apart = [](const QImage& a, const QImage& b) {
            int most = 0;
            for (int y = 0; y < a.height(); ++y)
                for (int x = 0; x < a.width() * 4; ++x) most = std::max(most, std::abs(int(a.constScanLine(y)[x]) - int(b.constScanLine(y)[x])));
            return most;
        };
        const auto warpCommand = [&] {
            canvas->setFocus();
            w.command(QStringLiteral("edit.transform.warp"))->trigger();
            return canvas->isTransforming() && t.warp;
        };
        layer().pixels.fillRect({100, 80, 80, 40}, img::Rgba8{200, 60, 20, 255});
        s->commit(QStringLiteral("pixels"));
        QVERIFY(img::convertToSmartObject(s->doc()));
        s->commit(QStringLiteral("objet"));
        emit s->layersChanged();
        QTRY_VERIFY(w.command(QStringLiteral("edit.transform.warp"))->isEnabled());

        // Trois poses : droite, agrandie et déplacée ; tournée ; en miroir
        const double c = std::cos(0.5), n = std::sin(0.5);
        const std::array<img::Homography, 3> poses{img::Homography{{1.5, 0, -60, 0, 1.5, -40, 0, 0, 1}}, img::Homography{{c, -n, 90, n, c, -60, 0, 0, 1}},
                                                   img::Homography{{-1, 0, 330, 0, 1, 10, 0, 0, 1}}};
        const auto start = layer();
        for (size_t k = 0; k < poses.size(); ++k) {
            layer() = start;
            QVERIFY(img::transformSmartObject(layer(), poses[k]));
            const QImage flat = image(layer());
            layer() = start;
            img::Warp arc{.style = img::WarpStyle::Arc, .bend = 40, .bounds = {100, 80, 180, 120}};
            QVERIFY(img::warpSmartObject(layer(), arc));
            QVERIFY(img::transformSmartObject(layer(), poses[k]));
            s->commit(QStringLiteral("déformé"));
            const QImage warped = image(layer());
            const int steps = s->history().count();

            // Ouverte puis validée sans y toucher : aucune étape, rien ne change
            QVERIFY(warpCommand());
            QVERIFY(t.stored.has_value());
            QCOMPARE(t.stored->overSource, k > 0);
            QCOMPARE(t.warp->style, k == 0 ? img::WarpStyle::Arc : img::WarpStyle::Custom);
            if (k == 0) {
                QCOMPARE(t.warp->bend, 40.0);
                QCOMPARE(t.warp->bounds, (img::Box{90, 80, 210, 140}));
            }
            const QImage preview = canvas->grab().toImage();
            canvas->commitTransform();
            QCOMPARE(s->history().count(), steps);
            QCOMPARE(warps(), 1);
            QCOMPARE(apart(image(layer()), warped), 0);
            // L'aperçu rouvert montrait l'objet à sa place : les pixels pleins y sont peints, sauf sous les traits de la grille
            const img::Rect b = img::contentBounds(layer());
            int solid = 0, painted = 0;
            for (int y = b.y; y < b.y + b.h; y += 3)
                for (int x = b.x; x < b.x + b.w; x += 3) {
                    if (layer().pixelAt(x, y).a != 255) continue;
                    ++solid;
                    const QColor seen = preview.pixelColor(canvas->fromDoc(QPointF(x + 0.5, y + 0.5)).toPoint() * preview.devicePixelRatio());
                    painted += seen.red() > 150 && seen.green() < 110 && seen.blue() < 80;
                }
            QVERIFY2(solid > 100 && painted > solid * 0.8, qPrintable(QStringLiteral("%1 sur %2").arg(painted).arg(solid)));

            // Une autre grille la remplace : toujours une seule déformation
            QVERIFY(warpCommand());
            if (t.warp->style != img::WarpStyle::Custom) t.warp = img::resizeWarp(*t.warp, 1);
            for (auto& p : t.warp->mesh->points) p[0] += 12;
            const img::Warp edited = *t.warp;
            canvas->commitTransform();
            QCOMPARE(warps(), 1);
            QCOMPARE(s->history().count(), steps + 1);
            QVERIFY(warpCommand());
            for (size_t i = 0; i < edited.mesh->points.size(); ++i)
                QVERIFY(std::abs(t.warp->mesh->points[i][0] - edited.mesh->points[i][0]) < 1e-6 && std::abs(t.warp->mesh->points[i][1] - edited.mesh->points[i][1]) < 1e-6);

            // Un point d'ancrage devenu un angle sans rien déplacer : une étape, et l'angle est encore là à la réouverture
            t.warp = img::resizeWarp(*t.warp, 2);
            canvas->commitTransform();
            const int divided = s->history().count();
            QVERIFY(warpCommand());
            size_t anchor = 0;
            while (anchor < t.warp->mesh->points.size() && !t.warp->convertAnchor(anchor)) ++anchor;
            QCOMPARE(t.warp->corners.size(), 1u);
            canvas->commitTransform();
            QCOMPARE(s->history().count(), divided + 1);
            QVERIFY(warpCommand());
            QVERIFY(t.warp->isCorner(anchor));

            // Réinitialiser : un pas annulable, puis la déformation part et le placement reste
            auto* reset = w.findChild<QToolButton*>(QStringLiteral("resetWarp"));
            QVERIFY(reset && reset->isVisible());
            reset->click();
            QVERIFY(t.warp->isIdentity() && t.stored && t.stored->edited);
            QVERIFY(canvas->stepWarp(-1));
            QVERIFY(!t.stored->edited && !t.warp->isIdentity());
            QVERIFY(canvas->stepWarp(1));
            canvas->commitTransform();
            QCOMPARE(warps(), 0);
            QCOMPARE(apart(image(layer()), flat), 0);
            // Retour au départ : une nouvelle déformation part d'une grille neuve
            QVERIFY(warpCommand());
            QVERIFY(!t.stored);
            canvas->cancelTransform();
        }

        // Déformé sur l'objet tourné, puis enregistré en PSD et relu : la même grille de 3 × 3, droite, et la même image
        // (PhotoCraft #10325, #27072)
        {
            layer() = start;
            QVERIFY(img::transformSmartObject(layer(), poses[1]));
            s->commit(QStringLiteral("tourné"));
            QVERIFY(warpCommand());
            QVERIFY(!t.stored);
            t.warp = img::resizeWarp(*t.warp, 3);
            const size_t row = t.warp->mesh->nx();
            for (const size_t p : {3 * row + 3, 6 * row + 6}) // deux points opposés du carreau du milieu, avec leurs poignées
                for (const size_t q : {p - row, p - 1, p, p + 1, p + row}) t.warp->mesh->points[q][0] += p < 4 * row ? 14 : -14, t.warp->mesh->points[q][1] += p < 4 * row ? -12 : 12;
            const img::Warp made = *t.warp;
            canvas->commitTransform();
            const QImage before = image(layer());
            std::string error;
            const auto bytes = img::writePsd(s->doc(), error);
            QVERIFY2(!bytes.empty(), error.c_str());
            img::Document read;
            QVERIFY2(img::readPsd(bytes, read, error), error.c_str());
            s->replaceDocument(std::move(read), QStringLiteral("relu"));
            QVERIFY(layer().smart);
            QVERIFY(apart(image(layer()), before) <= 24);
            const QImage kept = image(layer());
            const int steps = s->history().count();
            QVERIFY(warpCommand());
            QVERIFY(t.stored && !t.stored->overSource);
            QCOMPARE(t.warp->mesh->us.size(), size_t(4));
            QCOMPARE(t.warp->mesh->vs.size(), size_t(4));
            for (size_t i = 0; i < 4; ++i) QVERIFY(std::abs(t.warp->bounds[i] - made.bounds[i]) <= 1);
            for (const double u : {0.35, 0.5, 0.65})
                for (const double v : {0.35, 0.5, 0.65}) {
                    const auto a = made.mesh->eval(u, v), b = t.warp->mesh->eval(u, v);
                    QVERIFY2(std::hypot(a[0] - b[0], a[1] - b[1]) < 2, qPrintable(QStringLiteral("%1 %2").arg(a[0] - b[0]).arg(a[1] - b[1])));
                }
            canvas->commitTransform(); // sans y toucher : rien ne change
            QCOMPARE(s->history().count(), steps);
            QCOMPARE(apart(image(layer()), kept), 0);
            // Une retouche garde la place de l'objet
            const img::Rect was = img::contentBounds(layer());
            QVERIFY(warpCommand());
            for (auto& p : t.warp->mesh->points) p[0] += 10;
            canvas->commitTransform();
            const img::Rect now = img::contentBounds(layer());
            QVERIFY2(std::abs(now.x - was.x - 10) <= 2 && std::abs(now.y - was.y) <= 2 && std::abs(now.w - was.w) <= 3 && std::abs(now.h - was.h) <= 3,
                     qPrintable(QStringLiteral("%1 %2 %3 %4 → %5 %6 %7 %8").arg(was.x).arg(was.y).arg(was.w).arg(was.h).arg(now.x).arg(now.y).arg(now.w).arg(now.h)));
            QCOMPARE(warps(), 1);
        }

        // Un fichier de PhotoCraft garde la grille sur le cadre, dans l'objet, de la boîte où elle a été faite : cette boîte se
        // retrouve, même quand ce n'est pas celle des pixels (#27072)
        {
            const img::Homography tilted = *img::Homography::rectToQuad({100, 80, 180, 120}, {{{120, 90}, {230, 110}, {220, 190}, {110, 160}}});
            for (const auto& [pose, made] : {std::pair{poses[1], img::Box{100, 60, 260, 190}}, {poses[1], img::Box{90.5, 70.25, 250, 180}}, {tilted, img::Box{100, 80, 250, 210}}}) {
                img::Warp grid;
                grid.bounds = made;
                grid.mesh = img::BezierMesh::identity(made, 2, 2);
                for (const size_t p : {17u, 23u, 24u, 25u, 31u}) grid.mesh->points[p][0] += 12, grid.mesh->points[p][1] -= 9; // le milieu et ses poignées
                // Ce que PhotoCraft enregistre (placed_warp) : 8 × 8 carreaux sur le cadre de la boîte vue de l'objet
                const img::Homography in = *pose.inverted();
                const auto at = [](const img::Homography& h, img::P2 p) { const auto [x, y] = h.apply(p[0], p[1]); return img::P2{x, y}; };
                img::Box b{1e9, 1e9, -1e9, -1e9};
                for (const img::P2 corner : {img::P2{made[0], made[1]}, img::P2{made[2], made[1]}, img::P2{made[2], made[3]}, img::P2{made[0], made[3]}}) {
                    const auto p = at(in, corner);
                    b = {std::min(b[0], p[0]), std::min(b[1], p[1]), std::max(b[2], p[0]), std::max(b[3], p[1])};
                }
                std::vector<double> knots;
                for (int k = 0; k <= 8; ++k) knots.push_back(k / 8.0);
                img::Warp stored;
                stored.bounds = b;
                stored.mesh = img::BezierMesh::fit([&](double u, double v) {
                    const auto p = at(pose, {b[0] + u * (b[2] - b[0]), b[1] + v * (b[3] - b[1])});
                    const auto q = grid.map(p[0], p[1]);
                    return at(in, {q.first, q.second});
                }, knots, knots);
                layer() = start;
                QVERIFY(img::warpSmartObject(layer(), stored));
                QVERIFY(img::transformSmartObject(layer(), pose));
                const auto back = img::storedWarp(layer());
                QVERIFY(back && !back->overSource);
                for (size_t i = 0; i < 4; ++i) QVERIFY2(std::abs(back->box[i] - made[i]) < 1e-3 && back->warp.bounds == back->box, qPrintable(QStringLiteral("%1 : %2 au lieu de %3").arg(i).arg(back->box[i]).arg(made[i])));
                QVERIFY2(back->warp.mesh->us.size() == 3 && back->warp.mesh->vs.size() == 3, qPrintable(QStringLiteral("%1 × %2").arg(back->warp.mesh->us.size()).arg(back->warp.mesh->vs.size())));
                // Sur l'objet, elle déforme comme avant à un pixel près
                for (const double x : {105.0, 140.0, 175.0})
                    for (const double y : {84.0, 100.0, 116.0}) {
                        const auto p = at(pose, {x, y});
                        const auto [wx, wy] = grid.map(p[0], p[1]);
                        const auto [gx, gy] = back->warp.map(p[0], p[1]);
                        QVERIFY(std::hypot(wx - gx, wy - gy) < 1);
                    }
            }
        }

        // Transformation manuelle puis Déformation par le bouton : la même grille ; boîte déjà déplacée, une nouvelle
        layer() = start;
        QVERIFY(img::warpSmartObject(layer(), img::Warp{.style = img::WarpStyle::Flag, .bend = 30, .bounds = {100, 80, 180, 120}}));
        s->commit(QStringLiteral("drapeau"));
        QVERIFY(canvas->beginTransform());
        canvas->toggleWarp();
        QVERIFY(t.stored && t.warp->style == img::WarpStyle::Flag);
        canvas->toggleWarp(); // la grille reste sous la boîte
        QVERIFY(!t.warp && t.held);
        canvas->cancelTransform();
        QCOMPARE(warps(), 1);
        QVERIFY(canvas->beginTransform());
        t.x += 20;
        canvas->toggleWarp();
        QVERIFY(t.warp && !t.stored);
        canvas->cancelTransform();
        QCOMPARE(warps(), 1);

        // Un masque lié a suivi la déformation : elle ne se rouvre pas
        layer().mask.emplace();
        s->commit(QStringLiteral("masque"));
        QVERIFY(warpCommand());
        QVERIFY(!t.stored);
        canvas->cancelTransform();
    }

    // L et H d'un objet dynamique partent de la taille de son contenu (100 % : sa taille d'origine), un objet déformé se
    // convertit en calques, et un PSB s'importe, se lie, remplace un contenu et en sort
    void smartObjectSizePsbAndWarpToLayers()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        MainWindow w;
        w.resize(1500, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        // Un PSB de deux calques, et un autre
        const auto psb = [&](const char* name, img::Rgba8 color) {
            auto* canvas = w.newDocument(80, 40, true);
            canvas->session()->doc().layer(0).pixels.fillRect({0, 0, 80, 40}, color);
            const int over = canvas->session()->doc().addLayer("Dessus");
            canvas->session()->doc().layer(over).pixels.fillRect({0, 0, 20, 40}, {0, 0, 255, 255});
            canvas->session()->commit(QStringLiteral("PSB"));
            const QString path = dir.filePath(QLatin1String(name));
            const bool ok = w.writeFile(canvas, path);
            canvas->session()->markSaved({});
            w.command(QStringLiteral("file.close"))->trigger();
            QFile f(path);
            // Version 2 : c'est bien un PSB
            return ok && f.open(QIODevice::ReadOnly) && f.read(6) == QByteArray("8BPS\0\2", 6) ? path : QString();
        };
        const QString first = psb("un.psb", {200, 0, 0, 255}), second = psb("deux.psb", {0, 200, 0, 255});
        QVERIFY(!first.isEmpty() && !second.isEmpty());
        auto* canvas = w.newDocument(300, 200, true);
        auto* s = canvas->session();
        const auto active = [&]() -> const img::Layer& { return *s->doc().activeLayer(); };
        const auto center = [&] { return s->render().pixelColor(150, 100); };
        for (const bool linked : {true, false}) {
            w.placeFile(linked, first);
            canvas->commitTransform();
            QVERIFY(active().smart && active().smart->contents->layerCount() == 2);
            QCOMPARE(active().smart->linked(), linked);
            QCOMPARE(center(), QColor(200, 0, 0));
        }
        w.replaceSmartContents(second);
        QCOMPARE(center(), QColor(0, 200, 0));
        const QString out = dir.filePath(QStringLiteral("sorti.psb"));
        w.exportSmartContents(out);
        img::Document back;
        QString error;
        QVERIFY2(psdfiles::read(out, back, error), qPrintable(error));
        QVERIFY(back.layerCount() == 2 && back.width() == 80);
        const QString whole = dir.filePath(QStringLiteral("tout.psd"));
        QVERIFY(w.writeFile(canvas, whole, true));
        img::Document reread;
        QVERIFY2(psdfiles::read(whole, reread, error), qPrintable(error));
        QVERIFY(reread.activeLayer()->smart && reread.activeLayer()->smart->contents->layerCount() == 2);

        // 50 % : les champs le disent à la réouverture ; 100 % rend la taille du contenu
        for (const auto [from, to, size] : {std::tuple{100., 50., 40}, std::tuple{50., 100., 80}}) {
            QVERIFY(canvas->beginTransform());
            auto* width = w.findChild<QDoubleSpinBox*>(QStringLiteral("transformWidth"));
            auto* height = w.findChild<QDoubleSpinBox*>(QStringLiteral("transformHeight"));
            QVERIFY(width && height);
            QCOMPARE(width->value(), from);
            QCOMPARE(height->value(), from);
            width->setValue(to);
            QCOMPARE(height->value(), to); // proportions liées
            canvas->commitTransform();
            QCOMPARE(img::contentBounds(active()).w, size);
        }

        // Déformé, deux calques : prévenu que la déformation part ; Annuler ne change rien
        const auto warp = [&] {
            QVERIFY(s->editLayers([](img::Document& d) {
                const img::Rect b = img::contentBounds(*d.activeLayer());
                return img::warpSmartObject(d.layer(d.active()), img::Warp{.style = img::WarpStyle::Arc, .bend = 50, .bounds = {double(b.x), double(b.y), double(b.right()), double(b.bottom())}});
            }, QStringLiteral("Déformation")));
        };
        const auto answer = [&](const char* name, QMessageBox::StandardButton button, bool& asked) {
            QTimer::singleShot(0, &w, [&asked, name, button] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                const auto close = qScopeGuard([&] { if (box->isVisible()) box->reject(); });
                QCOMPARE(box->objectName(), QLatin1String(name));
                asked = true;
                box->button(button)->click();
            });
            w.command(QStringLiteral("layer.smartObjects.convertToLayers"))->trigger();
        };
        QSettings().remove(QStringLiteral("dialogs/convertToLayersRetainSkip"));
        warp();
        const QImage arched = s->render();
        const int layers = s->doc().layerCount();
        for (const bool yes : {false, true}) {
            bool asked = false;
            answer("convertToLayersWarpBox", yes ? QMessageBox::Ok : QMessageBox::Cancel, asked);
            QVERIFY(asked);
            QCOMPARE(s->doc().layerCount(), yes ? layers + 2 : layers);
            if (!yes) QCOMPARE(s->render(), arched);
        }
        QVERIFY(active().group);
        s->undo();
        QCOMPARE(s->render(), arched);
        s->undo();
        // Un seul calque : la question de la transformation ; Oui garde l'image, Non rend le calque droit
        s->editLayers([](img::Document& d) {
            img::Document c(80, 40);
            c.addLayer("Seul");
            c.layer(0).pixels.fillRect({0, 0, 80, 40}, {90, 60, 30, 255});
            return img::replaceSmartContents(d, d.activeLayer()->smart->contentsId, std::make_shared<const img::Document>(std::move(c)), false) > 0;
        }, QStringLiteral("Contenu"));
        warp();
        const QImage bent = s->render();
        for (const bool yes : {true, false}) {
            bool asked = false;
            answer("convertToLayersRetainBox", yes ? QMessageBox::Yes : QMessageBox::No, asked);
            QVERIFY(asked && !active().smart);
            if (yes) QCOMPARE(s->render(), bent);
            else QCOMPARE(img::contentBounds(active()).h, 40);
            s->undo();
            QVERIFY(active().smart);
        }
        s->markSaved({});
    }

    void smartObjectBoxStaysOnTheObject()
    {
        MainWindow w;
        w.resize(1500, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, false);
        Session* s = canvas->session();
        ToolState& tools = w.tools();
        s->doc().layer(0).pixels.fillRect({100, 80, 80, 40}, img::Rgba8{200, 60, 20, 255});
        s->commit(QStringLiteral("pixels"));
        QVERIFY(img::convertToSmartObject(s->doc()));
        s->commit(QStringLiteral("objet"));
        const auto h = [](double a, double b, double c, double d, double e, double f) { return img::Homography{{a, b, c, d, e, f, 0, 0, 1}}; };
        const double k = std::sqrt(3.0) / 4; // 50 %, 30 degrés
        QVERIFY(img::transformSmartObject(s->doc().layer(0), h(k, -0.25, 150, 0.25, k, 60)));
        s->commit(QStringLiteral("tourné"));
        const auto pose = *img::smartPose(s->doc().layer(0));
        const auto corner = [&](double x, double y) {
            const auto [u, v] = pose.apply(x, y);
            return QPointF(u, v);
        };
        const auto near = [](QPointF a, QPointF b, double tol = 1e-6) { return std::hypot(a.x() - b.x(), a.y() - b.y()) < tol; };

        QVERIFY(canvas->beginTransform());
        TransformState& t = tools.transform;
        QVERIFY(t.placed.has_value());
        QCOMPARE(t.box, QRectF(0, 0, 80, 40));
        QVERIFY(std::abs(t.scaleX - 0.5) < 1e-9 && std::abs(t.scaleY - 0.5) < 1e-9 && std::abs(t.angle - 30) < 1e-9 && std::abs(t.skewX) < 1e-9);
        QVERIFY(near(t.map({0, 0}), corner(0, 0)) && near(t.map({80, 40}), corner(80, 40)));
        QVERIFY(t.isIdentity());
        QVERIFY(near(t.referenceStart(), t.pivot()));
        // Entrée sans rien toucher : une étape, le placement inchangé (#17911)
        int steps = s->history().count();
        canvas->commitTransform();
        QCOMPARE(s->history().count(), steps + 1);
        QVERIFY(img::smartPose(s->doc().layer(0))->m == pose.m);

        // Une échelle s'ajoute au placement, la rotation reste
        QVERIFY(canvas->beginTransform());
        const std::array<QPointF, 2> want{t.pivot() + 2 * (corner(0, 0) - t.pivot()), t.pivot() + 2 * (corner(80, 0) - t.pivot())};
        t.scaleX *= 2;
        t.scaleY *= 2;
        QVERIFY(!t.isIdentity());
        canvas->commitTransform();
        const auto big = *img::smartPose(s->doc().layer(0));
        const auto [x0, y0] = big.apply(0, 0);
        const auto [x1, y1] = big.apply(80, 0);
        QVERIFY(near({x0, y0}, want[0]) && near({x1, y1}, want[1]));
        // « Répéter » refait le geste, une échelle de 200 %, et non la valeur des champs
        QVERIFY(tools.lastTransform && !tools.lastTransform->placed);
        QVERIFY(std::abs(tools.lastTransform->scaleX - 2) < 1e-9 && std::abs(tools.lastTransform->angle) < 1e-9);

        // Retour au contenu tel quel : 100 %, 0 degré
        QVERIFY(canvas->beginTransform());
        QVERIFY(std::abs(t.scaleX - 1) < 1e-9);
        t.scaleX = t.scaleY = 1;
        t.angle = 0;
        canvas->commitTransform();
        const auto flat = *img::smartPose(s->doc().layer(0));
        QVERIFY(std::abs(flat.m[0] - 1) < 1e-9 && std::abs(flat.m[1]) < 1e-9 && std::abs(flat.m[4] - 1) < 1e-9);

        // Déformation depuis une boîte déplacée : la grille part de la place de la boîte ; la quitter rend la boîte
        QVERIFY(canvas->beginTransform());
        t.angle = 20;
        const QPointF kept = t.map({80, 40});
        const auto moved = *t.docProjection();
        QVERIFY(canvas->beginTransform(CanvasWidget::TransformMode::Warp));
        const QRectF f = t.placed->frame;
        const auto mid = t.warp->map(f.center().x(), f.center().y());
        const auto [mx, my] = moved.apply(f.center().x(), f.center().y());
        QVERIFY(near({mid.first, mid.second}, {mx, my}));
        QVERIFY(canvas->beginTransform(CanvasWidget::TransformMode::Free));
        QVERIFY(!t.warp && !t.held && near(t.map({80, 40}), kept));
        canvas->cancelTransform();

        // Les options de transformation de Déplacement se posent sur l'objet tourné ; un calque de pixels garde son cadre droit
        QVERIFY(canvas->beginTransform());
        t.angle = 45;
        canvas->commitTransform();
        tools.tool = Tool::Move;
        tools.move.transformControls = true;
        const auto turned = *img::smartPose(s->doc().layer(0));
        const auto [cx, cy] = turned.apply(80, 0);
        const auto shown = canvas->moveControlsBox();
        QVERIFY(shown && near((*shown)[1], canvas->fromDoc({cx, cy}), 1e-3));
        tools.move.transformControls = false;
        s->setUnsaved(false);
    }

    // Transformation manuelle, Torsion, Distorsion et Perspective d'un objet dynamique : ni inclinaison ni Interpolation, une
    // case Lissage grisée à leur place (PhotoCraft #17883, #25394) ; son masque délié et un calque de pixels gardent la barre
    void transformBarOfSmartObjects()
    {
        using M = CanvasWidget::TransformMode;
        MainWindow w;
        w.resize(1500, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(120, 90, false);
        Session* s = canvas->session();
        s->doc().activeLayer()->pixels.fillRect({30, 30, 30, 20}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Bande"));
        auto* method = w.findChild<QComboBox*>(QStringLiteral("transformMethod"));
        auto* smoothing = w.findChild<QCheckBox*>(QStringLiteral("transformAntiAlias"));
        QWidget* skew = nullptr;
        for (auto* f : w.findChildren<QDoubleSpinBox*>())
            if (f->toolTip() == QStringLiteral("Définir l'inclinaison horizontale")) skew = f;
        QVERIFY(method && smoothing && skew);
        const auto shows = [&](bool object, M mode) {
            if (!canvas->beginTransform(mode)) return false;
            const bool right = smoothing->isHidden() == !object && method->isHidden() == object && skew->isHidden() == object && !smoothing->isEnabled() && !smoothing->isChecked();
            canvas->cancelTransform();
            return right;
        };
        const M modes[] = {M::Free, M::Skew, M::Distort, M::Perspective};
        for (const M mode : modes) QVERIFY(shows(false, mode));
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        QVERIFY(s->doc().activeLayer()->smart);
        for (const M mode : modes) QVERIFY(shows(true, mode));
        // Le mode pris dans la boîte ouverte garde cette barre
        QVERIFY(canvas->beginTransform());
        QVERIFY(canvas->beginTransform(M::Distort));
        QVERIFY(method->isHidden() && !smoothing->isHidden());
        canvas->cancelTransform();
        // Le masque délié seul
        img::LayerMask mask(0);
        mask.pixels.fillRect({30, 30, 20, 20}, {255, 255, 255, 255});
        mask.linked = false;
        s->doc().activeLayer()->mask = mask;
        s->commit(QStringLiteral("Masque"));
        s->setEditingMask(true);
        QVERIFY(s->maskTransformTarget());
        QVERIFY(shows(false, M::Free));
        s->setUnsaved(false);
    }

    // Edition › Transformation › Rotation de 180° et les autres préréglages laissent son interpolation à l'objet, dessiné avec
    // la préférence Interpolation de l'image ; la rotation de l'image n'y touche pas (PhotoCraft #28338)
    void presetTurnsSetTheObjectMethod()
    {
        using R = img::Resample;
        MainWindow w;
        Session* s = w.newDocument(120, 90, false)->session();
        s->doc().activeLayer()->pixels.fillRect({30, 30, 30, 20}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Bande"));
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        const auto method = [&] { return s->doc().activeLayer()->smart->method; };
        const auto drawn = [&] { return s->doc().activeLayer()->smart->drawn; };
        QVERIFY(!method());
        w.command(QStringLiteral("image.imageRotation.180"))->trigger();
        QVERIFY(!method() && !drawn());
        s->undo();
        w.tools().imageInterpolation = R::Nearest;
        for (const char* id : {"rotate180", "rotate90Cw", "rotate90Ccw", "flipHorizontal", "flipVertical"}) {
            w.command(QStringLiteral("edit.transform.") + QLatin1String(id))->trigger();
            QVERIFY2(!method() && drawn() == R::Nearest, id);
            s->undo();
            QVERIFY(!method() && !drawn());
        }
        // Avec d'autres calques et une sélection
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({10, 10, 40, 40}, {0, 255, 0, 255});
        s->commit(QStringLiteral("Fond"));
        const int object = s->doc().active() - 1;
        s->selectMask(img::Mask::rect(120, 90, {5, 5, 30, 30}), QStringLiteral("Sélection"));
        s->setLayerSelection({object, object + 1}, object + 1);
        w.command(QStringLiteral("edit.transform.flipHorizontal"))->trigger();
        QVERIFY(!s->doc().layer(object).smart->method && s->doc().layer(object).smart->drawn == R::Nearest);
        s->setUnsaved(false);
    }

    // La sélection qui suit ses pixels passe toujours en Bilinéaire, même quand eux prennent Au plus proche (PhotoCraft)
    void transformedSelectionIsBilinear()
    {
        using R = img::Resample;
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(120, 90, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.activeLayer()->pixels.fillRect({20, 20, 60, 40}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Bande"));
        s->selectMask(img::Mask::rect(120, 90, {30, 30, 20, 20}), QStringLiteral("Sélection"));
        const img::Mask start = d.selection();
        const auto partial = [&] {
            int n = 0;
            for (int y = 0; y < 90; ++y)
                for (int x = 0; x < 120; ++x) n += d.selection().at(x, y) > 0 && d.selection().at(x, y) < 255;
            return n;
        };
        QCOMPARE(partial(), 0);
        for (const int shape : {0, 1, 2}) {
            QVERIFY(canvas->beginTransform(shape == 2 ? CanvasWidget::TransformMode::Warp : CanvasWidget::TransformMode::Free));
            TransformState& t = w.tools().transform;
            t.method = R::Nearest;
            img::Mask expected;
            if (shape == 0) {
                t.angle = 20;
                expected = img::transformedMask(start, t.matrix(), R::Bilinear, 120, 90);
            } else if (shape == 1) {
                t.makeQuad();
                (*t.quad)[2] += QPointF(7, 5);
                expected = img::projectedMask(start, *t.homography(), R::Bilinear, 120, 90);
            } else {
                t.warp->mesh->points[0][0] -= 7;
                expected = img::warpedMask(start, *t.warp, R::Bilinear, 120, 90);
            }
            emit canvas->transformChanged();
            canvas->commitTransform();
            QVERIFY2(partial() > 0, qPrintable(QString::number(shape)));
            for (int y = 0; y < 90; ++y)
                for (int x = 0; x < 120; ++x) QCOMPARE(d.selection().at(x, y), expected.at(x, y));
            for (int y = 0; y < 90; ++y)
                for (int x = 0; x < 120; ++x) QVERIFY(shape == 2 || d.activeLayer()->pixelAt(x, y).a % 255 == 0); // les pixels, eux, au plus proche
            s->undo();
        }
        s->setUnsaved(false);
    }

    // Propriétés, L et H hors transformation, avec une sélection : les pixels choisis seuls, la boîte restant celle du calque
    // entier, et la sélection les suit ; un objet dynamique se transforme entier et laisse la sélection (PhotoCraft)
    void propertiesScaleTheSelectedPart()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(200, 200, false)->session();
        img::Document& d = s->doc();
        d.activeLayer()->pixels.fillRect({20, 20, 40, 40}, {255, 0, 0, 255});
        s->notifyPixels(s->docRect());
        s->commit(QStringLiteral("Carré"));
        const auto width = [&](double v) {
            auto* f = w.propertiesPanel()->field(QStringLiteral("width"));
            f->setValue(v);
            QMetaObject::invokeMethod(f, "editingFinished");
        };
        QTRY_VERIFY(w.propertiesPanel()->field(QStringLiteral("width")));
        s->selectMask(img::Mask::rect(200, 200, {40, 20, 20, 40}), QStringLiteral("Sélection")); // la moitié droite
        width(80); // × 2 depuis (20, 20) : la moitié droite va de 60 à 100, sur 80 de haut
        QCOMPARE(d.activeLayer()->pixelAt(30, 40).a, 255);
        QCOMPARE(d.activeLayer()->pixelAt(50, 40).a, 0);
        QCOMPARE(d.activeLayer()->pixelAt(80, 90).a, 255);
        QCOMPARE(d.activeLayer()->pixelAt(30, 90).a, 0);
        QCOMPARE(d.selection().bounds(), (img::Rect{60, 20, 40, 80}));
        s->undo();
        QCOMPARE(d.selection().bounds(), (img::Rect{40, 20, 20, 40}));
        // Sélection à côté des pixels : son contour seul, un calque comme deux
        s->selectMask(img::Mask::rect(200, 200, {70, 20, 20, 40}), QStringLiteral("Sélection"));
        const int step = s->history().index();
        width(80);
        QCOMPARE(d.selection().bounds(), (img::Rect{120, 20, 40, 80}));
        QCOMPARE(img::contentBounds(*d.activeLayer()), (img::Rect{20, 20, 40, 40}));
        QCOMPARE(s->history().index(), step + 1);
        s->undo();
        QCOMPARE(d.selection().bounds(), (img::Rect{70, 20, 20, 40}));
        s->addLayer();
        d.activeLayer()->pixels.fillRect({20, 20, 40, 40}, {0, 0, 255, 255});
        s->commit(QStringLiteral("Carré"));
        s->toggleLayerSelected(d.active() - 1);
        QCOMPARE(d.selectedLayers().size(), size_t(2));
        width(80);
        QCOMPARE(d.selection().bounds(), (img::Rect{120, 20, 40, 80}));
        for (const int i : d.selectedLayers()) QCOMPARE(img::contentBounds(d.layer(i)), (img::Rect{20, 20, 40, 40}));
        s->jumpTo(step);
        s->deselect();
        width(80);
        QCOMPARE(img::contentBounds(*d.activeLayer()), (img::Rect{20, 20, 80, 80}));
        s->undo();
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        s->selectMask(img::Mask::rect(200, 200, {40, 20, 20, 40}), QStringLiteral("Sélection"));
        width(80);
        QCOMPARE(img::contentBounds(*d.activeLayer()), (img::Rect{20, 20, 80, 80}));
        QCOMPARE(d.selection().bounds(), (img::Rect{40, 20, 20, 40}));
        // Un texte aussi, et il reste un texte
        img::TextContent t;
        t.text = "Texte";
        t.size = 30;
        t.m = {1, 0, 0, 1, 30, 60};
        s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        const img::Rect was = img::contentBounds(*d.activeLayer());
        s->selectMask(img::Mask::rect(200, 200, {was.x, was.y, was.w / 2, was.h}), QStringLiteral("Sélection"));
        const img::Rect outline = d.selection().bounds();
        width(was.w * 2);
        QVERIFY(d.activeLayer()->text && std::abs(d.activeLayer()->text->m[0] - 2) < 0.01);
        QVERIFY(std::abs(img::contentBounds(*d.activeLayer()).w - 2 * was.w) <= 2);
        QCOMPARE(d.selection().bounds(), outline);
        s->setUnsaved(false);
    }

    // La boîte dessine un objet dynamique avec la préférence Interpolation de l'image ; la méthode choisie dans les Propriétés
    // l'emporte et reste (PhotoCraft #28338, #28339)
    void transformMethodOfSmartObjects()
    {
        using R = img::Resample;
        MainWindow w;
        w.resize(1500, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(120, 90, false);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        s->doc().activeLayer()->pixels.fillRect({30, 30, 30, 20}, {255, 0, 0, 255});
        s->doc().activeLayer()->pixels.fillRect({45, 30, 15, 20}, {0, 0, 255, 255});
        s->notifyPixels(QRect(0, 0, 120, 90));
        s->commit(QStringLiteral("Bandes"));
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        const auto method = [&] { return s->doc().activeLayer()->smart->method; };
        const auto drawn = [&] { return s->doc().activeLayer()->smart->drawn; };
        QVERIFY(s->doc().activeLayer()->smart && !method());
        const auto transform = [&](std::optional<R> pick, bool quad) {
            TransformState& t = w.tools().transform;
            QVERIFY(canvas->beginTransform());
            if (pick) w.tools().imageInterpolation = *pick;
            t.scaleX = t.scaleY = 1.3;
            if (quad) {
                t.makeQuad();
                (*t.quad)[2] += QPointF(4, 6);
            }
            emit canvas->transformChanged();
            canvas->commitTransform();
        };
        transform(R::Nearest, false);
        QVERIFY(!method() && drawn() == R::Nearest);
        const img::Rect b = img::contentBounds(*s->doc().activeLayer());
        for (int x = b.x; x < b.right(); ++x) {
            const img::Rgba8 p = s->doc().activeLayer()->pixelAt(x, b.y + b.h / 2);
            QVERIFY(p.a < 255 || p.r == 255 || p.b == 255); // les deux couleurs ne se mêlent pas
        }
        // La préférence changée ensuite ne touche pas aux pixels ; la transformation suivante la prend
        transform(R::BicubicSharper, true);
        QVERIFY(!method() && drawn() == R::BicubicSharper);
        s->undo();
        QVERIFY(drawn() == R::Nearest);
        // Le choix des Propriétés l'emporte
        const int active = s->doc().active();
        QVERIFY(s->editLayers([&](img::Document& d) { return img::setSmartInterpolation(d.layer(active), R::Bilinear); }, QStringLiteral("Méthode")));
        transform(R::Nearest, true);
        QVERIFY(method() == R::Bilinear && s->doc().activeLayer()->smart->sampling() == R::Bilinear);
        s->setUnsaved(false);
    }

    // Une boîte dont les coins ne forment plus un parallélogramme ferait d'une forme dynamique un tracé normal :
    // l'appliquer pose d'abord la question. Oui l'applique en un état « Transformation manuelle », Non annule la
    // transformation ; « Ne plus afficher » est partagé avec les outils de tracé. Une boîte affine, plusieurs calques et
    // une boîte validée en route vers un autre outil ne demandent rien (PhotoCraft #25350).
    void freeTransformLiveShapeQuestion()
    {
        QSettings().remove(QStringLiteral("dialogs/liveShapeToPathSkip"));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        TransformState& t = w.tools().transform;
        const auto live = img::liveRect(100, 80, 160, 100, {});
        s->newShapeLayer(img::livePath(live), {255, 0, 0, 255}, QStringLiteral("Rectangle"), {}, {}, true, live);
        const int shape = s->doc().active();
        const int base = s->history().index();
        const auto isLive = [&] { return img::liveShape(*s->doc().layer(shape).vmask) != nullptr; };
        QVERIFY(isLive());
        int asked = 0;
        // La question attendue : le bouton nommé y répond, « Ne plus afficher » coché ou non
        const auto answer = [&](QMessageBox::StandardButton button, bool skip = false) {
            QTimer::singleShot(0, [&asked, button, skip] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box && box->objectName() == QStringLiteral("liveShapePrompt"));
                QCOMPARE(box->windowTitle(), QStringLiteral("Transformation manuelle"));
                ++asked;
                if (skip) box->checkBox()->setChecked(true);
                box->button(button)->click();
            });
        };
        const auto distort = [&] {
            QVERIFY(canvas->beginTransform());
            t.makeQuad();
            (*t.quad)[2] += QPointF(1, 2); // un coin déplacé d'un pixel ou deux suffit, même sur une grande forme
            emit canvas->transformChanged();
        };
        // Une boîte affine ne demande rien et la forme reste dynamique
        QVERIFY(canvas->beginTransform());
        t.scaleX = 1.5;
        emit canvas->transformChanged();
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!canvas->isTransforming());
        QVERIFY(isLive());
        QCOMPARE(s->history().index(), base + 1);
        s->undo();
        QVERIFY(canvas->beginTransform());
        t.scaleX = 1.5, t.angle = 20, t.skewX = 10;
        emit canvas->transformChanged();
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(s->history().index(), base + 1);
        s->undo();
        // Quatre coins restés en parallélogramme non plus
        QVERIFY(canvas->beginTransform());
        t.makeQuad();
        for (QPointF& corner : *t.quad) corner += QPointF(12, 5);
        emit canvas->transformChanged();
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!canvas->isTransforming());
        QVERIFY(isLive());
        s->undo();
        QCOMPARE(asked, 0);
        // Non : la transformation est annulée, la forme reste dynamique
        distort();
        answer(QMessageBox::No);
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(asked, 1);
        QVERIFY(!canvas->isTransforming() && isLive());
        QCOMPARE(s->history().index(), base);
        // Oui : un état « Transformation manuelle », la forme devient un tracé normal
        distort();
        answer(QMessageBox::Yes);
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(asked, 2);
        QVERIFY(!canvas->isTransforming() && !isLive());
        QCOMPARE(s->history().index(), base + 1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Transformation manuelle"));
        s->undo();
        QVERIFY(isLive());
        // Le bouton de la barre d'options et le double-clic dans la boîte demandent aussi
        distort();
        answer(QMessageBox::No);
        QToolButton* commit = nullptr;
        for (auto* b : w.findChildren<QToolButton*>())
            if (b->isVisible() && b->toolTip() == QStringLiteral("Valider la transformation (Entrée)")) commit = b;
        QVERIFY(commit);
        commit->click();
        QCOMPARE(asked, 3);
        QVERIFY(!canvas->isTransforming() && isLive());
        distort();
        answer(QMessageBox::No);
        QTest::mouseDClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({180, 130}).toPoint());
        QCOMPARE(asked, 4);
        QVERIFY(!canvas->isTransforming() && isLive());
        // Une boîte validée en route vers un autre outil s'applique sans question
        distort();
        w.setTool(Tool::Brush);
        QCOMPARE(asked, 4);
        QVERIFY(!canvas->isTransforming() && !isLive());
        QCOMPARE(s->history().index(), base + 1);
        s->undo();
        // Plusieurs calques dans la boîte : pas de question
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({300, 200, 40, 40}, {0, 0, 255, 255});
        s->commit(QStringLiteral("Carré"));
        const int states = s->history().index();
        s->setLayerSelection({shape, s->doc().active()}, shape);
        distort();
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(asked, 4);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(s->history().index(), states + 1);
        s->undo();
        s->setLayerSelection({shape}, shape);
        QVERIFY(isLive());
        // Oui avec « Ne plus afficher » : la boîte suivante s'applique sans question, et les outils de tracé non plus
        distort();
        answer(QMessageBox::Yes, true);
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(asked, 5);
        QVERIFY(!isLive());
        QVERIFY(QSettings().value(QStringLiteral("dialogs/liveShapeToPathSkip")).toBool());
        s->undo();
        s->setLayerSelection({shape}, shape);
        QVERIFY(isLive());
        distort();
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(asked, 5);
        QVERIFY(!canvas->isTransforming() && !isLive());
        QSettings().remove(QStringLiteral("dialogs/liveShapeToPathSkip"));
    }

    // Point de référence des contrôles de transformation (PhotoCraft #25467) : caché tant que la préférence ne le montre pas,
    // le centre déplace le calque ; montré, un seul glisser va jusqu'au bout de la souris
    void moveControlsReferencePoint()
    {
        MoveBench t;
        QVERIFY(t.open());
        const int layer = t.box(200, 200, 100, 80);
        img::Document& d = t.s->doc();
        t.w.tools().move.transformControls = true;
        t.w.tools().showReferencePoint = false;
        const auto at = [&](double x, double y) { return t.c->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to) {
            QTest::mousePress(t.c, Qt::LeftButton, {}, from);
            for (int i = 1; i <= 5; ++i) {
                const QPointF p = QPointF(from) + QPointF(to - from) * i / 5;
                QMouseEvent move(QEvent::MouseMove, p, t.c->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(t.c, &move);
            }
            QTest::mouseRelease(t.c, Qt::LeftButton, {}, to);
        };
        t.w.command(QStringLiteral("view.snap"))->setChecked(false);
        const auto centre = [&] { // l'image autour du centre du calque
            QApplication::processEvents();
            return t.c->grab(QRect(at(250, 240) - QPoint(8, 8), QSize(17, 17))).toImage();
        };
        const QImage hidden = centre();
        t.w.tools().showReferencePoint = true;
        t.c->update();
        QVERIFY(centre() != hidden);
        t.w.tools().showReferencePoint = false;
        t.c->update();
        QCOMPARE(centre(), hidden); // la préférence agit aussitôt
        drag(at(250, 240), at(300, 270));
        QVERIFY(!t.c->isTransforming());
        QCOMPARE(img::contentBounds(d.layer(layer)), (img::Rect{250, 230, 100, 80}));
        t.w.tools().showReferencePoint = true;
        drag(at(300, 270), at(330, 240));
        QVERIFY(t.c->isTransforming());
        const QPointF pivot = t.w.tools().transform.pivot();
        QVERIFY2(QLineF(pivot, QPointF(330, 240)).length() <= 1.5, qPrintable(QStringLiteral("%1 ; %2").arg(pivot.x()).arg(pivot.y())));
        QTest::keyClick(t.c, Qt::Key_Escape);
        QVERIFY(!t.c->isTransforming());
        QCOMPARE(img::contentBounds(d.layer(layer)), (img::Rect{250, 230, 100, 80}));
    }

    // Point de référence déplaçable de la transformation manuelle (règles de PhotoCraft, craft transform_box.rs)
    void transformReferencePoint()
    {
        MainWindow w;
        w.resize(1500, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer();
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        w.command(QStringLiteral("view.snap"))->trigger();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, from);
            for (int i = 1; i <= 4; ++i) {
                const QPointF p = QPointF(from) + QPointF(to - from) * i / 4;
                QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, to);
        };
        const auto near = [](QPointF a, QPointF b, double d = 1) { return QLineF(a, b).length() <= d; };
        s->doc().layer(1).pixels.fillRect({100, 100, 80, 40}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 400, 300));
        s->commit(QStringLiteral("Bande"));
        w.tools().showReferencePoint = w.tools().transformRelative = false;
        TransformState& t = w.tools().transform;
        const auto begin = [&] { w.command(QStringLiteral("edit.freeTransform"))->trigger(); };
        const auto click = [&](const char* name) { QTest::mouseClick(w.findChild<QWidget*>(QLatin1String(name)), Qt::LeftButton); };
        const auto fields = [&] {
            QList<QDoubleSpinBox*> out;
            for (auto* f : w.findChild<QWidget*>(QStringLiteral("transformWidth"))->parentWidget()->findChildren<QDoubleSpinBox*>(Qt::FindDirectChildrenOnly)) out << f;
            return out; // X, Y, L, H, angle…
        };
        begin();
        auto* shown = w.findChild<QCheckBox*>(QStringLiteral("referenceShown"));
        auto* grid = w.findChild<QWidget*>(QStringLiteral("referenceGrid"));
        QTRY_VERIFY(shown && shown->isVisible());
        QVERIFY(!shown->isChecked() && !grid->isEnabled());
        // Caché, le centre se glisse comme le reste de la boîte
        drag(at(140, 120), at(150, 120));
        QVERIFY(near(t.pivot(), {150, 120}) && t.reference() == QPointF(140, 120));
        QTest::keyClick(canvas, Qt::Key_Escape);
        begin();
        // Alt + clic le pose, même caché ; les pixels ne bougent pas
        drag(at(120, 110), at(123, 113), Qt::AltModifier);
        QVERIFY(near(t.pivot(), {123, 113}) && t.isIdentity());
        // Montré, il se saisit, et s'aimante aux neuf points de la boîte
        shown->click();
        QVERIFY(w.tools().showReferencePoint && grid->isEnabled());
        // Posé ailleurs que sur les neuf places : aucune case, positionnement relatif grisé (PhotoCraft #28333)
        const auto places = [&] {
            int checked = 0;
            for (int k = 0; k < 9; ++k) checked += w.findChild<QToolButton*>(QStringLiteral("referenceAnchor%1").arg(k))->isChecked();
            return checked;
        };
        auto* relative = w.findChild<QAbstractButton*>(QStringLiteral("transformRelative"));
        QVERIFY(places() == 0 && !relative->isEnabled());
        QVERIFY(Preferences::load().showReferencePoint);
        drag(at(123, 113), at(181, 101));
        QCOMPARE(t.reference(), QPointF(180, 100));
        QVERIFY(w.findChild<QToolButton*>(QStringLiteral("referenceAnchor2"))->isChecked());
        QVERIFY(places() == 1 && relative->isEnabled());
        QVERIFY(t.isIdentity());
        // La grille ; X et Y absolus puis relatifs
        click("referenceAnchor0");
        QCOMPARE(t.pivot(), QPointF(100, 100));
        QCOMPARE(fields()[0]->value(), 100.0);
        click("transformRelative");
        QCOMPARE(fields()[0]->value(), 0.0);
        fields()[0]->setValue(20);
        QCOMPARE(t.pivot(), QPointF(120, 100));
        click("transformRelative");
        QCOMPARE(fields()[0]->value(), 120.0);
        fields()[0]->setValue(100);
        QVERIFY(t.isIdentity());
        // L'échelle et l'angle tapés gardent ce coin en place
        fields()[2]->setValue(50);
        QVERIFY(near(t.map({100, 100}), {100, 100}, 1e-9) && near(t.map({180, 140}), {140, 120}, 1e-9));
        fields()[2]->setValue(100);
        // La rotation à la souris tourne autour de lui
        drag(at(300, 100), at(100, 250), Qt::ShiftModifier);
        QCOMPARE(t.angle, 90.0);
        QVERIFY(near(t.map({100, 100}), {100, 100}, 1e-9) && near(t.map({180, 100}), {100, 180}, 1e-9));
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(s->doc().layer(1).pixelAt(80, 150).a, uint8_t(255));
        QCOMPARE(s->doc().layer(1).pixelAt(150, 120).a, uint8_t(0));
        s->undo();

        // Alt + échelle : autour du point ; il suit la boîte quand un coin se tire
        begin();
        QCOMPARE(t.reference(), QPointF(140, 120)); // une nouvelle boîte repart du centre
        click("referenceAnchor3"); // milieu du côté gauche
        drag(at(180, 120), at(220, 120), Qt::AltModifier);
        QVERIFY(std::abs(t.scaleX - 1.5) < 0.03 && near(t.map({100, 120}), {100, 120}, 1e-9));
        QTest::keyClick(canvas, Qt::Key_Escape);
        begin();
        t.link = false;
        click("referenceAnchor8");
        drag(at(180, 140), at(260, 180), Qt::ControlModifier); // coins libres
        QVERIFY(t.quad && near(t.pivot(), {260, 180}));
        fields()[0]->setValue(fields()[0]->value() - 40);
        QVERIFY(near((*t.quad)[0], {60, 100}) && near(t.pivot(), {220, 180}));
        t.preset(img::Turn::Rotate180); // autour du point
        QVERIFY(near((*t.quad)[2], {220, 180}) && near((*t.quad)[0], {380, 260}, 2));
        QTest::keyClick(canvas, Qt::Key_Escape);

        // En coins libres, L, H et l'angle disent la boîte, et la changent (PhotoCraft #28334)
        begin();
        t.link = false;
        t.quad = {{QPointF(100, 100), QPointF(100, 180), QPointF(20, 180), QPointF(20, 100)}}; // 80 × 40 tourné de 90°, deux fois plus haut
        emit canvas->transformChanged();
        QVERIFY(std::abs(fields()[2]->value() - 100) < 1e-6 && std::abs(fields()[3]->value() - 200) < 1e-6 && std::abs(fields()[4]->value() - 90) < 1e-6);
        const QPointF centre = t.pivot();
        fields()[2]->setValue(50);
        QVERIFY(near((*t.quad)[0], {100, 120}, 1e-6) && near((*t.quad)[2], {20, 160}, 1e-6) && near(t.pivot(), centre, 1e-6));
        fields()[4]->setValue(0);
        QVERIFY(near((*t.quad)[0], {40, 100}, 1e-6) && near((*t.quad)[1], {80, 100}, 1e-6) && near((*t.quad)[2], {80, 180}, 1e-6));
        QTest::keyClick(canvas, Qt::Key_Escape);

        // Répéter une rotation autour d'un point posé hors de la boîte : le même point de l'image
        begin();
        t.setPivot({200, 200});
        t.angle = 90;
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(img::contentBounds(s->doc().layer(1)), (img::Rect{260, 100, 40, 80}));
        QVERIFY(canvas->repeatTransform(*w.tools().lastTransform));
        QCOMPARE(img::contentBounds(s->doc().layer(1)), (img::Rect{220, 260, 80, 40}));
        s->undo();
        s->undo();

        // Options de transf. : tirer le centre du cadre ouvre la boîte et déplace le point, pas le calque
        w.setTool(Tool::Move);
        w.tools().move.transformControls = true;
        drag(at(140, 120), at(120, 110));
        QVERIFY(canvas->isTransforming() && t.isIdentity() && near(t.pivot(), {120, 110}));
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) w.grab().save(shots + QStringLiteral("/point-reference.png"));
        QTest::keyClick(canvas, Qt::Key_Escape);
        w.tools().move.transformControls = false;
        shown->click();
        s->setUnsaved(false);
    }

    void freeTransform()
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
        const auto drag = [&](QPoint from, QPoint to, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, to);
        };
        const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const auto pixel = [&](int x, int y) { return s->render().pixelColor(x, y); };
        const QColor white(255, 255, 255), red(255, 0, 0);
        TransformState& t = w.tools().transform;
        QVERIFY(w.command(QStringLiteral("edit.freeTransform"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("edit.transform.warp"))->isEnabled());

        // Bande rouge de 60 × 20 en (100, 100) sur le calque 1, centre (130, 110)
        w.tools().foreground = red;
        w.setTool(Tool::RectMarquee);
        drag(at(100, 100), at(160, 120));
        QTest::keyClick(&w, Qt::Key_Backspace, Qt::AltModifier);
        s->deselect();
        const int base = s->history().index();
        QCOMPARE(pixel(130, 110), red);

        // Ctrl+T : la boîte entoure le contenu du calque ; le panneau Calques reste clair : un appui sur le pied ou sur
        // une autre ligne l'applique (PhotoCraft #17889, #20038, #1400, #5667)
        QTest::keyClick(&w, Qt::Key_T, Qt::ControlModifier);
        QVERIFY(canvas->isTransforming() && t.active);
        QCOMPARE(t.box, QRectF(100, 100, 60, 20));
        QCOMPARE(QPointF(t.x, t.y), QPointF(130, 110));
        QVERIFY(w.findChild<LayersPanel*>()->isEnabled());
        QVERIFY(w.findChild<LayersPanel*>()->findChild<QToolButton*>(QStringLiteral("newLayerButton"))->isEnabled());

        // Un clic loin de la boîte (plus de 200 pixels d'écran) valide ; plus près, il tourne (PhotoCraft abea9f6488)
        canvas->zoomTo(1.0, QPointF(canvas->rect().center()));
        canvas->zoomTo(4.0, QPointF(at(130, 110)));
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(170, 110));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(170, 110));
        QVERIFY(canvas->isTransforming());
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(130, 110 + 10 + 60));
        QVERIFY(!canvas->isTransforming());
        canvas->fitToWindow();
        QTest::keyClick(&w, Qt::Key_T, Qt::ControlModifier);
        QVERIFY(canvas->isTransforming());
        {
            // Dans la boîte, au repos et sans touche : la flèche noire (PhotoCraft #28312)
            QTest::keyRelease(w.windowHandle(), Qt::Key_Control, Qt::NoModifier); // le Ctrl de Ctrl+T est lâché
            QCOMPARE(QGuiApplication::keyboardModifiers(), Qt::NoModifier);
            const auto over = [&](QPointF p) {
                const QPointF pos = at(p.x(), p.y());
                QEnterEvent enter(pos, pos, canvas->mapToGlobal(pos));
                QApplication::sendEvent(canvas, &enter);
                QMouseEvent move(QEvent::MouseMove, pos, canvas->mapToGlobal(pos), Qt::NoButton, Qt::NoButton, {});
                QApplication::sendEvent(canvas, &move);
                return canvas->cursor();
            };
            QCOMPARE(over({145, 110}).pixmap().toImage(), paintcursors::arrow(false, canvas->devicePixelRatioF()).pixmap().toImage());
            QTest::keyPress(w.windowHandle(), Qt::Key_Shift, Qt::ShiftModifier);
            const auto held = over({145, 110}).shape();
            QTest::keyRelease(w.windowHandle(), Qt::Key_Shift, Qt::NoModifier);
            QCOMPARE(held, Qt::SizeAllCursor);
            QVERIFY(over({160, 120}).shape() != Qt::BitmapCursor); // une poignée garde sa double flèche
        }

        // Poignée du coin bas droit tirée de (160, 120) à (220, 140) : proportions conservées (bouton lien)
        drag(at(160, 120), at(220, 140));
        QVERIFY(std::abs(t.scaleX - 2) < 0.05 && std::abs(t.scaleY - 2) < 0.05);
        QVERIFY(std::abs(t.map({100, 100}).x() - 100) < 0.5); // le coin opposé ne bouge pas
        // Les champs de la barre d'options suivent
        auto* width = w.findChild<QDoubleSpinBox*>(QStringLiteral("transformWidth"));
        QVERIFY(width);
        QTRY_VERIFY(width->isVisible()); // la barre se réorganise après le changement d'outil
        QCOMPARE(width->suffix(), QStringLiteral(" %"));
        QVERIFY(std::abs(width->value() - t.scaleX * 100) < 0.01);
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            t.angle = 20;
            canvas->update();
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/transformation.png"));
            t.angle = 0;
        }
        // Valeur tapée dans la barre : largeur à 50 %, la hauteur suit
        width->setValue(50);
        QVERIFY(std::abs(t.scaleX - 0.5) < 1e-9 && std::abs(t.scaleY - 0.5) < 1e-9);
        // Échap : rien n'a changé
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isTransforming() && !t.active);
        QVERIFY(w.findChild<LayersPanel*>()->isEnabled());
        QCOMPARE(s->history().index(), base);
        QCOMPARE(pixel(130, 110), red);

        // Agrandissement ×2 validé par Entrée : le coin haut gauche reste en (100, 100)
        run("edit.freeTransform");
        drag(at(160, 120), at(220, 140));
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(label(), QStringLiteral("Transformation manuelle"));
        QCOMPARE(pixel(101, 101), red);
        QCOMPARE(pixel(215, 135), red);
        QCOMPARE(pixel(225, 110), white);
        s->undo();
        QCOMPARE(pixel(215, 135), white);

        // Rotation : glisser hors de la boîte tourne autour du point de référence (Maj : pas de 15°)
        run("edit.freeTransform");
        drag(at(200, 110), at(130, 190), Qt::ShiftModifier); // un quart de tour dans le sens horaire
        QCOMPARE(t.angle, 90.0);
        QCOMPARE(QPointF(t.x, t.y), QPointF(130, 110));
        // Glisser dans la boîte la déplace ; double-clic dedans valide
        drag(at(130, 110), at(150, 110));
        QCOMPARE(QPointF(t.x, t.y), QPointF(150, 110));
        QTest::mouseDClick(canvas, Qt::LeftButton, {}, at(150, 110));
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(pixel(150, 85), red);  // la bande est verticale : x de 140 à 160, y de 80 à 140
        QCOMPARE(pixel(150, 135), red);
        QCOMPARE(pixel(115, 110), white);
        s->undo();

        // Avec une sélection : seuls les pixels sélectionnés bougent, la sélection les suit
        w.setTool(Tool::RectMarquee);
        drag(at(100, 100), at(130, 120));
        run("edit.freeTransform");
        QCOMPARE(t.box, QRectF(100, 100, 30, 20));
        for (int i = 0; i < 10; ++i) QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier); // 100 px
        QTest::keyClick(canvas, Qt::Key_Enter);
        QCOMPARE(pixel(110, 110), white);
        QCOMPARE(pixel(140, 110), red); // la partie non sélectionnée est restée
        QCOMPARE(pixel(210, 110), red);
        QCOMPARE(toQRect(s->doc().selection().bounds()), QRect(200, 100, 30, 20));
        // Edition › Transformation › Répéter : encore 100 px
        run("edit.transform.again");
        QCOMPARE(pixel(310, 110), red);
        QCOMPARE(pixel(210, 110), white);
        s->undo();
        s->undo();
        s->undo(); // la sélection
        QCOMPARE(pixel(110, 110), red);

        // Annuler pendant la transformation ne reprend que ses pas, et la laisse ouverte (PhotoCraft) ; une autre commande la valide d'abord
        run("edit.freeTransform");
        const QPointF opened(t.x, t.y);
        QTest::keyClick(canvas, Qt::Key_Down);
        QCOMPARE(QPointF(t.x, t.y), opened + QPointF(0, 1));
        run("edit.undo");
        QVERIFY(canvas->isTransforming());
        QCOMPARE(QPointF(t.x, t.y), opened);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(s->history().index(), base);
        run("edit.freeTransform");
        QTest::keyClick(canvas, Qt::Key_Down);
        run("select.all");
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index() - 1)), QStringLiteral("Transformation manuelle"));
        QCOMPARE(pixel(130, 120), red); // descendue d'un pixel
        QCOMPARE(pixel(130, 100), white);
        s->undo();
        s->undo();
        // Changer d'outil valide aussi
        run("edit.freeTransform");
        QTest::keyClick(canvas, Qt::Key_Down);
        w.setTool(Tool::Brush);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(label(), QStringLiteral("Transformation manuelle"));
        s->undo();

        // Homothétie : glisser hors de la boîte ne tourne pas ; Rotation : les poignées tournent
        run("edit.transform.scale");
        drag(at(200, 110), at(130, 190));
        QCOMPARE(t.angle, 0.0);
        canvas->cancelTransform();
        run("edit.transform.rotate");
        drag(at(160, 110), at(130, 140), Qt::ShiftModifier); // poignée du milieu à droite
        QCOMPARE(t.angle, 90.0);
        canvas->cancelTransform();
        // Inclinaison : le milieu du haut glisse vers la droite, le bas reste en place
        run("edit.transform.skew");
        drag(at(130, 100), at(150, 100));
        QVERIFY(std::abs(std::abs(t.skewX) - 45) < 0.5 && std::abs(t.scaleY - 1) < 1e-6);
        QVERIFY(std::abs(t.map({130, 100}).x() - 150) < 0.5);
        QVERIFY(std::abs(t.map({100, 120}).x() - 100) < 0.01);
        canvas->cancelTransform();
        QCOMPARE(s->history().index(), base);

        // Calque vide : Photoshop refuse, avec un message
        s->addLayer();
        QTimer::singleShot(0, &w, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        run("edit.freeTransform");
        QVERIFY(!canvas->isTransforming());
        s->undo();

        // Image › Rotation de l'image › Paramétrée : 90° horaire, la zone de travail s'adapte
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            dlg->findChild<QDoubleSpinBox*>()->setValue(90);
            dlg->accept();
        });
        run("image.rotation.arbitrary");
        QCOMPARE(s->docRect().size(), QSize(300, 400));
        QCOMPARE(pixel(299 - 110, 130), red);
        s->undo();
        // 30° : l'image entière tient dans la nouvelle zone de travail
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            dlg->findChild<QDoubleSpinBox*>()->setValue(30);
            dlg->accept();
        });
        run("image.rotation.arbitrary");
        QVERIFY(s->docRect().width() >= 496 && s->docRect().width() <= 498); // 400 cos 30° + 300 sin 30°
        QCOMPARE(pixel(0, 0), QColor(Qt::white)); // les coins de l'arrière-plan prennent la couleur d'arrière-plan
        QCOMPARE(s->doc().layers()[1].pixelAt(0, 0).a, uint8_t(0)); // ceux des autres calques restent transparents

        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }


    // Masque de fusion à l'affichage : seul en gris, en surimpression (touche « \\ »), Options d'affichage
    void maskView()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        Session* s = canvas->session();
        s->addLayer();
        QVERIFY(s->addMask(Session::MaskKind::HideAll));
        s->setEditingMask(false);
        // « \\ » : la surimpression, puis l'image
        QTest::keyClick(&w, Qt::Key_Backslash);
        QCOMPARE(s->maskView(), 2);
        QVERIFY(!img::viewIsPlain(s->doc()));
        QTest::keyClick(&w, Qt::Key_Backslash);
        QCOMPARE(s->maskView(), 0);
        // Masque seul : il devient la cible ; un clic sur la vignette du calque rend l'image
        s->setMaskView(1);
        QVERIFY(s->editingMask());
        uint8_t px[4];
        img::compositeView(s->doc(), {10, 10, 1, 1}, px, 4);
        QCOMPARE(int(px[0]), 0); // tout masqué : noir
        s->setEditingMask(false);
        QCOMPARE(s->maskView(), 0);
        // Changer de calque rend l'image
        s->setMaskView(2);
        s->setActiveLayer(0);
        QCOMPARE(s->doc().maskView, 0);
        s->setActiveLayer(1);
        // Options d'affichage : couleur et opacité, gardées pour les documents suivants, pas dans l'historique
        const int states = s->history().count();
        QTimer::singleShot(0, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("maskDisplayOptions"));
            dlg->findChild<QSpinBox*>(QStringLiteral("maskOverlayOpacity"))->setValue(70);
            dlg->accept();
        });
        w.maskDisplayOptions();
        QCOMPARE(int(s->doc().maskOverlayOpacity), 70);
        QCOMPARE(s->history().count(), states);
        // Panneau Couches : la couche provisoire « Calque 1 Masque » après les couleurs (PhotoCraft)
        ChannelsPanel* panel = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (x->objectName() == QStringLiteral("channelsPanel")) panel = qobject_cast<ChannelsPanel*>(x);
        QVERIFY(panel);
        auto* list = panel->findChild<QListWidget*>(QStringLiteral("channelList"));
        QTRY_COMPARE(list->count(), 5);
        QCOMPARE(list->item(4)->text(), QStringLiteral("Calque 1 Masque"));
        // Un clic la cible ; Ctrl + clic en fait la sélection (tout masqué : rien)
        panel->click(4, {});
        QVERIFY(s->editingMask());
        panel->click(0, {});
        QVERIFY(!s->editingMask());
        // Son œil : la surimpression
        const auto clickEye = [&](int row) {
            const QRect r = list->visualItemRect(list->item(row));
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(r.left() + 8, r.center().y()));
            QApplication::processEvents();
        };
        clickEye(4);
        QTRY_COMPARE(s->maskView(), 2);
        QTRY_COMPARE(list->count(), 5);
        clickEye(4);
        QTRY_COMPARE(s->maskView(), 0);
        // Masque seul en gris : l'œil du composite rend la surimpression
        s->setMaskView(1);
        QTRY_VERIFY(!list->item(0)->data(Qt::UserRole + 1).toBool());
        clickEye(0);
        QTRY_COMPARE(s->maskView(), 2);
        // Dupliquer la couche : le masque devient une couche alpha
        QTimer::singleShot(0, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("duplicateChannelDialog"));
            QCOMPARE(dlg->findChild<QLineEdit*>(QStringLiteral("duplicateChannelName"))->text(), QStringLiteral("Calque 1 Masque copie"));
            dlg->accept();
        });
        panel->contextChoice_ = 0;
        const QPoint at = list->visualItemRect(list->item(4)).center();
        QContextMenuEvent ev(QContextMenuEvent::Mouse, at, list->viewport()->mapToGlobal(at));
        QApplication::sendEvent(list->viewport(), &ev);
        QCOMPARE(s->doc().channels.size(), size_t(1));
        QCOMPARE(s->doc().channels[0].name, std::string("Calque 1 Masque copie"));
        QTRY_COMPARE(list->count(), 6);
        // Un calque sans masque : pas de ligne de masque
        s->setActiveLayer(0);
        QTRY_COMPARE(list->count(), 5);
        CanvasWidget* other = w.newDocument(50, 50, true);
        QCOMPARE(int(other->session()->doc().maskOverlayOpacity), 70);
        QSettings().remove(QStringLiteral("masks"));
    }

    // Dupliquer la couche… : dans ce document, un document ouvert de même taille ou un nouveau, inversée ou non
    void duplicateChannelTo()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* small = w.newDocument(60, 40, true)->session();
        Session* same = w.newDocument(100, 80, true)->session();
        QVERIFY(img::convertDepth(same->doc(), img::SampleType::U16, false, "Fond", "Fusion"));
        Session* s = w.newDocument(100, 80, true)->session();
        s->selectMask(img::Mask::rect(100, 80, {10, 10, 30, 20}), QStringLiteral("Sélection"));
        QVERIFY(s->saveSelection(-1, QStringLiteral("Forme"), img::Mask::Op::Replace));
        QCOMPARE(s->doc().channels.size(), size_t(1));
        const auto value = [](const img::Plane& p, int x, int y) { return int(p.pixels.pixel(x - p.x, y - p.y).r); };
        QCOMPARE(value(s->doc().channels[0].plane, 20, 20), 255);
        QCOMPARE(value(s->doc().channels[0].plane, 60, 60), 0);
        ChannelsPanel* panel = nullptr;
        for (QWidget* x : QApplication::allWidgets()) // le panneau peut flotter hors de la fenêtre
            if (x->objectName() == QStringLiteral("channelsPanel")) panel = qobject_cast<ChannelsPanel*>(x);
        QVERIFY(panel);
        auto* list = panel->findChild<QListWidget*>(QStringLiteral("channelList"));
        QTRY_COMPARE(list->count(), 5);
        QStringList targets;
        // Le menu de la ligne row, le choix puis OK ; document : le rang parmi les destinations
        const auto duplicate = [&](int row, int document, bool invert, const QString& name = {}) {
            bool shown = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg && dlg->objectName() == QStringLiteral("duplicateChannelDialog"));
                shown = true;
                auto* to = dlg->findChild<QComboBox*>(QStringLiteral("duplicateChannelDocument"));
                targets.clear();
                for (int i = 0; i < to->count(); ++i) targets << to->itemText(i);
                QCOMPARE(to->currentText(), s->title());
                if (document >= 0) to->setCurrentIndex(document);
                dlg->findChild<QCheckBox*>(QStringLiteral("duplicateChannelInvert"))->setChecked(invert);
                if (!name.isEmpty()) dlg->findChild<QLineEdit*>(QStringLiteral("duplicateChannelName"))->setText(name);
                dlg->accept();
            });
            panel->contextChoice_ = 0;
            const QPoint at = list->visualItemRect(list->item(row)).center();
            QContextMenuEvent ev(QContextMenuEvent::Mouse, at, list->viewport()->mapToGlobal(at));
            QApplication::sendEvent(list->viewport(), &ev);
            QVERIFY(shown);
        };
        // Ici, inversée ; le document d'une autre taille n'est pas proposé
        duplicate(4, -1, true);
        QCOMPARE(targets, (QStringList{same->title(), s->title(), QStringLiteral("Nouveau")}));
        QCOMPARE(s->doc().channels.size(), size_t(2));
        QCOMPARE(s->doc().channels[1].name, std::string("Forme copie"));
        QCOMPARE(value(s->doc().channels[1].plane, 20, 20), 0);
        QCOMPARE(value(s->doc().channels[1].plane, 60, 60), 255);
        QCOMPARE(value(s->doc().channels[0].plane, 20, 20), 255);
        // Un autre document, à sa profondeur : celui-ci reste actif et son historique ne bouge pas
        const int here = s->history().count(), there = same->history().count();
        QTRY_COMPARE(list->count(), 6);
        duplicate(4, 0, false, QStringLiteral("Ailleurs"));
        QCOMPARE(w.currentSession(), s);
        QCOMPARE(s->history().count(), here);
        QCOMPARE(s->doc().channels.size(), size_t(2));
        QCOMPARE(same->history().count(), there + 1);
        QCOMPARE(same->history().label(same->history().index()), QStringLiteral("Dupliquer la couche"));
        QCOMPARE(same->doc().channels.size(), size_t(1));
        QCOMPARE(same->doc().channels[0].name, std::string("Ailleurs"));
        QCOMPARE(same->doc().channels[0].plane.pixels.color(), img::coverageColor(img::SampleType::U16));
        QCOMPARE(value(same->doc().channels[0].plane, 20, 20), 255);
        QCOMPARE(value(same->doc().channels[0].plane, 60, 60), 0);
        QVERIFY(small->doc().channels.empty());
        same->undo();
        QVERIFY(same->doc().channels.empty());
        // Un nouveau : niveaux de gris, un seul calque, au nom de la copie, à enregistrer (PhotoCraft #29523)
        duplicate(4, 2, true, QStringLiteral("Négatif"));
        Session* fresh = w.currentSession();
        QVERIFY(fresh != s && fresh != same && fresh != small);
        const img::Document& d = fresh->doc();
        QVERIFY(d.color.format.mode == img::ColorMode::Grayscale && d.color.format.sample == s->doc().color.format.sample);
        QVERIFY(d.width() == 100 && d.height() == 80 && d.layerCount() == 1 && d.channels.empty());
        QVERIFY(fresh->title().contains(QStringLiteral("Négatif")));
        QVERIFY(fresh->isModified());
        const QImage shown = fresh->render();
        QCOMPARE(shown.pixelColor(20, 20), QColor(Qt::black));
        QCOMPARE(shown.pixelColor(60, 60), QColor(Qt::white));
        QCOMPARE(s->history().count(), here);
        QCOMPARE(s->doc().channels.size(), size_t(2));
    }

    // Toutes les couches du panneau se dupliquent, et l'étape enregistrée refait la même copie ailleurs
    void duplicateChannelSteps()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* steps = w.findChild<ActionsPanel*>();
        ChannelsPanel* panel = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (x->objectName() == QStringLiteral("channelsPanel")) panel = qobject_cast<ChannelsPanel*>(x);
        QVERIFY(steps && panel);
        auto* list = panel->findChild<QListWidget*>(QStringLiteral("channelList"));
        const auto fresh = [&] {
            Session* s = w.newDocument(100, 80, true)->session();
            s->addLayer();
            s->doc().layer(1).pixels.fillRect({20, 10, 40, 30}, {200, 90, 30, 255});
            s->notifyPixels(QRect(0, 0, 100, 80));
            s->commit(QStringLiteral("Départ"));
            s->selectMask(img::Mask::rect(100, 80, {10, 10, 30, 20}), QStringLiteral("Sélection"));
            for (const char* name : {"Forme", "Forme", "Autre"}) {
                s->saveSelection(-1, QString::fromLatin1(name), img::Mask::Op::Replace);
                s->selectMask(img::Mask::rect(100, 80, {30, 20, 40, 40}), QStringLiteral("Sélection"));
            }
            s->doc().layer(1).mask = img::LayerMask(255);
            s->doc().layer(1).mask->pixels.fillRect({25, 15, 10, 10}, {60, 60, 60, 255});
            s->commit(QStringLiteral("Masque"));
            s->setEditingMask(false);
            return s;
        };
        const auto channels = [](Session* s) {
            std::vector<std::pair<std::string, std::vector<uint8_t>>> out;
            for (const img::AlphaChannel& c : s->doc().channels) {
                std::vector<uint8_t> v(100 * 80);
                for (int y = 0; y < 80; ++y) img::readMaskRow(c.plane, 0, y, 100, v.data() + y * 100);
                out.emplace_back(c.name, std::move(v));
            }
            return out;
        };
        const auto rowOf = [&](const QString& name, int rank = 0) {
            for (int i = 0; i < list->count(); ++i)
                if (list->item(i)->text() == name && --rank < 0) return i;
            return -1;
        };
        // Par la boîte du menu de la ligne ; document : son rang parmi les destinations, −1 celui-ci
        const auto duplicate = [&](int row, const QString& document, bool invert, const QString& name) {
            bool shown = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg && dlg->objectName() == QStringLiteral("duplicateChannelDialog"));
                shown = true;
                if (auto* to = dlg->findChild<QComboBox*>(QStringLiteral("duplicateChannelDocument")); !document.isEmpty()) to->setCurrentIndex(to->findText(document));
                dlg->findChild<QCheckBox*>(QStringLiteral("duplicateChannelInvert"))->setChecked(invert);
                dlg->findChild<QLineEdit*>(QStringLiteral("duplicateChannelName"))->setText(name);
                dlg->accept();
            });
            panel->contextChoice_ = 0;
            const QPoint at = list->visualItemRect(list->item(row)).center();
            QContextMenuEvent ev(QContextMenuEvent::Mouse, at, list->viewport()->mapToGlobal(at));
            QApplication::sendEvent(list->viewport(), &ev);
            QVERIFY(shown);
        };
        // Celui qui reçoit des copies, puis celui où l'on enregistre
        Session* other = w.newDocument(100, 80, true)->session();
        other->setUntitledName(QStringLiteral("Réserve"));
        Session* s = fresh();
        QTRY_COMPARE(list->count(), 8);
        // La composite de trois couleurs n'a rien à dupliquer
        panel->contextChoice_ = 0;
        bool asked = false;
        connect(panel, &ChannelsPanel::duplicateRequested, &w, [&] { asked = true; });
        {
            const QPoint at = list->visualItemRect(list->item(0)).center();
            QContextMenuEvent ev(QContextMenuEvent::Mouse, at, list->viewport()->mapToGlobal(at));
            QApplication::sendEvent(list->viewport(), &ev);
        }
        QVERIFY(!asked);
        steps->setSets({img::ActionSet{"Essai", {img::Action{.name = "Couches"}}}});
        steps->select({0, 0, -1});
        steps->startRecording();
        const auto count = [&] { return s->doc().channels.size(); };
        const auto value = [](const img::AlphaChannel& c, int x, int y) {
            uint8_t v = 0;
            img::readMaskRow(c.plane, x, y, 1, &v);
            return int(v);
        };
        duplicate(1, {}, false, QStringLiteral("Rouge copie")); // une couleur
        QCOMPARE(count(), size_t(4));
        QCOMPARE(value(s->doc().channels.back(), 50, 30), 200);
        QCOMPARE(value(s->doc().channels.back(), 90, 70), 255);
        QCOMPARE(s->alphaTarget(), 3); // la copie devient la cible (PhotoCraft #27478)
        QTRY_COMPARE(list->count(), 9);
        duplicate(3, {}, true, QStringLiteral("Bleu négatif"));
        QCOMPARE(value(s->doc().channels.back(), 50, 30), 225);
        QCOMPARE(value(s->doc().channels.back(), 90, 70), 0); // hors de la sélection aussi
        QTRY_COMPARE(list->count(), 10);
        duplicate(rowOf(QStringLiteral("Forme"), 1), {}, false, QStringLiteral("Deuxième")); // la deuxième de ce nom
        QTRY_COMPARE(list->count(), 11);
        duplicate(rowOf(QStringLiteral("Autre")), {}, false, QStringLiteral("Troisième"));
        QTRY_COMPARE(list->count(), 12);
        duplicate(4, {}, false, QStringLiteral("Masque du calque"));
        QCOMPARE(value(s->doc().channels.back(), 30, 20), 60);
        QCOMPARE(s->alphaTarget(), 7);
        QVERIFY(!s->editingMask());
        duplicate(2, QStringLiteral("Réserve"), false, QStringLiteral("Vert ailleurs"));
        QCOMPARE(other->doc().channels.size(), size_t(1));
        QCOMPARE(value(other->doc().channels[0], 50, 30), 90);
        // Le mode Masque : sa copie reste une couche ordinaire quand il se ferme
        s->toggleQuickMask();
        QTRY_VERIFY(rowOf(QStringLiteral("Masque")) > 0);
        duplicate(rowOf(QStringLiteral("Masque")), {}, false, QStringLiteral("Temporaire"));
        QVERIFY(s->inQuickMask());
        QCOMPARE(s->doc().channels[count() - 2].name, std::string("Temporaire"));
        QVERIFY(!s->doc().channels[count() - 2].quickMask);
        s->toggleQuickMask();
        const auto want = channels(s);
        QTRY_VERIFY(rowOf(QStringLiteral("Masque")) < 0);
        duplicate(rowOf(QStringLiteral("Temporaire")), QStringLiteral("Nouveau"), true, QStringLiteral("Seule"));
        Session* alone = w.currentSession();
        QVERIFY(alone != s);
        const QImage picture = alone->render();
        steps->stop();
        // Une étape de Photoshop quand elle dit tout ; sinon celle d'Imagine
        const std::vector<img::ActionStep> recorded = steps->sets()[0].actions[0].steps;
        std::vector<int> kinds;
        using Kind = img::atn::Op::Kind;
        for (const img::ActionStep& step : recorded) kinds.push_back(int(img::atn::op(step.values)->kind));
        const int select = int(Kind::SelectChannel), copy = int(Kind::DuplicateChannel), own = int(Kind::CopyChannel);
        QCOMPARE(kinds, (std::vector<int>{select, copy, own, own, select, copy, int(Kind::TargetMask), copy, own, own, own}));
        // Rejouées sur un document semblable : les mêmes couches, la même cible ; le mode Masque se rouvre avant sa copie
        Session* again = fresh();
        const std::vector<img::ActionStep> first(recorded.begin(), recorded.end() - 2);
        QVERIFY(steps->playSteps(first));
        QVERIFY(again->alphaTarget() == 7 && !again->editingMask());
        again->toggleQuickMask();
        QVERIFY(steps->playSteps({recorded[recorded.size() - 2]}));
        again->toggleQuickMask();
        QCOMPARE(channels(again), want);
        QCOMPARE(other->doc().channels.size(), size_t(2));
        QCOMPARE(channels(other)[0], channels(other)[1]);
        QVERIFY(steps->playSteps({recorded.back()}));
        QVERIFY(w.currentSession() != again && w.currentSession() != alone);
        QCOMPARE(w.currentSession()->render(), picture);
        QVERIFY(w.currentSession()->title().contains(QStringLiteral("Seule")));
        // Le document nommé n'est plus là : l'étape le dit, sans rien changer
        other->setUntitledName(QStringLiteral("Autre nom"));
        Session* last = fresh();
        const int history = last->history().index();
        QString why;
        steps->askContinue = [&](const QString& message) {
            why = message;
            return false;
        };
        QVERIFY(!steps->playSteps({recorded[recorded.size() - 3]}));
        QVERIFY(!why.isEmpty());
        QCOMPARE(last->history().index(), history);
    }

    // Image au profil d'un autre espace : la question de Couleurs… ; convertie, ou gardée avec son profil
    void imageProfileQuestion()
    {
        img::FlatImage f;
        f.allocate(8, 8, {img::ColorMode::Rgb, img::SampleType::U16});
        for (size_t i = 0; i < f.pixels(); ++i)
            for (int c = 0; c < 4; ++c) img::writeSample(f.at(i), f.format.sample, c, c == 3 ? 1.f : c == 1 ? 0.8f : 0.2f);
        const img::IccProfilePtr wide = img::IccProfile::builtin("adobe-rgb-compat");
        QVERIFY(wide);
        f.icc = wide->bytes();
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("large.tif"));
        {
            QFile file(path);
            const std::vector<uint8_t> tiff = img::encodeTiff(f);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(reinterpret_cast<const char*>(tiff.data()), qint64(tiff.size())) == qint64(tiff.size()));
        }
        MainWindow w;
        for (const bool convert : {true, false}) {
            QTimer::singleShot(0, [convert] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg && dlg->windowTitle() == QStringLiteral("Non-concordance du profil incorporé"));
                dlg->findChild<QRadioButton*>(QStringLiteral("open%1").arg(int(convert ? img::OpenAction::Convert : img::OpenAction::Preserve)))->setChecked(true);
                dlg->accept();
            });
            QVERIFY(w.openFile(path));
            const img::Document& d = w.currentSession()->doc();
            QCOMPARE(d.color.format.sample, img::SampleType::U16);
            QVERIFY(d.color.profile);
            QCOMPARE(d.color.profile->hash() == wide->hash(), !convert);
            float px[4];
            img::readNative(d.layer(0).pixels, d.color, {2, 2, 1, 1}, px);
            QCOMPARE(std::abs(px[0] - 0.2f) < 1e-4f, !convert); // convertie : d'autres nombres, la même couleur
            w.currentSession()->markSaved(QString()); // le même fichier est relu au tour suivant
        }
    }

    // Listes de couches des réglages et des options de fusion : celles du mode et de la cible
    void channelLists()
    {
        MainWindow w;
        Session* s = w.newDocument(30, 20, true)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 30, 20}, {100, 100, 100, 255});
        s->commit(QStringLiteral("Remplir"));
        const auto list = [&](const char* id, const QString& name, bool accept = false) {
            QStringList out;
            QTimer::singleShot(0, [&, accept] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                auto* box = dlg->findChild<QComboBox*>(name);
                QVERIFY(box);
                for (int i = 0; i < box->count(); ++i) out << box->itemText(i);
                if (accept) {
                    const QList<QSpinBox*> fields = dlg->findChildren<QSpinBox*>();
                    for (QSpinBox* f : fields)
                        if (f->maximum() == 253) f->setValue(50); // noir d'entrée
                }
                accept ? dlg->accept() : dlg->reject();
            });
            w.command(QLatin1String(id))->trigger();
            return out;
        };
        const QString channel = QStringLiteral("channel");
        const QStringList rgb{QStringLiteral("RVB"), QStringLiteral("Rouge"), QStringLiteral("Vert"), QStringLiteral("Bleu")};
        QCOMPARE(list("image.adjustments.levels", channel), rgb);
        s->selectChannel(1, false); // Vert seul : sa couche, et lui seul change
        QCOMPARE(list("image.adjustments.curves", channel), QStringList{QStringLiteral("Vert")});
        QCOMPARE(list("image.adjustments.levels", channel, true), QStringList{QStringLiteral("Vert")});
        const img::Rgba8 p = s->doc().layer(0).pixels.pixel(5, 5);
        QVERIFY(p.r == 100 && p.b == 100 && p.g < 70);
        s->selectChannel(2, true); // Vert et Bleu
        QCOMPARE(list("image.adjustments.levels", channel), (QStringList{QStringLiteral("VB"), QStringLiteral("Vert"), QStringLiteral("Bleu")}));
        s->doc().channels.push_back({});
        s->doc().channels.back().name = "Ciel";
        s->selectChannel(3, false);
        QCOMPARE(list("image.adjustments.levels", channel), QStringList{QStringLiteral("Ciel")});
        s->selectChannel(-1, false);
        s->addLayer();
        const QString blendIf = QStringLiteral("styleBlendIfChannel");
        QCOMPARE(list("layer.layerStyle.blendingOptions", blendIf), (QStringList{QStringLiteral("Gris"), QStringLiteral("Rouge"), QStringLiteral("Vert"), QStringLiteral("Bleu")}));
        QVERIFY(w.command(QStringLiteral("image.adjustments.channelMixer"))->isEnabled());
        for (const auto& [mode, names] : {std::pair{img::ColorMode::Cmyk, QStringList{QStringLiteral("C"), QStringLiteral("M"), QStringLiteral("J"), QStringLiteral("N")}},
                                          std::pair{img::ColorMode::Lab, QStringList{QStringLiteral("L"), QStringLiteral("a"), QStringLiteral("b")}},
                                          std::pair{img::ColorMode::Grayscale, QStringList{QStringLiteral("Gris")}}}) {
            LayerStyleDialog::State state;
            state.mode = mode;
            LayerStyleDialog dlg(nullptr, state, std::nullopt, [](const LayerStyleDialog::State&) {});
            QStringList shown;
            for (int k = 0; auto* b = dlg.findChild<QCheckBox*>(QStringLiteral("styleChannel%1").arg(k)); ++k) {
                shown << b->text();
                QVERIFY(b->isEnabled());
            }
            QCOMPARE(shown, names);
            // Fusion si : une image Lab n'a pas de Gris ; la dernière couche règle la dernière plage
            auto* box = dlg.findChild<QComboBox*>(blendIf);
            QCOMPARE(box->count(), mode == img::ColorMode::Grayscale ? 1 : mode == img::ColorMode::Lab ? 3 : 5);
            QCOMPARE(box->itemText(0), mode == img::ColorMode::Lab ? QStringLiteral("Clarté") : QStringLiteral("Gris"));
            box->setCurrentIndex(box->count() - 1);
            QCOMPARE(box->currentData().toInt(), int(names.size()));
            dlg.findChild<BlendIfSlider*>(QStringLiteral("styleBlendIfThis"))->dragHalf(0, 40, false);
            dlg.findChild<QCheckBox*>(QStringLiteral("styleChannel%1").arg(names.size() - 1))->setChecked(false);
            QCOMPARE(dlg.state().advanced.blendIf[size_t(names.size())][0].black[0], uint8_t(40));
            QCOMPARE(int(dlg.state().advanced.excluded), 1 << (names.size() - 1));
        }
        while (s->doc().layerCount() > 1) s->undo();
        QTimer::singleShot(0, [] { // « Supprimer les informations de couleur ? »
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            for (QAbstractButton* b : box->buttons())
                if (b->text().remove(QLatin1Char('&')) == QStringLiteral("Supprimer")) return b->click();
            box->reject();
        });
        w.command(QStringLiteral("image.mode.grayscale"))->trigger();
        QTRY_COMPARE(s->doc().color.format.mode, img::ColorMode::Grayscale);
        QCOMPARE(list("image.adjustments.curves", channel), QStringList{QStringLiteral("Gris")});
        QVERIFY(!w.command(QStringLiteral("image.adjustments.channelMixer"))->isEnabled());
    }

    // Image › Réglages dans un document CMJN ou Lab : Niveaux, Courbes et Mélangeur règlent ses encres ou ses composantes
    void toneCommandsByInk()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(40, 30, false)->session();
        const auto fresh = [&](img::ColorMode mode) {
            img::Document doc(40, 30);
            doc.color.format = {mode, img::SampleType::U16};
            doc.addLayer("Fond");
            std::vector<float> px;
            for (int i = 0; i < 40 * 30; ++i) {
                if (mode == img::ColorMode::Cmyk) px.insert(px.end(), {.2f, .4f, .6f, .5f, 1});
                else px.insert(px.end(), {.6f, .4f, .7f, 1});
            }
            img::writeNative(doc.layer(0).pixels, doc.color, doc.bounds(), px.data());
            s->replaceColors(std::move(doc), QStringLiteral("Mode"));
        };
        const auto pixel = [&] {
            std::vector<float> px(size_t(s->doc().color.format.channels()));
            img::readNative(s->doc().layer(0).pixels, s->doc().color, {5, 5, 1, 1}, px.data());
            return px;
        };
        const auto run = [&](const char* id, const std::function<void(QDialog*)>& fill) {
            bool open = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                open = true;
                fill(dlg);
                dlg->accept();
            });
            w.command(QLatin1String(id))->trigger();
            QVERIFY(open);
        };
        const auto names = [](QComboBox* box) {
            QStringList out;
            for (int i = 0; i < box->count(); ++i) out << box->itemText(i);
            return out;
        };
        const auto black = [](QDialog* dlg, int value) { // noir d'entrée
            for (QSpinBox* f : dlg->findChildren<QSpinBox*>())
                if (f->maximum() == 253) f->setValue(value);
        };
        const auto close = [](float x, float y) { return std::abs(x - y) < .002f; };

        fresh(img::ColorMode::Cmyk);
        run("image.adjustments.levels", [&](QDialog* dlg) {
            auto* box = dlg->findChild<QComboBox*>(QStringLiteral("channel"));
            QCOMPARE(names(box), (QStringList{QStringLiteral("CMJN"), QStringLiteral("Cyan"), QStringLiteral("Magenta"), QStringLiteral("Jaune"), QStringLiteral("Noir")}));
            box->setCurrentIndex(4);
            black(dlg, 51); // du papier : 0,5 devient 0,375
        });
        auto px = pixel();
        QVERIFY(close(px[0], .2f) && close(px[1], .4f) && close(px[2], .6f) && close(px[3], .625f));

        fresh(img::ColorMode::Cmyk);
        run("image.adjustments.channelMixer", [&](QDialog* dlg) {
            auto* box = dlg->findChild<QComboBox*>(QStringLiteral("output"));
            QCOMPARE(box->count(), 4);
            box->setCurrentIndex(3);
            auto* recorded = dlg->findChild<QLineEdit*>(QStringLiteral("mixerRecorded"));
            auto a = *img::storedSmartAdjustment({recorded->text().toStdString()});
            QCOMPARE(a.toneSpace, img::Adjustment::ToneSpace::Cmyk);
            a.inkMixer[3] = {.5f, 0, 0, 1, 0}; // Noir = Noir + la moitié du Cyan
            recorded->setText(QString::fromStdString(img::smartAdjustmentValue(a)));
        });
        px = pixel();
        QVERIFY(close(px[0], .2f) && close(px[2], .6f) && close(px[3], .6f));

        fresh(img::ColorMode::Lab);
        run("image.adjustments.levels", [&](QDialog* dlg) {
            auto* box = dlg->findChild<QComboBox*>(QStringLiteral("channel"));
            QCOMPARE(names(box), (QStringList{QStringLiteral("Luminosité"), QStringLiteral("a"), QStringLiteral("b")}));
            black(dlg, 51);
        });
        px = pixel();
        QVERIFY(close(px[0], .5f) && close(px[1], .4f) && close(px[2], .7f));

        // a et b choisies : leur composite les règle ensemble, la luminosité reste
        fresh(img::ColorMode::Lab);
        s->selectChannel(1, false);
        s->selectChannel(2, true);
        run("image.adjustments.levels", [&](QDialog* dlg) {
            QCOMPARE(names(dlg->findChild<QComboBox*>(QStringLiteral("channel"))), (QStringList{QStringLiteral("ab"), QStringLiteral("a"), QStringLiteral("b")}));
            black(dlg, 51);
        });
        px = pixel();
        QVERIFY(close(px[0], .6f) && close(px[1], .25f) && close(px[2], .625f));
        s->selectChannel(-1, false);

        // Auto règle la couche affichée seule, d'après ses valeurs exactes ; Options… est absent, et le point gris grisé en Lab (PhotoCraft)
        const auto halves = [&](img::ColorMode mode) { // deux moitiés : 0,2 et 0,4 puis 0,6 et 0,8 en valeur affichée
            fresh(mode);
            std::vector<float> px;
            for (int i = 0; i < 40 * 30; ++i) {
                const bool left = i % 40 < 20;
                if (mode == img::ColorMode::Cmyk) px.insert(px.end(), {left ? .8f : .4f, .4f, .6f, left ? .6f : .2f, 1});
                else px.insert(px.end(), {left ? .2f : .6f, .4f, left ? .4f : .8f, 1});
            }
            img::writeNative(s->doc().layer(0).pixels, s->doc().color, s->doc().bounds(), px.data());
            s->notifyPixels(s->docRect());
            s->commit(QStringLiteral("Moitiés"));
        };
        const auto automatic = [&](QDialog* dlg, int channel, int lo, int hi) {
            for (const char* name : {"pickBlack", "pickWhite"}) QVERIFY(dlg->findChild<QToolButton*>(QLatin1String(name))->isEnabled());
            QCOMPARE(dlg->findChild<QToolButton*>(QStringLiteral("pickGray"))->isEnabled(), s->doc().color.format.mode == img::ColorMode::Cmyk);
            QVERIFY(dlg->findChild<QPushButton*>(QStringLiteral("levelsAutoOptions"))->isHidden());
            dlg->findChild<QComboBox*>(QStringLiteral("channel"))->setCurrentIndex(channel);
            dlg->findChild<QPushButton*>(QStringLiteral("levelsAuto"))->click();
            if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) dlg->grab().save(out + QStringLiteral("/niveaux-encre.png"));
            const auto a = *img::storedSmartAdjustment({dlg->findChild<QLineEdit*>(QStringLiteral("levelsRecorded"))->text().toStdString()});
            const auto& c = a.toneSpace == img::Adjustment::ToneSpace::Cmyk ? a.levelsBlack : a.levelsChannels[2];
            QCOMPARE(int(std::lround(c.inBlack * 255)), lo);
            QCOMPARE(int(std::lround(c.inWhite * 255)), hi);
            QVERIFY(a.levelsMaster.isIdentity() && a.levelsChannels[0].isIdentity());
        };
        halves(img::ColorMode::Cmyk);
        run("image.adjustments.levels", [&](QDialog* dlg) { automatic(dlg, 4, 102, 204); }); // le noir, compté en papier
        px = pixel();
        QVERIFY(close(px[0], .8f) && close(px[1], .4f) && close(px[2], .6f) && close(px[3], 1));
        halves(img::ColorMode::Lab);
        run("image.adjustments.levels", [&](QDialog* dlg) { automatic(dlg, 2, 102, 204); });
        px = pixel();
        QVERIFY(close(px[0], .2f) && close(px[1], .4f) && close(px[2], 0));
        // Point blanc de Niveaux : les encres ou la Luminosité du document lui-même (PhotoCraft #25748)
        for (const auto mode : {img::ColorMode::Cmyk, img::ColorMode::Lab}) {
            halves(mode);
            const bool inks = mode == img::ColorMode::Cmyk;
            const auto rows = s->sampleRowsBeforeAdjustment({5, 5}, 1, -1);
            QVERIFY(rows && close((*rows)[0], .2f) && close((*rows)[1], inks ? .6f : .4f) && close((*rows)[2], .4f));
            run("image.adjustments.levels", [&](QDialog* dlg) {
                dlg->findChild<QToolButton*>(QStringLiteral("pickWhite"))->click();
                const CanvasWidget* view = w.currentCanvas();
                QVERIFY(view);
                imagepick::clickAt(view->mapToGlobal(view->fromDoc({5.5, 5.5}).toPoint()));
                imagepick::stop();
                const auto a = *img::storedSmartAdjustment({dlg->findChild<QLineEdit*>(QStringLiteral("levelsRecorded"))->text().toStdString()});
                QCOMPARE(int(std::lround(a.levelsChannels[0].inWhite * 255)), 51);
                QCOMPARE(int(std::lround(a.levelsChannels[1].inWhite * 255)), inks ? 153 : 255);
                QVERIFY(a.levelsBlack.isIdentity() && a.levelsMaster.isIdentity());
            });
        }
        run("image.adjustments.curves", [&](QDialog* dlg) {
            QVERIFY(!dlg->findChild<QToolButton*>(QStringLiteral("pickBlack"))->isEnabled());
            QVERIFY(dlg->findChild<QPushButton*>(QStringLiteral("curvesAuto"))->isHidden());
        });

        // Une action enregistrée en RVB garde ses couches rouge, verte et bleue dans un document CMJN
        auto* panel = w.findChild<ActionsPanel*>();
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "A", .steps = {}}}}});
        panel->select({0, 0, -1});
        auto* rgb = w.newDocument(40, 30, true)->session();
        rgb->doc().layer(0).pixels.fillRect(rgb->doc().bounds(), {200, 150, 100, 255});
        rgb->commit(QStringLiteral("Remplir"));
        panel->startRecording();
        run("image.adjustments.levels", [&](QDialog* dlg) {
            dlg->findChild<QComboBox*>(QStringLiteral("channel"))->setCurrentIndex(1);
            black(dlg, 100);
        });
        panel->stop();
        s = w.newDocument(40, 30, false)->session();
        fresh(img::ColorMode::Cmyk);
        const auto start = s->doc().layer(0).pixels.pixel(5, 5);
        QVERIFY(panel->playAction(0, 0));
        const auto done = s->doc().layer(0).pixels.pixel(5, 5);
        QVERIFY2(done.r < start.r - 15 && std::abs(done.g - start.g) < 12 && std::abs(done.b - start.b) < 12,
                 qPrintable(QStringLiteral("%1 %2 %3 → %4 %5 %6").arg(start.r).arg(start.g).arg(start.b).arg(done.r).arg(done.g).arg(done.b)));
    }

    // Opérations : l'aperçu couvre le canevas sans changer le document, y compris hors de la sélection.
    void calculationsPreview()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(144, 80, true);
        QTRY_VERIFY(canvas->width() > 200);
        Session* s = canvas->session();
        auto& doc = s->doc();
        doc.layer(0).pixels.fillRect(doc.bounds(), {255, 0, 0, 255});
        doc.setSelection(img::Mask::rect(144, 80, {0, 0, 72, 80}));
        s->pixelsChanged(s->docRect());
        s->commit(QStringLiteral("Rouge"));
        const auto before = s->history().index();
        const auto selection = doc.selection();
        const auto at = [&](int x) {
            QImage overlay(canvas->size(), QImage::Format_ARGB32_Premultiplied);
            overlay.fill(Qt::transparent);
            QPainter p(&overlay);
            canvas->paintOverlay(p, canvas->rect());
            p.end();
            return overlay.pixel(canvas->fromDoc({double(x), 36}).toPoint());
        };
        auto* action = w.command(QStringLiteral("image.calculations"));
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { dlg->reject(); });
            auto* preview = dlg->findChild<QCheckBox*>(QStringLiteral("calcPreview"));
            auto* top = dlg->findChild<QComboBox*>(QStringLiteral("calcChannel1"));
            auto* base = dlg->findChild<QComboBox*>(QStringLiteral("calcChannel2"));
            auto* mode = dlg->findChild<QComboBox*>(QStringLiteral("calcMode"));
            auto* opacity = dlg->findChild<QSpinBox*>(QStringLiteral("calcOpacity"));
            QVERIFY(preview && preview->isChecked());
            QCOMPARE(top->currentText(), QStringLiteral("Rouge"));
            QCOMPARE(top->findText(QStringLiteral("Transparence")), 4); // la source est le calque, seul du document
            QTRY_COMPARE(at(24), qRgb(255, 255, 255));
            base->setCurrentIndex(2); // Produit du rouge sur le vert
            QTRY_COMPARE(at(112), qRgb(0, 0, 0));
            mode->setCurrentIndex(mode->findData(int(img::BlendMode::Screen)));
            QTRY_COMPARE(at(24), qRgb(255, 255, 255));
            opacity->setValue(50);
            QTRY_COMPARE(at(112), qRgb(128, 128, 128));
            for (int i : {1, 2, 0}) {
                dlg->findChild<QComboBox*>(QStringLiteral("calcResult"))->setCurrentIndex(i);
                QCOMPARE(at(24), qRgb(128, 128, 128));
            }
            QTest::keyClick(dlg, Qt::Key_P, Qt::AltModifier);
            QTRY_VERIFY(!preview->isChecked());
            QCOMPARE(qAlpha(at(24)), 0);
            opacity->setValue(80);
            QTest::keyClick(dlg, Qt::Key_P, Qt::AltModifier);
            QTRY_COMPARE(at(24), qRgb(204, 204, 204));
            dlg->findChild<QCheckBox*>(QStringLiteral("calcInvert2"))->setChecked(true);
            QTRY_COMPARE(at(24), qRgb(255, 255, 255));
            dlg->findChild<QCheckBox*>(QStringLiteral("calcInvert2"))->setChecked(false);
            dlg->findChild<QCheckBox*>(QStringLiteral("channelMask"))->setChecked(true);
            auto* channel = dlg->findChild<QComboBox*>(QStringLiteral("channelMaskChannel"));
            channel->setCurrentIndex(channel->findText(QStringLiteral("Sélection")));
            QTRY_COMPARE(at(24), qRgb(204, 204, 204));
            QCOMPARE(at(112), qRgb(0, 0, 0));
            dlg->findChild<QCheckBox*>(QStringLiteral("channelMaskInvert"))->setChecked(true);
            QTRY_COMPARE(at(112), qRgb(204, 204, 204));
            QCOMPARE(at(24), qRgb(0, 0, 0));
            QVERIFY(doc.channels.empty() && doc.selection() == selection);
            QCOMPARE(s->history().index(), before);
        });
        action->trigger();
        QCOMPARE(qAlpha(at(112)), 0);
        QVERIFY(doc.channels.empty() && doc.selection() == selection);
        QCOMPARE(s->history().index(), before);
        // La dernière modification compte même si OK précède le prochain rafraîchissement.
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            QCOMPARE(dlg->findChild<QComboBox*>(QStringLiteral("calcMode"))->currentData().toInt(), int(img::BlendMode::Multiply));
            QTRY_COMPARE(at(24), qRgb(255, 255, 255));
            dlg->findChild<QComboBox*>(QStringLiteral("calcChannel1"))->setCurrentIndex(2);
            dlg->findChild<QSpinBox*>(QStringLiteral("calcOpacity"))->setValue(60);
            dlg->accept();
        });
        action->trigger();
        QCOMPARE(doc.channels.size(), size_t(1));
        QCOMPARE(doc.channels[0].plane.pixelAt(112, 36).r, uint8_t(102));
        QCOMPARE(s->history().index(), before + 1);
        s->undo();
        QVERIFY(doc.channels.empty() && doc.selection() == selection);
        QCOMPARE(doc.layer(0).pixelAt(24, 36).r, uint8_t(255));
        // Cette fois, valider la couche déjà affichée, avec les mêmes valeurs après annulation.
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            QTRY_COMPARE(at(112), qRgb(102, 102, 102));
            dlg->accept();
        });
        action->trigger();
        QCOMPARE(doc.channels.size(), size_t(1));
        QCOMPARE(doc.channels[0].plane.pixelAt(112, 36).r, uint8_t(102));
        QCOMPARE(s->history().index(), before + 1);
    }

    // Opérations : dernier OK par document, fusion commune, masque et aperçu réinitialisés (#14531).
    void calculationsRemember()
    {
        MainWindow w;
        auto* other = w.newDocument(60, 40, true)->session();
        other->addLayer();
        auto* s = w.newDocument(60, 40, true)->session();
        auto& doc = s->doc();
        doc.channels.emplace_back().name = "Réserve";
        doc.channels.emplace_back().name = "Autre";
        s->commit(QStringLiteral("Couches"));
        auto* action = w.command(QStringLiteral("image.calculations"));
        const auto open = [&](int pass) {
            QTimer::singleShot(0, [pass] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* preview = dlg->findChild<QCheckBox*>(QStringLiteral("calcPreview"));
                auto* mask = dlg->findChild<QCheckBox*>(QStringLiteral("channelMask"));
                auto* first = dlg->findChild<QComboBox*>(QStringLiteral("calcChannel1"));
                auto* invert = dlg->findChild<QCheckBox*>(QStringLiteral("calcInvert1"));
                auto* source = dlg->findChild<QComboBox*>(QStringLiteral("calcSource2"));
                auto* layer = dlg->findChild<QComboBox*>(QStringLiteral("calcLayer2"));
                auto* mode = dlg->findChild<QComboBox*>(QStringLiteral("calcMode"));
                auto* opacity = dlg->findChild<QSpinBox*>(QStringLiteral("calcOpacity"));
                auto* scale = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("calcScale"));
                auto* offset = dlg->findChild<QSpinBox*>(QStringLiteral("calcOffset"));
                auto* result = dlg->findChild<QComboBox*>(QStringLiteral("calcResult"));
                QVERIFY(preview->isChecked() && !mask->isChecked());
                if (pass == 0) {
                    first->setCurrentIndex(first->findText(QStringLiteral("Réserve")));
                    invert->setChecked(true);
                    source->setCurrentIndex(0);
                    layer->setCurrentIndex(layer->findData(1));
                    mode->setCurrentIndex(mode->findData(1000)); // Ajout
                    scale->setValue(1.375);
                    offset->setValue(-10);
                    opacity->setValue(70);
                    mask->setChecked(true);
                    preview->setChecked(false);
                    result->setCurrentIndex(result->findData(1));
                    dlg->accept();
                    return;
                }
                QCOMPARE(mode->currentData().toInt(), 1000);
                if (pass == 1) { // Le nouveau document n'hérite que du mode de fusion.
                    QCOMPARE(opacity->value(), 100);
                    QCOMPARE(result->currentData().toInt(), 0);
                    QCOMPARE(scale->value(), 1.);
                    QCOMPARE(offset->value(), 0);
                    QVERIFY(!invert->isChecked());
                    return;
                }
                QCOMPARE(first->currentText(), pass == 4 ? QStringLiteral("Rouge") : QStringLiteral("Réserve"));
                QVERIFY(invert->isChecked());
                QCOMPARE(source->currentIndex(), 0);
                QCOMPARE(layer->currentData().toInt(), 1);
                QCOMPARE(result->currentData().toInt(), 1);
                QCOMPARE(opacity->value(), 70);
                QCOMPARE(scale->value(), 1.375);
                QCOMPARE(offset->value(), -10);
                mode->setCurrentIndex(mode->findData(int(img::BlendMode::Multiply)));
                opacity->setValue(30);
                QCOMPARE(scale->value(), 1.);
                QCOMPARE(offset->value(), 0);
                // Annuler ces changements.
            });
            action->trigger();
        };
        open(0);
        QVERIFY(s != w.currentSession());
        QCOMPARE(w.currentSession()->doc().color.format.mode, img::ColorMode::Multichannel);
        open(1);
        w.findChild<QTabWidget*>(QStringLiteral("documentTabs"))->setCurrentIndex(1);
        QTRY_COMPARE(w.currentSession(), s);
        other->addLayer(); // le rang dans le menu change, pas le calque visé
        open(2);
        open(3);
        doc.channels.erase(doc.channels.begin()); // « Autre » prend la place de « Réserve »
        open(4);
    }

    // Opérations : un calque sans pixels a son masque et sa transparence, sans couleurs ; Source 2 part du calque actif ; le
    // calque supprimé, la source entière repart de ses valeurs par défaut (PhotoCraft #14520)
    void calculationsLayers()
    {
        MainWindow w;
        Session* s = w.newDocument(60, 40, true)->session();
        img::Document& doc = s->doc();
        const auto open = [&](const std::function<void(QDialog*)>& check) {
            bool seen = false;
            QTimer::singleShot(0, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                check(dlg);
                seen = true;
            });
            w.command(QStringLiteral("image.calculations"))->trigger();
            QVERIFY(seen);
        };
        const auto box = [](QDialog* dlg, const char* name) { return dlg->findChild<QComboBox*>(QLatin1String(name)); };
        const auto texts = [](const QComboBox* b) {
            QStringList out;
            for (int i = 0; i < b->count(); ++i) out << b->itemText(i);
            return out;
        };
        open([&](QDialog* dlg) { QCOMPARE(texts(box(dlg, "calcLayer1")), QStringList{QStringLiteral("Arrière-plan")}); });
        doc.addLayer("Uni");
        img::FillContent solid;
        solid.kind = img::FillContent::Kind::Solid;
        solid.color = {0, 1, 0};
        doc.layer(1).fill = std::make_shared<const img::FillContent>(solid);
        s->commit(QStringLiteral("Uni"));
        s->setActiveLayer(1);
        open([&](QDialog* dlg) {
            QCOMPARE(texts(box(dlg, "calcLayer1")), (QStringList{QStringLiteral("Fusionné"), QString(), QStringLiteral("Uni"), QStringLiteral("Arrière-plan")}));
            QCOMPARE(box(dlg, "calcLayer1")->currentText(), QStringLiteral("Fusionné"));
            QCOMPARE(texts(box(dlg, "calcChannel1")).indexOf(QStringLiteral("Transparence")), -1); // Fusionné, avec un arrière-plan
            QCOMPARE(box(dlg, "calcLayer2")->currentText(), QStringLiteral("Uni"));
            QCOMPARE(texts(box(dlg, "calcChannel2")), QStringList{QStringLiteral("Transparence")});
            box(dlg, "calcLayer1")->setCurrentIndex(2);
            dlg->findChild<QCheckBox*>(QStringLiteral("calcInvert2"))->setChecked(true);
            dlg->accept();
        });
        QCOMPARE(doc.channels.size(), size_t(1));
        QCOMPARE(doc.channels[0].plane.pixelAt(20, 20).r, uint8_t(0)); // 1 × (1 − 1) : la transparence couvre l'image
        doc.layer(1).mask = img::LayerMask();
        open([&](QDialog* dlg) {
            QCOMPARE(box(dlg, "calcLayer1")->currentText(), QStringLiteral("Uni"));
            box(dlg, "calcLayer2")->setCurrentIndex(3);
            box(dlg, "calcLayer2")->setCurrentIndex(2);
            QCOMPARE(texts(box(dlg, "calcChannel2")).first(), QStringLiteral("Masque de fusion"));
        });
        doc.removeLayer(1);
        open([&](QDialog* dlg) {
            QCOMPARE(box(dlg, "calcLayer2")->currentText(), QStringLiteral("Arrière-plan"));
            QCOMPARE(box(dlg, "calcChannel2")->currentText(), QStringLiteral("Rouge"));
            QVERIFY(!dlg->findChild<QCheckBox*>(QStringLiteral("calcInvert2"))->isChecked());
        });
    }

    // Opérations : le Produit du rouge sur le vert, dosé par le bleu, dans les trois destinations.
    void calculationsPrecision()
    {
        for (const auto depth : {img::SampleType::U16, img::SampleType::F32, img::SampleType::U8}) {
            MainWindow w;
            Session* s = w.newDocument(8, 6, true)->session();
            auto& doc = s->doc();
            doc.color.format.sample = depth;
            doc.resolution = 360;
            const float color[] = {0.3072f, 0.7163f, 0.4291f, 1.f};
            const img::Rect pixel{2, 1, 1, 1};
            img::writeNative(doc.layer(0).pixels, doc.color, pixel, color);
            s->commit(QStringLiteral("Couleur"));
            float p[4];
            img::readNative(doc.layer(0).pixels, doc.color, pixel, p);
            const float expected = p[1] + (p[0] * p[1] - p[1]) * p[2];
            const float tolerance = depth == img::SampleType::U8 ? 0.51f / 255 : depth == img::SampleType::U16 ? 1.f / 65535 : 1e-6f;
            const auto calculate = [&](int result) {
                QTimer::singleShot(0, [result] {
                    auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    QVERIFY(dlg);
                    dlg->findChild<QComboBox*>(QStringLiteral("calcChannel1"))->setCurrentIndex(1);
                    dlg->findChild<QComboBox*>(QStringLiteral("calcChannel2"))->setCurrentIndex(2);
                    dlg->findChild<QCheckBox*>(QStringLiteral("channelMask"))->setChecked(true);
                    dlg->findChild<QComboBox*>(QStringLiteral("channelMaskChannel"))->setCurrentIndex(3);
                    auto* to = dlg->findChild<QComboBox*>(QStringLiteral("calcResult"));
                    to->setCurrentIndex(to->findData(result));
                    dlg->accept();
                });
                w.command(QStringLiteral("image.calculations"))->trigger();
            };
            const auto read = [](const img::AlphaChannel& c) {
                float v;
                img::readCoverage(c.plane.pixels, 2, 1, 1, &v);
                return v;
            };
            calculate(0);
            QCOMPARE(doc.channels.size(), size_t(1));
            const float actual = read(doc.channels[0]);
            QVERIFY2(std::abs(actual - expected) <= tolerance, qPrintable(QStringLiteral("%1 au lieu de %2").arg(actual).arg(expected)));
            QCOMPARE(s->alphaTarget(), 0);
            s->undo();
            QVERIFY(doc.channels.empty());
            s->redo();
            QCOMPARE(read(doc.channels.at(0)), actual);
            s->undo();
            calculate(2);
            QCOMPARE(int(doc.selection().at(2, 1)), int(std::lround(255 * expected)));
            s->undo();
            QVERIFY(!doc.hasSelection());
            calculate(1);
            const auto& out = w.currentSession()->doc();
            QCOMPARE(out.color.format.mode, img::ColorMode::Multichannel);
            QCOMPARE(out.color.format.sample, depth);
            QCOMPARE(out.resolution, doc.resolution);
            QCOMPARE(out.channels.size(), size_t(1));
            QVERIFY(out.channels[0].spot && out.channels[0].visible);
            QVERIFY(std::abs(read(out.channels[0]) - (1.f - expected)) <= tolerance);
            QVERIFY(doc.channels.empty());
        }
    }

    // Le masque d'Opérations part du document actif, celui d'Appliquer une image du premier compatible.
    void calculationsMask()
    {
        MainWindow w;
        w.newDocument(3, 2, true);
        w.newDocument(3, 2, true)->session()->doc().color.format.sample = img::SampleType::U16;
        Session* s = w.newDocument(3, 2, true)->session();
        auto& doc = s->doc();
        doc.layer(0).pixels.fillRect(doc.bounds(), {51, 204, 0, 255});
        doc.channels.emplace_back().name = "Réserve";
        const uint8_t bytes[] = {0, 128, 255, 0, 128, 255};
        doc.setSelection(img::Mask::fromBytes(3, 2, bytes, 3));
        s->commit(QStringLiteral("Sélection"));
        for (bool calculations : {false, true}) {
            QTimer::singleShot(0, [calculations] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* on = dlg->findChild<QCheckBox*>(QStringLiteral("channelMask"));
                QVERIFY(!on->isChecked());
                on->setChecked(true);
                auto* source = dlg->findChild<QComboBox*>(QStringLiteral("channelMaskSource"));
                auto* layer = dlg->findChild<QComboBox*>(QStringLiteral("channelMaskLayer"));
                auto* channel = dlg->findChild<QComboBox*>(QStringLiteral("channelMaskChannel"));
                QCOMPARE(source->count(), 2);
                QCOMPARE(source->currentIndex(), calculations ? 1 : 0);
                QCOMPARE(layer->currentData().toInt(), calculations ? -1 : 0);
                QCOMPARE(channel->currentText(), calculations ? QStringLiteral("Réserve") : QStringLiteral("Rouge"));
                source->setCurrentIndex(0);
                QCOMPARE(channel->findText(QStringLiteral("Sélection")), -1);
                source->setCurrentIndex(1);
                const int selection = channel->findText(QStringLiteral("Sélection"));
                QVERIFY(selection >= 0);
                channel->setCurrentIndex(selection);
                dlg->findChild<QCheckBox*>(QStringLiteral("channelMaskInvert"))->setChecked(true);
                if (!calculations) return; // annuler l’aperçu
                dlg->findChild<QComboBox*>(QStringLiteral("calcChannel1"))->setCurrentIndex(1);
                dlg->findChild<QComboBox*>(QStringLiteral("calcChannel2"))->setCurrentIndex(2);
                dlg->accept();
            });
            w.command(calculations ? QStringLiteral("image.calculations") : QStringLiteral("image.applyImage"))->trigger();
            QCOMPARE(doc.layer(0).pixelAt(1, 0).g, uint8_t(204));
        }
        QCOMPARE(doc.channels.size(), size_t(2));
        const auto& result = doc.channels.back().plane;
        QCOMPARE(int(result.pixelAt(0, 0).r), 41);  // 20 % × 80 %
        QCOMPARE(int(result.pixelAt(1, 0).r), 123); // masque inversé à 127/255
        QCOMPARE(int(result.pixelAt(2, 0).r), 204); // source 2 intacte
        QCOMPARE(doc.selection().at(1, 0), uint8_t(128));
    }

    // Appliquer une image : suivre les documents et leurs couches quand les onglets et les éléments changent de rang.
    void applyImageRemember()
    {
        MainWindow w;
        auto* tabs = w.findChild<QTabWidget*>(QStringLiteral("documentTabs"));
        w.newDocument(60, 40, true);
        w.newDocument(60, 40, true);
        auto* src = w.newDocument(60, 40, true)->session();
        src->addLayer();
        src->doc().layer(1).name = "Photo";
        src->doc().channels.emplace_back().name = "Ciel";
        src->doc().channels.emplace_back().name = "Peau";
        auto* target = w.newDocument(60, 40, true)->session();
        target->addLayer();
        target->doc().layer(1).pixels.fillRect(target->doc().bounds(), {128, 128, 128, 255});
        target->commit(QStringLiteral("Gris"));
        const auto open = [&](const std::function<void(QDialog*)>& inspect) {
            QTimer::singleShot(0, [inspect] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                inspect(dlg);
            });
            w.command(QStringLiteral("image.applyImage"))->trigger();
        };
        const auto combo = [](QDialog* dlg, const char* name) { return dlg->findChild<QComboBox*>(QString::fromLatin1(name)); };
        const auto box = [](QDialog* dlg, const char* name) { return dlg->findChild<QCheckBox*>(QString::fromLatin1(name)); };
        open([&](QDialog* dlg) {
            QVERIFY(box(dlg, "applyPreserve")->isEnabled());
            box(dlg, "applyPreserve")->setChecked(true);
            combo(dlg, "applySource")->setCurrentIndex(2);
            combo(dlg, "applyLayer")->setCurrentIndex(1);
            combo(dlg, "applyChannel")->setCurrentText(QStringLiteral("Ciel"));
            box(dlg, "channelMask")->setChecked(true);
            auto* source = combo(dlg, "channelMaskSource");
            auto* channel = combo(dlg, "channelMaskChannel");
            source->setCurrentIndex(2);
            combo(dlg, "channelMaskLayer")->setCurrentIndex(2);
            channel->setCurrentText(QStringLiteral("Vert"));
            box(dlg, "channelMaskInvert")->setChecked(true);
            source->setCurrentIndex(1);
            channel->setCurrentText(QStringLiteral("Bleu"));
            source->setCurrentIndex(2);
            QCOMPARE(channel->currentText(), QStringLiteral("Vert"));
            dlg->accept();
        });
        const auto closeTab = [&](int index) {
            tabs->setCurrentIndex(index);
            w.currentSession()->setUnsaved(false);
            w.command(QStringLiteral("file.close"))->trigger();
            tabs->setCurrentIndex(tabs->count() - 1);
            QTRY_COMPARE(w.currentSession(), target);
        };
        closeTab(0);
        src->addLayer(); // « Photo » se retrouve en deuxième position
        const int before = target->history().index();
        for (int pass = 0; pass < 2; ++pass) {
            open([&](QDialog* dlg) {
                QCOMPARE(combo(dlg, "applySource")->currentIndex(), 1);
                QCOMPARE(combo(dlg, "applyLayer")->currentText(), QStringLiteral("Photo"));
                QCOMPARE(combo(dlg, "applyChannel")->currentText(), QStringLiteral("Ciel"));
                QVERIFY(box(dlg, "applyPreserve")->isChecked());
                QVERIFY(box(dlg, "channelMask")->isChecked() && box(dlg, "channelMaskInvert")->isChecked());
                QVERIFY(combo(dlg, "channelMaskSource")->isVisible());
                QCOMPARE(combo(dlg, "channelMaskSource")->currentIndex(), 1);
                QCOMPARE(combo(dlg, "channelMaskLayer")->currentText(), QStringLiteral("Photo"));
                QCOMPARE(combo(dlg, "channelMaskChannel")->currentText(), QStringLiteral("Vert"));
                combo(dlg, "channelMaskSource")->setCurrentIndex(0);
                QCOMPARE(combo(dlg, "channelMaskChannel")->currentText(), QStringLiteral("Bleu"));
                box(dlg, "channelMask")->setChecked(false); // Annuler ne retient rien
            });
        }
        QCOMPARE(target->history().index(), before);
        src->doc().channels.erase(src->doc().channels.begin());
        target->setActiveLayer(0);
        open([&](QDialog* dlg) {
            QCOMPARE(combo(dlg, "applyChannel")->currentText(), QStringLiteral("RVB"));
            QVERIFY(!box(dlg, "applyPreserve")->isEnabled() && !box(dlg, "applyPreserve")->isChecked());
            dlg->accept();
        });
        target->setActiveLayer(1);
        target->selectChannel(0, false); // une couche de couleur seule
        open([&](QDialog* dlg) {
            QVERIFY(!box(dlg, "applyPreserve")->isEnabled() && !box(dlg, "applyPreserve")->isChecked());
        });
        target->selectChannel(-1, false);
        closeTab(1); // la source a disparu, la cible et le masque reprennent leurs choix propres
        open([&](QDialog* dlg) {
            QVERIFY(box(dlg, "applyPreserve")->isChecked());
            QCOMPARE(combo(dlg, "applySource")->currentIndex(), 1);
            QCOMPARE(combo(dlg, "applyLayer")->currentData().toInt(), -1);
            QCOMPARE(combo(dlg, "channelMaskSource")->currentIndex(), 0);
            QCOMPARE(combo(dlg, "channelMaskChannel")->currentText(), QStringLiteral("Bleu"));
        });
    }

    // Appliquer une image et Opérations d'un document CMJN 16 bits : ses couches, ses valeurs ; nouveau document Multicouche
    void applyImageByMode()
    {
        MainWindow w;
        w.newDocument(30, 20, true); // 8 bits : pas une source
        img::FlatImage f;
        f.allocate(30, 20, {img::ColorMode::Cmyk, img::SampleType::U16});
        for (size_t i = 0; i < f.pixels(); ++i)
            for (int c = 0; c < 5; ++c) img::writeSample(f.at(i), f.format.sample, c, c == 4 ? 1.f : c == 3 ? 0.5f : 0.2f);
        QTemporaryDir dir;
        {
            QFile file(dir.filePath(QStringLiteral("encres.tif")));
            const std::vector<uint8_t> tiff = img::encodeTiff(f);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(reinterpret_cast<const char*>(tiff.data()), qint64(tiff.size())) == qint64(tiff.size()));
        }
        QVERIFY(w.openFile(dir.filePath(QStringLiteral("encres.tif"))));
        Session* s = w.currentSession();
        QVERIFY(s->doc().color.format == f.format);
        const auto texts = [](QComboBox* box) {
            QStringList out;
            for (int i = 0; i < box->count(); ++i) out << box->itemText(i);
            return out;
        };
        const auto next = [](const std::function<void(QDialog*)>& f) {
            QTimer::singleShot(0, [f] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                f(dlg);
                dlg->accept();
            });
        };
        const QStringList inks{QStringLiteral("Cyan"), QStringLiteral("Magenta"), QStringLiteral("Jaune"), QStringLiteral("Noir"), QStringLiteral("Transparence")};
        next([&](QDialog* dlg) {
            QCOMPARE(dlg->findChild<QComboBox*>(QStringLiteral("applySource"))->count(), 1);
            auto* channel = dlg->findChild<QComboBox*>(QStringLiteral("applyChannel"));
            QCOMPARE(texts(channel), QStringList{QStringLiteral("CMJN")} + inks);
            channel->setCurrentIndex(4);
            auto* mode = dlg->findChild<QComboBox*>(QStringLiteral("applyMode"));
            QCOMPARE(mode->findData(int(img::BlendMode::DarkerColor)), -1);
            mode->setCurrentIndex(mode->findData(int(img::BlendMode::Multiply)));
            dlg->findChild<QSpinBox*>(QStringLiteral("applyOpacity"))->setValue(50);
            dlg->findChild<QSpinBox*>(QStringLiteral("applyOpacity"))->setValue(100); // l'aperçu ne s'ajoute pas à lui-même
            dlg->findChild<QCheckBox*>(QStringLiteral("applyInvert"))->setChecked(false);
        });
        w.command(QStringLiteral("image.applyImage"))->trigger();
        float px[5];
        img::readNative(s->doc().layer(0).pixels, s->doc().color, {5, 5, 1, 1}, px);
        QVERIFY2(std::abs(px[0] - 0.6f) < 1e-4f && std::abs(px[3] - 0.75f) < 1e-4f, qPrintable(QStringLiteral("%1 %2").arg(px[0]).arg(px[3])));
        next([&](QDialog* dlg) {
            auto* channel = dlg->findChild<QComboBox*>(QStringLiteral("calcChannel1"));
            QCOMPARE(texts(channel), QStringList{QStringLiteral("Gris")} + inks);
            channel->setCurrentIndex(1);
            dlg->findChild<QComboBox*>(QStringLiteral("calcChannel2"))->setCurrentIndex(4);
            dlg->findChild<QComboBox*>(QStringLiteral("calcResult"))->setCurrentIndex(0);
        });
        w.command(QStringLiteral("image.calculations"))->trigger();
        const img::Document& d = w.currentSession()->doc();
        QCOMPARE(d.color.format.mode, img::ColorMode::Multichannel);
        QCOMPARE(d.channels.size(), size_t(1));
        QCOMPARE(d.channels[0].name, std::string("Alpha 1"));
        QVERIFY(std::abs(int(d.channels[0].plane.pixelAt(3, 3).r) - 230) <= 1); // encre : 1 − 0,4 × 0,25
        QCOMPARE(w.currentSession()->alphaTarget(), 0);
    }

    // Panneau Couches d'un document CMJN 16 bits ; Nouvelle couche de ton direct, Diviser et Fusionner les couches
    void channelsByMode()
    {
        MainWindow w;
        w.newDocument(60, 40, true);
        img::FlatImage f;
        f.allocate(60, 40, {img::ColorMode::Cmyk, img::SampleType::U16});
        for (size_t i = 0; i < f.pixels(); ++i)
            for (int c = 0; c < 5; ++c) img::writeSample(f.at(i), f.format.sample, c, c == 4 ? 1.f : 0.1f * float(c + 1));
        QTemporaryDir dir;
        {
            QFile file(dir.filePath(QStringLiteral("encres")));
            const std::vector<uint8_t> tiff = img::encodeTiff(f);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(reinterpret_cast<const char*>(tiff.data()), qint64(tiff.size())) == qint64(tiff.size()));
        }
        QVERIFY(w.openFile(dir.filePath(QStringLiteral("encres"))));
        CanvasWidget* canvas = nullptr;
        for (CanvasWidget* c : w.findChildren<CanvasWidget*>())
            if (c->session()->doc().color.format == f.format) canvas = c;
        QVERIFY(canvas);
        Session* s = canvas->session();
        ChannelsPanel* panel = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (x->objectName() == QStringLiteral("channelsPanel")) panel = qobject_cast<ChannelsPanel*>(x);
        QVERIFY(panel);
        auto* list = panel->findChild<QListWidget*>(QStringLiteral("channelList"));
        const auto names = [&] {
            QStringList out;
            for (int i = 0; i < list->count(); ++i) out << list->item(i)->text();
            return out;
        };
        QTRY_COMPARE(names(), (QStringList{QStringLiteral("CMJN"), QStringLiteral("Cyan"), QStringLiteral("Magenta"), QStringLiteral("Jaune"), QStringLiteral("Noir")}));
        QVERIFY(s->allColorsTargeted());
        // Le noir seul ciblé : remplir ne change que lui
        panel->click(4, {});
        QCOMPARE(int(s->colorTarget()), 8);
        QVERIFY(s->doc().colorShown[3] && !s->doc().colorShown[0]);
        QVERIFY(s->fill({0, 0, 0, 255}, {}, QStringLiteral("Remplir")));
        float px[5];
        img::readNative(s->doc().layer(0).pixels, s->doc().color, {5, 5, 1, 1}, px);
        QVERIFY(std::abs(px[0] - 0.1f) < 1e-4f && std::abs(px[2] - 0.3f) < 1e-4f && px[3] > 0.6f);
        s->undo();
        panel->click(0, {});
        // Ton direct : l'encre de la sélection, qui devient la cible (PhotoCraft #27562)
        s->combineSelection(img::Mask::rect(60, 40, {0, 0, 30, 40}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QSettings().remove(QStringLiteral("channels"));
        QTimer::singleShot(0, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("newSpotChannel"));
            QCOMPARE(dlg->findChild<QLineEdit*>(QStringLiteral("channelName"))->text(), QStringLiteral("Ton direct 1"));
            dlg->findChild<QSpinBox*>(QStringLiteral("channelOpacity"))->setValue(30);
            dlg->accept();
        });
        emit panel->newSpotRequested();
        QCOMPARE(s->doc().channels.size(), size_t(1));
        QVERIFY(s->doc().channels[0].spot && s->doc().channels[0].visible && s->alphaTarget() == 0 && img::allColorsShown(s->doc()));
        QCOMPARE(s->doc().channels[0].opacity, 0.3f);
        QTRY_COMPARE(names().last(), QStringLiteral("Ton direct 1"));
        // Peindre du noir dans l'encre en met, du blanc l'enlève
        s->deselect();
        panel->click(5, {});
        QVERIFY(s->spotTarget());
        QVERIFY(s->fill({255, 255, 255, 255}, {}, QStringLiteral("Remplir")));
        QCOMPARE(int(s->doc().channels[0].plane.value(5, 5)), 0);
        s->undo();
        panel->click(0, {});
        // Diviser : un document gris par encre et par couche, l'original fermé
        const int open = w.findChildren<CanvasWidget*>().size();
        QVERIFY(img::canSplit(s->doc()));
        QPointer<CanvasWidget> original = canvas;
        emit panel->splitRequested();
        QTRY_VERIFY(!original);
        QList<CanvasWidget*> grays;
        QStringList titles;
        for (CanvasWidget* c : w.findChildren<CanvasWidget*>())
            if (c->session()->doc().color.format == (img::PixelFormat{img::ColorMode::Grayscale, img::SampleType::U16})) grays << c, titles << c->session()->title();
        QCOMPARE(int(grays.size()), 5);
        QCOMPARE(w.findChildren<CanvasWidget*>().size(), open + 4);
        titles.sort();
        QCOMPARE(titles, (QStringList{QStringLiteral("encres_Cyan"), QStringLiteral("encres_Jaune"), QStringLiteral("encres_Magenta"), QStringLiteral("encres_Noir"), QStringLiteral("encres_Ton direct 1")}));
        QTRY_COMPARE(names(), QStringList{QStringLiteral("Gris")});
        // Fusionner en RVB : les trois premiers, deux choix identiques refusés
        QTimer::singleShot(0, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("mergeChannels"));
            auto* mode = dlg->findChild<QComboBox*>(QStringLiteral("mergeMode"));
            QCOMPARE(mode->count(), 3);
            auto* second = dlg->findChild<QComboBox*>(QStringLiteral("mergeChannel2"));
            auto* ok = dlg->findChild<QPushButton*>();
            second->setCurrentIndex(0);
            QVERIFY(!ok->isEnabled());
            second->setCurrentIndex(1);
            QVERIFY(ok->isEnabled());
            dlg->accept();
        });
        emit panel->mergeRequested();
        QTRY_COMPARE(names(), (QStringList{QStringLiteral("RVB"), QStringLiteral("Rouge"), QStringLiteral("Vert"), QStringLiteral("Bleu")}));
        QCOMPARE(w.findChildren<CanvasWidget*>().size(), open + 4 - 3 + 1);
        for (CanvasWidget* c : w.findChildren<CanvasWidget*>()) c->session()->setUnsaved(false);
        QSettings().remove(QStringLiteral("channels"));
    }

    // Transformation manuelle et masque (règles de PhotoCraft) : un masque délié ciblé se transforme seul ; un masque
    // lié suit les pixels, et avec une sélection sa partie sélectionnée seulement
    void transformMaskTarget()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(100, 100, false);
        Session* s = canvas->session();
        img::Layer* l = s->doc().activeLayer();
        l->pixels.fillRect({10, 10, 20, 10}, {255, 0, 0, 255});
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        s->doc().activeLayer()->mask->pixels.fillRect({10, 10, 10, 10}, {0, 0, 0, 255});
        s->setMaskLinked(false);
        s->setEditingMask(true);
        const int states = s->history().count();
        QVERIFY(s->beginTransform());
        const img::Affine move = img::Affine::translation(40, 50);
        s->endTransform(&move, img::Resample::Bicubic, QString());
        l = s->doc().activeLayer();
        QCOMPARE(img::contentBounds(*l), (img::Rect{10, 10, 20, 10})); // les pixels restent
        QVERIFY(l->mask->value(55, 65) < 3 && l->mask->value(15, 15) > 252);
        QCOMPARE(s->history().count(), states + 1);
        s->undo();
        QVERIFY(s->doc().activeLayer()->mask->value(15, 15) < 3);
        // Avec une sélection : seulement sa partie du masque, et la sélection suit
        s->combineSelection(img::Mask::rect(100, 100, {10, 10, 5, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(s->beginTransform());
        const img::Affine down = img::Affine::translation(0, 50);
        s->endTransform(&down, img::Resample::Bicubic, QString());
        l = s->doc().activeLayer();
        QVERIFY(l->mask->value(12, 65) < 3 && l->mask->value(12, 15) > 252 && l->mask->value(17, 15) < 3);
        QCOMPARE(img::contentBounds(*l), (img::Rect{10, 10, 20, 10}));
        QCOMPARE(s->doc().selection().bounds(), (img::Rect{10, 60, 5, 10}));
        // Masque lié, cible : il suit son calque (Photoshop) ; avec une sélection, sa partie sélectionnée suit les pixels
        s->undo();
        s->setMaskLinked(true);
        s->setEditingMask(false);
        QVERIFY(s->beginTransform());
        s->endTransform(&down, img::Resample::Bicubic, QString());
        l = s->doc().activeLayer();
        QVERIFY(l->mask->value(12, 65) < 3 && l->mask->value(12, 15) > 252);
        QVERIFY(l->mask->value(17, 15) < 3 && l->mask->value(17, 65) > 252);
        QCOMPARE(l->pixelAt(12, 65).a, uint8_t(255));
        QCOMPARE(l->pixelAt(12, 15).a, uint8_t(0));

        // Calque de réglage : Ctrl+T et les rotations transforment son masque (lié ou non)
        s->undo();
        s->deselect();
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
        img::Layer* adj = s->doc().activeLayer();
        QVERIFY(adj->adjustment && adj->mask);
        adj->mask->pixels.fillRect({10, 10, 10, 10}, {0, 0, 0, 255});
        QVERIFY(w.command(QStringLiteral("edit.freeTransform"))->isEnabled());
        QVERIFY(s->beginTransform());
        s->endTransform(&move, img::Resample::Bicubic, QString());
        adj = s->doc().activeLayer();
        QVERIFY(adj->mask->value(55, 65) < 3 && adj->mask->value(15, 15) > 252);
        w.command(QStringLiteral("edit.transform.flipHorizontal"))->trigger();
        QVERIFY(s->doc().activeLayer()->mask->value(55, 65) < 3); // le carré tourne autour de son propre centre
        QVERIFY(!w.command(QStringLiteral("edit.contentAwareScale"))->isEnabled());
    }

    // Une sélection limite la transformation au masque ciblé ; sans elle, un masque lié suit son calque (PhotoCraft #22382)
    void selectedMaskTransform()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(100, 100, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto rect = [&](img::Rect r) { s->combineSelection(img::Mask::rect(100, 100, r), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection")); };
        const auto value = [&](int x, int y) { return int(d.activeLayer()->mask->value(x, y)); };
        const auto move = [&](double dx, double dy) {
            QVERIFY(canvas->beginTransform());
            w.tools().transform.x += dx;
            w.tools().transform.y += dy;
            canvas->commitTransform();
        };
        const auto accept = [&](QAction* a) {
            bool told = false;
            QTimer::singleShot(0, [&] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) told = true, box->accept();
            });
            a->trigger();
            QCoreApplication::processEvents();
            return told;
        };
        QAction* free = w.command(QStringLiteral("edit.freeTransform"));

        // Masque lié ciblé d'un calque de pixels, avec une sélection : le masque seul, et la sélection suit
        d.activeLayer()->pixels.fillRect({10, 10, 20, 10}, {255, 0, 0, 255});
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        d.activeLayer()->mask->pixels.fillRect({10, 10, 10, 10}, {0, 0, 0, 255});
        s->commit(QStringLiteral("Masque"));
        QVERIFY(d.activeLayer()->mask->linked && s->editingMask() && !s->maskTransformTarget());
        rect({10, 10, 10, 10});
        QVERIFY(s->maskTransformTarget());
        QVERIFY(canvas->beginTransform());
        w.tools().transform.y += 40;
        const img::Document shown = s->maskedTransformPreview(img::homographyOf(img::Affine::translation(0, 40)), img::Resample::Bicubic, nullptr);
        QVERIFY(shown.activeLayer()->mask->value(15, 15) > 252 && shown.activeLayer()->mask->value(15, 55) < 3);
        canvas->commitTransform();
        QCOMPARE(img::contentBounds(*d.activeLayer()), (img::Rect{10, 10, 20, 10}));
        QVERIFY(value(15, 55) < 3 && value(15, 15) > 252);
        QCOMPARE(d.selection().bounds(), (img::Rect{10, 50, 10, 10}));
        s->undo();
        // Rien de peint dans la sélection : la boîte est la sélection, et ses pixels visibles recouvrent les autres
        rect({40, 10, 10, 10});
        QVERIFY(canvas->beginTransform());
        QCOMPARE(w.tools().transform.box, QRectF(40, 10, 10, 10));
        w.tools().transform.x -= 30;
        canvas->commitTransform();
        QVERIFY(value(15, 15) > 252);
        s->undo();
        // La boîte entoure la sélection, même plus grande que ce qui est peint
        rect({5, 5, 30, 30});
        QVERIFY(canvas->beginTransform());
        QCOMPARE(w.tools().transform.box, QRectF(5, 5, 30, 30));
        canvas->cancelTransform();
        // Les pixels ciblés : le calque, avec son masque lié
        s->setEditingMask(false);
        QVERIFY(!s->maskTransformTarget());
        s->setEditingMask(true);

        // Un masque vectoriel lié ne retient pas le masque que la sélection limite
        s->addVectorMask(0);
        s->setEditingMask(true);
        QVERIFY(s->maskTransformTarget());

        // Position verrouillée : le masque lié est refusé, le masque délié se transforme
        d.activeLayer()->locks = img::LockPosition;
        QVERIFY(s->maskTransformLocked() && accept(free) && !canvas->isTransforming());
        w.command(QStringLiteral("edit.transform.flipHorizontal"))->trigger();
        QVERIFY(value(15, 15) < 3);
        QVERIFY(!s->beginMoveSelected(false, {255, 255, 255, 255}).isEmpty());
        s->setMaskLinked(false);
        QVERIFY(!s->maskTransformLocked());
        free->trigger();
        QVERIFY(canvas->isTransforming());
        canvas->cancelTransform();
        d.activeLayer()->locks = 0;
        s->deselect();

        // Plusieurs calques choisis : un masque délié garde sa propre boîte, un masque lié part avec eux
        const int masked = d.active();
        s->addLayer();
        d.activeLayer()->pixels.fillRect({50, 50, 10, 10}, {0, 0, 255, 255});
        s->setActiveLayer(masked);
        d.setLayerSelected(masked + 1, true);
        s->setEditingMask(true);
        QVERIFY(d.selectedLayers().size() == 2 && s->maskTransformTarget() && s->transformMembers().empty());
        s->setMaskLinked(true);
        QVERIFY(!s->maskTransformTarget());
        QCOMPARE(s->transformMembers().size(), size_t(2));
    }

    // Calque de réglage : son masque seul, sauf avec un masque vectoriel lié ou d'autres calques (PhotoCraft #22382)
    void adjustmentMaskTransform()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(100, 100, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.activeLayer()->pixels.fillRect({10, 10, 20, 20}, {255, 0, 0, 255});
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
        const int adj = d.active();
        d.layer(adj).mask->pixels.fillRect({10, 10, 20, 20}, {0, 0, 0, 255});
        s->commit(QStringLiteral("Masque"));
        QVERIFY(d.layer(adj).mask->linked && s->maskTransformTarget());
        const auto shift = [&] {
            QVERIFY(canvas->beginTransform());
            w.tools().transform.x += 7;
            canvas->commitTransform();
        };
        const auto pixels = [&] { return img::contentBounds(d.layer(0)); };
        const auto mask = [&] { return img::contentBounds(img::maskAsLayer(*d.layer(adj).mask)); };
        shift();
        QCOMPARE(mask(), (img::Rect{17, 10, 20, 20}));
        QCOMPARE(pixels(), (img::Rect{10, 10, 20, 20}));
        s->undo();
        // Position verrouillée : refusé, aussi sans sélection
        d.layer(adj).locks = img::LockPosition;
        QVERIFY(s->maskTransformLocked() && !s->beginTransform());
        d.layer(adj).locks = 0;
        // Choisi avec un calque de pixels, puis seulement lié à lui : les deux se transforment
        d.setLayerSelected(0, true);
        QVERIFY(!s->maskTransformTarget());
        shift();
        QCOMPARE(pixels(), (img::Rect{17, 10, 20, 20}));
        QCOMPARE(mask(), (img::Rect{17, 10, 20, 20}));
        s->undo();
        s->setActiveLayer(adj);
        d.layer(0).link = d.layer(adj).link = 7;
        QVERIFY(d.selectedLayers().size() == 1 && d.layer(0).link && !s->maskTransformTarget());
        shift();
        QCOMPARE(pixels(), (img::Rect{17, 10, 20, 20}));
        QCOMPARE(mask(), (img::Rect{17, 10, 20, 20}));
        s->undo();
        // Une sélection limite tout de même au masque
        s->combineSelection(img::Mask::rect(100, 100, {10, 10, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(s->maskTransformTarget());
        s->deselect();
        d.layer(0).link = d.layer(adj).link = 0;
        // Avec un masque vectoriel lié, les deux masques restent alignés, à la transformation comme à la symétrie
        QVERIFY(s->addVectorMask(0));
        d.layer(adj).vmask->path = img::rectShape(10, 10, 20, 20);
        s->commit(QStringLiteral("Masque vectoriel"));
        QVERIFY(d.layer(adj).vmask->linked && !s->maskTransformTarget());
        shift();
        QCOMPARE(mask(), (img::Rect{17, 10, 20, 20}));
        QCOMPARE(d.layer(adj).vmask->path.controlBounds()->at(0), 17.);
        QCOMPARE(pixels(), (img::Rect{10, 10, 20, 20}));
        img::LayerMask& moved = *d.layer(adj).mask; // un déplacement entier change la place du masque, pas ses tuiles
        moved.pixels.fillRect(img::Rect{37, 10, 20, 20}.translated(-moved.x, -moved.y), {0, 0, 0, 255}); // 17 à 57 : le centre commun est à 37
        moved.pixels.fillRect(img::Rect{17, 10, 20, 20}.translated(-moved.x, -moved.y), {255, 255, 255, 255});
        s->turnLayer(img::Turn::FlipHorizontal);
        const auto turned = *d.layer(adj).vmask->path.controlBounds();
        QVERIFY(turned[2] - turned[0] == 20 && mask().w == 20);
    }

    // Masques composés : le calque emporte tous ses masques liés ; un masque délié choisi se transforme et se déplace seul
    void composedMaskTransforms()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(200, 200, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto hole = [](img::Rect r, bool linked, img::MaskOp op) {
            img::LayerMask m(255);
            m.pixels.fillRect(r, {0, 0, 0, 255});
            m.linked = linked;
            m.op = op;
            return m;
        };
        d.activeLayer()->pixels.fillRect({10, 10, 60, 60}, {255, 0, 0, 255});
        d.activeLayer()->mask = hole({10, 10, 10, 10}, true, img::MaskOp::Intersect);
        d.activeLayer()->mask->more = {hole({30, 10, 10, 10}, false, img::MaskOp::Intersect), hole({50, 10, 10, 10}, true, img::MaskOp::Exclude)};
        s->commit(QStringLiteral("Masques"));
        const auto frame = [&](int k, int layer = -1) {
            return img::contentBounds(img::maskAsLayer(d.layer(layer < 0 ? d.active() : layer).mask->at(k)));
        };
        const auto pixels = [&] { return img::contentBounds(*d.activeLayer()); };
        const auto check = [&](img::Rect layer, img::Rect a, img::Rect b, img::Rect c) {
            QCOMPARE(pixels(), layer);
            QCOMPARE(frame(0), a);
            QCOMPARE(frame(1), b);
            QCOMPARE(frame(2), c);
        };
        const auto still = [&] { check({10, 10, 60, 60}, {10, 10, 10, 10}, {30, 10, 10, 10}, {50, 10, 10, 10}); };
        s->setEditingMask(false);
        s->moveActiveLayerBy(5, 7);
        s->commitMove(QStringLiteral("Déplacer"));
        check({15, 17, 60, 60}, {15, 17, 10, 10}, {30, 10, 10, 10}, {55, 17, 10, 10});
        s->undo();
        still();
        const img::Affine move = img::Affine::translation(40, 50);
        QVERIFY(s->beginTransform());
        s->endTransform(&move, img::Resample::Bicubic, QString());
        check({50, 60, 60, 60}, {50, 60, 10, 10}, {30, 10, 10, 10}, {90, 60, 10, 10});
        s->undo();
        // Le même déplacement par une homographie
        QVERIFY(s->beginTransform());
        s->endTransformProjective(img::Homography{{1, 0, 40, 0, 1, 50, 0, 0, 1}}, img::Resample::Bicubic, QString());
        check({50, 60, 60, 60}, {50, 60, 10, 10}, {30, 10, 10, 10}, {90, 60, 10, 10});
        s->undo();
        // Le deuxième masque, délié, est choisi
        d.maskChoice = d.activeLayer()->mask->at(1).id;
        s->setEditingMask(true);
        QVERIFY(s->maskTransformTarget());
        QVERIFY(s->beginTransform());
        s->endTransform(&move, img::Resample::Bicubic, QString());
        check({10, 10, 60, 60}, {10, 10, 10, 10}, {70, 60, 10, 10}, {50, 10, 10, 10});
        s->undo();
        s->moveActiveLayerBy(5, 7);
        s->commitMove(QStringLiteral("Déplacer"));
        check({10, 10, 60, 60}, {10, 10, 10, 10}, {35, 17, 10, 10}, {50, 10, 10, 10});
        s->undo();
        still();
        // Avec une sélection, la partie choisie de ce seul masque
        s->combineSelection(img::Mask::rect(200, 200, {30, 10, 5, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        const img::Affine down = img::Affine::translation(0, 100);
        QVERIFY(s->beginTransform());
        s->endTransform(&down, img::Resample::Bicubic, QString());
        QVERIFY(d.activeLayer()->mask->at(1).value(32, 115) < 3 && d.activeLayer()->mask->at(1).value(32, 15) > 252 && d.activeLayer()->mask->at(1).value(37, 15) < 3);
        QCOMPARE(frame(0), (img::Rect{10, 10, 10, 10}));
        QCOMPARE(frame(2), (img::Rect{50, 10, 10, 10}));
        s->undo();
        s->deselect();
        // Calque de réglage : ses masques liés se transforment et se retournent ensemble, autour de leur centre commun
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
        d.activeLayer()->mask = hole({10, 10, 10, 10}, true, img::MaskOp::Intersect);
        d.activeLayer()->mask->more = {hole({40, 10, 20, 10}, true, img::MaskOp::Intersect)};
        s->commit(QStringLiteral("Masques"));
        QVERIFY(!s->maskTransformTarget());
        QVERIFY(s->beginTransform());
        s->endTransform(&move, img::Resample::Bicubic, QString());
        QCOMPARE(frame(0), (img::Rect{50, 60, 10, 10}));
        QCOMPARE(frame(1), (img::Rect{80, 60, 20, 10}));
        s->turnLayer(img::Turn::FlipHorizontal); // cadre commun 50 à 100
        QCOMPARE(frame(0), (img::Rect{90, 60, 10, 10}));
        QCOMPARE(frame(1), (img::Rect{50, 60, 20, 10}));
        QCOMPARE(frame(0, 0), (img::Rect{10, 10, 10, 10}));
    }

    // Outil Déplacement avec une sélection : la partie choisie du masque d'un calque de réglage (PhotoCraft #22085)
    void moveAdjustmentMaskPart()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(100, 80, true);
        Session* s = c->session();
        img::Document& d = s->doc();
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
        d.activeLayer()->mask->pixels.fillRect({10, 10, 20, 20}, {0, 0, 0, 255});
        s->commit(QStringLiteral("Masque"));
        s->combineSelection(img::Mask::rect(100, 80, {10, 10, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        w.command(QStringLiteral("window.panel.contextualTaskBar"))->setChecked(false);
        w.command(QStringLiteral("view.snap"))->setChecked(false);
        c->zoomTo(4, {});
        const auto drag = [&](QPointF from, QPointF to, Qt::KeyboardModifiers mods) {
            const auto at = [&](QPointF p) { return c->fromDoc(p).toPoint(); };
            if (mods & Qt::ControlModifier) QTest::keyPress(c, Qt::Key_Control);
            QTest::mousePress(c, Qt::LeftButton, mods, at(from));
            for (const QPointF p : {QPointF(at((from + to) / 2)), QPointF(at(to))}) {
                QMouseEvent move(QEvent::MouseMove, p, c->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(c, &move);
            }
            QTest::mouseRelease(c, Qt::LeftButton, mods, at(to));
            if (mods & Qt::ControlModifier) QTest::keyRelease(c, Qt::Key_Control);
        };
        const auto value = [&](int x, int y) { return int(d.activeLayer()->mask->value(x, y)); };
        w.setTool(Tool::Move);
        drag({20, 20}, {50, 20}, Qt::AltModifier); // Alt : une copie
        QVERIFY2(value(15, 15) == 0 && value(45, 15) == 0 && value(80, 15) == 255, qPrintable(QStringLiteral("%1 %2 %3").arg(value(15, 15)).arg(value(45, 15)).arg(value(80, 15))));
        QCOMPARE(d.selection().bounds(), (img::Rect{40, 10, 20, 20}));
        w.setTool(Tool::RectMarquee); // Ctrl y donne l'outil Déplacement
        drag({50, 20}, {50, 45}, Qt::ControlModifier); // la partie quitte sa place
        QVERIFY(value(45, 40) == 0);
        QCOMPARE(d.selection().bounds(), (img::Rect{40, 35, 20, 20}));
    }

    void layerMasks()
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
        const auto drag = [&](QPoint from, QPoint to, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, to);
        };
        const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
        const auto enabled = [&](const char* id) { return w.command(QLatin1String(id))->isEnabled(); };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const auto pixel = [&](int x, int y) { return s->render().pixelColor(x, y); };
        const auto mask = [&]() -> const img::LayerMask* {
            const img::Layer* l = s->doc().activeLayer();
            return l && l->mask ? &*l->mask : nullptr;
        };
        const QColor white(255, 255, 255), red(255, 0, 0);

        // Calque 1 entièrement rouge
        QVERIFY(s->fill({255, 0, 0, 255}, {}, QStringLiteral("Remplir")));
        QVERIFY(enabled("layer.layerMask.revealAll") && enabled("layer.layerMask.hideAll"));
        QVERIFY(!enabled("layer.layerMask.revealSelection") && !enabled("layer.layerMask.delete") && !enabled("layer.layerMask.apply"));

        // Faire apparaître la sélection : le masque prend la sélection, qui disparaît ; il devient la cible
        w.setTool(Tool::RectMarquee);
        drag(at(0, 0), at(100, 100));
        QVERIFY(enabled("layer.layerMask.revealSelection"));
        run("layer.layerMask.revealSelection");
        QVERIFY(mask() && s->editingMask() && !s->doc().hasSelection());
        QCOMPARE(label(), QStringLiteral("Ajouter un masque de fusion"));
        QCOMPARE(pixel(50, 50), red);
        QCOMPARE(pixel(200, 200), white);
        QVERIFY(!enabled("layer.layerMask.revealAll") && enabled("layer.layerMask.delete"));
        QTabWidget* tabs = w.findChild<QTabWidget*>();
        QVERIFY(tabs->tabText(tabs->currentIndex()).contains(QStringLiteral("(Calque 1, Masque de fusion/8)")));

        // Pinceau noir sur le masque : le calque disparaît sous le trait ; la gomme peint l'arrière-plan (blanc)
        w.tools().foreground = Qt::black;
        w.tools().background = Qt::white;
        w.tools().brush.size = 20;
        w.tools().brush.hardness = 1;
        w.tools().eraser.size = 20;
        w.tools().eraser.hardness = 1;
        w.setTool(Tool::Brush);
        drag(at(50, 50), at(51, 50));
        QCOMPARE(pixel(50, 50), white);
        QCOMPARE(pixel(20, 20), red);
        QVERIFY(s->doc().activeLayer()->pixelAt(50, 50).a == 255); // les pixels du calque sont intacts
        w.setTool(Tool::Eraser);
        drag(at(50, 50), at(51, 50));
        QCOMPARE(pixel(50, 50), red);
        // Dégradé sur le masque : du noir à gauche au blanc à droite
        w.setTool(Tool::Gradient);
        drag(at(0, 200), at(400, 200));
        QCOMPARE(label(), QStringLiteral("Dessiner un dégradé sur le masque"));
        QVERIFY(pixel(5, 150).green() >= 240);  // presque caché : le blanc du fond (le dégradé est « simulé »)
        QVERIFY(pixel(395, 150).green() <= 15); // presque visible : le rouge
        s->undo();

        // Vignettes du panneau Calques : clic sur celle du calque, puis sur celle du masque
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 2);
        const QRect row = list->visualItemRect(list->item(0));
        const QPoint layerThumb(row.left() + 58, row.center().y()), maskThumb(layerThumb.x() + 56, row.center().y()), link(layerThumb.x() + 28, row.center().y());
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, layerThumb);
        QTRY_VERIFY(!s->editingMask());
        QVERIFY(tabs->tabText(tabs->currentIndex()).contains(QStringLiteral("(Calque 1, RVB/8)")));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, maskThumb);
        QTRY_VERIFY(s->editingMask());
        // Maj + clic : masque désactivé, le calque s'affiche en entier ; le menu propose de le réactiver
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::ShiftModifier, maskThumb);
        QTRY_VERIFY(!mask()->enabled);
        QCOMPARE(pixel(200, 200), red);
        QCOMPARE(w.command(QStringLiteral("layer.layerMask.enabled"))->text(), QStringLiteral("Activer"));
        run("layer.layerMask.enabled");
        QVERIFY(mask()->enabled);
        QCOMPARE(pixel(200, 200), white);
        // Clic entre les vignettes : masque délié ; l'outil Déplacement bouge alors la cible seule
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, link);
        QTRY_VERIFY(!mask()->linked);
        QCOMPARE(w.command(QStringLiteral("layer.layerMask.linked"))->text(), QStringLiteral("Lier"));
        w.setTool(Tool::Move);
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
        QCOMPARE(mask()->x, 10);
        QCOMPARE(s->doc().activeLayer()->x, 0);
        QCOMPARE(pixel(105, 50), red);
        s->undo();
        QCOMPARE(mask()->x, 0);
        run("layer.layerMask.linked");
        QVERIFY(mask()->linked);

        // Ctrl + clic sur la vignette du masque : la sélection devient le masque
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::ControlModifier, maskThumb);
        QTRY_VERIFY(s->doc().hasSelection());
        QCOMPARE(toQRect(s->doc().selection().bounds()), QRect(0, 0, 100, 100));
        s->deselect();

        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/masque.png"));
        }

        // Appliquer : le masque disparaît, les pixels cachés sont supprimés ; Supprimer : tout réapparaît
        run("layer.layerMask.apply");
        QVERIFY(!mask() && !s->editingMask());
        QCOMPARE(pixel(200, 200), white);
        QCOMPARE(s->doc().activeLayer()->pixelAt(200, 200).a, uint8_t(0));
        s->undo();
        QVERIFY(mask());
        run("layer.layerMask.delete");
        QVERIFY(!mask());
        QCOMPARE(pixel(200, 200), red);
        QCOMPARE(label(), QStringLiteral("Supprimer le masque de fusion"));
        s->undo();

        // Bouton du bas du panneau : sans sélection, un masque qui laisse tout voir ; Alt : qui cache tout
        run("layer.layerMask.delete");
        QToolButton* addMask = nullptr;
        const auto offered = [&] { // sur un calque masqué, il propose un masque vectoriel (PhotoCraft #2075)
            for (QToolButton* b : w.findChild<LayersPanel*>()->findChildren<QToolButton*>())
                if (b->toolTip() == QStringLiteral("Ajouter un masque de fusion")) addMask = b;
            return addMask != nullptr;
        };
        QTRY_VERIFY(offered());
        QVERIFY(addMask->isEnabled());
        addMask->click();
        QVERIFY(mask() && mask()->outside() == 255);
        QCOMPARE(pixel(200, 200), red);

        // Calque › Masque de fusion › Masquer la sélection, Tout masquer
        run("layer.layerMask.delete");
        run("layer.layerMask.hideAll");
        QCOMPARE(pixel(200, 200), white);
        run("layer.layerMask.delete");
        w.setTool(Tool::RectMarquee);
        drag(at(0, 0), at(100, 100));
        run("layer.layerMask.hideSelection");
        QCOMPARE(pixel(50, 50), white);
        QCOMPARE(pixel(200, 200), red);

        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }


    // Le verrou garde la hiérarchie des plans sans interdire de déplacer ou peindre le calque.
    void artboardProperties()
    {
        using Background = img::Artboard::Background;
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(600, 400, false);
        auto* s = c->session();
        auto& d = s->doc();
        auto* p = w.propertiesPanel();
        img::Layer child, first, last;
        child.depth = 1;
        child.pixels.fillRect({60, 75, 12, 8}, {125, 0, 0, 255});
        first.group = last.group = true;
        first.artboard = img::Artboard{{50, 60, 120, 80}, Background::Black};
        last.artboard = img::Artboard{{300, 60, 120, 80}, Background::White};
        d.restore({child, first, last}, 1, {});
        s->commit(QStringLiteral("Plans"));
        emit s->layersChanged();
        w.setTool(Tool::Artboard);
        QTRY_COMPARE(p->kind(), QStringLiteral("Plan de travail"));
        const auto field = [p](const char* name) { return p->field(QString::fromLatin1(name)); };
        const auto set = [&](const char* name, int value) {
            auto* f = field(name);
            QVERIFY(f && f->isEnabled());
            f->setValue(value);
            emit f->editingFinished();
        };
        QVERIFY(field("artboardWidth") && field("artboardY"));
        QCOMPARE(field("artboardWidth")->value(), 120);
        QCOMPARE(field("artboardY")->value(), 60);
        const int before = s->history().index();
        set("artboardWidth", 172);
        QCOMPARE(d.layer(1).artboard->rect, (img::Rect{50, 60, 172, 80}));
        QCOMPARE(d.layer(0).pixelAt(60, 75).r, 125);
        QCOMPARE(s->history().index(), before + 1);
        set("artboardX", 80);
        QCOMPARE(d.layer(1).artboard->rect.x, 80);
        QCOMPARE(d.layer(0).pixelAt(90, 75).r, 125);
        set("artboardY", -10);
        QCOMPARE(d.height(), 410);
        QCOMPARE(d.layer(1).artboard->rect.y, 0);
        QCOMPARE(d.layer(0).pixelAt(90, 15).r, 125);
        QCOMPARE(d.layer(2).artboard->rect.y, 70);
        s->undo();
        s->undo();
        s->undo();
        QCOMPARE(d.layer(1).artboard, first.artboard);
        auto* presets = p->findChild<QComboBox*>(QStringLiteral("propertiesArtboardPreset"));
        QVERIFY(presets);
        const int android = presets->findText(QStringLiteral("Android 1080p"));
        QVERIFY(android > 0);
        emit presets->activated(android);
        QCOMPARE(d.layer(1).artboard->rect, (img::Rect{50, 60, 360, 640}));
        QCOMPARE(d.height(), 700);
        QCOMPARE(field("artboardHeight")->value(), 640);
        // Le nom choisi reste quand la taille change ; une taille saisie n'en donne pas (PhotoCraft #31352)
        QCOMPARE(d.layer(1).artboard->preset, std::string("Android 1080p"));
        set("artboardWidth", 400);
        QCOMPARE(d.layer(1).artboard->rect.w, 400);
        QCOMPARE(d.layer(1).artboard->preset, std::string("Android 1080p"));
        s->undo();
        s->undo();
        QCOMPARE(d.layer(1).artboard->preset, std::string());
        // La barre d'options agit sur la sélection. Propriétés vise seulement le plan actif.
        d.setLayerSelected(2, true);
        emit s->layersChanged();
        auto* bg = p->findChild<QComboBox*>(QStringLiteral("propertiesArtboardBackground"));
        QVERIFY(bg);
        QCOMPARE(bg->currentIndex(), int(Background::Black));
        emit bg->activated(int(Background::Transparent));
        QCOMPARE(d.layer(1).artboard->background, Background::Transparent);
        QCOMPARE(d.layer(2).artboard->background, Background::White);
        auto* color = p->findChild<QToolButton*>(QStringLiteral("propertiesArtboardColor"));
        QVERIFY(color);
        QTimer::singleShot(0, [] {
            auto* picker = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
            QVERIFY(picker);
            picker->setColor(QColor(12, 34, 56));
            picker->accept();
        });
        color->click();
        QCOMPARE(d.layer(1).artboard->fill(), (img::Rgba8{12, 34, 56, 255}));
        QCOMPARE(d.layer(2).artboard->background, Background::White);
        QCOMPARE(w.tools().artboard.next.background, Background::White);
        QCOMPARE(s->history().index(), before + 2);
        s->undo();
        s->undo();
        d.layer(1).locks = img::LockPosition;
        emit s->layersChanged();
        QVERIFY(!field("artboardX")->isEnabled());
        s->setActiveLayer(0);
        QCOMPARE(p->kind(), QStringLiteral("Calque de pixels"));
        QVERIFY(!field("artboardX"));
    }

    // Le lissage d'un nouveau texte est celui du dernier calque de texte actif (PhotoCraft #28616)
    void newTextTakesLastAntialias()
    {
        using AA = img::TextContent::AntiAlias;
        MainWindow w;
        w.resize(1350, 820);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(400, 300, false);
        auto* s = c->session();
        w.tools().textDefault.antialias = AA::Sharp;
        const auto put = [&](AA aa, bool box) {
            img::TextContent t;
            t.text = "Texte";
            t.antialias = aa;
            t.m = {1, 0, 0, 1, 20, 60};
            t.box = box;
            t.boxW = 100, t.boxH = 40;
            const int i = s->newTextLayer(t);
            s->commit(QStringLiteral("Texte"));
            return i;
        };
        const int first = put(AA::Crisp, false);
        w.setTool(Tool::Move);
        s->setActiveLayer(first);
        QCOMPARE(w.tools().textDefault.antialias, AA::Crisp);
        // Le choix tient tant que le calque suivi ne change pas ; un cadre de texte ne compte pas
        s->setActiveLayer(0);
        w.tools().textDefault.antialias = AA::Strong;
        const int framed = put(AA::Smooth, true);
        s->setActiveLayer(framed);
        QCOMPARE(w.tools().textDefault.antialias, AA::Strong);
        s->setActiveLayer(first + 1); // le cadre s'est posé dessous
        QCOMPARE(w.tools().textDefault.antialias, AA::Crisp);
        // Le texte tapé ensuite le prend
        s->setActiveLayer(0);
        w.setTool(Tool::Type);
        QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({200, 200}).toPoint());
        QVERIFY(c->isEditingText());
        QTest::keyClicks(c, QStringLiteral("Neuf"));
        QTest::keyClick(c, Qt::Key_Return, Qt::ControlModifier);
        QVERIFY(s->doc().activeLayer()->text);
        QCOMPARE(s->doc().activeLayer()->text->antialias, AA::Crisp);
    }

    // Un nouveau texte annulé laisse à l'outil son lissage : le calque de texte d'avant n'a pas été choisi (PhotoCraft #28616)
    void cancelledTextKeepsAntialias()
    {
        using AA = img::TextContent::AntiAlias;
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(640, 360, true);
        QTRY_VERIFY(c->width() > 50);
        Session* s = c->session();
        const auto text = [&](const char* letters, double y) {
            img::TextContent t;
            t.text = letters;
            t.size = 30;
            t.m = {1, 0, 0, 1, 40, y};
            const int k = s->newTextLayer(t);
            s->commitText(QStringLiteral("Texte"));
            return k;
        };
        const int first = text("Un", 60);
        w.setTool(Tool::Type);
        s->setActiveLayer(first);
        QApplication::processEvents();
        const AA own = s->doc().layer(first).text->antialias;
        QCOMPARE(w.tools().textDefault.antialias, own);
        const AA picked = own == AA::Strong ? AA::Crisp : AA::Strong;
        for (const bool empty : {false, true}) {
            w.tools().textDefault.antialias = picked;
            QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({300, 300}).toPoint());
            QVERIFY(c->isEditingText());
            QCOMPARE(s->doc().activeLayer()->text->antialias, picked);
            if (empty) {
                QTest::keyClick(c, Qt::Key_Backspace);
                c->commitText();
            } else c->cancelText();
            QApplication::processEvents();
            QVERIFY(!c->isEditingText() && s->doc().activeLayer()->text);
            QCOMPARE(w.tools().textDefault.antialias, picked);
        }
        // Un calque choisi pendant la frappe donne le sien
        QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({300, 300}).toPoint());
        QTest::keyClicks(c, QStringLiteral("a"));
        c->commitText();
        s->setActiveLayer(0);
        QApplication::processEvents();
        for (int k = 0; k < s->doc().layerCount(); ++k)
            if (s->doc().layer(k).text && s->doc().layer(k).text->text == "Un") s->setActiveLayer(k);
        QApplication::processEvents();
        QCOMPARE(w.tools().textDefault.antialias, own);
        s->setUnsaved(false);
        s->markSaved(QStringLiteral("/tmp/lissage.imagine"));
    }

    // Couleurs indexées et Bitmap : le texte validé se peint dans l'image, ses lettres sont choisies, et l'outil passe à
    // Aucun lissage (PhotoCraft #12041, #17918, #28617)
    void typeInFlatModes()
    {
        for (const img::ColorMode mode : {img::ColorMode::Indexed, img::ColorMode::Bitmap}) {
            MainWindow w;
            w.resize(1350, 820);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            auto* c = w.newDocument(300, 200, false);
            auto* s = c->session();
            img::Document& d = s->doc();
            d.activeLayer()->pixels.fillRect(d.bounds(), {255, 255, 255, 255});
            if (mode == img::ColorMode::Indexed) {
                d.activeLayer()->pixels.fillRect({0, 0, 20, 20}, {200, 10, 10, 255});
                QVERIFY(img::convertToIndexed(d, img::IndexedOptions{}, "Index", "Fond"));
            } else {
                QVERIFY(img::convertMode(d, img::ColorMode::Grayscale, false, "Fond"));
                img::convertToBitmap(d, img::BitmapScreen{}, "Fond");
            }
            s->commit(QStringLiteral("Mode"));
            emit s->layersChanged();
            QCOMPARE(d.layerCount(), 1);
            w.tools().foreground = QColor(190, 0, 0);
            w.tools().textDefault.antialias = img::TextContent::AntiAlias::Sharp;
            w.tools().textDefault.size = 60;
            w.setTool(Tool::Type);
            const int steps = s->history().index();
            QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({60, 120}).toPoint());
            QTest::keyClicks(c, QStringLiteral("HH"));
            QCOMPARE(w.tools().textDefault.antialias, img::TextContent::AntiAlias::Sharp);
            QTest::keyClick(c, Qt::Key_Return, Qt::ControlModifier);
            QVERIFY(!c->isEditingText());
            QCOMPARE(d.layerCount(), 1);
            QVERIFY(!d.layer(0).text && d.hasSelection());
            QCOMPARE(s->history().index(), steps + 1);
            QCOMPARE(QString::fromStdString(s->history().label(steps + 1)), QStringLiteral("Calque de texte"));
            QCOMPARE(w.tools().textDefault.antialias, img::TextContent::AntiAlias::None);
            int painted = 0;
            const QImage shown = s->render();
            const img::Rgba8 ink = mode == img::ColorMode::Indexed ? img::Rgba8{200, 10, 10, 255} : img::Rgba8{0, 0, 0, 255};
            for (int y = 60; y < 130; ++y)
                for (int x = 50; x < 200; ++x) {
                    const int covered = d.selection().at(x, y);
                    QVERIFY(covered == 0 || covered == 255);
                    const QColor p = shown.pixelColor(x, y);
                    if (covered) ++painted;
                    QCOMPARE(p.red(), covered ? ink.r : 255);
                    QCOMPARE(p.green(), covered ? ink.g : 255);
                }
            QVERIFY(painted > 200);
            s->undo();
            QVERIFY(!d.hasSelection() && d.layerCount() == 1);
        }
    }

    void recordPaintedType_data()
    {
        QTest::addColumn<bool>("bitmap");
        QTest::addColumn<bool>("mixed");
        QTest::newRow("indexees") << false << false;
        QTest::newRow("indexees-deux-corps") << false << true;
        QTest::newRow("bitmap") << true << false;
        QTest::newRow("bitmap-deux-corps") << true << true;
    }

    // L'action garde le texte de point avant que l'outil le peigne. L'étape .atn se rejoue selon le mode de la cible.
    void recordPaintedType()
    {
        QFETCH(bool, bitmap);
        QFETCH(bool, mixed);
        MainWindow w;
        w.resize(1350, 820);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(240, 120, false);
        auto* s = c->session();
        auto& d = s->doc();
        d.activeLayer()->pixels.fillRect(d.bounds(), {255, 255, 255, 255});
        d.activeLayer()->pixels.fillRect({0, 0, 5, 5}, {0, 0, 0, 255});
        if (bitmap) {
            QVERIFY(img::convertMode(d, img::ColorMode::Grayscale, false, "Fond"));
            img::convertToBitmap(d, img::BitmapScreen{}, "Fond");
        } else QVERIFY(img::convertToIndexed(d, img::IndexedOptions{}, "Index", "Fond"));
        s->commit(QStringLiteral("Mode"));
        emit s->layersChanged();
        w.setTool(Tool::Type);
        auto* panel = w.actionsPanel();
        const auto saved = panel->sets();
        const auto restore = qScopeGuard([&] { panel->stop(); panel->setSets(saved); });
        panel->setSets({img::ActionSet{"Test", {img::Action{.name = "Texte peint"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        QVERIFY(panel->recording());
        const int before = s->history().index();
        // Valider seulement des espaces ne crée ni peinture, ni sélection, ni étape.
        w.tools().textDefault.antialias = img::TextContent::AntiAlias::Sharp;
        QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({40, 80}).toPoint());
        QTest::keyClicks(c, QStringLiteral("   "));
        QVERIFY(c->isEditingText());
        c->commitText();
        QVERIFY(!d.hasSelection() && d.layerCount() == 1 && !d.layer(0).text);
        QCOMPARE(s->history().index(), before);
        QVERIFY(panel->sets()[0].actions[0].steps.empty());
        QCOMPARE(w.tools().textDefault.antialias, img::TextContent::AntiAlias::Sharp);
        QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({40, 80}).toPoint());
        QTest::keyClicks(c, QStringLiteral("HH"));
        QVERIFY(c->isEditingText());
        c->editText([mixed](img::TextContent& t, size_t, size_t) {
            img::TextContent text;
            text.text = t.text;
            text.m = t.m;
            text.size = 40;
            if (mixed) text.restyle(1, 2, [](img::CharStyle& style) { style.size = 25; });
            t = std::move(text);
        });
        const auto at = d.activeLayer()->text->m;
        c->commitText();
        panel->stop();
        QCOMPARE(s->history().index(), before + 1);
        QVERIFY(d.hasSelection() && d.layerCount() == 1 && !d.layer(0).text);
        const img::Mask letters = d.selection();
        const QImage painted = s->render();
        const auto& steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(steps.size(), size_t(1));
        const auto op = img::atn::op(steps.front().values);
        QVERIFY(op);
        QCOMPARE(op->kind, mixed ? img::atn::Op::Kind::AddText : img::atn::Op::Kind::NewText);

        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("texte.atn"));
        QVERIFY(panel->saveActions(path, 0));
        QVERIFY(panel->loadActions(path, true));
        panel->askContinue = [](const QString&) { return false; };
        s->undo();
        QVERIFY(!d.hasSelection() && painted != s->render());
        w.tools().textDefault.antialias = img::TextContent::AntiAlias::Sharp;
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(s->history().index(), before + 1);
        QVERIFY(d.layerCount() == 1 && !d.layer(0).text && d.hasSelection() && d.selection() == letters);
        QCOMPARE(s->render(), painted);
        QCOMPARE(w.tools().textDefault.antialias, img::TextContent::AntiAlias::None);
        s->undo();
        QVERIFY(!d.hasSelection());

        // Hors de la sélection initiale, les lettres sont sélectionnées sans peindre un seul pixel.
        const img::Mask corner = img::Mask::rect(d.width(), d.height(), {0, 0, 5, 5});
        s->selectMask(corner, QStringLiteral("Coin"));
        const QImage original = s->render();
        const int selected = s->history().index();
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(s->history().index(), selected + 1);
        QVERIFY(d.selection() == letters);
        QCOMPARE(s->render(), original);
        s->undo();
        QCOMPARE(s->history().index(), selected);
        QVERIFY(d.selection() == corner);
        QCOMPARE(s->render(), original);

        // Une sélection partielle ne peut pas produire de gris intermédiaire.
        for (const int coverage : {127, 128}) {
            std::vector<uint8_t> bytes(size_t(d.width() * d.height()), static_cast<uint8_t>(coverage));
            const auto mask = img::Mask::fromBytes(d.width(), d.height(), bytes.data(), d.width());
            s->selectMask(mask, QStringLiteral("Seuil"));
            QVERIFY(panel->playAction(0, 0));
            QVERIFY(d.selection() == letters);
            QCOMPARE(s->render(), coverage == 127 ? original : painted);
            s->undo();
            QVERIFY(d.selection() == mask);
            QCOMPARE(s->render(), original);
        }

        // Même au rejeu, la barre d'état explique pourquoi seule la sélection a été créée.
        d.layer(0).visible = false;
        QSignalSpy told(s, &Session::refused);
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(told.size(), 1);
        QVERIFY(told.front().front().toString().contains(QStringLiteral("sélectionné")));
        QVERIFY(d.hasSelection() && !d.layer(0).visible);
        d.layer(0).visible = true;
        QCOMPARE(s->render(), original);

        // En RVB, la même étape reste éditable et suit les dimensions du document.
        auto* rgb = w.newDocument(480, 240, false)->session();
        QVERIFY(panel->playAction(0, 0));
        const auto& text = rgb->doc().activeLayer()->text;
        QVERIFY(text && text->text == "HH");
        QCOMPARE(text->m[4], at[4] * 2);
        QCOMPARE(text->m[5], at[5] * 2);
        QCOMPARE(text->styleAt(1).size, mixed ? 25.f : 40.f);
    }

    // Une forme dont le premier contour est joint prend quand même l'opération de l'appui (PhotoCraft #13469)
    void joinedCustomShapeKeepsOp()
    {
        MainWindow w;
        w.resize(1350, 820);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(200, 150, false);
        auto* s = c->session();
        s->newShapeLayer(img::livePath(img::liveRect(20, 20, 100, 100, {})), {230, 20, 10, 255}, QStringLiteral("Rectangle"));
        img::Path pair = img::livePath(img::liveRect(0, 0, 40, 40, {}));
        pair.subpaths.push_back(img::livePath(img::liveRect(60, 0, 40, 40, {})).subpaths[0]);
        pair.subpaths[0].op = img::PathOp::Join;
        w.setTool(Tool::CustomShape);
        w.tools().shape.mode = ToolState::ShapeMode::Shape;
        w.tools().shape.custom = img::ShapePreset{"Paire", pair};
        const auto at = [&](QPointF p) { return c->fromDoc(p).toPoint(); };
        QTest::mousePress(c, Qt::LeftButton, Qt::AltModifier, at({40, 40}));
        QTest::mouseMove(c, at({80, 70}));
        QTest::mouseMove(c, at({100, 80}));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at({100, 80}));
        const auto& subs = s->doc().activeLayer()->vmask->path.subpaths;
        QCOMPARE(subs.size(), size_t(3));
        QVERIFY(subs[1].op == img::PathOp::Subtract && subs[2].op == img::PathOp::Join);
    }

    // Sélection de tracé : « Aligner les bords » pose les bords sur des pixels entiers, sauf l'axe verrouillé, la diagonale,
    // une copie et un composant seul (PhotoCraft #13279)
    void pathSelectionAlignEdges()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(300, 200, false);
        Session* s = c->session();
        c->zoomTo(1.0, c->rect().center());
        auto extras = c->extras();
        extras.snap = false;
        c->setExtras(extras);
        w.setTool(Tool::PathSelection);
        const auto box = [&](const char* name) {
            auto* page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
            return page->findChild<QCheckBox*>(QLatin1String(name));
        };
        QVERIFY(box("shapeAlignEdges") && !box("shapeAlignEdges")->isEnabled());
        const auto put = [&](bool aligned, bool two = false) {
            img::Layer l;
            l.shape = true;
            l.alignEdges = aligned;
            l.fill = std::make_shared<const img::FillContent>();
            l.vmask = img::VectorMask{};
            l.vmask->path = img::livePath(img::liveRect(10.3, 10.6, 60, 40, {}));
            if (two) l.vmask->path.subpaths.push_back(img::livePath(img::liveRect(110.3, 10.6, 60, 40, {})).subpaths[0]);
            s->doc().restore({l}, 0, {});
            s->commit(QStringLiteral("Forme"));
            emit s->layersChanged();
            QApplication::processEvents();
        };
        const auto drag = [&](QPoint by, Qt::KeyboardModifiers press = {}, Qt::KeyboardModifiers during = {}) {
            const QPoint from = c->fromDoc(QPointF(30, 30)).toPoint();
            const auto move = [&](QPoint p, Qt::KeyboardModifiers mods) {
                QMouseEvent e(QEvent::MouseMove, QPointF(p), QPointF(c->mapToGlobal(p)), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(c, &e);
            };
            QTest::mousePress(c, Qt::LeftButton, press, from);
            move(from + by * 3 + QPoint(9, 9), press | during);
            move(from + by, press | during);
            QTest::mouseRelease(c, Qt::LeftButton, press | during, from + by);
        };
        const auto edge = [&](size_t sub = 0) {
            const auto b = img::subpathBounds(s->doc().layer(0).vmask->path.subpaths[sub]);
            return QPointF(b[0], b[1]);
        };
        const auto near = [&](QPointF a, QPointF b) { return std::abs(a.x() - b.x()) < 1e-6 && std::abs(a.y() - b.y()) < 1e-6; };
        put(false);
        QVERIFY(box("shapeAlignEdges")->isEnabled() && !box("shapeAlignEdges")->isChecked());
        drag({3, 7});
        QVERIFY(near(edge(), {13.3, 17.6}));
        put(true);
        QVERIFY(box("shapeAlignEdges")->isChecked());
        drag({3, 7});
        QVERIFY(near(edge(), {13, 18}));
        // Maj pendant le glisser d'un composant déjà choisi : l'axe verrouillé ne bouge pas, la diagonale garde sa course
        const auto choose = [&] { QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc(QPointF(30, 30)).toPoint()); };
        put(true);
        choose();
        drag({5, 1}, {}, Qt::ShiftModifier);
        QVERIFY(near(edge(), {15, 10.6}));
        put(true);
        choose();
        drag({6, 6}, {}, Qt::ShiftModifier);
        QVERIFY(near(edge(), {16.3, 16.6}));
        // Une copie et un composant seul gardent la course du pointeur
        put(true);
        drag({3, 7}, Qt::AltModifier);
        QCOMPARE(s->doc().layer(0).vmask->path.subpaths.size(), size_t(2));
        QVERIFY(near(edge(), {10.3, 10.6}) && near(edge(1), {13.3, 17.6}));
        put(true, true);
        drag({3, 7});
        QVERIFY(near(edge(), {13.3, 17.6}) && near(edge(1), {110.3, 10.6}));
        // Revenu à son départ : aucun état
        put(false);
        const int steps = s->history().index();
        drag({0, 0});
        QCOMPARE(s->history().index(), steps);
        // Tracé de travail visé : grisée
        s->doc().paths.push_back({"Tracé de travail", img::livePath(img::liveRect(20, 20, 30, 30, {})), true});
        s->setActivePath(0);
        QApplication::processEvents();
        QVERIFY(!box("shapeAlignEdges")->isEnabled());
        // Engrenage : les options de tracé des plumes ; « Contraindre » se garde, Réinitialiser l'outil l'efface
        auto* page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
        auto* gear = page->findChild<QToolButton*>(QStringLiteral("pathOptionsGear"));
        QVERIFY(gear && gear->isEnabled() && gear->menu());
        auto* thickness = gear->menu()->findChild<QDoubleSpinBox*>(QStringLiteral("pathThickness"));
        QVERIFY(thickness);
        thickness->setValue(3);
        QCOMPARE(w.tools().pathThickness, 3.0);
        QVERIFY(box("pathConstrainDragging") && box("pathConstrainDragging")->isEnabled() && !box("pathConstrainDragging")->isChecked());
        box("pathConstrainDragging")->click();
        QVERIFY(w.tools().constrainPathDragging);
        w.findChild<OptionsBar*>()->resetTools(false);
        QVERIFY(!w.tools().constrainPathDragging && !box("pathConstrainDragging")->isChecked());
    }

    // Cadre et pastilles de rayon des formes sur l'image (PhotoCraft shape_controls)
    void shapeBoxAndCorners()
    {
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(600, 400, false);
        Session* s = c->session();
        c->zoomTo(1.0, c->rect().center());
        auto extras = c->extras();
        extras.snap = false;
        c->setExtras(extras);
        const auto at = [&](QPointF p) { return c->fromDoc(p).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}, bool release = true) {
            QTest::mouseMove(c, at(a));
            QTest::mousePress(c, Qt::LeftButton, mods, at(a));
            const QPoint mid = (at(a) + at(b)) / 2;
            for (const QPoint p : {mid, at(b)}) {
                QMouseEvent move(QEvent::MouseMove, QPointF(p), QPointF(c->mapToGlobal(p)), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(c, &move);
            }
            if (release) QTest::mouseRelease(c, Qt::LeftButton, mods, at(b));
        };
        const auto live = [&] { return img::liveShape(*s->doc().activeLayer()->vmask); };
        const auto put = [&](const img::LiveShape& shape) {
            img::Layer l;
            l.name = "Forme";
            l.shape = true;
            l.fill = std::make_shared<const img::FillContent>();
            l.vmask = img::VectorMask{};
            img::setLiveShape(*l.vmask, shape);
            s->doc().restore({l}, 0, {});
            s->commit(QStringLiteral("Forme"));
            emit s->layersChanged();
            QApplication::processEvents();
        };
        put(img::liveRect(100, 100, 200, 100, {}));
        w.setTool(Tool::PathSelection);
        const int steps = s->history().index();
        // Un clic sur une poignée ne change rien ; un côté étire un axe, en un état
        QTest::mouseClick(c, Qt::LeftButton, {}, at({300, 150}));
        QCOMPARE(s->history().index(), steps);
        drag({300, 150}, {400, 170});
        QVERIFY(live() && live()->rect == (std::array<double, 4>{100, 100, 300, 100}));
        QCOMPARE(s->history().index(), steps + 1);
        QCOMPARE(QString::fromStdString(s->history().label(steps + 1)), QStringLiteral("Transformer le tracé"));
        s->undo();
        // Le coin suit le pointeur ; Maj garde les proportions (PhotoCraft #33299)
        drag({300, 200}, {400, 220});
        QVERIFY(live() && std::abs(live()->rect[2] - 300) < 1e-6 && std::abs(live()->rect[3] - 120) < 1e-6);
        s->undo();
        drag({300, 200}, {400, 250}, Qt::ShiftModifier);
        QVERIFY(live() && std::abs(live()->rect[2] - 300) < 1e-6 && std::abs(live()->rect[3] - 150) < 1e-6);
        s->undo();
        drag({300, 200}, {400, 220}, Qt::ShiftModifier);
        QVERIFY(live() && std::abs(live()->rect[2] - 2 * live()->rect[3]) < 1e-6);
        s->undo();
        drag({300, 200}, {320, 230}, Qt::AltModifier); // autour du centre
        QVERIFY(live() && std::abs(live()->rect[0] - 80) < 1e-6 && std::abs(live()->rect[1] - 70) < 1e-6 && std::abs(live()->rect[2] - 240) < 1e-6);
        s->undo();
        drag({300, 150}, {320, 150}, Qt::AltModifier); // autour du centre
        QVERIFY(live() && live()->rect == (std::array<double, 4>{80, 100, 240, 100}));
        s->undo();
        // Un composant ajouté par un outil de forme a seul le cadre, jusqu'à un autre calque (PhotoCraft #34018)
        {
            w.setTool(Tool::EllipseShape);
            drag({150, 230}, {200, 260}, Qt::ShiftModifier);
            const auto path = [&] { return s->doc().activeLayer()->vmask->path; };
            QCOMPARE(path().subpaths.size(), size_t(2));
            const img::Path was = path();
            const auto box = [](const img::Path& p, size_t k) { return *img::Path{{p.subpaths[k]}, p.rule}.controlBounds(); };
            const auto [x0, y0, x1, y1] = box(was, 1);
            const int added = s->history().index();
            drag({x1, (y0 + y1) / 2}, {x1 + 40, (y0 + y1) / 2});
            QCOMPARE(s->history().index(), added + 1);
            QVERIFY(path().subpaths[0] == was.subpaths[0]);
            const auto now = box(path(), 1);
            QVERIFY(std::abs(now[0] - x0) < 1e-6 && std::abs(now[2] - x1 - 40) < 1.5 && std::abs(now[3] - y1) < 1e-6);
            s->undo();
            w.setTool(Tool::PathSelection); // la Sélection de tracé encadre tout le calque
            drag({300, 150}, {300, 150});
            s->undo();
            QCOMPARE(path().subpaths.size(), size_t(1));
        }
        // Échap et un changement d'outil abandonnent le geste
        drag({300, 150}, {400, 150}, {}, false);
        QTest::keyClick(c, Qt::Key_Escape);
        QTest::mouseRelease(c, Qt::LeftButton, {}, at({400, 150}));
        QVERIFY(live()->rect[2] == 200 && s->history().index() == steps);
        drag({300, 150}, {400, 150}, {}, false);
        w.setTool(Tool::Move);
        QTest::mouseRelease(c, Qt::LeftButton, {}, at({400, 150}));
        QVERIFY(live()->rect[2] == 200 && s->history().index() == steps);
        // Pastille : le rayon des quatre coins, au plus la moitié du petit côté ; avec Alt, ce coin seul
        w.setTool(Tool::PathSelection);
        drag({110, 110}, {130, 130});
        QVERIFY(live() && std::abs(live()->radii[0] - 20) < 1 && live()->radii[3] == live()->radii[0]);
        QCOMPARE(s->history().index(), steps + 1);
        s->undo();
        drag({110, 110}, {290, 290}, Qt::AltModifier);
        QVERIFY(live() && std::abs(live()->radii[0] - 50) < 1e-6 && live()->radii[1] == 0);
        s->undo();
        // Calque verrouillé : refusé, avec un message
        QSignalSpy told(c, &CanvasWidget::message);
        s->setLayerLocks(0, img::LockAll);
        const int locked = s->history().index();
        drag({300, 150}, {400, 150});
        QVERIFY(live()->rect[2] == 200 && s->history().index() == locked && told.count() == 1);
        // Masqué ou tout verrouillé, un outil de forme trace par-dessus les poignées ; la Sélection de tracé les garde (#33963)
        for (const bool hidden : {true, false}) {
            for (const Tool tool : {Tool::Rectangle, Tool::PathSelection}) {
                put(img::liveRect(100, 100, 200, 100, {}));
                if (hidden) s->doc().layer(0).visible = false;
                else s->setLayerLocks(0, img::LockAll);
                w.setTool(tool);
                const auto count = s->doc().layerCount();
                const auto radius = live()->radii;
                drag({110, 110}, {130, 130}); // une pastille de coin
                QVERIFY(s->doc().layerCount() == count + (tool == Tool::Rectangle ? 1 : 0));
                if (tool == Tool::Rectangle) QVERIFY(img::liveShape(*s->doc().layer(0).vmask)->radii == radius);
            }
        }
        w.setTool(Tool::PathSelection);
        // Polygone : une seule pastille, le rayon s'arrête au maximum (#13314)
        put(img::livePolygon(100, 100, 200, 200, 4, 1, 0, false));
        const auto corner = img::shapeCorners(*live())->corners;
        QCOMPARE(corner.size(), size_t(1));
        const auto step = corner[0].step();
        const double from = 10 * std::sqrt(2.0) / std::hypot(step.x, step.y);
        const auto along = [&](double r) { return QPointF(corner[0].vertex.x + step.x * r, corner[0].vertex.y + step.y * r); };
        drag(along(from), along(from + 400));
        QVERIFY(live() && std::abs(live()->cornerRadius - corner[0].maxRadius()) < 1e-6);
        // Trait dynamique avec l'outil Trait : une extrémité tirée le long de son axe, en un état ; Alt garde le milieu (#33235)
        put(img::liveLine({100, 100}, {300, 200}, 20, false, true, 60, 40, 0));
        w.setTool(Tool::Line);
        for (const bool alt : {false, true}) {
            const img::LiveShape was = *live();
            const int state = s->history().index();
            const QPointF end = alt ? QPointF(100, 100) : QPointF(300, 200);
            drag(end, end + (alt ? QPointF(60, 30) : QPointF(90, 60)), alt ? Qt::AltModifier : Qt::NoModifier);
            QVERIFY(live());
            const auto& is = *live();
            QVERIFY(is.weight == 20 && is.arrowWidth == 60 && s->history().index() == state + 1);
            QCOMPARE(QString::fromStdString(s->history().label(state + 1)), QStringLiteral("Transformer le tracé"));
            QVERIFY(std::abs((is.to[0] - is.from[0]) - 2 * (is.to[1] - is.from[1])) < 1e-6);
            QVERIFY(std::abs(is.arrowLength / was.arrowLength - (is.to[0] - is.from[0]) / (was.to[0] - was.from[0])) < 1e-6);
            if (alt) QVERIFY(std::abs(is.from[0] - 160) < 1e-6 && std::abs(is.from[0] + is.to[0] - was.from[0] - was.to[0]) < 1e-6);
            else QVERIFY(is.from == was.from && std::abs(is.to[0] - 396) < 1e-6);
        }
        s->setLayerLocks(0, img::LockPosition);
        {
            const img::LiveShape was = *live();
            drag(QPointF(was.to[0], was.to[1]), QPointF(was.to[0] + 40, was.to[1] + 20));
            QVERIFY(*live() == was);
        }
        w.setTool(Tool::PathSelection);
        // Trait à pointes : une taille sous le minimum est refusée avec sa raison (#23414)
        put(img::liveLine({100, 100}, {200, 100}, 4, false, true, 20, 30, 10));
        const int line = s->history().index();
        QVERIFY(!s->resizeLine(0, 0.5, 20) && s->history().index() == line);
        QVERIFY(s->lineSizeRefusal(0, 0.5, 20).contains(QLocale().toString(1.0, 'f', 2)) && s->lineSizeRefusal(0, 50, 20).isEmpty());
        // Magnétisme de la Sélection de tracé : le contour déplacé rejoint une autre forme, pas un calque verrouillé (#20769)
        img::Layer moved, other;
        for (img::Layer* l : {&moved, &other}) {
            l->shape = true;
            l->fill = std::make_shared<const img::FillContent>();
            l->vmask = img::VectorMask{};
        }
        img::setLiveShape(*moved.vmask, img::liveRect(100, 100, 60, 60, {}));
        img::setLiveShape(*other.vmask, img::liveRect(343, 250, 60, 60, {}));
        extras.snap = true;
        c->setExtras(extras);
        for (const bool lock : {false, true}) {
            other.locks = lock ? img::LockAll : 0;
            s->doc().restore({other, moved}, 1, {});
            s->commit(QStringLiteral("Deux formes"));
            emit s->layersChanged();
            drag({130, 130}, {370, 130});
            QVERIFY(live());
            QCOMPARE(live()->rect[0], lock ? 340.0 : 343.0);
        }
        // Maj pendant le glissement : l'axe le plus proche (#13707)
        s->undo();
        extras.snap = false;
        c->setExtras(extras);
        drag({130, 130}, {200, 138}, {}, false);
        QMouseEvent shifted(QEvent::MouseMove, QPointF(at({200, 138})), QPointF(c->mapToGlobal(at({200, 138}))), Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
        QApplication::sendEvent(c, &shifted);
        QTest::mouseRelease(c, Qt::LeftButton, Qt::ShiftModifier, at({200, 138}));
        QVERIFY(live() && live()->rect[0] == 170 && live()->rect[1] == 100);
    }

    void artboardPasteboard()
    {
        MainWindow w;
        w.resize(1350, 820);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(400, 250, false);
        auto* s = c->session();
        auto& d = s->doc();
        w.setTool(Tool::Hand);
        img::Layer board, white, loose, hidden;
        board.group = white.group = true;
        board.artboard = img::Artboard{{40, 60, 110, 110}, img::Artboard::Background::Transparent};
        white.artboard = img::Artboard{{230, 60, 110, 110}};
        loose.pixels.fillRect({175, 100, 25, 16}, {175, 29, 21, 255});
        hidden.pixels.fillRect({175, 150, 25, 16}, {11, 42, 91, 255});
        hidden.visible = false;
        d.restore({board, white, loose, hidden}, 0, {});
        s->commit(QStringLiteral("Plans et calques libres"));
        emit s->layersChanged();
        emit s->pixelsChanged(s->docRect());
        c->zoomTo(1.0, c->rect().center());
        const QColor grey(51, 53, 56);
        c->setPasteboard(grey);
        const auto color = [&](const QImage& image, int x, int y) {
            return image.pixelColor((c->viewRotation().map(c->fromDoc(QPointF(x, y))) * image.devicePixelRatio()).toPoint());
        };
        QApplication::processEvents();
        QImage view = canvasView(c);
        QCOMPARE(color(view, 185, 87), grey);
        QCOMPARE(color(view, 185, 155), grey);
        QCOMPARE(color(view, 185, 108), QColor(175, 29, 21));
        QCOMPARE(color(view, 260, 100), QColor(Qt::white));
        QVERIFY(color(view, 80, 100) != grey && color(view, 80, 100) != color(view, 88, 100));
        // Le gris appartient uniquement à la vue.
        uint8_t px[4]{};
        d.composite({185, 87, 1, 1}, px, 4);
        QCOMPARE(px[3], 0);
        // Une couche de pixels qui couvre le document reste visible. Une fois masquée, la vue se referme.
        img::Layer wide;
        wide.pixels.fillRect(d.bounds(), {8, 42, 91, 255});
        d.restore({wide, board, white, loose}, 1, {});
        emit s->pixelsChanged(s->docRect());
        view = canvasView(c);
        QCOMPARE(color(view, 185, 87), QColor(8, 42, 91));
        d.layer(0).visible = false;
        emit s->pixelsChanged(s->docRect());
        view = canvasView(c);
        QCOMPARE(color(view, 185, 87), grey);
        // De même dans un groupe ordinaire ou à 0 % d'opacité ; un remplissage au-dessus referme la vue, des pixels
        // opaques au-dessus de lui la rouvrent, sauf s'ils sont translucides (#19313)
        const auto shows = [&](std::vector<img::Layer> layers) {
            layers.push_back(board);
            layers.push_back(white);
            const int top = static_cast<int>(layers.size()) - 1;
            d.restore(std::move(layers), top, {});
            emit s->pixelsChanged(s->docRect());
            return color(canvasView(c), 185, 87) != grey;
        };
        img::Layer inner = wide, folder, fill, sheer = wide, veil = wide;
        inner.visible = true;
        inner.depth = 1;
        folder.group = true;
        fill.fill = std::make_shared<const img::FillContent>();
        QVERIFY(shows({inner, folder}));
        QVERIFY(!shows({fill}));
        img::Layer faded = folder;
        faded.opacity = 0;
        QVERIFY(!shows({inner, faded}));
        sheer.visible = veil.visible = true;
        QVERIFY(!shows({sheer, fill}));
        QVERIFY(shows({fill, sheer}));
        QVERIFY(shows({fill, inner, folder}));
        folder.opacity = 200;
        QVERIFY(!shows({fill, inner, folder}));
        veil.pixels.fillRect({300, 20, 1, 1}, {4, 21, 45, 127});
        QVERIFY(!shows({fill, veil}));
        // Un arrière-plan non agrandi ouvre seulement le rectangle qu'il couvrait (#9549).
        wide.background = true;
        wide.pixels.clear();
        wide.pixels.fillRect({0, 0, 190, 250}, {71, 23, 12, 255});
        d.restore({wide, board, white}, 1, {});
        emit s->pixelsChanged(s->docRect());
        view = canvasView(c);
        QCOMPARE(color(view, 185, 87), QColor(71, 23, 12));
        QCOMPARE(color(view, 212, 87), grey);
        d.restore({loose}, 0, {});
        emit s->pixelsChanged(s->docRect());
        view = canvasView(c);
        QVERIFY(color(view, 185, 87) != grey);
    }

    // L'ombre de chaque plan ne touche que la table de montage, y compris au-delà du document (PhotoCraft #25948).
    void artboardDropShadow()
    {
        MainWindow w;
        w.resize(1350, 820);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(320, 220, false);
        auto* s = c->session();
        auto& d = s->doc();
        w.setTool(Tool::Hand);
        img::Layer a, b, hidden, loose;
        a.group = b.group = hidden.group = true;
        a.artboard = img::Artboard{{0, 40, 100, 110}, img::Artboard::Background::Transparent};
        b.artboard = img::Artboard{{105, 40, 100, 110}, img::Artboard::Background::White};
        hidden.artboard = img::Artboard{{245, 40, 55, 110}};
        hidden.visible = false;
        loose.pixels.fillRect({30, 152, 20, 10}, {175, 29, 21, 255});
        d.restore({a, b, hidden, loose}, 0, {});
        s->commit(QStringLiteral("Plans et calque libre"));
        emit s->layersChanged();
        emit s->pixelsChanged(s->docRect());
        c->zoomTo(1, c->rect().center());
        c->centerOn({160, 110});
        const QColor grey(185, 185, 185);
        c->setPasteboard(grey);
        const auto view = [&](CanvasWidget::Border border) {
            c->setBorder(border);
            QApplication::processEvents();
            return canvasView(c);
        };
        const auto color = [&](const QImage& image, int x, int y) {
            return image.pixelColor((c->viewRotation().map(c->fromDoc(QPointF(x, y))) * image.devicePixelRatio()).toPoint());
        };
        for (const int angle : {0, 30}) {
            c->setViewAngle(angle);
            const QImage plain = view(CanvasWidget::Border::None);
            const QImage line = view(CanvasWidget::Border::Line);
            const QImage shadow = view(CanvasWidget::Border::Shadow);
            QCOMPARE(color(plain, 75, 153), grey);
            QCOMPARE(color(line, 75, 153), grey);
            // Le bas est plus sombre que le haut et l'ombre s'atténue avec la distance.
            QVERIFY(color(shadow, 75, 153).red() < color(shadow, 75, 37).red());
            QVERIFY(color(shadow, 75, 153).red() < color(shadow, 75, 171).red());
            QVERIFY(color(shadow, 75, 171).red() < grey.red());
            QCOMPARE(color(shadow, 75, 195), grey);
            QVERIFY(color(shadow, -6, 100).red() < grey.red());
            QVERIFY(color(shadow, 211, 100).red() < grey.red());
            QCOMPARE(color(shadow, 241, 100), grey); // le plan masqué ne porte pas d'ombre
            QCOMPARE(color(shadow, 325, 100), grey); // aucune ombre autour du document entier
            for (const QPoint at : {QPoint(97, 100), QPoint(108, 100), QPoint(40, 157)})
                QCOMPARE(color(shadow, at.x(), at.y()), color(plain, at.x(), at.y()));
        }
        // Même sans intervalle entre les plans, l'ombre se voit à l'extérieur.
        c->setViewAngle(0);
        a.artboard->rect = d.bounds();
        d.restore({a}, 0, {});
        emit s->layersChanged();
        emit s->pixelsChanged(s->docRect());
        QVERIFY(color(view(CanvasWidget::Border::Shadow), 325, 100).red() < grey.red());
    }

    void artboardHandles()
    {
        MainWindow w;
        w.resize(1480, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(600, 400, false);
        auto* s = c->session();
        auto& d = s->doc();
        img::Layer child, board;
        child.depth = 1;
        child.pixels.fillRect({240, 150, 25, 16}, {125, 0, 0, 255});
        board.group = true;
        board.name = "Plan 1";
        board.artboard = img::Artboard{{210, 120, 120, 80}, img::Artboard::Background::Black};
        d.restore({child, board}, 0, {});
        s->commit(QStringLiteral("Plan"));
        emit s->layersChanged();
        w.setTool(Tool::Artboard);
        auto extras = c->extras();
        extras.snap = false;
        c->setExtras(extras);
        c->zoomTo(1.0, c->rect().center());
        const auto at = [&](int x, int y) { return c->fromDoc(QPointF(x, y)).toPoint(); };
        const auto drag = [&](QPoint a, QPoint b, Qt::KeyboardModifiers mods = {}, bool cancel = false) {
            QTest::mousePress(c, Qt::LeftButton, {}, a);
            QMouseEvent move(QEvent::MouseMove, QPointF(b), c->mapToGlobal(QPointF(b)), Qt::NoButton, Qt::LeftButton, mods);
            QApplication::sendEvent(c, &move);
            if (cancel) QTest::keyClick(c, Qt::Key_Escape);
            QTest::mouseRelease(c, Qt::LeftButton, mods, b);
        };
        // Même si un enfant est actif, redimensionner laisse le contenu à sa place.
        const int before = s->history().index();
        drag(at(210, 160), at(190, 160));
        QCOMPARE(d.layer(1).artboard->rect, (img::Rect{190, 120, 140, 80}));
        QCOMPARE(d.layer(0).pixelAt(240, 150).r, 125);
        QCOMPARE(d.active(), 0);
        QCOMPARE(s->history().index(), before + 1);
        s->undo();
        drag(at(330, 200), at(390, 202), Qt::ShiftModifier);
        QCOMPARE(d.layer(1).artboard->rect, (img::Rect{210, 120, 180, 120}));
        s->undo();
        drag(at(270, 120), at(270, 100), Qt::AltModifier);
        QCOMPARE(d.layer(1).artboard->rect, (img::Rect{210, 100, 120, 120}));
        s->undo();
        drag(at(330, 200), at(360, 201), Qt::ShiftModifier | Qt::AltModifier);
        QCOMPARE(d.layer(1).artboard->rect, (img::Rect{180, 100, 180, 120}));
        s->undo();
        drag(at(210, 160), at(360, 160));
        QCOMPARE(d.layer(1).artboard->rect, (img::Rect{330, 120, 30, 80}));
        s->undo();
        drag(at(210, 120), at(227, 151), {}, true);
        QCOMPARE(d.layer(1).artboard, board.artboard);
        QCOMPARE(s->history().index(), before);
        QTest::keyClick(c, Qt::Key_Right, Qt::ShiftModifier | Qt::AltModifier);
        QCOMPARE(d.layer(1).artboard->rect, (img::Rect{210, 120, 130, 80}));
        QCOMPARE(d.layer(0).pixelAt(240, 150).r, 125);
        s->undo();
        QTest::keyClick(c, Qt::Key_Down, Qt::ShiftModifier);
        QCOMPARE(d.layer(1).artboard->rect.y, 130);
        QCOMPARE(d.layer(0).pixelAt(240, 160).r, 125);
        s->undo();
        // Déplacer par le nom. Échap ne crée pas d'état.
        drag(at(222, 110), at(252, 130));
        QCOMPARE(d.layer(1).artboard->rect, (img::Rect{240, 140, 120, 80}));
        QCOMPARE(d.layer(0).pixelAt(270, 170).r, 125);
        s->undo();
        drag(at(222, 110), at(252, 130), {}, true);
        QCOMPARE(d.layer(1).artboard, board.artboard);
        QCOMPARE(d.layer(0).pixelAt(240, 150).r, 125);
        QCOMPARE(s->history().index(), before);
        QTest::mouseClick(c, Qt::LeftButton, {}, at(300, 180));
        QCOMPARE(w.tools().tool, Tool::Move);
        QCOMPARE(d.layer(1).artboard, board.artboard);
        // Dans le plan, sur un calque : l'outil Déplacement le choisit, ou le déplace seul en un état (PhotoCraft #33046)
        const auto move = w.tools().move;
        const auto back = qScopeGuard([&] { w.tools().move = move; });
        w.tools().move = {};
        w.tools().move.autoSelect = true;
        w.setTool(Tool::Artboard);
        s->setActiveLayer(1);
        QTest::mouseClick(c, Qt::LeftButton, {}, at(250, 155));
        QCOMPARE(w.tools().tool, Tool::Move);
        QCOMPARE(d.active(), 0);
        QCOMPARE(s->history().index(), before);
        w.setTool(Tool::Artboard);
        s->setActiveLayer(1);
        drag(at(250, 155), at(270, 165));
        QCOMPARE(w.tools().tool, Tool::Move);
        QCOMPARE(d.layer(1).artboard, board.artboard);
        QCOMPARE(d.layer(0).pixelAt(240, 150).a, 0);
        QCOMPARE(d.layer(0).pixelAt(260, 160).r, 125);
        QCOMPARE(s->history().index(), before + 1);
    }

    // Outil Déplacement : un appui sur l'étiquette du nom d'un plan de travail sélectionne le plan et l'outil Plan de
    // travail, qui prend la suite du geste ; la flèche simple sur une zone vide d'un plan (PhotoCraft #25451)
    // Valeurs près du pointeur pendant un geste (PhotoCraft #18999, #25458)
    void dragReadout()
    {
        MainWindow w;
        w.resize(1480, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(600, 400, false);
        auto* s = c->session();
        auto& d = s->doc();
        img::Layer child, board;
        child.depth = 1;
        child.pixels.fillRect({240, 150, 25, 16}, {125, 0, 0, 255});
        board.group = true;
        board.name = "Plan 1";
        board.artboard = img::Artboard{{210, 120, 120, 80}, img::Artboard::Background::Black};
        d.restore({child, board}, 0, {});
        s->commit(QStringLiteral("Plan"));
        emit s->layersChanged();
        w.tools().move = {};
        auto extras = c->extras();
        extras.snap = extras.smartGuides = false;
        c->setExtras(extras);
        c->zoomTo(1.0, c->rect().center());
        using Rows = CanvasWidget::ReadoutRows;
        const auto at = [&](double x, double y) { return c->fromDoc(QPointF(x, y)); };
        const auto send = [&](QEvent::Type type, QPointF to, Qt::KeyboardModifiers mods = {}) {
            const bool up = type == QEvent::MouseButtonRelease, move = type == QEvent::MouseMove;
            QMouseEvent e(type, to, c->mapToGlobal(to), move ? Qt::NoButton : Qt::LeftButton, up ? Qt::NoButton : Qt::LeftButton, mods);
            QApplication::sendEvent(c, &e);
        };
        const auto box = [&]() -> QWidget* {
            auto* b = w.findChild<QWidget*>(QStringLiteral("dragReadout"));
            return b && b->isVisible() ? b : nullptr;
        };
        // Les lignes montrées bouton enfoncé, puis plus rien au relâchement
        const auto during = [&](QPointF from, QPointF by, Qt::KeyboardModifiers mods = {}) {
            send(QEvent::MouseButtonPress, from);
            const Rows none = box() ? c->readoutRows() : Rows{};
            send(QEvent::MouseMove, from + by / 2, mods);
            send(QEvent::MouseMove, from + by, mods);
            const Rows rows = box() ? c->readoutRows() : Rows{};
            send(QEvent::MouseButtonRelease, from + by, mods);
            // Un rectangle de sélection montre sa taille dès l'appui, 0 px ; les autres gestes attendent le mouvement
            return (none.empty() || w.tools().tool == Tool::RectMarquee) && !box() ? rows : Rows{{QStringLiteral("resté"), QString()}};
        };
        // Un calque : le chemin et sa direction
        w.setTool(Tool::Move);
        s->setActiveLayer(0);
        QCOMPARE(during(at(250, 158), {47, 25}), (Rows{{QStringLiteral("→"), QStringLiteral("47 px")}, {QStringLiteral("↓"), QStringLiteral("25 px")}}));
        QCOMPARE(during(at(297, 183), {-47, -25}), (Rows{{QStringLiteral("←"), QStringLiteral("47 px")}, {QStringLiteral("↑"), QStringLiteral("25 px")}}));
        // L'unité des règles, en pourcentage de la largeur ou de la hauteur ; pareil pour les pixels sélectionnés
        // (PhotoCraft #28921)
        for (const bool pixels : {false, true}) {
            if (pixels) s->selectMask(img::Mask::rect(600, 400, {240, 150, 25, 16}), QStringLiteral("Rectangle"));
            for (const auto& [unit, across, down] : {std::tuple{2, QStringLiteral("0.64 cm"), QStringLiteral("1.27 cm")}, std::tuple{3, QStringLiteral("6.35 mm"), QStringLiteral("12.7 mm")},
                                                     std::tuple{6, QStringLiteral("3 %"), QStringLiteral("9 %")}, std::tuple{0, QStringLiteral("18 px"), QStringLiteral("36 px")}}) {
                extras.prefs.rulerUnit = unit;
                c->setExtras(extras);
                Rows got = during(at(250, 158), {18, 36});
                for (auto& row : got) row.second.replace(QLatin1Char(','), QLatin1Char('.'));
                QCOMPARE(got, (Rows{{QStringLiteral("→"), across}, {QStringLiteral("↓"), down}}));
                s->undo();
            }
            s->deselect();
        }
        // Un plan de travail par son étiquette, avec Déplacement puis Plan de travail ; 0 px une fois revenu, rien sans bouger
        for (const Tool t : {Tool::Move, Tool::Artboard}) {
            w.setTool(t);
            const QPointF label = at(222, 110);
            QCOMPARE(during(label, {37, 90}), (Rows{{QStringLiteral("→"), QStringLiteral("37 px")}, {QStringLiteral("↓"), QStringLiteral("90 px")}}));
            QCOMPARE(d.layer(1).artboard->rect.x, 247);
            s->undo();
            QCOMPARE(during(label, {0, 0}), Rows{});
            send(QEvent::MouseButtonPress, label);
            send(QEvent::MouseMove, label + QPointF(0, 40));
            send(QEvent::MouseMove, label);
            QCOMPARE(c->readoutRows(), (Rows{{QStringLiteral("→"), QStringLiteral("0 px")}, {QStringLiteral("↓"), QStringLiteral("0 px")}}));
            send(QEvent::MouseButtonRelease, label);
        }
        // Redimensionner un plan par sa poignée n'est pas un déplacement
        w.setTool(Tool::Artboard);
        QCOMPARE(during(at(330, 200), {20, 10}), Rows{});
        // La taille d'une sélection et d'une forme
        w.setTool(Tool::RectMarquee);
        QCOMPARE(during(at(400, 250), {80, 40}), (Rows{{QStringLiteral("L :"), QStringLiteral("80 px")}, {QStringLiteral("H :"), QStringLiteral("40 px")}}));
        s->deselect();
        w.setTool(Tool::Rectangle);
        QCOMPARE(during(at(400, 250), {60, 30}), (Rows{{QStringLiteral("L :"), QStringLiteral("60 px")}, {QStringLiteral("H :"), QStringLiteral("30 px")}}));
        // Transformation manuelle : ΔX et ΔY, la taille par une poignée, l'angle dehors
        w.setTool(Tool::Move);
        s->setActiveLayer(0);
        QVERIFY(c->beginTransform());
        const Rows moved = during(at(252, 158), {10, -5});
        QCOMPARE(moved, (Rows{{QStringLiteral("→"), QStringLiteral("10 px")}, {QStringLiteral("↑"), QStringLiteral("5 px")}})); // comme un déplacement (PhotoCraft #28336)
        const Rows sized = during(at(275, 161), {25, 16}, Qt::ShiftModifier);
        QCOMPARE(sized.size(), size_t{2});
        QCOMPARE(sized[0].first, QStringLiteral("L :"));
        const Rows turned = during(at(340, 230), {0, 40});
        QCOMPARE(turned.size(), size_t{1});
        QVERIFY(turned[0].first.isEmpty() && turned[0].second.endsWith(QStringLiteral("°")));
        c->cancelTransform();
        // Le coin du pointeur, à 16 points ; Jamais
        w.setTool(Tool::RectMarquee);
        for (const int corner : {1, 2, 3, 4, 0}) {
            auto e = c->extras();
            e.prefs.transformationValues = corner;
            c->setExtras(e);
            send(QEvent::MouseButtonPress, at(100, 100));
            send(QEvent::MouseMove, at(180, 140));
            const QPoint to = c->mapTo(&w, at(180, 140).toPoint());
            QCOMPARE(box() != nullptr, corner != 0);
            if (corner) {
                const QRect r = box()->geometry();
                QCOMPARE(corner % 2 == 0 ? r.x() - to.x() : to.x() - (r.x() + r.width()), 16);
                QCOMPARE(corner > 2 ? r.y() - to.y() : to.y() - (r.y() + r.height()), 16);
            }
            send(QEvent::MouseButtonRelease, at(180, 140));
            QVERIFY(!box());
            s->deselect();
        }
    }

    // Outil Plan de travail : un plan verrouillé reste et le dit (PhotoCraft #33171) ; clic droit dans un plan : ses calques, avec
    // leurs groupes, comme l'outil Déplacement (#33167, #9951)
    void artboardLockedAndLayerList()
    {
        MainWindow w;
        w.resize(1480, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(600, 400, false);
        auto* s = c->session();
        auto& d = s->doc();
        const auto filled = [](const char* name, img::Rect r, int depth) {
            img::Layer l;
            l.name = name;
            l.depth = depth;
            l.pixels.fillRect(r, {125, 0, 0, 255});
            return l;
        };
        img::Layer folder, board;
        folder.group = board.group = true;
        folder.name = "Dossier";
        folder.depth = 1;
        board.name = "Plan";
        board.artboard = img::Artboard{{100, 100, 160, 100}, img::Artboard::Background::White};
        d.restore({filled("Bleu", {110, 110, 60, 60}, 2), filled("Rouge", {110, 110, 60, 60}, 2), folder, board, filled("Libre", {400, 50, 100, 100}, 0)}, 3, {});
        s->commit(QStringLiteral("Plan"));
        emit s->layersChanged();
        w.setTool(Tool::Artboard);
        auto extras = c->extras();
        extras.snap = extras.smartGuides = false;
        c->setExtras(extras);
        c->zoomTo(1.0, c->rect().center());
        // La liste : le plan, ses groupes et ses calques, puis Isoler les calques ; rien hors des plans
        const auto labels = [&](QPointF at) {
            QStringList l;
            for (const auto& it : w.canvasContextItems(at)) l << (it.id.isEmpty() ? it.label : it.id);
            return l;
        };
        const QStringList want{QStringLiteral("Plan"), QStringLiteral("    Dossier"), QStringLiteral("        Rouge"), QStringLiteral("        Bleu"), QString(), QStringLiteral("select.isolateLayers")};
        QCOMPARE(labels({130, 130}), want);
        QCOMPARE(labels({240, 190}), (QStringList{QStringLiteral("Plan"), QString(), QStringLiteral("select.isolateLayers")}));
        QVERIFY(labels({450, 100}).isEmpty());
        w.setTool(Tool::Move);
        QCOMPARE(labels({130, 130}), want);
        QCOMPARE(labels({450, 100}).first(), QStringLiteral("Libre"));
        w.setTool(Tool::Artboard);
        auto items = w.canvasContextItems({130, 130});
        items[2].run();
        QCOMPARE(d.activeLayer()->name, std::string("Rouge"));
        s->setActiveLayer(3);
        // Verrouillé : poignée, étiquette et flèche ; dedans, l'appui passe à l'outil Déplacement (PhotoCraft #33046)
        s->setLayerLocks(3, img::LockAll);
        const img::Rect was = d.layer(3).artboard->rect;
        const int index = s->history().index();
        const auto drag = [&](QPointF from, QPoint by, bool back = false) {
            const auto send = [&](QEvent::Type type, QPointF at) {
                QMouseEvent e(type, at, c->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, {});
                QApplication::sendEvent(c, &e);
            };
            send(QEvent::MouseButtonPress, from);
            send(QEvent::MouseMove, from + QPointF(by) / 2);
            send(QEvent::MouseMove, back ? from : from + QPointF(by));
            send(QEvent::MouseButtonRelease, back ? from : from + QPointF(by));
        };
        const auto alert = [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            const QString text = box ? box->text() : QString();
            if (box) box->accept();
            return text;
        };
        const QString resize = QStringLiteral("Impossible de redimensionner le plan de travail, car il est verrouillé.");
        const QString move = QStringLiteral("Impossible de déplacer le plan de travail, car il est verrouillé.");
        drag(c->fromDoc({260, 150}), {30, 20});
        QCOMPARE(alert(), resize);
        drag(c->fromDoc({260, 150}), {30, 20}, true); // revenue à sa place : rien à dire
        QCOMPARE(alert(), QString());
        drag(c->fromDoc({100, 100}) + QPointF(8, -8), {30, 20});
        QCOMPARE(alert(), move);
        drag(c->fromDoc({130, 130}), {30, 20});
        QCOMPARE(alert(), QString());
        QCOMPARE(w.tools().tool, Tool::Move);
        w.setTool(Tool::Artboard);
        s->setActiveLayer(3);
        QTest::keyClick(c, Qt::Key_Right);
        QCOMPARE(alert(), QStringLiteral("Impossible de décaler le plan de travail, car il est verrouillé."));
        QTest::keyClick(c, Qt::Key_Right, Qt::AltModifier);
        QCOMPARE(alert(), resize);
        QCOMPARE(d.layer(3).artboard->rect, was);
        QCOMPARE(s->history().index(), index);
        s->setLayerLocks(3, 0);
        drag(c->fromDoc({260, 150}), {30, 20});
        QCOMPARE(alert(), QString());
        QCOMPARE(d.layer(3).artboard->rect, (img::Rect{100, 100, 190, 100}));
    }

    void moveToolArtboardLabel()
    {
        MainWindow w;
        w.resize(1480, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(600, 400, false);
        auto* s = c->session();
        auto& d = s->doc();
        img::Layer child, board;
        child.depth = 1;
        child.pixels.fillRect({240, 150, 25, 16}, {125, 0, 0, 255});
        board.group = true;
        board.name = "Plan 1";
        board.artboard = img::Artboard{{210, 120, 120, 80}, img::Artboard::Background::Black};
        d.restore({child, board}, 0, {});
        s->commit(QStringLiteral("Plan"));
        emit s->layersChanged();
        w.setTool(Tool::Move);
        w.tools().move = {};
        w.tools().move.autoSelect = true;
        auto extras = c->extras();
        extras.snap = false;
        c->setExtras(extras);
        c->zoomTo(1.0, c->rect().center());
        const auto at = [&](int x, int y) { return c->fromDoc(QPointF(x, y)).toPoint(); };
        const auto drag = [&](QPoint a, QPoint b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(c, Qt::LeftButton, mods, a);
            QMouseEvent move(QEvent::MouseMove, QPointF(b), c->mapToGlobal(QPointF(b)), Qt::NoButton, Qt::LeftButton, mods);
            QApplication::sendEvent(c, &move);
            QTest::mouseRelease(c, Qt::LeftButton, mods, b);
        };
        const QPoint label = at(222, 110);
        // Un clic : le plan seul sélectionné, l'outil Plan de travail courant, aucune étape d'historique
        const int before = s->history().index();
        QCOMPARE(d.active(), 0);
        QTest::mouseClick(c, Qt::LeftButton, {}, label);
        QCOMPARE(w.tools().tool, Tool::Artboard);
        QCOMPARE(d.selectedLayers(), (std::vector<int>{1}));
        QCOMPARE(s->history().index(), before);
        QCOMPARE(d.layer(1).artboard, board.artboard);
        // Un glisser déplace le plan avec son contenu, comme le glisser de l'étiquette avec l'outil Plan de travail
        w.setTool(Tool::Move);
        s->setActiveLayer(0);
        drag(label, label + QPoint(30, 20));
        QCOMPARE(w.tools().tool, Tool::Artboard);
        QCOMPARE(d.layer(1).artboard->rect, (img::Rect{240, 140, 120, 80}));
        QCOMPARE(d.layer(0).pixelAt(270, 170).r, 125);
        QCOMPARE(s->history().index(), before + 1);
        s->undo();
        QCOMPARE(d.layer(1).artboard, board.artboard);
        // Maj garde son sens dans l'outil Déplacement ; un plan verrouillé ou masqué n'a pas d'étiquette à presser
        w.setTool(Tool::Move);
        s->setActiveLayer(0);
        QTest::mouseClick(c, Qt::LeftButton, Qt::ShiftModifier, label);
        QCOMPARE(w.tools().tool, Tool::Move);
        for (const uint8_t lock : {uint8_t(img::LockPosition), uint8_t(img::LockAll), uint8_t(img::LockAutoNest)}) {
            d.layer(1).locks = lock;
            QTest::mouseClick(c, Qt::LeftButton, {}, label);
            QCOMPARE(w.tools().tool, Tool::Move);
            d.layer(1).locks = 0;
        }
        d.layer(1).visible = false;
        QTest::mouseClick(c, Qt::LeftButton, {}, label);
        QCOMPARE(w.tools().tool, Tool::Move);
        d.layer(1).visible = true;
        QCOMPARE(d.layer(1).artboard, board.artboard);
        // Le curseur : la flèche simple sur une zone vide du plan avec la Sélection automatique, la croix de déplacement
        // sur un calque, hors du plan, sans la Sélection automatique, et quand des pixels sélectionnés se déplaceraient
        const auto hover = [&](double x, double y) {
            const QPointF p = c->fromDoc(QPointF(x, y));
            QEnterEvent enter(p, p, c->mapToGlobal(p));
            QApplication::sendEvent(c, &enter);
            QMouseEvent move(QEvent::MouseMove, p, c->mapToGlobal(p), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(c, &move);
            return c->cursor().shape();
        };
        s->setActiveLayer(0);
        QCOMPARE(hover(300, 180), Qt::ArrowCursor);
        QCOMPARE(hover(250, 155), Qt::BitmapCursor);
        // Sur l'étiquette, le curseur de l'outil, même quand elle recouvre la zone vide d'un autre plan ; Alt : la copie
        const QCursor moves = paintcursors::arrowWithIcon(QLatin1String(toolInfo(Tool::Move).icon), c->devicePixelRatioF());
        const QPointF name = c->toDoc(label);
        {
            const std::vector<img::Layer> layers = d.layers();
            const int active = d.active();
            std::vector<img::Layer> under = layers;
            img::Layer other = board;
            other.name = "Dessous";
            other.artboard->rect = {200, 40, 300, 160};
            under.insert(under.begin(), other);
            d.restore(std::move(under), active + 1, {});
            QCOMPARE(hover(name.x(), name.y()), Qt::BitmapCursor);
            QCOMPARE(c->cursor(), moves);
            QCOMPARE(hover(name.x() + 60, name.y() - 20), Qt::ArrowCursor);
            hover(name.x(), name.y());
            QTest::keyPress(c, Qt::Key_Alt, Qt::AltModifier);
            QCOMPARE(c->cursor().shape(), Qt::DragCopyCursor);
            QTest::keyRelease(c, Qt::Key_Alt, Qt::NoModifier);
            QCOMPARE(c->cursor(), moves);
            d.restore(layers, active, {});
        }
        QCOMPARE(hover(100, 60), Qt::BitmapCursor);
        w.tools().move.autoSelect = false;
        QCOMPARE(hover(300, 180), Qt::BitmapCursor);
        w.tools().move.autoSelect = true;
        QCOMPARE(hover(300, 180), Qt::ArrowCursor);
        s->combineSelection(img::Mask::rect(600, 400, {240, 150, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        QCOMPARE(hover(300, 180), Qt::ArrowCursor); // hors de la sélection, un appui y trace un rectangle (PhotoCraft #27053)
        // Des pixels sélectionnés que l'outil déplacerait : l'étiquette ne prend pas l'appui
        QTest::mouseClick(c, Qt::LeftButton, {}, label);
        QCOMPARE(w.tools().tool, Tool::Move);
        s->setUnsaved(false);
    }

    void artboardAddBeside()
    {
        MainWindow w;
        w.resize(1480, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(600, 400, false);
        auto* s = c->session();
        auto& d = s->doc();
        img::Layer child, board;
        child.depth = 1;
        child.pixels.fillRect({240, 150, 25, 16}, {125, 0, 0, 255});
        board.group = true;
        board.name = "Plan de travail 1";
        board.artboard = img::Artboard{{210, 120, 120, 80}, img::Artboard::Background::Custom, {31, 52, 73, 255}};
        d.restore({child, board}, 0, {});
        s->commit(QStringLiteral("Plan"));
        emit s->layersChanged();
        w.setTool(Tool::Artboard);
        c->zoomTo(1.0, c->rect().center());
        const int before = s->history().index();
        const auto at = [&](int x, int y) { return c->fromDoc(QPointF(x, y)).toPoint(); };
        const auto plus = [&](int x, int y, int dx, int dy) { return at(x, y) + QPoint(dx * 22, dy * 22); };
        const auto click = [&](QPoint p, bool copy = false) { QTest::mouseClick(c, Qt::LeftButton, copy ? Qt::AltModifier : Qt::NoModifier, p); };
        const auto right = [&] { return plus(330, 160, 1, 0); };
        QTest::mousePress(c, Qt::LeftButton, {}, right());
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(420, 160));
        QCOMPARE(d.layerCount(), 2);
        click(right());
        QCOMPARE(d.layerCount(), 3);
        QCOMPARE(d.active(), 2);
        QCOMPARE(d.layer(2).artboard->rect, (img::Rect{430, 120, 120, 80}));
        QCOMPARE(d.layer(2).name, std::string("Plan de travail 2"));
        QCOMPARE(d.layer(2).artboard->color, board.artboard->color);
        QVERIFY(d.childrenOf(2).empty());
        QCOMPARE(s->history().index(), before + 1);
        s->undo();
        click(plus(270, 200, 0, 1), true);
        QCOMPARE(d.layerCount(), 4);
        QCOMPARE(d.active(), 3);
        QCOMPARE(d.layer(3).artboard->rect, (img::Rect{210, 300, 120, 80}));
        QCOMPARE(d.layer(3).name, std::string("Plan de travail 1 copie"));
        QCOMPARE(d.layer(2).pixelAt(240, 330).r, 125);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Dupliquer le plan de travail"));
        s->undo();
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(d.active(), 0);
        click(plus(210, 160, -1, 0));
        QCOMPARE(d.width(), 610);
        QCOMPARE(d.activeLayer()->artboard->rect, (img::Rect{0, 120, 120, 80}));
        QCOMPARE(d.layer(0).pixelAt(250, 150).r, 125);
        s->undo();
        QCOMPARE(d.width(), 600);
        c->zoomTo(0.5, c->rect().center());
        click(plus(270, 120, 0, -1));
        QCOMPARE(d.height(), 460);
        QCOMPARE(d.activeLayer()->artboard->rect, (img::Rect{210, 0, 120, 80}));
        s->undo();
        // Alt + glisser du nom : l'original reste, sa copie arrive au-dessus, en un seul état « Déplacement »
        {
            c->zoomTo(1.0, c->rect().center());
            s->setActiveLayer(1);
            const int start = s->history().index();
            const QPoint name = at(210, 120) + QPoint(6, -8);
            for (const auto mods : {Qt::KeyboardModifiers(Qt::AltModifier), Qt::KeyboardModifiers()}) {
                QTest::mousePress(c, Qt::LeftButton, mods, name);
                for (const QPoint step : {QPoint(5, 40), QPoint(10, 103)}) {
                    QMouseEvent move(QEvent::MouseMove, QPointF(name + step), c->mapToGlobal(QPointF(name + step)), Qt::NoButton, Qt::LeftButton, mods);
                    QApplication::sendEvent(c, &move);
                }
                QTest::mouseRelease(c, Qt::LeftButton, mods, name + QPoint(10, 103));
                const bool copy = mods & Qt::AltModifier;
                QCOMPARE(d.layerCount(), copy ? 4 : 2);
                QCOMPARE(s->history().index(), start + 1);
                QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Déplacement"));
                if (copy) {
                    QCOMPARE(d.layer(1).artboard->rect, (img::Rect{210, 120, 120, 80}));
                    QCOMPARE(d.layer(3).name, std::string("Plan de travail 1 copie"));
                    QCOMPARE(d.active(), 3);
                }
                QVERIFY(d.layer(copy ? 3 : 1).artboard->rect.y > 180);
                s->undo();
                QCOMPARE(d.layerCount(), 2);
            }
        }
        QTest::keyClick(c, Qt::Key_Insert);
        QCOMPARE(d.layerCount(), 3);
        QCOMPARE(d.activeLayer()->artboard->rect, (img::Rect{430, 120, 120, 80}));
        QVERIFY(d.validTree());
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            c->fitToWindow();
            QApplication::processEvents();
            w.grab().save(out + QStringLiteral("/plans-voisins.png"));
        }
    }

    void artboardAutoNestOption()
    {
        MainWindow w;
        w.resize(1350, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(400, 180, false);
        Session* s = c->session();
        auto& d = s->doc();
        img::Layer board, pixels;
        board.group = true;
        board.artboard = img::Artboard{};
        board.artboard->rect = {0, 0, 150, 150};
        pixels.pixels.fillRect({150, 30, 18, 18}, {250, 0, 0, 255});
        d.restore({board, pixels}, 1, {});
        s->commit(QStringLiteral("Plan et calque"));
        emit s->layersChanged();
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = false;
        w.tools().move.transformControls = false;
        QTest::keyClick(c, Qt::Key_Left, Qt::ShiftModifier);
        QCOMPARE(d.activeLayer()->uid, pixels.uid);
        QCOMPARE(d.activeLayer()->pixelAt(140, 30).r, 250);
        QVERIFY(img::artboardOf(d, d.active()) >= 0);
        QTest::keyClick(c, Qt::Key_Right, Qt::ShiftModifier);
        QCOMPARE(img::artboardOf(d, d.active()), -1);
        s->undo();
        QCOMPARE(d.activeLayer()->pixelAt(150, 30).r, 250);
        QCOMPARE(img::artboardOf(d, d.active()), -1);

        w.setTool(Tool::Artboard);
        auto* action = w.findChild<QAction*>(QStringLiteral("artboardAutoNest"));
        QVERIFY(action && action->isChecked());
        action->trigger();
        QVERIFY(!w.tools().artboard.autoNest);
        w.setTool(Tool::Move);
        QTest::keyClick(c, Qt::Key_Left, Qt::ShiftModifier);
        QCOMPARE(d.activeLayer()->pixelAt(140, 30).r, 250);
        QCOMPARE(img::artboardOf(d, d.active()), -1);
        // Le même calque entre tout de même dans le plan si on le glisse à la souris (#18155).
        c->zoomTo(1.0, QPointF(c->rect().center()));
        const auto at = [&](double x) { return c->fromDoc({x, 38}).toPoint(); };
        QTest::mousePress(c, Qt::LeftButton, {}, at(148));
        const QPointF pt(at(88));
        QMouseEvent move(QEvent::MouseMove, pt, c->mapToGlobal(pt), Qt::NoButton, Qt::LeftButton, {});
        QApplication::sendEvent(c, &move);
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(88));
        QVERIFY(img::artboardOf(d, d.active()) >= 0);
        QCOMPARE(d.activeLayer()->uid, pixels.uid);
        QVERIFY(d.validTree());
        w.setTool(Tool::Artboard);
        QVERIFY(!action->isChecked());
        resetTool(w.tools(), Tool::Artboard);
        QVERIFY(w.tools().artboard.autoNest);
        QVERIFY(w.tools().artboard.board.has_value());
    }

    void artboardBackground()
    {
        using Background = img::Artboard::Background;
        MainWindow w;
        w.resize(1024, 750);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(400, 180, false);
        auto* s = c->session();
        auto& d = s->doc();
        w.setTool(Tool::Artboard);
        auto* bg = w.findChild<QComboBox*>(QStringLiteral("artboardBackground"));
        auto* color = w.findChild<QToolButton*>(QStringLiteral("artboardBackgroundColor"));
        QTRY_VERIFY(bg && bg->isVisible() && color && color->isVisible());
        QCOMPARE(bg->currentIndex(), int(Background::White));
        const auto choose = [bg](Background b) {
            bg->setCurrentIndex(int(b));
            emit bg->activated(int(b));
        };
        const int start = s->history().count();
        choose(Background::Black);
        QCOMPARE(s->history().count(), start);
        QCOMPARE(w.tools().artboard.next.background, Background::Black);
        // Sélection par un enfant, puis par le plan et son enfant en même temps.
        img::Layer child, left, right;
        child.depth = 1;
        left.group = right.group = true;
        left.artboard = img::Artboard{{0, 0, 150, 150}, Background::Custom, {3, 5, 7, 101}};
        right.artboard = img::Artboard{{200, 0, 150, 150}, Background::Transparent};
        d.restore({child, left, right}, 0, {});
        s->commit(QStringLiteral("Deux plans"));
        emit s->layersChanged();
        QTRY_COMPARE(bg->currentIndex(), int(Background::Custom));
        QCOMPARE(s->selectedArtboards(), (std::vector<int>{1}));
        d.setLayerSelected(1, true);
        d.setLayerSelected(2, true);
        emit s->layersChanged();
        QCOMPARE(s->selectedArtboards(), (std::vector<int>{1, 2}));
        const int before = s->history().count();
        const auto pick = [](QColor expected, QColor next, bool accept) {
            QTimer::singleShot(0, [=] {
                auto* dlg = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const QColor initial = dlg->color();
                dlg->setColor(next);
                if (accept) dlg->accept();
                else dlg->reject();
                QCOMPARE(initial, expected);
            });
        };
        pick({3, 5, 7}, {3, 5, 7}, true);
        color->click();
        QCOMPARE(s->history().count(), before);
        QCOMPARE(d.layer(1).artboard->color.a, 101);
        QCOMPARE(d.layer(2).artboard->background, Background::Transparent);
        choose(Background::Black);
        QCOMPARE(s->history().count(), before + 1);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Modifier les plans de travail"));
        for (int i : {1, 2}) QCOMPARE(d.layer(i).artboard->background, Background::Black);
        pick({3, 5, 7}, {12, 34, 56}, false);
        choose(Background::Custom);
        QCOMPARE(bg->currentIndex(), int(Background::Black));
        QCOMPARE(s->history().count(), before + 1);
        s->undo();
        QCOMPARE(d.layer(1).artboard, left.artboard);
        QCOMPARE(d.layer(2).artboard, right.artboard);
        QCOMPARE(bg->currentIndex(), int(Background::Custom));
        d.setLayerSelected(2, true);
        emit s->layersChanged();
        pick({3, 5, 7}, {12, 34, 56}, true);
        color->click();
        for (int i : {1, 2}) QCOMPARE(d.layer(i).artboard->fill(), (img::Rgba8{12, 34, 56, 255}));
        s->setActiveLayer(2);
        choose(Background::Transparent);
        QCOMPARE(d.layer(1).artboard->background, Background::Custom);
        QCOMPARE(d.layer(2).artboard->fill().a, 0);
        s->setActiveLayer(0);
        QCOMPARE(bg->currentIndex(), int(Background::Custom));
        resetTool(w.tools(), Tool::Artboard);
        QCOMPARE(w.tools().artboard.next.background, Background::White);
        QCOMPARE(w.tools().artboard.firstSelected->background, Background::Custom);
    }

    void autoNestLock()
    {
        MainWindow w;
        w.resize(1350, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(400, 180, false);
        Session* s = c->session();
        auto& d = s->doc();
        img::Layer board, pixels;
        board.group = true;
        board.artboard = img::Artboard{};
        board.artboard->rect = {0, 0, 150, 150};
        board.name = "Plan";
        pixels.name = "Calque";
        pixels.pixels.fillRect({220, 30, 25, 30}, {250, 0, 0, 255});
        d.restore({board, pixels}, 1, {});
        s->commit(QStringLiteral("Plan et calque"));
        emit s->layersChanged();
        w.setTool(Tool::Move);
        auto* panel = w.findChild<LayersPanel*>();
        auto* lock = panel->findChild<QToolButton*>(QStringLiteral("lockAutoNest"));
        QTRY_VERIFY(lock && lock->isEnabled() && !lock->isChecked());
        const int before = s->history().count();
        lock->click();
        QCOMPARE(s->history().count(), before + 1);
        QCOMPARE(d.layer(1).locks, img::LockAutoNest);
        QCOMPARE(w.tools().tool, Tool::Move);
        QVERIFY(!d.layer(1).positionLocked() && !d.layer(1).pixelsLocked());
        s->moveActiveLayerBy(-200, 0);
        s->commitMove(QStringLiteral("Déplacement"), true);
        QCOMPARE(d.activeLayer()->pixelAt(20, 30).r, 250);
        QCOMPARE(img::artboardOf(d, d.active()), -1);
        s->undo();
        QCOMPARE(d.activeLayer()->pixelAt(220, 30).r, 250);
        s->undo();
        QTRY_VERIFY(!lock->isChecked());
        s->setActiveLayer(0);
        QTRY_VERIFY(lock->isEnabled());
        lock->click();
        QCOMPARE(w.tools().tool, Tool::Artboard);
        QCOMPARE(d.layer(0).locks, img::LockAutoNest);
        w.setTool(Tool::Move);
        s->setActiveLayer(1);
        QTRY_VERIFY(!lock->isChecked());
        s->moveActiveLayerBy(-200, 0);
        s->commitMove(QStringLiteral("Déplacement"), true);
        QCOMPARE(img::artboardOf(d, d.active()), -1);
        s->setActiveLayer(0);
        QTRY_VERIFY(lock->isChecked());
        lock->click();
        w.setTool(Tool::Move);
        s->setActiveLayer(1);
        s->moveActiveLayerBy(1, 0);
        s->commitMove(QStringLiteral("Déplacement"), true);
        QVERIFY(img::artboardOf(d, d.active()) >= 0);
        QVERIFY(d.validTree());
        // La boîte montre les verrous du calque sélectionné le plus haut, et OK les donne à tous en une étape (PhotoCraft #30761).
        auto* other = w.newDocument(32, 32, true);
        s = other->session();
        s->addLayer();
        s->addLayer();
        s->addLayer();
        s->setLayerLocks(1, img::LockPosition);
        s->setActiveLayer(3);
        s->doc().setLayerSelected(1, true);
        emit s->layersChanged();
        const int count = s->history().count();
        bool topmost = true; // le calque 3 n'a pas de verrou
        const auto dialog = [&](bool apply) {
            QTimer::singleShot(0, &w, [&topmost, apply] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                auto* nesting = dlg->findChild<QCheckBox*>(QStringLiteral("lockAutoNest"));
                auto* all = dlg->findChild<QCheckBox*>(QStringLiteral("lockAll"));
                QVERIFY(nesting && all && nesting->isEnabled());
                for (const QCheckBox* box : dlg->findChildren<QCheckBox*>()) topmost = topmost && box->checkState() == Qt::Unchecked;
                all->click();
                QVERIFY(!nesting->isEnabled());
                all->click();
                nesting->click();
                if (apply) dlg->accept();
                else dlg->reject();
            });
            w.command(QStringLiteral("layer.lockLayers"))->trigger();
        };
        dialog(false);
        QVERIFY(topmost);
        QCOMPARE(s->history().count(), count);
        dialog(true);
        QCOMPARE(s->history().count(), count + 1);
        QCOMPARE(s->doc().layer(1).locks, img::LockAutoNest);
        QCOMPARE(s->doc().layer(2).locks, 0);
        QCOMPARE(s->doc().layer(3).locks, img::LockAutoNest);
        QCOMPARE(w.tools().tool, Tool::Move);
        s->undo();
        QCOMPARE(s->doc().layer(1).locks, img::LockPosition);
        QCOMPARE(s->doc().layer(3).locks, 0);
    }

    // Plusieurs calques sélectionnés : mode, opacité, fond et verrous du panneau changent chacun d'eux, en un état
    void selectedLayersSettings()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        s->addLayer();
        s->addLayer();
        s->addLayer();
        QCOMPARE(d.layerCount(), 4);
        s->setActiveLayer(3);
        d.setLayerSelected(1, true); // calques 1 et 3, pas 2 ni l'arrière-plan
        emit s->layersChanged();
        auto* panel = w.findChild<LayersPanel*>();
        const int states = s->history().count();
        QComboBox* blend = nullptr;
        for (QComboBox* c : panel->findChildren<QComboBox*>())
            if (c->findData(static_cast<int>(img::BlendMode::Multiply)) >= 0) blend = c;
        QVERIFY(blend);
        blend->setCurrentIndex(blend->findData(static_cast<int>(img::BlendMode::Multiply)));
        emit blend->activated(blend->currentIndex());
        QCOMPARE(d.layer(1).blend, img::BlendMode::Multiply);
        QCOMPARE(d.layer(3).blend, img::BlendMode::Multiply);
        QCOMPARE(d.layer(2).blend, img::BlendMode::Normal);
        QCOMPARE(s->history().count(), states + 1);
        QList<QSpinBox*> spins = panel->findChildren<QSpinBox*>();
        QVERIFY(spins.size() >= 2);
        spins[0]->setValue(40); // Opacité
        QTRY_COMPARE(s->history().count(), states + 2);
        QCOMPARE(d.layer(1).opacity, 102);
        QCOMPARE(d.layer(3).opacity, 102);
        QCOMPARE(d.layer(2).opacity, 255);
        spins[1]->setValue(50); // Fond
        QTRY_COMPARE(s->history().count(), states + 3);
        QCOMPARE(d.layer(1).fillOpacity, 127);
        QCOMPARE(d.layer(3).fillOpacity, 127);
        QCOMPARE(d.layer(2).fillOpacity, 255);
        // Verrouiller la position : les deux
        QToolButton* lockPosition = nullptr;
        for (QToolButton* b : panel->findChildren<QToolButton*>())
            if (b->toolTip() == QStringLiteral("Verrouiller la position")) lockPosition = b;
        QVERIFY(lockPosition);
        lockPosition->click();
        QVERIFY((d.layer(1).locks & img::LockPosition) && (d.layer(3).locks & img::LockPosition));
        QVERIFY(!(d.layer(2).locks & img::LockPosition));
        QCOMPARE(s->history().count(), states + 4);
    }

    void layerLocks()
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
        const auto pixel = [&](int x, int y) { return s->render().pixelColor(x, y); };
        const auto layer = [&] { return s->doc().activeLayer(); };
        const auto button = [&](const QString& tip) {
            for (QToolButton* b : w.findChild<LayersPanel*>()->findChildren<QToolButton*>())
                if (b->toolTip() == tip) return b;
            return static_cast<QToolButton*>(nullptr);
        };
        const QColor white(255, 255, 255), red(255, 0, 0), blue(0, 0, 255);

        // Carré rouge de 40 px en (100, 100) sur le calque 1, transparent ailleurs
        w.tools().foreground = red;
        w.setTool(Tool::RectMarquee);
        drag(at(100, 100), at(140, 140));
        QTest::keyClick(&w, Qt::Key_Backspace, Qt::AltModifier);
        s->deselect();

        // Pixels transparents verrouillés : le pinceau ne colore que le carré
        QToolButton* transparency = button(QStringLiteral("Verrouiller les pixels transparents"));
        auto* nesting = button(QStringLiteral("Empêcher l'imbrication automatique dans les plans de travail"));
        QTRY_VERIFY(transparency && transparency->isEnabled() && nesting && nesting->isEnabled());
        transparency->click();
        QCOMPARE(layer()->locks, uint8_t(img::LockTransparency));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Verrouillage du calque"));
        w.tools().foreground = blue;
        w.tools().brush.size = 300;
        w.tools().brush.hardness = 1;
        w.setTool(Tool::Brush);
        drag(at(120, 120), at(121, 120));
        QCOMPARE(pixel(120, 120), blue);
        QCOMPARE(pixel(200, 200), white);
        QCOMPARE(layer()->pixelAt(200, 200).a, uint8_t(0));
        s->undo();
        transparency->click();
        QCOMPARE(layer()->locks, uint8_t(0));

        // Pixels de l'image verrouillés : pas de peinture, Remplir est refusé avec un message
        button(QStringLiteral("Verrouiller les pixels de l'image"))->click();
        const int before = s->history().index();
        drag(at(120, 120), at(121, 120));
        QCOMPARE(pixel(120, 120), red);
        QTimer::singleShot(0, &w, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        w.command(QStringLiteral("edit.fill"))->trigger();
        QCOMPARE(s->history().index(), before);
        // Le masque reste modifiable
        w.command(QStringLiteral("layer.layerMask.revealAll"))->trigger();
        QVERIFY(s->editingMask() && !s->targetLocked());
        s->undo();
        button(QStringLiteral("Verrouiller les pixels de l'image"))->click();

        // Position verrouillée : l'outil Déplacement et les flèches ne bougent rien
        button(QStringLiteral("Verrouiller la position"))->click();
        w.setTool(Tool::Move);
        drag(at(120, 120), at(220, 120));
        // La sélection automatique ne prend pas un calque à la position verrouillée : l'appui désélectionne les calques
        // et commence un rectangle de sélection des calques, qui ne touche aucun calque déplaçable (PhotoCraft)
        QVERIFY(!s->doc().hasActive());
        s->setActiveLayer(1);
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Right);
        QCOMPARE(layer()->x, 0);
        QCOMPARE(pixel(120, 120), red);
        button(QStringLiteral("Verrouiller la position"))->click();

        // Tout verrouiller : les autres verrous sont cochés et grisés, le mode et l'opacité aussi
        button(QStringLiteral("Tout verrouiller"))->click();
        QVERIFY(layer()->pixelsLocked() && layer()->positionLocked() && layer()->transparencyLocked());
        QTRY_VERIFY(!button(QStringLiteral("Verrouiller la position"))->isEnabled());
        QVERIFY(button(QStringLiteral("Verrouiller la position"))->isChecked());
        QVERIFY(!nesting->isEnabled() && nesting->isChecked());
        QComboBox* blend = nullptr;
        for (QComboBox* c : w.findChild<LayersPanel*>()->findChildren<QComboBox*>())
            if (c->toolTip() == QStringLiteral("Définir le mode de fusion du calque")) blend = c;
        QVERIFY(blend && !blend->isEnabled());
        s->setLayerOpacity(s->doc().active(), 50);
        QCOMPARE(layer()->opacity, uint8_t(255));

        // Calque › Verrouiller les calques (Ctrl+/) : tout décocher
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            for (QCheckBox* c : dlg->findChildren<QCheckBox*>()) c->setChecked(false);
            dlg->accept();
        });
        w.command(QStringLiteral("layer.lockLayers"))->trigger();
        QCOMPARE(layer()->locks, uint8_t(0));
        QTRY_VERIFY(button(QStringLiteral("Verrouiller la position"))->isEnabled());

        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }


    // Tout verrouiller (PhotoCraft #25704, #12040, #3132) : les dix effets grisés, les autres commandes de style permises ; un
    // clic sur un texte verrouillé alerte ; un texte en cours de saisie est validé avant le verrou, ou ne change plus
    void lockAllStylesAndTyping()
    {
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        Session* s = w.currentSession();
        img::Document& d = s->doc();
        s->addLayer();
        const int target = d.active();
        const std::vector<const char*> effects{"bevelEmboss", "stroke", "innerShadow", "innerGlow", "satin", "colorOverlay", "gradientOverlay", "patternOverlay", "outerGlow", "dropShadow"};
        const auto act = [&](const char* id) { return w.command(QStringLiteral("layer.layerStyle.") + QLatin1String(id)); };
        const auto lock = [&](uint8_t own, uint8_t group) {
            d.layer(target).locks = own, d.layer(target).groupLocks = group;
            emit s->layersChanged();
            QApplication::processEvents();
        };
        img::LayerStyle style;
        style.items.push_back({.kind = img::FxKind::Stroke});
        QVERIFY(s->setLayerStyle(target, style, QStringLiteral("Style")));
        act("copyLayerStyle")->trigger();
        for (const auto& [own, group, live] : {std::tuple{int(img::LockAll), 0, false}, {int(img::LockPixels | img::LockPosition | img::LockTransparency), 0, true}, {0, int(img::LockAll), true}, {0, 0, true}}) {
            lock(uint8_t(own), uint8_t(group));
            for (const char* id : effects) QVERIFY2(act(id)->isEnabled() == live, id);
            for (const char* id : {"blendingOptions", "copyLayerStyle", "pasteLayerStyle", "clear", "hideAllEffects", "scaleEffects"}) QVERIFY2(act(id)->isEnabled(), id);
        }
        // Plusieurs calques sélectionnés grisent Copier, Créer des calques et Éclairage global (PhotoCraft #30520)
        QVERIFY(act("copyLayerStyle")->isEnabled() && act("createLayer")->isEnabled() && act("globalLight")->isEnabled());
        s->addLayer();
        const int second = d.active();
        QVERIFY(s->setLayerStyle(second, style, QStringLiteral("Style")));
        s->setLayerSelection({target, second}, target);
        QApplication::processEvents();
        for (const char* id : {"copyLayerStyle", "createLayer", "globalLight"}) QVERIFY2(!act(id)->isEnabled(), id);
        for (const char* id : {"pasteLayerStyle", "clear", "hideAllEffects"}) QVERIFY2(act(id)->isEnabled(), id);
        s->undo();
        s->undo();
        s->setLayerSelection({target}, target);
        QApplication::processEvents();
        for (const char* id : {"copyLayerStyle", "createLayer", "globalLight"}) QVERIFY2(act(id)->isEnabled(), id);
        lock(img::LockAll, 0);
        QVERIFY(act("stroke")->isChecked()); // la coche reste
        act("hideAllEffects")->trigger();
        QVERIFY(!d.layer(target).style->enabled);
        QVERIFY(s->setEffectVisible(target, -1, true) && d.layer(target).style->enabled);
        // Options de fusion : la boîte s'ouvre, OK est refusé
        int states = s->history().count();
        const uint8_t opacity = d.layer(target).opacity;
        bool seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<LayerStyleDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            seen = true;
            dlg->showEffect(img::FxKind::DropShadow, true);
            dlg->accept();
        });
        act("blendingOptions")->trigger();
        QVERIFY(seen && s->history().count() == states && d.layer(target).opacity == opacity);
        QVERIFY(d.layer(target).style->items.size() == 1 && w.statusBar()->currentMessage().contains(QStringLiteral("verrouillé")));
        // Une action ne change pas non plus les effets ; effacer le style reste permis
        QTimer closer;
        connect(&closer, &QTimer::timeout, &w, [] {
            if (auto* box = qobject_cast<QDialog*>(QApplication::activeModalWidget())) box->reject();
        });
        closer.start(20);
        img::LayerStyle other = style;
        other.items.front().kind = img::FxKind::Satin;
        w.findChild<ActionsPanel*>()->playSteps({{.command = std::string(img::kActionPhotoshopStep), .values = {img::atn::value(img::atn::styleOp(other))}}});
        closer.stop();
        QVERIFY(d.layer(target).style->items.front().kind == img::FxKind::Stroke && s->history().count() == states);
        act("clear")->trigger();
        QVERIFY(!d.layer(target).style || d.layer(target).style->items.empty());
        lock(0, 0);

        // Texte
        w.setTool(Tool::Type);
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        QTest::mouseClick(c, Qt::LeftButton, {}, at(60, 100));
        QTest::keyClicks(c, QStringLiteral("Texte"));
        QVERIFY(c->isEditingText());
        const int text = d.active();
        states = s->history().count();
        s->setSelectedLock(img::LockAll, true); // validé, nommé, puis verrouillé
        QVERIFY(!c->isEditingText() && d.layer(text).name == "Texte" && (d.layer(text).locks & img::LockAll));
        QCOMPARE(s->history().count(), states + 2);
        const img::Rect ink = img::contentBounds(d.layer(text));
        const QPoint on = at(ink.x + ink.w / 2.0, ink.y + ink.h / 2.0);
        const auto click = [&](QPoint p) {
            QTest::mousePress(c, Qt::LeftButton, {}, p);
            QString said;
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                said = box->text();
                box->accept();
                QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            }
            QTest::mouseRelease(c, Qt::LeftButton, {}, p);
            return said;
        };
        s->setActiveLayer(target);
        states = s->history().count();
        QCOMPARE(click(on), QStringLiteral("Impossible d'utiliser l'outil Texte, car le calque est verrouillé."));
        QVERIFY(d.active() == text && !c->isEditingText() && s->history().count() == states);
        // Ailleurs, un texte neuf ; un clic sur le texte verrouillé ne fait alors que le valider
        QVERIFY(click(at(60, 220)).isEmpty() && c->isEditingText());
        QTest::keyClicks(c, QStringLiteral("Autre"));
        QVERIFY(click(on).isEmpty() && !c->isEditingText());
        QCOMPARE(d.layer(text).text->text, std::string("Texte"));
        // Position verrouillée seule : la saisie reste permise
        s->setActiveLayer(text);
        s->setSelectedLocks(img::LockAll | img::LockPosition, img::LockPosition);
        QVERIFY(click(on).isEmpty() && c->isEditingText());
        // Verrouillé pendant qu'on le reprend : ouvert, mais plus rien ne s'y tape
        s->setSelectedLock(img::LockAll, true);
        QVERIFY(c->isEditingText());
        QTest::keyClicks(c, QStringLiteral("xyz"));
        QTest::keyClick(c, Qt::Key_Backspace);
        QCOMPARE(c->editedText(), QStringLiteral("Texte"));
        QCOMPARE(d.layer(text).text->text, std::string("Texte"));
        c->commitText();
        QCOMPARE(d.layer(text).text->text, std::string("Texte"));
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    void layerGroups()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        canvas->session()->addLayer(); // comme dans Photoshop, un nouveau document n'a que l'arrière-plan
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QVERIFY(list);
        const auto names = [&] {
            QStringList out;
            for (const img::Layer& l : d.layers()) out << QString(l.depth, QLatin1Char('-')) + QString::fromStdString(l.name) + (l.group ? QStringLiteral("/") : QString());
            return out.join(QLatin1Char(' '));
        };
        const auto rowOf = [&](const QString& name) {
            for (int r = 0; r < list->count(); ++r)
                if (list->item(r)->text() == name) return r;
            return -1;
        };
        // Clic dans la ligne d'un calque, à droite (sur le nom), avec des touches
        const auto clickRow = [&](const QString& name, Qt::KeyboardModifiers mods = {}, int x = -1) {
            QApplication::processEvents(); // la liste est reconstruite après coup
            QTRY_VERIFY(rowOf(name) >= 0);
            const QRect r = list->visualItemRect(list->item(rowOf(name)));
            QTest::mouseClick(list->viewport(), Qt::LeftButton, mods, {x < 0 ? r.right() - 40 : r.left() + x, r.center().y()});
            QApplication::processEvents();
            QApplication::processEvents();
        };
        const auto pixel = [&](int x, int y) { return s->render().pixelColor(x, y); };
        const auto answer = [&](const QString& button) {
            QTimer::singleShot(0, &w, [button] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                for (QAbstractButton* b : box->buttons())
                    if (b->text() == button) b->click();
            });
        };

        // Deux calques : rouge partout, bleu à droite, au-dessus de l'arrière-plan blanc (« Calque 1 » existe déjà)
        s->fill(img::Rgba8{255, 0, 0, 255}, {}, QStringLiteral("rouge"));
        s->renameLayer(d.active(), QStringLiteral("rouge"));
        s->addLayer();
        s->renameLayer(d.active(), QStringLiteral("bleu"));
        s->combineSelection(img::Mask::rect(200, 100, {100, 0, 100, 100}), img::Mask::Op::Replace, QStringLiteral("sel"));
        s->fill(img::Rgba8{0, 0, 255, 255}, {}, QStringLiteral("bleu"));
        s->deselect();
        QCOMPARE(names(), QStringLiteral("Arrière-plan rouge bleu"));

        // Ctrl + clic sur « rouge » : les deux calques sont sélectionnés, puis Ctrl+G les associe
        clickRow(QStringLiteral("rouge"), Qt::ControlModifier);
        QCOMPARE(d.selectedLayers(), (std::vector<int>{1, 2}));
        QCOMPARE(QString::fromStdString(d.activeLayer()->name), QStringLiteral("rouge"));
        w.command(QStringLiteral("layer.groupLayers"))->trigger();
        QCOMPARE(names(), QStringLiteral("Arrière-plan -rouge -bleu Groupe 1/"));
        QVERIFY(d.activeLayer()->group && d.activeLayer()->blend == img::BlendMode::PassThrough);
        QCOMPARE(w.command(QStringLiteral("layer.groupLayers"))->shortcut(), QKeySequence(QStringLiteral("Ctrl+G")));
        QCOMPARE(pixel(50, 50), QColor(255, 0, 0));
        // Fermé quand il prend plusieurs calques (PhotoCraft #18492) ; ouvert, le panneau montre son contenu en retrait, et
        // le mode Passe-transmission
        QTRY_COMPARE(list->count(), 2);
        s->setGroupExpanded(d.active(), true);
        QTRY_COMPARE(list->count(), 4);
        QCOMPARE(list->item(0)->text(), QStringLiteral("Groupe 1"));
        QComboBox* blend = nullptr;
        for (QComboBox* c : w.findChild<LayersPanel*>()->findChildren<QComboBox*>())
            if (c->toolTip() == QStringLiteral("Définir le mode de fusion du calque")) blend = c;
        QTRY_COMPARE(blend->currentText(), QStringLiteral("Passe-transmission"));

        // Fermer le groupe par son triangle : ses calques disparaissent de la liste
        clickRow(QStringLiteral("Groupe 1"), {}, 30 + 6 + 4);
        QTRY_COMPARE(list->count(), 2);
        QVERIFY(!d.activeLayer()->expanded);
        clickRow(QStringLiteral("Groupe 1"), {}, 30 + 6 + 4);
        QTRY_COMPARE(list->count(), 4);

        // Masquer le groupe masque son contenu ; on ne peut pas y peindre
        s->setLayerVisible(d.active(), false);
        QCOMPARE(pixel(50, 50), QColor(255, 255, 255));
        s->setLayerVisible(d.active(), true);
        QTimer::singleShot(0, &w, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        const int before = s->history().index();
        w.command(QStringLiteral("edit.fill"))->trigger();
        QCOMPARE(s->history().index(), before);
        QVERIFY(!w.command(QStringLiteral("edit.fill"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("edit.freeTransform"))->isEnabled()); // tout le contenu, comme Photoshop

        // L'outil Déplacement bouge tout le groupe
        w.setTool(Tool::Move);
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
        QCOMPARE(d.layer(1).x, 10);
        QCOMPARE(d.layer(2).x, 10);
        QCOMPARE(pixel(5, 50), QColor(255, 255, 255));
        s->undo();

        // Mode Produit : le groupe est fusionné à part, comme un calque
        s->setLayerBlend(d.active(), img::BlendMode::Multiply);
        QCOMPARE(pixel(50, 50), QColor(255, 0, 0));
        s->undo();

        // « bleu » descend d'un cran dans le groupe, puis en sort par le bas
        clickRow(QStringLiteral("bleu"));
        QCOMPARE(QString::fromStdString(d.activeLayer()->name), QStringLiteral("bleu"));
        w.command(QStringLiteral("layer.arrange.sendBackward"))->trigger();
        QCOMPARE(names(), QStringLiteral("Arrière-plan -bleu -rouge Groupe 1/"));
        w.command(QStringLiteral("layer.arrange.sendBackward"))->trigger();
        QCOMPARE(names(), QStringLiteral("Arrière-plan bleu -rouge Groupe 1/"));
        // Glisser dans la liste : « bleu » posé juste sous la ligne du groupe entre en haut du groupe
        QTRY_COMPARE(list->item(2)->text(), QStringLiteral("bleu")); // la liste a suivi la pile
        QVERIFY(list->model()->moveRow({}, rowOf(QStringLiteral("bleu")), {}, rowOf(QStringLiteral("Groupe 1")) + 1));
        QTRY_COMPARE(names(), QStringLiteral("Arrière-plan -rouge -bleu Groupe 1/"));
        // Masque vectoriel d'un groupe : Calque › Masque vectoriel › Tout masquer découpe tout son contenu
        clickRow(QStringLiteral("Groupe 1"));
        QCOMPARE(w.command(QStringLiteral("layer.delete"))->text(), QStringLiteral("Groupe"));
        QVERIFY(w.command(QStringLiteral("layer.vectorMask.hideAll"))->isEnabled());
        w.command(QStringLiteral("layer.vectorMask.hideAll"))->trigger();
        QVERIFY(d.activeLayer()->group && d.activeLayer()->vmask && d.activeLayer()->vmask->inverted);
        QCOMPARE(pixel(5, 50), QColor(255, 255, 255)); // le rouge du groupe est caché
        QVERIFY(!w.command(QStringLiteral("layer.vectorMask.hideAll"))->isEnabled() && w.command(QStringLiteral("layer.vectorMask.delete"))->isEnabled());
        s->undo();
        QVERIFY(!d.activeLayer()->vmask);
        QCOMPARE(pixel(5, 50), QColor(255, 0, 0));
        // Un fond de couleur unie qui en a un est une forme : tout le sous-menu est grisé, pas celui d'un dégradé (PhotoCraft #30656)
        for (const auto kind : {img::FillContent::Kind::Solid, img::FillContent::Kind::Gradient}) {
            const int step = s->history().index();
            s->newFillLayer(img::FillContent{.kind = kind}, QStringLiteral("fond"), QStringLiteral("fond"), img::BlendMode::Normal, 100, false, false);
            w.command(QStringLiteral("layer.vectorMask.revealAll"))->trigger();
            QVERIFY(d.activeLayer()->vmask);
            for (const char* id : {"layer.vectorMask.delete", "layer.vectorMask.enabled", "layer.vectorMask.linked"})
                QCOMPARE(w.command(QLatin1String(id))->isEnabled(), kind != img::FillContent::Kind::Solid);
            while (s->history().index() > step) s->undo();
        }
        // Plusieurs calques sélectionnés glissés ensemble : ils arrivent l'un sur l'autre, en une étape d'historique
        clickRow(QStringLiteral("rouge"));
        clickRow(QStringLiteral("bleu"), Qt::ControlModifier);
        QVERIFY(d.isSelected(1) && d.isSelected(2));
        const int steps = s->history().index();
        QVERIFY(list->model()->moveRow({}, rowOf(QStringLiteral("bleu")), {}, rowOf(QStringLiteral("Groupe 1"))));
        QTRY_COMPARE(names(), QStringLiteral("Arrière-plan Groupe 1/ rouge bleu"));
        QCOMPARE(s->history().index(), steps + 1);
        s->undo();
        QCOMPARE(names(), QStringLiteral("Arrière-plan -rouge -bleu Groupe 1/"));
        // Alt + glisser : leurs copies, posées sur l'arrière-plan
        clickRow(QStringLiteral("rouge"));
        clickRow(QStringLiteral("bleu"), Qt::ControlModifier);
        QVERIFY(d.isSelected(1) && d.isSelected(2));
        QVERIFY(s->moveSelectedBlocks(0, false, 0, true));
        QCOMPARE(names(), QStringLiteral("Arrière-plan rouge copie bleu copie -rouge -bleu Groupe 1/"));
        s->undo();
        QTRY_COMPARE(list->item(1)->text(), QStringLiteral("bleu"));

        // Dissocier un calque d'un groupe le fait sortir ; dissocier le groupe le dissout
        w.command(QStringLiteral("layer.ungroupLayers"))->trigger();
        QCOMPARE(names(), QStringLiteral("Arrière-plan -rouge Groupe 1/ bleu"));
        s->undo();
        clickRow(QStringLiteral("Groupe 1"));
        w.command(QStringLiteral("layer.ungroupLayers"))->trigger();
        QCOMPARE(names(), QStringLiteral("Arrière-plan rouge bleu"));
        s->undo();

        // Nouveau groupe par le menu au-dessus du groupe actif, même ouvert.
        clickRow(QStringLiteral("Groupe 1"));
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            dlg->findChild<QLineEdit*>()->setText(QStringLiteral("Dessus"));
            dlg->accept();
        });
        w.command(QStringLiteral("layer.new.group"))->trigger();
        QCOMPARE(names(), QStringLiteral("Arrière-plan -rouge -bleu Groupe 1/ Dessus/"));
        s->undo();

        // Fusionner le groupe : un seul calque, même image
        clickRow(QStringLiteral("Groupe 1"));
        QCOMPARE(w.command(QStringLiteral("layer.mergeLayers"))->text(), QStringLiteral("Fusionner le groupe"));
        const QImage image = s->render();
        w.command(QStringLiteral("layer.mergeLayers"))->trigger();
        QCOMPARE(names(), QStringLiteral("Arrière-plan Groupe 1"));
        QCOMPARE(s->render(), image);
        s->undo();

        // Supprimer le groupe seul : son contenu reste ; le groupe et son contenu : tout part
        clickRow(QStringLiteral("Groupe 1"));
        answer(QStringLiteral("Groupe seulement"));
        w.command(QStringLiteral("layer.delete"))->trigger();
        QCOMPARE(names(), QStringLiteral("Arrière-plan rouge bleu"));
        s->undo();
        clickRow(QStringLiteral("Groupe 1"));
        answer(QStringLiteral("Groupe et contenu"));
        w.command(QStringLiteral("layer.delete"))->trigger();
        QCOMPARE(names(), QStringLiteral("Arrière-plan"));
        s->undo();

        // Maj + clic : plage de calques, puis Fusionner les calques
        clickRow(QStringLiteral("rouge"));
        clickRow(QStringLiteral("bleu"), Qt::ShiftModifier);
        QCOMPARE(d.selectedLayers(), (std::vector<int>{1, 2}));
        QCOMPARE(w.command(QStringLiteral("layer.mergeLayers"))->text(), QStringLiteral("Fusionner les calques"));
        w.command(QStringLiteral("layer.mergeLayers"))->trigger();
        QCOMPARE(names(), QStringLiteral("Arrière-plan -bleu Groupe 1/"));
        QCOMPARE(s->render(), image);
        s->undo();
        // Capture : groupe ouvert, calques en retrait, deux calques sélectionnés, cadenas
        clickRow(QStringLiteral("rouge"));
        clickRow(QStringLiteral("bleu"), Qt::ControlModifier);
        s->setLayerLocks(1, img::LockPosition);
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
            QApplication::processEvents();
            w.grab().save(shots + QStringLiteral("/groupes.png"));
        }
        s->undo();
        clickRow(QStringLiteral("rouge"));
        clickRow(QStringLiteral("bleu"), Qt::ShiftModifier);
        w.command(QStringLiteral("layer.mergeLayers"))->trigger();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Fusionner les calques"));

        // Le fichier natif garde les groupes
        s->undo();
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("groupes.imagine"));
        QString error;
        QVERIFY2(s->writeNative(path, error), qPrintable(error));
        QVERIFY(w.openFile(path));
        Session* back = w.currentSession();
        QVERIFY(back != s);
        QCOMPARE(back->doc().layerCount(), 4);
        QVERIFY(back->doc().isGroup(3) && back->doc().depth(1) == 1);
        QCOMPARE(back->render(), image);

        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }


    void homeScreen()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        MainWindow w;
        w.resize(1200, 780);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* home = w.findChild<HomeScreen*>();
        auto* options = w.findChild<OptionsBar*>();
        auto* area = w.findChild<DocumentArea*>();
        auto* button = options->findChild<QToolButton*>(QStringLiteral("homeButton"));
        auto* goHome = w.command(QStringLiteral("window.home"));
        QVERIFY(home && home->isVisible() && button && goHome && goHome->isEnabled());
        QVERIFY(!options->isVisible() && !w.toolBox()->isVisible() && !w.statusBar()->isVisible() && !area->isVisible());
        QVERIFY(w.menuBar()->isVisible());
        QVERIFY(home->findChild<QToolButton*>(QStringLiteral("homeDrop"))->isVisible());
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) w.grab().save(dir + QStringLiteral("/accueil.png"));

        QTest::keyClick(&w, Qt::Key_Escape);
        QVERIFY(!home->isVisible() && area->isVisible() && button->isVisible());
        QVERIFY(Preferences::load().autoShowHome);
        button->click();
        QVERIFY(home->isVisible());
        // L'annulation laisse l'accueil en place. Les deux actions passent par les vraies boîtes.
        for (const QString& name : {QStringLiteral("homeNew"), QStringLiteral("homeOpen"), QStringLiteral("homeDrop")}) {
            bool correct = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                correct = name == QLatin1String("homeNew") ? dlg->windowTitle() == QStringLiteral("Nouveau document") : qobject_cast<QFileDialog*>(dlg) != nullptr;
                dlg->reject();
            });
            home->findChild<QToolButton*>(name)->click();
            QVERIFY(correct && home->isVisible() && !w.currentCanvas());
        }
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));

        auto* canvas = w.newDocument(60, 40, true);
        QVERIFY(canvas && canvas->isVisible() && !home->isVisible());
        QVERIFY(options->isVisible() && w.toolBox()->isVisible() && w.statusBar()->isVisible());
        canvas->session()->addLayer();
        button->click();
        QVERIFY(home->isVisible() && !canvas->isVisible());
        home->findChild<QToolButton*>(QStringLiteral("homeLink"))->click();
        QCOMPARE(w.currentCanvas(), canvas);
        QVERIFY(canvas->isVisible() && canvas->session()->isModified());
        goHome->trigger();
        QVERIFY(home->isVisible());
        QTest::keyClick(home, Qt::Key_Escape);
        QVERIFY(canvas->isVisible());
        QTRY_VERIFY(canvas->hasFocus());
        w.toolBox()->hide();
        goHome->trigger();
        home->findChild<QToolButton*>(QStringLiteral("homeBack"))->click();
        QVERIFY(options->isVisible() && !w.toolBox()->isVisible());
        w.toolBox()->show();

        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("affiche.imagine"));
        QVERIFY(w.writeFile(canvas, path));
        auto* other = w.newDocument(20, 20, true);
        QVERIFY(other);
        goHome->trigger();
        auto* grid = home->findChild<QListView*>(QStringLiteral("homeGrid"));
        QVERIFY(grid->isVisible());
        QCOMPARE(grid->model()->rowCount(), 1);
        const auto idx = grid->model()->index(0, 0);
        QVERIFY(!idx.data(Qt::DecorationRole).value<QPixmap>().isNull());
        QTest::mouseClick(grid->viewport(), Qt::LeftButton, {}, grid->visualRect(idx).center());
        QCOMPARE(w.currentCanvas(), canvas); // revient au document ouvert sans le dupliquer
        QCOMPARE(area->count(), 2);
        QVERIFY(!home->isVisible());
        w.command(QStringLiteral("file.closeAll"))->trigger();
        QVERIFY(home->isVisible());
        QCOMPARE(area->count(), 0);
        QTRY_VERIFY(!grid->model()->index(0, 0).data(Qt::DecorationRole).value<QPixmap>().isNull());
        grid->setCurrentIndex(grid->model()->index(0, 0));
        QTest::keyClick(grid, Qt::Key_Return);
        QVERIFY(!home->isVisible() && w.currentSession());
        QCOMPARE(w.currentSession()->path(), path);
        w.close();
    }

    // Au redémarrage, la disposition enregistrée remplace une fenêtre flottante par un panneau
    // ancré. ADS la détruit pendant que l'accueil est visible, avant le premier clic sur une vignette.
    void homeRestoredLayout()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("vignette.png"));
        QImage image(80, 60, QImage::Format_RGB32);
        image.fill(Qt::blue);
        QVERIFY(image.save(path));
        int floatingCount = 0;
        {
            MainWindow w;
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            QVERIFY(w.openFile(path));
            auto* dm = w.findChild<ads::CDockManager*>();
            auto* styles = dm->findDockWidget(QStringLiteral("styles"));
            QVERIFY(styles && styles->dockContainer()->isFloating());
            floatingCount = dm->floatingWidgets().size();
            dm->addDockWidget(ads::RightDockWidgetArea, styles);
            styles->toggleView(true);
            QTRY_COMPARE(dm->floatingWidgets().size(), floatingCount - 1);
            QVERIFY(w.close());
        }
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* dm = w.findChild<ads::CDockManager*>();
        auto* grid = w.findChild<QListView*>(QStringLiteral("homeGrid"));
        QVERIFY(grid && grid->isVisible());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCOMPARE(dm->floatingWidgets().size(), floatingCount - 1);
        const auto idx = grid->model()->index(0, 0);
        QTRY_VERIFY(!idx.data(Qt::DecorationRole).value<QPixmap>().isNull());
        QTest::mouseClick(grid->viewport(), Qt::LeftButton, {}, grid->visualRect(idx).center());
        QVERIFY(w.currentCanvas() && w.currentCanvas()->isVisible());
        QCOMPARE(w.currentSession()->path(), path);
        auto* styles = dm->findDockWidget(QStringLiteral("styles"));
        QVERIFY(styles && styles->isVisible() && !styles->dockContainer()->isFloating());
        QVERIFY(w.close());
    }

    void homeDiskPreviews()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        HomeScreen home;
        auto* grid = home.findChild<QListView*>(QStringLiteral("homeGrid"));
        QVERIFY(grid);
        auto* model = grid->model();
        const auto checkPreview = [&](const QString& path, QSize expected) {
            home.setRecent({path}, {}, {});
            // La taille est renseignée en même temps que l'aperçu, y compris si le décodage a échoué.
            QTRY_VERIFY(model->index(0, 3).data().toString() != QStringLiteral("—"));
            const QImage image = model->index(0, 0).data(Qt::DecorationRole).value<QPixmap>().toImage();
            if (expected.isEmpty()) {
                QVERIFY(image.isNull());
                return;
            }
            QCOMPARE(image.size(), expected);
            const QColor blue = image.pixelColor(image.width() / 4, image.height() / 2);
            QVERIFY(blue.blue() >= 250 && blue.red() <= 5 && blue.green() <= 5);
            if (expected.width() == 256) QCOMPARE(image.pixelColor(image.width() * 3 / 4, image.height() / 2), QColor(255, 0, 0, 128));
        };
        img::Document doc(512, 128);
        doc.addLayer("Bleu");
        doc.layer(0).pixels.fillRect({0, 0, 256, 128}, {0, 0, 255, 255});
        doc.addLayer("Rouge");
        doc.layer(1).pixels.fillRect({256, 0, 256, 128}, {128, 0, 0, 128});
        doc.deselectLayers(); // bloc HEAD allongé d'un octet
        Session session(doc, QStringLiteral("Ouvrir"));
        const QString native = dir.filePath(QStringLiteral("calques.imagine"));
        QString error;
        QVERIFY2(session.writeNative(native, error), qPrintable(error));
        img::Document back;
        QVERIFY(Session::readNative(native, back, error));
        QVERIFY(!back.hasActive() && back.layerCount() == 2);
        QFile file(native);
        QVERIFY(file.open(QIODevice::ReadWrite));
        const QByteArray bytes = file.readAll();
        const qsizetype thumb = bytes.indexOf("THMB");
        QVERIFY(thumb > 0 && bytes.mid(thumb + 12, 4) == "\x89PNG");
        // Fichier creux au-delà du budget de lecture. Seule la vignette peut être affichée.
        constexpr qint64 large = (64LL << 20) + 1;
        QVERIFY(file.resize(large));
        file.close();
        checkPreview(native, {256, 64});
        QVERIFY(file.open(QIODevice::ReadWrite));
        QVERIFY(file.resize(bytes.size()) && file.seek(thumb + 12) && file.write("xxxx", 4) == 4);
        file.close();
        checkPreview(native, {256, 64}); // le PNG abîmé est ignoré, les calques sont relus

        const QString psd = dir.filePath(QStringLiteral("calques.psd"));
        QVERIFY(psdfiles::write(psd, doc, error));
        QVERIFY(QFile::resize(psd, large));
        checkPreview(psd, {160, 40}); // priorité au JPEG, même au-delà de 64 Mio
        QSettings().setValue(QStringLiteral("prefs/imagePreviews"), 1);
        QVERIFY(session.writeNative(native, error));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(!file.readAll().contains("THMB"));
        file.close();
        checkPreview(native, {256, 64}); // fichier sans vignette, comme dans les versions précédentes
        for (const QString& name : {QStringLiteral("sans.psd"), QStringLiteral("sans.psb")}) {
            const QString path = dir.filePath(name);
            QVERIFY(psdfiles::write(path, doc, error, nullptr, true));
            checkPreview(path, {256, 64});
            QVERIFY(QFile::resize(path, large));
            checkPreview(path, {});
            QVERIFY(psdfiles::write(path, doc, error, nullptr, false));
            checkPreview(path, {}); // ni JPEG ni image fusionnée véritable
        }
    }

    // Sans document ouvert, Ctrl+V fait un document de l'image du presse-papiers
    // La vignette d'un fichier récent est gardée d'un démarrage à l'autre, tant que le fichier ne change pas, et s'en va avec
    // lui de la liste (PhotoCraft #33476)
    void homeStoredPreviews()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("photo.png")), folder = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/recents");
        QDir(folder).removeRecursively();
        const auto clean = qScopeGuard([&] { QDir(folder).removeRecursively(); });
        QImage image(64, 32, QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(path));
        const auto shown = [&] {
            HomeScreen home;
            auto* model = home.findChild<QListView*>(QStringLiteral("homeGrid"))->model();
            home.setRecent({path}, {}, {});
            if (!QTest::qWaitFor([&] { return model->index(0, 3).data().toString() != QStringLiteral("—"); })) return QColor();
            return model->index(0, 0).data(Qt::DecorationRole).value<QPixmap>().toImage().pixelColor(5, 5);
        };
        QCOMPARE(shown(), QColor(Qt::red));
        const auto files = QDir(folder).entryInfoList(QDir::Files);
        QCOMPARE(files.size(), 1);
        QVERIFY(!(files[0].permissions() & (QFile::ReadGroup | QFile::ReadOther)));
        QVERIFY(!(QFileInfo(folder).permissions() & (QFile::ReadGroup | QFile::ReadOther)));
        // Même date et même taille : la photo n'est pas décodée de nouveau
        const QDateTime time = QFileInfo(path).lastModified();
        const qint64 size = QFileInfo(path).size();
        const auto rewrite = [&](const QDateTime& when) {
            QFile file(path);
            return file.open(QIODevice::ReadWrite) && file.write(QByteArray(size, 'x')) == size && file.flush() && file.setFileTime(when, QFileDevice::FileModificationTime);
        };
        QVERIFY(rewrite(time));
        QCOMPARE(shown(), QColor(Qt::red));
        QVERIFY(rewrite(time.addSecs(60))); // changée, et illisible : l'ancienne vignette part
        shown();
        QCOMPARE(QDir(folder).entryList(QDir::Files).size(), 0);
        QVERIFY(image.save(path));
        shown();
        QCOMPARE(QDir(folder).entryList(QDir::Files).size(), 1);
        QSettings().setValue(QStringLiteral("files/recent"), QStringList{path});
        MainWindow w;
        w.command(QStringLiteral("file.openRecent.clear"))->trigger();
        QCOMPARE(QDir(folder).entryList(QDir::Files).size(), 0);
    }

    void homePaste()
    {
        MainWindow w;
        w.resize(1150, 740);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* home = w.findChild<HomeScreen*>();
        QVERIFY(home && home->isVisible());
        QApplication::clipboard()->setText(QStringLiteral("texte"));
        QTest::keyClick(home, Qt::Key_V, Qt::ControlModifier);
        QVERIFY(!w.currentSession()); // pas d'image : rien
        QImage image(30, 20, QImage::Format_RGB32);
        image.fill(QColor(10, 120, 200));
        QApplication::clipboard()->setImage(image);
        QVERIFY(!w.command(QStringLiteral("edit.paste"))->isEnabled());
        auto* grid = home->findChild<QListView*>(QStringLiteral("homeGrid"));
        QVERIFY(grid);
        QTest::keyClick(grid, Qt::Key_V, Qt::ControlModifier);
        Session* s = w.currentSession();
        QVERIFY(s && s->isModified() && s->path().isEmpty());
        QCOMPARE(QSize(s->doc().width(), s->doc().height()), QSize(30, 20));
        QCOMPARE(s->doc().layerCount(), 1);
        QVERIFY(!s->doc().layer(0).background);
        QCOMPARE(s->render().pixelColor(5, 5), QColor(10, 120, 200));
        // Une copie d'Imagine garde le mode et la profondeur de son document
        w.command(QStringLiteral("image.mode.bits16"))->trigger();
        QCOMPARE(s->doc().color.format.sample, img::SampleType::U16);
        s->selectAll();
        w.command(QStringLiteral("edit.copy"))->trigger();
        s->setUnsaved(false);
        w.command(QStringLiteral("file.close"))->trigger();
        QVERIFY(!w.currentSession());
        QTest::keyClick(home, Qt::Key_V, Qt::ControlModifier);
        s = w.currentSession();
        QVERIFY(s);
        QCOMPARE(s->doc().color.format.sample, img::SampleType::U16);
        QCOMPARE(s->render().pixelColor(5, 5), QColor(10, 120, 200));
        s->setUnsaved(false);
        QApplication::clipboard()->clear();
    }

    // Pendant Contour, un clic sur l'image prend la couleur sans changer la pastille
    void strokeEyedropper()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(600, 400, true);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({35, 155, 40, 40}, {32, 127, 215, 255});
        s->notifyPixels(QRect(35, 155, 40, 40));
        s->commit(QStringLiteral("Pinceau"));
        s->combineSelection(img::Mask::rect(600, 400, {200, 100, 100, 100}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        const QColor blue(32, 127, 215);
        for (const bool alt : {true, false}) {
            w.tools().foreground = Qt::red;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* pick = dlg->findChild<QWidget*>(QStringLiteral("canvasPick"));
                QVERIFY(pick);
                QTRY_VERIFY(pick->isVisible());
                const QPoint global = c->mapToGlobal(c->viewRotation().map(c->fromDoc({55, 175})).toPoint());
                QTest::mouseClick(pick, Qt::LeftButton, alt ? Qt::AltModifier : Qt::NoModifier, pick->mapFromGlobal(global));
                QCOMPARE(w.tools().foreground, alt ? QColor(Qt::red) : blue);
                QVERIFY(dlg->findChild<QPushButton*>(QStringLiteral("strokeColor"))->styleSheet().contains(QStringLiteral("#ff0000")));
                dlg->findChild<QSpinBox*>(QStringLiteral("strokeWidth"))->setValue(4);
                dlg->findChild<QRadioButton*>(QStringLiteral("strokePosition0"))->setChecked(true);
                dlg->accept();
            });
            w.command(QStringLiteral("edit.stroke"))->trigger();
            QCOMPARE(s->render().pixelColor(201, 150), alt ? QColor(Qt::red) : blue);
        }
    }

    // Réinitialiser un calque Courbe de transfert de dégradé reprend les couleurs du moment en RVB 8 bits
    void gradientMapLayerReset()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(40, 30, true)->session();
        w.tools().foreground = Qt::black;
        w.tools().background = Qt::white;
        img::Adjustment adj{.kind = img::Adjustment::Kind::GradientMap};
        adj.gradientStops = {{0.0f, {0, 0, 0}}, {1.0f, {1, 1, 1}}};
        s->newAdjustmentLayer(adj, QStringLiteral("Dégradé"), QStringLiteral("Dégradé"));
        // Les couleurs de l'image, même quand celles du masque se voient
        QCOMPARE(w.tools().foreground, QColor(Qt::white));
        w.tools().setPairColors(ToolState::ColorPair::Pixels, {Qt::red, Qt::blue});
        QToolButton* reset = nullptr;
        QTRY_VERIFY((reset = w.findChild<QToolButton*>(QStringLiteral("adjustReset"))));
        reset->click();
        const auto& stops = s->doc().layer(1).adjustment->gradientStops;
        QCOMPARE(int(stops.size()), 2);
        QVERIFY(stops[0].second == (std::array<float, 3>{1, 0, 0}) && stops[1].second == (std::array<float, 3>{0, 0, 1}));
        // Un nouveau calque part des mêmes couleurs, lissées ; hors du RVB 8 bits, du noir au blanc
        const auto added = [&](Session* on) {
            for (QToolButton* b : w.panel(QStringLiteral("adjustments"))->findChildren<QToolButton*>())
                if (b->property("adjustmentKind").toInt() == int(img::Adjustment::Kind::GradientMap)) b->click();
            const img::Layer* l = on->doc().activeLayer();
            return l && l->adjustment ? *l->adjustment : img::Adjustment{};
        };
        const auto wanted = stops;
        s->setActiveLayer(0); // le masque du calque de réglage n'est plus la cible
        const img::Adjustment fresh = added(s);
        QVERIFY(fresh.gradientStops == wanted && fresh.gradientSmoothness == 1 && fresh.gradientMidpoints == std::vector<float>{0.5f});
        Session* deep = w.newDocument(40, 30, true)->session();
        QVERIFY(img::convertDepth(deep->doc(), img::SampleType::U16, false, "", ""));
        const img::Adjustment plain = added(deep);
        QCOMPARE(plain.kind, img::Adjustment::Kind::GradientMap);
        QVERIFY(plain.gradientStops == img::Adjustment{}.gradientStops && plain.gradientSmoothness == 0);
        // Seuil : pas en RVB 32 bits (#26656)
        QVERIFY(w.command(QStringLiteral("layer.newAdjustmentLayer.threshold"))->isEnabled());
        Session* hdr = w.newDocument(40, 30, true)->session();
        QVERIFY(img::convertDepth(hdr->doc(), img::SampleType::F32, false, "", ""));
        emit hdr->layersChanged();
        QTRY_VERIFY(!w.command(QStringLiteral("layer.newAdjustmentLayer.threshold"))->isEnabled());
    }

    void homeRecentFiles()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        QTemporaryDir dir;
        const auto file = [&](const QString& name, const QColor& color) {
            QImage image(80, 60, QImage::Format_RGB32);
            image.fill(color);
            const QString path = dir.filePath(name);
            return image.save(path) ? path : QString();
        };
        const QString a = file(QStringLiteral("photo 2.png"), Qt::blue), b = file(QStringLiteral("photo 10.png"), Qt::red);
        const QString psd = dir.filePath(QStringLiteral("image.psd"));
        QString error;
        QVERIFY(psdfiles::write(psd, Session::documentFromImage(QImage(a)), error));
        MainWindow w;
        w.resize(1150, 740);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* home = w.findChild<HomeScreen*>();
        QVERIFY(home && home->isVisible());
        QMimeData data;
        data.setUrls({QUrl::fromLocalFile(b), QUrl::fromLocalFile(a)});
        const QPoint pos = home->mapTo(&w, home->rect().center());
        QDragEnterEvent enter(pos, Qt::CopyAction, &data, Qt::LeftButton, {});
        QApplication::sendEvent(&w, &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(QPointF(pos), Qt::CopyAction, &data, Qt::LeftButton, {});
        QApplication::sendEvent(&w, &drop);
        QVERIFY(drop.isAccepted() && !home->isVisible());
        QCOMPARE(w.findChild<DocumentArea*>()->count(), 2);
        QVERIFY(w.openFile(psd));
        w.command(QStringLiteral("file.closeAll"))->trigger();
        auto* grid = home->findChild<QListView*>(QStringLiteral("homeGrid"));
        auto* list = home->findChild<QTreeView*>(QStringLiteral("homeList"));
        auto* sort = home->findChild<QComboBox*>(QStringLiteral("homeSort"));
        QVERIFY(grid && list && sort && grid->isVisible() && !list->isVisible());
        auto* model = grid->model();
        QCOMPARE(model->rowCount(), 3);
        QCOMPARE(model->index(0, 1).data().toString(), QStringLiteral("PSD"));
        QCOMPARE(model->index(1, 0).data().toString(), QStringLiteral("photo 10"));
        QCOMPARE(model->index(2, 0).data().toString(), QStringLiteral("photo 2"));
        sort->setCurrentIndex(1);
        QCOMPARE(model->index(1, 0).data().toString(), QStringLiteral("photo 2"));
        for (int i = 0; i < 3; ++i) {
            QTRY_VERIFY(!model->index(i, 0).data(Qt::DecorationRole).value<QPixmap>().isNull());
            QVERIFY(model->index(i, 2).data().toString() != QStringLiteral("—"));
            QVERIFY(model->index(i, 3).data().toString() != QStringLiteral("—"));
        }
        QCOMPARE(model->index(1, 0).data(Qt::DecorationRole).value<QPixmap>().toImage().pixelColor(0, 0), QColor(Qt::blue));
        home->findChild<QToolButton*>(QStringLiteral("homeListButton"))->click();
        QVERIFY(!grid->isVisible() && list->isVisible());
        QCOMPARE(list->model(), model);
        list->setCurrentIndex(model->index(1, 0));
        QTest::keyClick(list, Qt::Key_Delete);
        QVERIFY(QFileInfo::exists(a));
        QCOMPARE(model->rowCount(), 2);
        QCOMPARE(QSettings().value(QStringLiteral("files/recent")).toStringList(), (QStringList{psd, b}));
        QCOMPARE(QSettings().value(QStringLiteral("files/recentOpened")).toMap().size(), 2);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualRect(model->index(1, 0)).center());
        QVERIFY(w.currentSession());
        QCOMPARE(w.currentSession()->path(), b);
        w.command(QStringLiteral("file.close"))->trigger();
        QVERIFY(list->isVisible());
        // Masquer les récents laisse le menu intact. La préférence générale s'applique à la prochaine fermeture.
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QCheckBox*>(QStringLiteral("prefsShowHomeRecentFiles"))->setChecked(false);
            dlg->findChild<QCheckBox*>(QStringLiteral("prefsAutoShowHome"))->setChecked(false);
            dlg->accept();
        });
        w.command(QStringLiteral("edit.preferences.interface"))->trigger();
        QVERIFY(home->isVisible() && !list->isVisible() && !grid->isVisible());
        QCOMPARE(model->rowCount(), 0);
        QVERIFY(!Preferences::load().autoShowHome && !Preferences::load().showHomeRecentFiles);
        QCOMPARE(QSettings().value(QStringLiteral("files/recent")).toStringList(), (QStringList{b, psd}));
        QVERIFY(w.openFile(a));
        w.command(QStringLiteral("file.close"))->trigger();
        QVERIFY(!home->isVisible());
        w.command(QStringLiteral("window.home"))->trigger();
        QVERIFY(home->isVisible());
        w.command(QStringLiteral("file.openRecent.clear"))->trigger();
        QVERIFY(!QSettings().contains(QStringLiteral("files/recent")) && !QSettings().contains(QStringLiteral("files/recentOpened")));
        w.close();
        MainWindow again;
        again.show();
        QVERIFY(QTest::qWaitForWindowExposed(&again));
        QVERIFY(!again.findChild<HomeScreen*>()->isVisible());
        QVERIFY(again.findChild<OptionsBar*>()->isVisible());
    }

    void recentPreferencesShortcuts()
    {
        QSettings().clear();
        QTemporaryDir dir;
        const auto makeImage = [&](const QString& name) {
            QImage im(20, 10, QImage::Format_RGBA8888);
            im.fill(Qt::red);
            const QString path = dir.filePath(name);
            im.save(path);
            return path;
        };
        const QString a = makeImage(QStringLiteral("a.png")), b = makeImage(QStringLiteral("b.png"));
        {
            MainWindow w;
            w.resize(1200, 800);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));

            // Fichiers récents : le dernier ouvert en tête, dans le sous-menu du menu Fichier
            QAction* clear = w.command(QStringLiteral("file.openRecent.clear"));
            QVERIFY(clear && !clear->isEnabled());
            QVERIFY(w.openFile(a));
            QVERIFY(w.openFile(b));
            QVERIFY(w.openFile(a));
            QMenu* recent = nullptr;
            for (QObject* o : clear->associatedObjects())
                if (auto* m = qobject_cast<QMenu*>(o)) recent = m;
            QVERIFY(recent);
            QCOMPARE(recent->title(), QStringLiteral("Ouvrir les fichiers récents"));
            QMetaObject::invokeMethod(recent, "aboutToShow");
            QStringList shown;
            for (QAction* act : recent->actions())
                if (!act->isSeparator() && act != clear) shown << act->text();
            QCOMPARE(shown, (QStringList{QStringLiteral("0 a.png"), QStringLiteral("1 b.png")})); // PhotoCraft #25912
            QVERIFY(clear->isEnabled());
            // Ouvrir depuis la liste : b.png, déjà ouvert, montre son onglet (PhotoCraft #6598)
            const int tabs = w.findChildren<CanvasWidget*>().size();
            recent->actions().at(1)->trigger();
            QCOMPARE(w.findChildren<CanvasWidget*>().size(), tabs);
            QCOMPARE(QFileInfo(w.currentSession()->path()).fileName(), QStringLiteral("b.png"));

            // Préférences : un seul fichier récent, 5 états d'historique, zoom à la molette
            QTimer::singleShot(0, &w, [] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                auto* list = dlg->findChild<QListWidget*>();
                QCOMPARE(list->currentItem()->text(), QStringLiteral("Performances"));
                QCOMPARE(list->count(), 18);
                auto* levels = dlg->findChild<QSpinBox*>(QStringLiteral("cacheLevels"));
                QVERIFY(levels && levels->minimum() == 1 && levels->maximum() == 8);
                QCOMPARE(levels->value(), 4);
                // Taille des tuiles et boutons d'optimisation, qui ne changent qu'elle et les niveaux (PhotoCraft #25958)
                auto* tile = dlg->findChild<QComboBox*>(QStringLiteral("cacheTileSize"));
                QVERIFY(tile);
                QCOMPARE(tile->currentText(), QStringLiteral("1028K"));
                QCOMPARE(tile->count(), 4);
                const auto preset = [&](const char* name, int wanted, const char* size) {
                    dlg->findChild<QPushButton*>(QLatin1String(name))->click();
                    QCOMPARE(levels->value(), wanted);
                    QCOMPARE(tile->currentText(), QLatin1String(size));
                };
                preset("cacheHuge", 6, "1028K");
                preset("cacheWeb", 2, "132K");
                preset("cacheDefault", 4, "1028K");
                preset("cacheWeb", 2, "132K");
                levels->setValue(3);
                for (QSpinBox* sp : dlg->findChildren<QSpinBox*>()) {
                    if (sp->value() == 20) sp->setValue(1);  // fichiers récents
                    if (sp->value() == 50) sp->setValue(5);  // états d'historique
                }
                for (QCheckBox* c : dlg->findChildren<QCheckBox*>())
                    if (c->text() == QStringLiteral("Zoom avec la molette de défilement")) c->setChecked(true);
                if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty())
                    dlg->grab().save(shots + QStringLiteral("/preferences.png"));
                dlg->accept();
            });
            w.command(QStringLiteral("edit.preferences.performance"))->trigger();
            QCOMPARE(Preferences::load().cacheLevels, 3);
            QCOMPARE(Preferences::load().cacheTileSize, 132);
            QVERIFY(w.tools().wheelZooms);
            Session* s = w.currentSession();
            for (int k = 0; k < 10; ++k) s->addLayer();
            QCOMPARE(s->history().count(), 5);
            QMetaObject::invokeMethod(recent, "aboutToShow");
            int files = 0;
            for (QAction* act : recent->actions()) files += !act->isSeparator() && act != clear;
            QCOMPARE(files, 1);
            // La molette zoome
            CanvasWidget* canvas = w.currentCanvas();
            const double zoom = canvas->zoom();
            QWheelEvent wheel(QPointF(100, 100), canvas->mapToGlobal(QPointF(100, 100)), {}, {0, 120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(canvas, &wheel);
            QVERIFY(canvas->zoom() > zoom);

            // Raccourcis clavier : Ctrl+K passe de Préférences › Général à Fusionner les calques ; Général perd
            // son raccourci, avec un avertissement
            QTimer::singleShot(0, &w, [] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("shortcutsTree"));
                QTreeWidgetItem* merge = nullptr;
                for (QTreeWidgetItem* it : tree->findItems(QStringLiteral("Fusionner les calques"), Qt::MatchExactly | Qt::MatchRecursive)) merge = it;
                QVERIFY(merge);
                // Une commande de menu refuse une touche sans Ctrl ni touche F (PhotoCraft 9eeb32f2e1)
                const QString before = merge->text(1);
                merge->setText(1, QStringLiteral("J"));
                QCOMPARE(merge->text(1), before);
                // Onglet Menus : tous les mots, dans n'importe quel ordre
                auto* menus = dlg->findChild<QTreeWidget*>(QStringLiteral("menusTree"));
                dlg->findChild<QLineEdit*>(QStringLiteral("menusSearch"))->setText(QStringLiteral("calques fusionner"));
                QStringList found;
                for (QTreeWidgetItemIterator it(menus, QTreeWidgetItemIterator::NoChildren); *it; ++it)
                    if (!(*it)->isHidden()) found << (*it)->text(0);
                QVERIFY(found.contains(QStringLiteral("Fusionner les calques")) && !found.contains(QStringLiteral("Copier")));
                // Respecter la casse : « calques » trouve encore, « fusionner » sans majuscule non
                // Un chemin recopié, avec ses « › » (PhotoCraft #27030)
                dlg->findChild<QLineEdit*>(QStringLiteral("menusSearch"))->setText(QStringLiteral("Calque › Fusionner les calques"));
                bool pasted = false;
                for (QTreeWidgetItem* it : menus->findItems(QStringLiteral("Fusionner les calques"), Qt::MatchExactly | Qt::MatchRecursive)) pasted = pasted || !it->isHidden();
                QVERIFY(pasted);
                dlg->findChild<QLineEdit*>(QStringLiteral("menusSearch"))->setText(QStringLiteral("calques fusionner"));
                const auto listed = [&] {
                    int n = 0;
                    for (QTreeWidgetItemIterator it(menus, QTreeWidgetItemIterator::NoChildren); *it; ++it) n += !(*it)->isHidden();
                    return n;
                };
                dlg->findChild<QCheckBox*>(QStringLiteral("menusMatchCase"))->setChecked(true);
                QVERIFY(listed() < found.size());
                dlg->findChild<QCheckBox*>(QStringLiteral("menusMatchCase"))->setChecked(false);
                QCOMPARE(listed(), int(found.size()));
                merge->setText(1, QKeySequence(QStringLiteral("Ctrl+K")).toString(QKeySequence::NativeText));
                QVERIFY(dlg->findChildren<QLabel*>().size() > 0);
                bool warned = false;
                for (QLabel* l : dlg->findChildren<QLabel*>()) warned = warned || l->text().contains(QStringLiteral("Général"));
                QVERIFY(warned);
                tree->scrollToItem(merge);
                tree->setCurrentItem(merge);
                if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty())
                    dlg->grab().save(shots + QStringLiteral("/raccourcis.png"));
                dlg->accept();
            });
            w.command(QStringLiteral("edit.keyboardShortcuts"))->trigger();
            QCOMPARE(w.command(QStringLiteral("layer.mergeLayers"))->shortcut(), QKeySequence(QStringLiteral("Ctrl+K")));
            QVERIFY(w.command(QStringLiteral("edit.preferences.general"))->shortcut().isEmpty());
            // Édition : la commande ; Fenêtre › Espace de travail : une ligne à elle, au libellé de PhotoCraft (menuRowsOfPhotoCraft)
            QVERIFY(w.command(QStringLiteral("edit.keyboardShortcuts"))->associatedObjects().size() >= 1);
            for (CanvasWidget* c : w.findChildren<CanvasWidget*>()) c->session()->markSaved(QStringLiteral("/tmp/essai.png"));
            w.close();
        }
        // Une nouvelle fenêtre relit les raccourcis et les préférences
        {
            MainWindow w;
            QCOMPARE(w.command(QStringLiteral("layer.mergeLayers"))->shortcut(), QKeySequence(QStringLiteral("Ctrl+K")));
            QVERIFY(w.command(QStringLiteral("edit.preferences.general"))->shortcut().isEmpty());
            QVERIFY(w.tools().wheelZooms);
            QCOMPARE(img::History::defaultLimit, 5);
        }
        QSettings().clear();
        img::History::defaultLimit = 50;
    }


    void backgroundLayer()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto pixel = [&](int x, int y) { return s->render().pixelColor(x, y); };
        const auto button = [&](const QString& tip) {
            for (QToolButton* b : w.findChild<LayersPanel*>()->findChildren<QToolButton*>())
                if (b->toolTip() == tip) return b;
            return static_cast<QToolButton*>(nullptr);
        };
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();

        // Un nouveau document blanc n'a que l'arrière-plan, verrouillé
        QCOMPARE(d.layerCount(), 1);
        QVERIFY(d.hasBackground() && d.layer(0).name == "Arrière-plan");
        QTRY_VERIFY(!button(QStringLiteral("Verrouiller la position"))->isEnabled());
        QVERIFY(button(QStringLiteral("Verrouiller la position"))->isChecked());
        QVERIFY(button(QStringLiteral("Ajouter un masque de fusion"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("layer.layerMask.revealAll"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("layer.new.layerFromBackground"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("layer.new.backgroundFromLayer"))->isEnabled());
        // Opacité ou mode de fusion : comme dans PhotoCraft, il devient d'abord « Calque 0 »
        s->setLayerOpacity(0, 50);
        s->commitLayerOpacity();
        QVERIFY(!d.hasBackground() && d.layer(0).name == "Calque 0" && d.layer(0).opacity == 127);
        s->undo();
        QVERIFY(d.hasBackground() && d.layer(0).opacity == 255);
        s->setLayerBlend(0, img::BlendMode::Multiply);
        QVERIFY(!d.hasBackground() && d.layer(0).blend == img::BlendMode::Multiply);
        s->undo();
        QVERIFY(d.hasBackground());

        // La gomme et Effacer posent la couleur d'arrière-plan ; rien ne devient transparent
        w.tools().background = QColor(0, 255, 0);
        w.tools().eraser.size = 20;
        w.tools().eraser.hardness = 1;
        w.setTool(Tool::Eraser);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 50));
        QCOMPARE(pixel(50, 50), QColor(0, 255, 0));
        s->combineSelection(img::Mask::rect(200, 100, {150, 0, 50, 100}), img::Mask::Op::Replace, QStringLiteral("sel"));
        w.command(QStringLiteral("edit.clear"))->trigger();
        QCOMPARE(pixel(170, 50), QColor(0, 255, 0));
        s->deselect();

        // L'outil Déplacement ne le bouge pas ; un nouveau calque ne peut pas passer dessous
        w.setTool(Tool::Move);
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Right);
        QCOMPARE(d.layer(0).x, 0);
        s->addLayer();
        QCOMPARE(d.active(), 1);
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
            QTest::qWait(50);
            w.grab().save(shots + QStringLiteral("/arriere-plan.png"));
        }
        w.command(QStringLiteral("layer.arrange.sendToBack"))->trigger();
        w.command(QStringLiteral("layer.arrange.sendBackward"))->trigger();
        QCOMPARE(d.active(), 1);
        QVERIFY(d.layer(0).background);
        // Sa copie est un calque ordinaire
        s->setActiveLayer(0);
        s->duplicateLayer();
        QVERIFY(!d.layer(1).background && d.layer(0).background);
        s->undo();

        // Comme dans Photoshop et PhotoCraft : un masque ou une transformation le change d'abord en « Calque 0 »
        s->setActiveLayer(0);
        button(QStringLiteral("Ajouter un masque de fusion"))->click();
        QVERIFY(!d.hasBackground() && d.layer(0).mask && d.layer(0).name == "Calque 0");
        s->undo();
        QVERIFY(d.hasBackground() && !d.layer(0).mask);
        // Transformation annulée : il reste l'arrière-plan ; validée sans sélection : il devient un calque
        s->combineSelection(img::Mask::rect(200, 100, {20, 20, 40, 40}), img::Mask::Op::Replace, QStringLiteral("sel"));
        s->setActiveLayer(0); // l'annulation a remis le calque actif enregistré
        QTimer::singleShot(0, &w, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(canvas->isTransforming());
        canvas->cancelTransform();
        QVERIFY(d.hasBackground());
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(canvas->isTransforming());
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
        canvas->commitTransform();
        // Une partie choisie le laisse arrière-plan, et le trou prend la couleur d'arrière-plan (PhotoCraft #28099)
        QVERIFY(d.hasBackground());
        const QColor back = w.tools().background;
        QCOMPARE(d.layer(0).pixelAt(25, 30), (img::Rgba8{uint8_t(back.red()), uint8_t(back.green()), uint8_t(back.blue()), 255}));
        s->undo();
        s->deselect();
        QVERIFY(d.hasBackground());
        // Entier, il devient un calque
        s->setActiveLayer(0);
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(canvas->isTransforming());
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
        canvas->commitTransform();
        QVERIFY(!d.hasBackground() && d.layer(0).name == "Calque 0");
        QTRY_COMPARE(list->item(list->count() - 1)->text(), QStringLiteral("Calque 0")); // le panneau suit le document
        s->undo();
        QVERIFY(d.hasBackground());
        // Rotation du calque
        s->setActiveLayer(0);
        w.command(QStringLiteral("edit.transform.rotate180"))->trigger();
        QVERIFY(!d.hasBackground());
        s->undo();
        QVERIFY(d.hasBackground());
        s->setActiveLayer(1);

        // Clic sur le cadenas de sa ligne : il devient « Calque 0 »
        QApplication::processEvents();
        QTRY_COMPARE(list->count(), 2);
        const QRect row = list->visualItemRect(list->item(1));
        QCOMPARE(list->item(1)->text(), QStringLiteral("Arrière-plan"));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, {row.right() - 10, row.center().y()});
        QTRY_VERIFY(!d.hasBackground());
        QCOMPARE(d.layer(0).name, std::string("Calque 0"));
        QVERIFY(!d.layer(0).positionLocked());
        s->undo();
        QVERIFY(d.hasBackground());

        // Calque › Nouveau › Calque d'après l'arrière-plan… (boîte « Nouveau calque »)
        s->setActiveLayer(0);
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Nouveau calque"));
            dlg->findChild<QLineEdit*>()->setText(QStringLiteral("Fond"));
            dlg->accept();
        });
        w.command(QStringLiteral("layer.new.layerFromBackground"))->trigger();
        QVERIFY(!d.hasBackground() && d.layer(0).name == "Fond");
        // Arrière-plan d'après un calque : le calque du dessus descend, sa transparence prend la couleur d'arrière-plan
        s->setActiveLayer(1);
        w.command(QStringLiteral("layer.new.backgroundFromLayer"))->trigger();
        QVERIFY(d.hasBackground() && d.layer(0).name == "Arrière-plan" && d.layer(1).name == "Fond");
        QCOMPARE(d.layer(0).pixelAt(10, 10), (img::Rgba8{0, 255, 0, 255}));
        s->undo();
        s->undo();

        // Aplatir l'image donne un arrière-plan
        s->addLayer();
        w.command(QStringLiteral("layer.flattenImage"))->trigger();
        QVERIFY(d.layerCount() == 1 && d.hasBackground());

        // Une image opaque s'ouvre en arrière-plan, une image transparente en « Calque 0 »
        QTemporaryDir dir;
        QImage opaque(20, 10, QImage::Format_RGB32);
        opaque.fill(Qt::red);
        QImage clear(20, 10, QImage::Format_ARGB32);
        clear.fill(Qt::transparent);
        QVERIFY(opaque.save(dir.filePath(QStringLiteral("o.png"))) && clear.save(dir.filePath(QStringLiteral("t.png"))));
        QVERIFY(w.openFile(dir.filePath(QStringLiteral("o.png"))));
        QVERIFY(w.currentSession()->doc().hasBackground());
        QVERIFY(w.openFile(dir.filePath(QStringLiteral("t.png"))));
        QVERIFY(!w.currentSession()->doc().hasBackground());
        QCOMPARE(w.currentSession()->doc().layer(0).name, std::string("Calque 0"));
        w.currentSession()->addLayer();
        QCOMPARE(w.currentSession()->doc().layer(1).name, std::string("Calque 1"));

        // Un document transparent n'a que « Calque 1 »
        CanvasWidget* empty = w.newDocument(50, 50, false);
        QCOMPARE(empty->session()->doc().layerCount(), 1);
        QCOMPARE(empty->session()->doc().layer(0).name, std::string("Calque 1"));
        for (CanvasWidget* c : w.findChildren<CanvasWidget*>()) c->session()->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Noms et réglages de départ des outils : ceux de PhotoCraft
    void photocraftTools()
    {
        QCOMPARE(toolShortName(Tool::CloneStamp), QStringLiteral("Tampon de clonage"));
        const ToolState t;
        QCOMPARE(t.brush.size, 13.f);
        QCOMPARE(t.brush.hardness, 0.f);
        QCOMPARE(t.pencil.size, 1.f);
        QCOMPARE(t.eraser.hardness, 1.f);
        QCOMPARE(t.clone.brush.size, 21.f);
        QCOMPARE(t.mixer.wet, 0.8f);
        QVERIFY(t.move.autoSelect);
        QCOMPARE(t.shape.fill, QColor(Qt::black));
        QCOMPARE(ToolState::startText().size, 50.f);
        // Réinitialiser l'outil ne touche que lui ; tous les outils : ni l'outil actif, ni les couleurs
        ToolState u;
        u.tool = Tool::Eraser;
        u.brush.size = 80;
        u.eraser.size = 90;
        u.foreground = Qt::green;
        resetTool(u, Tool::Brush);
        QCOMPARE(u.brush.size, 13.f);
        QCOMPARE(u.eraser.size, 90.f);
        // Ce que PhotoCraft garde : la pression de la Gomme, Structure et Couleur de la Pièce, le Mode du Déplacement basé
        // sur le contenu ; le Tampon de motif reprend le premier motif sans toucher au motif commun
        u.eraser.pressureOpacity = true;
        u.eraser.pressureSize = !ToolState().eraser.pressureSize;
        u.clone.brush.pressureOpacity = true;
        resetTool(u, Tool::Eraser);
        resetTool(u, Tool::CloneStamp);
        QVERIFY(u.eraser.size == 13 && u.eraser.pressureOpacity && u.eraser.pressureSize != ToolState().eraser.pressureSize && !u.clone.brush.pressureOpacity);
        u.patch.patchStructure = 7, u.patch.patchColor = 9, u.patch.diffusion = 2, u.patch.extend = true, u.patch.structure = 6;
        resetTool(u, Tool::Patch);
        resetTool(u, Tool::ContentAwareMove);
        QVERIFY(u.patch.patchStructure == 7 && u.patch.patchColor == 9 && u.patch.diffusion == 5 && u.patch.extend && u.patch.structure == 4);
        u.pattern = img::builtinPatterns()[0].items[1];
        resetTool(u, Tool::PatternStamp);
        QVERIFY(u.stampPattern().name == img::builtinPatterns()[0].items[0].name && u.pattern.name == img::builtinPatterns()[0].items[1].name);
        // Déplacement : les repères de la déformation aussi, jusque dans les réglages enregistrés
        const auto guided = [&] {
            u.warpGuides.opacity = 35, u.warpGuides.density = 4, u.warpGuides.show = WarpGuides::Show::Never;
            u.warpGuides.save();
        };
        guided();
        resetTool(u, Tool::Brush);
        QCOMPARE(u.warpGuides.opacity, 35);
        resetTool(u, Tool::Move);
        QVERIFY(u.warpGuides == WarpGuides{} && WarpGuides::load() == WarpGuides{});
        guided();
        resetAllTools(u);
        QVERIFY(u.warpGuides == WarpGuides{} && WarpGuides::load() == WarpGuides{});
        QVERIFY(u.patch.patchStructure == 4 && !u.patch.extend && !u.eraser.pressureOpacity);
        QCOMPARE(u.eraser.size, 13.f);
        QCOMPARE(u.tool, Tool::Eraser);
        QCOMPARE(u.foreground, QColor(Qt::green));
        // Réglages d'avant la version 2 : une forme restée à l'ancien départ prend le nouveau, une forme réglée reste
        QSettings settings;
        ToolState old;
        old.clone.brush = {.size = 50, .hardness = 0};
        old.historyBrush = {.size = 70, .hardness = 0};
        saveToolSettings(settings, old);
        settings.setValue(QStringLiteral("tools/version"), 1);
        ToolState back;
        loadToolSettings(settings, back);
        QCOMPARE(back.clone.brush.size, 21.f);
        QCOMPARE(back.historyBrush.size, 70.f);
        settings.remove(QStringLiteral("tools"));
    }

    // Curseurs : piste logarithmique, cubique ou de taille de forme ; un clic sur la piste y amène la valeur
    void scaledSliders()
    {
        QCOMPARE(trackScaleFor(1, 100), TrackScale::Linear);
        QCOMPARE(trackScaleFor(0.1, 1000), TrackScale::Log);
        QCOMPARE(trackScaleFor(0, 5000), TrackScale::Linear);
        // Huit filtres (PhotoCraft #27228, #29760, #30272, #30325, #30813, #31153, #32268, #32358) : chaque valeur à sa place mesurée
        using Places = std::vector<std::pair<double, double>>;
        const std::tuple<TrackScale, double, double, Places> tracks8[] = {
            {TrackScale::LongBlur, 1, 2000, {{1, 0}, {10, 0.05}, {36, 0.19}, {46, 0.25}, {189, 0.5}, {651, 0.75}, {2000, 1}}},
            {TrackScale::GaussianRadius, 0.1, 1000, {{0.1, 0}, {2.4, 0.125}, {4.6, 0.25}, {7.5, 0.33}, {36, 0.5}, {159, 0.75}, {1000, 1}}},
            {TrackScale::MeasuredRadius, 0.1, 1000, {{0.1, 0}, {1, 0.05}, {10, 0.4}, {100, 0.64}, {250, 0.82}, {425, 0.875}, {500, 0.88}, {1000, 1}}},
            {TrackScale::MedianRadius, 1, 500, {{1, 0}, {2, 0.005}, {25, 0.13}, {50, 0.27}, {100, 0.54}, {175, 0.75}, {250, 0.87}, {375, 0.95}, {500, 1}}},
            {TrackScale::EmbossAmount, 1, 500, {{1, 0}, {48, 0.25}, {94, 0.5}, {178, 0.75}, {261, 0.88}, {500, 1}}},
            {TrackScale::UnsharpAmount, 1, 500, {{1, 0}, {23, 0.125}, {46, 0.25}, {92, 0.5}, {175, 0.75}, {252, 0.875}, {500, 1}}},
            {TrackScale::Levels, 0, 255, {{0, 0}, {47, 0.26}, {91, 0.5}, {128, 0.7}, {152, 0.83}, {192, 0.94}, {223, 0.98}, {255, 1}}}};
        for (const auto& [scale, min, max, places] : tracks8)
            for (const auto& [value, place] : places) {
                QVERIFY2(std::abs(trackPosition(scale, value, min, max) - place) < 0.02, qPrintable(QStringLiteral("%1 : %2").arg(int(scale)).arg(value)));
                QVERIFY2(std::abs(trackPosition(scale, trackValue(scale, place, min, max), min, max) - place) < 0.02, qPrintable(QStringLiteral("%1 : %2").arg(int(scale)).arg(value)));
            }
        QCOMPARE(trackValue(TrackScale::GaussianRadius, 0.45, 0.1, 1000), std::round(trackValue(TrackScale::GaussianRadius, 0.45, 0.1, 1000)));
        for (TrackScale scale : {TrackScale::Linear, TrackScale::Log, TrackScale::Cube, TrackScale::Radius, TrackScale::BrushSize})
            for (double v : {1.0, 2.0, 13.0, 300.0, 2500.0, 5000.0}) {
                const double at = trackPosition(scale, v, 1, 5000);
                QVERIFY(at >= 0 && at <= 1);
                QVERIFY2(std::abs(trackValue(scale, at, 1, 5000) - v) < 0.01 * v, qPrintable(QString::number(v)));
            }
        for (const auto& [t, value] : std::initializer_list<std::pair<double, double>>{{0.5, 100}, {0.8, 275}, {0.9, 480}, {0.95, 2165}, {1, 5000}}) {
            QCOMPARE(trackPosition(TrackScale::BrushSize, value, 1, 5000), t);
            QCOMPARE(trackValue(TrackScale::BrushSize, t, 1, 5000), value);
        }
        // Antipoussière (PhotoCraft #29536) : les petites valeurs prennent l'essentiel de la piste
        for (const auto& [t, value] : std::initializer_list<std::pair<double, double>>{{0, 1}, {0.275, 50.5}, {0.55, 100}, {0.8, 200}, {0.9, 350}, {1, 500}}) {
            QCOMPARE(trackPosition(TrackScale::DustRadius, value, 1, 500), t);
            QCOMPARE(trackValue(TrackScale::DustRadius, t, 1, 500), value);
        }
        for (const auto& [t, value] : std::initializer_list<std::pair<double, double>>{{0, 0}, {0.35, 64}, {0.7, 128}, {0.85, 160}, {1, 255}}) {
            QVERIFY(std::abs(trackPosition(TrackScale::DustThreshold, value, 0, 255) - t) < 1e-12);
            QCOMPARE(trackValue(TrackScale::DustThreshold, t, 0, 255), value);
        }
        {
            MainWindow w;
            w.newDocument(40, 30, true);
            for (const auto& [id, first] : {std::pair{"filter.noise.dustAndScratches", TrackScale::DustRadius}, {"filter.noise.median", TrackScale::MedianRadius},
                                            {"filter.blur.boxBlur", TrackScale::LongBlur}, {"filter.blur.motionBlur", TrackScale::LongBlur},
                                            {"filter.blur.gaussianBlur", TrackScale::GaussianRadius}, {"filter.other.highPass", TrackScale::MeasuredRadius},
                                            {"filter.stylize.emboss", TrackScale::EmbossAmount}, {"filter.stylize.traceContour", TrackScale::Levels},
                                            {"filter.sharpen.unsharpMask", TrackScale::UnsharpAmount}}) {
                QTimer::singleShot(0, &w, [first = first] {
                    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    QVERIFY(dialog);
                    const auto close = qScopeGuard([dialog] { dialog->reject(); });
                    QList<TrackScale> scales;
                    for (const auto* s : dialog->findChildren<ScaledSlider*>()) scales << s->scale();
                    QVERIFY(scales.contains(first));
                    if (first == TrackScale::UnsharpAmount) QVERIFY(scales.contains(TrackScale::MeasuredRadius) && scales.contains(TrackScale::Levels));
                    QCOMPARE(scales.contains(TrackScale::DustThreshold), first == TrackScale::DustRadius);
                });
                w.command(QLatin1String(id))->trigger();
            }
        }
        ScaledSlider slider(TrackScale::Log);
        slider.setRange(1, 1000);
        slider.resize(300, 24);
        slider.show();
        QVERIFY(QTest::qWaitForWindowExposed(&slider));
        QTest::mouseClick(&slider, Qt::LeftButton, {}, QPoint(150, 12));
        QVERIFY2(slider.value() > 20 && slider.value() < 50, qPrintable(QString::number(slider.value()))); // √1000 ≈ 32
        // Distance de l'ombre portée : la piste s'arrête à 300 px
        LayerStyleDialog dlg(nullptr, LayerStyleDialog::State{}, img::FxKind::DropShadow, [](const LayerStyleDialog::State&) {});
        auto* distance = dlg.findChild<QDoubleSpinBox*>(QStringLiteral("shadowDistance"));
        QVERIFY(distance);
        int tracks = 0;
        for (QSlider* s : distance->parentWidget()->findChildren<QSlider*>()) {
            QVERIFY(s->maximum() <= 360);
            tracks += s->maximum() == 300;
        }
        QVERIFY(tracks >= 1);
    }

    // Glisser sur un champ, son libellé ou son unité change la valeur ; Maj, Alt, Échap ; un clic met en édition
    void valueScrub()
    {
        ValueScrub::install();
        QWidget box;
        auto* grid = new QGridLayout(&box);
        auto* caption = new QLabel(QStringLiteral("Distance"));
        auto* spin = new QSpinBox;
        spin->setRange(0, 200);
        spin->setValue(50);
        auto* unit = new QLabel(QStringLiteral("px"));
        grid->addWidget(caption, 0, 0);
        grid->addWidget(new QSlider(Qt::Horizontal), 0, 1);
        grid->addWidget(spin, 0, 2);
        grid->addWidget(unit, 0, 3);
        auto* combo = new QComboBox;
        combo->setEditable(true);
        combo->setEditText(QStringLiteral("12 pt"));
        grid->addWidget(combo, 1, 2);
        auto* plain = new QLabel(QStringLiteral("Rien"));
        grid->addWidget(plain, 2, 0);
        box.show();
        QVERIFY(QTest::qWaitForWindowExposed(&box));
        QCOMPARE(ValueScrub::fieldOf(caption), static_cast<QWidget*>(spin));
        QCOMPARE(ValueScrub::fieldOf(unit), static_cast<QWidget*>(spin));
        QVERIFY(!ValueScrub::fieldOf(plain));
        const auto drag = [](QWidget* w, int dx, Qt::KeyboardModifiers mods = {}, bool release = true) {
            const QPoint from(8, w->height() / 2);
            QTest::mousePress(w, Qt::LeftButton, mods, from);
            for (int k = 1; k <= 2; ++k) {
                const QPointF to = from + QPoint(dx * k / 2, 0);
                QMouseEvent move(QEvent::MouseMove, to, w->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(w, &move);
            }
            if (release) QTest::mouseRelease(w, Qt::LeftButton, mods, from + QPoint(dx, 0));
        };
        auto* line = spin->findChild<QLineEdit*>();
        drag(line, 20);
        QCOMPARE(spin->value(), 70);
        drag(caption, -10);
        QCOMPARE(spin->value(), 60);
        drag(unit, 10, Qt::ShiftModifier);
        QCOMPARE(spin->value(), 160);
        drag(unit, 100); // arrêté à la plage
        QCOMPARE(spin->value(), 200);
        drag(caption, -100, Qt::AltModifier);
        QCOMPARE(spin->value(), 190);
        drag(caption, -50, {}, false);
        QCOMPARE(spin->value(), 140);
        QTest::keyClick(&box, Qt::Key_Escape);
        QCOMPARE(spin->value(), 190);
        QTest::mouseRelease(caption, Qt::LeftButton);
        // Une liste modifiable : seulement si elle a donné sa plage ; l'unité reste
        auto* size = combo->lineEdit();
        drag(size, 6);
        QCOMPARE(combo->currentText(), QStringLiteral("12 pt"));
        size->clearFocus();
        ValueScrub::makeScrubbable(combo, 1, 1296);
        drag(size, 6);
        QCOMPARE(combo->currentText(), QStringLiteral("18 pt"));
        // Un clic met en édition : glisser y choisit du texte sans changer la valeur
        QTest::mouseClick(line, Qt::LeftButton, {}, QPoint(8, line->height() / 2));
        drag(line, 20);
        QCOMPARE(spin->value(), 190);
        // Dans une barre d'options, glisser sur le libellé laisse le champ en édition, tout choisi (PhotoCraft #27194)
        QToolBar bar;
        auto* row = new QWidget;
        auto* rowLayout = new QHBoxLayout(row);
        auto* name = new QLabel(QStringLiteral("Opacité"));
        auto* opacity = new QSpinBox;
        opacity->setRange(1, 100);
        opacity->setValue(20);
        rowLayout->addWidget(name);
        rowLayout->addWidget(opacity);
        bar.addWidget(row);
        bar.show();
        QVERIFY(QTest::qWaitForWindowActive(&bar));
        drag(name, 5);
        QCOMPARE(opacity->value(), 25);
        QTRY_VERIFY(opacity->hasFocus());
        QTest::keyClick(opacity, Qt::Key_Up);
        QCOMPARE(opacity->value(), 26);
        drag(name, 1 + 4);
        QTest::keyClicks(opacity, QStringLiteral("7"));
        QCOMPARE(opacity->value(), 7);
        // Pas d'un pixel : un centième sur une plage courte
        QDoubleSpinBox gamma;
        gamma.setRange(0.1, 9.99);
        gamma.setSingleStep(0.1);
        QCOMPARE(ValueScrub::stepOf(&gamma), 0.01);
    }

    void deselectLayers()
    {
        // Sélection › Désélectionner les calques (PhotoCraft) : plus aucun calque actif ; ce n'est pas une étape d'historique
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 150, true);
        Session* s = canvas->session();
        s->addLayer();
        QTRY_VERIFY(canvas->width() > 100);
        auto* panel = w.findChild<LayersPanel*>();
        QListWidget* list = panel->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 2);
        const int steps = s->history().count();
        QAction* deselect = w.command(QStringLiteral("select.deselectLayers"));
        QVERIFY(deselect->isEnabled());
        deselect->trigger();
        QVERIFY(!s->doc().hasActive() && s->doc().selectedLayers().empty());
        QCOMPARE(s->history().count(), steps);
        QTRY_COMPARE(list->currentRow(), -1);
        // Les commandes qui portent sur un calque sont grisées (relevé de PhotoCraft) ; celles du document restent
        for (const char* id : {"layer.delete", "layer.duplicate", "edit.fill", "edit.freeTransform", "layer.new.layerViaCopy", "layer.arrange.bringForward",
                               "layer.layerStyle.dropShadow", "layer.mergeLayers", "image.autoTone", "filter.liquify", "image.adjustments.levels",
                               "filter.blur.gaussianBlur"})
            QVERIFY2(!w.command(QLatin1String(id))->isEnabled(), id);
        for (const char* id : {"layer.new.layer", "layer.newAdjustmentLayer.levels", "layer.newFillLayer.solidColor", "layer.mergeVisible", "layer.flattenImage",
                               "select.allLayers", "select.deselectLayers"})
            QVERIFY2(w.command(QLatin1String(id))->isEnabled(), id);
        // Le panneau n'a rien à régler : ni mode, ni opacité, ni verrou, ni masque, ni suppression
        for (QComboBox* c : panel->findChildren<QComboBox*>())
            if (c->toolTip() == QStringLiteral("Définir le mode de fusion du calque")) QVERIFY(!c->isEnabled());
        for (QToolButton* b : panel->findChildren<QToolButton*>())
            if (b->toolTip() == QStringLiteral("Tout verrouiller") || b->toolTip() == QStringLiteral("Ajouter un masque de fusion") ||
                b->objectName() == QStringLiteral("deleteLayerButton"))
                QVERIFY2(!b->isEnabled(), qPrintable(b->toolTip()));
        // Le pinceau refuse, dans la barre d'état
        w.setTool(Tool::Brush);
        const QPoint at = canvas->fromDoc({50, 50}).toPoint();
        QTest::mousePress(canvas, Qt::LeftButton, {}, at);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at + QPoint(5, 0));
        QCOMPARE(s->history().count(), steps);
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("aucun calque n'est sélectionné")));
        // Une couche alpha ciblée se peint, même sans calque actif (PhotoCraft)
        QVERIFY(s->newChannel(QStringLiteral("Alpha 1")));
        const int alpha = img::alphaBase(s->doc());
        s->selectChannel(alpha, false);
        QVERIFY(!s->doc().hasActive() && s->alphaTarget() == 0);
        w.tools().brush.size = 9;
        w.tools().brush.hardness = 1;
        w.tools().foreground = QColor(255, 255, 255);
        const int beforeAlpha = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at);
        QCOMPARE(s->history().count(), beforeAlpha + 1);
        QCOMPARE(int(s->doc().channels[0].plane.value(50, 50)), 255);
        s->selectChannel(-1, false);
        // Un clic sur une ligne la cible de nouveau, même celle qui était active ; Ctrl + clic aussi
        list->setCurrentRow(0);
        QVERIFY(s->doc().hasActive() && s->doc().active() == 1);
        deselect->trigger();
        s->toggleLayerSelected(0);
        QVERIFY(s->doc().hasActive() && s->doc().active() == 0 && s->doc().selectedLayers() == std::vector<int>{0});
        // Un clic dans l'espace vide du panneau désélectionne tous les calques
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(20, list->viewport()->height() - 5));
        QVERIFY(!s->doc().hasActive());
        // Un filtre changé dans la barre désélectionne les calques qu'il cache ; aucun ne reste : plus aucun calque actif
        s->setActiveLayer(1);
        auto* name = panel->findChild<QLineEdit*>(QStringLiteral("layerNameFilter"));
        panel->setFilter(LayersPanel::Filter::Name);
        QTest::keyClicks(name, QStringLiteral("Arri"));
        QVERIFY(!s->doc().hasActive());
        name->clear();
        // Rechercher les calques règle le filtre lui-même : la sélection reste
        s->setActiveLayer(1);
        name->setText(QStringLiteral("Arri"));
        w.command(QStringLiteral("select.findLayers"))->trigger();
        QVERIFY(s->doc().hasActive() && s->doc().active() == 1);
        name->clear();
        // Un nouveau calque va en haut de la pile et devient actif
        w.command(QStringLiteral("select.allLayers"))->trigger();
        QVERIFY(s->doc().hasActive());
        deselect->trigger();
        s->addLayer();
        QCOMPARE(s->doc().active(), 2);
        QVERIFY(s->doc().hasActive() && w.command(QStringLiteral("layer.delete"))->isEnabled());
        // Annuler retire le calque ; la sélection des calques est celle de l'état d'historique précédent
        s->undo();
        QCOMPARE(s->doc().layerCount(), 2);
        s->markSaved(QStringLiteral("/tmp/essai.png"));
    }

    // imagine-cli convert : les pixels, ce que chaque format perd, et aucun fichier remplacé sans --in-place
    void cliConvert()
    {
        QTemporaryDir dir;
        const auto at = [&](const char* n) { return dir.filePath(QLatin1String(n)); };
        const QImage image = cliImage();
        QVERIFY(image.save(at("a.png")));
        const QByteArray before = readBytes(at("a.png"));
        // PNG → PSD → TIFF → PNG : sans perte, sans rien dire
        for (const auto& [from, to] : {std::pair{"a.png", "b.psd"}, {"b.psd", "c.tif"}, {"c.tif", "d.webp"}, {"d.webp", "neuf/e.png"}}) {
            const CliRun r = imagineCli(dir.path(), {QStringLiteral("convert"), QLatin1String(from), QLatin1String(to)});
            QVERIFY2(r.code == 0 && r.out.isEmpty() && r.err.isEmpty(), qPrintable(r.err));
        }
        QVERIFY(samePixels(at("neuf/e.png"), image));
        CliRun r = imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("a.png"), QStringLiteral("a.jpg")});
        QCOMPARE(r.code, 0);
        QCOMPARE(r.err, QStringLiteral("warning: compression avec perte\n"));
        // Le format demandé l'emporte sur l'extension
        r = imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("a.png"), QStringLiteral("sans.xyz"), QStringLiteral("--format=.BMP")});
        QVERIFY(r.code == 0 && readBytes(at("sans.xyz")).startsWith("BM"));
        // Transparence perdue dans un JPEG, réduite dans un GIF
        QImage clear(4, 4, QImage::Format_ARGB32);
        clear.fill(QColor(200, 30, 30, 90));
        QVERIFY(clear.save(at("t.png")));
        QVERIFY(imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("t.png"), QStringLiteral("t.jpg")}).err.contains(QStringLiteral("la transparence sera perdue")));
        // La source n'est jamais remplacée sans --in-place, quel que soit son nom
        for (const QString& same : {QStringLiteral("a.png"), QStringLiteral("./a.png"), at("neuf/../a.png")}) {
            r = imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("a.png"), same});
            QVERIFY(r.code == 1 && r.err.startsWith(QStringLiteral("error: ")) && r.err.contains(QStringLiteral("--in-place")));
        }
#ifdef Q_OS_UNIX
        QVERIFY(QFile::link(at("a.png"), at("lien.png")));
        QCOMPARE(imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("a.png"), QStringLiteral("lien.png")}).code, 1);
#endif
        QCOMPARE(readBytes(at("a.png")), before);
        QCOMPARE(imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("a.png"), QStringLiteral("a.png"), QStringLiteral("--in-place")}).code, 0);
        QVERIFY(samePixels(at("a.png"), image));
        // Échecs : fichier absent ou illisible, format qui ne s'écrit pas ; rien n'est créé
        QVERIFY(writeText(at("faux.png"), "rien"));
        for (const QStringList& bad : {QStringList{QStringLiteral("absent.png"), QStringLiteral("z.png")}, {QStringLiteral("faux.png"), QStringLiteral("z.png")}, {QStringLiteral("a.png"), QStringLiteral("z.heic")},
                                       {QStringLiteral("a.png"), QStringLiteral("z")}}) {
            r = imagineCli(dir.path(), QStringList{QStringLiteral("convert")} + bad);
            QVERIFY(r.code == 1 && r.err.startsWith(QStringLiteral("error: ")) && r.out.isEmpty());
            QVERIFY(!QFileInfo::exists(dir.filePath(bad[1])));
        }
        // Une orientation EXIF redresse l'image, comme à l'ouverture
        QVERIFY(image.save(at("droit.jpg"), "JPG", 100));
        const QByteArray jpeg = readBytes(at("droit.jpg"));
        QVERIFY(writeText(at("tourne.jpg"), jpeg.left(2) + QByteArray::fromHex("ffe1002245786966000049492a0008000000010012010300010000000600000000000000") + jpeg.mid(2)));
        QCOMPARE(imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("tourne.jpg"), QStringLiteral("tourne.png")}).code, 0);
        QCOMPARE(QImage(at("tourne.png")).size(), QSize(image.height(), image.width()));
        if (!img::pdfImportAvailable()) return;
        // PDF : les pages et la résolution
        QCOMPARE(imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("a.png"), QStringLiteral("p.pdf")}).code, 0);
        QCOMPARE(imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("p.pdf"), QStringLiteral("p1.png"), QStringLiteral("--pdf-dpi"), QStringLiteral("72"), QStringLiteral("--pdf-pages=1")}).code, 0);
        QCOMPARE(imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("p.pdf"), QStringLiteral("p2.png"), QStringLiteral("--pdf-dpi=144")}).code, 0);
        QVERIFY(qAbs(QImage(at("p2.png")).width() - 2 * QImage(at("p1.png")).width()) <= 1); // arrondi au pixel
        for (const char* pages : {"0", "2-", "x"}) {
            r = imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("p.pdf"), QStringLiteral("p3.png"), QStringLiteral("--pdf-pages"), QLatin1String(pages)});
            QVERIFY(r.code == 1 && r.err.contains(QStringLiteral("--pdf-pages")));
        }
        QCOMPARE(imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("p.pdf"), QStringLiteral("p3.png"), QStringLiteral("--pdf-dpi=0")}).code, 2);
    }

    // Les options d'export, communes à convert, run et batch
    void cliExportOptions()
    {
        QTemporaryDir dir;
        const auto at = [&](const char* n) { return dir.filePath(QLatin1String(n)); };
        const auto convert = [&](const char* from, const char* to, const QStringList& more) {
            return imagineCli(dir.path(), QStringList{QStringLiteral("convert"), QLatin1String(from), QLatin1String(to)} + more).code;
        };
        const QImage image = cliImage(200, 150);
        QVERIFY(image.save(at("a.png")));
        QImage clear = image.convertToFormat(QImage::Format_ARGB32);
        clear.setPixelColor(0, 0, Qt::transparent);
        QVERIFY(clear.save(at("t.png")));
        QCOMPARE(convert("a.png", "bas.jpg", {QStringLiteral("--quality=10")}), 0);
        QCOMPARE(convert("a.png", "haut.jpg", {QStringLiteral("--quality"), QStringLiteral("100")}), 0);
        QVERIFY(QFileInfo(at("bas.jpg")).size() < QFileInfo(at("haut.jpg")).size());
        QCOMPARE(convert("a.png", "prog.jpg", {QStringLiteral("--jpeg-format=progressive")}), 0);
        QVERIFY(readBytes(at("prog.jpg")).contains(QByteArray("\xFF\xC2")) && readBytes(at("haut.jpg")).contains(QByteArray("\xFF\xC0")));
        QCOMPARE(convert("a.png", "sans.webp", {}), 0);
        QCOMPARE(convert("a.png", "avec.webp", {QStringLiteral("--quality=100")}), 0);
        QVERIFY(readBytes(at("sans.webp")).contains("VP8L") && readBytes(at("avec.webp")).contains("VP8 "));
        // TGA : bits par pixel (octet 16) ; DPX : bits par valeur (octet 803) ; DDS : FourCC et nombre de mipmaps
        for (const auto& [bits, value] : {std::pair{"24", 24}, {"32", 32}}) {
            QCOMPARE(convert("t.png", "o.tga", {QStringLiteral("--tga-bits"), QLatin1String(bits)}), 0);
            QCOMPARE(int(readBytes(at("o.tga"))[16]), value);
        }
        for (const char* bits : {"8", "10", "12", "16"}) {
            QCOMPARE(convert("a.png", "o.dpx", {QStringLiteral("--dpx-bits"), QLatin1String(bits)}), 0);
            QCOMPARE(int(readBytes(at("o.dpx"))[803]), QByteArray(bits).toInt());
        }
        for (const auto& [name, code] : {std::pair{"bc1", "DXT1"}, {"bc2", "DXT3"}, {"bc3", "DXT5"}}) {
            QCOMPARE(convert("a.png", "o.dds", {QStringLiteral("--dds-compression"), QLatin1String(name), QStringLiteral("--dds-mipmaps")}), 0);
            const QByteArray dds = readBytes(at("o.dds"));
            QCOMPARE(dds.mid(84, 4), QByteArray(code));
            QCOMPARE(int(dds[28]), 8); // 200, 100, 50, 25, 12, 6, 3, 1
        }
        // TIFF : compression, transparence, calques et pyramide
        QCOMPARE(convert("t.png", "nu.tif", {}), 0);
        for (const char* packing : {"lzw", "zip"}) {
            QCOMPARE(convert("t.png", "o.tif", {QStringLiteral("--tiff-compression"), QLatin1String(packing)}), 0);
            QVERIFY(QFileInfo(at("o.tif")).size() < QFileInfo(at("nu.tif")).size());
            QCOMPARE(convert("o.tif", "o.png", {}), 0);
            QCOMPARE(QImage(at("o.png")).pixelColor(0, 0).alpha(), 0);
        }
        QCOMPARE(convert("t.png", "blanc.tif", {QStringLiteral("--tiff-transparency=off")}), 0);
        QCOMPARE(convert("blanc.tif", "blanc.png", {}), 0);
        QCOMPARE(QImage(at("blanc.png")).pixelColor(0, 0), QColor(Qt::white));
        QCOMPARE(convert("t.png", "pyramide.tif", {QStringLiteral("--tiff-pyramid")}), 0);
        QVERIFY(QFileInfo(at("pyramide.tif")).size() > QFileInfo(at("nu.tif")).size());
        img::Document doc(16, 8);
        for (const char* name : {"dessous", "dessus"}) {
            doc.addLayer(name);
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 16; ++x) {
                    const uint8_t px[4] = {uint8_t(x * 9), 80, uint8_t(y * 20), 255};
                    doc.layer(doc.active()).pixels.writeRect({x, y, 1, 1}, px, 4);
                }
        }
        doc.info.title = "TITRE SECRET";
        QString error;
        QVERIFY(psdfiles::write(at("deux.psd"), doc, error));
        const auto layers = [&](const char* file) {
            return imagineCli(dir.path(), {QStringLiteral("info"), QLatin1String(file)}).json().value(QLatin1String("layers")).toArray().size();
        };
        QCOMPARE(convert("deux.psd", "plat.tif", {}), 0);
        QCOMPARE(convert("deux.psd", "calques.tif", {QStringLiteral("--tiff-layers")}), 0);
        QCOMPARE(layers("plat.tif"), 1);
        QCOMPARE(layers("calques.tif"), 2);
        QCOMPARE(convert("deux.psd", "petit.psd", {QStringLiteral("--no-maximize-compatibility")}), 0);
        QCOMPARE(layers("petit.psd"), 2);
        QVERIFY(QFileInfo(at("petit.psd")).size() < QFileInfo(at("deux.psd")).size());
        // PSB : le grand format, aussi demandé par --format
        QCOMPARE(convert("deux.psd", "grand.psd", {QStringLiteral("--format=psb")}), 0);
        QCOMPARE(int(readBytes(at("grand.psd"))[5]), 2);
        // Métadonnées
        QCOMPARE(convert("deux.psd", "tout.jpg", {}), 0);
        QCOMPARE(convert("deux.psd", "rien.jpg", {QStringLiteral("--metadata=none")}), 0);
        QVERIFY(readBytes(at("tout.jpg")).contains("TITRE SECRET") && !readBytes(at("rien.jpg")).contains("TITRE SECRET"));
        QCOMPARE(convert("deux.psd", "efface.jpg", {QStringLiteral("--metadata=scrub")}), 0);
        QVERIFY(!readBytes(at("efface.jpg")).contains("TITRE SECRET"));
        QCOMPARE(convert("deux.psd", "efface.psd", {QStringLiteral("--metadata=scrub")}), 1);
        QVERIFY(!QFileInfo::exists(at("efface.psd")));
        // Une valeur refusée est une erreur d'usage : rien n'est lu ni écrit
        for (const char* bad : {"--quality=0", "--quality=101", "--quality=x", "--tga-bits=16", "--dpx-bits=9", "--dds-compression=bc7", "--tiff-compression=rle", "--tiff-transparency=oui",
                                "--jpeg-format=x", "--metadata=x"})
            QCOMPARE(convert("absent.png", "z.png", {QLatin1String(bad)}), 2);
        QCOMPARE(convert("absent.png", "z.png", {QStringLiteral("--quality"), QStringLiteral("-1")}), 2);
    }

    // Panneau Couches : une ligne par masque composé du calque actif ; un clic choisit et vise le sien
    void channelRowPerMask()
    {
        MainWindow w;
        w.resize(1300, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, false)->session();
        s->renameLayer(0, QStringLiteral("Mer"));
        s->selectMask(img::Mask::rect(60, 40, {0, 0, 40, 40}), QStringLiteral("Sélection"));
        QVERIFY(s->addMask(Session::MaskKind::RevealSelection));
        ChannelsPanel* panel = nullptr; // le panneau peut flotter hors de la fenêtre
        for (QWidget* x : QApplication::allWidgets())
            if (x->objectName() == QStringLiteral("channelsPanel")) panel = qobject_cast<ChannelsPanel*>(x);
        QVERIFY(panel);
        auto* list = panel->findChild<QListWidget*>(QStringLiteral("channelList"));
        const auto names = [&] {
            QStringList out;
            for (int i = 4; i < list->count(); ++i) out << list->item(i)->text();
            return out;
        };
        QTRY_COMPARE(names(), QStringList{QStringLiteral("Mer Masque")});
        s->selectMask(img::Mask::rect(60, 40, {20, 0, 40, 40}), QStringLiteral("Sélection"));
        QVERIFY(s->addExtraMask());
        QTRY_COMPARE(names(), (QStringList{QStringLiteral("Mer : Masque 1"), QStringLiteral("Mer : Masque 2")}));
        QCOMPARE(s->doc().chosenMaskIndex(), 1);
        const auto press = [&](int row, int x, Qt::KeyboardModifiers mods = {}) {
            list->scrollToItem(list->item(row));
            QTest::mouseClick(list->viewport(), Qt::LeftButton, mods, QPoint(x, list->visualItemRect(list->item(row)).center().y()));
        };
        press(4, 140);
        QTRY_COMPARE(s->doc().chosenMaskIndex(), 0);
        QVERIFY(s->editingMask());
        // Ctrl + clic : la sélection d'après ce masque seul
        press(5, 140, Qt::ControlModifier);
        QTRY_VERIFY(s->doc().hasSelection());
        QVERIFY(s->doc().selection().at(50, 5) == 255 && s->doc().selection().at(10, 5) == 0);
        // L'œil d'un autre masque : la vue montre celui-ci
        press(4, 8);
        QTRY_COMPARE(s->maskView(), 2);
        QCOMPARE(s->doc().chosenMaskIndex(), 0);
        press(5, 8);
        QTRY_COMPARE(s->doc().chosenMaskIndex(), 1);
        QCOMPARE(s->maskView(), 2);
        press(5, 8);
        QTRY_COMPARE(s->maskView(), 0);
        // Le composite rend la cible au calque
        press(0, 140);
        QTRY_VERIFY(!s->editingMask());
        QCOMPARE(s->doc().activeLayer()->mask->count(), 2);
    }

    // Les réglages d'un PDF/X, et Enregistrer sous qui refuse un type qui perd une partie du document
    void cliPdfAndLoss()
    {
        QTemporaryDir dir;
        const auto at = [&](const char* n) { return dir.filePath(QLatin1String(n)); };
        const auto run = [&](const QStringList& args) { return imagineCli(dir.path(), args); };
        QVERIFY(cliImage(60, 40).save(at("a.png")));
        CliRun r = run({"convert", "a.png", "plain.pdf"});
        QVERIFY(r.code == 0 && !readBytes(at("plain.pdf")).contains("OutputIntent"));
        r = run({"convert", "a.png", "none.pdf", "--pdf-standard=none"});
        QVERIFY(r.code == 0 && !readBytes(at("none.pdf")).contains("OutputIntent"));
        // Le PDF/X-1a demande un profil ICC de version 2 : l'intégré, marqué 2.1
        std::vector<uint8_t> icc = img::IccProfile::builtin("coated-cmyk")->bytes();
        icc[8] = 2, icc[9] = 0x10;
        QFile profile(at("v2.icc"));
        QVERIFY(profile.open(QIODevice::WriteOnly) && profile.write(reinterpret_cast<const char*>(icc.data()), qint64(icc.size())) == qint64(icc.size()));
        profile.close();
        QCOMPARE(run({"convert", "a.png", "z.pdf", "--pdf-standard=x1a2001", "--pdf-output-profile=coated-cmyk"}).code, 1);
        r = run({"convert", "a.png", "x1.pdf", "--pdf-standard", "x1a2001", "--pdf-output-profile=v2.icc", "--pdf-bleed-mm=1"});
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QByteArray bytes = readBytes(at("x1.pdf"));
        QVERIFY(bytes.contains("OutputIntent") && bytes.contains("PDF/X-1a:2001") && bytes.contains("TrimBox"));
        r = run({"convert", "a.png", "x4.pdf", "--pdf-standard=x4-2008", "--pdf-keep-colors"});
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QVERIFY(readBytes(at("x4.pdf")).contains("PDF/X-4"));
        // Réglages sans norme, norme qui convertit toujours, fond perdu hors bornes : erreurs d'usage
        for (const QStringList& more : {QStringList{"--pdf-bleed-mm=3"}, {"--pdf-standard=none", "--pdf-keep-colors"}, {"--pdf-standard=x1a2001", "--pdf-keep-colors"},
                                        {"--pdf-standard=x1a2001", "--pdf-bleed-mm=51"}, {"--pdf-standard=x5"}})
            QCOMPARE(run(QStringList{"convert", "a.png", "z.pdf"} + more).code, 2);
        // Un profil illisible, un fond perdu qui prend toute la page, un document sans profil CMJN
        for (const QStringList& more : {QStringList{"--pdf-output-profile=absent.icc"}, {"--pdf-bleed-mm=50"}, {"--pdf-output-profile=document"}})
            QCOMPARE(run(QStringList{"convert", "a.png", "z.pdf", "--pdf-standard=x1a2001"} + more).code, 1);
        QVERIFY(!QFileInfo::exists(at("z.pdf")));

        // Un document à calques : un PSD le garde, un PNG non ; une copie et --out s'écrivent comme avant
        const auto saved = [&](const char* id, const char* name, const QStringList& more = {}) {
            return run(QStringList{"run", "a.png", "--cmd=file.placeEmbedded", "--params={\"path\":\"a.png\"}", QStringLiteral("--cmd=") + QLatin1String(id),
                                   QStringLiteral("--params={\"path\":\"%1\"}").arg(QLatin1String(name))} + more);
        };
        r = saved("file.saveAs", "calques.png");
        QVERIFY(r.code == 1 && r.err.contains(QStringLiteral("--allow-loss")) && !QFileInfo::exists(at("calques.png")));
        QCOMPARE(saved("file.saveAs", "calques.png", {"--allow-loss"}).code, 0);
        QVERIFY(QFileInfo::exists(at("calques.png")));
        for (const char* whole : {"calques.psd", "calques.imagine"}) QCOMPARE(saved("file.saveAs", whole).code, 0);
        QCOMPARE(saved("file.saveAs", "calques.ora").code, 1); // l'objet dynamique y deviendrait des pixels
        QCOMPARE(saved("file.saveACopy", "copie.png").code, 0);
        // Une image simple garde tout en PNG
        for (const char* flat : {"simple.png", "simple.jpg", "simple.bmp", "simple.ppm", "simple.tga", "simple.xpm", "simple.tif"})
            QCOMPARE(run({"run", "a.png", "--cmd=file.saveAs", QStringLiteral("--params={\"path\":\"%1\"}").arg(QLatin1String(flat))}).code, 0);
        QCOMPARE(run({"run", "a.png", "--cmd=file.placeEmbedded", "--params={\"path\":\"a.png\"}", "--out=sortie.png"}).code, 0);
    }

    // imagine-cli info : l'arbre des calques et ses clés, en une ligne ou mis en forme
    void cliInfo()
    {
        QTemporaryDir dir;
        img::Document doc(30, 20);
        doc.resolution = 150;
        doc.addLayer("fond");
        const uint8_t px[4] = {10, 20, 30, 255};
        doc.layer(0).pixels.writeRect({3, 4, 1, 1}, px, 4);
        const int group = doc.addGroup("groupe");
        const int inner = doc.addLayer("dedans");
        QVERIFY(doc.parentOf(inner) >= 0);
        doc.layer(inner).blend = img::BlendMode::Multiply;
        doc.layer(inner).opacity = 128;
        doc.layer(inner).mask.emplace();
        auto style = std::make_shared<img::LayerStyle>();
        style->items.push_back(img::defaultEffect(img::FxKind::DropShadow));
        doc.layer(inner).style = style;
        doc.setActive(0);
        const int levels = doc.addLayer("niveaux");
        // Masques composés : le premier peint, le second dynamique
        auto& stack = doc.layer(levels).mask.emplace();
        img::LayerMask sky(255);
        sky.op = img::MaskOp::Subtract;
        sky.name = "Ciel";
        sky.density = .5f;
        img::DynamicMask hue;
        hue.kind = img::DynamicMask::Kind::Hue;
        hue.source = img::DynamicMask::Source::Below;
        img::setDynamicMask(sky, hue);
        stack.more.push_back(std::move(sky));
        auto adjustment = std::make_shared<img::Adjustment>();
        adjustment->kind = img::Adjustment::Kind::Levels;
        adjustment->levelsMaster.inBlack = 10 / 255.f;
        doc.layer(levels).adjustment = adjustment;
        const int words = doc.addLayer("texte");
        auto content = std::make_shared<img::TextContent>();
        content->text = "Bonjour";
        content->family = "Police Absente";
        content->size = 18;
        content->baselineShift = 3;
        content->indentLeft = 10;
        doc.layer(words).text = content;
        Q_UNUSED(group)
        QString error;
        Session session(doc, QString());
        QVERIFY(session.writeNative(dir.filePath(QStringLiteral("d.imagine")), error));
        const CliRun r = imagineCli(dir.path(), {QStringLiteral("info"), QStringLiteral("d.imagine")});
        QCOMPARE(r.code, 0);
        const QJsonObject o = r.json();
        QCOMPARE(o.value(QLatin1String("name")).toString(), QStringLiteral("d.imagine"));
        QCOMPARE(o.value(QLatin1String("file")).toString(), QStringLiteral("d.imagine"));
        QVERIFY(o.value(QLatin1String("width")).toInt() == 30 && o.value(QLatin1String("height")).toInt() == 20 && o.value(QLatin1String("depth")).toInt() == 8);
        QVERIFY(o.value(QLatin1String("mode")).toString() == QLatin1String("Rgb") && o.value(QLatin1String("resolution")).toDouble() == 150);
        QVERIFY(!o.contains(QLatin1String("history")) && !o.contains(QLatin1String("canUndo")) && !o.contains(QLatin1String("revision")));
        const auto named = [](const QJsonArray& list, const char* name) {
            for (const QJsonValue& v : list)
                if (v.toObject().value(QLatin1String("name")).toString() == QLatin1String(name)) return v.toObject();
            return QJsonObject();
        };
        const QJsonArray layers = o.value(QLatin1String("layers")).toArray(); // de haut en bas
        QCOMPARE(layers.last().toObject().value(QLatin1String("name")).toString(), QStringLiteral("fond"));
        const QJsonObject base = named(layers, "fond"), folder = named(layers, "groupe"), text = named(layers, "texte"), curve = named(layers, "niveaux");
        QCOMPARE(base.value(QLatin1String("kind")).toString(), QStringLiteral("Pixel"));
        QCOMPARE(base.value(QLatin1String("bounds")).toArray(), (QJsonArray{3, 4, 1, 1}));
        QCOMPARE(folder.value(QLatin1String("kind")).toString(), QStringLiteral("Group"));
        const QJsonObject in = folder.value(QLatin1String("children")).toArray().first().toObject();
        QVERIFY(in.value(QLatin1String("blend")).toString() == QLatin1String("Multiply") && in.value(QLatin1String("hasMask")).toBool());
        QVERIFY(qAbs(in.value(QLatin1String("opacity")).toDouble() - 0.502) < 0.001);
        QVERIFY(!in.contains(QLatin1String("masks"))); // un masque ordinaire se dit comme avant
        const QJsonArray masks = curve.value(QLatin1String("masks")).toArray();
        QCOMPARE(masks.size(), 2);
        QVERIFY(masks[0].toObject().value(QLatin1String("dynamic")).isNull() && masks[0].toObject().value(QLatin1String("name")).isNull());
        const QJsonObject sky2 = masks[1].toObject();
        QCOMPARE(sky2.value(QLatin1String("name")).toString(), QStringLiteral("Ciel"));
        QCOMPARE(sky2.value(QLatin1String("operation")).toString(), QStringLiteral("subtract"));
        QCOMPARE(sky2.value(QLatin1String("dynamic")).toString(), QStringLiteral("hue"));
        QCOMPARE(sky2.value(QLatin1String("source")).toString(), QStringLiteral("below"));
        QCOMPARE(sky2.value(QLatin1String("density")).toDouble(), 0.5);
        const QJsonObject fx = in.value(QLatin1String("effects")).toObject();
        QCOMPARE(fx.value(QLatin1String("items")).toArray().first().toObject().value(QLatin1String("kind")).toString(), QStringLiteral("Drop Shadow"));
        QVERIFY(!fx.contains(QLatin1String("data")));
        QCOMPARE(curve.value(QLatin1String("adjustment")).toObject().value(QLatin1String("kind")).toString(), QStringLiteral("levels"));
        QCOMPARE(curve.value(QLatin1String("adjustment")).toObject().value(QLatin1String("params")).toObject().value(QLatin1String("inBlack")).toDouble(), 10.0);
        const QJsonObject t = text.value(QLatin1String("text")).toObject();
        QVERIFY(t.value(QLatin1String("text")).toString() == QLatin1String("Bonjour") && qAbs(t.value(QLatin1String("sizePt")).toDouble() - 8.64) < 1e-3 && // 18 px à 150 ppp
                !t.contains(QLatin1String("runs")));
        // Une police absente est signalée ; --compact tient en une ligne, --detail ajoute passages et réglages
        QVERIFY(o.value(QLatin1String("warnings")).toArray().first().toString().contains(QStringLiteral("Police Absente")));
        const CliRun compact = imagineCli(dir.path(), {QStringLiteral("info"), QStringLiteral("--compact"), QStringLiteral("--detail"), QStringLiteral("d.imagine")});
        QCOMPARE(compact.out.count(QLatin1Char('\n')), 1);
        QVERIFY(r.out.contains(QStringLiteral("\n  \"width\": 30,\n")));
        const QJsonArray detailed = compact.json().value(QLatin1String("layers")).toArray();
        const QJsonObject words1 = named(detailed, "texte").value(QLatin1String("text")).toObject();
        const QJsonObject run1 = words1.value(QLatin1String("runs")).toArray().first().toObject();
        QCOMPARE(run1.value(QLatin1String("len")).toInt(), 7);
        QVERIFY(qAbs(run1.value(QLatin1String("sizePt")).toDouble() - 8.64) < 1e-3 && qAbs(run1.value(QLatin1String("baselineShift")).toDouble() - 1.44) < 1e-3);
        QVERIFY(qAbs(words1.value(QLatin1String("paragraphs")).toArray().first().toObject().value(QLatin1String("indentLeft")).toDouble() - 4.8) < 1e-3);
        QVERIFY(named(detailed, "groupe").value(QLatin1String("children")).toArray().first().toObject().value(QLatin1String("effects")).toObject().contains(QLatin1String("data")));
        QCOMPARE(imagineCli(dir.path(), {QStringLiteral("info"), QStringLiteral("absent.psd")}).code, 1);
    }

    // imagine-cli run : les commandes dans l'ordre, leurs réglages, le résultat enregistré ou rien du tout
    void cliRun()
    {
        QTemporaryDir dir;
        const auto at = [&](const char* n) { return dir.filePath(QLatin1String(n)); };
        const auto run = [&](const QStringList& args) { return imagineCli(dir.path(), QStringList{QStringLiteral("run")} + args); };
        const QImage image = cliImage();
        QVERIFY(image.save(at("a.png")));
        const QByteArray before = readBytes(at("a.png"));
        CliRun r = run({QStringLiteral("a.png"), QStringLiteral("--cmd"), QStringLiteral("image.adjustments.invert"), QStringLiteral("--cmd=select.deselect"), QStringLiteral("--out"), QStringLiteral("b.png")});
        QVERIFY2(r.code == 0 && r.err.isEmpty(), qPrintable(r.err));
        QCOMPARE(r.out, QStringLiteral("{\"command\":\"image.adjustments.invert\",\"result\":{}}\n{\"command\":\"select.deselect\",\"result\":null}\n"));
        QImage inverted = image;
        inverted.invertPixels(QImage::InvertRgb);
        QVERIFY(samePixels(at("b.png"), inverted));
        QCOMPARE(readBytes(at("a.png")), before);
        // Les réglages d'une boîte, tels que commands les montre : un seuil au milieu
        const QJsonObject described = imagineCli(dir.path(), {QStringLiteral("commands"), QStringLiteral("image.imageSize"), QStringLiteral("--json")}).json();
        QJsonArray values = described.value(QLatin1String("params")).toObject().value(QLatin1String("values")).toArray();
        QVERIFY(values.size() > 3 && values[0].toString() == QLatin1String("s:64"));
        values[0] = QStringLiteral("s:12");
        values[2] = QStringLiteral("s:8");
        const QString params = QString::fromUtf8(QJsonDocument(values).toJson(QJsonDocument::Compact));
        r = run({QStringLiteral("a.png"), QStringLiteral("--cmd"), QStringLiteral("image.imageSize"), QStringLiteral("--params"), params, QStringLiteral("--out=grand.png")});
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QCOMPARE(QImage(at("grand.png")).size(), QSize(12, 8));
        r = run({QStringLiteral("a.png"), QStringLiteral("--cmd"), QStringLiteral("image.imageSize"), QStringLiteral("--params"), QStringLiteral("{\"values\":%1}").arg(params), QStringLiteral("--out=grand2.png")});
        QCOMPARE(QImage(at("grand2.png")).size(), QSize(12, 8));
        // Nouveau document
        r = run({QStringLiteral("--new"), QStringLiteral("{\"width\":5,\"height\":3,\"background\":\"#204060\",\"mode\":\"rgb\",\"depth\":16}"), QStringLiteral("--out"), QStringLiteral("n.png"),
                 QStringLiteral("--cmd"), QStringLiteral("document.inspect")});
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QVERIFY(QImage(at("n.png")).size() == QSize(5, 3) && QImage(at("n.png")).pixelColor(2, 1) == QColor(0x20, 0x40, 0x60));
        QCOMPARE(r.json().value(QLatin1String("result")).toObject().value(QLatin1String("depth")).toInt(), 16);
        // Des paramètres nommés pour les commandes qui demanderaient un fichier
        r = run({QStringLiteral("a.png"), QStringLiteral("--cmd=file.placeEmbedded"), QStringLiteral("--params={\"path\":\"b.png\"}"), QStringLiteral("--cmd=file.saveACopy"), QStringLiteral("--params={\"path\":\"copie.psd\"}")});
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QCOMPARE(imagineCli(dir.path(), {QStringLiteral("info"), QStringLiteral("copie.psd")}).json().value(QLatin1String("layers")).toArray().first().toObject().value(QLatin1String("kind")).toString(), QStringLiteral("Smart Object"));
        // Échecs : code 1, la commande nommée, et rien d'enregistré
        const QList<QStringList> failures{
            {QStringLiteral("--cmd"), QStringLiteral("nope")},
            {QStringLiteral("--cmd"), QStringLiteral("layer.ungroupLayers"), QStringLiteral("--cmd"), QStringLiteral("nope")},
            {QStringLiteral("--cmd"), QStringLiteral("filter.blur.gaussianBlur"), QStringLiteral("--params"), QStringLiteral("{\"rayon\":2}")},
            {QStringLiteral("--cmd"), QStringLiteral("filter.blur.gaussianBlur"), QStringLiteral("--params"), QStringLiteral("[\"c:9\"]")},
            {QStringLiteral("--cmd"), QStringLiteral("image.adjustments.invert"), QStringLiteral("--params"), QStringLiteral("[\"s:1\"]")},
            {QStringLiteral("--cmd"), QStringLiteral("image.adjustments.invert {\"a\":1}")},
            {QStringLiteral("--cmd"), QStringLiteral("file.exit")},
            {QStringLiteral("--cmd"), QStringLiteral("file.print")},
            {QStringLiteral("--cmd"), QStringLiteral("file.save")},
            {QStringLiteral("--cmd"), QStringLiteral("file.saveAs"), QStringLiteral("--params"), QStringLiteral("{\"path\":\"a.png\"}")},
        };
        for (const QStringList& f : failures) {
            r = run(QStringList{QStringLiteral("a.png")} + f + QStringList{QStringLiteral("--out"), QStringLiteral("z.png")});
            QVERIFY2(r.code == 1 && r.err.startsWith(QStringLiteral("error: ")), qPrintable(f.join(QLatin1Char(' ')) + r.err));
            QVERIFY(!QFileInfo::exists(at("z.png")));
        }
        QCOMPARE(readBytes(at("a.png")), before);
        QVERIFY(run({QStringLiteral("a.png"), QStringLiteral("--cmd=nope")}).err.contains(QStringLiteral("`nope`: ")));
        QVERIFY(run({QStringLiteral("--new={\"bogus\":1}"), QStringLiteral("--out=z.png")}).err.startsWith(QStringLiteral("error: --new: ")));
        // --out sur la source : refusé avant de rien jouer, permis par --in-place ; un JPEG ne redit pas qu'il perd des détails
        r = run({QStringLiteral("a.png"), QStringLiteral("--cmd=image.adjustments.invert"), QStringLiteral("--out=a.png")});
        QVERIFY(r.code == 1 && r.out.isEmpty() && readBytes(at("a.png")) == before);
        QVERIFY(run({QStringLiteral("a.png"), QStringLiteral("--out=j.jpg")}).err.isEmpty());
        QCOMPARE(run({QStringLiteral("a.png"), QStringLiteral("--cmd=image.adjustments.invert"), QStringLiteral("--out=a.png"), QStringLiteral("--in-place")}).code, 0);
        QVERIFY(samePixels(at("a.png"), inverted));
        for (const QStringList& usage : {QStringList{}, {QStringLiteral("a.png")}, {QStringLiteral("--out=z.png")}, {QStringLiteral("a.png"), QStringLiteral("--new={}"), QStringLiteral("--out=z.png")},
                                         {QStringLiteral("a.png"), QStringLiteral("--params={}"), QStringLiteral("--cmd=x")}, {QStringLiteral("a.png"), QStringLiteral("--cmd=x"), QStringLiteral("--params={")},
                                         {QStringLiteral("a.png"), QStringLiteral("--cmd=x"), QStringLiteral("--params={}"), QStringLiteral("--params={}")}})
            QCOMPARE(run(usage).code, 2);
    }

    // Les réglages par leur nom, ceux de photocraft-cli : les mêmes pixels que la boîte, les plages et les noms vérifiés
    void cliNamedSettings()
    {
        QTemporaryDir dir;
        const auto at = [&](const QString& n) { return dir.filePath(n); };
        QImage image(48, 36, QImage::Format_RGB32);
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) image.setPixelColor(x, y, QColor(x * 5, y * 7, (x / 6 + y / 6) % 2 * 200));
        QVERIFY(image.save(at(QStringLiteral("a.png"))));
        const auto play = [&](const char* id, const QString& params, const QString& out) {
            return imagineCli(dir.path(), {QStringLiteral("run"), QStringLiteral("a.png"), QStringLiteral("--cmd"), QLatin1String(id), QStringLiteral("--params"), params, QStringLiteral("--out"), out}, "fr");
        };
        const std::array<const char*, 3> same[] = {
            {"filter.blur.gaussianBlur", R"({"radius":2.5})", R"(["-","s:2.5"])"},
            {"filter.sharpen.unsharpMask", R"({"amount":200,"radius":3,"threshold":4})", R"(["-","s:200","-","s:3","-","s:4"])"},
            {"filter.distort.zigZag", R"({"amount":40,"ridges":7,"style":"outFromCenter"})", R"(["-","s:40","-","s:7","-","c:1"])"},
            {"filter.other.offset", R"({"horizontal":5,"undefinedAreas":"repeat"})", R"(["-","s:5","s:0","b:0","b:1","b:0"])"},
            {"filter.blur.radialBlur", R"({"amount":30,"method":"zoom","centerX":0.25})", R"(["-","s:30","-","b:0","b:1","b:0","b:1","b:0","l:[0.25,0.5]"])"},
            {"image.adjustments.threshold", R"({"level":90})", R"(["-","s:90"])"},
            {"filter.distort.shear", R"({"amount":60})", R"(["-","l:0;0;0.5;0.6;1;0","b:1","b:0"])"},
            {"filter.blur.shapeBlur", R"({"radius":8,"shape":"star"})", R"(["-","s:8","-","l:[6]"])"},
            {"filter.other.hsbHsl", R"({"inputMode":"rgb","rowOrder":"hsl"})", R"(["-","b:1","b:0","b:0","b:0","b:0","b:1"])"},
            {"filter.filterGallery", R"({"effects":[{"filter":"stamp","visible":false},{"filter":"grain","params":{"intensity":80,"grainType":"Soft"}}]})", "[\"-\",\"l:0#grain;intensity=80;grainType=1\"]"},
            {"filter.render.lightingEffects", R"({"lightType":"point","lightX":0.5,"color":"#ff0000"})",
             "[\"-\",\"l:{\\\"version\\\":1,\\\"selected\\\":0,\\\"lights\\\":[[1,0.5,0.2,0.6,0.5,0.55,135,45,1,0,0,75,45,50,0.8]],\\\"surface\\\":[0,0,0,8,0,50,true]}\"]"},
            {"filter.blurGallery.spinBlur", R"({"blurAngle":40})",
             "[\"-\",\"l:{\\\"version\\\":1,\\\"current\\\":4,\\\"points\\\":[[0,0],[1,1]],\\\"speed\\\":50,\\\"taper\\\":0,\\\"effects\\\":[{\\\"enabled\\\":false,\\\"selected\\\":0,\\\"pins\\\":[[0.5,0.5,15,0.35,0.25,0,0,0.5,0.1,0.15]]},{\\\"enabled\\\":false,\\\"selected\\\":0,\\\"pins\\\":[[0.5,0.5,15,0.35,0.25,0,0,0.5,0.1,0.15]]},{\\\"enabled\\\":false,\\\"selected\\\":0,\\\"pins\\\":[[0.5,0.5,15,0.35,0.25,0,0,0.5,0.1,0.15]]},{\\\"enabled\\\":false,\\\"selected\\\":0,\\\"pins\\\":[[0.5,0.5,15,0.35,0.25,0,0,0.5,0.1,0.15]]},{\\\"enabled\\\":true,\\\"selected\\\":0,\\\"pins\\\":[[0.5,0.5,40,0.3,0.3,0,0,0.5,0.1,0.15]]}]}\"]"},
            {"filter.cameraRaw", R"({"exposure":1,"hslSat":[0,0,50,0,0,0,0,0],"gradeShadows":{"hue":40,"sat":30},"pointCurve":[[0,0],[128,160],[255,255]]})",
             R"(["l:exposure=1;hslSat2=50;gradeShadowsHue=40;gradeShadowsSat=30;pointCurve=0,0 128,160 255,255"])"},
            {"image.imageSize", R"({"width":32,"height":24,"resample":"nearest"})", nullptr},
        };
        for (const auto& [id, named, values] : same) {
            CliRun r = play(id, QLatin1String(named), QStringLiteral("nom.png"));
            QVERIFY2(r.code == 0, qPrintable(r.err));
            QVERIFY2(QImage(at(QStringLiteral("nom.png"))).convertToFormat(QImage::Format_RGB32) != image, id);
            if (!values) continue;
            r = play(id, QLatin1String(values), QStringLiteral("boite.png"));
            QVERIFY2(r.code == 0, qPrintable(r.err));
            QVERIFY2(samePixels(at(QStringLiteral("nom.png")), QImage(at(QStringLiteral("boite.png")))), id);
        }
        QCOMPARE(QImage(at(QStringLiteral("nom.png"))).size(), QSize(32, 24));
    }

    void cliNamedSeedsAndMaps()
    {
        QTemporaryDir dir;
        const auto at = [&](const QString& n) { return dir.filePath(n); };
        QImage image(48, 36, QImage::Format_RGB32);
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) image.setPixelColor(x, y, QColor(x * 5, y * 7, (x / 6 + y / 6) % 2 * 200));
        QVERIFY(image.save(at(QStringLiteral("a.png"))));
        const auto play = [&](const char* id, const QString& params, const QString& out) {
            return imagineCli(dir.path(), {QStringLiteral("run"), QStringLiteral("a.png"), QStringLiteral("--cmd"), QLatin1String(id), QStringLiteral("--params"), params, QStringLiteral("--out"), out}, "fr");
        };
        // Une graine : le même bruit chaque fois, un autre pour une autre graine ; 0 par défaut
        const auto noise = [&](const QString& params) {
            const CliRun r = play("filter.noise.addNoise", params, QStringLiteral("bruit.png"));
            return r.code == 0 ? QImage(at(QStringLiteral("bruit.png"))).convertToFormat(QImage::Format_RGB32) : QImage();
        };
        const QImage seven = noise(QStringLiteral("{\"amount\":40,\"seed\":7}"));
        QVERIFY(!seven.isNull() && seven == noise(QStringLiteral("{\"seed\":7,\"amount\":40}")) && seven != noise(QStringLiteral("{\"amount\":40,\"seed\":8}")));
        QCOMPARE(noise(QStringLiteral("{\"amount\":40}")), noise(QStringLiteral("{\"amount\":40,\"seed\":0}")));
        // Hors de ses bornes, la quantité est la plus proche permise (PhotoCraft #27299) ; un texte reste refusé
        QCOMPARE(noise(QStringLiteral("{\"amount\":500,\"seed\":7}")), noise(QStringLiteral("{\"amount\":400,\"seed\":7}")));
        QCOMPARE(noise(QStringLiteral("{\"amount\":-5,\"seed\":7}")), noise(QStringLiteral("{\"amount\":0.1,\"seed\":7}")));
        QVERIFY(noise(QStringLiteral("{\"amount\":\"fort\"}")).isNull());
        // Dispersion : la carte est un fichier, un document ouvert ou l'un de ses calques
        QImage red(8, 8, QImage::Format_RGB32);
        red.fill(QColor(255, 128, 128));
        QVERIFY(red.save(at(QStringLiteral("carte.png"))));
        const auto played = [&](const char* id, const char* params) {
            const CliRun r = play(id, QString::fromUtf8(params), QStringLiteral("filtre.png"));
            if (r.code) qWarning("%s", qPrintable(r.err));
            return r.code == 0 ? QImage(at(QStringLiteral("filtre.png"))).convertToFormat(QImage::Format_RGB32) : QImage();
        };
        const QImage moved = played("filter.distort.displace", R"({"mapPath":"carte.png","horizontal":10,"vertical":0})");
        QVERIFY(!moved.isNull());
        const QColor read = moved.pixelColor(10, 15), there = image.pixelColor(23, 15); // 10 % de 128 : près de 13 pixels lus à droite
        QVERIFY(qAbs(read.red() - there.red()) < 4 && qAbs(read.green() - there.green()) < 4 && qAbs(read.blue() - there.blue()) < 4);
        const QImage own = played("filter.distort.displace", R"({"mapDocument":0,"horizontal":50})");
        QVERIFY(!own.isNull() && own != image);
        QCOMPARE(played("filter.distort.displace", R"({"mapDocument":"a.png","mapLayer":1,"horizontal":50})"), own);
        // Un calque du document même, par son identifiant ou son nom, et ce qui se trouve sous le calque : aucun fichier demandé
        QCOMPARE(played("filter.distort.displace", R"({"mapLayer":1,"horizontal":50})"), own);
        QCOMPARE(played("filter.distort.displace", R"({"mapLayer":"Arrière-plan","horizontal":50})"), own);
        QVERIFY(!played("filter.distort.displace", R"({"mapBelow":true,"horizontal":50})").isNull());
        QVERIFY(samePixels(at(QStringLiteral("filtre.png")), image)); // rien dessous
        for (const auto& [params, said] : {std::pair{R"({"mapLayer":"Absent"})", "introuvable"}, {R"({"mapLayer":99})", "introuvable"},
                                           {R"({"mapBelow":true,"mapLayer":1})", "mapBelow"}, {R"({"horizontal":50})", "mapLayer"}}) {
            const CliRun r = play("filter.distort.displace", QLatin1String(params), QStringLiteral("refus.png"));
            QVERIFY2(r.code != 0 && r.err.contains(QLatin1String(said)), qPrintable(QLatin1String(params) + r.err));
            QVERIFY(!QFile::exists(at(QStringLiteral("refus.png"))));
        }
    }

    void cliNamedGallery()
    {
        QTemporaryDir dir;
        const auto at = [&](const QString& n) { return dir.filePath(n); };
        QImage image(48, 36, QImage::Format_RGB32);
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) image.setPixelColor(x, y, QColor(x * 5, y * 7, (x / 6 + y / 6) % 2 * 200));
        QVERIFY(image.save(at(QStringLiteral("a.png"))));
        const auto play = [&](const char* id, const QString& params, const QString& out) {
            return imagineCli(dir.path(), {QStringLiteral("run"), QStringLiteral("a.png"), QStringLiteral("--cmd"), QLatin1String(id), QStringLiteral("--params"), params, QStringLiteral("--out"), out}, "fr");
        };
        const auto played = [&](const char* id, const char* params) {
            const CliRun r = play(id, QString::fromUtf8(params), QStringLiteral("filtre.png"));
            if (r.code) qWarning("%s", qPrintable(r.err));
            return r.code == 0 ? QImage(at(QStringLiteral("filtre.png"))).convertToFormat(QImage::Format_RGB32) : QImage();
        };
        // Un effet de la Galerie a aussi sa commande ; les épingles et les tracés en liste
        QCOMPARE(played("filter.gallery.grain", R"({"intensity":80,"grainType":1})"), played("filter.filterGallery", R"({"effects":[{"filter":"Grain","intensity":80,"grainType":"soft"}]})"));
        for (const auto& [id, params] : {std::pair{"filter.blurGallery.fieldBlur", R"({"pins":[{"x":0.1,"blur":2},{"x":0.9,"blur":9},{"x":"a"}]})"}, {"filter.blurGallery.irisBlur", R"({"blur":6})"},
                                         {"filter.blurGallery.tiltShift", R"({"blur":6,"angle":30})"}, {"filter.blurGallery.pathBlur", R"({"paths":[{"speed":10},{"speed":4,"points":[[0,0],[1,1]]}]})"},
                                         {"filter.blur.shapeBlur", R"({"radius":8,"shapePath":{"subpaths":[{"knots":[[0,0],[9,0],{"anchor":[0,9]}]}]}})"}}) {
            const QImage done = played(id, params);
            QVERIFY2(!done.isNull() && done != image, id);
        }
        // Une liste vide n'a aucun tracé, l'image ne change pas ; sans liste, ou sans un tracé valable, le tracé de départ (PhotoCraft
        // #31526)
        for (const char* none : {R"({"paths":[]})", R"({"paths":[],"speed":80,"startX":0.1,"endX":0.9})"}) {
            QImage same = played("filter.blurGallery.pathBlur", none);
            same.setColorSpace(image.colorSpace()); // le fichier écrit a un profil
            QCOMPARE(same, image);
        }
        const QImage first = played("filter.blurGallery.pathBlur", "{}");
        QImage drawn = first;
        drawn.setColorSpace(image.colorSpace());
        QVERIFY(drawn != image);
        QCOMPARE(played("filter.blurGallery.pathBlur", R"({"paths":["no path"]})"), first);
        QCOMPARE(played("filter.cameraRaw", R"({"grainAmount":80,"seed":0})"), played("filter.cameraRaw", R"({"grainAmount":80})"));
        QVERIFY(played("filter.cameraRaw", R"({"grainAmount":80,"seed":5})") != played("filter.cameraRaw", R"({"grainAmount":80})"));
        const QJsonObject catalogue = play("filter.filterGallery", QStringLiteral("{\"list\":true}"), QStringLiteral("filtre.png")).json().value(QLatin1String("result")).toObject();
        QCOMPARE(catalogue.value(QLatin1String("filters")).toArray().size(), 47);
    }

    void cliNamedLayers()
    {
        QTemporaryDir dir;
        const auto at = [&](const QString& n) { return dir.filePath(n); };
        QImage image(48, 36, QImage::Format_RGB32);
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) image.setPixelColor(x, y, QColor(x * 5, y * 7, (x / 6 + y / 6) % 2 * 200));
        QVERIFY(image.save(at(QStringLiteral("a.png"))));
        const auto play = [&](const char* id, const QString& params, const QString& out) {
            return imagineCli(dir.path(), {QStringLiteral("run"), QStringLiteral("a.png"), QStringLiteral("--cmd"), QLatin1String(id), QStringLiteral("--params"), params, QStringLiteral("--out"), out}, "fr");
        };
        const auto played = [&](const char* id, const char* params) {
            const CliRun r = play(id, QString::fromUtf8(params), QStringLiteral("filtre.png"));
            if (r.code) qWarning("%s", qPrintable(r.err));
            return r.code == 0 ? QImage(at(QStringLiteral("filtre.png"))).convertToFormat(QImage::Format_RGB32) : QImage();
        };
        // Des calques : leurs réglages et leurs options, tels que info les relit
        const auto top = [&](const char* id, const char* params) {
            const CliRun r = play(id, QString::fromUtf8(params), QStringLiteral("calque.imagine"));
            if (r.code) qWarning("%s", qPrintable(r.err));
            return imagineCli(dir.path(), {QStringLiteral("info"), QStringLiteral("calque.imagine")}).json().value(QLatin1String("layers")).toArray().first().toObject();
        };
        // Un calque de filtre Dispersion et la carte qu'il suit
        const QJsonObject self = top("layer.newFilterLayer.distort.displace", R"(["-","s:50","-","s:20","-","c:0"])").value(QLatin1String("filterLayer")).toObject();
        QCOMPARE(self.value(QLatin1String("command")).toString(), QStringLiteral("filter.distort.displace"));
        QCOMPARE(self.value(QLatin1String("params")).toArray(), (QJsonArray{50, 20, 0}));
        QVERIFY(self.value(QLatin1String("mapBelow")).toBool() && !self.contains(QLatin1String("mapLayer")));
        const QJsonObject other = top("layer.newFilterLayer.distort.displace", R"(["-","s:50","-","s:20","-","c:1\nlayer:Arrière-plan"])").value(QLatin1String("filterLayer")).toObject();
        QVERIFY(other.value(QLatin1String("mapLayer")).toDouble() > 0 && !other.contains(QLatin1String("mapBelow")));
        QJsonObject l = top("layer.newAdjustmentLayer.levels", R"({"inBlack":20,"gamma":1.5,"red":{"outWhite":200},"name":"N","mode":"colorDodge","clipToPrevious":true})");
        const QJsonObject levels = l.value(QLatin1String("adjustment")).toObject().value(QLatin1String("params")).toObject();
        QCOMPARE(l.value(QLatin1String("name")).toString(), QStringLiteral("N"));
        QCOMPARE(l.value(QLatin1String("blend")).toString(), QStringLiteral("Color Dodge"));
        QCOMPARE(levels.value(QLatin1String("inBlack")).toDouble(), 20.0);
        QCOMPARE(levels.value(QLatin1String("gamma")).toDouble(), 1.5);
        QCOMPARE(levels.value(QLatin1String("red")).toObject().value(QLatin1String("outWhite")).toDouble(), 200.0);
        l = top("layer.newAdjustmentLayer.vibrance", R"({"vibrance":500})"); // hors de sa plage : ramené à son bord
        QCOMPARE(l.value(QLatin1String("adjustment")).toObject().value(QLatin1String("params")).toObject().value(QLatin1String("vibrance")).toDouble(), 100.0);
        l = top("layer.newAdjustmentLayer.colorLookup", R"({"lut":"warm"})");
        QCOMPARE(l.value(QLatin1String("adjustment")).toObject().value(QLatin1String("params")).toObject().value(QLatin1String("interpolation")).toString(), QStringLiteral("tetrahedral"));
        l = top("layer.newFillLayer.solidColor", R"({"color":[1,0.5,0],"name":"Orange","opacity":0.4})");
        QCOMPARE(l.value(QLatin1String("kind")).toString(), QStringLiteral("Fill"));
        QVERIFY(l.value(QLatin1String("name")).toString() == QLatin1String("Orange") && qAbs(l.value(QLatin1String("opacity")).toDouble() - 0.4) < 0.01);
        l = top("layer.new.layer", R"({"name":"Neuf","mode":"linearDodge","color":"fuchsia"})");
        QCOMPARE(l.value(QLatin1String("blend")).toString(), QStringLiteral("Linear Dodge (Add)"));
        // Antipoussière et Extrusion ramènent un nombre hors de sa plage à son bord (PhotoCraft #29584, #29820)
        for (const auto& [id, far, near] : {std::tuple{"filter.noise.dustAndScratches", R"({"radius":0,"threshold":-4})", R"({"radius":1,"threshold":0})"},
                                            {"filter.noise.dustAndScratches", R"({"radius":2,"threshold":900})", R"({"radius":2,"threshold":255})"},
                                            {"filter.noise.dustAndScratches", R"({"radius":9000,"threshold":0})", R"({"radius":500,"threshold":0})"},
                                            {"filter.other.maximum", R"({"radius":0.4})", R"({"radius":1})"}, // PhotoCraft #30774
                                            {"filter.other.maximum", R"({"radius":-3})", R"({"radius":1})"},
                                            {"filter.other.maximum", R"({"radius":600,"preserve":"roundness"})", R"({"radius":500,"preserve":"roundness"})"},
                                            {"filter.other.maximum", R"({"radius":0,"preserve":"roundness"})", R"({"radius":0.2,"preserve":"roundness"})"},
                                            {"filter.other.minimum", R"({"radius":0.4})", R"({"radius":1})"}, // PhotoCraft #30889, #30894
                                            {"filter.other.minimum", R"({"radius":600})", R"({"radius":500})"},
                                            {"filter.other.minimum", R"({"radius":0,"preserve":"roundness"})", R"({"radius":0.2,"preserve":"roundness"})"},
                                            {"filter.pixelate.colorHalftone", R"({"maxRadius":1})", R"({"maxRadius":4})"}, // PhotoCraft #27337
                                            {"filter.pixelate.colorHalftone", R"({"maxRadius":8.4})", R"({"maxRadius":8})"},
                                            {"filter.pixelate.colorHalftone", R"({"maxRadius":500})", R"({"maxRadius":127})"},
                                            {"filter.blur.surfaceBlur", R"({"radius":5,"threshold":300})", R"({"radius":5,"threshold":255})"}, // PhotoCraft #32145
                                            {"filter.blur.surfaceBlur", R"({"radius":500,"threshold":90})", R"({"radius":225,"threshold":90})"},
                                            {"filter.other.highPass", R"({"radius":0})", R"({"radius":0.1})"}, // PhotoCraft #30327
                                            {"filter.other.highPass", R"({"radius":5000})", R"({"radius":1000})"},
                                            {"filter.noise.reduceNoise", R"({"strength":99,"preserveDetails":300})", R"({"strength":10,"preserveDetails":100})"}, // PhotoCraft #31758
                                            {"filter.noise.reduceNoise", R"({"strength":-5,"reduceColorNoise":-20})", R"({"strength":0,"reduceColorNoise":0})"},
                                            {"filter.stylize.extrude", R"({"size":1,"depth":-3})", R"({"size":2,"depth":1})"},
                                            {"filter.stylize.extrude", R"({"size":20,"depth":999})", R"({"size":20,"depth":255})"}}) {
            const QImage held = played(id, far);
            QVERIFY2(!held.isNull() && held == played(id, near), far);
        }
        // Rayon 0 du Flou de surface : rien ne change ; au-delà de 100, la boîte n'arrête pas le script (PhotoCraft #32145)
        QImage still = played("filter.blur.surfaceBlur", R"({"radius":0,"threshold":90})");
        still.setColorSpace({}); // celui du fichier compte dans la comparaison
        QCOMPARE(still, image);
        // Onde, de même (PhotoCraft #32483)
        for (const auto& [key, far, near] : {std::tuple{"generators", "0", "1"}, {"wavelengthMin", "0", "1"}, {"wavelengthMin", "0.5", "1"}, {"wavelengthMin", "999", "998"}, {"wavelengthMax", "1", "2"},
                                             {"wavelengthMax", "1000", "999"}, {"amplitudeMin", "0", "1"}, {"amplitudeMin", "999", "998"}, {"amplitudeMax", "1000", "999"}}) {
            const auto wave = [&](const char* value) { return played("filter.distort.wave", qPrintable(QStringLiteral(R"({"%1":%2,"seed":7})").arg(QLatin1String(key), QLatin1String(value)))); };
            const QImage held = wave(far);
            QVERIFY2(!held.isNull() && held == wave(near), key);
        }
        // Cristallisation, à germe donné (PhotoCraft #27718)
        for (const auto& [far, near] : {std::pair{R"({"cellSize":1,"seed":4})", R"({"cellSize":3,"seed":4})"}, {R"({"cellSize":10.6,"seed":4})", R"({"cellSize":11,"seed":4})"},
                                        {R"({"cellSize":1000,"seed":4})", R"({"cellSize":300,"seed":4})"}}) {
            const QImage held = played("filter.pixelate.crystallize", far);
            QVERIFY2(!held.isNull() && held == played("filter.pixelate.crystallize", near), far);
        }
    }

    void cliNamedRefusals()
    {
        QTemporaryDir dir;
        const auto at = [&](const QString& n) { return dir.filePath(n); };
        QImage image(48, 36, QImage::Format_RGB32);
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) image.setPixelColor(x, y, QColor(x * 5, y * 7, (x / 6 + y / 6) % 2 * 200));
        QVERIFY(image.save(at(QStringLiteral("a.png"))));
        const auto play = [&](const char* id, const QString& params, const QString& out) {
            return imagineCli(dir.path(), {QStringLiteral("run"), QStringLiteral("a.png"), QStringLiteral("--cmd"), QLatin1String(id), QStringLiteral("--params"), params, QStringLiteral("--out"), out}, "fr");
        };
        // Refusés avant de rien changer : la raison nomme le réglage
        const std::array<const char*, 3> refused[] = {
            {"filter.blur.gaussianBlur", R"({"rayon":2})", "réglage inconnu « rayon » (attendus : radius)"},
            {"filter.noise.reduceNoise", R"({"preserveDetails":-5})", "un nombre de 0 à 100, et non -5"},
            {"filter.noise.reduceNoise", R"({"reduceColorNoise":200})", "un nombre de 0 à 100, et non 200"},
            {"filter.blur.gaussianBlur", R"({"radius":0})", "« radius » demande un nombre de 0.1 à 1000"},
            {"filter.blur.gaussianBlur", R"({"radius":"2"})", "« radius » demande un nombre"},
            {"filter.noise.dustAndScratches", R"({"radius":"2"})", "« radius » demande un nombre"},
            {"filter.other.maximum", R"({"radius":"grand"})", "« radius » demande un nombre"},
            {"filter.stylize.extrude", R"({"depth":"fort"})", "« depth » demande un nombre"},
            {"filter.pixelate.colorHalftone", R"({"maxRadius":3.5})", "« maxRadius » demande"}, // arrondi non mesuré (PhotoCraft #27337)
            {"filter.blur.radialBlur", R"({"method":"tour"})", "« method » demande spin|zoom"},
            {"image.adjustments.hueSaturation", R"({"hue":200})", "« hue » demande un nombre de -180 à 180"},
            {"image.adjustments.curves", R"({"points":[[0,0]]})", "« points » demande de 2 à 16 points"},
            {"image.crop", R"({"x":1,"y":1})", "le réglage « width » manque"},
            {"layer.new.layer", R"({"mode":"nope"})", "mode de fusion inconnu « nope »"},
            {"select.all", R"({"a":1})", "n'a pas de réglages nommés"},
            {"filter.distort.displace", R"({"horizontal":5})", "Dispersion demande une carte"},
            {"filter.distort.displace", R"({"mapDocument":3})", "introuvable"},
            {"filter.filterGallery", R"({"effects":[{"filter":"nope"}]})", "effet inconnu de la Galerie de filtres : « nope »"},
            {"filter.gallery.grain", R"({"grainType":"nope"})", "« grainType » demande regular|soft"},
            {"filter.blur.shapeBlur", R"({"shapeName":"nope"})", "aucune forme personnalisée nommée « nope »"},
            {"filter.cameraRaw", R"({"hslHue":[1]})", "« hslHue » demande une liste de 8 nombres"},
            // Hors de leur plage, une valeur de liste ou de roue se refuse aussi (PhotoCraft #27257)
            {"filter.cameraRaw", R"({"hslLum":[0,0,0,0,0,0,0,200]})", "« hslLum[7] » demande un nombre de -100 à 100, et non 200"},
            {"filter.cameraRaw", R"({"calibrationSat":[0,-100.5,0]})", "« calibrationSat[1] » demande un nombre de -100 à 100"},
            {"filter.cameraRaw", R"({"gradeShadows":{"sat":-1}})", "« gradeShadows.sat » demande un nombre de 0 à 100, et non -1"},
            {"filter.cameraRaw", R"({"gradeGlobal":{"lum":101}})", "« gradeGlobal.lum » demande un nombre de -100 à 100, et non 101"},
            {"filter.cameraRaw", R"({"pointCurve":[[9,0],[3,4]]})", "« pointCurve » demande de 2 à 16 points"},
        };
        for (const auto& [id, params, why] : refused) {
            const CliRun r = play(id, QLatin1String(params), QStringLiteral("z.png"));
            QVERIFY2(r.code == 1 && r.err.contains(QString::fromUtf8(why)), qPrintable(r.err));
            QVERIFY(!QFileInfo::exists(at(QStringLiteral("z.png"))));
        }
        // commands les montre ; un traitement par lots les prend aussi
        const CliRun shown = imagineCli(dir.path(), {QStringLiteral("commands"), QStringLiteral("filter.blur.gaussianBlur")}, "en");
        QVERIFY2(shown.out.contains(QStringLiteral("{\"radius\":0.1..1000=1}")), qPrintable(shown.out));
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("in")) && image.save(at(QStringLiteral("in/a.png"))));
        QFile steps(at(QStringLiteral("etapes.json")));
        QVERIFY(steps.open(QIODevice::WriteOnly));
        steps.write(R"([["filter.blur.gaussianBlur",{"radius":2.5}],{"command":"image.adjustments.threshold","params":{"level":90}}])");
        steps.close();
        CliRun r = imagineCli(dir.path(), {QStringLiteral("batch"), QStringLiteral("--actions=etapes.json"), QStringLiteral("--in=in"), QStringLiteral("--out=out"), QStringLiteral("--format=png")});
        QVERIFY2(r.code == 0, qPrintable(r.err));
        r = imagineCli(dir.path(), {QStringLiteral("run"), QStringLiteral("a.png"), QStringLiteral("--cmd=filter.blur.gaussianBlur"), QStringLiteral("--params=[\"-\",\"s:2.5\"]"),
                                    QStringLiteral("--cmd=image.adjustments.threshold"), QStringLiteral("--params=[\"-\",\"s:90\"]"), QStringLiteral("--out=attendu.png")});
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QVERIFY(samePixels(at(QStringLiteral("out/a.png")), QImage(at(QStringLiteral("attendu.png")))));
        // Dans un traitement par lots, les réglages se lisent d'après le mode du document où l'étape arrive
        const auto written = [&](const char* json) {
            QFile f(at(QStringLiteral("mode.json")));
            return f.open(QIODevice::WriteOnly) && f.write(json) > 0;
        };
        const auto lot = [&](const char* json) {
            if (!written(json)) return CliRun{};
            return imagineCli(dir.path(), {QStringLiteral("batch"), QStringLiteral("--actions=mode.json"), QStringLiteral("--in=in"), QStringLiteral("--out=out"), QStringLiteral("--format=png")}, "fr");
        };
        r = lot(R"(["image.mode.cmyk",["image.adjustments.levels",{"inBlack":60}],["image.adjustments.curves",{"points":[[0,0],[100,160],[255,255]]}]])");
        QVERIFY2(r.code == 0, qPrintable(r.err));
        r = imagineCli(dir.path(), {QStringLiteral("run"), QStringLiteral("a.png"), QStringLiteral("--cmd=image.mode.cmyk"), QStringLiteral("--cmd=image.adjustments.levels"), QStringLiteral("--params={\"inBlack\":60}"),
                                    QStringLiteral("--cmd=image.adjustments.curves"), QStringLiteral("--params={\"points\":[[0,0],[100,160],[255,255]]}"), QStringLiteral("--out=attendu.png")});
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QVERIFY(samePixels(at(QStringLiteral("out/a.png")), QImage(at(QStringLiteral("attendu.png")))));
        r = lot(R"([["image.adjustments.channelMixer",{"monochrome":true}],["image.imageSize",{"percent":50,"width":30}]])");
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QCOMPARE(QImage(at(QStringLiteral("out/a.png"))).size(), QSize(30, 18));
        r = lot(R"(["image.mode.cmyk",["image.adjustments.channelMixer",{"monochrome":true}]])");
        QVERIFY2(r.code == 1 && r.err.contains(QStringLiteral("`image.adjustments.channelMixer`")) && r.err.contains(QStringLiteral("mélangeur CMJN")), qPrintable(r.err));
        // Un réglage refusé l'est avant d'ouvrir une image
        r = lot(R"([["image.adjustments.levels",{"rayon":60}]])");
        QVERIFY2(r.code == 1 && !r.err.contains(QStringLiteral("FAIL")), qPrintable(r.err));
    }

    // select.rect et command.list, que photocraft-cli joue sans commande de menu
    void cliSelectRect()
    {
        QTemporaryDir dir;
        const auto steps = [&](const QStringList& pairs) { // après chaque réglage, la sélection est remplie de blanc
            QStringList args{QStringLiteral("run"), QStringLiteral("--new={\"width\":20,\"height\":10,\"background\":\"black\"}")};
            for (const QString& p : pairs) args << QStringLiteral("--cmd=select.rect") << QStringLiteral("--params=") + p;
            return imagineCli(dir.path(), args << QStringLiteral("--cmd=edit.fill") << QStringLiteral("--params={\"contents\":\"white\"}") << QStringLiteral("--out=o.png"), "fr");
        };
        const auto white = [&] {
            const QImage o = QImage(dir.filePath(QStringLiteral("o.png"))).convertToFormat(QImage::Format_RGB32);
            int n = 0;
            for (int y = 0; y < o.height(); ++y)
                for (int x = 0; x < o.width(); ++x) n += qRed(o.pixel(x, y)) > 127;
            return n;
        };
        const QString first = QStringLiteral("{\"x\":2,\"y\":1,\"width\":6,\"height\":4}");
        CliRun r = steps({first});
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QVERIFY(r.out.startsWith(QStringLiteral("{\"command\":\"select.rect\",\"result\":null}\n")));
        QCOMPARE(white(), 24);
        QCOMPARE(QImage(dir.filePath(QStringLiteral("o.png"))).pixelColor(2, 1), QColor(Qt::white));
        for (const auto& [mode, count] : {std::pair{"add", 24 + 24 - 8}, {"subtract", 24 - 8}, {"intersect", 8}}) {
            QCOMPARE(steps({first, QStringLiteral("{\"x\":6,\"y\":1,\"width\":6,\"height\":4,\"mode\":\"%1\"}").arg(QLatin1String(mode))}).code, 0);
            QCOMPARE(white(), count);
        }
        QCOMPARE(steps({QStringLiteral("{\"x\":2,\"y\":1,\"width\":8,\"height\":8,\"ellipse\":true,\"antiAlias\":false}")}).code, 0);
        QVERIFY(white() > 40 && white() < 60);
        // Un cadre vide désélectionne ; une ellipse ou une intersection vides le disent
        r = steps({first, QStringLiteral("{\"x\":2,\"y\":1,\"width\":0,\"height\":4}")});
        QVERIFY2(r.code == 0 && !r.out.contains(QStringLiteral("noPixels")), qPrintable(r.err));
        QCOMPARE(white(), 200);
        QVERIFY(steps({QStringLiteral("{\"x\":2,\"y\":1,\"width\":0,\"height\":4,\"ellipse\":true}")}).out.contains(QStringLiteral("{\"noPixels\":true}")));
        QVERIFY(steps({first, QStringLiteral("{\"x\":12,\"y\":1,\"width\":3,\"height\":4,\"mode\":\"intersect\"}")}).out.contains(QStringLiteral("{\"noPixels\":true}")));
        for (const char* mode : {"subtract", "intersect"}) { // une ligne qui ne laisse rien aussi (PhotoCraft #33061)
            const bool minus = QLatin1String(mode) == QLatin1String("subtract");
            const QString line = QStringLiteral("{\"x\":0,\"y\":%1,\"width\":20,\"height\":1,\"line\":\"row\",\"mode\":\"%2\"}");
            QVERIFY(steps({line.arg(3).arg(QStringLiteral("replace")), line.arg(minus ? 3 : 5).arg(QLatin1String(mode))}).out.contains(QStringLiteral("{\"noPixels\":true}")));
        }
        QVERIFY(steps({QStringLiteral("{\"x\":2,\"y\":1,\"width\":4,\"height\":4,\"ellipse\":true,\"feather\":6}")}).out.contains(QStringLiteral("{\"noPixelsAbove50Percent\":true}")));
        QVERIFY(steps({QStringLiteral("{\"x\":2,\"y\":1,\"width\":4}")}).err.contains(QStringLiteral("le réglage « height » manque")));
        // La liste des commandes est celle de commands --json
        r = imagineCli(dir.path(), {QStringLiteral("run"), QStringLiteral("--new={}"), QStringLiteral("--cmd=command.list")});
        QCOMPARE(r.code, 0);
        QSet<QString> ids;
        for (const QJsonValue& v : r.json().value(QLatin1String("result")).toArray()) ids << v.toObject().value(QLatin1String("id")).toString();
        QCOMPARE(ids.size(), QJsonDocument::fromJson(imagineCli(dir.path(), {QStringLiteral("commands"), QStringLiteral("--json")}).out.toUtf8()).array().size());
        QVERIFY(ids.contains(QStringLiteral("select.rect")) && ids.contains(QStringLiteral("command.list")) && ids.contains(QStringLiteral("edit.fill")));
    }

    // type.setPathPlacement, que photocraft-cli joue sans commande de menu : place du texte et moitié opposée du tracé
    void cliTextPathPlacement()
    {
        QTemporaryDir dir;
        using img::Knot;
        img::TextContent t;
        t.text = "HAUT\nBAS";
        t.size = 24;
        t.align = img::TextContent::Align::Center;
        QVERIFY(img::putTextOnPath(t, img::Subpath{true, {Knot::corner(150, 60), Knot::corner(250, 60), Knot::corner(250, 240), Knot::corner(50, 240), Knot::corner(50, 60)}}, 0));
        img::Document doc(300, 300);
        doc.resolution = 72;
        doc.addLayer("Sceau");
        doc.layer(0).text = std::make_shared<img::TextContent>(t);
        renderTextLayer(doc.layer(0));
        QVERIFY(img::contentBounds(doc.layer(0)).bottom() < 150);
        {
            const std::vector<uint8_t> bytes = img::encodeDocument(doc);
            QFile file(dir.filePath(QStringLiteral("a.imagine")));
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(reinterpret_cast<const char*>(bytes.data()), qint64(bytes.size())) == qint64(bytes.size()));
        }
        const auto play = [&](const QString& params) {
            return imagineCli(dir.path(), {QStringLiteral("run"), QStringLiteral("a.imagine"), QStringLiteral("--cmd=type.setPathPlacement"), QStringLiteral("--params=") + params, QStringLiteral("--out=b.imagine")}, "fr");
        };
        CliRun r = play(QStringLiteral("{\"lowerHalf\":true}"));
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QCOMPARE(r.json().value(QLatin1String("result")).toObject(), QJsonObject({{"start", 0}, {"end", QJsonValue()}, {"flip", false}, {"lowerHalf", true}}));
        img::Document back(1, 1);
        std::string why;
        {
            QFile file(dir.filePath(QStringLiteral("b.imagine")));
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QByteArray bytes = file.readAll();
            QVERIFY(img::decodeDocument(reinterpret_cast<const uint8_t*>(bytes.constData()), size_t(bytes.size()), back, why));
        }
        QVERIFY(back.layer(0).text->shape->lowerHalf && img::contentBounds(back.layer(0)).bottom() > 235);
        r = play(QStringLiteral("{\"start\":10,\"end\":300,\"flip\":true}"));
        QCOMPARE(r.json().value(QLatin1String("result")).toObject(), QJsonObject({{"start", 10}, {"end", 300}, {"flip", true}, {"lowerHalf", false}}));
        r = play(QStringLiteral("{\"end\":null}"));
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QVERIFY(play(QStringLiteral("{\"start\":20,\"end\":10}")).err.contains(QStringLiteral("avant son début")));
        QVERIFY(play(QStringLiteral("{\"lowerHalf\":1}")).code != 0);
        r = imagineCli(dir.path(), {QStringLiteral("run"), QStringLiteral("--new={}"), QStringLiteral("--cmd=type.setPathPlacement"), QStringLiteral("--params={\"flip\":true}")}, "fr");
        QVERIFY(r.code == 1);
    }

    // Un texte que son cadre coupe : textCut et un avertissement, une fois par mesure (PhotoCraft #28290)
    void cliTextCut()
    {
        QTemporaryDir dir;
        img::Document doc(640, 480);
        doc.resolution = 72;
        // Tout sélectionner doit prendre les deux textes seuls. Un calque de pixels ordinaire griserait OpenType (#32344).
        doc.layer(doc.addLayer("fond")).background = true;
        for (const char* name : {"Head", "Foot"}) {
            auto t = std::make_shared<img::TextContent>();
            t->family = QFontInfo(QFont()).family().toStdString();
            t->text = "Enormous headline that cannot fit";
            t->box = true;
            t->boxW = 200;
            t->boxH = 80;
            t->size = 50;
            doc.layer(doc.addLayer(name)).text = t;
        }
        doc.setActive(1);
        Session session(std::move(doc), QString());
        QString error;
        QVERIFY(session.writeNative(dir.filePath(QStringLiteral("t.imagine")), error));
        const auto cut = cutText(*session.doc().layer(1).text);
        QVERIFY(cut);
        const auto lines = [](const CliRun& r) {
            QList<QJsonObject> out;
            for (const QString& l : r.out.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) out << QJsonDocument::fromJson(l.toUtf8()).object();
            return out;
        };
        const QString step = QStringLiteral("--cmd=type.openType.standardLigatures");
        CliRun r = imagineCli(dir.path(), {QStringLiteral("run"), QStringLiteral("t.imagine"), step, step, QStringLiteral("--cmd=select.all")}, "en");
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QList<QJsonObject> steps = lines(r);
        QCOMPARE(steps.size(), 3);
        const QJsonObject report = steps[0].value(QLatin1String("result")).toObject().value(QLatin1String("textCut")).toObject();
        QCOMPARE(report, (QJsonObject{{QStringLiteral("drawn"), cut->drawn}, {QStringLiteral("characters"), cut->characters}, {QStringLiteral("heightNeeded"), cut->needed}}));
        qint64 uid = -1; // celui du document rouvert
        for (const QJsonValue& v : imagineCli(dir.path(), {QStringLiteral("info"), QStringLiteral("t.imagine")}).json().value(QLatin1String("layers")).toArray())
            if (v.toObject().value(QLatin1String("name")).toString() == QStringLiteral("Head")) uid = v.toObject().value(QLatin1String("id")).toInteger();
        const QString warning = QStringLiteral("type layer \"Head\" (layer %1): %2 of %3 characters fit its text box; the box needs a height of %4 px and has 80")
                                    .arg(uid).arg(cut->drawn).arg(cut->characters).arg(cut->needed);
        QCOMPARE(steps[0].value(QLatin1String("warnings")).toArray(), QJsonArray{warning});
        QCOMPARE(r.err.count(warning), 1);                             // une seule fois
        QVERIFY(!steps[1].contains(QLatin1String("warnings")) && steps[1].value(QLatin1String("result")).toObject().contains(QLatin1String("textCut")));
        QVERIFY(!steps[2].value(QLatin1String("result")).toObject().contains(QLatin1String("textCut"))); // pas une commande de texte
        // Deux calques choisis : un avertissement chacun ; info --detail donne la même mesure
        r = imagineCli(dir.path(), {QStringLiteral("run"), QStringLiteral("t.imagine"), QStringLiteral("--cmd=select.allLayers"), step}, "fr");
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QCOMPARE(lines(r).value(1).value(QLatin1String("warnings")).toArray().size(), 2);
        QVERIFY(r.err.contains(QStringLiteral("calque de texte « Head »")) && r.err.contains(QStringLiteral("calque de texte « Foot »")) && r.err.contains(QStringLiteral("une hauteur de %1 px et il en a 80").arg(cut->needed)));
        r = imagineCli(dir.path(), {QStringLiteral("info"), QStringLiteral("--detail"), QStringLiteral("t.imagine")});
        QCOMPARE(r.out.count(QStringLiteral("\"textCut\"")), 2);
    }

    // run peut commencer par Photomerge ou Fusion HDR Pro, avec leurs propres images
    void cliRunMerges()
    {
        QTemporaryDir dir;
        const auto at = [&](const char* n) { return dir.filePath(QLatin1String(n)); };
        QImage dark(48, 32, QImage::Format_RGB32), light = dark, middle = dark;
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 48; ++x) {
                const int v = 20 + (x * 3 + y * 2) % 60;
                dark.setPixelColor(x, y, QColor(v, v, v));
                middle.setPixelColor(x, y, QColor(2 * v, 2 * v, 2 * v));
                light.setPixelColor(x, y, QColor(3 * v, 3 * v, 3 * v));
            }
        QVERIFY(dark.save(at("1.png")) && middle.save(at("2.png")) && light.save(at("3.png")));
        CliRun r = imagineCli(dir.path(), {QStringLiteral("run"), QStringLiteral("--cmd=file.automate.mergeToHdrPro"),
                                           QStringLiteral("--params={\"paths\":[\"1.png\",\"2.png\",\"3.png\"],\"exposures\":[0.25,1,4],\"align\":false,\"mode\":32}"), QStringLiteral("--out=hdr.exr")});
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QCOMPARE(imagineCli(dir.path(), {QStringLiteral("info"), QStringLiteral("hdr.exr")}).json().value(QLatin1String("depth")).toInt(), 32);
        // Une source n'est pas remplacée par la fusion
        const QByteArray before = readBytes(at("1.png"));
        r = imagineCli(dir.path(), {QStringLiteral("run"), QStringLiteral("--cmd=file.automate.mergeToHdrPro"), QStringLiteral("--params={\"paths\":[\"1.png\",\"2.png\"]}"), QStringLiteral("--out=1.png")});
        QVERIFY(r.code == 1 && readBytes(at("1.png")) == before);
        // Deux moitiés d'une même image détaillée, assemblées côte à côte
        QImage scene(300, 120, QImage::Format_RGB32);
        QRandomGenerator random(7);
        scene.fill(Qt::darkGreen);
        {
            QPainter p(&scene);
            for (int i = 0; i < 260; ++i) p.fillRect(int(random.bounded(1 << 20) % 290), int(random.bounded(1 << 20) % 110), 4 + int(random.bounded(1 << 20) % 14), 4 + int(random.bounded(1 << 20) % 14), QColor(int(random.bounded(1 << 20) % 256), int(random.bounded(1 << 20) % 256), int(random.bounded(1 << 20) % 256)));
        }
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("vues")));
        QVERIFY(scene.copy(0, 0, 190, 120).save(at("vues/g.png")) && scene.copy(110, 0, 190, 120).save(at("vues/d.png")));
        r = imagineCli(dir.path(), {QStringLiteral("run"), QStringLiteral("--cmd=file.automate.photomerge"), QStringLiteral("--params={\"input\":\"vues\",\"layout\":\"reposition\"}"), QStringLiteral("--out=pano.png")});
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QVERIFY(qAbs(QImage(at("pano.png")).width() - 300) <= 2);
        QCOMPARE(imagineCli(dir.path(), {QStringLiteral("run"), QStringLiteral("--cmd=file.automate.photomerge"), QStringLiteral("--params={}"), QStringLiteral("--out=vide.png")}).code, 1);
    }

    // imagine-cli batch : chaque image du dossier, le bilan, les échecs, le journal et les formes du fichier d'actions
    void cliBatch()
    {
        QTemporaryDir dir;
        const auto at = [&](const char* n) { return dir.filePath(QLatin1String(n)); };
        const auto batch = [&](const char* actions, const char* out, const QStringList& more = {}) {
            return imagineCli(dir.path(), QStringList{QStringLiteral("batch"), QStringLiteral("--actions"), QLatin1String(actions), QStringLiteral("--in"), QStringLiteral("in"), QStringLiteral("--out"), QLatin1String(out)} + more);
        };
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("in/sous")));
        const QImage image = cliImage();
        QImage inverted = image;
        inverted.invertPixels(QImage::InvertRgb);
        const auto isInverted = [&](const QString& path) { return samePixels(path, inverted); };
        QVERIFY(image.save(at("in/a.png")) && image.save(at("in/b.png")) && image.save(at("in/sous/a.png")));
        QVERIFY(writeText(at("in/notes.txt"), "pas une image"));
        // Les étapes Enregistrer et d'affichage sont sautées, comme Désélectionner sans sélection
        QVERIFY(writeText(at("act.json"), "\xEF\xBB\xBF[[\"image.adjustments.invert\",{}],{\"command\":\"file.saveAs\",\"params\":{}},\"view.fitOnScreen\",\"select.deselect\"]"));
        CliRun r = batch("act.json", "o1");
        QVERIFY2(r.code == 0 && r.err.isEmpty(), qPrintable(r.err));
        QCOMPARE(r.out, QStringLiteral("ok    in/a.png -> o1/a.png\nok    in/b.png -> o1/b.png\n2 succeeded, 0 failed\n"));
        QVERIFY(isInverted(at("o1/a.png")) && isInverted(at("o1/b.png")) && samePixels(at("in/a.png"), image));
        // Le dossier source n'est pas remplacé sans --in-place
        const QByteArray before = readBytes(at("in/a.png"));
        r = batch("act.json", "in/../in");
        QVERIFY(r.code == 1 && r.err.contains(QStringLiteral("--in-place")) && readBytes(at("in/a.png")) == before);
        // Un fichier illisible : FAIL, les autres continuent ; le journal est en UTF-16 comme celui de Photoshop
        QVERIFY(writeText(at("in/aa.png"), "rien"));
        r = batch("act.json", "o2", {QStringLiteral("--error-log=log.txt")});
        QVERIFY(r.code == 1 && r.out.endsWith(QStringLiteral("2 succeeded, 1 failed\n")) && r.err.startsWith(QStringLiteral("FAIL  in/aa.png: ")));
        QByteArray log = readBytes(at("log.txt"));
        QVERIFY(log.startsWith("\xFE\xFF"));
        QStringDecoder utf16(QStringDecoder::Utf16);
        const QString told = utf16(log);
        QVERIFY(told.startsWith(QStringLiteral("Start Batch\r\n\r\nFile: \"in/aa.png\"\r\nError: ")) && told.endsWith(QStringLiteral("\r\n\r\nEnd Batch\r\n")));
        r = batch("act.json", "o3", {QStringLiteral("--stop-on-error")});
        QVERIFY(r.code == 1 && r.out.endsWith(QStringLiteral("1 succeeded, 1 failed, 1 skipped\n")) && r.err.contains(QStringLiteral("--stop-on-error: 1 remaining input(s) skipped")));
        QVERIFY(QFile::remove(at("in/aa.png")));
        QCOMPARE(batch("act.json", "o3", {QStringLiteral("--error-log=in/a.png")}).code, 1);
        QCOMPARE(batch("act.json", "o3", {QStringLiteral("--error-log=o3/b.png")}).code, 1);
        QCOMPARE(batch("act.json", "o3", {QStringLiteral("--error-log=act.json")}).code, 1);
        QCOMPARE(readBytes(at("in/a.png")), before);
        // Une commande inconnue fait échouer chaque fichier, et rien n'est enregistré
        QVERIFY(writeText(at("faux.json"), "[\"image.adjustments.invert\",\"nope\"]"));
        r = batch("faux.json", "o4");
        QVERIFY(r.code == 1 && r.out == QStringLiteral("0 succeeded, 2 failed\n") && r.err.contains(QStringLiteral("`nope`: ")) && QDir(at("o4")).isEmpty());
        QCOMPARE(batch("absent.json", "o4").code, 1);
        QVERIFY(writeText(at("casse.json"), "[") && batch("casse.json", "o4").err.startsWith(QStringLiteral("error: actions JSON: ")));
        // Un ensemble : --action, une action qui en joue une autre, une étape désactivée, une action qui s'appelle
        QVERIFY(writeText(at("set.json"), "{\"actions\":[{\"name\":\"A\",\"steps\":[[\"actions.play\",{\"action\":\"B\"}]]},{\"name\":\"B\",\"steps\":[\"image.adjustments.invert\",\"nope\"],\"disabled\":[1]},"
                                          "{\"name\":\"L\",\"steps\":[[\"actions.play\",{\"action\":\"L\"}]]}]}"));
        QVERIFY(batch("set.json", "o5").err.contains(QStringLiteral("`A`, `B`, `L`")));
        QCOMPARE(batch("set.json", "o5", {QStringLiteral("--action=Z")}).code, 1);
        QCOMPARE(batch("act.json", "o5", {QStringLiteral("--action=A")}).code, 1);
        r = batch("set.json", "o5", {QStringLiteral("--action=A")});
        QVERIFY2(r.code == 0 && isInverted(at("o5/a.png")), qPrintable(r.err));
        QCOMPARE(batch("set.json", "o6", {QStringLiteral("--action=L")}).code, 1);
        // L'ensemble du panneau Actions d'Imagine, et un fichier d'actions de Photoshop
        const std::vector<img::ActionSet> sets{{"S", {{.name = "Inverser", .steps = {{.command = "image.adjustments.invert", .label = "Inverser"}}}}}};
        QVERIFY(writeText(at("panneau.json"), QByteArray::fromStdString(img::actionsToJson(sets))));
        img::atn::Report report;
        const std::vector<uint8_t> atn = img::atn::write(sets, report);
        QVERIFY(!atn.empty() && writeText(at("ps.atn"), QByteArray(reinterpret_cast<const char*>(atn.data()), qsizetype(atn.size()))));
        for (const char* file : {"panneau.json", "ps.atn"}) {
            const QByteArray out = QByteArray("o7") + file;
            r = batch(file, out.constData(), {QStringLiteral("--action=Inverser")});
            QVERIFY2(r.code == 0 && isInverted(dir.filePath(QLatin1String(out)) + QStringLiteral("/a.png")), qPrintable(r.err));
        }
    }

    // Les noms des résultats : --recursive, --naming, les collisions et les formats qu'Imagine ne sait que lire
    void cliBatchNames()
    {
        QTemporaryDir dir;
        const auto at = [&](const char* n) { return dir.filePath(QLatin1String(n)); };
        const auto batch = [&](const char* out, const QStringList& more = {}) {
            return imagineCli(dir.path(), QStringList{QStringLiteral("batch"), QStringLiteral("--actions=act.json"), QStringLiteral("--in=in"), QStringLiteral("--out"), QLatin1String(out)} + more);
        };
        const auto listed = [&](const char* out) { return QDir(at(out)).entryList(QDir::Files, QDir::Name); };
        QVERIFY(writeText(at("act.json"), "[]") && QDir(dir.path()).mkpath(QStringLiteral("in/sous")));
        QVERIFY(cliImage().save(at("in/photo.png")) && cliImage().save(at("in/vue.jpg")) && cliImage().save(at("in/sous/photo.png")));
        CliRun r = batch("o1", {QStringLiteral("--recursive"), QStringLiteral("--naming={Name}_{serial:2}{letter}.{ext}"), QStringLiteral("--start-serial=3")});
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QCOMPARE(listed("o1"), (QStringList{QStringLiteral("Photo_03c.png"), QStringLiteral("Photo_05e.png"), QStringLiteral("Vue_04d.jpg")}));
        r = batch("o2", {QStringLiteral("--naming={NAME}{EXT}"), QStringLiteral("--format=bmp")});
        QCOMPARE(listed("o2"), (QStringList{QStringLiteral("PHOTO.BMP"), QStringLiteral("VUE.BMP")}));
        // Deux résultats du même nom : le second remplace le premier, et c'est dit avant de commencer
        r = batch("o3", {QStringLiteral("--recursive"), QStringLiteral("--format=png")});
        QVERIFY(r.code == 0 && r.err.contains(QStringLiteral("in/photo.png et in/sous/photo.png")) && r.err.contains(QStringLiteral("--naming")));
        QCOMPARE(listed("o3").size(), 2);
        // Un résultat ne remplace jamais une source, même avec --in-place et --naming
        r = batch("in", {QStringLiteral("--in-place"), QStringLiteral("--naming={name}.{ext}")});
        QVERIFY(r.code == 1 && r.err.startsWith(QStringLiteral("error: --naming: ")));
        QCOMPARE(batch("in", {QStringLiteral("--in-place")}).code, 0); // chacun le sien
        r = batch("in", {QStringLiteral("--in-place"), QStringLiteral("--naming=photo.png")});
        QCOMPARE(r.code, 1);
        // Placé dans la source, le dossier de sortie n'est pas parcouru : ses images sont d'un traitement précédent
        r = batch("in/sous", {QStringLiteral("--recursive")});
        QVERIFY(r.code == 0 && r.out.endsWith(QStringLiteral("2 succeeded, 0 failed\n")));
        for (const char* bad : {"{nope}", "{name", "name}", "{serial:5}", "a/b", "a:b", "fin.", "fin ", "{serial}?"})
            QVERIFY2(batch("o4", {QStringLiteral("--naming=") + QLatin1String(bad)}).code == 1, bad);
        QCOMPARE(batch("o4", {QStringLiteral("--naming={serial}.{ext}"), QStringLiteral("--start-serial=4294967295")}).code, 1);
        QCOMPARE(batch("o4", {QStringLiteral("--start-serial=0")}).code, 2);
        QVERIFY(!QFileInfo::exists(at("o4")));
        // Un format seulement lu s'enregistre en PSD
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("svg")));
        QVERIFY(writeText(at("svg/x.svg"), "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"6\"><rect width=\"8\" height=\"6\" fill=\"#ff0000\"/></svg>"));
        r = imagineCli(dir.path(), {QStringLiteral("batch"), QStringLiteral("--actions=act.json"), QStringLiteral("--in=svg"), QStringLiteral("--out=o5")});
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QCOMPARE(listed("o5"), QStringList{QStringLiteral("x.psd")});
        QVERIFY(readBytes(at("o5/x.psd")).startsWith("8BPS"));
    }

    // imagine-cli droplet : le dossier de destination, Enregistrer et fermer, et les refus
    void cliDroplet()
    {
        QTemporaryDir dir;
        const auto at = [&](const char* n) { return dir.filePath(QLatin1String(n)); };
        const auto make = [&](const char* name, BatchSettings::Destination to, const char* command) {
            BatchSettings st;
            st.dropletPath = at(name);
            st.destination = to;
            st.source = BatchSettings::Source::Files;
            QString launcher, error;
            return writeDroplet(st, {.name = "A", .steps = {{.command = command, .label = command}}}, QStringLiteral("imagine"), launcher, error);
        };
        using To = BatchSettings::Destination;
        QVERIFY(make("dossier.imaginedroplet", To::Folder, "image.adjustments.invert") && make("place.imaginedroplet", To::SaveAndClose, "image.adjustments.invert"));
        QVERIFY(make("rien.imaginedroplet", To::None, "image.adjustments.invert") && make("faux.imaginedroplet", To::Folder, "nope"));
        const QImage image = cliImage();
        QImage inverted = image;
        inverted.invertPixels(QImage::InvertRgb);
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("in")) && image.save(at("a.png")) && image.save(at("in/b.png")));
        CliRun r = imagineCli(dir.path(), {QStringLiteral("droplet"), QStringLiteral("dossier.imaginedroplet"), QStringLiteral("a.png"), QStringLiteral("in")});
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QCOMPARE(r.out.count(QStringLiteral("ok    ")), 2);
        QVERIFY(samePixels(at("droplet-output/a.png"), inverted));
        QVERIFY(samePixels(at("droplet-output/b.png"), inverted));
        QVERIFY(samePixels(at("a.png"), image));
        QCOMPARE(imagineCli(dir.path(), {QStringLiteral("droplet"), QStringLiteral("dossier.imaginedroplet"), QStringLiteral("a.png"), QStringLiteral("--out"), QStringLiteral("ailleurs")}).code, 0);
        QVERIFY(QFileInfo::exists(at("ailleurs/a.png")));
        // Enregistrer et fermer remplace le fichier, c'est ce que dit le droplet ; --out n'a pas de sens
        QCOMPARE(imagineCli(dir.path(), {QStringLiteral("droplet"), QStringLiteral("place.imaginedroplet"), QStringLiteral("a.png"), QStringLiteral("--out=x")}).code, 1);
        QVERIFY(samePixels(at("a.png"), image));
        QCOMPARE(imagineCli(dir.path(), {QStringLiteral("droplet"), QStringLiteral("place.imaginedroplet"), QStringLiteral("a.png")}).code, 0);
        QVERIFY(samePixels(at("a.png"), inverted));
        r = imagineCli(dir.path(), {QStringLiteral("droplet"), QStringLiteral("faux.imaginedroplet"), QStringLiteral("a.png"), QStringLiteral("--out=y")});
        QVERIFY(r.code == 1 && r.err.startsWith(QStringLiteral("FAIL  a.png: ")) && !QFileInfo::exists(at("y/a.png")));
        QCOMPARE(imagineCli(dir.path(), {QStringLiteral("droplet"), QStringLiteral("rien.imaginedroplet"), QStringLiteral("a.png")}).code, 1);
        QCOMPARE(imagineCli(dir.path(), {QStringLiteral("droplet"), QStringLiteral("dossier.imaginedroplet"), QStringLiteral("absent.png")}).code, 1);
        QCOMPARE(imagineCli(dir.path(), {QStringLiteral("droplet"), QStringLiteral("a.png"), QStringLiteral("a.png")}).code, 1);
        QCOMPARE(imagineCli(dir.path(), {QStringLiteral("droplet"), QStringLiteral("dossier.imaginedroplet")}).code, 2);
    }

    // imagine-cli commands : la liste, le filtre, une commande et les réglages de sa boîte
    void cliCommands()
    {
        QTemporaryDir dir;
        const auto commands = [&](const QStringList& more, const char* lang = "fr") { return imagineCli(dir.path(), QStringList{QStringLiteral("commands")} + more, lang); };
        // Sans argument : un groupe par ligne, ses commandes les plus employées, puis comment continuer (PhotoCraft #27730)
        CliRun r = commands({}, "en");
        QVERIFY(r.code == 0 && r.out.size() < 8000);
        const QString shortList = r.out;
        r = commands({QStringLiteral("--all")});
        QCOMPARE(r.code, 0);
        QVERIFY(r.out.contains(QStringLiteral("\nfilter.blur.gaussianBlur                     Flou gaussien…                   Filtre > Flou\n")));
        const QJsonArray all = QJsonDocument::fromJson(commands({QStringLiteral("--json")}).out.toUtf8()).array();
        QCOMPARE(all.size(), r.out.count(QLatin1Char('\n')));
        QSet<QString> ids;
        for (const QJsonValue& v : all) {
            const QJsonObject o = v.toObject();
            ids << o.value(QLatin1String("id")).toString();
            QVERIFY(!o.value(QLatin1String("label")).toString().isEmpty() && o.contains(QLatin1String("menu")) && o.contains(QLatin1String("shortcut")));
            QCOMPARE(o.value(QLatin1String("disabledReason")).isNull(), o.value(QLatin1String("enabled")).toBool());
        }
        QCOMPARE(ids.size(), all.size()); // chaque identifiant une fois
        QMap<QString, int> groups;
        for (const QString& id : ids) ++groups[id.section(QLatin1Char('.'), 0, 0)];
        const QStringList parts = shortList.split(QStringLiteral("\n\n"));
        QCOMPARE(parts.size(), 2);
        const QStringList summary = parts[0].split(QLatin1Char('\n'));
        QCOMPARE(summary.size(), groups.size());
        for (qsizetype i = 0; i < summary.size(); ++i) {
            const QString group = groups.keys()[i], head = QStringLiteral("%1 (%2): ").arg(group).arg(groups[group]);
            QVERIFY2(summary[i].startsWith(head), qPrintable(summary[i]));
            QStringList shown = summary[i].mid(head.size()).split(QStringLiteral(", "));
            const bool more = shown.last() == QStringLiteral("…");
            if (more) shown.removeLast();
            QCOMPARE(more, shown.size() < groups[group]);
            for (const QString& id : shown) QVERIFY2(ids.contains(id), qPrintable(id));
        }
        QVERIFY(summary.filter(QStringLiteral("edit (")).value(0).contains(QStringLiteral("edit.fill, edit.stroke, edit.undo")));
        QVERIFY(parts[1].startsWith(QStringLiteral("%1 commands in %2 groups. `imagine-cli commands GROUP` lists one group").arg(ids.size()).arg(groups.size())));
        // Un groupe ; plusieurs noms, séparés par une ligne vide ; le nom omis quand l'identifiant le dit déjà
        r = commands({QStringLiteral("workspace")}, "en");
        QCOMPARE(r.out.count(QLatin1Char('\n')), groups[QStringLiteral("workspace")]);
        r = commands({QStringLiteral("select"), QStringLiteral("image.adjustments.invert")}, "en");
        QVERIFY(r.out.contains(QStringLiteral("\nselect.inverse\n")) && r.out.contains(QStringLiteral("\n\nimage.adjustments.invert  Invert\n")));
        QCOMPARE(QJsonDocument::fromJson(commands({QStringLiteral("workspace"), QStringLiteral("select.all"), QStringLiteral("--json")}).out.toUtf8()).array().size(), groups[QStringLiteral("workspace")] + 1);
        // Un nom inconnu : rien sur la sortie, les noms proches dans l'erreur
        const std::pair<const char*, const char*> hints[] = {
            {"selct", "unknown command or group `selct`; did you mean `select`? `imagine-cli commands` lists the groups"},
            {"editundo", "did you mean `edit.undo`?"},
            {"zzzzz", "unknown command or group `zzzzz`; `imagine-cli commands` lists the groups"},
            {"select.al", "unknown command `select.al`; did you mean `select.all` or `select.allLayers`?"},
            {"Edit.Undo", "did you mean `edit.undo`, "},
            {"document.undo", "did you mean `edit.undo`"},
            {"document.new", "did you mean `file.new`, "},
            {"filter.gaussianBlur", "`filter.blur.gaussianBlur`"},
            {"filter.blur.gauss", "`filter.blur.gaussianBlur`"},
        };
        for (const auto& [name, hint] : hints) {
            r = commands({QStringLiteral("select.all"), QLatin1String(name)}, "en");
            QVERIFY2(r.code == 1 && r.out.isEmpty() && r.err.contains(QLatin1String(hint)), qPrintable(r.err));
        }
        r = imagineCli(dir.path(), {QStringLiteral("run"), QStringLiteral("--new={\"width\":5,\"height\":5}"), QStringLiteral("--cmd=document.new")}, "en");
        QVERIFY2(r.code == 1 && r.err.contains(QStringLiteral("`document.new`: unknown command; did you mean `file.new`")), qPrintable(r.err));
        r = commands({QStringLiteral("--filter=GAUSSIAN")});
        QVERIFY(r.code == 0 && r.out.contains(QStringLiteral("filter.blur.gaussianBlur")) && !r.out.contains(QStringLiteral("image.adjustments.invert")));
        r = commands({QStringLiteral("--filter"), QStringLiteral("rien de tel")});
        QVERIFY(r.code == 0 && r.out.isEmpty());
        r = commands({QStringLiteral("filter.blur.gaussianBlur")}, "en");
        QVERIFY(r.code == 0 && r.out.startsWith(QStringLiteral("filter.blur.gaussianBlur  Gaussian Blur")) && r.out.contains(QStringLiteral("(--params)")) && r.out.contains(QStringLiteral("\"s:1\"")));
        QVERIFY(commands({QStringLiteral("image.adjustments.invert"), QStringLiteral("--json")}).json().value(QLatin1String("params")).isNull());
        QCOMPARE(commands({QStringLiteral("nope")}).code, 1);
        QCOMPARE(commands({QStringLiteral("select.all"), QStringLiteral("--filter=x")}).code, 2);
        QCOMPARE(commands({QStringLiteral("select.all"), QStringLiteral("--all")}).code, 2);
    }

    // Les complétions et les pages de manuel, tirées de la ligne de commande : les fichiers que les paquets installent
    void cliDocs()
    {
        QTemporaryDir dir;
        QCOMPARE(QProcess::execute(QStringLiteral(IMAGINE_CLI_DOCS), {dir.path()}), 0);
        const QStringList subcommands{QStringLiteral("convert"), QStringLiteral("info"), QStringLiteral("run"), QStringLiteral("batch"), QStringLiteral("droplet"), QStringLiteral("commands"), QStringLiteral("serve"), QStringLiteral("mcp")};
        const QStringList shells{QStringLiteral("imagine-cli.bash"), QStringLiteral("_imagine-cli"), QStringLiteral("imagine-cli.fish"), QStringLiteral("imagine-cli.elv"), QStringLiteral("_imagine-cli.ps1")};
        QStringList expected = shells, written = QDir(dir.path()).entryList(QDir::Files);
        expected << QStringLiteral("imagine-cli.1");
        for (const QString& s : subcommands) expected << QStringLiteral("imagine-cli-%1.1").arg(s);
        expected.sort();
        written.sort();
        QCOMPARE(written, expected);
        // Chaque sous-commande et chacune de ses options, telles que l'aide les montre
        static const QRegularExpression option(QStringLiteral("^ {2,6}(?:-\\w, )?--([\\w-]+)"), QRegularExpression::MultilineOption);
        for (const QString& name : subcommands) {
            const QString page = QString::fromUtf8(readBytes(dir.filePath(QStringLiteral("imagine-cli-%1.1").arg(name)))).replace(QLatin1String("\\-"), QLatin1String("-"));
            QVERIFY(page.startsWith(QStringLiteral(".TH imagine-cli-%1 1 ").arg(name)) && page.contains(QStringLiteral("\nimagine-cli %1 [OPTIONS]").arg(name)));
            const QString help = imagineCli(dir.path(), {name, QStringLiteral("--help")}, "en").out;
            int options = 0;
            for (auto m = option.globalMatch(help); m.hasNext(); ++options) {
                const QString o = m.next().captured(1);
                QVERIFY2(page.contains(QStringLiteral("--") + o), qPrintable(name + QLatin1Char(' ') + o));
                for (const QString& shell : shells) {
                    const QString text = QString::fromUtf8(readBytes(dir.filePath(shell)));
                    QVERIFY2(text.contains(name) && text.contains((shell.endsWith(QLatin1String(".fish")) ? QStringLiteral("-l ") : QStringLiteral("--")) + o), qPrintable(shell + QLatin1Char(' ') + o));
                }
            }
            QVERIFY(options >= 3);
        }
        // Ce que bash propose
        const QString bash = QStandardPaths::findExecutable(QStringLiteral("bash"));
        if (!bash.isEmpty() && QSysInfo::productType() != QLatin1String("windows")) {
            const auto proposed = [&](const QStringList& words) {
                QProcess p;
                p.setWorkingDirectory(dir.path());
                p.start(bash, QStringList{QStringLiteral("--norc"), QStringLiteral("-c"), QStringLiteral("source ./imagine-cli.bash; COMP_WORDS=(imagine-cli \"$@\"); COMP_CWORD=$#; _imagine-cli; printf '%s\\n' \"${COMPREPLY[@]}\""), QStringLiteral("bash")} + words);
                if (!p.waitForFinished(30000 * kPatience) || p.exitCode() != 0) return QStringList();
                return QString::fromUtf8(p.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            };
            QCOMPARE(proposed({QStringLiteral("co")}), (QStringList{QStringLiteral("convert"), QStringLiteral("commands")}));
            QCOMPARE(proposed({QStringLiteral("convert"), QStringLiteral("--tiff-c")}), QStringList{QStringLiteral("--tiff-compression")});
            QCOMPARE(proposed({QStringLiteral("convert"), QStringLiteral("--tiff-compression"), QString()}), (QStringList{QStringLiteral("none"), QStringLiteral("lzw"), QStringLiteral("zip")}));
            QCOMPARE(proposed({QStringLiteral("info"), QStringLiteral("imagine-cli.f")}), QStringList{QStringLiteral("imagine-cli.fish")});
        }
        if (const QString zsh = QStandardPaths::findExecutable(QStringLiteral("zsh")); !zsh.isEmpty()) QCOMPARE(QProcess::execute(zsh, {QStringLiteral("-n"), dir.filePath(QStringLiteral("_imagine-cli"))}), 0);
        QCOMPARE(QProcess::execute(QStringLiteral(IMAGINE_CLI_DOCS), {}), 2);
    }

    // L'aide, la version et les erreurs d'usage : code 2, l'option nommée, dans les deux langues
    void cliUsage()
    {
        QTemporaryDir dir;
        const auto cli = [&](const QStringList& args, const char* lang = "en") { return imagineCli(dir.path(), args, lang); };
        CliRun r = cli({});
        QVERIFY(r.code == 2 && r.out.isEmpty() && r.err.contains(QStringLiteral("Usage: imagine-cli <COMMAND>")));
        for (const QStringList& ask : {QStringList{QStringLiteral("--help")}, {QStringLiteral("-h")}, {QStringLiteral("help")}}) {
            r = cli(ask);
            QVERIFY(r.code == 0 && r.err.isEmpty());
            for (const char* name : {"convert", "info", "run", "batch", "droplet", "commands", "serve", "mcp"}) QVERIFY(r.out.contains(QStringLiteral("\n  ") + QLatin1String(name)));
        }
        const QString help = cli({QStringLiteral("convert"), QStringLiteral("--help")}).out;
        QVERIFY(help.contains(QStringLiteral("Usage: imagine-cli convert [OPTIONS] <IN> <OUT>")) && help.contains(QStringLiteral("--quality <1-100>")) && help.contains(QStringLiteral("Allow an <OUT>")));
        QCOMPARE(cli({QStringLiteral("help"), QStringLiteral("convert")}).out, help);
        QCOMPARE(cli({QStringLiteral("convert"), QStringLiteral("--fromat"), QStringLiteral("--help")}).out, help); // l'aide l'emporte
        QVERIFY(cli({QStringLiteral("convert"), QStringLiteral("--help")}, "fr").out.contains(QStringLiteral("Permet un fichier <OUT>")));
        for (const QStringList& ask : {QStringList{QStringLiteral("--version")}, {QStringLiteral("-V")}, {QStringLiteral("info"), QStringLiteral("--version")}}) {
            r = cli(ask);
            QCOMPARE(r.out, QStringLiteral("imagine-cli " IMAGINE_VERSION "\n"));
            QCOMPARE(r.code, 0);
        }
        const std::pair<QStringList, const char*> wrong[] = {
            {{QStringLiteral("cnvert")}, "unrecognized subcommand 'cnvert'"},
            {{QStringLiteral("convert"), QStringLiteral("a.png"), QStringLiteral("b.png"), QStringLiteral("--fromat=png")}, "unexpected argument '--fromat' found"},
            {{QStringLiteral("convert"), QStringLiteral("a.png")}, "<OUT>"},
            {{QStringLiteral("convert"), QStringLiteral("a.png"), QStringLiteral("b.png"), QStringLiteral("c.png")}, "unexpected argument 'c.png' found"},
            {{QStringLiteral("convert"), QStringLiteral("a.png"), QStringLiteral("b.png"), QStringLiteral("--quality=80"), QStringLiteral("--quality=60")}, "cannot be used multiple times"},
            {{QStringLiteral("convert"), QStringLiteral("a.png"), QStringLiteral("b.png"), QStringLiteral("--quality=0")}, "'--quality <1-100>': 0 is not in 1..=100"},
            {{QStringLiteral("convert"), QStringLiteral("a.png"), QStringLiteral("b.png"), QStringLiteral("--format"), QStringLiteral("--in-place")}, "a value is required for '--format <EXT>'"},
            {{QStringLiteral("info"), QStringLiteral("a.png"), QStringLiteral("--compact=1")}, "unexpected value '1' for '--compact'"},
            {{QStringLiteral("batch"), QStringLiteral("--in=x")}, "--actions <FILE>, --out <DIR>"},
        };
        for (const auto& [args, message] : wrong) {
            r = cli(args);
            QVERIFY2(r.code == 2 && r.out.isEmpty() && r.err.startsWith(QStringLiteral("error: ")) && r.err.contains(QLatin1String(message)), qPrintable(r.err));
        }
        // Un nom qui commence par « - » s'écrit avec « = » ou après « -- »
        QVERIFY(cliImage().save(dir.filePath(QStringLiteral("-a.png"))));
        QCOMPARE(cli({QStringLiteral("convert"), QStringLiteral("--"), QStringLiteral("-a.png"), QStringLiteral("-b.bmp")}).code, 0);
        QCOMPARE(cli({QStringLiteral("run"), QStringLiteral("--out=-c.png"), QStringLiteral("--"), QStringLiteral("-a.png")}).code, 0);
        QCOMPARE(QImage(dir.filePath(QStringLiteral("-c.png"))).size(), cliImage().size());
        // Aucun réglage de l'utilisateur n'est lu ni écrit : seul le programme laisse ses dossiers
        const QStringList data = QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/Imagine")).entryList({QStringLiteral("imagine-cli-*")}, QDir::Dirs);
        QVERIFY(data.isEmpty());
    }

    // ---- Le pilotage externe (src/remote) : ses règles de sécurité

    // Le jeton : 256 bits du générateur du système, comparé en entier, gardé dans un fichier que seul son propriétaire lit
    void remoteToken()
    {
        const QString token = remote::newToken();
        QVERIFY(remote::isToken(token) && token != remote::newToken());
        QVERIFY(remote::isToken(token.toUpper()) && !remote::isToken(token.left(63)) && !remote::isToken(token + QLatin1Char('0')) && !remote::isToken(QString(64, QLatin1Char('g'))));
        QVERIFY(remote::sameSecret(token.toLatin1(), token.toUpper().toLatin1()));
        QByteArray other = token.toLatin1();
        other[63] = other[63] == '0' ? '1' : '0';
        QVERIFY(!remote::sameSecret(token.toLatin1(), other) && !remote::sameSecret(token.toLatin1(), token.left(63).toLatin1()) && !remote::sameSecret(token.toLatin1(), {}));

        QTemporaryDir dir;
        QString error;
        const QString path = dir.filePath(QStringLiteral("neuf/jeton"));
        QVERIFY(remote::tokenFile(path, false, error).isEmpty() && !error.isEmpty() && !QFileInfo::exists(path)); // un client n'en crée pas
        const QString made = remote::tokenFile(path, true, error);
        QVERIFY(remote::isToken(made));
        QCOMPARE(remote::tokenFile(path, true, error), made); // gardé d'un lancement à l'autre
        QCOMPARE(remote::tokenFile(path, false, error), made);
#ifdef Q_OS_UNIX
        const auto mine = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadUser | QFileDevice::WriteUser;
        QCOMPARE(QFile::permissions(path) & ~mine, QFileDevice::Permissions());
        for (const auto more : {QFileDevice::ReadGroup, QFileDevice::ReadOther, QFileDevice::WriteOther}) {
            QVERIFY(QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner | more));
            error.clear();
            QVERIFY(remote::tokenFile(path, true, error).isEmpty() && error.contains(QStringLiteral("chmod 600")));
        }
        QVERIFY(QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner));
        QVERIFY(QFile::link(dir.filePath(QStringLiteral("absent")), dir.filePath(QStringLiteral("lien"))));
        QVERIFY(remote::tokenFile(dir.filePath(QStringLiteral("lien")), true, error).isEmpty() && !QFileInfo::exists(dir.filePath(QStringLiteral("absent"))));
#endif
        QVERIFY(remote::tokenFile(dir.path(), true, error).isEmpty());
        for (const QByteArray& bad : {QByteArray(), QByteArray("abc"), QByteArray(5000, ' ') + token.toLatin1()}) {
            const QString wrong = dir.filePath(QStringLiteral("faux"));
            QVERIFY(writeText(wrong, bad) && QFile::setPermissions(wrong, QFileDevice::ReadOwner | QFileDevice::WriteOwner));
            QVERIFY(remote::tokenFile(wrong, true, error).isEmpty());
            QCOMPARE(readBytes(wrong), bad); // jamais remplacé
        }
        // Donné, ou neuf et alors montré une fois à qui a lancé le programme
        remote::Access access;
        QString announce;
        const QString fresh = access.serverToken(announce, error);
        QVERIFY(remote::isToken(fresh) && announce.contains(fresh));
        QVERIFY(access.clientToken(error).isEmpty());
        access.token = token.toUpper();
        announce.clear();
        QVERIFY(access.serverToken(announce, error) == token && announce.isEmpty() && access.clientToken(error) == token);
        access.tokenPath = path;
        QVERIFY(access.serverToken(announce, error).isEmpty() && access.clientToken(error).isEmpty());
        access.token = QString();
        QVERIFY(access.serverToken(announce, error) == made && announce.contains(path) && !announce.contains(made));
        access = {};
        access.token = QStringLiteral("court");
        QVERIFY(access.serverToken(announce, error).isEmpty() && access.clientToken(error).isEmpty());
    }

    // Le défi : chaque côté prouve qu'il connaît le jeton, qui n'est pas envoyé
    void remoteHandshake()
    {
        using Step = remote::Handshake::Step;
        const QString token = remote::newToken(), nonce = remote::newToken(), other = remote::newToken();
        // La preuve, calculée ici sans le code du programme
        const QByteArray expected = QMessageAuthenticationCode::hash("imagine-control-v1 server\n" + nonce.toLatin1() + '\n' + other.toLatin1(), token.toLatin1(), QCryptographicHash::Sha256).toHex();
        QCOMPARE(remote::proof(token, remote::Side::Server, nonce, other), expected);
        QVERIFY(remote::proof(token, remote::Side::Client, nonce, other) != expected);
        remote::Value reply;
        const auto say = [&](remote::Handshake& h, const char* method, const QJsonObject& params) { return h.answer(requestLine(method, params), token, reply); };
        const auto challenge = [&](remote::Handshake& h) {
            if (say(h, "auth.challenge", {{QStringLiteral("clientNonce"), nonce}}) != Step::Challenged) return QString();
            const QJsonObject r = jsonObject(QByteArray::fromStdString(reply.dump())).value(QLatin1String("result")).toObject();
            const QString server = r.value(QLatin1String("serverNonce")).toString();
            return r.value(QLatin1String("serverProof")).toString().toLatin1() == remote::proof(token, remote::Side::Server, nonce, server) ? server : QString();
        };
        {
            remote::Handshake h;
            const QString server = challenge(h);
            QVERIFY(remote::isToken(server));
            QCOMPARE(say(h, "auth", {{QStringLiteral("proof"), QString::fromLatin1(remote::proof(token, remote::Side::Client, nonce, server))}}), Step::Accepted);
        }
        {
            remote::Handshake h;
            QCOMPARE(say(h, "auth", {{QStringLiteral("token"), token.toUpper()}}), Step::Accepted);
        }
        {
            // La preuve du serveur renvoyée telle quelle, celle d'un autre jeton, et après un défi le jeton lui-même
            for (int i = 0; i < 4; ++i) {
                remote::Handshake h;
                const QString server = challenge(h);
                const QJsonObject bad = i == 0   ? QJsonObject{{QStringLiteral("proof"), QString::fromLatin1(remote::proof(token, remote::Side::Server, nonce, server))}}
                                        : i == 1 ? QJsonObject{{QStringLiteral("proof"), QString::fromLatin1(remote::proof(other, remote::Side::Client, nonce, server))}}
                                        : i == 2 ? QJsonObject{{QStringLiteral("token"), token}}
                                                 : QJsonObject{};
                QCOMPARE(say(h, "auth", bad), Step::Refused);
                QVERIFY(QString::fromStdString(reply.dump()).contains(QStringLiteral("authentication required")));
            }
        }
        for (const auto& [method, params] : {std::pair<const char*, QJsonObject>{"methods", {}}, {"auth", {}}, {"auth", {{QStringLiteral("token"), other}}}, {"auth", {{QStringLiteral("token"), 5}}},
                                             {"auth", {{QStringLiteral("proof"), token}}}, {"auth.challenge", {}}, {"auth.challenge", {{QStringLiteral("clientNonce"), QStringLiteral("court")}}}}) {
            remote::Handshake h;
            QCOMPARE(say(h, method, params), Step::Refused);
        }
        for (const char* line : {"", "rien", "[]", "5", "{\"method\":5}", "{\"method\":\"auth\",\"params\":[1]}"}) {
            remote::Handshake h;
            QCOMPARE(h.answer(line, token, reply), Step::Refused);
        }
        remote::Handshake twice; // un second défi ne remplace pas le premier
        QVERIFY(!challenge(twice).isEmpty());
        QCOMPARE(say(twice, "auth.challenge", {{QStringLiteral("clientNonce"), nonce}}), Step::Refused);
        remote::Handshake none; // sans jeton, personne n'entre
        QCOMPARE(none.answer(requestLine("auth", {{QStringLiteral("token"), QString()}}), {}, reply), Step::Refused);
    }

    // Les dossiers accordés : rien au départ, et aucun chemin n'en sort
    void remoteFolders()
    {
        QTemporaryDir dir;
        QDir d(dir.path());
        QVERIFY(d.mkpath(QStringLiteral("un/sous")) && d.mkpath(QStringLiteral("deux")) && d.mkpath(QStringLiteral("sortie")) && d.mkpath(QStringLiteral("unique")));
        const auto at = [&](const char* n) { return QFileInfo(dir.path()).canonicalFilePath() + QLatin1Char('/') + QLatin1String(n); };
        const QImage image = cliImage();
        for (const char* n : {"un/a.png", "un/sous/b.png", "deux/a.png", "deux/c.png", "secret.png", "unique/d.png", "sortie/vieux.png"}) QVERIFY(image.save(at(n)));
        remote::Workspace w;
        const auto read = [&](const QString& p) { return refusalCode([&] { w.readable(p); }); };
        const auto write = [&](const QString& p) { return refusalCode([&] { w.writable(p); }); };
        const auto exported = [&](const QString& p) { return refusalCode([&] { w.exportDir(p); }); };
        const QString denied = QStringLiteral("path_not_authorized"), missing = QStringLiteral("file_not_found");
        // Aucun dossier : rien ne se lit ni ne s'écrit
        QVERIFY(read(at("un/a.png")) == denied && write(at("sortie/n.png")) == denied && exported(QStringLiteral("x")) == denied);
        QString error;
        QVERIFY(!w.setRoots({at("absent")}, {}, error) && !error.isEmpty());
        QVERIFY(!w.setRoots({at("un/a.png")}, {}, error) && !w.setRoots({}, at("absent"), error) && !w.setRoots({}, QStringLiteral(""), error));
        // Lire ne donne pas le droit d'écrire, ni écrire celui de lire
        QVERIFY(w.setRoots({at("un")}, {}, error));
        QVERIFY(read(QStringLiteral("a.png")).isEmpty() && write(QStringLiteral("n.png")) == denied);
        QVERIFY(w.setRoots({}, at("sortie"), error));
        QVERIFY(write(QStringLiteral("n.png")).isEmpty() && read(QStringLiteral("vieux.png")) == denied);
        QVERIFY(w.setRoots({at("un"), at("deux")}, at("sortie"), error));
        // Dans l'ordre des dossiers, relatif ou absolu
        QCOMPARE(w.readable(QStringLiteral("a.png")), at("un/a.png"));
        QCOMPARE(w.readable(QStringLiteral("c.png")), at("deux/c.png"));
        QCOMPARE(w.readable(QStringLiteral("sous/b.png")), at("un/sous/b.png"));
        QCOMPARE(w.readable(at("deux/a.png")), at("deux/a.png"));
        QCOMPARE(w.writable(at("sortie/n.png")), at("sortie/n.png"));
        QCOMPARE(read(QStringLiteral("rien.png")), missing);
        QCOMPARE(write(QStringLiteral("absent/n.png")), missing);
        // Hors des dossiers, ou un nom que PhotoCraft refuse
        for (const QString& bad : {at("secret.png"), at("unique/d.png"), at("un"), QStringLiteral("../secret.png"), QStringLiteral("sous/../../secret.png"), at("un/../secret.png"), QStringLiteral("./a.png"),
                                   QStringLiteral("sous//b.png"), QStringLiteral("sous/"), QString(), QStringLiteral("sous\\b.png"), QStringLiteral("C:/a.png"), QStringLiteral("a.png:x"), QStringLiteral("a.png\n"),
                                   QStringLiteral("a.png."), QStringLiteral("a.png "), QStringLiteral("NUL"), QStringLiteral("con.png"), QStringLiteral("com1.png"), QStringLiteral("sous/lpt9"), QStringLiteral("/etc/passwd"),
                                   QStringLiteral("/dev/zero")}) {
            QVERIFY2(read(bad) == denied, qPrintable(bad));
            QVERIFY2(write(bad) == denied, qPrintable(bad));
            QVERIFY2(exported(bad) == denied, qPrintable(bad));
        }
        QVERIFY(read(QStringLiteral("sous")) == denied && write(QStringLiteral("a.png")).isEmpty()); // un dossier n'est pas un fichier
        // Le dossier où un document lu peut être réécrit
        bool back = true;
        w.readable(QStringLiteral("a.png"), &back);
        QVERIFY(!back);
#ifdef Q_OS_UNIX
        // Les liens : suivis dans leur dossier, refusés dès qu'ils en sortent, même vers un fichier qui n'existe pas encore
        QVERIFY(QFile::link(at("un/a.png"), at("un/dedans.png")) && QFile::link(at("secret.png"), at("un/dehors.png")) && QFile::link(dir.path(), at("un/parent")));
        QVERIFY(read(QStringLiteral("dedans.png")).isEmpty() && read(QStringLiteral("dehors.png")) == denied && read(QStringLiteral("parent/secret.png")) == denied);
        QVERIFY(QFile::link(at("secret.png"), at("sortie/dehors.png")) && QFile::link(at("neuf.png"), at("sortie/vide.png")) && QFile::link(dir.path(), at("sortie/parent")));
        QVERIFY(write(QStringLiteral("dehors.png")) == denied && write(QStringLiteral("vide.png")) == denied && write(QStringLiteral("parent/n.png")) == denied);
        QVERIFY(exported(QStringLiteral("parent/neuf")) == denied && !QFileInfo::exists(at("neuf")));
        // Un tube ferait attendre pour toujours
        QCOMPARE(QProcess::execute(QStringLiteral("mkfifo"), {at("un/tube.png"), at("sortie/tube.png")}), 0);
        QVERIFY(read(QStringLiteral("tube.png")) == denied && write(QStringLiteral("tube.png")) == denied);
#endif
        // Un fichier déjà là : seulement une image ou un document que le programme écrit
        QVERIFY(writeText(at("sortie/code.py"), "print(1)") && writeText(at("sortie/sans"), "texte") && writeText(at("sortie/photo.dng"), "II*") && writeText(at("sortie/d.svg"), "<svg/>"));
        QVERIFY(image.save(at("sortie/image"), "PNG"));
        for (const char* n : {"code.py", "sans", "photo.dng", "d.svg"}) QVERIFY2(write(QLatin1String(n)) == denied, n);
        QVERIFY(write(QStringLiteral("vieux.png")).isEmpty() && write(QStringLiteral("image")).isEmpty());
        // Un dossier d'exportation, créé sous le dossier d'écriture
        QCOMPARE(w.exportDir(QStringLiteral("x/y")), at("sortie/x/y"));
        QVERIFY(QFileInfo(at("sortie/x/y")).isDir());
        QCOMPARE(exported(QStringLiteral("vieux.png")), denied);
    }

    // Les commandes fermées au pilotage : celles qui touchent des fichiers ou les préférences, même dans une action
    void remotePolicy()
    {
        MainWindow w;
        for (const char* id : {"file.open", "file.openRecent", "file.save", "file.saveAs", "file.saveACopy", "file.export.exportAs", "file.export.quickExportAsPng", "file.export.exportPreferences", "file.placeEmbedded",
                               "file.placeLinked", "file.exit", "file.print", "file.automate.batch", "file.scripts.loadFilesIntoStack", "file.revert", "file.saveForWeb", "edit.preferences.general", "edit.presets.presetManager",
                               "edit.colorSettings", "edit.keyboardShortcuts", "edit.menus", "edit.toolbar", "view.proofSetup.custom", "layer.smartObjects.replaceContents", "layer.smartObjects.exportContents",
                               "layer.smartObjects.relinkToFile", "layer.exportAs", "layer.quickExportAsPng", "layer.videoLayers.replaceFootage", "plugins.quelconque", "panel.actions.play", "panel.actions.loadActions"})
            QVERIFY2(!remote::commandAllowed(QLatin1String(id)), id);
        for (const char* id : {"file.new", "file.close", "file.fileInfo", "file.automate.fitImage", "edit.undo", "edit.fill", "image.imageSize", "filter.blur.gaussianBlur", "layer.smartObjects.convertToSmartObject",
                               "select.all", "layer.new.layer"})
            QVERIFY2(remote::commandAllowed(QLatin1String(id)), id);
        // Toute commande Fichier du programme passe par la liste permise : une nouvelle est fermée d'office
        int open = 0;
        for (const auto& c : w.commandList())
            if (c.id.startsWith(QLatin1String("file."))) open += remote::commandAllowed(c.id);
        QVERIFY(open > 0 && open <= 11);
        const auto refused = [&](const char* id, const std::vector<std::string>& values = {}) {
            img::ActionStep s;
            s.command = id;
            s.values = values;
            return !remote::stepRefusal(w, s).isEmpty();
        };
        QVERIFY(refused("file.saveAs") && !refused("edit.undo") && !refused("filter.blur.gaussianBlur", {"d:3"}));
        // Un chemin glissé dans les réglages d'une commande permise
        for (const char* path : {"s:/etc/passwd", "s:~/x.cube", "s:C:\\x.cube", "s:\\\\serveur\\x", "s:file:///x"}) QVERIFY2(refused("image.adjustments.levels", {path}), path);
        QVERIFY(refused("image.adjustments.colorLookup", {"s:dossier/x.cube"}) && !refused("image.adjustments.levels", {"s:a/b"}));
        QVERIFY(refused("filter.renderFilters.flame", {"s:{\"a\":[1,{\"b\":\"/etc/passwd\"}]}"}));
        // Une forme désignée par son identifiant se joue ; un chemin à la place de son nom ou de son identifiant est refusé
        QVERIFY(!refused("filter.blur.shapeBlur", {"-", "s:5", "-", "l:[\"Carré\",\"\",\"16d4-id\"]"}));
        for (const char* path : {"l:[\"/etc/passwd\",\"\",\"id\"]", "l:[\"Carré\",\"\",\"/tmp/a.csh\"]"}) QVERIFY2(refused("filter.blur.shapeBlur", {path}), path);
        // Une étape Photoshop qui lit ou écrit un fichier, même écrite à la main avec la commande générique
        {
            using Op = img::atn::Op;
            const auto step = [&](const Op& o) { return refused(img::kActionPhotoshopStep, {img::atn::value(o)}); };
            QVERIFY(step({.kind = Op::Kind::VideoFile, .v = {0}, .text = "/tmp/a.mp4"}) && step({.kind = Op::Kind::VideoFile, .v = {1}, .text = "/tmp/a.mp4"}));
            QVERIFY(step({.kind = Op::Kind::Open, .text = img::atn::joined("/tmp/a.png", "")}));
            for (const int flags : {0, 1}) QVERIFY(step({.kind = Op::Kind::PlaceFile, .v = {double(flags)}, .text = "/tmp/a.png"}) && step({.kind = Op::Kind::PlaceFile, .v = {double(flags)}, .text = "a.png"}));
            for (const int action : {Op::ReplaceContents, Op::RelinkToFile, Op::ExportContents, Op::ConvertToLinked}) QVERIFY(step({.kind = Op::Kind::SmartFile, .v = {double(action)}, .text = "a.png"}));
            for (const char* path : {"/tmp/a.png", "a.png"}) QVERIFY(step(img::atn::webOp({.path = path})) && step(img::atn::webOp({.path = path, .folder = true})));
            QVERIFY(refused("filter.distort.displace", {"x:map={\"path\":\"/tmp/a.png\"}"}) && refused("filter.distort.displace", {"x:map={\"path\":\"a.png\"}"}));
            img::atn::BatchStep batch;
            batch.input = "/tmp/a", batch.output = "/tmp/b", batch.action = "A", batch.set = "E";
            QVERIFY(step(img::atn::batchOp(batch)));
            QVERIFY(!step({.kind = Op::Kind::SwapColors}) && !step({.kind = Op::Kind::SplitChannels}));
        }
        // Le contenu d'un objet lié s'ouvrirait, où qu'il soit
        img::Document doc(8, 8);
        doc.addLayer("lié");
        auto smart = std::make_shared<img::SmartObject>();
        smart->linkedPath = "/ailleurs/x.png";
        doc.layer(doc.active()).smart = smart;
        w.addDocument(std::move(doc), {}, QStringLiteral("lié"));
        QVERIFY(refused("layer.smartObjects.editContents"));
        // Un ensemble de données qui remplace des pixels lirait les images qu'il nomme
        img::Document sets(8, 8);
        sets.variables.defs.push_back({.name = "photo", .layer = 1, .kind = img::VarKind::Visibility});
        w.addDocument(sets, {}, QStringLiteral("ensembles"));
        QVERIFY(!refused("image.applyDataSet") && !refused("layer.smartObjects.editContents"));
        sets.variables.defs[0].kind = img::VarKind::Pixels;
        w.addDocument(std::move(sets), {}, QStringLiteral("images"));
        QVERIFY(refused("image.applyDataSet") && refused("image.variables.dataSets"));
        // Dans une action : l'étape fermée arrête tout, avec sa raison
        cli::Player player(w);
        player.allow = [&](const img::ActionStep& s) { return remote::stepRefusal(w, s); };
        img::ActionStep invert, save;
        invert.command = "select.all";
        save.command = "file.export.quickExportAsPng";
        const cli::Outcome o = player.playSteps({invert, save, invert});
        QVERIFY(!o.ok && o.why.contains(QStringLiteral("file.export.quickExportAsPng")));
        QVERIFY(player.playSteps({invert}).ok);
        w.dropDocuments();
    }

    // Les lignes du protocole : bornes, demandes mal formées, réponses trop longues, budget d'un lot
    void remoteLines()
    {
        const remote::Handler echo = [](const std::string& method, const remote::Value& params) -> remote::Value {
            if (method == "refus") throw remote::Refusal{remote::kPath, QStringLiteral("non")};
            if (method == "erreur") throw cli::Error{QStringLiteral("mauvais")};
            if (method == "panne") throw std::runtime_error("panne");
            return params;
        };
        const auto ask = [&](const QByteArray& line, qint64 limit = remote::kMaxResponse) { return jsonObject(remote::answer(line, echo, limit)); };
        const auto error = [&](const QByteArray& line) { return ask(line).value(QLatin1String("error")).toString(); };
        QCOMPARE(ask("{\"id\":\"x\",\"method\":\"m\",\"params\":{\"a\":1}}"), jsonObject("{\"id\":\"x\",\"ok\":true,\"result\":{\"a\":1}}"));
        QCOMPARE(ask("{\"id\":7,\"method\":\"refus\"}"), jsonObject("{\"id\":7,\"ok\":false,\"error\":\"non\",\"errorCode\":\"path_not_authorized\"}"));
        QCOMPARE(ask("{\"method\":\"erreur\"}").value(QLatin1String("errorCode")).toString(), QStringLiteral("invalid_parameters"));
        QCOMPARE(ask("{\"method\":\"panne\"}").value(QLatin1String("errorCode")).toString(), QStringLiteral("internal_error"));
        for (const QByteArray& bad : {QByteArray("{"), QByteArray("rien"), QByteArray("{\"id\":1,}"), QByteArray(200000, '[')}) QVERIFY(error(bad).startsWith(QStringLiteral("bad JSON: ")));
        for (const char* bad : {"[]", "5", "null", "{}", "{\"id\":1,\"method\":5}"}) QCOMPARE(error(bad), QStringLiteral("missing `method`"));
        // Une réponse trop longue devient une erreur, qui garde le numéro de la demande
        const QByteArray longOne = "{\"id\":3,\"method\":\"m\",\"params\":{\"a\":\"" + QByteArray(400, 'x') + "\"}}";
        QVERIFY(ask(longOne).value(QLatin1String("ok")).toBool());
        const QByteArray cut = remote::answer(longOne, echo, 300);
        QVERIFY(cut.size() <= 300 && jsonObject(cut).value(QLatin1String("id")).toInt() == 3 && cut.contains("budget_exceeded"));
        // Le budget : compté comme il s'écrit
        const remote::Value quote("\"\"\"\"");
        QVERIFY(remote::Budget(false, 11).charge(quote) && !remote::Budget(false, 10).charge(quote) && !remote::Budget(true, 11).charge(quote));
        remote::Budget two(false, 6);
        QVERIFY(two.charge(remote::Value("a")) && !two.charge(remote::Value("a")));
        // L'entrée standard : une ligne trop longue est oubliée en entier, la suivante est lue
        FILE* f = std::tmpfile();
        QVERIFY(f);
        const QByteArray text = "court\n" + QByteArray(8, 'a') + "\n" + QByteArray(7, 'b') + "\n\xff\xfe\n\nfin";
        std::fwrite(text.constData(), 1, static_cast<size_t>(text.size()), f);
        std::rewind(f);
        QByteArray line;
        using remote::Line;
        QVERIFY(remote::readLine(f, line, 8) == Line::Read && line == "court");
        QVERIFY(remote::readLine(f, line, 8) == Line::TooLong && line.isEmpty());
        QVERIFY(remote::readLine(f, line, 8) == Line::Read && line == QByteArray(7, 'b')); // la borne compte le retour
        QCOMPARE(remote::readLine(f, line, 8), Line::NotUtf8);
        QVERIFY(remote::readLine(f, line, 8) == Line::Read && line.isEmpty());
        QVERIFY(remote::readLine(f, line, 8) == Line::Read && line == "fin");
        QCOMPARE(remote::readLine(f, line, 8), Line::End);
        std::fclose(f);
    }

    // Le port : 127.0.0.1 seulement, un jeton d'abord, et des bornes que rien ne prolonge
    void remotePort()
    {
        const QString token = remote::newToken();
        int calls = 0;
        const remote::Handler echo = [&](const std::string&, const remote::Value& params) {
            ++calls;
            return params;
        };
        QString error;
        QVERIFY(!remote::Server(QStringLiteral("court"), echo).listen(0, error) && !error.isEmpty());
        remote::Server server(token, echo);
        QVERIFY(server.listen(0, error));
        QVERIFY(server.port() != 0 && server.address() == QHostAddress(QHostAddress::LocalHost));
        QVERIFY(!remote::Server(token, echo).listen(server.port(), error)); // déjà pris
        for (const QHostAddress& a : QNetworkInterface::allAddresses()) { // les autres adresses de la machine
            if (a.isLoopback() || a.protocol() != QAbstractSocket::IPv4Protocol) continue;
            QTcpSocket s;
            s.connectToHost(a, server.port());
            QVERIFY(!QTest::qWaitFor([&] { return s.state() == QAbstractSocket::ConnectedState; }, 300));
        }
        const QJsonObject good{{QStringLiteral("token"), token}};
        const auto message = [](const QJsonObject& r) { return r.value(QLatin1String("error")).toString(); };
        {
            // Sans jeton, ou avec un faux : une réponse, puis plus rien ; aucune commande n'est jouée
            ControlLink a(server.port()), b(server.port());
            QCOMPARE(message(a.ask("methods")), QStringLiteral("authentication required"));
            QVERIFY(a.closed());
            QCOMPARE(message(b.send(requestLine("auth", {{QStringLiteral("token"), remote::newToken()}}) + requestLine("methods", {}))), QStringLiteral("authentication required"));
            QVERIFY(b.line().isEmpty() && b.closed());
            QCOMPARE(calls, 0);
        }
        {
            ControlLink a(server.port());
            QVERIFY(a.ask("auth", good).value(QLatin1String("ok")).toBool());
            QCOMPARE(a.ask("m", {{QStringLiteral("x"), 1}}).value(QLatin1String("result")).toObject().value(QLatin1String("x")).toInt(), 1);
            QCOMPARE(message(a.ask("auth", good)), QStringLiteral("already authenticated"));
            QVERIFY(message(a.send("rien\n")).startsWith(QStringLiteral("bad JSON"))); // la connexion reste
            // Deux demandes d'un coup : deux réponses, dans l'ordre
            a.s.write("\n" + requestLine("m", {}, 5) + requestLine("m", {}, 6));
            QCOMPARE(jsonObject(a.line()).value(QLatin1String("id")).toInt(), 5);
            QCOMPARE(jsonObject(a.line()).value(QLatin1String("id")).toInt(), 6);
            QCOMPARE(message(a.send("\xff\xfe\n")), QStringLiteral("request is not valid UTF-8"));
            QVERIFY(a.closed());
        }
        {
            // Une demande plus longue que la borne : une erreur puis la fermeture, avant même son retour
            ControlLink a(server.port());
            QVERIFY(a.ask("auth", good).value(QLatin1String("ok")).toBool());
            QCOMPARE(message(a.send(QByteArray(remote::kMaxRequest + 10, 'x'))), QStringLiteral("request exceeds 1048576 bytes"));
            QVERIFY(a.closed());
            // Une ligne à la borne passe
            ControlLink b(server.port());
            QVERIFY(b.ask("auth", good).value(QLatin1String("ok")).toBool());
            QByteArray full = requestLine("m", {});
            full.insert(full.size() - 1, QByteArray(remote::kMaxRequest - full.size(), ' '));
            QCOMPARE(full.size(), remote::kMaxRequest);
            QVERIFY(b.send(full).value(QLatin1String("ok")).toBool());
        }
        {
            server.limits.connections = 2;
            QTRY_COMPARE(server.findChildren<QTcpSocket*>().size(), 0);
            ControlLink a(server.port()), b(server.port());
            QVERIFY(b.ask("auth", good).value(QLatin1String("ok")).toBool());
            ControlLink c(server.port());
            QCOMPARE(message(jsonObject(c.line())), QStringLiteral("connection limit reached"));
            QVERIFY(c.closed());
            a.s.abort();
            QTRY_COMPARE(server.findChildren<QTcpSocket*>().size(), 1);
            ControlLink d(server.port());
            QVERIFY(d.ask("auth", good).value(QLatin1String("ok")).toBool());
        }
        {
            // Le délai pour s'identifier part de la connexion : écrire sans cesse ne le prolonge pas
            server.limits.connections = 16;
            server.limits.authMs = 400;
            ControlLink a(server.port()), b(server.port());
            QVERIFY(b.ask("auth", good).value(QLatin1String("ok")).toBool());
            QElapsedTimer t;
            t.start();
            while (a.s.state() == QAbstractSocket::ConnectedState && t.elapsed() < 5000) {
                a.s.write(" ");
                QTest::qWait(30);
            }
            QVERIFY(t.elapsed() < 5000);
            QVERIFY(b.ask("m").value(QLatin1String("ok")).toBool()); // celle qui s'est identifiée reste
        }
        {
            server.limits.idleMs = 400; // le silence ferme aussi une connexion identifiée
            ControlLink a(server.port());
            QVERIFY(a.ask("auth", good).value(QLatin1String("ok")).toBool());
            QVERIFY(a.closed());
        }
    }

    // Le client : il ne prouve qu'il connaît le jeton qu'à un programme qui le connaît
    void remoteBridge()
    {
        for (const char* text : {"9000", "127.0.0.1:9000", "localhost:9000"}) QCOMPARE(remote::Bridge::address(QLatin1String(text)).value_or(0), quint16(9000));
        for (const char* text : {"", "0", "65536", "-1", "+9", " 9", "192.168.1.2:9000", "exemple.org:80", "0.0.0.0:9000", "9000x"}) QVERIFY2(!remote::Bridge::address(QLatin1String(text)), text);
        const QString token = remote::newToken();
        remote::Server server(token, [](const std::string& method, const remote::Value& params) {
            if (method == "refus") throw remote::Refusal{remote::kNoDocument, QStringLiteral("rien")};
            return params;
        });
        QString error;
        QVERIFY(server.listen(0, error));
        // Le client attend ses réponses : il a son fil, comme son programme
        const auto call = [](quint16 port, const QString& key, const char* method) {
            QString got;
            std::unique_ptr<QThread> t(QThread::create([&] {
                remote::Bridge bridge(port, key);
                const auto r = remote::attempt([&] {
                    remote::Value v = remote::Value::object();
                    v.set("x", 3);
                    got = QString::fromStdString(bridge.call(method, v).dump() + bridge.call(method, v).dump());
                });
                if (r) got = QLatin1String(r->code) + QLatin1Char(' ') + r->message;
            }));
            t->start();
            (void)QTest::qWaitFor([&] { return t->isFinished(); }, 20000);
            t->wait();
            return got;
        };
        QCOMPARE(call(server.port(), token, "m"), QStringLiteral("{\"x\":3}{\"x\":3}"));
        QCOMPARE(call(server.port(), token, "refus"), QStringLiteral("no_document rien"));
        QVERIFY(call(server.port(), remote::newToken(), "m").startsWith(QStringLiteral("internal_error ")));
        // Un autre programme à l'écoute : il ne reçoit ni le jeton ni une preuve
        QTcpServer fake;
        QVERIFY(fake.listen(QHostAddress::LocalHost));
        QByteArray heard;
        connect(&fake, &QTcpServer::newConnection, &fake, [&] {
            QTcpSocket* s = fake.nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [&heard, s] {
                heard += s->readAll();
                const QString nonce = remote::newToken();
                s->write("{\"id\":0,\"ok\":true,\"result\":{\"serverNonce\":\"" + nonce.toLatin1() + "\",\"serverProof\":\"" + nonce.toLatin1() + "\"}}\n");
            });
        });
        QVERIFY(call(fake.serverPort(), token, "m").contains(QStringLiteral("ne connaît pas le jeton")));
        QVERIFY(heard.contains("auth.challenge") && heard.count('\n') == 1 && !heard.contains(token.toLatin1()));
        const quint16 gone = fake.serverPort();
        fake.close();
        QVERIFY(call(gone, token, "m").contains(QStringLiteral("--control")));
    }

    // ---- imagine-cli serve

    void remoteServe()
    {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("r")) && QDir(dir.path()).mkpath(QStringLiteral("w")));
        const QImage image = cliImage();
        QVERIFY(image.save(dir.filePath(QStringLiteral("r/a.png"))) && image.save(dir.filePath(QStringLiteral("secret.png"))));
        const QString key = QStringLiteral("path");
        {
            // Sans dossier accordé, aucun fichier
            Piloted none({QStringLiteral("serve")});
            QCOMPARE(none.code("doc.open", {{key, dir.filePath(QStringLiteral("r/a.png"))}}), QStringLiteral("path_not_authorized"));
            QVERIFY(none.result("doc.new", {{QStringLiteral("width"), 5}, {QStringLiteral("height"), 4}}).value(QLatin1String("documents")).toArray().size() == 1);
            QCOMPARE(none.code("doc.save", {{key, dir.filePath(QStringLiteral("w/n.png"))}}), QStringLiteral("path_not_authorized"));
            QCOMPARE(none.code("doc.render", {{key, dir.filePath(QStringLiteral("w/n.png"))}}), QStringLiteral("path_not_authorized"));
            QCOMPARE(none.code("doc.exportLayers", {{QStringLiteral("dir"), dir.filePath(QStringLiteral("w/n"))}}), QStringLiteral("path_not_authorized"));
            QVERIFY(QDir(dir.filePath(QStringLiteral("w"))).isEmpty());
        }
        Piloted s({QStringLiteral("serve"), QStringLiteral("--automation-read-root"), dir.filePath(QStringLiteral("r")), QStringLiteral("--automation-write-root"), dir.filePath(QStringLiteral("w"))});
        const QJsonArray methods = s.ask("methods").value(QLatin1String("result")).toArray();
        QCOMPARE(methods.size(), 19);
        for (const QJsonValue& m : methods) QVERIFY2(s.code(qPrintable(m.toString()), {{QStringLiteral("inconnu"), 1}}) != QStringLiteral("unknown_command"), qPrintable(m.toString()));
        // Mal formé : une erreur, et la session continue
        QVERIFY(s.send("{\n").value(QLatin1String("error")).toString().startsWith(QStringLiteral("bad JSON")));
        QVERIFY(s.send("\xff\n").value(QLatin1String("error")).toString().contains(QStringLiteral("UTF-8")));
        QVERIFY(s.send(QByteArray(remote::kMaxRequest + 5, 'x') + '\n').value(QLatin1String("error")).toString().contains(QStringLiteral("1048576")));
        QCOMPARE(s.code("doc.opne"), QStringLiteral("unknown_command"));
        QVERIFY(s.ask("doc.opne").value(QLatin1String("error")).toString().contains(QStringLiteral("doc.open")));
        QCOMPARE(s.code("doc.inspect"), QStringLiteral("no_document"));
        QVERIFY(s.result("session.list").value(QLatin1String("active")).isNull());
        // doc.open
        QCOMPARE(s.code("doc.open"), QStringLiteral("invalid_parameters"));
        QCOMPARE(s.code("doc.open", {{key, 5}}), QStringLiteral("invalid_parameters"));
        QCOMPARE(s.code("doc.open", {{key, QStringLiteral("a.png")}, {QStringLiteral("force"), true}}), QStringLiteral("invalid_parameters"));
        QCOMPARE(s.code("doc.open", {{key, QStringLiteral("b.png")}}), QStringLiteral("file_not_found"));
        for (const QString& bad : {QStringLiteral("../secret.png"), dir.filePath(QStringLiteral("secret.png"))}) QCOMPARE(s.code("doc.open", {{key, bad}}), QStringLiteral("path_not_authorized"));
        QJsonObject r = s.result("doc.open", {{key, QStringLiteral("a.png")}});
        QVERIFY(r.value(QLatin1String("index")).toInt() == 0 && r.value(QLatin1String("width")).toInt() == image.width() && r.value(QLatin1String("name")).toString() == QStringLiteral("a.png"));
        QVERIFY(s.result("doc.open", {{key, dir.filePath(QStringLiteral("r/a.png"))}}).value(QLatin1String("alreadyOpen")).toBool());
        // doc.new, session.list, doc.select, doc.inspect
        r = s.result("doc.new", {{QStringLiteral("width"), 12}, {QStringLiteral("height"), 8}, {QStringLiteral("name"), QStringLiteral("neuf")}, {QStringLiteral("background"), QStringLiteral("#ff0000")}});
        QVERIFY(r.value(QLatin1String("active")).toInt() == 1 && r.value(QLatin1String("documents")).toArray().size() == 2);
        QCOMPARE(s.code("doc.new", {{QStringLiteral("profile"), QStringLiteral("/etc/x.icc")}}), QStringLiteral("path_not_authorized"));
        QVERIFY(!s.code("doc.new", {{QStringLiteral("width"), 0}}).isEmpty());
        QCOMPARE(s.code("doc.select"), QStringLiteral("invalid_parameters"));
        QCOMPARE(s.code("doc.select", {{QStringLiteral("index"), 9}}), QStringLiteral("no_document"));
        QCOMPARE(s.code("doc.select", {{QStringLiteral("index"), -1}}), QStringLiteral("invalid_parameters"));
        QCOMPARE(s.result("doc.select", {{QStringLiteral("index"), 0}}).value(QLatin1String("active")).toInt(), 0);
        QCOMPARE(s.result("doc.inspect", {{QStringLiteral("index"), 1}}).value(QLatin1String("width")).toInt(), 12);
        QCOMPARE(s.result("session.list").value(QLatin1String("active")).toInt(), 0); // lire un autre document ne change pas de document
        // doc.render : dans la réponse, ou dans le dossier d'écriture
        const auto shown = [&](const QJsonObject& p) { return QImage::fromData(QByteArray::fromBase64(s.result("doc.render", p).value(QLatin1String("base64")).toString().toLatin1())); };
        QCOMPARE(shown({{QStringLiteral("index"), 1}, {QStringLiteral("maxSide"), 0}}).size(), QSize(12, 8));
        QCOMPARE(shown({{QStringLiteral("index"), 1}}).pixelColor(3, 3), QColor(255, 0, 0));
        QCOMPARE(shown({{QStringLiteral("index"), 1}, {QStringLiteral("maxSide"), 6}}).size(), QSize(6, 4));
        QCOMPARE(s.code("doc.render", {{QStringLiteral("maxSide"), 2049}}), QStringLiteral("budget_exceeded"));
        QVERIFY(s.result("doc.render", {{key, QStringLiteral("vue.png")}}).value(QLatin1String("bytes")).toInt() > 0);
        QVERIFY(samePixels(dir.filePath(QStringLiteral("w/vue.png")), image));
        QCOMPARE(s.code("doc.render", {{key, QStringLiteral("../vue.png")}}), QStringLiteral("path_not_authorized"));
        // jobs : une commande finit toujours avant sa réponse
        QCOMPARE(s.ask("jobs.list").value(QLatin1String("result")).toArray().size(), 0);
        QCOMPARE(s.result("jobs.cancel").value(QLatin1String("cancelled")).toInt(-1), 0);
        QCOMPARE(s.code("jobs.cancel", {{QStringLiteral("job"), 3}}), QStringLiteral("invalid_parameters"));
        // doc.close : sans question, même modifié
        r = s.result("doc.close", {{QStringLiteral("index"), 1}});
        QCOMPARE(r.value(QLatin1String("documents")).toArray().size(), 1);
        s.result("doc.close");
        QCOMPARE(s.code("doc.close"), QStringLiteral("no_document"));
        // Un document trop grand pour un aperçu
        QVERIFY(!s.result("doc.new", {{QStringLiteral("width"), 8200}, {QStringLiteral("height"), 8200}}).isEmpty());
        QCOMPARE(s.code("doc.render"), QStringLiteral("budget_exceeded"));
        s.p.closeWriteChannel(); // la fin de l'entrée finit le programme
        QVERIFY(s.p.waitForFinished(20000));
        QCOMPARE(s.p.exitCode(), 0);
    }

    // doc.save : dans le dossier d'écriture ; sans chemin, seul un document à calques venu de là est réécrit
    void remoteSave()
    {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("r")) && QDir(dir.path()).mkpath(QStringLiteral("w")));
        const QImage image = cliImage();
        const auto at = [&](const char* n) { return dir.filePath(QLatin1String(n)); };
        QVERIFY(image.save(at("r/a.png")) && image.save(at("w/plat.png")) && writeText(at("w/code.py"), "print(1)"));
        QVERIFY(imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("r/a.png"), QStringLiteral("r/a.psd")}).code == 0);
        const QByteArray original = readBytes(at("r/a.psd")), flat = readBytes(at("w/plat.png"));
        Piloted s({QStringLiteral("serve"), QStringLiteral("--automation-read-root"), at("r"), QStringLiteral("--automation-read-root"), at("w"), QStringLiteral("--automation-write-root"), at("w")});
        const QString key = QStringLiteral("path");
        const auto save = [&](const QString& path, QJsonObject more = {}) {
            more.insert(key, path);
            return s.code("doc.save", more);
        };
        QCOMPARE(s.code("doc.save"), QStringLiteral("no_document"));
        // Lu dans le dossier de lecture : jamais réécrit
        s.result("doc.open", {{key, QStringLiteral("a.psd")}});
        QCOMPARE(s.code("doc.save"), QStringLiteral("path_not_authorized"));
        QCOMPARE(save(at("r/a.psd")), QStringLiteral("path_not_authorized"));
        QCOMPARE(save(QStringLiteral("code.py")), QStringLiteral("path_not_authorized"));
        QVERIFY(!save(QStringLiteral("x.heic")).isEmpty() && !QFileInfo::exists(at("w/x.heic")));
        QCOMPARE(save(QStringLiteral("x.jpg"), {{QStringLiteral("quality"), 0}}), QStringLiteral("invalid_parameters"));
        QCOMPARE(save(QStringLiteral("x.tif"), {{QStringLiteral("tiffCompression"), QStringLiteral("jpeg")}}), QStringLiteral("invalid_parameters"));
        QCOMPARE(save(QStringLiteral("x.tga"), {{QStringLiteral("tgaBits"), 16}}), QStringLiteral("invalid_parameters"));
        const QJsonObject jpeg = s.result("doc.save", {{key, QStringLiteral("x.jpg")}, {QStringLiteral("quality"), 90}, {QStringLiteral("jpegFormat"), QStringLiteral("progressive")}});
        QVERIFY(jpeg.value(QLatin1String("warnings")).toArray().size() == 1 && QImageReader::imageFormat(at("w/x.jpg")) == "jpeg");
        QVERIFY(save(QStringLiteral("nom.sans"), {{QStringLiteral("format"), QStringLiteral("png")}}).isEmpty() && readBytes(at("w/nom.sans")).startsWith("\x89PNG"));
        // Enregistré dans le dossier d'écriture : il peut ensuite l'être sans chemin
        QVERIFY(save(QStringLiteral("b.psd")).isEmpty());
        QVERIFY(!s.result("doc.inspect").value(QLatin1String("dirty")).toBool());
        QVERIFY(s.result("engine.execute", {{QStringLiteral("command"), QStringLiteral("image.adjustments.invert")}}).isEmpty());
        QVERIFY(s.result("doc.inspect").value(QLatin1String("dirty")).toBool());
        const QByteArray before = readBytes(at("w/b.psd"));
        QCOMPARE(s.code("doc.save", {{QStringLiteral("format"), QStringLiteral("png")}}), QStringLiteral("invalid_parameters"));
        QVERIFY(s.code("doc.save").isEmpty() && readBytes(at("w/b.psd")) != before);
        // Une image à plat demande son chemin
        s.result("doc.open", {{key, at("w/plat.png")}});
        QCOMPARE(s.code("doc.save"), QStringLiteral("invalid_parameters"));
        QCOMPARE(readBytes(at("w/plat.png")), flat);
        QCOMPARE(readBytes(at("r/a.psd")), original);
        QCOMPARE(readBytes(at("w/code.py")), QByteArray("print(1)"));
        // Un document dont le fichier a été remplacé par un autre n'est plus celui du disque : relu, pas « déjà ouvert »
        QVERIFY(s.code("doc.save", {{key, QStringLiteral("plat.png")}, {QStringLiteral("index"), 0}}).isEmpty());
        QVERIFY(!s.result("doc.open", {{key, at("w/plat.png")}}).contains(QLatin1String("alreadyOpen")));
        // Un document enregistré avec son historique le garde, étape faite ici comprise ; une conversion n'en a pas
        {
            img::Document doc(300, 200);
            doc.addLayer("Fond");
            Session made(doc, QStringLiteral("Nouveau"));
            made.setHistoryStored(true);
            made.addLayer();
            made.doc().activeLayer()->pixels.fillRect({0, 0, 50, 50}, {200, 40, 0, 255});
            made.commit(QStringLiteral("Trait"));
            QString error;
            QVERIFY(made.writeNative(at("w/h.imagine"), error, false));
        }
        s.result("doc.open", {{key, at("w/h.imagine")}});
        QVERIFY(s.result("engine.execute", {{QStringLiteral("command"), QStringLiteral("image.adjustments.invert")}}).isEmpty());
        QVERIFY(s.code("doc.save").isEmpty());
        QVERIFY(imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("w/h.imagine"), QStringLiteral("w/i.imagine")}).code == 0);
        QVERIFY(!readBytes(at("w/i.imagine")).contains("IMAGHIST"));
        MainWindow w;
        QVERIFY(w.openFile(at("w/h.imagine")));
        w.currentSession()->finishLate();
        QVERIFY(w.currentSession()->historyStored());
        QCOMPARE(w.currentSession()->history().count(), 4);
    }

    // engine.commands, engine.execute et batch : les commandes par leur identifiant, sans boîte
    void remoteCommands()
    {
        QTemporaryDir dir;
        Piloted s({QStringLiteral("serve"), QStringLiteral("--automation-write-root"), dir.path()});
        const auto run = [&](const char* id, const QJsonValue& params = QJsonValue::Null) { return s.ask("engine.execute", {{QStringLiteral("command"), QLatin1String(id)}, {QStringLiteral("params"), params}}); };
        const auto code = [](const QJsonObject& r) { return r.value(QLatin1String("errorCode")).toString(); };
        QCOMPARE(code(run("image.adjustments.invert")), QStringLiteral("no_document"));
        s.result("doc.new", {{QStringLiteral("width"), 10}, {QStringLiteral("height"), 6}});
        const QJsonArray all = s.ask("engine.commands").value(QLatin1String("result")).toArray();
        QVERIFY(all.size() > 300);
        for (const QJsonValue& c : all) QVERIFY(remote::commandAllowed(c.toObject().value(QLatin1String("id")).toString()));
        const QJsonArray some = s.ask("engine.commands", {{QStringLiteral("filter"), QStringLiteral("gaussianBlur")}}).value(QLatin1String("result")).toArray();
        QVERIFY(some.size() == 2 && some[1].toObject().value(QLatin1String("id")).toString() == QStringLiteral("filter.blur.gaussianBlur") && some[1].toObject().value(QLatin1String("enabled")).toBool());
        const auto color = [&] { return QImage::fromData(QByteArray::fromBase64(s.result("doc.render").value(QLatin1String("base64")).toString().toLatin1())).pixelColor(2, 2); };
        QCOMPARE(color(), QColor(Qt::white));
        QVERIFY(run("image.adjustments.invert").value(QLatin1String("ok")).toBool());
        QCOMPARE(color(), QColor(Qt::black));
        QVERIFY(run("image.adjustments.threshold", QJsonArray{QStringLiteral("d:0")}).contains(QLatin1String("ok")));
        QCOMPARE(code(run("image.adjustments.invret")), QStringLiteral("unknown_command"));
        QCOMPARE(code(run("doc.open")), QStringLiteral("unknown_command"));
        QVERIFY(!code(run("filter.blur.gaussianBlur", QJsonArray{QStringLiteral("d:1"), QStringLiteral("d:2"), QStringLiteral("d:3")})).isEmpty());
        for (const char* id : {"file.saveAs", "file.open", "file.exit", "edit.preferences.general", "panel.actions.play"}) QVERIFY2(code(run(id)) == QStringLiteral("path_not_authorized"), id);
        // Le fichier d'une Correspondance de couleurs n'est pas lu, même pour dire qu'il manque ; les autres réglages passent
        for (const char* id : {"image.adjustments.colorLookup", "layer.newAdjustmentLayer.colorLookup"}) {
            for (const char* file : {"/etc/hostname", "absent.cube"})
                QCOMPARE(code(run(id, QJsonObject{{QStringLiteral("file"), QLatin1String(file)}})), QStringLiteral("path_not_authorized"));
            QVERIFY(run(id, QJsonObject{{QStringLiteral("lut"), QStringLiteral("warm")}}).value(QLatin1String("ok")).toBool());
        }
        // La carte de Dispersion non plus, ni les valeurs internes qui désignent un fichier
        for (const char* file : {"/etc/hostname", "absent.psd"})
            QCOMPARE(code(run("filter.distort.displace", QJsonObject{{QStringLiteral("mapPath"), QLatin1String(file)}})), QStringLiteral("path_not_authorized"));
        QCOMPARE(code(run("filter.distort.displace", QJsonArray{QStringLiteral("x:map={\"path\":\"absent.psd\"}")})), QStringLiteral("path_not_authorized"));
        QCOMPARE(code(run("image.adjustments.colorLookup", QJsonArray{QStringLiteral("x:params={\"file\":\"absent.cube\"}")})), QStringLiteral("path_not_authorized"));
        // Un lot : arrêt à la première erreur, ou non ; 256 étapes au plus ; pas de lot dans un lot
        const QJsonObject good{{QStringLiteral("command"), QStringLiteral("image.adjustments.invert")}}, bad{{QStringLiteral("command"), QStringLiteral("file.saveAs")}}, ask{{QStringLiteral("method"), QStringLiteral("session.list")}},
            nested{{QStringLiteral("method"), QStringLiteral("batch")}, {QStringLiteral("params"), QJsonObject{{QStringLiteral("steps"), QJsonArray{}}}}};
        QJsonObject r = s.result("batch", {{QStringLiteral("steps"), QJsonArray{good, bad, good}}});
        QVERIFY(r.value(QLatin1String("completed")).toInt() == 1 && r.value(QLatin1String("failed")).toInt() == 1 && r.value(QLatin1String("results")).toArray().size() == 2);
        r = s.result("batch", {{QStringLiteral("steps"), QJsonArray{good, bad, ask, nested}}, {QStringLiteral("stopOnError"), false}});
        QVERIFY(r.value(QLatin1String("completed")).toInt() == 2 && r.value(QLatin1String("failed")).toInt() == 2);
        QCOMPARE(r.value(QLatin1String("results")).toArray()[1].toObject().value(QLatin1String("errorCode")).toString(), QStringLiteral("path_not_authorized"));
        QJsonArray many;
        for (int i = 0; i < 257; ++i) many << ask;
        QCOMPARE(s.code("batch", {{QStringLiteral("steps"), many}}), QStringLiteral("budget_exceeded"));
        many.removeLast();
        QCOMPARE(s.result("batch", {{QStringLiteral("steps"), many}}).value(QLatin1String("completed")).toInt(), 256);
        QCOMPARE(s.code("batch"), QStringLiteral("invalid_parameters"));
        // Les réponses d'un lot sont comptées : il s'arrête avant de dépasser celle qui peut partir
        QImage noise(1100, 1100, QImage::Format_RGB32);
        QRandomGenerator random(5);
        for (int y = 0; y < noise.height(); ++y)
            for (int x = 0; x < noise.width(); ++x) noise.setPixel(x, y, random.generate());
        QVERIFY(noise.save(dir.filePath(QStringLiteral("bruit.png"))));
        Piloted big({QStringLiteral("serve"), QStringLiteral("--automation-read-root"), dir.path()});
        big.result("doc.open", {{QStringLiteral("path"), QStringLiteral("bruit.png")}});
        const QJsonObject view{{QStringLiteral("method"), QStringLiteral("doc.render")}, {QStringLiteral("params"), QJsonObject{{QStringLiteral("maxSide"), 0}}}};
        r = big.result("batch", {{QStringLiteral("steps"), QJsonArray{view, view, view, view}}});
        QVERIFY(r.value(QLatin1String("completed")).toInt() == 1 && r.value(QLatin1String("failed")).toInt() == 1);
        QCOMPARE(r.value(QLatin1String("results")).toArray().last().toObject().value(QLatin1String("errorCode")).toString(), QStringLiteral("budget_exceeded"));
    }

    // doc.exportLayers, doc.place, doc.replaceSmartObject, doc.exportDataSets et doc.importDataSets
    void remoteDocuments()
    {
        QTemporaryDir dir;
        const auto at = [&](const char* n) { return dir.filePath(QLatin1String(n)); };
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("r")) && QDir(dir.path()).mkpath(QStringLiteral("w")));
        QImage red(6, 4, QImage::Format_RGB32), green(6, 4, QImage::Format_RGB32);
        red.fill(QColor(200, 0, 0));
        green.fill(QColor(0, 200, 0));
        QVERIFY(red.save(at("r/rouge.png")) && green.save(at("r/vert.png")) && green.save(at("secret.png")));
        img::Document doc = Session::documentFromImage(red);
        doc.layer(doc.active()).name = "fond";
        const uint64_t uid = doc.layer(doc.active()).uid;
        const int hidden = doc.addLayer("caché");
        doc.layer(hidden).visible = false;
        doc.variables.defs.push_back({.name = "vu", .layer = uid, .kind = img::VarKind::Visibility});
        doc.variables.dataSets.push_back({"un", {{.variable = "vu", .kind = img::VarKind::Visibility, .visible = true}}});
        doc.variables.dataSets.push_back({"deux", {{.variable = "vu", .kind = img::VarKind::Visibility, .visible = false}}});
        cli::save(doc, at("r/jeu.imagine"), {}, {});
        QVERIFY(writeText(at("r/jeu.csv"), "vu\ntrue\nfalse\ntrue\n"));
        Piloted s({QStringLiteral("serve"), QStringLiteral("--automation-read-root"), at("r"), QStringLiteral("--automation-write-root"), at("w")});
        const QString path = QStringLiteral("path"), folder = QStringLiteral("dir");
        QVERIFY(!s.result("doc.open", {{path, QStringLiteral("jeu.imagine")}}).isEmpty());
        // Un fichier par calque affiché ; les autres sont dits
        QJsonObject r = s.result("doc.exportLayers", {{folder, QStringLiteral("calques")}, {QStringLiteral("prefix"), QStringLiteral("p")}});
        QVERIFY(r.value(QLatin1String("count")).toInt() == 1 && r.value(QLatin1String("skipped")).toArray().size() == 1);
        const QString file = r.value(QLatin1String("files")).toArray()[0].toString();
        QVERIFY(file.startsWith(QStringLiteral("calques/p")) && samePixels(at("w/") + file, red));
        QCOMPARE(s.code("doc.exportLayers", {{folder, QStringLiteral("calques")}, {QStringLiteral("prefix"), QStringLiteral("p")}}), QStringLiteral("path_not_authorized")); // jamais par-dessus
        QCOMPARE(s.code("doc.exportLayers", {{folder, QStringLiteral("../dehors")}}), QStringLiteral("path_not_authorized"));
        QVERIFY(!QFileInfo::exists(at("dehors")));
        QCOMPARE(s.code("doc.exportLayers", {{folder, QStringLiteral("x")}, {QStringLiteral("format"), QStringLiteral("heic")}}), QStringLiteral("invalid_parameters"));
        // Les ensembles de données
        r = s.result("doc.exportDataSets", {{folder, QStringLiteral("jeux")}, {QStringLiteral("naming"), QStringLiteral("{name}")}});
        QVERIFY(r.value(QLatin1String("count")).toInt() == 2 && QFileInfo::exists(at("w/jeux/un.psd")) && QFileInfo::exists(at("w/jeux/deux.psd")));
        QCOMPARE(s.code("doc.exportDataSets", {{folder, QStringLiteral("memes")}, {QStringLiteral("naming"), QStringLiteral("fixe")}}), QStringLiteral("invalid_parameters"));
        QVERIFY(QDir(at("w/memes")).isEmpty());
        QCOMPARE(s.code("doc.importDataSets", {{path, QStringLiteral("../jeu.csv")}}), QStringLiteral("path_not_authorized"));
        r = s.result("doc.importDataSets", {{path, QStringLiteral("jeu.csv")}});
        QVERIFY(r.value(QLatin1String("imported")).toInt() == 3 && r.value(QLatin1String("dataSets")).toInt() == 3);
        QCOMPARE(s.result("doc.importDataSets", {{path, QStringLiteral("jeu.csv")}, {QStringLiteral("replace"), false}}).value(QLatin1String("dataSets")).toInt(), 6);
        QCOMPARE(s.code("doc.importDataSets", {{path, QStringLiteral("rouge.png")}}), QStringLiteral("invalid_parameters"));
        // Importer et incorporer, puis remplacer l'objet dynamique
        const auto color = [&] { return QImage::fromData(QByteArray::fromBase64(s.result("doc.render").value(QLatin1String("base64")).toString().toLatin1())).pixelColor(3, 2); };
        QCOMPARE(s.code("doc.replaceSmartObject", {{path, QStringLiteral("vert.png")}}), QStringLiteral("command_disabled"));
        QCOMPARE(s.code("doc.place", {{path, at("secret.png")}}), QStringLiteral("path_not_authorized"));
        r = s.result("doc.place", {{path, QStringLiteral("vert.png")}});
        QVERIFY(r.value(QLatin1String("layer")).toInt() > 0 && r.value(QLatin1String("name")).toString() == QStringLiteral("vert"));
        QCOMPARE(color(), QColor(0, 200, 0));
        s.result("doc.replaceSmartObject", {{path, QStringLiteral("rouge.png")}});
        QCOMPARE(color(), QColor(200, 0, 0));
        s.result("doc.new", {{QStringLiteral("width"), 5}, {QStringLiteral("height"), 5}});
        QCOMPARE(s.code("doc.exportDataSets", {{folder, QStringLiteral("rien")}}), QStringLiteral("command_disabled"));
        QCOMPARE(s.code("doc.importDataSets", {{path, QStringLiteral("jeu.csv")}}), QStringLiteral("command_disabled"));
    }

    // Un document accordé ne fait pas lire un autre fichier : images d'un SVG, fichiers liés, images des ensembles de données
    void remoteConfinement()
    {
        QTemporaryDir dir;
        const auto at = [&](const char* n) { return dir.filePath(QLatin1String(n)); };
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("r")) && QDir(dir.path()).mkpath(QStringLiteral("w")));
        QImage red(8, 8, QImage::Format_RGB32);
        red.fill(QColor(255, 0, 0));
        QVERIFY(red.save(at("secret.png")));
        const auto svg = [](const QByteArray& inside, const QByteArray& before = {}) {
            return before + "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\"8\" height=\"8\">" + inside + "</svg>";
        };
        const QByteArray outside = at("secret.png").toUtf8();
        QBuffer png;
        png.open(QIODevice::WriteOnly);
        QVERIFY(red.save(&png, "PNG"));
        const QByteArray image = "<image width=\"8\" height=\"8\" xlink:href=\"";
        QVERIFY(writeText(at("r/dehors.svg"), svg(image + outside + "\"/>")));
        QVERIFY(writeText(at("r/dehors.png"), svg("<g><image width=\"8\" height=\"8\" href=\"file://" + outside + "\"/></g>"))); // le nom ne trompe pas
        QVERIFY(writeText(at("r/style.svg"), svg("<rect width=\"8\" height=\"8\"/>", "<?xml-stylesheet href=\"/etc/passwd\"?>")));
        QVERIFY(writeText(at("r/dedans.svg"), svg(image + "data:image/png;base64," + png.data().toBase64() + "\"/>")));
        QVERIFY(writeText(at("r/simple.svg"), svg("<rect width=\"8\" height=\"8\" fill=\"#00f\"/>")));
        // Un document lié à un fichier d'ailleurs, et un ensemble de données qui le nomme
        // (rouge dans le document, vert plus loin dans le fichier : le programme n'a pas le droit de le relire)
        QVERIFY(red.save(at("lien.png")));
        {
            MainWindow w;
            img::Document doc(8, 8);
            doc.addLayer("fond");
            w.addDocument(std::move(doc), {}, QStringLiteral("lié"));
            w.placeFile(true, at("lien.png"));
            if (w.currentSession()->isTransforming()) w.currentCanvas()->commitTransform();
            QVERIFY(!w.currentSession()->doc().activeLayer()->smart->linkedPath.empty());
            cli::save(w.currentSession()->doc(), at("r/lie.imagine"), {}, {});
            w.dropDocuments();
        }
        img::Document sets = Session::documentFromImage(red);
        sets.variables.defs.push_back({.name = "photo", .layer = sets.layer(sets.active()).uid, .kind = img::VarKind::Pixels});
        sets.variables.dataSets.push_back({"un", {{.variable = "photo", .kind = img::VarKind::Pixels, .text = at("secret.png").toStdString()}}});
        cli::save(sets, at("r/jeu.imagine"), {}, {});
        Piloted s({QStringLiteral("serve"), QStringLiteral("--automation-read-root"), at("r"), QStringLiteral("--automation-write-root"), at("w")});
        const QString path = QStringLiteral("path");
        for (const char* n : {"dehors.svg", "dehors.png", "style.svg"}) {
            QVERIFY2(s.code("doc.open", {{path, QLatin1String(n)}}) == QStringLiteral("invalid_parameters"), n);
        }
        const auto color = [&] { return QImage::fromData(QByteArray::fromBase64(s.result("doc.render").value(QLatin1String("base64")).toString().toLatin1())).pixelColor(3, 3); };
        s.result("doc.open", {{path, QStringLiteral("dedans.svg")}});
        QCOMPARE(color(), QColor(255, 0, 0));
        s.result("doc.open", {{path, QStringLiteral("simple.svg")}});
        QCOMPARE(color(), QColor(0, 0, 255));
        QVERIFY(!s.code("doc.place", {{path, QStringLiteral("dehors.svg")}}).isEmpty());
        QCOMPARE(color(), QColor(0, 0, 255));
        s.result("doc.open", {{path, QStringLiteral("lie.imagine")}});
        QCOMPARE(s.code("engine.execute", {{QStringLiteral("command"), QStringLiteral("layer.smartObjects.editContents")}}), QStringLiteral("path_not_authorized"));
        QImage green(8, 8, QImage::Format_RGB32);
        green.fill(QColor(0, 255, 0));
        QVERIFY(green.save(at("lien.png")));
        QFile changed(at("lien.png"));
        QVERIFY(changed.open(QIODevice::ReadWrite) && changed.setFileTime(QDateTime::currentDateTime().addSecs(60), QFileDevice::FileModificationTime));
        changed.close();
        for (int i = 0; i < 25; ++i) { // la veille des liens regarde toutes les deux secondes
            QCOMPARE(color(), QColor(255, 0, 0));
            QTest::qWait(200);
        }
        s.result("doc.open", {{path, QStringLiteral("jeu.imagine")}});
        QCOMPARE(s.code("doc.exportDataSets", {{QStringLiteral("dir"), QStringLiteral("jeux")}}), QStringLiteral("path_not_authorized"));
        QVERIFY(QDir(at("w/jeux")).isEmpty());
        // Hors du pilotage, ces mêmes fichiers s'ouvrent comme avant
        QVERIFY(!imageio::svgRefused(readBytes(at("r/dehors.svg"))));
        const imageio::OwnFilesOnly closed;
        QVERIFY(imageio::svgRefused(readBytes(at("r/dehors.svg"))) && !imageio::svgRefused(readBytes(at("r/dedans.svg"))) && !imageio::svgRefused(png.data()));
    }

    // imagine-cli serve --port : le jeton est montré une fois, ou gardé dans son fichier
    void remoteServePort()
    {
        QTemporaryDir dir;
        const auto portOf = [](Piloted& p) {
            QByteArray line = p.line(true);
            const QByteArray start = "serving on 127.0.0.1:";
            return line.startsWith(start) ? static_cast<quint16>(line.mid(start.size()).trimmed().toUInt()) : quint16(0);
        };
        {
            Piloted p({QStringLiteral("serve"), QStringLiteral("--port=0")});
            const QByteArray token = p.line(true).trimmed();
            QVERIFY(token.startsWith("control token: ") && remote::isToken(QString::fromLatin1(token.mid(15))));
            const quint16 port = portOf(p);
            QVERIFY(port != 0);
            ControlLink stranger(port), a(port);
            QCOMPARE(stranger.ask("methods").value(QLatin1String("error")).toString(), QStringLiteral("authentication required"));
            QVERIFY(a.ask("auth", {{QStringLiteral("token"), QString::fromLatin1(token.mid(15))}}).value(QLatin1String("ok")).toBool());
            QCOMPARE(a.ask("methods").value(QLatin1String("result")).toArray().size(), 19);
            p.p.kill(); // le port reste ouvert sans l'entrée standard
        }
        const QString file = dir.filePath(QStringLiteral("jeton"));
        Piloted p({QStringLiteral("serve")}, {QStringLiteral("IMAGINE_CONTROL_PORT=0"), QStringLiteral("IMAGINE_CONTROL_TOKEN_FILE=") + file});
        QCOMPARE(p.line(true), QByteArray("IMAGINE_CONTROL_PORT=0\n"));
        QCOMPARE(p.line(true).trimmed(), "control token file: " + file.toUtf8());
        const quint16 port = portOf(p);
        ControlLink a(port);
        QVERIFY(a.ask("auth", {{QStringLiteral("token"), QString::fromLatin1(readBytes(file).trimmed())}}).value(QLatin1String("ok")).toBool());
        p.p.kill();
    }

    // Les erreurs d'usage de serve, de mcp et de --control : code 2, rien n'écoute
    void remoteUsage()
    {
        QTemporaryDir dir;
        const QString t = remote::newToken(), root = QStringLiteral("--automation-read-root=") + dir.path(), out = QStringLiteral("--automation-write-root=") + dir.path();
        const QString serve = QStringLiteral("serve"), mcp = QStringLiteral("mcp"), token = QStringLiteral("--control-token=") + t, file = QStringLiteral("--control-token-file=") + dir.filePath(QStringLiteral("j"));
        for (const QStringList& args : {QStringList{serve, token}, {serve, file}, {serve, QStringLiteral("--port=65536")}, {serve, QStringLiteral("--port=x")}, {serve, QStringLiteral("--port=0"), token, file},
                                        {serve, QStringLiteral("--port=0"), QStringLiteral("--control-token=abc")}, {serve, out, out}, {mcp}, {mcp, root}, {mcp, out}, {mcp, QStringLiteral("--headless"), root},
                                        {mcp, root, out, token}, {mcp, QStringLiteral("--bridge=9")}, {mcp, QStringLiteral("--bridge=9"), token, root}, {mcp, QStringLiteral("--bridge=9"), QStringLiteral("--headless"), token},
                                        {mcp, QStringLiteral("--bridge=192.168.0.1:9"), token}, {mcp, QStringLiteral("--bridge=9"), file}}) {
            const CliRun r = imagineCli(dir.path(), args);
            QVERIFY2(r.code == 2 && r.out.isEmpty() && r.err.startsWith(QStringLiteral("error: ")), qPrintable(args.join(QLatin1Char(' ')) + QLatin1Char('\n') + r.err));
        }
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("j"))));
        QCOMPARE(imagineCli(dir.path(), {serve, QStringLiteral("--automation-read-root=absent")}).code, 1);
        for (const QString& name : {serve, mcp}) {
            const QString help = imagineCli(dir.path(), {name, QStringLiteral("--help")}, "en").out;
            QVERIFY(help.contains(QStringLiteral("--automation-read-root <DIR>")) && help.contains(QStringLiteral("The folder where files can be written")));
        }
        // Le programme lui-même, dans un dossier personnel vide
        const QString control = QStringLiteral("--control=0");
        for (const QStringList& args : {QStringList{token}, {root}, {QStringLiteral("--control=x")}, {control, token, file}, {control, out, out}, {control, QStringLiteral("--automation-read-root=/absent/ici")},
                                        {control, QStringLiteral("--control-token=abc")}}) {
            Piloted p(args, {QStringLiteral("HOME=") + dir.path(), QStringLiteral("XDG_CONFIG_HOME=") + dir.path(), QStringLiteral("XDG_DATA_HOME=") + dir.path(), QStringLiteral("XDG_CACHE_HOME=") + dir.path(), QStringLiteral("XDG_STATE_HOME=") + dir.path()},
                      QStringLiteral(IMAGINE_PROGRAM));
            QVERIFY(p.p.waitForFinished(30000));
            QVERIFY2(p.p.exitCode() == 2 && p.p.readAllStandardError().contains("error: "), qPrintable(args.join(QLatin1Char(' '))));
        }
    }

    // ---- imagine-cli mcp

    void remoteMcp()
    {
        QTemporaryDir dir;
        const auto at = [&](const char* n) { return dir.filePath(QLatin1String(n)); };
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("r")) && QDir(dir.path()).mkpath(QStringLiteral("w")));
        QVERIFY(cliImage().save(at("r/a.png")) && cliImage().save(at("secret.png")));
        Piloted s({QStringLiteral("mcp"), QStringLiteral("--automation-read-root"), at("r"), QStringLiteral("--automation-write-root"), at("w")});
        const auto rpc = [&](const char* method, const QJsonObject& params = {}) {
            return s.send(QJsonDocument(QJsonObject{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")}, {QStringLiteral("id"), 4}, {QStringLiteral("method"), QLatin1String(method)}, {QStringLiteral("params"), params}})
                              .toJson(QJsonDocument::Compact) + '\n');
        };
        const auto call = [&](const char* tool, const QJsonObject& arguments = {}) {
            return rpc("tools/call", {{QStringLiteral("name"), QLatin1String(tool)}, {QStringLiteral("arguments"), arguments}}).value(QLatin1String("result")).toObject();
        };
        const auto content = [](const QJsonObject& r) { return r.value(QLatin1String("structuredContent")).toObject(); };
        const auto code = [&](const char* tool, const QJsonObject& arguments = {}) {
            const QJsonObject r = call(tool, arguments);
            return r.value(QLatin1String("isError")).toBool() ? content(r).value(QLatin1String("code")).toString() : QString();
        };
        const auto rpcError = [](const QJsonObject& r) { return r.value(QLatin1String("error")).toObject().value(QLatin1String("code")).toInt(); };
        QJsonObject r = rpc("initialize", {{QStringLiteral("protocolVersion"), QStringLiteral("2025-03-26")}}).value(QLatin1String("result")).toObject();
        QCOMPARE(r.value(QLatin1String("protocolVersion")).toString(), QStringLiteral("2025-03-26"));
        QVERIFY(r.value(QLatin1String("capabilities")).toObject().contains(QLatin1String("tools")));
        QCOMPARE(rpc("initialize", {{QStringLiteral("protocolVersion"), QStringLiteral("1999")}}).value(QLatin1String("result")).toObject().value(QLatin1String("protocolVersion")).toString(), QStringLiteral("2025-11-25"));
        s.p.write("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n{\"jsonrpc\":\"2.0\",\"id\":9,\"result\":{}}\n\n"); // sans réponse
        QCOMPARE(rpc("ping").value(QLatin1String("id")).toInt(), 4);
        QCOMPARE(rpcError(s.send("rien\n")), -32700);
        QCOMPARE(rpcError(s.send("\xff\n")), -32700);
        QCOMPARE(rpcError(s.send("[]\n")), -32600);
        QCOMPARE(rpcError(rpc("prompts/list")), -32601);
        QSet<QString> names;
        for (const QJsonValue& t : rpc("tools/list").value(QLatin1String("result")).toObject().value(QLatin1String("tools")).toArray()) {
            const QJsonObject o = t.toObject(), schema = o.value(QLatin1String("inputSchema")).toObject();
            names << o.value(QLatin1String("name")).toString();
            QVERIFY(!o.value(QLatin1String("description")).toString().isEmpty() && schema.value(QLatin1String("type")).toString() == QStringLiteral("object") && !schema.value(QLatin1String("additionalProperties")).toBool(true));
        }
        QCOMPARE(names.size(), 20);
        QVERIFY(names.contains(QStringLiteral("doc_open")) && !names.contains(QStringLiteral("control_call")) && !names.contains(QStringLiteral("ui_pointer")));
        for (const char* tool : {"rien", "control_call"}) QCOMPARE(rpcError(rpc("tools/call", {{QStringLiteral("name"), QLatin1String(tool)}})), -32602);
        for (const QJsonObject& bad : {QJsonObject{}, {{QStringLiteral("path"), 5}}, {{QStringLiteral("path"), QStringLiteral("a.png")}, {QStringLiteral("x"), 1}}})
            QCOMPARE(rpcError(rpc("tools/call", {{QStringLiteral("name"), QStringLiteral("doc_open")}, {QStringLiteral("arguments"), bad}})), -32602);
        // Chaque outil
        const QString path = QStringLiteral("path");
        QVERIFY(content(call("doc_inspect")).value(QLatin1String("document")).isNull());
        QCOMPARE(content(call("agent_folders")).value(QLatin1String("write_folder")).toString(), at("w"));
        QCOMPARE(code("doc_open", {{path, at("secret.png")}}), QStringLiteral("path_not_authorized"));
        QCOMPARE(code("doc_open", {{path, QStringLiteral("b.png")}}), QStringLiteral("file_not_found"));
        QCOMPARE(content(call("doc_open", {{path, QStringLiteral("a.png")}})).value(QLatin1String("width")).toInt(), cliImage().width());
        QCOMPARE(content(call("doc_new", {{QStringLiteral("width"), 9}, {QStringLiteral("height"), 9}})).value(QLatin1String("active")).toInt(), 1);
        QCOMPARE(content(call("doc_select", {{QStringLiteral("index"), 0}})).value(QLatin1String("active")).toInt(), 0);
        QCOMPARE(content(call("doc_close", {{QStringLiteral("index"), 1}})).value(QLatin1String("documents")).toArray().size(), 1);
        QCOMPARE(content(call("session_list")).value(QLatin1String("active")).toInt(), 0);
        QCOMPARE(content(call("doc_inspect")).value(QLatin1String("height")).toInt(), cliImage().height());
        const QJsonObject image = call("render_preview", {{QStringLiteral("max_side"), 0}}).value(QLatin1String("content")).toArray()[0].toObject();
        QCOMPARE(image.value(QLatin1String("type")).toString(), QStringLiteral("image"));
        QCOMPARE(QImage::fromData(QByteArray::fromBase64(image.value(QLatin1String("data")).toString().toLatin1())).size(), cliImage().size());
        const auto list = [&](const QJsonObject& arguments) { return QJsonDocument::fromJson(call("command_list", arguments).value(QLatin1String("content")).toArray()[0].toObject().value(QLatin1String("text")).toString().toUtf8()).array(); };
        QCOMPARE(list({{QStringLiteral("filter"), QStringLiteral("filter.blur.gaussianBlur")}, {QStringLiteral("compact"), true}})[0].toObject().size(), 3);
        const QJsonObject blur = list({{QStringLiteral("id"), QStringLiteral("filter.blur.gaussianBlur")}})[0].toObject().value(QLatin1String("params")).toObject();
        QVERIFY(!blur.value(QLatin1String("values")).toArray().isEmpty());
        QVERIFY(code("command_run", {{QStringLiteral("id"), QStringLiteral("filter.blur.gaussianBlur")}, {QStringLiteral("params"), blur.value(QLatin1String("values"))}}).isEmpty());
        QCOMPARE(code("command_run", {{QStringLiteral("id"), QStringLiteral("file.saveAs")}}), QStringLiteral("path_not_authorized"));
        const QJsonObject invert{{QStringLiteral("id"), QStringLiteral("image.adjustments.invert")}}, exit{{QStringLiteral("id"), QStringLiteral("file.exit")}};
        r = content(call("command_batch", {{QStringLiteral("steps"), QJsonArray{invert, exit, invert}}, {QStringLiteral("stop_on_error"), false}}));
        QVERIFY(r.value(QLatin1String("completed")).toInt() == 2 && r.value(QLatin1String("failed")).toInt() == 1);
        QVERIFY(code("jobs_list").isEmpty() && code("jobs_cancel").isEmpty());
        QCOMPARE(code("doc_export"), QStringLiteral("invalid_parameters"));
        QVERIFY(code("doc_export", {{path, QStringLiteral("e.png")}}).isEmpty() && code("doc_save", {{path, QStringLiteral("e.psd")}}).isEmpty() && code("doc_save").isEmpty());
        QVERIFY(QFileInfo::exists(at("w/e.png")) && QFileInfo::exists(at("w/e.psd")));
        QCOMPARE(content(call("doc_export_layers", {{QStringLiteral("dir"), QStringLiteral("c")}, {QStringLiteral("visible_only"), false}})).value(QLatin1String("count")).toInt(), 1);
        QVERIFY(code("doc_place", {{path, QStringLiteral("a.png")}}).isEmpty() && code("doc_replace_smart_object", {{path, QStringLiteral("a.png")}}).isEmpty());
        QCOMPARE(code("doc_export_data_sets", {{QStringLiteral("dir"), QStringLiteral("d")}}), QStringLiteral("command_disabled"));
        QCOMPARE(code("doc_import_data_sets", {{path, QStringLiteral("a.png")}}), QStringLiteral("command_disabled"));
        // Les ressources
        QCOMPARE(rpc("resources/list").value(QLatin1String("result")).toObject().value(QLatin1String("resources")).toArray().size(), 2);
        QCOMPARE(rpc("resources/templates/list").value(QLatin1String("result")).toObject().value(QLatin1String("resourceTemplates")).toArray().size(), 1);
        for (const char* uri : {"imagine://document", "imagine://document/0", "imagine://commands"})
            QVERIFY2(!rpc("resources/read", {{QStringLiteral("uri"), QLatin1String(uri)}}).value(QLatin1String("result")).toObject().value(QLatin1String("contents")).toArray().isEmpty(), uri);
        for (const char* uri : {"", "imagine://document/9", "imagine://document/x", "file:///etc/passwd"}) QCOMPARE(rpcError(rpc("resources/read", {{QStringLiteral("uri"), QLatin1String(uri)}})), -32002);
        // Une ligne trop longue finit la session, sans rien jouer
        s.p.write(QByteArray(remote::kMaxRequest + 5, 'x') + '\n');
        QVERIFY(s.p.waitForFinished(20000));
        QCOMPARE(s.p.exitCode(), 1);
    }

    // ---- Le port de contrôle de la fenêtre

    void remoteWindow()
    {
        QTemporaryDir dir;
        const auto at = [&](const char* n) { return dir.filePath(QLatin1String(n)); };
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("r")) && QDir(dir.path()).mkpath(QStringLiteral("w")) && cliImage(60, 40).save(at("r/a.png")));
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(w.findChildren<QTcpServer*>().isEmpty()); // rien n'écoute au départ
        auto* app = new remote::AppControl(w); // à la fenêtre
        remote::Access access;
        QString announce, error;
        access.readRoots = QStringList{at("absent")};
        QVERIFY(!app->start(0, access, announce, error) && app->port() == 0 && !error.isEmpty());
        access.readRoots = QStringList{at("r")};
        access.writeRoot = at("w");
        access.token = QStringLiteral("court");
        QVERIFY(!app->start(0, access, announce, error) && app->port() == 0);
        access.token = remote::newToken();
        QVERIFY(app->start(0, access, announce, error));
        QCOMPARE(announce, QStringLiteral("control server on 127.0.0.1:%1").arg(app->port()));
        QCOMPARE(app->server()->address(), QHostAddress(QHostAddress::LocalHost));
        {
            ControlLink stranger(app->port());
            QCOMPARE(stranger.ask("app.quit", {{QStringLiteral("discard"), true}}).value(QLatin1String("error")).toString(), QStringLiteral("authentication required"));
        }
        ControlLink s(app->port());
        QVERIFY(s.ask("auth", {{QStringLiteral("token"), access.token}}).value(QLatin1String("ok")).toBool());
        const auto result = [&](const char* method, const QJsonObject& params = {}) {
            const QJsonObject r = s.ask(method, params);
            if (!r.value(QLatin1String("ok")).toBool()) qWarning("%s : %s", method, qPrintable(r.value(QLatin1String("error")).toString()));
            return r.value(QLatin1String("result")).toObject();
        };
        const auto code = [&](const char* method, const QJsonObject& params = {}) { return s.ask(method, params).value(QLatin1String("errorCode")).toString(); };
        const QString path = QStringLiteral("path"), command = QStringLiteral("command");
        QCOMPARE(s.ask("methods").value(QLatin1String("result")).toArray().size(), 20);
        QCOMPARE(code("rien"), QStringLiteral("unknown_command"));
        QCOMPARE(code("doc.render"), QStringLiteral("unknown_command"));
        QVERIFY(result("ui.inspect").value(QLatin1String("documents")).toArray().isEmpty());
        QCOMPARE(code("ui.pointer", {{QStringLiteral("events"), QJsonArray{}}}), QStringLiteral("no_document"));
        // Les fichiers : la même règle que sans écran
        QCOMPARE(code("app.open", {{path, QStringLiteral("/etc/passwd")}}), QStringLiteral("path_not_authorized"));
        QCOMPARE(result("app.open", {{path, QStringLiteral("a.png")}}).value(QLatin1String("width")).toInt(), 60);
        Session* session = w.currentSession();
        QVERIFY(session);
        QCOMPARE(code("app.save", {{path, at("r/a.png")}}), QStringLiteral("path_not_authorized"));
        QVERIFY(code("app.save", {{path, QStringLiteral("a.psd")}}).isEmpty() && QFileInfo::exists(at("w/a.psd")));
        QVERIFY(session->path().endsWith(QStringLiteral("a.psd")) && !session->isModified());
        // Les commandes
        QVERIFY(code("engine.execute", {{command, QStringLiteral("image.adjustments.invert")}}).isEmpty() && session->isModified());
        QCOMPARE(code("engine.execute", {{command, QStringLiteral("file.saveAs")}}), QStringLiteral("path_not_authorized"));
        QVERIFY(s.ask("engine.commands").value(QLatin1String("result")).toArray().size() > 300);
        QVERIFY(s.ask("ui.menu.list").value(QLatin1String("result")).toArray().size() > 300);
        // Un travail non enregistré n'est jamais perdu sans le dire
        QVERIFY(!code("engine.execute", {{command, QStringLiteral("file.close")}}).isEmpty());
        QCOMPARE(w.documentArea()->count(), 1);
        QVERIFY(session->isModified());
        QCOMPARE(code("app.quit"), QStringLiteral("command_disabled"));
        QVERIFY(w.currentSession() == session && w.isVisible());
        // ui.set : tout est vérifié avant le premier changement
        QCOMPARE(code("ui.set", {{QStringLiteral("tool"), QStringLiteral("eraser")}, {QStringLiteral("zoom"), 0}}), QStringLiteral("invalid_parameters"));
        QVERIFY(w.tools().tool != Tool::Eraser);
        for (const QJsonObject& bad : {QJsonObject{{QStringLiteral("tool"), QStringLiteral("rien")}}, {{QStringLiteral("panel"), QStringLiteral("rien")}}, {{QStringLiteral("workspace"), QStringLiteral("rien")}}, {{QStringLiteral("x"), 1}}})
            QCOMPARE(code("ui.set", bad), QStringLiteral("invalid_parameters"));
        QJsonObject r = result("ui.set", {{QStringLiteral("tool"), QStringLiteral("brush")}, {QStringLiteral("zoom"), 2}, {QStringLiteral("panel"), QStringLiteral("history")}});
        QVERIFY(w.tools().tool == Tool::Brush && r.value(QLatin1String("tool")).toString() == QStringLiteral("brush"));
        QCOMPARE(w.currentCanvas()->zoom(), 2.0);
        QVERIFY(result("ui.set", {{QStringLiteral("fit"), true}}).value(QLatin1String("zoom")).toDouble() != 2.0);
        // ui.pointer : un trait, en pixels du document, même si la vue est tournée
        const auto gesture = [](const char* kind, double x, double y) { return QJsonObject{{QStringLiteral("kind"), QLatin1String(kind)}, {QStringLiteral("x"), x}, {QStringLiteral("y"), y}}; };
        const QJsonObject rest{{QStringLiteral("kind"), QStringLiteral("wait")}, {QStringLiteral("x"), 40}, {QStringLiteral("y"), 20}, {QStringLiteral("wait"), 0.4}}, tooLong{{QStringLiteral("x"), 1}, {QStringLiteral("y"), 1}, {QStringLiteral("wait"), 11}};
        const auto pointer = [&](const QJsonArray& events) { return code("ui.pointer", {{QStringLiteral("events"), events}}); };
        const auto before = session->renderLayerAlone(session->doc().active(), false).copy();
        w.tools().foreground = Qt::red;
        w.currentCanvas()->setViewAngle(30);
        QVERIFY(pointer({gesture("down", 20, 20), gesture("move", 40, 20), rest, gesture("up", 40, 20)}).isEmpty());
        const auto after = session->renderLayerAlone(session->doc().active(), false);
        QVERIFY(after.pixelColor(30, 20) != before.pixelColor(30, 20) && after.pixelColor(5, 35) == before.pixelColor(5, 35));
        for (const QJsonArray& bad : {QJsonArray{gesture("down", 1, 1)}, {gesture("up", 1, 1)}, {gesture("clic", 1, 1)}, {tooLong}, {QJsonObject{{QStringLiteral("kind"), QStringLiteral("move")}}}, {5}})
            QCOMPARE(pointer(bad), QStringLiteral("invalid_parameters"));
        QCOMPARE(code("ui.pointer", {{QStringLiteral("events"), QJsonArray{}}, {QStringLiteral("button"), QStringLiteral("right")}}), QStringLiteral("invalid_parameters"));
        // ui.resize, ui.screenshot, ui.focus
        result("ui.resize", {{QStringLiteral("width"), 1300}, {QStringLiteral("height"), 850}});
        QCOMPARE(w.size(), QSize(1300, 850));
        QCOMPARE(code("ui.resize", {{QStringLiteral("width"), 10}, {QStringLiteral("height"), 850}}), QStringLiteral("invalid_parameters"));
        r = result("ui.screenshot", {{QStringLiteral("maxSide"), 650}});
        QCOMPARE(QImage::fromData(QByteArray::fromBase64(r.value(QLatin1String("base64")).toString().toLatin1())).size(), QSize(650, 425));
        QCOMPARE(code("ui.screenshot", {{path, QStringLiteral("../f.png")}}), QStringLiteral("path_not_authorized"));
        QVERIFY(result("ui.screenshot", {{path, QStringLiteral("f.png")}}).value(QLatin1String("bytes")).toInt() > 0 && QFileInfo::exists(at("w/f.png")));
        QVERIFY(code("ui.focus").isEmpty());
        // ui.menu.invoke : la réponse vient, la boîte attend l'utilisateur, et rien d'autre ne passe pendant ce temps
        QCOMPARE(code("ui.menu.invoke", {{QStringLiteral("id"), QStringLiteral("file.open")}}), QStringLiteral("path_not_authorized"));
        QCOMPARE(code("ui.menu.invoke", {{QStringLiteral("id"), QStringLiteral("rien")}}), QStringLiteral("unknown_command"));
        QString busy, shown;
        QTimer::singleShot(300, &w, [&] {
            ControlLink other(app->port());
            other.ask("auth", {{QStringLiteral("token"), access.token}});
            const auto refused = [&](const char* method, const QJsonObject& params) { return other.ask(method, params).value(QLatin1String("errorCode")).toString(); };
            shown = other.ask("ui.inspect").value(QLatin1String("result")).toObject().value(QLatin1String("dialog")).toString();
            busy = refused("engine.execute", {{command, QStringLiteral("image.adjustments.invert")}}) + QLatin1Char(' ') + refused("ui.menu.invoke", {{QStringLiteral("id"), QStringLiteral("image.canvasSize")}});
            if (QWidget* d = QApplication::activeModalWidget()) d->close();
        });
        QCOMPARE(result("ui.menu.invoke", {{QStringLiteral("id"), QStringLiteral("image.imageSize")}}).value(QLatin1String("invoked")).toString(), QStringLiteral("image.imageSize"));
        QTRY_VERIFY(!busy.isEmpty());
        QCOMPARE(busy, QStringLiteral("command_disabled command_disabled"));
        QVERIFY(!shown.isEmpty());
        QTRY_VERIFY(!QApplication::activeModalWidget());
        // batch, doc.inspect, session.list, doc.select
        r = result("batch", {{QStringLiteral("steps"), QJsonArray{QJsonObject{{command, QStringLiteral("image.adjustments.invert")}}, QJsonObject{{QStringLiteral("method"), QStringLiteral("ui.inspect")}},
                                                                 QJsonObject{{QStringLiteral("method"), QStringLiteral("batch")}}}}});
        QVERIFY(r.value(QLatin1String("completed")).toInt() == 2 && r.value(QLatin1String("failed")).toInt() == 1);
        QCOMPARE(result("doc.inspect").value(QLatin1String("width")).toInt(), 60);
        QCOMPARE(result("session.list").value(QLatin1String("documents")).toArray().size(), 1);
        QCOMPARE(code("doc.select", {{QStringLiteral("index"), 4}}), QStringLiteral("no_document"));
        // app.quit, une fois l'abandon demandé
        QVERIFY(code("app.quit", {{QStringLiteral("discard"), true}}).isEmpty());
        QTRY_VERIFY(!w.isVisible());
    }

    // imagine-cli mcp --bridge : la fenêtre ouverte, par son port
    void remoteMcpBridge()
    {
        MainWindow w;
        w.show();
        auto* app = new remote::AppControl(w);
        remote::Access access;
        access.token = remote::newToken();
        QString announce, error;
        QVERIFY(app->start(0, access, announce, error));
        Piloted s({QStringLiteral("mcp"), QStringLiteral("--bridge"), QString::number(app->port())}, {QStringLiteral("IMAGINE_CONTROL_TOKEN=") + access.token});
        const auto rpc = [&](const char* method, const QJsonObject& params = {}) {
            return s.ask(method, params).value(QLatin1String("result")).toObject();
        };
        const auto call = [&](const char* tool, const QJsonObject& arguments = {}) { return rpc("tools/call", {{QStringLiteral("name"), QLatin1String(tool)}, {QStringLiteral("arguments"), arguments}}); };
        const auto content = [&](const char* tool, const QJsonObject& arguments = {}) { return call(tool, arguments).value(QLatin1String("structuredContent")).toObject(); };
        QSet<QString> names;
        for (const QJsonValue& t : rpc("tools/list").value(QLatin1String("tools")).toArray()) names << t.toObject().value(QLatin1String("name")).toString();
        QVERIFY(names.contains(QStringLiteral("control_call")) && names.contains(QStringLiteral("ui_pointer")) && !names.contains(QStringLiteral("doc_new")) && !names.contains(QStringLiteral("agent_folders")));
        QVERIFY(content("doc_inspect").value(QLatin1String("document")).isNull());
        img::Document doc(20, 10);
        doc.addLayer("fond");
        w.addDocument(std::move(doc), {}, QStringLiteral("à moi"));
        QCOMPARE(content("session_list").value(QLatin1String("documents")).toArray()[0].toObject().value(QLatin1String("name")).toString(), QStringLiteral("à moi"));
        QCOMPARE(content("doc_inspect").value(QLatin1String("width")).toInt(), 20);
        QVERIFY(!call("command_run", {{QStringLiteral("id"), QStringLiteral("select.all")}}).value(QLatin1String("isError")).toBool() && w.currentSession()->doc().hasSelection());
        QCOMPARE(content("command_run", {{QStringLiteral("id"), QStringLiteral("file.saveAs")}}).value(QLatin1String("code")).toString(), QStringLiteral("path_not_authorized"));
        QCOMPARE(content("doc_open", {{QStringLiteral("path"), QStringLiteral("a.png")}}).value(QLatin1String("code")).toString(), QStringLiteral("path_not_authorized")); // aucun dossier accordé
        QCOMPARE(content("ui_set", {{QStringLiteral("fields"), QJsonObject{{QStringLiteral("tool"), QStringLiteral("eraser")}}}}).value(QLatin1String("tool")).toString(), QStringLiteral("eraser"));
        QCOMPARE(w.tools().tool, Tool::Eraser);
        QCOMPARE(call("ui_screenshot").value(QLatin1String("content")).toArray()[0].toObject().value(QLatin1String("type")).toString(), QStringLiteral("image"));
        QCOMPARE(content("ui_inspect").value(QLatin1String("app")).toString(), QStringLiteral("Imagine"));
        QCOMPARE(content("control_call", {{QStringLiteral("method"), QStringLiteral("session.list")}}).value(QLatin1String("active")).toInt(-1), 0);
        QCOMPARE(content("command_batch", {{QStringLiteral("steps"), QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("select.deselect")}}}}}).value(QLatin1String("completed")).toInt(), 1);
        QVERIFY(!call("command_list", {{QStringLiteral("filter"), QStringLiteral("gaussianBlur")}, {QStringLiteral("compact"), true}}).value(QLatin1String("content")).toArray().isEmpty());
        w.dropDocuments();
    }

    // Le programme : rien n'écoute sans --control, et 127.0.0.1 seulement avec
    void remoteProgram()
    {
        QTemporaryDir dir;
        const QStringList home{QStringLiteral("HOME=") + dir.path(), QStringLiteral("XDG_CONFIG_HOME=") + dir.path(), QStringLiteral("XDG_DATA_HOME=") + dir.path(), QStringLiteral("XDG_CACHE_HOME=") + dir.path(), QStringLiteral("XDG_STATE_HOME=") + dir.path(),
                               QStringLiteral("IMAGINE_CONTROL_TOKEN=") + remote::newToken()};
#ifdef Q_OS_LINUX
        // Les ports ouverts par le programme : ses descripteurs, cherchés parmi les connexions à l'écoute
        const auto listening = [](qint64 pid) {
            QStringList out;
            QSet<QString> mine;
            for (const QFileInfo& fd : QDir(QStringLiteral("/proc/%1/fd").arg(pid)).entryInfoList(QDir::Files | QDir::System | QDir::NoDotAndDotDot))
                if (const QString to = QFile::symLinkTarget(fd.filePath()); to.contains(QStringLiteral("socket:["))) mine << to.section(QLatin1Char('['), 1).chopped(1);
            for (const char* table : {"tcp", "tcp6"})
                for (const QString& line : QString::fromLatin1(readBytes(QStringLiteral("/proc/%1/net/%2").arg(pid).arg(QLatin1String(table)))).split(QLatin1Char('\n')))
                    if (const QStringList f = line.simplified().split(QLatin1Char(' ')); f.size() > 9 && f[3] == QStringLiteral("0A") && mine.contains(f[9])) out << f[1];
            return out;
        };
        {
            Piloted off({}, home, QStringLiteral(IMAGINE_PROGRAM));
            QVERIFY(off.p.waitForStarted());
            QTest::qWait(2500);
            QCOMPARE(off.p.state(), QProcess::Running);
            QCOMPARE(listening(off.p.processId()), QStringList());
            QVERIFY(!off.p.readAllStandardError().contains("control server"));
            off.p.kill();
        }
#endif
        Piloted on({QStringLiteral("--control"), QStringLiteral("0")}, home, QStringLiteral(IMAGINE_PROGRAM));
        QByteArray line;
        for (int i = 0; i < 20 && !line.startsWith("control server on "); ++i) line = on.line(true);
        QVERIFY2(line.startsWith("control server on 127.0.0.1:"), line.constData());
        const quint16 port = static_cast<quint16>(line.mid(28).trimmed().toUInt());
#ifdef Q_OS_LINUX
        QCOMPARE(listening(on.p.processId()), QStringList{QStringLiteral("0100007F:%1").arg(port, 4, 16, QLatin1Char('0')).toUpper()});
#endif
        ControlLink a(port);
        QVERIFY(a.ask("auth", {{QStringLiteral("token"), home.last().section(QLatin1Char('='), 1)}}).value(QLatin1String("ok")).toBool());
        QCOMPARE(a.ask("ui.inspect").value(QLatin1String("result")).toObject().value(QLatin1String("app")).toString(), QStringLiteral("Imagine"));
        QVERIFY(a.ask("app.quit").value(QLatin1String("ok")).toBool());
        QTRY_VERIFY_WITH_TIMEOUT(on.p.state() == QProcess::NotRunning, 20000);
        QCOMPARE(on.p.exitCode(), 0);
    }

    // Règles mesurées des filtres (série 315) à travers leurs boîtes : le cadre de la sélection pour Décalage, les encres
    // des Nuages, le milieu de Passe-haut en Lab 16 bits
    void measuredFilterBoxes()
    {
        setFilterSeedOverride(5);
        const auto random = qScopeGuard([] { setFilterSeedOverride(std::nullopt); });
        const auto accept = [](const QString& title, std::function<void(QDialog*)> act) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, [timer, title, act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg || dlg->windowTitle() != title) return;
                timer->stop();
                timer->deleteLater();
                act(dlg);
                dlg->accept();
            });
            timer->start(10);
        };
        const auto read = [](Session* s) {
            const img::DocumentColor c = s->doc().color;
            std::vector<float> v(static_cast<size_t>(s->doc().width() * s->doc().height() * c.format.channels()));
            img::readNative(s->doc().layer(0).pixels, c, s->doc().bounds(), v.data());
            return v;
        };

        // Soufflerie, Décalage (#32458) : les pixels d'une ligne changent de place sans sortir de la sélection
        for (const char* depth : {"", "image.mode.bits16"}) {
            constexpr int W = 64, H = 24;
            MainWindow w;
            Session* s = w.newDocument(W, H, true)->session();
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) s->doc().layer(0).pixels.fillRect({x, y, 1, 1}, {uint8_t((x * 37 + y * 11) % 251), uint8_t((x * 5) % 256), uint8_t(y * 9), 255});
            s->pixelsChanged(QRect(0, 0, W, H));
            s->commit(QStringLiteral("Image"));
            if (*depth) { // en RVB, Soufflerie ne se fait qu'en 8 bits (PhotoCraft #32466)
                w.command(QStringLiteral("image.mode.cmyk"))->trigger();
                w.command(QLatin1String(depth))->trigger();
                QCOMPARE(s->doc().color.format.mode, img::ColorMode::Cmyk);
            }
            const std::vector<float> before = read(s);
            const size_t n = static_cast<size_t>(s->doc().color.format.channels());
            s->doc().setSelection(img::Mask::rect(W, H, {16, 4, 32, 12}));
            accept(QObject::tr("Soufflerie"), [](QDialog* dlg) {
                for (auto* b : dlg->findChildren<QRadioButton*>())
                    if (b->text() == QObject::tr("Décalage")) b->setChecked(true);
            });
            w.command(QStringLiteral("filter.stylize.wind"))->trigger();
            const std::vector<float> after = read(s);
            QVERIFY(after != before);
            for (int y = 0; y < H; ++y) {
                std::vector<std::vector<float>> was, now;
                for (int x = 0; x < W; ++x) {
                    const auto at = static_cast<std::ptrdiff_t>(static_cast<size_t>(y * W + x) * n), end = at + static_cast<std::ptrdiff_t>(n);
                    const std::vector<float> a(before.begin() + at, before.begin() + end), b(after.begin() + at, after.begin() + end);
                    if (x >= 16 && x < 48 && y >= 4 && y < 16) was.push_back(a), now.push_back(b);
                    else QVERIFY2(a == b, qPrintable(QStringLiteral("%1, %2").arg(x).arg(y)));
                }
                std::ranges::sort(was);
                std::ranges::sort(now);
                QVERIFY2(was == now, qPrintable(QStringLiteral("ligne %1").arg(y)));
            }
        }

        // Nuages en CMJN (#30231) : les quatre encres se mêlent d'une même part, entre leurs deux valeurs
        {
            MainWindow w;
            Session* s = w.newDocument(48, 32, true)->session();
            w.command(QStringLiteral("image.mode.cmyk"))->trigger();
            const img::DocumentColor c = s->doc().color;
            QVERIFY(c.format.mode == img::ColorMode::Cmyk);
            w.tools().foreground = QColor(200, 30, 40);
            w.tools().background = QColor(20, 60, 150);
            const auto front = img::filterColor(c, {200 / 255.f, 30 / 255.f, 40 / 255.f}), back = img::filterColor(c, {20 / 255.f, 60 / 255.f, 150 / 255.f});
            w.command(QStringLiteral("filter.render.clouds"))->trigger();
            const std::vector<float> px = read(s);
            size_t wide = 0;
            for (size_t i = 1; i < 4; ++i)
                if (std::abs(back[i] - front[i]) > std::abs(back[wide] - front[wide])) wide = i;
            QVERIFY(std::abs(back[wide] - front[wide]) > .2f);
            for (size_t i = 0; i < px.size(); i += 5) {
                const float t = (px[i + wide] - front[wide]) / (back[wide] - front[wide]);
                for (size_t k = 0; k < 4; ++k) {
                    const float want = front[k] + (back[k] - front[k]) * t;
                    QVERIFY2(std::abs(px[i + k] - want) < .012f, qPrintable(QStringLiteral("encre %1 : %2, attendu %3").arg(k).arg(px[i + k]).arg(want)));
                }
            }
        }

        // Passe-haut en Lab 16 bits (#30324) : un aplat donne 128/255 en a et b, une demie dans une couche filtrée seule
        for (const bool alone : {false, true}) {
            MainWindow w;
            Session* s = w.newDocument(24, 16, true, QColor(180, 90, 60))->session();
            w.command(QStringLiteral("image.mode.lab"))->trigger();
            w.command(QStringLiteral("image.mode.bits16"))->trigger();
            const std::vector<float> before = read(s);
            if (alone) s->selectChannel(1, false);
            QCOMPARE(s->colorsTargeted(), alone);
            accept(QObject::tr("Passe-haut"), [](QDialog* dlg) { dlg->findChild<QDoubleSpinBox*>()->setValue(3); });
            w.command(QStringLiteral("filter.other.highPass"))->trigger();
            const std::vector<float> px = read(s);
            const size_t middle = (8 * 24 + 12) * 4;
            const float want[3] = {alone ? before[middle] : .5f, alone ? .5f : 128 / 255.f, alone ? before[middle + 2] : 128 / 255.f};
            for (size_t k = 0; k < 3; ++k)
                QVERIFY2(std::abs(px[middle + k] - want[k]) < 2e-4f, qPrintable(QStringLiteral("couche %1 : %2, attendu %3").arg(k).arg(px[middle + k], 0, 'f', 5).arg(want[k], 0, 'f', 5)));
        }
    }

    // Série 316 : Suppr sur un groupe (PhotoCraft #30498), calque tout verrouillé (#30489), Inverser entre groupes (#30466),
    // texte et forme à pixelliser (#30596), « Alpha N » tapé (#31819), couleurs que veulent deux filtres (#30256, #30244)
    void layerAndChannelRules()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(40, 30, true);
        w.show();
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto on = [&](const char* id) { return w.command(QLatin1String(id))->isEnabled(); };
        const auto rowOf = [&](const char* name) {
            for (int i = 0; i < d.layerCount(); ++i)
                if (d.layer(i).name == name) return i;
            return -1;
        };
        const auto named = [](const char* name, bool group, int depth) {
            img::Layer l;
            l.name = name;
            l.group = group;
            l.depth = depth;
            if (!group) l.pixels.fillRect({0, 0, 10, 10}, {200, 30, 40, 255});
            return l;
        };
        d.restore({d.layer(0), named("A", false, 1), named("B", false, 1), named("G", true, 0), named("C", false, 1), named("H", true, 0), named("D", false, 0)}, 0);
        emit s->layersChanged();
        s->commit(QStringLiteral("Calques"));

        // Inverser : même parent seulement
        s->setLayerSelection({rowOf("A"), rowOf("B")}, rowOf("B"));
        QTRY_VERIFY(on("layer.arrange.reverse"));
        s->setLayerSelection({rowOf("A"), rowOf("C")}, rowOf("C"));
        QTRY_VERIFY(!on("layer.arrange.reverse"));
        QVERIFY(!d.reverseSelected() && rowOf("A") == 1 && rowOf("C") == 4);

        // Tout verrouiller, le sien ou celui de son groupe ; le verrou des pixels n'empêche rien
        const int layers = d.layerCount();
        d.layer(rowOf("G")).locks = img::LockAll;
        d.refreshGroupLocks();
        for (const char* name : {"A", "G"}) {
            s->setActiveLayer(rowOf(name));
            QTRY_VERIFY2(!on("layer.delete"), name);
            canvas->setFocus();
            QTest::keyClick(canvas, Qt::Key_Delete);
            QCOMPARE(d.layerCount(), layers);
        }
        s->setLayerSelection({rowOf("A"), rowOf("D")}, rowOf("D")); // un seul verrouillé garde les autres
        QTRY_VERIFY(!on("layer.delete"));
        d.layer(rowOf("G")).locks = 0;
        d.layer(rowOf("A")).locks = img::LockPixels;
        d.refreshGroupLocks();
        s->setActiveLayer(rowOf("A"));
        QTRY_VERIFY(on("layer.delete"));

        // Suppr : le groupe part avec son contenu, sans question
        s->setActiveLayer(rowOf("G"));
        QTRY_VERIFY(on("layer.delete"));
        bool asked = false;
        QTimer::singleShot(300, &w, [&asked] {
            if (auto* box = qobject_cast<QDialog*>(QApplication::activeModalWidget())) asked = true, box->reject();
        });
        QTest::keyClick(canvas, Qt::Key_Delete);
        QVERIFY(!asked && d.layerCount() == layers - 3 && rowOf("A") < 0 && rowOf("G") < 0);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Supprimer le calque"));
        s->undo();
        QCOMPARE(d.layerCount(), layers);

        // Pixelliser › Forme : pas avec un texte choisi aussi
        d.layer(rowOf("C")).shape = true;
        s->setActiveLayer(rowOf("C"));
        QTRY_VERIFY(on("layer.rasterize.shape"));
        s->setLayerSelection({rowOf("C"), rowOf("D")}, rowOf("C"));
        QTRY_VERIFY(on("layer.rasterize.shape"));
        d.layer(rowOf("D")).text = std::make_shared<const img::TextContent>();
        s->setLayerSelection({rowOf("C"), rowOf("D")}, rowOf("C"));
        QTRY_VERIFY(!on("layer.rasterize.shape"));

        // Mémoriser la sélection : « Alpha 7 » prend le nom automatique, « Alpha 07 » et le reste sont gardés
        s->selectAll();
        for (const auto& [typed, kept] : {std::pair{"Alpha 7", "Alpha 1"}, {"Alpha 07", "Alpha 07"}, {"Ciel", "Ciel"}}) {
            QVERIFY(s->saveSelection(-1, QString::fromUtf8(typed), img::Mask::Op::Replace));
            QCOMPARE(QString::fromStdString(d.channels.back().name), QString::fromUtf8(kept));
        }

        // Couleurs NTSC et TSL/TSI
        s->setActiveLayer(0);
        const auto offered = [&](bool ntsc, bool hsb) { return on("filter.video.ntscColors") == ntsc && on("filter.other.hsbHsl") == hsb; };
        QTRY_VERIFY(offered(true, true));
        s->selectChannel(1, false);
        QTRY_VERIFY(offered(false, false));
        s->selectChannel(2, true);
        QTRY_VERIFY(offered(true, true));
        s->selectChannel(3, false);
        QTRY_VERIFY(offered(false, true));
        s->selectChannel(-1, false);
        s->setActiveLayer(rowOf("B"));
        s->addMask(Session::MaskKind::RevealAll);
        s->setEditingMask(true);
        QTRY_VERIFY(offered(true, false));
        s->setUnsaved(false);
    }

    // Série 318 : sous-menu Masque de fusion (PhotoCraft #30512), alerte de Copier et Couper (#29664), cible après un calque de
    // réglage (#28270), grain neuf de Bitmap (#31666)
    void maskMenuAndClipboardRules()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        w.show();
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto submenu = [&]() -> QAction* {
            for (const QAction* top : w.menuBar()->actions())
                if (top->text() == QStringLiteral("Calque"))
                    for (QAction* a : top->menu()->actions())
                        if (a->menu() && a->text() == QStringLiteral("Masque de fusion")) return a;
            return nullptr;
        };
        s->addLayer();
        s->addLayer();
        QVERIFY(submenu());
        QTRY_VERIFY(submenu()->isEnabled());
        s->setLayerSelection({1, 2}, 2);
        QTRY_VERIFY(!submenu()->isEnabled() && w.command(QStringLiteral("layer.layerMask.revealAll"))->isEnabled());
        s->setLayerSelection({2}, 2);
        QTRY_VERIFY(submenu()->isEnabled());
        s->setLayerLocks(2, img::LockAll);
        QTRY_VERIFY(!submenu()->isEnabled());
        s->setLayerLocks(2, 0);
        QTRY_VERIFY(submenu()->isEnabled());

        // Copier et Couper le vide : une alerte, le presse-papiers et le calque restent
        QApplication::clipboard()->setText(QStringLiteral("avant"));
        s->combineSelection(img::Mask::rect(60, 40, {5, 5, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        const int step = s->history().index();
        for (const auto& [id, why] : {std::pair{"edit.copy", "Impossible de copier : la zone sélectionnée est vide."}, {"edit.cut", "Impossible de couper : la zone sélectionnée est vide."}}) {
            QTRY_VERIFY(w.command(QLatin1String(id))->isEnabled());
            w.command(QLatin1String(id))->trigger();
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY2(box, id);
            QCOMPARE(box->text(), QString::fromUtf8(why));
            box->accept();
            QTRY_VERIFY(!QApplication::activeModalWidget());
        }
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("avant"));
        QVERIFY(s->history().index() == step && d.hasSelection());
        d.layer(2).pixels.fillRect({10, 10, 1, 1}, {255, 0, 0, 255});
        w.command(QStringLiteral("edit.copy"))->trigger();
        QVERIFY(!QApplication::activeModalWidget() && QApplication::clipboard()->mimeData()->hasImage());

        // Un calque de réglage prend la cible à la couche alpha ; annuler la lui rend
        s->deselect();
        QVERIFY(s->newChannel(QStringLiteral("Ciel")));
        QVERIFY(s->alphaTarget() == 0 && !d.colorShown[0]);
        const int at = s->newAdjustmentLayer({.kind = img::Adjustment::Kind::Levels}, QStringLiteral("Niveaux 1"), QStringLiteral("Niveaux"));
        QVERIFY(at >= 0 && s->alphaTarget() < 0 && s->editingMask() && d.colorShown[0] && d.colorShown[2] && !d.channels[0].visible);
        s->undo();
        QVERIFY(s->alphaTarget() == 0 && !d.colorShown[0] && d.channels[0].visible);
        s->redo();
        QVERIFY(s->alphaTarget() < 0 && d.colorShown[0]);

        // Bitmap : l'aplat gris prend un autre grain à chaque conversion, le même pour une même graine
        const auto convert = [&](uint32_t seed) {
            setFilterSeedOverride(seed);
            Session* t = w.newDocument(40, 40, true, QColor(128, 128, 128))->session();
            QTimer::singleShot(0, &w, [] { // supprimer les informations de couleur ?
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->defaultButton() ? box->defaultButton()->click() : box->accept();
            });
            w.command(QStringLiteral("image.mode.grayscale"))->trigger();
            QTimer::singleShot(0, &w, [] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    dlg->findChild<QComboBox*>(QStringLiteral("method"))->setCurrentIndex(int(img::BitmapMethod::Diffusion));
                    dlg->accept();
                }
            });
            w.command(QStringLiteral("image.mode.bitmap"))->trigger();
            QImage out = t->render();
            t->setUnsaved(false);
            return out;
        };
        const auto random = qScopeGuard([] { setFilterSeedOverride(std::nullopt); });
        const QImage one = convert(1), two = convert(2), again = convert(1);
        QVERIFY(one != two && one == again);
        s->setUnsaved(false);
    }

    // Série 319 : Baguette magique en Bitmap (PhotoCraft #27202), menus sans séparateur (#30469, #30531), tranches gardées par
    // Aplatir l'image (#30833), titre du Contour d'un sous-tracé (#29331), ordre de Fusionner les couches (#32095)
    void menuSliceAndWandRules()
    {
        MainWindow w;
        w.resize(1100, 760);
        w.show();
        for (const auto& [menu, count] : {std::pair{"Calque/Disposition", 0}, {"Calque/Masque de fusion", 2}}) {
            const QStringList path = QString::fromUtf8(menu).split('/');
            QMenu* found = nullptr;
            for (const QAction* top : w.menuBar()->actions())
                if (top->text() == path[0])
                    for (QAction* a : top->menu()->actions())
                        if (a->menu() && a->text() == path[1]) found = a->menu();
            QVERIFY2(found, menu);
            const QList<QAction*> rows = found->actions();
            QCOMPARE(int(std::ranges::count_if(rows, [](const QAction* a) { return a->isSeparator(); })), count);
        }
        {
            // Aplatir : la tranche du calque affiché devient libre, celle du calque d'un groupe masqué part
            CanvasWidget* canvas = w.newDocument(60, 40, true);
            Session* s = canvas->session();
            img::Document& d = s->doc();
            for (const int x : {5, 30}) {
                s->addLayer();
                d.activeLayer()->pixels.fillRect({x, 10, 8, 8}, {255, 0, 0, 255});
                s->commit(QStringLiteral("Peinture"));
                QVERIFY(s->layerBasedSlice() != 0);
            }
            QCOMPARE(d.slices.size(), size_t(2));
            s->setLayerVisible(d.active(), false);
            s->flatten();
            QCOMPARE(d.slices.size(), size_t(1));
            QVERIFY(d.slices[0].origin == img::Slice::Origin::User && d.slices[0].rect == (img::Rect{5, 10, 8, 8}) && d.slices[0].layerUid == 0);
            s->undo();
            QVERIFY(d.slices.size() == 2 && d.slices[0].origin == img::Slice::Origin::Layer);
            s->setUnsaved(false);
        }
        {
            // Baguette en Bitmap : dans la sélection comme hors de l'image, l'alerte seule
            img::Document doc(60, 40);
            doc.color.format = {img::ColorMode::Bitmap, img::SampleType::U8};
            doc.addLayer("Fond");
            CanvasWidget* canvas = w.addDocument(std::move(doc), {});
            QTRY_VERIFY(canvas->width() > 100);
            Session* s = canvas->session();
            s->combineSelection(img::Mask::rect(60, 40, {5, 5, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
            const int step = s->history().index();
            w.setTool(Tool::MagicWand);
            int alerts = 0;
            connect(canvas, &CanvasWidget::refused, canvas, [&] { ++alerts; });
            for (const QPointF at : {QPointF(10, 10), QPointF(40, 30), QPointF(-4, 10)}) {
                QTimer::singleShot(0, &w, [] {
                    if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
                });
                QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc(at).toPoint());
                QTRY_VERIFY(!QApplication::activeModalWidget());
            }
            QCOMPARE(alerts, 3);
            QVERIFY(s->doc().hasSelection() && s->history().index() == step);
            s->setUnsaved(false);
        }
        {
            // Fusionner les couches : l'ordre d'ouverture, quel que soit le document actif
            CanvasWidget* first = nullptr;
            CanvasWidget* last = nullptr;
            for (const char* name : {"a", "b", "c"}) {
                img::Document doc(33, 21);
                doc.color.format = {img::ColorMode::Grayscale, img::SampleType::U8};
                doc.addLayer("Fond");
                doc.layer(0).background = true; // à plat (PhotoCraft #32099)
                last = w.addDocument(std::move(doc), {});
                last->session()->setUntitledName(QString::fromUtf8(name));
                if (!first) first = last;
            }
            QCOMPARE(w.currentSession(), last->session());
            QStringList offered;
            QList<int> picked;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto closed = qScopeGuard([dlg] { dlg->reject(); });
                for (int k = 1; k <= 3; ++k) {
                    auto* box = dlg->findChild<QComboBox*>(QStringLiteral("mergeChannel%1").arg(k));
                    QVERIFY(box);
                    picked << box->currentIndex();
                    if (k == 1)
                        for (int i = 0; i < box->count(); ++i) offered << box->itemText(i);
                }
            });
            auto* panel = qobject_cast<ChannelsPanel*>(w.panel(QStringLiteral("channels")));
            QVERIFY(panel);
            emit panel->mergeRequested();
            QCOMPARE(offered, (QStringList{"a", "b", "c"}));
            QCOMPARE(picked, (QList<int>{0, 1, 2}));
        }
        for (const bool one : {false, true}) {
            QString title;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                title = dlg->windowTitle();
                dlg->reject();
            });
            QVERIFY(!askPathStroke(&w, {}, one));
            QCOMPARE(title, one ? QStringLiteral("Contour du sous-tracé") : QStringLiteral("Contour du tracé"));
        }
        {
            // Format d'épreuve : le point noir grisé et décoché en colorimétrie absolue, son choix rendu ensuite (PhotoCraft #27942)
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto closed = qScopeGuard([dlg] { dlg->reject(); });
                auto* intent = dlg->findChild<QComboBox*>(QStringLiteral("intent"));
                auto* bpc = dlg->findChild<QCheckBox*>(QStringLiteral("blackPoint"));
                QVERIFY(intent && bpc && !bpc->isEnabled() && !bpc->isChecked());
                intent->setCurrentIndex(0);
                QVERIFY(bpc->isEnabled() && bpc->isChecked());
                intent->setCurrentIndex(3);
                QVERIFY(!bpc->isEnabled() && !bpc->isChecked());
            });
            img::ProofSetup setup;
            setup.intent = img::RenderingIntent::AbsoluteColorimetric;
            setup.blackPoint = true;
            QVERIFY(!colorui::askProofSetup(&w, setup));
        }
        for (CanvasWidget* c : w.findChildren<CanvasWidget*>()) c->session()->setUnsaved(false);
    }

    // Série 319 : Entrée avec la Plume de courbure (PhotoCraft #33412), clic glissé de l'outil Cadre (#33942)
    void curvatureEnterAndFrameSlip()
    {
        MainWindow w;
        w.resize(1100, 760);
        w.show();
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        Session* s = canvas->session();
        QTRY_VERIFY(canvas->width() > 100);
        canvas->zoomActual();
        canvas->centerOn({150, 100});
        canvas->setFocus();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        w.setTool(Tool::CurvaturePen);
        w.tools().penShape = false;
        for (const QPointF p : {QPointF(30, 120), QPointF(90, 40), QPointF(150, 120)}) QTest::mouseClick(canvas, Qt::LeftButton, {}, at(p.x(), p.y()));
        QCOMPARE(s->paths().size(), size_t(1));
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(s->activePath() < 0 && s->paths().size() == 1);
        for (const QPointF p : {QPointF(200, 30), QPointF(260, 60)}) QTest::mouseClick(canvas, Qt::LeftButton, {}, at(p.x(), p.y())); // il remplace l'ancien
        QCOMPARE(s->paths().size(), size_t(1));
        QCOMPARE(s->paths()[0].path.subpaths.size(), size_t(1));
        QCOMPARE(s->paths()[0].path.subpaths[0].knots.size(), size_t(2));
        canvas->endPath();
        w.setTool(Tool::Frame);
        const int layers = s->doc().layerCount(), step = s->history().index();
        const auto drag = [&](int by) {
            const QPoint from = at(60, 60);
            QTest::mousePress(canvas, Qt::LeftButton, {}, from);
            for (const int d : {by / 2, by}) {
                const QPoint to = from + QPoint(d, d);
                QMouseEvent move(QEvent::MouseMove, QPointF(to), canvas->mapToGlobal(QPointF(to)), Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, from + QPoint(by, by));
        };
        drag(3);
        QVERIFY(s->doc().layerCount() == layers && s->history().index() == step);
        drag(12);
        QVERIFY(s->doc().layerCount() > layers);
        s->setUnsaved(false);
    }

    // Série 341 : Affichage › Comparer avec l'original (PhotoCraft #28252)
    void compareWithOriginal()
    {
        MainWindow w;
        w.resize(1100, 760);
        w.show();
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        Session* s = canvas->session();
        QTRY_VERIFY(canvas->width() > 200);
        canvas->zoomActual();
        canvas->centerOn({100, 50});
        QAction* compare = w.command(QStringLiteral("view.compareWithOriginal"));
        QVERIFY(compare->isEnabled());
        s->doc().layer(0).pixels.fillRect({0, 0, 200, 100}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Rouge"));
        w.setTool(Tool::Brush);
        compare->trigger();
        QVERIFY(canvas->comparing() && compare->isChecked());
        QCOMPARE(w.tools().tool, Tool::Hand);
        const auto colour = [&](QPointF doc) {
            const QImage shot = canvas->grab().toImage();
            return shot.pixelColor((canvas->fromDoc(doc) * shot.devicePixelRatio()).toPoint());
        };
        QCOMPARE(colour({40, 20}), QColor(Qt::white));
        QCOMPARE(colour({160, 20}), QColor(Qt::red));
        // La ligne se tire et garde sa place à l'écran
        const QPoint line(static_cast<int>(canvas->comparePosition() * canvas->width()), 20), to = canvas->fromDoc({180, 0}).toPoint();
        QTest::mousePress(canvas, Qt::LeftButton, {}, line);
        QMouseEvent move(QEvent::MouseMove, QPointF(to.x(), 20), canvas->mapToGlobal(QPointF(to.x(), 20)), Qt::NoButton, Qt::LeftButton, {});
        QApplication::sendEvent(canvas, &move);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, QPoint(to.x(), 20));
        QCOMPARE(colour({160, 20}), QColor(Qt::white));
        QCOMPARE(colour({195, 20}), QColor(Qt::red));
        // Ce qui retouche attend
        QVERIFY(!w.command(QStringLiteral("image.adjustments.invert"))->isEnabled() && !w.command(QStringLiteral("edit.undo"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("view.zoomIn"))->isEnabled());
        // La barre d'options n'a plus que Zoom, Main et Fermer la comparaison
        auto* options = w.findChild<OptionsBar*>();
        const auto button = [&](const char* name) { return options->findChild<QToolButton*>(QLatin1String(name)); };
        QVERIFY(button("compareZoom")->isVisible() && button("compareHand")->isChecked() && !button("compareZoom")->isChecked());
        button("compareZoom")->click();
        QCOMPARE(w.tools().tool, Tool::Zoom);
        QVERIFY(canvas->comparing() && button("compareZoom")->isChecked() && !button("compareHand")->isChecked());
        button("compareClose")->click();
        QVERIFY(!canvas->comparing() && !button("compareClose")->isVisible());
        QCOMPARE(w.tools().tool, Tool::Brush);
        compare->trigger();
        // Zoom est retenu ; l'original au-dessus d'une ligne de niveau, puis seul (PhotoCraft #28253)
        QVERIFY(button("compareZoom")->isVisible() && button("compareZoom")->isChecked());
        button("compareHand")->click();
        auto* view = options->findChild<QComboBox*>(QStringLiteral("compareView"));
        const auto show = [&](int i) {
            view->setCurrentIndex(i);
            emit view->activated(i);
        };
        QVERIFY(view->isVisible() && view->currentIndex() == 0);
        show(1);
        QVERIFY(colour({160, 20}) == QColor(Qt::white) && colour({40, 80}) == QColor(Qt::red));
        QVERIFY(canvas->compareLineAt({5, canvas->comparePosition() * canvas->height()}));
        show(2);
        QVERIFY(colour({160, 20}) == QColor(Qt::white) && colour({40, 80}) == QColor(Qt::white) && !canvas->compareLineAt({5, canvas->height() / 2.}));
        QCOMPARE(int(CanvasWidget::compareView()), 2);
        show(0);
        // Échap finit et rend l'outil ; aucun état ajouté
        const int states = s->history().count();
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->comparing() && !compare->isChecked());
        QCOMPARE(w.tools().tool, Tool::Brush);
        QCOMPARE(s->history().count(), states);
        QVERIFY(w.command(QStringLiteral("edit.undo"))->isEnabled());
        QCOMPARE(colour({40, 20}), QColor(Qt::red));
        // Un autre outil la finit et reste ; une retouche la finit aussi
        compare->trigger();
        w.setTool(Tool::Rectangle);
        QVERIFY(!canvas->comparing());
        QCOMPARE(w.tools().tool, Tool::Rectangle);
        compare->trigger();
        s->commit(QStringLiteral("Autre"));
        QVERIFY(!canvas->comparing());
        // Un document à plans de travail n'a pas de comparaison
        s->doc().addLayer("Plan");
        s->doc().activeLayer()->group = true;
        s->doc().activeLayer()->artboard = img::Artboard{{0, 0, 50, 50}, img::Artboard::Background::Transparent};
        s->commit(QStringLiteral("Plan"));
        QVERIFY(!compare->isEnabled());
    }

    // L'image d'origine suit le canevas : taille, rotation, recadrage, annulation
    void compareFollowsCanvas()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) {
            const auto [a, b] = img::Homography{*s->doc().fromOpened}.apply(x, y);
            return QPointF(std::round(a * 100) / 100, std::round(b * 100) / 100);
        };
        QCOMPARE(at(20, 30), QPointF(20, 30));
        s->resizeCanvas(QRect(-10, -20, 220, 140), {255, 255, 255, 255});
        QCOMPARE(at(20, 30), QPointF(30, 50));
        s->turn(img::Turn::FlipHorizontal);
        QTRY_COMPARE(at(20, 30), QPointF(190, 50));
        s->resizeImage(440, 280, img::Resample::Bilinear, 0, true, 0);
        QTRY_COMPARE(at(20, 30), QPointF(380, 100));
        s->undo();
        QCOMPARE(at(20, 30), QPointF(190, 50));
        s->undo();
        s->undo();
        QCOMPARE(at(20, 30), QPointF(20, 30));
        QCOMPARE(QSize(s->opened().width(), s->opened().height()), QSize(200, 100));
    }

    // Image › Mode : les profondeurs qu'un mode n'a pas sont grisées (PhotoCraft #25415)
    void depthsByMode()
    {
        MainWindow w;
        w.newDocument(20, 20, true);
        const auto offered = [&](const char* depth) { return w.command(QStringLiteral("image.mode.") + QLatin1String(depth))->isEnabled(); };
        QVERIFY(offered("bits8") && offered("bits16") && offered("bits32"));
        for (const char* mode : {"image.mode.cmyk", "image.mode.lab"}) {
            w.command(QLatin1String(mode))->trigger();
            QTRY_VERIFY(offered("bits8") && offered("bits16") && !offered("bits32"));
        }
        img::IndexedOptions o;
        Session* s = w.currentSession();
        QVERIFY(img::convertMode(s->doc(), img::ColorMode::Rgb, false, "Fond") && img::convertToIndexed(s->doc(), o, "Index", "Fond"));
        s->commit(QStringLiteral("Couleurs indexées"));
        QTRY_VERIFY(offered("bits8") && !offered("bits16") && !offered("bits32"));
    }

    // Affichage › Afficher le calque actif seul (PhotoCraft #9705) : la vue seule change, et suit le calque actif
    void showActiveLayerOnly()
    {
        MainWindow w;
        w.resize(1100, 760);
        w.show();
        CanvasWidget* canvas = w.newDocument(200, 160, true);
        Session* s = canvas->session();
        QTRY_VERIFY(canvas->width() > 100);
        canvas->zoomActual();
        canvas->centerOn({100, 80});
        const uint64_t paper = s->doc().layer(0).uid;
        const auto add = [&](img::Rect r, img::Rgba8 color) {
            s->addLayer();
            img::Layer& l = *s->doc().activeLayer();
            l.pixels.fillRect({r.x - l.x, r.y - l.y, r.w, r.h}, color);
            emit s->pixelsChanged(QRect(0, 0, 200, 160));
            return l.uid;
        };
        const uint64_t red = add({0, 0, 100, 160}, {255, 0, 0, 255});
        const uint64_t blue = add({50, 0, 100, 160}, {0, 0, 255, 255});
        const auto choose = [&](uint64_t uid) {
            for (int i = 0; i < s->doc().layerCount(); ++i)
                if (s->doc().layer(i).uid == uid) s->setLayerSelection({i}, i);
        };
        const auto at = [&](double x, double y) {
            QApplication::processEvents();
            const QImage shot = canvas->grab().toImage();
            return shot.pixelColor((canvas->fromDoc(QPointF(x, y)) * shot.devicePixelRatio()).toPoint()).rgb();
        };
        const QRgb R = qRgb(255, 0, 0), B = qRgb(0, 0, 255), W = qRgb(255, 255, 255);
        QCOMPARE(at(20, 80), R);
        QCOMPARE(at(75, 80), B);
        QCOMPARE(at(180, 80), W);
        const int step = s->history().index();
        QAction* const command = w.command(QStringLiteral("view.showActiveLayerOnly"));
        QVERIFY(command->isEnabled() && !command->isChecked());
        command->trigger();
        QVERIFY(command->isChecked() && s->activeLayerOnly());
        QCOMPARE(at(75, 80), B);
        QVERIFY(at(20, 80) != R);  // le damier
        QVERIFY(qGray(at(180, 80)) > 150);
        // Le Navigateur ne montre que lui aussi, pendant une transformation comme avant
        const auto small = [&](int x, int y) {
            QImage below, above;
            const QImage t = canvas->navigatorThumbnail(200, below, above);
            return t.pixelColor(x * t.width() / 200, y * t.height() / 160);
        };
        QCOMPARE(small(75, 80).rgb(), B);
        QCOMPARE(small(20, 80).alpha(), 0);
        QVERIFY(canvas->beginTransform(CanvasWidget::TransformMode::Free));
        QCOMPARE(small(75, 80).rgb(), B);
        QCOMPARE(small(20, 80).alpha(), 0);
        canvas->cancelTransform();
        // Son panneau se refait au changement de calque actif
        w.command(QStringLiteral("window.panel.navigator"))->trigger();
        auto* navigator = w.findChild<QWidget*>(QStringLiteral("navigatorPreview"));
        QVERIFY(navigator && navigator->isVisible());
        const auto inPanel = [&] {
            const QImage shot = navigator->grab().toImage();
            int red = 0;
            for (int y = 0; y < shot.height(); ++y)
                for (int x = 0; x < shot.width(); ++x) red += shot.pixelColor(x, y).rgb() == R;
            return red > 100;
        };
        QVERIFY(!inPanel());
        choose(red);
        QTRY_VERIFY(inPanel());
        QCOMPARE(small(75, 80).rgb(), R);
        w.command(QStringLiteral("window.panel.navigator"))->trigger();
        QCOMPARE(at(75, 80), R);
        QVERIFY(at(130, 80) != B);
        choose(paper);
        QCOMPARE(at(75, 80), W);
        // Un calque écrêté garde sa base, et rien d'autre
        choose(blue);
        s->doc().activeLayer()->clipped = true;
        emit s->pixelsChanged(QRect(0, 0, 200, 160));
        QCOMPARE(at(75, 80), B);
        QCOMPARE(at(20, 80), R);
        QVERIFY(at(130, 80) != B);
        // Ni étape, ni calque masqué
        QCOMPARE(s->history().index(), step);
        for (int i = 0; i < s->doc().layerCount(); ++i) QVERIFY(s->doc().layer(i).visible);
        s->doc().activeLayer()->clipped = false;
        command->trigger();
        QVERIFY(!command->isChecked());
        emit s->pixelsChanged(QRect(0, 0, 200, 160));
        QCOMPARE(at(20, 80), R);
        QCOMPARE(at(180, 80), W);

        // Un groupe garde l'état de son contenu ; un calque de groupe garde ses groupes, pas ses voisins ; un calque inconnu reste
        img::Document d(8, 8);
        std::vector<uint64_t> ids;
        while (d.layerCount() < 5) d.addLayer("c");
        d.groupLayers(1, 2, "g");
        for (int i = 0; i < d.layerCount(); ++i) ids.push_back(d.layer(i).uid);
        const auto shown = [&](uint64_t active) {
            img::Document copy = d;
            copy.hideBeside(active, d);
            std::vector<int> out;
            for (int i = 0; i < copy.layerCount(); ++i)
                if (copy.shown(i)) out.push_back(i);
            return out;
        };
        QCOMPARE(shown(ids[1]), (std::vector<int>{1, 3}));
        QCOMPARE(shown(ids[3]), (std::vector<int>{1, 2, 3}));
        QCOMPARE(shown(ids[4]), (std::vector<int>{4}));
        img::Document preview = d;
        preview.setActive(preview.layerCount() - 1); // hors du groupe
        preview.addLayer("aperçu");
        const uint64_t extra = preview.activeLayer()->uid;
        preview.hideBeside(ids[0], d);
        for (int i = 0; i < preview.layerCount(); ++i) QCOMPARE(preview.shown(i), preview.layer(i).uid == ids[0] || preview.layer(i).uid == extra);
    }

    // Série 340 : l'Ellipse en mode Tracé encadre la dernière ellipse du tracé de travail (PhotoCraft #34025)
    void workEllipseBox()
    {
        MainWindow w;
        w.resize(1100, 760);
        w.show();
        CanvasWidget* canvas = w.newDocument(200, 160, true);
        Session* s = canvas->session();
        QTRY_VERIFY(canvas->width() > 100);
        canvas->zoomActual();
        canvas->centerOn({100, 80});
        w.command(QStringLiteral("view.snap"))->setChecked(false);
        const auto at = [&](QPointF p) { return canvas->fromDoc(p).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(a));
            for (const QPointF q : {(a + b) / 2, b}) {
                QMouseEvent move(QEvent::MouseMove, at(q), canvas->mapToGlobal(at(q)), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(b));
        };
        const auto path = [&] { return s->paths().front().path; };
        const auto box = [&](size_t i) {
            const auto [x0, y0, x1, y1] = *img::Path{{path().subpaths[i]}}.controlBounds();
            return QRectF(QPointF(x0, y0), QPointF(x1, y1)).toRect();
        };
        w.setTool(Tool::EllipseShape);
        w.tools().shape.mode = ToolState::ShapeMode::Path;
        drag({20, 20}, {50, 50});
        drag({80, 40}, {120, 80});
        QCOMPARE(path().subpaths.size(), size_t(2));
        const QRect first = box(0);
        QCOMPARE(box(1), QRectF(80, 40, 40, 40).toRect());
        // Le coin suit le pointeur ; un seul état, et l'autre ellipse ne bouge pas
        const int step = s->history().index();
        drag({120, 80}, {160, 100});
        QCOMPARE(path().subpaths.size(), size_t(2));
        QCOMPARE(box(1), QRectF(80, 40, 80, 60).toRect());
        QCOMPARE(box(0), first);
        QCOMPARE(s->history().index(), step + 1);
        QCOMPARE(QString::fromStdString(s->history().label(step + 1)), QStringLiteral("Transformer le tracé"));
        // Un côté n'étire que son axe, et le cadre revient après une annulation
        drag({160, 70}, {140, 70});
        QCOMPARE(box(1), QRectF(80, 40, 60, 60).toRect());
        s->undo();
        s->undo();
        QCOMPARE(box(1), QRectF(80, 40, 40, 40).toRect());
        drag({80, 40}, {60, 30});
        QCOMPARE(box(1), QRectF(60, 30, 60, 50).toRect());
        // Une autre forme n'a pas de cadre : le glisser en dessine une
        w.setTool(Tool::Rectangle);
        drag({120, 80}, {150, 110});
        QCOMPARE(path().subpaths.size(), size_t(3));
        w.setTool(Tool::EllipseShape);
        drag({150, 110}, {170, 130}); // le dernier composant est un rectangle
        QCOMPARE(path().subpaths.size(), size_t(4));
    }

    // Maj garde un segment tiré sur l'axe ou la diagonale, qu'elle soit enfoncée à l'appui ou en route (PhotoCraft #33465)
    void shiftDragsSegmentOnAxis()
    {
        MainWindow w;
        w.resize(1200, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        for (const Tool tool : {Tool::DeleteAnchorPoint, Tool::DirectSelection})
            for (const auto& [press, to, moved] : {std::tuple{Qt::KeyboardModifiers(Qt::ShiftModifier), QPointF(230, 207), QPointF(30, 0)},
                                                  std::tuple{Qt::KeyboardModifiers(Qt::NoModifier), QPointF(205, 240), QPointF(0, 40)},
                                                  std::tuple{Qt::KeyboardModifiers(Qt::NoModifier), QPointF(230, 225), QPointF(25, 25)}}) {
                w.setTool(Tool::Move);
                s->newPath(QStringLiteral("Tracé"));
                const int at = int(s->paths().size()) - 1;
                s->pathAt(at)->subpaths = {img::Subpath{.closed = true, .knots = {img::Knot::corner(100, 100), img::Knot::corner(300, 100), img::Knot::corner(300, 200), img::Knot::corner(100, 200)}}};
                s->pathEdited(QStringLiteral("Tracé"));
                s->setActivePath(at);
                w.setTool(tool);
                const int before = s->history().index();
                const auto screen = [&](QPointF p) { return canvas->fromDoc(p).toPoint(); };
                QTest::mousePress(canvas, Qt::LeftButton, press, screen({200, 200}));
                for (const QPointF p : {QPointF(200, 200) + (to - QPointF(200, 200)) / 2, to}) {
                    QMouseEvent move(QEvent::MouseMove, screen(p), canvas->mapToGlobal(screen(p)), Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
                    QApplication::sendEvent(canvas, &move);
                }
                QTest::mouseRelease(canvas, Qt::LeftButton, Qt::ShiftModifier, screen(to));
                const auto& k = s->paths()[size_t(at)].path.subpaths.at(0).knots;
                QCOMPARE(k.size(), size_t(4));
                const QPointF got(k[2].anchor.x - 300, k[2].anchor.y - 200), other(k[3].anchor.x - 100, k[3].anchor.y - 200);
                const QString why = QStringLiteral("%1 : %2, %3").arg(int(tool)).arg(got.x()).arg(got.y());
                QVERIFY2(std::hypot(got.x() - moved.x(), got.y() - moved.y()) < 1.5 && std::hypot(got.x() - other.x(), got.y() - other.y()) < 1e-6, qPrintable(why));
                QVERIFY2(moved.x() != 0 || got.x() == 0, qPrintable(why));
                QVERIFY2(moved.y() != 0 || got.y() == 0, qPrintable(why));
                QCOMPARE(s->history().index(), before + 1);
            }
        s->setUnsaved(false);
    }

    // Tout sélectionner et copier avec un masque ciblé : lui en entier, qui se colle dans un autre masque ; une couche, sans sélection
    // aussi (PhotoCraft #2928). Sans sélection, un masque ciblé laisse copier le calque (#22344)
    void copyWholeMask()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
        Session* s = w.newDocument(60, 40, true)->session();
        s->addLayer();
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        s->doc().activeLayer()->mask->pixels.fillRect({10, 10, 20, 15}, {64, 64, 64, 255});
        s->setEditingMask(true);
        s->commit(QStringLiteral("Masque"));
        QVERIFY(w.command(QStringLiteral("edit.copy"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("edit.cut"))->isEnabled() && !w.command(QStringLiteral("edit.copyMerged"))->isEnabled());
        run("select.all");
        const int states = s->history().index();
        run("edit.copy");
        QCOMPARE(s->history().index(), states);
        run("select.deselect");
        const QImage copied = QApplication::clipboard()->image();
        QCOMPARE(copied.size(), QSize(60, 40)); // le blanc de départ compris
        QCOMPARE(copied.pixelColor(0, 0), QColor(Qt::white));
        QCOMPARE(copied.pixelColor(15, 15), QColor(64, 64, 64));
        // Dans le masque d'un autre calque
        s->addLayer();
        QVERIFY(s->addMask(Session::MaskKind::HideAll));
        s->setEditingMask(true);
        run("edit.paste");
        const auto& mask = *s->doc().activeLayer()->mask;
        QCOMPARE(int(mask.pixels.pixel(0 - mask.x, 0 - mask.y).r), 255);
        QCOMPARE(int(mask.pixels.pixel(15 - mask.x, 15 - mask.y).r), 64);
        // Une couche de couleur seule
        s->setActiveLayer(0);
        s->setEditingMask(false);
        s->doc().activeLayer()->pixels.fillRect({0, 0, 30, 40}, {200, 10, 20, 255});
        s->commit(QStringLiteral("Rouge"));
        s->selectChannel(0, false);
        QVERIFY(w.command(QStringLiteral("edit.copy"))->isEnabled());
        run("edit.copy");
        const QImage red = QApplication::clipboard()->image();
        QCOMPARE(red.size(), QSize(60, 40));
        QCOMPARE(red.pixelColor(5, 5), QColor(200, 200, 200));
        QCOMPARE(red.pixelColor(50, 5), QColor(Qt::white));
        s->setUnsaved(false);
    }

    // L'élan de la Main : une vue lâchée en mouvement continue de glisser, ralentit et s'arrête (PhotoCraft #32944, #32982, #32983)
    void handFlickGlides()
    {
        {   // La loi du mouvement, sans horloge : 1 000 points par seconde, freinés en 0,18 s
            FlickPan pan;
            pan.press(0);
            for (int k = 1; k <= 5; ++k) pan.drag(k * 0.01, {10, 0});
            QVERIFY(pan.release(0.05) && pan.gliding());
            double x = 0, now = 0.05;
            while (const auto step = pan.advance(now += 0.016)) x += step->x();
            QVERIFY2(std::abs(x - 1000 * 0.18) < 5, qPrintable(QString::number(x)));
            pan.press(2);
            pan.drag(2.01, {10, 0});
            QVERIFY(!pan.release(2.2)); // arrêtée avant d'être lâchée
            pan.press(3);
            pan.drag(3.05, {5, 0});
            QVERIFY(!pan.release(3.05)); // trop lente
        }
        MainWindow w;
        w.resize(1200, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(3000, 2000, true);
        QTRY_VERIFY(canvas->width() > 100);
        canvas->zoomActual();
        w.setTool(Tool::Hand);
        const auto flick = [&](Qt::KeyboardModifiers mods = {}) {
            canvas->centerOn({1500, 1000});
            QPoint at = canvas->rect().center() + QPoint(100, 0);
            QTest::mousePress(canvas, Qt::LeftButton, mods, at);
            for (int k = 0; k < 5; ++k) {
                QTest::qWait(10);
                at -= QPoint(20, 0);
                QMouseEvent move(QEvent::MouseMove, QPointF(at), canvas->mapToGlobal(QPointF(at)), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at);
            return canvas->fromDoc({0, 0}).x();
        };
        const auto left = [&] { return canvas->fromDoc({0, 0}).x(); };
        double from = flick();
        QTRY_VERIFY(left() < from - 20);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->rect().center()); // un appui l'arrête
        double held = left();
        QTest::qWait(80);
        QCOMPARE(left(), held);
        from = flick();
        QTRY_VERIFY(left() < from - 20);
        canvas->centerOn({1500, 1000}); // une vue placée autrement aussi
        held = left();
        QTest::qWait(80);
        QCOMPARE(left(), held);
        for (const int k : {0, 1, 2}) { // Maj, toutes les fenêtres, préférence décochée
            w.tools().handScrollAll = k == 1;
            w.tools().flickPanning = k != 2;
            from = flick(k == 0 ? Qt::ShiftModifier : Qt::NoModifier);
            QTest::qWait(80);
            QCOMPARE(left(), from);
        }
        w.tools().handScrollAll = false;
        canvas->session()->setUnsaved(false);
    }

    // Largeurs fractionnaires du menu de Caractère : cochée dès qu'un des calques de texte choisis l'a (PhotoCraft #29630)
    void fractionalWidthsOfSelectedTexts()
    {
        for (const bool first : {false, true})
            for (const bool second : {false, true}) {
                ToolState tools;
                img::TextContent a = ToolState::startText(), b = a;
                a.text = b.text = "Texte";
                a.fractionalWidths = first;
                b.fractionalWidths = second;
                tools.showText(a, 0, a.text.size(), 1, {&b});
                QCOMPARE(tools.text.fractionalWidths, first || second);
                tools.showText(a, 0, a.text.size(), 1);
                QCOMPARE(tools.text.fractionalWidths, first);
            }
    }

    // « Calques actifs » : un clic de Sélection de tracé sur la forme d'un autre calque garde le calque actif et désélectionne son
    // tracé, jusqu'à un clic sur sa forme, un autre outil ou une modification (PhotoCraft #27735)
    void otherShapeClickDeselectsPath()
    {
        MainWindow w;
        w.resize(1200, 900);
        w.show();
        CanvasWidget* canvas = w.newDocument(400, 200, true);
        Session* s = canvas->session();
        QTRY_VERIFY(canvas->width() > 100);
        for (const double x : {30., 230.})
            s->newShapeLayer({{img::Subpath{.closed = true, .knots = {img::Knot::corner(x, 50), img::Knot::corner(x + 100, 50), img::Knot::corner(x + 100, 150), img::Knot::corner(x, 150)}}}},
                             {32, 80, 192, 255}, QStringLiteral("Forme"));
        const int active = s->doc().active(), states = s->history().index();
        w.setTool(Tool::PathSelection);
        w.tools().pathAllLayers = false;
        const auto click = [&](double x, Qt::KeyboardModifiers mods = {}) { QTest::mouseClick(canvas, Qt::LeftButton, mods, canvas->fromDoc({x, 100}).toPoint()); };
        const auto row = [&](const QString& label) {
            for (const auto& item : w.canvasContextItems({280, 100}))
                if (item.label == label) return item.enabled ? 1 : 0;
            return -1;
        };
        const QString selection = QStringLiteral("Créer une sélection…"), fill = QStringLiteral("Copier le remplissage");
        click(280);
        QVERIFY(!canvas->awayShape());
        const QImage shown = canvas->grab().toImage();
        QCOMPARE(row(selection), 1);
        click(80, Qt::ShiftModifier);
        QVERIFY(!canvas->awayShape());
        click(280);
        click(80);
        QVERIFY(canvas->awayShape());
        QVERIFY(s->doc().active() == active && s->history().index() == states);
        QVERIFY(canvas->grab().toImage() != shown);
        QCOMPARE(row(selection), 0);
        QCOMPARE(row(QStringLiteral("Supprimer le tracé")), 0);
        QCOMPARE(row(QStringLiteral("Transformation manuelle")), 0);
        QCOMPARE(row(fill), 1);
        click(280); // sa propre forme
        QVERIFY(!canvas->awayShape());
        QCOMPARE(row(selection), 1);
        click(80);
        QVERIFY(canvas->awayShape());
        w.setTool(Tool::Move);
        w.setTool(Tool::PathSelection);
        QVERIFY(!canvas->awayShape());
        click(80);
        QVERIFY(canvas->awayShape());
        s->setLayerOpacity(active, 50);
        s->commit(QStringLiteral("Opacité"));
        QVERIFY(!canvas->awayShape());
        s->setUnsaved(false);
    }

    // Série 320 : une forme dans la couche alpha ou le mode Masque (PhotoCraft #33437), les points choisis avec Suppression de
    // point (#33464), Renommer le calque montre son panneau (#28438)
    void shapeIntoChannelAndRename()
    {
        MainWindow w;
        w.resize(1100, 760);
        w.show();
        CanvasWidget* canvas = w.newDocument(200, 120, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        QTRY_VERIFY(canvas->width() > 100);
        canvas->zoomActual();
        canvas->centerOn({100, 60});
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(a.x(), a.y()));
            for (const QPointF q : {(a + b) / 2, b}) {
                const QPointF to = at(q.x(), q.y());
                QMouseEvent move(QEvent::MouseMove, to, canvas->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(b.x(), b.y()));
        };
        w.setTool(Tool::EllipseShape);
        w.tools().shape.mode = ToolState::ShapeMode::Shape;
        w.tools().foreground = Qt::white;
        QVERIFY(s->newChannel(QStringLiteral("Ciel")));
        QCOMPARE(s->alphaTarget(), 0);
        const int layers = d.layerCount(), step = s->history().index(), before = d.channels[0].plane.value(60, 60);
        QCOMPARE(before, 0);
        drag({20, 20}, {100, 100});
        QCOMPARE(d.layerCount(), layers);
        QCOMPARE(s->history().index(), step + 1);
        QCOMPARE(QString::fromStdString(s->history().label(step + 1)), toolName(Tool::EllipseShape));
        QVERIFY(d.channels[0].plane.value(60, 60) == 255 && d.channels[0].plane.value(22, 22) == 0);
        s->undo();
        QCOMPARE(int(d.channels[0].plane.value(60, 60)), 0);
        // La barre d'options montre Pixels, Forme grisé ; le réglage reste Forme
        const auto shown = [&]() -> QComboBox* {
            for (QComboBox* c : w.findChildren<QComboBox*>(QStringLiteral("shapeMode")))
                if (c->isVisible()) return c;
            return nullptr;
        };
        QTRY_VERIFY(shown() && shown()->currentIndex() == 2);
        QComboBox* mode = shown(); // un outil n'a qu'une page
        QVERIFY(!qobject_cast<QStandardItemModel*>(mode->model())->item(0)->isEnabled());
        mode->setCurrentIndex(1);
        QCOMPARE(w.tools().shape.mode, ToolState::ShapeMode::Path);
        mode->setCurrentIndex(2);
        QCOMPARE(w.tools().shape.mode, ToolState::ShapeMode::Shape);
        // De retour sur l'image, la forme refait un calque
        s->selectChannel(-1, false);
        QTRY_COMPARE(mode->currentIndex(), 0);
        QVERIFY(qobject_cast<QStandardItemModel*>(mode->model())->item(0)->isEnabled());
        drag({20, 20}, {100, 100});
        QCOMPARE(d.layerCount(), layers + 1);

        // Clic droit de l'Ellipse, sans tracé : aussi sur un groupe (PhotoCraft #34022)
        s->addLayer();
        QVERIFY(s->groupSelected(QStringLiteral("Groupe 1")));
        QVERIFY(d.activeLayer()->group);
        QVERIFY(!w.canvasContextItems({60, 60}).empty());

        // Suppression de point : Ctrl+T vise les points choisis seuls
        const int path = s->newPath(QStringLiteral("Tracé 1"));
        *s->pathAt(path) = img::rectShape(20, 20, 60, 40);
        s->setActivePath(path);
        w.setTool(Tool::DeleteAnchorPoint);
        QVERIFY(!canvas->pathTransformTarget());
        w.setTool(Tool::DirectSelection);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 20));
        QCOMPARE(canvas->pathTransformKnots().size(), size_t(1));
        w.setTool(Tool::DeleteAnchorPoint);
        QVERIFY(canvas->pathTransformTarget());
        QCOMPARE(canvas->pathTransformKnots().size(), size_t(1));

        // Renommer : le panneau Calques passe devant l'onglet qui le cachait
        w.showPanel(QStringLiteral("layers"));
        const QPointer dock = w.findChild<ads::CDockWidget*>(QStringLiteral("layers"));
        QVERIFY(dock && dock->isCurrentTab());
        w.showPanel(QStringLiteral("channels"));
        QTRY_VERIFY(!dock->isCurrentTab());
        w.command(QStringLiteral("layer.renameLayer"))->trigger();
        QTRY_VERIFY(dock->isCurrentTab());
        s->setUnsaved(false);
    }

    // Antipoussière : une poussière à peine sélectionnée part entièrement (PhotoCraft #29533)
    void dustUnderSoftSelection()
    {
        MainWindow w;
        Session* s = w.newDocument(40, 30, true)->session();
        QVERIFY(s->applyFilterNow(
            [](img::Plane& p, const img::FilterArea&, const img::Mask&) {
                p.pixels.fillRect({0, 0, 40, 30}, {200, 200, 200, 255});
                p.pixels.fillRect({10, 10, 1, 1}, {0, 0, 0, 255});
                return img::Rect{0, 0, 40, 30};
            },
            QStringLiteral("Poussière")));
        const std::vector<uint8_t> dose(40 * 30, 60);
        s->selectMask(img::Mask::fromBytes(40, 30, dose.data(), 40), QStringLiteral("Contour progressif"));
        QCOMPARE(s->render().pixelColor(10, 10).red(), 0);
        QTimer::singleShot(0, &w, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->accept();
        });
        w.command(QStringLiteral("filter.noise.dustAndScratches"))->trigger();
        QCOMPARE(s->render().pixelColor(10, 10).red(), 200);
        s->setUnsaved(false);
    }

    // Coller les attributs de texte : ceux du premier paragraphe copié vont aux paragraphes touchés (PhotoCraft #28246)
    void pastedParagraphAttributes()
    {
        MainWindow w;
        w.resize(1100, 760);
        w.show();
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        Session* s = canvas->session();
        img::TextContent content = ToolState::startText();
        content.text = "un\ndeux\ntrois";
        content.size = 20;
        content.m[4] = 40, content.m[5] = 60;
        content.restyleParagraphs(0, 1, [](img::ParaStyle& p) {
            p.align = img::TextContent::Align::Center;
            p.indentLeft = 7, p.spaceAfter = 5;
            p.hyphenate = !p.hyphenate;
        });
        const img::ParaStyle first = content.paraAt(0), plain = content.paraAt(1);
        QVERIFY(!(first == plain));
        const int layer = s->newTextLayer(content);
        QVERIFY(canvas->editTextLayer(layer));
        canvas->setTextCaret(0);
        QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
        canvas->copyText(false);
        // Au point d'insertion : son seul paragraphe
        canvas->setTextCaret(5);
        canvas->pasteTextAttributes();
        QVERIFY(canvas->editedContent()->paraAt(1) == first);
        QVERIFY(canvas->editedContent()->paraAt(2) == plain);
        // Une sélection : tous ceux qu'elle touche
        canvas->selectAllText();
        canvas->pasteTextAttributes();
        QVERIFY(canvas->editedContent()->paraAt(2) == first);
        canvas->cancelText();
        s->setUnsaved(false);
    }

    // Série 321 : corps et attributs collés au point d'insertion (PhotoCraft #34075, #28247), texte tout verrouillé (#32315,
    // #32345, #32350), taille donnée à plusieurs plans de travail (#33254)
    void typingStyleAndLockedText()
    {
        MainWindow w;
        w.resize(1100, 760);
        w.show();
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        QTRY_VERIFY(canvas->width() > 100);
        img::TextContent content = ToolState::startText();
        content.text = "abcd";
        content.size = 20;
        content.m[4] = 40, content.m[5] = 100;
        const int layer = s->newTextLayer(content);
        QVERIFY(layer >= 0);
        QVERIFY(canvas->editTextLayer(layer));
        canvas->setTextCaret(4);
        w.tools().text.size = 40;
        canvas->applyTextOptions();
        QCOMPARE(canvas->editedContent()->styleAt(0).size, 20.f);
        QTest::keyClicks(canvas, QStringLiteral("e"));
        QCOMPARE(canvas->editedContent()->styleAt(0).size, 20.f);
        QCOMPARE(canvas->editedContent()->styleAt(4).size, 40.f);
        // Les attributs du « e », pour ce qui se tape au début
        canvas->setTextCaret(4);
        QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
        canvas->copyText(false);
        canvas->setTextCaret(1);
        const img::TextContent before = *canvas->editedContent();
        canvas->pasteTextAttributes();
        QVERIFY(*canvas->editedContent() == before);
        QTest::keyClicks(canvas, QStringLiteral("z"));
        QCOMPARE(canvas->editedText(), QStringLiteral("azbcde"));
        QCOMPARE(canvas->editedContent()->styleAt(1).size, 40.f);
        QCOMPARE(canvas->editedContent()->styleAt(2).size, 20.f);
        // Edition › Collage spécial, pendant la saisie seulement (PhotoCraft #29697)
        auto* attributes = w.command(QStringLiteral("type.pasteTextAttributes"));
        QTRY_VERIFY(attributes->isEnabled());
        canvas->setTextCaret(2);
        QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
        attributes->trigger();
        QVERIFY(canvas->isEditingText());
        QCOMPARE(canvas->editedContent()->styleAt(2).size, 40.f);
        canvas->commitText();
        QTRY_VERIFY(!attributes->isEnabled());

        // Réinitialiser les caractères sans texte choisi : le prochain texte (PhotoCraft #32336)
        {
            s->setActiveLayer(0);
            auto* characters = qobject_cast<CharacterPanel*>(w.panel(QStringLiteral("character")));
            QVERIFY(characters);
            auto& next = w.tools().textDefault;
            next.size = 33, next.tracking = 120, next.styles = img::CharStyle::Underline, next.language = "de-DE";
            next.align = img::TextContent::Align::Right;
            const int state = s->history().index();
            QMenu menu;
            characters->fillMenu(menu);
            QAction* reset = menu.actions().last();
            QCOMPARE(reset->text(), QStringLiteral("Réinitialiser les caractères"));
            QVERIFY(reset->isEnabled());
            reset->trigger();
            QVERIFY(next.size == 33 && next.tracking == 0 && next.styles == 0 && next.language == "de-DE");
            QVERIFY(next.align == img::TextContent::Align::Right);
            QCOMPARE(s->history().index(), state);
            s->setActiveLayer(layer);
        }

        auto* turn = w.command(QStringLiteral("type.orientation.vertical"));
        auto* sharp = w.command(QStringLiteral("type.antiAlias.sharp"));
        auto* set = w.command(QStringLiteral("type.openType.numerals.oldstyle"));
        QVERIFY(turn && sharp && set);
        s->setLayerSelection({layer}, layer);
        QTRY_VERIFY(turn->isEnabled() && sharp->isEnabled());
        s->setLayerLocks(layer, img::LockAll);
        QTRY_VERIFY(!turn->isEnabled() && sharp->isEnabled());
        const int step = s->history().index();
        const img::TextContent kept = *d.layer(layer).text;
        int alerts = 0;
        connect(canvas, &CanvasWidget::refused, canvas, [&](const QString& why) { alerts += why.contains(QStringLiteral("outil Texte")); });
        for (QAction* a : {sharp, set}) {
            if (!a->isEnabled()) continue;
            QTimer::singleShot(0, &w, [] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
            });
            a->trigger();
            QTRY_VERIFY(!QApplication::activeModalWidget());
        }
        QVERIFY(alerts >= 1);
        QVERIFY(s->history().index() == step && *d.layer(layer).text == kept);
        s->setLayerLocks(layer, 0);

        const int first = s->makeArtboard(QRect(0, 0, 100, 80), QStringLiteral("Plan 1"), {});
        QVERIFY(first >= 0);
        const uint64_t one = d.layer(first).uid;
        const int second = s->makeArtboard(QRect(150, 0, 120, 90), QStringLiteral("Plan 2"), {});
        QVERIFY(second >= 0);
        const uint64_t two = d.layer(second).uid;
        const auto at = [&](uint64_t uid) {
            for (int i = 0; i < d.layerCount(); ++i)
                if (d.layer(i).uid == uid) return i;
            return -1;
        };
        s->setLayerSelection({at(one), at(two)}, at(two));
        QCOMPARE(s->selectedArtboards().size(), size_t(2));
        const int boards = s->history().index();
        s->setArtboardSizes(140, std::nullopt);
        QCOMPARE(s->history().index(), boards + 1);
        QVERIFY(d.layer(at(one)).artboard->rect.w == 140 && d.layer(at(two)).artboard->rect.w == 140);
        QVERIFY(d.layer(at(one)).artboard->rect.h == 80 && d.layer(at(two)).artboard->rect.h == 90);
        s->undo();
        QVERIFY(d.layer(at(one)).artboard->rect.w == 100 && d.layer(at(two)).artboard->rect.w == 120);
        s->setUnsaved(false);
    }

    // PhotoCraft #30410, #27790, #28919
    void turnsWaitAndContentsKeepTheirFile()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        Session* s = canvas->session();
        s->addLayer();
        s->doc().layer(1).pixels.fillRect({5, 5, 20, 20}, {200, 40, 40, 255});
        s->commit(QStringLiteral("Carré"));
        auto* turn = w.command(QStringLiteral("image.imageRotation.90cw"));
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QTRY_VERIFY(canvas->isTransforming());
        const int step = s->history().index();
        turn->trigger();
        QVERIFY(canvas->isTransforming());
        QCOMPARE(s->doc().width(), 60);
        QCOMPARE(s->history().index(), step);
        canvas->cancelTransform();
        turn->trigger();
        QCOMPARE(s->doc().width(), 40);
        s->undo();

        QVERIFY(img::convertToSmartObject(s->doc()));
        s->commit(QStringLiteral("Convertir"));
        w.command(QStringLiteral("layer.smartObjects.editContents"))->trigger();
        Session* child = w.currentSession();
        QVERIFY(child != s && child->smartParent() == s);
        const QString path = dir.filePath(QStringLiteral("contenu.imagine"));
        child->markSaved(path);
        QVERIFY(child->fill(img::Rgba8{20, 220, 60, 255}, {}, QStringLiteral("Remplir")));
        QVERIFY(child->isModified());
        w.command(QStringLiteral("file.save"))->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(!child->isModified(), 10000);
        QCOMPARE(child->path(), path);
        QVERIFY(QFileInfo(path).size() > 0);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Mettre à jour les objets dynamiques"));

        // Un PNG incorporé le reste tant qu'un PNG garde tout le contenu modifié (PhotoCraft #27006)
        {
            const auto smart = [&] {
                for (int i = 0; i < s->doc().layerCount(); ++i)
                    if (s->doc().layer(i).smart) return i;
                return -1;
            };
            const auto named = [&](const char* name) {
                img::SmartObject sm = *s->doc().layer(smart()).smart;
                sm.fileName = name;
                s->doc().layer(smart()).smart = std::make_shared<const img::SmartObject>(std::move(sm));
            };
            const auto name = [&] { return s->doc().layer(smart()).smart->fileName; };
            child->markSaved({}); // de nouveau sans fichier à lui
            named("photo.png");
            QVERIFY(child->fill(img::Rgba8{220, 20, 60, 255}, {}, QStringLiteral("Remplir")));
            w.command(QStringLiteral("file.save"))->trigger();
            QVERIFY(!child->isModified());
            QCOMPARE(name(), std::string("photo.png"));
            child->addLayer();
            w.command(QStringLiteral("file.save"))->trigger();
            QCOMPARE(name(), std::string("photo.imagine"));
        }

        // Point de fuite : Annuler garde la grille et le Tampon
        w.documentArea()->tabs()->setCurrentIndex(0);
        CanvasWidget* photo = w.newDocument(60, 40, true);
        photo->session()->addLayer();
        for (int pass = 0; pass < 2; ++pass) {
            double grid = -1;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                auto* spin = dlg ? dlg->findChild<QDoubleSpinBox*>(QStringLiteral("vpGridSize")) : nullptr;
                if (spin) grid = spin->value(), spin->setValue(77);
                if (dlg) dlg->reject();
            });
            w.command(QStringLiteral("filter.vanishingPoint"))->trigger();
            if (pass) QCOMPARE(grid, 77.0);
            else QVERIFY(grid > 0);
        }
        for (Session* one : {s, child, photo->session()}) one->setUnsaved(false);
    }

    // PhotoCraft #29258, #29259, #29339, #30491, #28024, #28587, #18157
    void pathRefusalsAndTextShortcuts()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 120, true);
        Session* s = canvas->session();
        const img::Document& d = s->doc();
        s->addLayer();
        s->addLayer();
        auto* panel = qobject_cast<PathsPanel*>(w.panel(QStringLiteral("paths")));
        QVERIFY(panel);
        const auto answered = [&](PathsPanel::Action action) {
            QString said;
            QTimer::singleShot(0, &w, [&] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) said = box->text(), box->accept();
            });
            emit panel->actionRequested(action, false);
            QCoreApplication::processEvents();
            return said;
        };
        const auto draw = [&](std::vector<img::Knot> knots, bool closed) {
            const int i = s->newPath(QStringLiteral("Tracé"));
            s->pathAt(i)->subpaths = {{closed, std::move(knots)}};
            s->setActivePath(i);
        };
        using K = img::Knot;
        draw({K::corner(20, 20), K::corner(80, 20), K::corner(80, 80), K::corner(20, 80)}, true);
        s->setLayerSelection({1, 2}, 2);
        int step = s->history().index();
        QVERIFY(answered(PathsPanel::Action::Fill).contains(QStringLiteral("plusieurs calques")));
        QCOMPARE(s->history().index(), step);
        s->setLayerSelection({2}, 2);
        QVERIFY(answered(PathsPanel::Action::Fill).isEmpty());
        QCOMPARE(s->history().index(), step + 1);
        QVERIFY(s->fillPathRefusal(d.activePath, 0).isEmpty());
        draw({K::corner(20, 20), K::corner(180, 100)}, false);
        step = s->history().index();
        QVERIFY(answered(PathsPanel::Action::Fill).contains(QStringLiteral("aucune surface")));
        draw({K::corner(210, 20), K::corner(260, 20), K::corner(260, 80)}, true);
        step = s->history().index();
        QVERIFY(answered(PathsPanel::Action::Fill).contains(QStringLiteral("hors du document")));
        QCOMPARE(s->history().index(), step);
        QVERIFY(s->fillPathRefusal(d.activePath, 20).isEmpty()); // le contour progressif revient dans l'image

        const auto stroke = [](Tool tool, img::ColorMode mode, img::SampleType sample) { return CanvasWidget::strokePathRefusal(tool, {mode, sample}); };
        using enum img::ColorMode;
        using enum img::SampleType;
        for (const Tool tool : {Tool::SpotHealing, Tool::Dodge, Tool::Burn, Tool::Sponge}) QVERIFY(stroke(tool, Rgb, F32).contains(QStringLiteral("32 bits")));
        for (const Tool tool : {Tool::SpotHealing, Tool::Healing}) QVERIFY(stroke(tool, Bitmap, U8).contains(QStringLiteral("Bitmap")));
        for (const Tool tool : {Tool::Healing, Tool::Brush, Tool::Blur}) QVERIFY(stroke(tool, Rgb, F32).isEmpty());
        QVERIFY(stroke(Tool::Dodge, Rgb, U16).isEmpty() && stroke(Tool::Dodge, Grayscale, F32).isEmpty());

        auto* hidden = w.command(QStringLiteral("layer.delete.hiddenLayers"));
        s->setLayerVisible(1, false);
        QTRY_VERIFY(hidden->isEnabled());
        s->setLayerLocks(1, img::LockAll);
        QTRY_VERIFY(!hidden->isEnabled());
        s->setLayerLocks(1, img::LockPosition);
        QTRY_VERIFY(hidden->isEnabled());

        // La position verrouillée d'un plan de travail ne tient que lui
        img::Document boards(50, 50);
        const int in = boards.addLayer("Dedans");
        const int board = boards.addLayer("Plan");
        boards.layer(board).group = true;
        boards.layer(board).artboard.emplace();
        boards.layer(in).depth = 1;
        boards.layer(board).locks = img::LockPosition | img::LockTransparency;
        boards.refreshGroupLocks();
        QCOMPARE(int(boards.layer(in).groupLocks), int(img::LockTransparency));

        auto* lace = w.command(QStringLiteral("filter.video.deInterlace"));
        s->setActiveLayer(2);
        QTRY_VERIFY(lace->isEnabled());
        CanvasWidget* cmyk = nullptr;
        {
            img::Document c(40, 40);
            c.addLayer("Fond");
            c.layer(0).pixels.fillRect({0, 0, 40, 40}, {90, 60, 30, 255});
            QVERIFY(img::convertToIndexed(c, img::IndexedOptions{}, "Index", "Fond"));
            cmyk = w.addDocument(std::move(c), {});
        }
        QTRY_VERIFY(!lace->isEnabled());
        cmyk->session()->setUnsaved(false);

        // Petites capitales, Exposant et Indice au clavier ; chacun remplace son contraire
        CanvasWidget* page = w.newDocument(200, 120, true);
        img::TextContent content = ToolState::startText();
        content.text = "abc";
        content.m[4] = 30, content.m[5] = 60;
        const int layer = page->session()->newTextLayer(content);
        QVERIFY(layer >= 0 && page->editTextLayer(layer));
        QTest::keyClick(page, Qt::Key_A, Qt::ControlModifier);
        using C = img::CharStyle;
        constexpr auto two = Qt::ControlModifier | Qt::ShiftModifier, three = two | Qt::AltModifier;
        const auto styles = [&] { return int(page->editedContent()->styleAt(1).styles); };
        const auto press = [&](Qt::Key key, Qt::KeyboardModifiers m) { QTest::keyClick(page, key, m); return styles(); };
        QCOMPARE(press(Qt::Key_H, two), int(C::SmallCaps));
        QCOMPARE(press(Qt::Key_K, two), int(C::AllCaps));
        QCOMPARE(press(Qt::Key_H, two), int(C::SmallCaps));
        QCOMPARE(press(Qt::Key_H, two), 0);
        QCOMPARE(press(Qt::Key_Plus, two), int(C::Superscript));
        QCOMPARE(press(Qt::Key_Plus, three), int(C::Subscript));
        QCOMPARE(press(Qt::Key_Plus, three), 0);
        page->commitText();
        page->session()->setUnsaved(false);
        s->setUnsaved(false);
    }

    // Le Crayon alerte sur un calque masqué ou verrouillé (PhotoCraft #32950) ; le format des pixels garde le coin de l'image
    // (#32407) ; tirer un point d'une forme verrouillée avec Conversion de point alerte, un clic non (#33383)
    void pencilAspectConvertPoint()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(100, 80, true);
        QTRY_VERIFY(canvas->width() > 50);
        auto* s = canvas->session();
        disconnect(canvas, &CanvasWidget::refused, nullptr, nullptr); // sans la boîte
        QSignalSpy refused(canvas, &CanvasWidget::refused);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };

        s->addLayer();
        w.setTool(Tool::Pencil);
        s->setLayerVisible(1, false);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(40, 40));
        QCOMPARE(refused.count(), 1);
        s->setLayerVisible(1, true);
        s->setLayerLocks(1, img::LockAll);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(40, 40));
        QCOMPARE(refused.count(), 2);
        s->setLayerLocks(1, 0);

        const auto onScreen = [&] { return canvas->viewRotation().map(canvas->fromDoc({0, 0})); };
        const QPointF corner = onScreen();
        canvas->setPixelAspect(2, true);
        QVERIFY(QLineF(onScreen(), corner).length() < 0.01);
        canvas->setPixelAspect(1, true);
        QVERIFY(QLineF(onScreen(), corner).length() < 0.01);

        w.setTool(Tool::Rectangle);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(20, 20));
        QTest::mouseMove(canvas, at(50, 40));
        QTest::mouseMove(canvas, at(70, 60));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(70, 60));
        const int shape = s->doc().activeOrNone();
        QVERIFY(s->doc().layer(shape).shape);
        s->setLayerLocks(shape, img::LockPosition);
        w.setTool(Tool::ConvertPoint);
        refused.clear();
        const auto path = s->doc().layer(shape).vmask->path;
        const QPoint knot = canvas->fromDoc({path.subpaths[0].knots[0].anchor.x, path.subpaths[0].knots[0].anchor.y}).toPoint();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, knot);
        QCOMPARE(refused.count(), 0);
        QTest::mousePress(canvas, Qt::LeftButton, {}, knot);
        QTest::mouseMove(canvas, knot + QPoint(20, 10));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, knot + QPoint(20, 10));
        QCOMPARE(refused.count(), 1);
        QVERIFY(s->doc().layer(shape).vmask->path == path);
        s->setUnsaved(false);
    }

    // Calque déplacé hors de la toile : la peinture va jusqu'au bord de ses pixels (PhotoCraft #32204). Masque vectoriel grisé sur
    // plusieurs calques et sur un calque tout verrouillé (#30653). Barre de la Sélection directe (#33507)
    void paintBeyondCanvasAndPathBar()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(100, 80, true);
        QTRY_VERIFY(canvas->width() > 50);
        auto* s = canvas->session();
        auto& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto dab = [&](double x, double y) { QTest::mouseClick(canvas, Qt::LeftButton, {}, at(x, y)); };
        s->addLayer();
        w.setTool(Tool::Brush);
        w.tools().brush.size = 20;
        w.tools().brush.hardness = 1;
        w.tools().foreground = Qt::red;
        dab(99, 40);
        QCOMPARE(d.layer(1).pixelAt(103, 40).a, uint8_t(0)); // rien ne dépasse : le bord de la toile
        s->undo();
        d.layer(1).pixels.fillRect({60, 20, 60, 40}, {0, 0, 255, 255}); // des pixels jusqu'à 120
        dab(99, 40);
        QCOMPARE(d.layer(1).pixelAt(103, 40), (img::Rgba8{255, 0, 0, 255}));
        dab(99, 62);
        QCOMPARE(d.layer(1).pixelAt(101, 62).a, uint8_t(255));

        const auto on = [&](const char* id) { return w.command(QLatin1String("layer.vectorMask.") + QLatin1String(id))->isEnabled(); };
        QTRY_VERIFY(on("revealAll"));
        s->setLayerLocks(1, img::LockAll);
        QTRY_VERIFY(!on("revealAll") && !on("hideAll"));
        s->setLayerLocks(1, 0);
        QVERIFY(s->addVectorMask(0));
        QTRY_VERIFY(on("delete") && on("enabled") && on("linked"));
        s->setLayerLocks(1, img::LockAll);
        QTRY_VERIFY(!on("delete") && on("enabled") && on("linked"));
        s->setLayerLocks(1, 0);
        s->addLayer();
        s->setLayerSelection({1, 2}, 1);
        QTRY_VERIFY(!on("delete") && !on("enabled") && !on("linked"));
        s->setLayerSelection({}, 0);

        w.setTool(Tool::DirectSelection);
        auto* bar = w.findChild<OptionsBar*>();
        auto* width = bar->findChild<QDoubleSpinBox*>(QStringLiteral("pathSelectWidth"));
        auto* height = bar->findChild<QDoubleSpinBox*>(QStringLiteral("pathSelectHeight"));
        auto* link = bar->findChild<QToolButton*>(QStringLiteral("pathSelectKeepRatio"));
        auto* constrain = bar->findChild<QCheckBox*>(QStringLiteral("pathConstrainDragging"));
        QVERIFY(width && height && link && constrain);
        QTRY_VERIFY(width->isVisible() && !width->isEnabled() && !link->isEnabled());
        QVERIFY(constrain->isVisible() && constrain->isEnabled()); // aussi à la Sélection directe (PhotoCraft #13214)
        w.setTool(Tool::Rectangle);
        w.tools().shape.fill = Qt::green;
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(10, 10));
        QTest::mouseMove(canvas, at(30, 20));
        QTest::mouseMove(canvas, at(50, 30));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(50, 30));
        QVERIFY(d.activeLayer()->shape);
        w.setTool(Tool::DirectSelection);
        QTRY_VERIFY(width->isEnabled() && height->isEnabled() && link->isEnabled());
        const double ratio = height->value() / width->value();
        link->setChecked(true);
        width->setValue(80);
        QTRY_COMPARE(height->value(), std::round(80 * ratio));
        w.setTool(Tool::PathSelection);
        QTRY_VERIFY(constrain->isVisible());
        s->setUnsaved(false);
    }

    // La Sélection directe modifie le tracé d'un texte, dans une forme ou sur un tracé (PhotoCraft #9114, #12313)
    void typePathEditing()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 50);
        auto* s = canvas->session();
        auto& d = s->doc();
        QSignalSpy refused(s, &Session::refused);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, from);
            for (int i = 1; i <= 6; ++i) QTest::mouseMove(canvas, from + (to - from) * i / 6);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        };
        using img::Knot;
        img::TextContent t;
        t.text = "un texte assez long pour remplir plusieurs lignes de la forme";
        t.size = 16;
        QVERIFY(img::putTextInArea(t, img::Path{{img::Subpath{true, {Knot::corner(50, 50), Knot::corner(200, 50), Knot::corner(200, 250), Knot::corner(50, 250)}}}}));
        const int area = s->newTextLayer(t);
        s->commit(QStringLiteral("Texte"));
        QVERIFY(area >= 0);
        const auto text = [&](int i) -> const img::TextContent& { return *d.layer(i).text; };
        const size_t lines = layoutText(text(area))->lines.size();
        w.setTool(Tool::DirectSelection);
        const int steps = s->history().index();
        drag(at(200, 50), at(350, 50));
        drag(at(200, 250), at(350, 250));
        QCOMPARE(s->history().index(), steps + 2);
        QVERIFY(s->activePath() == -1 && d.paths.empty());
        const auto b = *img::typePath(text(area))->controlBounds();
        QVERIFY2(std::abs(b[0] - 50) < 0.01 && std::abs(b[2] - 350) < 2, qPrintable(QString::number(b[2])));
        QVERIFY(text(area).inArea() && std::abs(text(area).boxW - (b[2] - b[0])) < 0.01);
        QVERIFY(layoutText(text(area))->lines.size() < lines);
        s->undo();
        s->undo();
        QCOMPARE(layoutText(text(area))->lines.size(), lines);
        // Sans surface, le texte garde sa forme
        const img::TextShape kept = *text(area).shape;
        QVERIFY(!canvas->isStroking());
        *s->pathAt(-2) = img::Path{{img::Subpath{true, {Knot::corner(50, 50), Knot::corner(200, 50)}}}};
        s->pathEdited(QStringLiteral("Aplatir"));
        QCOMPARE(refused.count(), 1);
        QVERIFY(*text(area).shape == kept && s->pathAt(-2)->subpaths.front().knots.size() == 4);
        // Position verrouillée : rien ne bouge
        s->setLayerLocks(area, img::LockPosition);
        const int locked = s->history().index();
        drag(at(200, 50), at(300, 50));
        QCOMPARE(s->history().index(), locked);
        s->setLayerLocks(area, 0);

        // Sur un tracé : un point au milieu ; les repères et le corps du texte restent à eux
        img::TextContent on;
        on.text = "abc";
        on.size = 20;
        QVERIFY(img::putTextOnPath(on, img::Subpath{false, {Knot::corner(40, 150), Knot::corner(200, 150), Knot::corner(360, 150)}}, 20));
        s->setLayerVisible(area, false);
        const int line = s->newTextLayer(on);
        s->commit(QStringLiteral("Texte"));
        const double start = text(line).shape->start;
        const int before = s->history().index();
        drag(at(200, 150), at(200, 220));
        QCOMPARE(s->history().index(), before + 1);
        QVERIFY(std::abs(img::typePath(text(line))->subpaths.front().knots[1].anchor.y - 220) < 2);
        QCOMPARE(text(line).shape->start, start);
        // Ctrl + T vise le calque, et loin de la boîte le pointeur n'annonce plus la rotation (PhotoCraft #19616)
        QVERIFY(!canvas->pathTransformTarget());
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(canvas->isTransforming());
        const QRectF frame = w.tools().transform.box;
        canvas->zoomTo(0.25, QPointF(canvas->width() / 2.0, canvas->height() / 2.0));
        const auto corner = [&] { return canvas->fromDoc(w.tools().transform.map(frame.topLeft())); };
        const auto hover = [&](QPointF p) {
            QEnterEvent enter(p, p, canvas->mapToGlobal(p));
            QApplication::sendEvent(canvas, &enter);
            QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(canvas, &move);
            return canvas->cursor().shape();
        };
        QCOMPARE(hover(corner() - QPointF(40, 40)), Qt::BitmapCursor);
        QCOMPARE(hover(corner() - QPointF(230, 40)), Qt::ArrowCursor);
        QTest::keyClick(canvas, Qt::Key_Escape);
        s->setUnsaved(false);
    }

    // Une forme ou une image hors du plan de travail du calque actif n'y est pas coupée (PhotoCraft #22471)
    void newContentLeavesBoard()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(400, 200, true)->session();
        const auto board = [&](int x) {
            img::Layer b;
            b.group = true;
            b.name = "Plan " + std::to_string(x);
            b.artboard = img::Artboard{};
            b.artboard->rect = {x, 0, 150, 200};
            std::vector<img::Layer> layers = s->doc().layers();
            layers.push_back(b);
            s->doc().restore(std::move(layers), s->doc().layerCount(), {});
        };
        board(0);
        board(200);
        const auto boardOf = [&](int i) { const int b = img::artboardOf(s->doc(), i); return b < 0 ? -1 : s->doc().layer(b).artboard->rect.x; };
        const auto first = [&] {
            for (int i = 0; i < s->doc().layerCount(); ++i)
                if (s->doc().layer(i).artboard && s->doc().layer(i).artboard->rect.x == 0) return i;
            return -1;
        };
        s->commit(QStringLiteral("Plans"));
        const auto shape = [&](double x) {
            s->setActiveLayer(first());
            img::LiveShape live;
            live.rect = {x, 50, 30, 30};
            return boardOf(s->newShapeLayer(img::livePath(live), {0, 255, 0, 255}, QStringLiteral("F"), std::nullopt, {}, true, live));
        };
        QCOMPARE(shape(50), 0);
        QCOMPARE(shape(250), 200);
        QCOMPARE(shape(160), -1);
        QCOMPARE(s->doc().activeLayer()->name, std::string("F 3"));
        QImage red(20, 20, QImage::Format_ARGB32);
        red.fill(Qt::red);
        s->setActiveLayer(first());
        Session::PastePlacement at;
        at.origin = QPoint(260, 60);
        at.inPlace = true;
        s->pasteImage(red, at, 0);
        QCOMPARE(boardOf(s->doc().active()), 200);
        s->undo();
        // Un calque copié hors de tout plan, collé avec le premier plan actif
        s->setActiveLayer(0);
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({250, 60, 20, 20}, {255, 0, 0, 255});
        s->doc().layer(s->doc().active()).depth = 0;
        s->commit(QStringLiteral("Pixels"));
        QImage image;
        QPoint origin;
        img::PixelClip exact;
        const auto copied = s->copyLayers(&image, &origin, &exact);
        QVERIFY(copied);
        s->setActiveLayer(first());
        Session::PastePlacement same;
        same.origin = origin;
        same.inPlace = same.sameDocument = true;
        QVERIFY(s->pasteLayers(*copied, same, image.size(), nullptr));
        QCOMPARE(boardOf(s->doc().active()), 200);
        s->undo();
        // Un texte posé d'un clic : la place du clic compte, avant la première lettre
        s->setActiveLayer(first());
        auto* c = w.currentCanvas();
        w.tools().textPrefs.placeholder = false; // le texte de substitution, large, compterait par son milieu
        w.setTool(Tool::Type);
        QTest::qWait(50);
        QTRY_VERIFY(c->width() > 50);
        QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({260, 100}).toPoint());
        QTest::keyClicks(c, QStringLiteral("ab"));
        w.setTool(Tool::Move);
        QTRY_VERIFY(s->doc().activeLayer()->text);
        QCOMPARE(QString::fromStdString(s->doc().activeLayer()->text->text), QStringLiteral("ab"));
        QCOMPARE(boardOf(s->doc().active()), 200);
        s->setUnsaved(false);
    }

    // Clic droit de l'Ellipse et du Trait en mode Tracé (PhotoCraft #33967)
    void ellipseLinePathMenu()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 50);
        auto* s = canvas->session();
        const auto row = [&](const QString& name) -> std::optional<bool> {
            for (const auto& i : w.canvasContextItems({300, 250}))
                if (i.label == name) return i.enabled;
            return std::nullopt;
        };
        const auto draw = [&](double x) {
            const QPoint a = canvas->fromDoc({x, 40}).toPoint(), b = canvas->fromDoc({x + 60, 100}).toPoint();
            QTest::mousePress(canvas, Qt::LeftButton, {}, a);
            for (int i = 1; i <= 5; ++i) QTest::mouseMove(canvas, a + (b - a) * i / 5);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, b);
        };
        const QString whole = QStringLiteral("Remplir le tracé…"), part = QStringLiteral("Remplir le sous-tracé…");
        for (const Tool t : {Tool::EllipseShape, Tool::Line}) {
            while (!s->doc().paths.empty()) s->deletePath(0);
            w.setTool(t);
            w.tools().shape.mode = ToolState::ShapeMode::Path;
            QCOMPARE(row(whole), std::optional(false)); // sans tracé, le menu s'ouvre et grise la ligne
            QCOMPARE(row(QStringLiteral("Copier le remplissage")), std::optional(false));
            draw(40);
            QCOMPARE(s->doc().paths.size(), size_t(1));
            QCOMPARE(row(whole), std::optional(true));
            draw(200);
            QCOMPARE(row(part), std::optional(true));
            QCOMPARE(row(whole), std::nullopt);
            QCOMPARE(canvas->drawnShapeSubpaths(), std::vector<int>{1});
            s->undo();
            QCOMPARE(row(whole), std::optional(true));
            s->savePath(0, QStringLiteral("Tracé 1"));
            QVERIFY(w.canvasContextItems({300, 250}).empty());
        }
        w.tools().shape.mode = ToolState::ShapeMode::Shape;
        s->setUnsaved(false);
    }

    // X et Y d'une boîte tordue : le milieu de ses coins (PhotoCraft #27205)
    void distortedReference()
    {
        TransformState t;
        t.box = QRectF(0, 0, 100, 100);
        t.quad = std::array<QPointF, 4>{QPointF(0, 0), QPointF(200, 0), QPointF(100, 100), QPointF(0, 100)};
        QCOMPARE(t.pivot(), QPointF(75, 50));
        t.movePivotTo({85, 50});
        QCOMPARE((*t.quad)[0], QPointF(10, 0));
        QCOMPARE(t.pivot(), QPointF(85, 50));
        t.setReference({100, 100});
        QVERIFY(QLineF(t.pivot(), QPointF(110, 100)).length() < 1e-6);
    }

    // Le nom proposé dit la pointe et la taille (PhotoCraft #25427)
    void toolPresetNames()
    {
        MainWindow w;
        auto& lib = ToolPresetLibrary::instance();
        while (!lib.presets().empty()) lib.remove(0);
        w.setTool(Tool::Brush);
        img::BrushSettings& b = w.tools().activeBrush();
        b.tip.reset();
        b.size = 37;
        const QString tool = toolName(Tool::Brush);
        const auto name = [&](float hardness, float roundness) {
            b.hardness = hardness;
            b.roundness = roundness;
            return lib.nextName(w.tools(), Tool::Brush);
        };
        QCOMPARE(name(0.8f, 0.6f), tool + QStringLiteral(" Elliptique dur 37 1"));
        QCOMPARE(name(0, 0.6f), tool + QStringLiteral(" Elliptique flou 37 1"));
        QCOMPARE(name(0, 1), tool + QStringLiteral(" Rond flou 37 1"));
        QCOMPARE(name(0.5f, 1), tool + QStringLiteral(" Rond dur 37 1"));
        w.toolPresetName_ = name(0.5f, 1);
        w.createToolPreset();
        QCOMPARE(name(0.5f, 1), tool + QStringLiteral(" Rond dur 37 2"));
        auto tip = std::make_shared<img::BrushTip>();
        tip->width = tip->height = 1;
        b.tip = tip;
        w.tools().brushPresets[Tool::Brush] = "Craie";
        QCOMPARE(lib.nextName(w.tools(), Tool::Brush), tool + QStringLiteral(" Craie 1"));
        b.tip.reset();
        QCOMPARE(lib.nextName(w.tools(), Tool::Lasso), toolName(Tool::Lasso) + QStringLiteral(" 1"));
        while (!lib.presets().empty()) lib.remove(0);
    }

    // Clic en zoom arrière au plus petit zoom (PhotoCraft #17923), seuil du zoom dynamique (#18681), taille fixe gardée dans
    // l'image (#18143), aucun verrou en Couleurs indexées (#17606)
    void zoomFixedMarqueeIndexedLocks()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(200, 100, true);
        Session* s = c->session();
        QTRY_VERIFY(c->width() > 200);
        const QPoint middle = c->rect().center();
        w.setTool(Tool::Zoom);
        w.tools().zoomScrubby = true;
        c->zoomTo(c->minZoom(), QPointF(middle));
        const double least = c->zoom();
        QCOMPARE(least, 0.02);
        QTest::mouseClick(c, Qt::LeftButton, Qt::AltModifier, middle);
        const double above = c->zoom();
        QVERIFY(above > least && above < 0.05);
        QTest::mouseClick(c, Qt::LeftButton, Qt::AltModifier, middle);
        QCOMPARE(c->zoom(), least);

        // 11 points : encore un clic ; 12 : le zoom dynamique part de là, sans saut
        for (const int far : {11, 12}) {
            c->zoomActual();
            QTest::mousePress(c, Qt::LeftButton, {}, middle);
            QTest::mouseMove(c, middle + QPoint(far, 0));
            QCOMPARE(c->zoom(), 1.0);
            QTest::mouseMove(c, middle + QPoint(far, 1));
            QTest::mouseRelease(c, Qt::LeftButton, {}, middle + QPoint(far, 1));
            QCOMPARE(c->zoom(), far < 12 ? 2.0 : 1.0);
        }

        c->zoomActual();
        w.setTool(Tool::RectMarquee);
        const auto click = [&](double w0, double h0, QPointF at, Qt::KeyboardModifiers mods = {}) {
            RectStyle& style = w.tools().selectionSettings().style;
            style.kind = RectStyle::FixedSize;
            style.sizeW = w0;
            style.sizeH = h0;
            s->deselect();
            QTest::mouseClick(c, Qt::LeftButton, mods, c->fromDoc(at).toPoint());
            return s->doc().selection().bounds();
        };
        QCOMPARE(click(60, 40, {20, 30}), (img::Rect{20, 30, 60, 40}));
        QCOMPARE(click(60, 40, {180, 90}), (img::Rect{140, 60, 60, 40}));
        QCOMPARE(click(60, 40, {180, 5}, Qt::AltModifier), (img::Rect{140, 0, 60, 40})); // Alt sans sélection : autour du point, puis dans l'image
        QCOMPARE(click(300, 40, {50, 90}), (img::Rect{0, 60, 200, 40}));
        w.tools().selectionSettings().style = {};
        s->deselect();

        // Couleurs indexées à transparence : un calque ordinaire, sans aucun verrou possible
        const auto locks = [&] {
            int on = 0;
            for (const char* tip : {"Verrouiller les pixels transparents", "Verrouiller les pixels de l'image", "Verrouiller la position", "Tout verrouiller"})
                for (QToolButton* b : w.findChildren<QToolButton*>())
                    if (b->toolTip() == QString::fromUtf8(tip) && b->isVisible() && b->isEnabled()) ++on;
            return on;
        };
        s->addLayer();
        QTRY_COMPARE(locks(), 4);
        s->doc().color.format.mode = img::ColorMode::Indexed;
        emit s->layersChanged();
        QTRY_COMPARE(locks(), 0);
        QTRY_VERIFY(!w.command(QStringLiteral("layer.lockLayers"))->isEnabled());
        s->setSelectedLock(img::LockPosition, true);
        QCOMPARE(int(s->doc().activeLayer()->locks), 0);
        s->doc().color.format.mode = img::ColorMode::Rgb;
        s->setSelectedLock(img::LockPosition, true);
        QCOMPARE(int(s->doc().activeLayer()->locks), int(img::LockPosition));
    }

    // Alertes d'une transformation refusée par un verrou (PhotoCraft #25352, #28316), bascule Déformation grisée pour plusieurs
    // calques (#18499), damier montré pendant le choix (#25998), motif trop grand (#26221)
    void transformAlertsCheckerAndPatternLimit()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(200, 200, true);
        Session* s = c->session();
        for (int i = 0; i < 2; ++i) {
            s->addLayer();
            s->doc().activeLayer()->pixels.fillRect({20 + 60 * i, 30, 40, 40}, {255, 0, 0, 255});
        }
        s->commit(QStringLiteral("Calques"));
        const auto refused = [&](const char* id) {
            QString said;
            expectBox(w, &said);
            w.command(QLatin1String(id))->trigger();
            return c->isTransforming() ? QStringLiteral("ouverte") : said;
        };
        const QString free = QStringLiteral("Impossible d'exécuter la commande Transformation manuelle : le calque est verrouillé.");
        const QString lone = QStringLiteral("Transformation impossible : le calque est verrouillé.");
        for (const bool background : {true, false}) {
            s->doc().layer(1).locks = background ? 0 : img::LockPosition;
            s->setLayerSelection(background ? std::vector<int>{0, 2} : std::vector<int>{1, 2}, 2);
            QTRY_VERIFY(w.command(QStringLiteral("edit.freeTransform"))->isEnabled());
            for (const char* id : {"edit.transform.skew", "edit.transform.distort", "edit.transform.perspective"}) QCOMPARE(refused(id), lone);
            for (const char* id : {"edit.transform.scale", "edit.transform.rotate"}) QCOMPARE(refused(id), background ? lone : free);
            QCOMPARE(refused("edit.freeTransform"), free);
        }
        s->doc().layer(1).locks = 0;
        auto* toWarp = w.findChild<QToolButton*>(QStringLiteral("toWarp"));
        for (const bool several : {true, false}) {
            s->setLayerSelection(several ? std::vector<int>{1, 2} : std::vector<int>{2}, 2);
            w.command(QStringLiteral("edit.freeTransform"))->trigger();
            QVERIFY(c->isTransforming());
            QVERIFY(toWarp->isVisible());
            QCOMPARE(toWarp->isEnabled(), !several);
            c->cancelTransform();
        }

        // Le damier suit la boîte ouverte ; Annuler rend celui d'avant, OK le garde
        const Checkerboard before = Checkerboard::current;
        for (const bool accept : {false, true}) {
            Checkerboard during;
            QTimer::singleShot(0, this, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                auto* colors = dlg->findChild<QComboBox*>(QStringLiteral("checkerColors"));
                colors->setCurrentIndex(colors->findData(6));
                during = Checkerboard::current;
                accept ? dlg->accept() : dlg->reject();
            });
            w.command(QStringLiteral("edit.preferences.transparencyAndGamut"))->trigger();
            QCOMPARE(during.dark, QColor(204, 224, 248));
            QVERIFY(Checkerboard::current == (accept ? during : before));
        }
        QTimer::singleShot(0, this, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* colors = dlg->findChild<QComboBox*>(QStringLiteral("checkerColors"));
            colors->setCurrentIndex(colors->findData(0));
            dlg->accept();
        });
        w.command(QStringLiteral("edit.preferences.transparencyAndGamut"))->trigger();
        QVERIFY(Checkerboard::current == before);

        // 8 001 pixels de large : refusé, même avec une sélection qui n'est pas un rectangle ; 8 000 : accepté
        Session* wide = w.newDocument(8001, 8, true)->session();
        QAction* define = w.command(QStringLiteral("edit.definePattern"));
        for (const bool shaped : {false, true}) {
            if (shaped) {
                wide->combineSelection(img::Mask::rect(8001, 8, {0, 0, 8001, 8}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
                wide->combineSelection(img::Mask::rect(8001, 8, {100, 2, 50, 3}), img::Mask::Op::Subtract, QStringLiteral("Trou"));
                QVERIFY(!wide->doc().selection().sharpRect());
            }
            QTRY_VERIFY(define->isEnabled());
            QVERIFY(wide->patternTooLarge());
            QString said;
            expectBox(w, &said);
            define->trigger();
            QCOMPARE(said, QStringLiteral("Impossible d'utiliser comme motif : un motif est limité à 8 000 × 8 000 pixels."));
        }
        wide->combineSelection(img::Mask::rect(8001, 8, {0, 0, 8000, 8}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        QVERIFY(!wide->patternTooLarge() && wide->patternFromImage());
    }

    // Coller sur un calque de réglage dont le masque n'est pas choisi fait un calque (PhotoCraft #9863)
    void pasteAboveAdjustment()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(60, 40, true)->session();
        QImage red(10, 10, QImage::Format_ARGB32);
        red.fill(Qt::red);
        img::Adjustment a;
        a.kind = img::Adjustment::Kind::Invert;
        s->newAdjustmentLayer(a, QStringLiteral("Négatif"), QStringLiteral("Négatif"));
        QVERIFY(s->hasMask() || s->addMask(Session::MaskKind::RevealAll));
        const int adjustment = s->doc().active(), layers = s->doc().layerCount();
        const auto paste = [&](const char* id) {
            QApplication::clipboard()->setImage(red);
            w.command(QString::fromLatin1(id))->trigger();
        };
        // Même la vignette du masque choisie au panneau Calques ; le nouveau calque vise ses pixels
        for (const bool thumb : {false, true}) {
            s->setEditingMask(thumb);
            paste("edit.paste");
            QCOMPARE(s->doc().layerCount(), layers + 1);
            QVERIFY(s->doc().active() != adjustment && !s->maskChosen());
            s->undo();
            QCOMPARE(s->doc().active(), adjustment);
        }
        // Montré seul, ou choisi au panneau Couches, il prend les pixels
        s->setMaskView(1);
        paste("edit.paste");
        QCOMPARE(s->doc().layerCount(), layers);
        s->setMaskView(0);
        s->undo();
        w.command(QStringLiteral("channel.target.layerMask"))->trigger();
        paste("edit.paste");
        QCOMPARE(s->doc().layerCount(), layers);
        s->setEditingMask(true);
        paste("edit.paste");
        QCOMPARE(s->doc().layerCount(), layers + 1);
        s->setUnsaved(false);
    }

    // Série 388 : noms d'étape de la Sélection de tracé (#13290), Règles et Extras sans document (#19551), table .act pleine
    // (#14375), préréglage de dégradé sur un calque Dégradé aux pixels verrouillés (#24982)
    void pathStepNamesActAndGradientLock()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        for (const char* id : {"view.rulers", "view.extras"}) QTRY_VERIFY(!w.command(QLatin1String(id))->isEnabled());
        CanvasWidget* c = w.newDocument(200, 200, true);
        Session* s = c->session();
        QTRY_VERIFY(c->width() > 200);
        for (const char* id : {"view.rulers", "view.extras"}) QTRY_VERIFY(w.command(QLatin1String(id))->isEnabled());
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const auto at = [&](double x, double y) { return c->fromDoc(QPointF(x, y)).toPoint(); };

        const auto square = [](double x, double y) {
            img::Subpath p;
            p.closed = true;
            p.knots = {img::Knot::corner(x, y), img::Knot::corner(x + 40, y), img::Knot::corner(x + 40, y + 40), img::Knot::corner(x, y + 40)};
            return p;
        };
        const int saved = s->newPath(QStringLiteral("Tracé 1"));
        s->setActivePath(saved);
        s->pathAt(saved)->subpaths = {square(20, 20), square(40, 40)};
        s->pathEdited(QStringLiteral("test"));
        w.setTool(Tool::PathSelection);
        QTest::mousePress(c, Qt::LeftButton, {}, at(50, 80));
        QTest::mouseMove(c, at(60, 85));
        QTest::mouseMove(c, at(70, 90));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(70, 90));
        QCOMPARE(label(), QStringLiteral("Faire glisser les tracés"));
        s->undo();
        c->selectComponents(1, 1);
        c->setSelectedSubpathsOp(img::PathOp::Subtract);
        QCOMPARE(label(), QStringLiteral("Définir l'opération"));
        s->undo();
        c->selectComponents(1, 1);
        w.setTool(Tool::DirectSelection);
        c->selectComponents(1, 1);
        c->setSelectedSubpathsOp(img::PathOp::Subtract);
        QCOMPARE(label(), QStringLiteral("Modifier l'opération du tracé"));
        s->undo();
        w.setTool(Tool::PathSelection);
        emit w.findChild<OptionsBar*>()->mergeComponentsRequested();
        QCOMPARE(label(), QStringLiteral("Combiner les composants du tracé"));
        QCOMPARE(s->pathAt(saved)->subpaths.size(), size_t(1));

        // 256 couleurs sans transparence : 768 octets ; sinon la fin donne le nombre et l'indice
        img::ColorTable table;
        for (int i = 0; i < 256; ++i) table.colors.push_back({static_cast<uint8_t>(i), 7, 200});
        QCOMPARE(colorui::writeAct(table).size(), qsizetype(768));
        const auto full = colorui::readTable(colorui::writeAct(table), QStringLiteral("act"));
        QVERIFY(full && *full == table);
        table.transparent = 3;
        QCOMPARE(colorui::writeAct(table).size(), qsizetype(772));
        table.transparent = -1;
        table.colors.pop_back();
        QCOMPARE(colorui::writeAct(table).size(), qsizetype(772));

        s->setActivePath(-1);
        img::FillContent fill;
        fill.kind = img::FillContent::Kind::Gradient;
        const int g = s->newFillLayer(fill, QStringLiteral("Dégradé 1"), QStringLiteral("Dégradé"));
        QVERIFY(g >= 0);
        s->commit(QStringLiteral("test"));
        auto* picker = w.panel(QStringLiteral("gradients"))->findChild<GradientPicker*>();
        QVERIFY(picker);
        img::GradientPreset preset = w.tools().gradient.preset;
        const auto before = preset.name;
        preset.name = "Essai 388";
        s->doc().layer(g).locks = img::LockPixels;
        const int states = s->history().count();
        QString said;
        expectBox(w, &said);
        emit picker->chosen(preset);
        QVERIFY(said.contains(QStringLiteral("Dégradé 1")));
        QVERIFY(w.tools().gradient.preset.name == before);
        QCOMPARE(s->history().count(), states);
        s->doc().layer(g).locks = img::LockAll; // l'outil seul
        emit picker->chosen(preset);
        QVERIFY(w.tools().gradient.preset.name == preset.name);
        QCOMPARE(s->history().count(), states);
        s->doc().layer(g).locks = 0;
        emit picker->chosen(preset);
        QCOMPARE(label(), QStringLiteral("Modifier le dégradé prédéfini"));
        s->setUnsaved(false);
    }

    // Série 389 : des fichiers copiés dans le gestionnaire de fichiers se collent (#21741, #25471) ; Styles de caractères et Styles
    // de paragraphes partagent un groupe d'onglets (#27594)
    void pasteCopiedFilesAndStyleTabs()
    {
        QTemporaryDir dir;
        QImage picture(30, 20, QImage::Format_RGB32);
        picture.fill(QColor(0, 0, 255));
        const QString png = dir.filePath(QStringLiteral("bleu.png")), text = dir.filePath(QStringLiteral("note.zzz")), broken = dir.filePath(QStringLiteral("faux.png"));
        QVERIFY(picture.save(png));
        for (const QString& path : {text, broken}) {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write("rien") == 4);
        }
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("dossier.png")));
        const auto clip = [](const QStringList& files) {
            auto* data = new QMimeData;
            QList<QUrl> urls;
            for (const QString& f : files) urls << QUrl::fromLocalFile(f);
            data->setUrls(urls);
            QApplication::clipboard()->setMimeData(data);
        };
        const auto clean = qScopeGuard([] { QApplication::clipboard()->clear(); });
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(200, 100, true);
        Session* s = c->session();
        QAction* paste = w.command(QStringLiteral("edit.paste"));
        clip({text});
        QTRY_VERIFY(!paste->isEnabled());
        // Le premier qui se lit : ni la note, ni le dossier, ni le fichier abîmé
        clip({text, dir.filePath(QStringLiteral("dossier.png")), broken, png});
        QTRY_VERIFY(paste->isEnabled());
        const int layers = s->doc().layerCount();
        paste->trigger();
        QCOMPARE(s->doc().layerCount(), layers + 1);
        const QRect box = [&] { const img::Rect b = img::shownBounds(s->doc(), s->doc().active()); return QRect(b.x, b.y, b.w, b.h); }();
        QCOMPARE(box.size(), QSize(30, 20));
        const img::Rgba8 pixel = s->doc().activeLayer()->pixelAt(box.x() + 5, box.y() + 5);
        QVERIFY(pixel.r == 0 && pixel.g == 0 && pixel.b == 255 && pixel.a == 255);
        // Rien de lisible : rien ne se colle, et la barre d'état nomme le fichier
        clip({broken});
        QTRY_VERIFY(paste->isEnabled());
        paste->trigger();
        QCOMPARE(s->doc().layerCount(), layers + 1);
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("faux.png")));
        s->setUnsaved(false);

        w.command(QStringLiteral("window.panel.characterStyles"))->trigger();
        w.command(QStringLiteral("window.panel.paragraphStyles"))->trigger();
        // Le panneau de derrière n'a plus de parent : la zone de celui de devant les nomme tous les deux
        const auto tabs = [&] {
            QWidget* p = w.panel(QStringLiteral("paragraphStyles"));
            while (p && !qobject_cast<ads::CDockAreaWidget*>(p)) p = p->parentWidget();
            QStringList names;
            if (p)
                for (const ads::CDockWidget* d : qobject_cast<ads::CDockAreaWidget*>(p)->dockWidgets()) names << d->objectName();
            return names;
        };
        QTRY_VERIFY(tabs().contains(QStringLiteral("characterStyles")) && tabs().contains(QStringLiteral("paragraphStyles")));
    }

    // Série 390 : Ctrl + Tab passe d'un point de la courbe au suivant, Suppr sur un bout le garde sans le choisir (#14438)
    void curvePointKeys()
    {
        CurveEditor curve([] {});
        curve.resize(280, 280);
        curve.setPoints({{0.f, 0.f}, {0.5f, 0.6f}, {1.f, 1.f}});
        curve.show();
        QVERIFY(QTest::qWaitForWindowExposed(&curve));
        const auto override = [&](Qt::Key key, Qt::KeyboardModifiers mods) {
            QKeyEvent e(QEvent::ShortcutOverride, key, mods);
            e.ignore();
            QApplication::sendEvent(&curve, &e);
            return e.isAccepted();
        };
        // Sans point choisi, la touche change de document comme ailleurs
        QVERIFY(!override(Qt::Key_Tab, Qt::ControlModifier));
        curve.setFocus();
        for (int y = 0; y < curve.height() && curve.selected() < 0; y += 3) // le bout gauche, où qu'il soit dessiné
            for (int x = 0; x < 30 && curve.selected() < 0; x += 3)
                if (curve.points().size() == 3) QTest::mouseClick(&curve, Qt::LeftButton, {}, QPoint(x, curve.height() - 1 - y));
        QCOMPARE(curve.points().size(), size_t(3));
        QCOMPARE(curve.selected(), 0);
        QVERIFY(override(Qt::Key_Tab, Qt::ControlModifier));
        for (const int next : {1, 2, 0}) {
            QTest::keyClick(&curve, Qt::Key_Tab, Qt::ControlModifier);
            QCOMPARE(curve.selected(), next);
        }
        QTest::keyClick(&curve, Qt::Key_Backtab, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(curve.selected(), 2);
        QTest::keyClick(&curve, Qt::Key_Delete);
        QCOMPARE(curve.selected(), -1);
        QCOMPARE(curve.points().size(), size_t(3));
    }

    // Série 391 : Copier et Coller les attributs de forme du menu d'un calque (#18487) ; un outil refusé par le verrou du groupe
    // nomme le groupe (#20890)
    void shapeAttributesAndGroupLock()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(200, 100, true);
        Session* s = c->session();
        QTRY_VERIFY(c->width() > 200);
        const auto shape = [&](double x, const img::ToolColor& color, std::optional<img::ShapeStroke> stroke) {
            img::Subpath p;
            p.closed = true;
            p.knots = {img::Knot::corner(x, 20), img::Knot::corner(x + 30, 20), img::Knot::corner(x + 30, 50), img::Knot::corner(x, 50)};
            img::Path path;
            path.subpaths = {p};
            return s->doc().layer(s->newShapeLayer(path, color, QStringLiteral("Forme"), std::move(stroke))).uid;
        };
        img::ShapeStroke stroke;
        stroke.width = 4;
        stroke.dashes = {2, 1};
        const auto red = toToolColor(QColor(255, 0, 0)), blue = toToolColor(QColor(0, 0, 255));
        const uint64_t a = shape(10, red, stroke), b = shape(60, blue, std::nullopt), z = shape(110, blue, std::nullopt);
        const auto at = [&](uint64_t uid) {
            for (int i = 0; i < s->doc().layerCount(); ++i)
                if (s->doc().layer(i).uid == uid) return i;
            return -1;
        };
        const QString copy = QStringLiteral("Copier les attributs de forme"), paste = QStringLiteral("Coller les attributs de forme");
        const auto run = [&](uint64_t uid, const QString& label) {
            for (const auto& item : w.layerContextItems(at(uid), int(LayersPanel::MenuPart::Layer)))
                if (item.label == label && item.enabled) {
                    if (item.run) item.run();
                    return true;
                }
            return false;
        };
        const auto offered = [&](uint64_t uid, const QString& label) {
            const auto items = w.layerContextItems(at(uid), int(LayersPanel::MenuPart::Layer));
            return std::ranges::any_of(items, [&](const auto& item) { return item.label == label && item.enabled; });
        };
        s->setActiveLayer(at(a));
        QVERIFY(!offered(a, paste));
        const int states = s->history().count();
        QVERIFY(run(a, copy));
        QCOMPARE(s->history().count(), states); // copier ne fait pas d'étape
        // Deux formes choisies : une seule étape
        s->setLayerSelection({at(b), at(z)}, at(z));
        QVERIFY(!offered(z, copy));
        const float opacity = s->doc().layer(at(b)).opacity;
        QVERIFY(run(z, paste));
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Définir le remplissage du calque de forme"));
        for (const uint64_t uid : {b, z}) {
            const img::Layer& l = s->doc().layer(at(uid));
            QVERIFY(l.stroke == s->doc().layer(at(a)).stroke);
            QVERIFY(img::encodeFill(*l.fill) == img::encodeFill(*s->doc().layer(at(a)).fill));
        }
        QCOMPARE(float(s->doc().layer(at(b)).opacity), opacity);
        s->undo();
        QVERIFY(!s->doc().layer(at(b)).stroke && !s->doc().layer(at(z)).stroke);
        // « Sans contour » se copie aussi ; un calque verrouillé n'offre pas Coller
        s->setActiveLayer(at(b));
        QVERIFY(run(b, copy));
        s->setActiveLayer(at(a));
        s->doc().layer(at(a)).locks = img::LockPixels;
        QVERIFY(!offered(a, paste));
        s->doc().layer(at(a)).locks = 0;
        QVERIFY(run(a, paste));
        QVERIFY(!s->doc().layer(at(a)).stroke);

        // Le verrou est celui du groupe
        s->addLayer();
        s->groupSelected(QStringLiteral("Groupe"), img::BlendMode::PassThrough, 100, true);
        const int group = s->doc().active();
        s->setLayerLocks(group, img::LockAll);
        s->setActiveLayer(group - 1);
        QVERIFY(!s->doc().activeLayer()->locks && s->doc().activeLayer()->groupLocks);
        w.setTool(Tool::Brush);
        QString said;
        expectBox(w, &said);
        QTest::mousePress(c, Qt::LeftButton, {}, c->fromDoc({150, 80}).toPoint());
        QTest::mouseRelease(c, Qt::LeftButton, {}, c->fromDoc({150, 80}).toPoint());
        QTRY_COMPARE(said, QStringLiteral("Impossible d'utiliser l'outil Pinceau, car le groupe du calque est verrouillé."));
        s->setUnsaved(false);
    }

    // Série 392 : recadrage qui supprime toujours en Couleurs indexées (#17676), barre d'outils après Réinitialiser tous les
    // outils (#18193), Incorporer pour tous les objets du même fichier (#18182), question de la corbeille de Propriétés (#20725)
    void cropModeToolSlotsEmbedAndTrash()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(80, 60, false)->session();
        w.setTool(Tool::Crop);
        w.tools().cropDelete = false;
        auto* bar = w.findChild<OptionsBar*>();
        bar->refresh();
        QCheckBox* box = nullptr;
        for (auto* b : bar->findChildren<QCheckBox*>())
            if (b->text() == QStringLiteral("Supprimer les pixels recadrés")) box = b;
        QVERIFY(box && box->isEnabled() && !box->isChecked());
        QVERIFY(s->editLayers([](img::Document& d) { return img::convertToIndexed(d, img::IndexedOptions{}, "Index", "Fond"); }, QStringLiteral("Couleurs indexées")));
        QTRY_VERIFY(!box->isEnabled() && box->isChecked());
        QVERIFY(!w.tools().cropDelete && s->cropAlwaysDeletes());
        s->undo();
        QTRY_VERIFY(box->isEnabled() && !box->isChecked());

        // Une case montre de nouveau le premier outil de son groupe, sauf celle de l'outil en main
        auto* tools = w.findChild<ToolBox*>();
        w.setTool(Tool::EllipseMarquee);
        w.setTool(Tool::EllipseShape);
        bool front = false;
        QVERIFY(tools->buttonOf(Tool::EllipseMarquee, front) && front);
        bar->resetTools(true);
        QVERIFY(tools->buttonOf(Tool::RectMarquee, front) && front);
        QVERIFY(tools->buttonOf(Tool::EllipseShape, front) && front);
        w.setTool(Tool::Move);

        // Deux objets sans parenté, liés au même fichier, et un troisième lié ailleurs
        const auto contents = std::make_shared<const img::Document>([] { img::Document d(10, 10); d.addLayer("Fond"); return d; }());
        QVERIFY(s->editLayers([&](img::Document& d) {
            for (const char* path : {"/absent/a.png", "/absent/a.png", "/absent/b.png"}) {
                d.addLayer(path);
                img::SmartObject sm;
                sm.contents = contents;
                sm.linkedPath = path;
                d.layer(d.active()).smart = std::make_shared<const img::SmartObject>(std::move(sm));
            }
            return true;
        }, QStringLiteral("Objets")));
        const int top = s->doc().layerCount() - 1;
        QVERIFY(s->doc().layer(top - 1).smart->contentsId != s->doc().layer(top - 2).smart->contentsId);
        s->setLayerSelection({top - 2}, top - 2);
        const int before = s->history().index();
        w.command(QStringLiteral("layer.smartObjects.convertToEmbedded"))->trigger();
        QCOMPARE(s->history().index(), before + 1);
        QVERIFY(!s->doc().layer(top - 2).smart->linked() && !s->doc().layer(top - 1).smart->linked() && s->doc().layer(top).smart->linked());

        // La corbeille de Propriétés demande avant de supprimer un réglage
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
        const int count = s->doc().layerCount();
        for (const bool yes : {false, true}) {
            auto* del = w.propertiesPanel()->findChild<QToolButton*>(QStringLiteral("adjustDelete"));
            QVERIFY(del);
            bool asked = false;
            QTimer::singleShot(0, &w, [&asked, yes] {
                auto* ask = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!ask) return;
                asked = ask->objectName() == QStringLiteral("layerTrashPrompt");
                if (!yes) return ask->reject();
                for (auto* b : ask->buttons())
                    if (ask->buttonRole(b) == QMessageBox::DestructiveRole) return b->click();
            });
            del->click();
            QVERIFY(asked);
            QCOMPARE(s->doc().layerCount(), yes ? count - 1 : count);
        }
    }

    // Série 394 : nom de l'épreuve dans l'onglet, Zone de mise au point en Couleurs indexées (#27013), Cadre sous 32 px (#31608),
    // menu d'une ligne du journal des mesures, fichier de styles rechargé (#30935)
    void proofTitleFrameAndMeasurementMenu()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(100, 80, false);
        Session* s = c->session();
        auto* tabs = w.findChild<QTabWidget*>();
        const auto title = [&] { return tabs->tabText(tabs->currentIndex()); };
        w.command(QStringLiteral("view.proofSetup.workingCyanPlate"))->trigger();
        QVERIFY2(title().contains(QStringLiteral("RVB/8")) && title().contains(QStringLiteral("/Cyan)")), qPrintable(title()));
        w.command(QStringLiteral("view.proofColors"))->trigger();
        QVERIFY(!title().contains(QStringLiteral("Cyan")));

        QVERIFY(w.command(QStringLiteral("select.focusArea"))->isEnabled());
        QVERIFY(s->editLayers([](img::Document& d) { return img::convertToIndexed(d, img::IndexedOptions{}, "Index", "Fond"); }, QStringLiteral("Couleurs indexées")));
        QTRY_VERIFY(!w.command(QStringLiteral("select.focusArea"))->isEnabled());
        s->undo();

        s->selectMask(img::Mask::rect(100, 80, {10, 10, 31, 40}), QStringLiteral("Sélection"));
        bool said = false;
        QTimer::singleShot(0, &w, [&said] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            said = box && box->text().contains(QStringLiteral("32 × 32"));
            if (auto* any = QApplication::activeModalWidget()) any->close();
        });
        w.command(QStringLiteral("filter.render.pictureFrame"))->trigger();
        QVERIFY(said);

        QVERIFY(w.recordMeasurements() && w.recordMeasurements());
        auto* panel = qobject_cast<MeasurementLogPanel*>(w.panel(QStringLiteral("measurementLog")));
        QVERIFY(panel);
        const int rows = panel->table()->rowCount();
        QVERIFY(rows >= 2);
        QTimer::singleShot(0, &w, [] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            QVERIFY(menu && menu->objectName() == QStringLiteral("measurementLogMenu") && menu->actions().size() == 2);
            menu->setActiveAction(menu->actions().at(1));
            QTest::keyClick(menu, Qt::Key_Return);
        });
        emit panel->table()->customContextMenuRequested(panel->table()->visualItemRect(panel->table()->item(0, 0)).center());
        QCOMPARE(panel->table()->rowCount(), rows - 1);

        QTemporaryDir dir;
        const QString asl = dir.filePath(QStringLiteral("d.asl"));
        img::StylePreset preset;
        preset.name = "Ombre";
        preset.style.items.push_back(img::Effect{});
        QVERIFY(StyleLibrary::exportFile(asl, {preset}).isEmpty());
        const size_t groups = StyleLibrary::instance().groups().size();
        for (int i = 0; i < 2; ++i) QCOMPARE(StyleLibrary::instance().importFile(asl, nullptr), QString());
        QCOMPARE(StyleLibrary::instance().groups().size(), groups + 2);
        QCOMPARE(StyleLibrary::instance().groups().back().name, StyleLibrary::instance().groups()[groups].name + " 2");
        StyleLibrary::instance().resetForTests();
    }

    // Série 395 : Tourbillon sur toutes les encres d'un document Multicouche, espace négatif d'un paragraphe (#31462), options de fusion
    // d'un filtre placé sous un autre (#26617)
    void inkTwirlNegativeSpaceAndFiltersAbove()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        ToolState tools;
        ParagraphPanel panel(&tools);
        auto fields = panel.findChildren<QDoubleSpinBox*>();
        QVERIFY(fields.size() >= 5);
        fields[3]->setValue(-12);
        QVERIFY(tools.text.spaceBefore < 0 && fields[3]->minimum() < -100);

        CanvasWidget* c = w.newDocument(40, 40, false);
        Session* s = c->session();
        s->doc().layer(s->doc().active()).pixels.fillRect({0, 0, 40, 40}, {200, 100, 50, 255});
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        const int at = s->doc().active();
        QVERIFY(s->editSmartFilters(at, QStringLiteral("Filtres"), [](img::SmartObject& sm) {
            const auto paint = [](img::Rgba8 color) {
                img::SmartFilter f;
                f.name = "Aplat";
                f.fn = [color](img::Plane& p, const img::Rect& r, const img::Mask&) { p.pixels.fillRect(r.translated(-p.x, -p.y), color); return r; };
                return f;
            };
            sm.filters = {paint({0, 255, 0, 255}), paint({0, 0, 255, 255})};
        }));
        QCOMPARE(s->doc().layer(at).pixelAt(20, 20), (img::Rgba8{0, 0, 255, 255}));
        QSettings().remove(QStringLiteral("dialogs/smartFiltersAboveSkip"));
        bool told = false, below = false;
        QTimer::singleShot(300, &w, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            told = box && box->objectName() == QStringLiteral("smartFiltersAboveBox");
            if (box) box->accept();
            QTimer::singleShot(300, &w, [&] {
                below = s->doc().layer(at).pixelAt(20, 20) == img::Rgba8{0, 255, 0, 255};
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    dlg->findChild<QSpinBox*>(QStringLiteral("smartFilterOpacity"))->setValue(50);
                    dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
                }
            });
        });
        QVERIFY(w.smartFilterBlendingOptions(at, 0));
        QVERIFY(told && below);
        QCOMPARE(s->doc().layer(at).pixelAt(20, 20), (img::Rgba8{0, 0, 255, 255})); // le filtre du dessus est revenu
        QVERIFY(s->doc().layer(at).smart->filters[1].visible && s->doc().layer(at).smart->filters[0].opacity == 128);

        Session* inks = w.newDocument(40, 40, true)->session();
        w.command(QStringLiteral("image.mode.multichannel"))->trigger();
        QCOMPARE(inks->doc().color.format.mode, img::ColorMode::Multichannel);
        for (const char* id : {"ripple", "shear", "spherize", "twirl", "wave", "zigZag"})
            QTRY_VERIFY2(w.command(QStringLiteral("filter.distort.") + QLatin1String(id))->isEnabled(), id);
    }

    // Série 396 : Suppr sur l'arrière-plan ouvre Remplir sans rien retenir (#18438), couleurs noires ou blanches en Bitmap (#17601, #17679)
    void deleteKeyFillsBackground()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(60, 60, true);
        Session* s = c->session();
        QVERIFY(s->doc().activeLayer()->background);
        w.tools().background = QColor(10, 20, 200);
        s->selectMask(img::Mask::rect(60, 60, {20, 20, 10, 10}), QStringLiteral("Rectangle"));
        c->setFocus();
        for (const auto key : {Qt::Key_Delete, Qt::Key_Backspace}) {
            const int at = s->history().index();
            QString shown;
            QTimer::singleShot(200, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                for (const auto* box : dlg->findChildren<QComboBox*>())
                    if (box->currentText() == QStringLiteral("Contenu pris en compte")) shown = dlg->windowTitle();
                dlg->reject();
            });
            QTest::keyClick(c, key);
            QTRY_COMPARE(shown, QStringLiteral("Remplir"));
            QCOMPARE(s->history().index(), at);
        }
        w.command(QStringLiteral("edit.clear"))->trigger(); // le menu efface tout de suite
        QVERIFY(!QApplication::activeModalWidget());
        QCOMPARE(s->doc().layer(0).pixelAt(25, 25), (img::Rgba8{10, 20, 200, 255}));
        s->addLayer();
        s->doc().layer(s->doc().active()).pixels.fillRect({0, 0, 60, 60}, {200, 0, 0, 255});
        QTest::keyClick(c, Qt::Key_Backspace); // un calque ordinaire se vide
        QCOMPARE(s->doc().layer(s->doc().active()).pixelAt(25, 25).a, uint8_t(0));

        img::DocumentColor bits;
        bits.format.mode = img::ColorMode::Bitmap;
        const auto level = [&](img::Rgba8 color) { return int(img::swatchInDocument(bits, color).r); };
        QCOMPARE(level({255, 0, 255, 255}), 0);
        QCOMPARE(level({40, 40, 40, 255}), 0);
        QCOMPARE(level({230, 230, 230, 255}), 255);
        QCOMPARE(level({255, 255, 255, 255}), 255);
    }

    // Série 397 : un motif déposé sur l'image va au calque sous le pointeur (PhotoCraft #31572)
    void patternDropTargets()
    {
        const auto& groups = PatternLibrary::instance().groups();
        QVERIFY(!groups.empty() && groups.front().items.size() > 1);
        const img::Pattern a = groups.front().items[0], b = groups.front().items[1];
        img::Document doc(80, 80);
        doc.addLayer("Pixels");
        doc.layer(0).pixels.fillRect({0, 0, 80, 40}, {255, 0, 0, 255});
        Session s(doc, QStringLiteral("Image"));
        QCOMPARE(s.dropPattern(a, {200, 10}), -1);
        const int fill = s.dropPattern(a, {40, 10}); // un calque de motif écrêté
        QCOMPARE(fill, 1);
        QVERIFY(s.doc().layer(1).clipped && s.doc().layer(1).fill && s.doc().layer(1).fill->patternName == a.name);
        QCOMPARE(QString::fromStdString(s.doc().layer(1).name), QStringLiteral("Motif 1"));
        QCOMPARE(s.dropPattern(b, {40, 10}), 1); // le motif change, sans nouveau calque
        QCOMPARE(s.doc().layerCount(), 2);
        QVERIFY(s.doc().layer(1).fill->patternName == b.name);
        s.undo();
        QVERIFY(s.doc().layer(1).fill->patternName == a.name);

        // Le glisser du panneau porte le motif choisi
        PatternPicker picker;
        picker.enableLibraryActions();
        QVERIFY(picker.dragEnabled());
        const std::unique_ptr<QMimeData> data(picker.model()->mimeData({picker.model()->index(1, 0, picker.model()->index(0, 0))}));
        const img::Pattern* found = PatternPicker::presetFromMime(data.get());
        QVERIFY(found && found->name == b.name);
        // Sur le canevas
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(80, 80, true);
        const QPointF at = c->fromDoc({40, 40});
        QDragEnterEvent enter(at.toPoint(), Qt::CopyAction, data.get(), Qt::LeftButton, {});
        QApplication::sendEvent(c, &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(at, Qt::CopyAction, data.get(), Qt::LeftButton, {});
        QApplication::sendEvent(c, &drop);
        QCOMPARE(c->session()->doc().layerCount(), 2);
        QVERIFY(c->session()->doc().layer(1).fill && !c->session()->doc().layer(1).clipped); // au-dessus de l'arrière-plan
    }

    // Série 398 : copie des calques liés (#18137), calque neutre dans un plan (#19649), « \\ » depuis le noir et blanc (#19800), appui dans
    // le panneau Calques pendant un recadrage (#17660), numéro des formes (#18228)
    void linkedCopyNeutralBoardAndCropFirst()
    {
        MainWindow w;
        w.resize(1300, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(100, 100, true);
        Session* s = c->session();
        for (int i = 0; i < 3; ++i) {
            s->addLayer();
            s->doc().layer(s->doc().active()).pixels.fillRect({10 * i, 0, 10, 10}, {200, 0, 0, 255});
        }
        s->setLayerSelection({1, 2}, 2);
        w.command(QStringLiteral("layer.linkLayers"))->trigger();
        s->setLayerSelection({2}, 2);
        QVERIFY(s->duplicateForMove());
        QCOMPARE(s->doc().layerCount(), 6);
        const auto copies = s->doc().selectedLayers();
        QCOMPARE(copies.size(), size_t(2));
        const uint32_t link = s->doc().layer(copies[0]).link;
        QVERIFY(link && link == s->doc().layer(copies[1]).link && link != s->doc().layer(1).link && s->doc().layer(1).link == s->doc().layer(2).link);

        // Le masque en noir et blanc : la touche rend l'image
        s->deselect();
        s->setActiveLayer(1);
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        QVERIFY(s->hasMask());
        s->setMaskView(1);
        for (QShortcut* k : w.findChildren<QShortcut*>())
            if (k->key() == QKeySequence(QStringLiteral("\\"))) emit k->activated();
        QCOMPARE(s->maskView(), 0);

        // Un appui dans le panneau Calques valide le recadrage
        w.setTool(Tool::Crop);
        QTest::mousePress(c, Qt::LeftButton, {}, c->fromDoc({100, 100}).toPoint());
        QTest::mouseMove(c, c->fromDoc({80, 80}).toPoint());
        QTest::mouseMove(c, c->fromDoc({50, 50}).toPoint());
        QTest::mouseRelease(c, Qt::LeftButton, {}, c->fromDoc({50, 50}).toPoint());
        QVERIFY(c->cropPending());
        auto* list = w.panel(QStringLiteral("layers"))->findChild<QListWidget*>();
        QVERIFY(list);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(list->viewport()->width() / 2, 10));
        QVERIFY(!c->cropPending());
        QVERIFY(s->docRect().width() < 90);

        auto& brushes = BrushLibrary::instance();
        const QString before = brushes.nextName();
        QCOMPARE(brushes.nextName(), before);
        brushes.countSampled();
        QVERIFY(brushes.nextName() != before);

        // Plan de travail : le calque neutre y entre
        img::Document d(100, 100);
        d.addLayer("Fond");
        img::Layer board;
        board.group = true;
        board.name = "Plan";
        board.artboard.emplace();
        board.artboard->rect = {0, 0, 40, 40};
        std::vector<img::Layer> layers = d.layers();
        layers.push_back(board);
        layers.push_back(layers.front());
        layers.back().name = "Libre";
        d.restore(std::move(layers), 2, {});
        const int nested = img::nestFilled(d, 2, d.bounds());
        QCOMPARE(nested, 1);
        QVERIFY(d.validTree() && d.layer(1).name == "Libre" && d.layer(1).depth == 1 && d.parentOf(1) == 2);
    }

    // Série 399 : ancrage aimanté aux repères (#19821), molette de la barre d'options (#19747), conseil d'Éditer le contenu (#18465)
    void anchorSnapWheelAndContentsHint()
    {
        MainWindow w;
        w.resize(1300, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(200, 200, false);
        Session* s = c->session();
        c->zoomTo(1.0, QPointF(c->width() / 2., c->height() / 2.));
        img::Path path;
        img::Subpath sub;
        for (const auto& [x, y] : {std::pair{40., 40.}, {120., 40.}, {120., 120.}, {40., 120.}}) {
            img::Knot k;
            k.anchor = k.in = k.out = {x, y};
            sub.knots.push_back(k);
        }
        sub.closed = true;
        path.subpaths.push_back(sub);
        s->newPath(QStringLiteral("Carré"));
        s->pathAt(0)->subpaths = path.subpaths;
        s->setGuides({img::Guide{true, 150.}}, QStringLiteral("Repère"));
        w.setTool(Tool::DirectSelection);
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        QTest::mouseClick(c, Qt::LeftButton, {}, at(80, 40)); // montre les points
        QTest::mousePress(c, Qt::LeftButton, {}, at(120, 40));
        QTest::mouseMove(c, at(135, 60));
        QTest::mouseMove(c, at(147, 70));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(147, 70));
        QCOMPARE(s->paths()[0].path.subpaths[0].knots[1].anchor.x, 150.0);
        QVERIFY(std::abs(s->paths()[0].path.subpaths[0].knots[1].anchor.y - 70) < 1.5);

        // La molette sur un champ sans le clavier ne change rien
        auto* bar = w.findChild<OptionsBar*>();
        QAbstractSpinBox* field = nullptr;
        for (const Tool tool : {Tool::PaintBucket, Tool::MagicWand, Tool::RectMarquee, Tool::Brush}) {
            if (field) break;
            w.setTool(tool);
            QTest::qWait(50);
            for (auto* f : bar->findChildren<QAbstractSpinBox*>())
                if (f->isVisible() && f->isEnabled()) field = f;
        }
        QVERIFY(field);
        const QString text = field->text();
        const auto wheel = [&] {
            const QPointF p(5, 5);
            QWheelEvent e(p, field->mapToGlobal(p), {}, {0, -120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(field, &e);
        };
        c->setFocus();
        wheel();
        QCOMPARE(field->text(), text);
        QVERIFY(!field->hasFocus());

        // Éditer le contenu : le conseil, une fois
        s->addLayer();
        s->doc().layer(s->doc().active()).pixels.fillRect({0, 0, 50, 50}, {200, 0, 0, 255});
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        QSettings().remove(QStringLiteral("dialogs/editContentsSkip"));
        w.command(QStringLiteral("layer.smartObjects.editContents"))->trigger();
        auto* box = w.findChild<QMessageBox*>(QStringLiteral("editContentsBox"));
        QVERIFY(box && box->isVisible() && box->checkBox()->isChecked());
        box->accept();
        QVERIFY(QSettings().value(QStringLiteral("dialogs/editContentsSkip")).toBool());
    }

    // Série 400 : signe des familles de modes (PhotoCraft #18374), Afficher par document (#18534), aperçu du recadrage
    // (#17661, #17662)
    void blendGlyphsShowPerDocumentAndCropRows()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* a = w.newDocument(300, 200, true);
        QComboBox combo;
        fillBlendModes(&combo, true, true);
        for (int i = 0; i < combo.count(); ++i)
            if (combo.itemData(i).isValid()) QVERIFY(!combo.itemIcon(i).isNull());
        QCOMPARE(blendGlyph(img::BlendMode::Multiply), QStringLiteral("blend-darken"));
        QCOMPARE(blendGlyph(img::BlendMode::Luminosity), QStringLiteral("blend-component"));

        // Contours du calque et tranches au premier document ; la grille passe au suivant
        const auto box = [&](const char* id) { return w.command(QLatin1String(id)); };
        for (const char* id : {"view.show.layerEdges", "view.show.slices", "view.show.grid"}) box(id)->setChecked(true);
        box("view.show.targetPath")->setChecked(false);
        CanvasWidget* b = w.newDocument(300, 200, true);
        QCOMPARE(w.currentCanvas(), b);
        QVERIFY(!box("view.show.layerEdges")->isChecked() && !box("view.show.slices")->isChecked() && box("view.show.targetPath")->isChecked());
        QVERIFY(box("view.show.grid")->isChecked());
        box("view.show.grid")->setChecked(false);
        w.findChild<QTabWidget*>()->setCurrentIndex(0);
        QCOMPARE(w.currentCanvas(), a);
        QVERIFY(box("view.show.layerEdges")->isChecked() && box("view.show.slices")->isChecked() && box("view.show.grid")->isChecked());
        QVERIFY(!box("view.show.targetPath")->isChecked());

        // Recadrage : l'aperçu et l'arrière-plan à la place des calques
        a->session()->addLayer();
        w.setTool(Tool::Crop);
        auto* rows = w.panel("layers")->findChild<QListWidget*>(QStringLiteral("cropPreviewRows"));
        QVERIFY(rows && rows->isHidden());
        w.tools().crop.classic = false;
        w.tools().cropDelete = true;
        const QPoint from = a->fromDoc({299, 199}).toPoint(), to = a->fromDoc({200, 150}).toPoint(); // le coin du cadre
        QTest::mousePress(a, Qt::LeftButton, {}, from);
        QTest::mouseMove(a, (from + to) / 2);
        QTest::mouseMove(a, to);
        QTest::mouseRelease(a, Qt::LeftButton, {}, to);
        QVERIFY(a->cropPending());
        QVERIFY(!rows->isHidden());
        QCOMPARE(rows->count(), 2);
        QVERIFY(!w.panel("layers")->findChild<QSpinBox*>(QStringLiteral("fill"))->isEnabled());
        QVERIFY(w.findChild<QTabWidget*>()->tabText(0).contains(QStringLiteral("Aperçu du recadrage")));
        // Le menu du panneau n'a plus que Groupe d'onglets (PhotoCraft #17661)
        const auto panelMenu = [&] {
            QWidget* at = w.panel("layers");
            while (at && !qobject_cast<ads::CDockWidget*>(at)) at = at->parentWidget();
            auto* menu = qobject_cast<ads::CDockWidget*>(at)->dockAreaWidget()->titleBar()->findChild<QToolButton*>(QStringLiteral("panelMenuButton"))->menu();
            emit menu->aboutToShow();
            const int count = static_cast<int>(menu->actions().size());
            emit menu->aboutToHide();
            return count;
        };
        QCOMPARE(panelMenu(), 1);
        a->cancelCrop();
        QVERIFY(panelMenu() > 5);
        QVERIFY(rows->isHidden());
        QVERIFY(w.panel("layers")->findChild<QSpinBox*>(QStringLiteral("fill"))->isEnabled());
        QVERIFY(!w.findChild<QTabWidget*>()->tabText(0).contains(QStringLiteral("Aperçu du recadrage")));
    }

    // Série 401 : pointeur de la Sélection de tranche (PhotoCraft #26587), place de la boîte Diffusion (#29478)
    void sliceSelectPointerAndDiffusePlace()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        Session* s = c->session();
        const uint32_t id = s->addSlice(QRect(60, 60, 120, 80), QStringLiteral("Tranche"));
        s->selectSlices({id});
        w.command(QStringLiteral("view.show.slices"))->setChecked(true);
        w.setTool(Tool::SliceSelect);
        const auto shape = [&](QPointF at) {
            const QPoint p = c->fromDoc(at).toPoint();
            QTest::mouseMove(c, p + QPoint(1, 1));
            QTest::mouseMove(c, p);
            return c->cursor().shape();
        };
        QCOMPARE(shape({120, 100}), Qt::BitmapCursor);
        QCOMPARE(shape({60, 60}), Qt::SizeFDiagCursor);
        QCOMPARE(shape({180, 100}), Qt::SizeHorCursor);
        QCOMPARE(shape({20, 20}), Qt::BitmapCursor);

        QPoint left;
        const auto diffuse = [&](const std::function<void(QDialog*)>& then) {
            QTimer::singleShot(200, &w, [&, then] {
                auto* box = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!box) return;
                then(box);
                box->reject();
            });
            w.command(QStringLiteral("filter.stylize.diffuse"))->trigger();
        };
        QSettings().remove(QStringLiteral("dialogs/diffusePlace"));
        diffuse([&](QDialog* box) { box->move(140, 130); left = box->pos(); });
        QCOMPARE(left, QPoint(140, 130));
        QPoint again;
        diffuse([&](QDialog* box) { again = box->pos(); });
        QCOMPARE(again, left);
    }

    // Série 402 : alerte des flèches sur un calque verrouillé (PhotoCraft #18130), Maj qui montre Ajouter (#18124), objet dynamique
    // du haut (#18464), point suivant après une suppression (#12769), qualité JPEG au clavier (#12423)
    void lockedNudgeShiftAddsAndTopSmartObject()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 40, 40}, {200, 0, 0, 255});
        s->doc().activeLayer()->locks = img::LockPosition;
        w.setTool(Tool::Move);
        c->setFocus();
        for (int k = 0; k < 2; ++k) QTest::keyClick(c, Qt::Key_Right);
        const auto boxes = c->findChildren<QMessageBox*>(QStringLiteral("lockedNudge"));
        QCOMPARE(boxes.size(), 1);
        QCOMPARE(s->doc().activeLayer()->x, 0);
        boxes[0]->accept();
        QTRY_VERIFY(!c->findChild<QMessageBox*>(QStringLiteral("lockedNudge")));
        s->doc().activeLayer()->locks = 0;

        // Maj sur l'image
        w.setTool(Tool::RectMarquee);
        QTest::qWait(50);
        const auto add = [&] {
            for (auto* b : w.findChildren<QToolButton*>())
                if (b->isVisible() && b->toolTip().startsWith(QStringLiteral("Ajouter à la sélection"))) return b->isChecked();
            return false;
        };
        QTest::mouseMove(c, c->fromDoc({100, 100}).toPoint());
        QTest::mouseMove(c, c->fromDoc({101, 101}).toPoint());
        QVERIFY(!add());
        QTest::keyPress(c, Qt::Key_Shift);
        QVERIFY(add());
        QCOMPARE(w.tools().selectionOp, img::Mask::Op::Replace);
        QTest::keyRelease(c, Qt::Key_Shift);
        QVERIFY(!add());

        // Un tracé enregistré : le point suivant celui qu'on supprime
        s->newPath(QStringLiteral("Tracé 1"));
        s->pathAt(0)->subpaths = img::rectShape(40, 40, 160, 120).subpaths;
        s->pathEdited(QStringLiteral("Tracé"));
        w.setTool(Tool::DeleteAnchorPoint);
        const auto corner = s->pathAt(0)->subpaths[0].knots[1].anchor, next = s->pathAt(0)->subpaths[0].knots[2].anchor;
        QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({corner.x, corner.y}).toPoint());
        QCOMPARE(s->pathAt(0)->subpaths[0].knots.size(), size_t(3));
        QCOMPARE(c->pathSelection(), (std::set<std::pair<int, int>>{{0, 1}}));
        QVERIFY(s->pathAt(0)->subpaths[0].knots[1].anchor == next);
        s->setActivePath(-1);

        // Deux objets dynamiques : celui du haut s'ouvre, même si l'autre est actif
        w.setTool(Tool::Move);
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        s->doc().activeLayer()->name = "Bas";
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 20, 20}, {0, 0, 200, 255});
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        s->doc().activeLayer()->name = "Haut";
        const int top = s->doc().active();
        s->setLayerSelection({top - 1, top}, top - 1);
        w.command(QStringLiteral("layer.smartObjects.editContents"))->trigger();
        QVERIFY(w.currentCanvas() != c);
        QVERIFY2(w.currentSession()->title().startsWith(QStringLiteral("Calque 2")), qPrintable(w.currentSession()->title())); // nommé à la conversion
    }
};

static const UiTestsIn<UiTest12> registered;

#include "test_12.moc"

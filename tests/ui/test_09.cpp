#include "common.h"

class UiTest09 : public UiTests {
    Q_OBJECT
private slots:
    void placePositionAndResolution()
    {
        MainWindow w;
        w.resize(1350, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* view = w.newDocument(400, 300, false);
        Session* s = view->session();
        const auto page = QRectF(0, 0, 400, 300);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto image = [&](int width, int height, int dpi) {
            img::Document source(width, height);
            source.resolution = dpi;
            source.addLayer("Source");
            source.layer(0).pixels.fillRect(source.bounds(), {110, 75, 35, 255});
            const QString file = dir.filePath(QStringLiteral("%1-%2-%3.imagine").arg(width).arg(height).arg(dpi));
            QString error;
            return Session(std::move(source), QStringLiteral("Test")).writeNative(file, error) ? file : QString();
        };
        const QString small = image(100, 60, 72), big = image(1000, 800, 72);
        const QString print = image(600, 300, 300), low = image(100, 60, 36);
        QVERIFY(!small.isEmpty() && !big.isEmpty() && !print.isEmpty() && !low.isEmpty());
        const auto place = [&](const QString& file, bool linked, QRectF expected, bool clearsSelection) {
            const auto selection = s->doc().selection();
            const auto before = s->history().index();
            w.placeFile(linked, file);
            QVERIFY(view->isTransforming());
            const auto box = shownBox(w.tools().transform);
            view->commitTransform();
            QCOMPARE(box, expected);
            QCOMPARE(s->doc().hasSelection(), !selection.empty() && !clearsSelection);
            QCOMPARE(s->history().index(), before + 1);
            const auto pose = img::smartPose(*s->doc().activeLayer());
            QVERIFY(pose);
            QCOMPARE(pose->m[2], expected.x());
            QCOMPARE(pose->m[5], expected.y());
            s->undo();
            QCOMPARE(s->doc().layerCount(), 1);
            QVERIFY(s->doc().selection() == selection);
        };
        view->zoomTo(1, {});
        view->centerOn(page.center());
        // Le fichier à 300 ppp entre sur la page après correction de sa taille physique.
        place(print, false, {128, 114, 144, 72}, false);
        place(print, true, {128, 114, 144, 72}, false);
        place(low, false, {150, 120, 100, 60}, false);
        QImage png(254, 127, QImage::Format_RGB32);
        png.setDotsPerMeterX(10000);
        png.setDotsPerMeterY(10000);
        png.fill(Qt::blue);
        const auto high = dir.filePath(QStringLiteral("254-ppp.png"));
        QVERIFY(png.save(high));
        place(high, false, {164, 132, 72, 36}, false);
        view->zoomTo(5, {});
        view->centerOn({147.5, 82});
        const auto visible = [&] { return page.intersected(view->visibleDocArea().boundingRect()).center(); };
        const auto around = [&](QPointF center) { return QRectF(center.x() - 50, center.y() - 30, 100, 60); };
        const QPointF target = visible();
        QVERIFY(target != page.center());
        place(small, false, around(target), false);
        place(small, true, around(target), false);
        place(big, false, {std::round(target.x() - 187.5), std::round(target.y() - 150), 375, 300}, false);
        // Une sélection rectangulaire nette prime seulement pour Importer et incorporer.
        s->selectMask(img::Mask::rect(400, 300, {300, 200, 80, 80}), QStringLiteral("Rectangle"));
        place(small, false, {290, 210, 100, 60}, true);
        place(small, true, around(target), false);
        w.placeFile(false, small);
        QVERIFY(!s->doc().hasSelection());
        view->cancelTransform();
        QCOMPARE(s->doc().selection().bounds(), (img::Rect{300, 200, 80, 80}));
        s->selectMask(img::Mask::ellipse(400, 300, 300, 200, 380, 280, true), QStringLiteral("Ellipse"));
        place(small, false, around(target), false);
        s->deselect();
        view->centerOn({35, 20});
        const auto clipped = visible();
        QVERIFY(clipped.x() > 35 && clipped.y() > 20);
        place(small, false, around(clipped), false);
        view->setViewAngle(25);
        place(small, false, {150, 120, 100, 60}, false);
        view->setViewAngle(0);
        // L’image doit déborder en largeur, sinon la vue la recentre.
        w.resize(1200, 800);
        QTRY_VERIFY(view->width() < 400 * (view->height() / 330.) - 20);
        view->zoomTo(view->height() / 330., {});
        view->centerOn({90. - view->width() / (2 * view->zoom()), 150.});
        const QRectF strip = page.intersected(view->visibleDocArea().boundingRect());
        QVERIFY(strip.width() < 400 && strip.height() == 300);
        place(small, false, {150, 120, 100, 60}, false);
    }

    void placeHalfPixel()
    {
        MainWindow w;
        w.resize(1350, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(400, 300, false);
        auto* s = c->session();
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto image = [&](int width, int height) {
            QImage source(width, height, QImage::Format_RGB32);
            // Qt ajoute par défaut la résolution de l'écran au PNG. On veut ici la taille en pixels.
            source.setDotsPerMeterX(2500);
            source.setDotsPerMeterY(2500);
            source.fill(Qt::red);
            for (int x = 1; x < width; x += 2)
                for (int y = 0; y < height; ++y) source.setPixelColor(x, y, Qt::blue);
            const auto path = dir.filePath(QStringLiteral("%1-%2.png").arg(width).arg(height));
            return source.save(path) ? path : QString();
        };
        const QString small = image(101, 61), even = image(100, 60), big = image(1000, 800);
        QVERIFY(!small.isEmpty() && !even.isEmpty() && !big.isEmpty());
        for (auto depth : {img::SampleType::U8, img::SampleType::U16, img::SampleType::F32}) {
            img::Document doc(400, 300);
            doc.color.format = {img::ColorMode::Rgb, depth};
            doc.addLayer("Pixels");
            s->replaceColors(std::move(doc), QStringLiteral("Document"));
            const auto check = [&](const QString& path, bool linked, QRectF box, double k) {
                w.placeFile(linked, path);
                QVERIFY(c->isTransforming());
                const QRectF placement = shownBox(w.tools().transform);
                const QPointF centre(w.tools().transform.x, w.tools().transform.y);
                c->commitTransform();
                QCOMPARE(placement, box);
                QCOMPARE(centre, QPointF(200, 150));
                const auto verify = [&](const img::Layer& l) {
                    const auto h = img::smartPose(l);
                    QVERIFY(l.smart && h);
                    QCOMPARE(!l.smart->linkedPath.empty(), linked);
                    QCOMPARE(h->m[0], k);
                    QCOMPARE(h->m[4], k);
                    QCOMPARE(h->m[2], box.x());
                    QCOMPARE(h->m[5], box.y());
                    const auto r = img::contentBounds(l);
                    QCOMPARE(r.x, qRound(box.x()));
                    QCOMPARE(r.y, qRound(box.y()));
                    if (k == 1) {
                        QCOMPARE(l.pixelAt(r.x, r.y), (img::Rgba8{255, 0, 0, 255}));
                        QCOMPARE(l.pixelAt(r.x + 1, r.y), (img::Rgba8{0, 0, 255, 255}));
                    }
                };
                verify(*s->doc().activeLayer());
                const auto bytes = img::encodeDocument(s->doc());
                std::string error;
                img::Document back(1, 1);
                QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), back, error));
                verify(*back.activeLayer());
                s->undo();
                QCOMPARE(s->doc().layerCount(), 1);
            };
            check(small, false, {149.5, 119.5, 101, 61}, 1);
            check(small, true, {149.5, 119.5, 101, 61}, 1);
            check(even, false, {150, 120, 100, 60}, 1);
            check(big, false, {12.5, 0, 375, 300}, 0.375);
        }
    }

    void linkedSmartObjects()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath(QStringLiteral("source liée.png"));
        const QString path = dir.filePath(QStringLiteral("projet.imagine"));
        const QDateTime start = QDateTime::currentDateTime().addSecs(-60);
        const auto paint = [&](Qt::GlobalColor color, int time) {
            QImage image(8, 8, QImage::Format_RGB32);
            image.fill(color);
            QFile f(file);
            return f.open(QIODevice::WriteOnly) && image.save(&f, "PNG") && f.flush()
                && f.setFileTime(start.addSecs(time), QFileDevice::FileModificationTime);
        };
        QVERIFY(paint(Qt::red, 0));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* view = w.newDocument(16, 16, true);
        w.placeFile(true, file);
        view->commitTransform();
        w.placeFile(true, file);
        view->commitTransform();
        QVERIFY(w.writeFile(view, path));
        const int last = view->session()->doc().active();
        w.command(QStringLiteral("file.close"))->trigger();

        // Un fichier changé pendant la fermeture est signalé, sans altérer la copie enregistrée.
        QVERIFY(paint(Qt::blue, 5));
        QVERIFY(w.openFile(path));
        Session* s = w.currentSession();
        const auto pixel = [&](int i) { return s->doc().layer(i).pixelAt(8, 8); };
        const auto state = [&] { return linkState(*s->doc().layer(last).smart); };
        const auto red = img::Rgba8{255, 0, 0, 255}, blue = img::Rgba8{0, 0, 255, 255}, green = img::Rgba8{0, 255, 0, 255};
        QVERIFY(last >= 1 && s->doc().layer(last).smart && s->doc().layer(last - 1).smart);
        QCOMPARE(state(), LinkState::Modified);
        QCOMPARE(pixel(last), red);
        QVERIFY(!s->isModified());
        w.command(QStringLiteral("window.arrange.newWindowForDocument"))->trigger();
        QCOMPARE(w.currentSession(), s);
        QTest::qWait(2200);
        QCOMPARE(pixel(last), red);
        QVERIFY(!s->isModified());
        w.updateLinkedContent(false);
        QCOMPARE(pixel(last), blue);
        QCOMPARE(pixel(last - 1), blue);
        QCOMPARE(state(), LinkState::UpToDate);

        // Au premier plan, les deux calques et les deux vues n'ajoutent qu'un état pour ce fichier.
        const int before = s->history().index();
        QVERIFY(paint(Qt::green, 10));
        QTRY_COMPARE_WITH_TIMEOUT(pixel(last), green, 6000);
        QCOMPARE(pixel(last - 1), green);
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(state(), LinkState::UpToDate);
        s->undo();
        QCOMPARE(pixel(last), blue);
        QCOMPARE(pixel(last - 1), blue);
        QCOMPARE(state(), LinkState::Modified);
        QTest::qWait(2300);
        QCOMPARE(pixel(last), blue);
        QCOMPARE(s->history().index(), before);

        // L'autre document a la main. Le passage au premier plan rattrape le changement.
        w.newDocument(12, 12, true);
        QVERIFY(paint(Qt::red, 15));
        QTest::qWait(2200);
        QCOMPARE(pixel(last), blue);
        w.findChild<DocumentArea*>()->tabs()->setCurrentIndex(0);
        QTRY_COMPARE_WITH_TIMEOUT(pixel(last), red, 6000);
        QCOMPARE(s->history().index(), before + 1);
        w.setStatusInfo(MainWindow::StatusInfo::SmartObjects);
        const auto* status = w.findChild<QLabel*>(QStringLiteral("statusInfo"));
        QVERIFY(status);
        const QString saved = file + QStringLiteral(".bak");
        QVERIFY(QFile::rename(file, saved));
        QTRY_COMPARE_WITH_TIMEOUT(status->text(), QStringLiteral("Objets dynamiques : 2 manquant(s), 0 modifié(s)"), 6000);
        QCOMPARE(pixel(last), red);
        QVERIFY(QFile::rename(saved, file));
        QTRY_COMPARE_WITH_TIMEOUT(status->text(), QStringLiteral("Objets dynamiques : 0 manquant(s), 0 modifié(s)"), 6000);
        QCOMPARE(s->history().index(), before + 1);

        // L'application qui remplace le fichier peut n'avoir écrit qu'un en-tête.
        {
            QFile f(file);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QCOMPARE(f.write("PNG"), 3);
        }
        QTRY_COMPARE_WITH_TIMEOUT(status->text(), QStringLiteral("Objets dynamiques : 0 manquant(s), 2 modifié(s)"), 6000);
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(pixel(last), red);
        QVERIFY(paint(Qt::green, 20));
        QTRY_COMPARE_WITH_TIMEOUT(pixel(last), green, 6000);
        QCOMPARE(s->history().index(), before + 2);
    }

    void smartObjects()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        Session* s = canvas->session();
        const auto label = [](Session* x) { return x->history().label(x->history().index()); };
        s->editLayers(
            [](img::Document& d) {
                const int i = d.addLayer("Rouge");
                d.layer(i).pixels.fillRect({10, 10, 8, 6}, {255, 0, 0, 255});
                return true;
            },
            QStringLiteral("Test"));
        const auto active = [&]() -> const img::Layer& { return *s->doc().activeLayer(); };
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        QVERIFY(cmd("layer.smartObjects.convertToSmartObject")->isEnabled() && cmd("filter.convertForSmartFilters")->isEnabled());
        QVERIFY(!cmd("layer.smartObjects.editContents")->isEnabled() && !cmd("layer.smartObjects.stackMode.mean")->isEnabled());

        // Convertir en objet dynamique : même image, le calque n'est plus modifiable directement
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        QVERIFY(active().smart);
        QCOMPARE(label(s), QStringLiteral("Convertir en objet dynamique"));
        QCOMPARE(active().pixelAt(12, 12), (img::Rgba8{255, 0, 0, 255}));
        QVERIFY(cmd("layer.smartObjects.editContents")->isEnabled() && !cmd("filter.convertForSmartFilters")->isEnabled());
        // Les pixels ne se modifient plus directement ; Inverser s'applique en filtre dynamique (PhotoCraft), pas Correspondance de la couleur
        QVERIFY(cmd("image.adjustments.invert")->isEnabled() && !cmd("image.adjustments.matchColor")->isEnabled());
        QVERIFY(cmd("layer.smartObjects.stackMode.none")->isChecked());
        QVERIFY(!cmd("layer.smartObjects.updateModifiedContent")->isEnabled() && cmd("layer.smartObjects.convertToLinked")->isEnabled());
        auto* file = w.findChild<QLabel*>(QStringLiteral("propertiesSmartFile"));
        QVERIFY(file && file->text() == QStringLiteral("Rouge.imagine"));

        // Transformation manuelle sans perte : doublé puis réduit de moitié, l'objet revient au pixel près
        const QImage before = s->render();
        {
            TransformState t;
            t.box = QRectF(0, 0, 10, 10);
            t.x = t.y = 5;
            t.scaleX = t.scaleY = 2;
            QVERIFY(canvas->repeatTransform(t));
            QCOMPARE(img::contentBounds(active()).w, 16);
            t.scaleX = t.scaleY = 0.5;
            QVERIFY(canvas->repeatTransform(t));
            QVERIFY(img::smartTransformIsIdentity(active()));
            QCOMPARE(s->render(), before);
        }

        // Modifier le contenu : le contenu s'ouvre dans un onglet ; l'enregistrer met l'objet à jour
        const qsizetype views = w.findChildren<CanvasWidget*>().size();
        cmd("layer.smartObjects.editContents")->trigger();
        QCOMPARE(w.findChildren<CanvasWidget*>().size(), views + 1);
        Session* child = w.currentSession();
        QVERIFY(child != s && child->smartParent() == s && child->title() == QStringLiteral("Rouge.imagine"));
        cmd("image.adjustments.invert")->trigger();
        QVERIFY(child->isModified());
        cmd("file.save")->trigger();
        QVERIFY(!child->isModified());
        QCOMPARE(label(s), QStringLiteral("Mettre à jour les objets dynamiques"));
        QCOMPARE(active().pixelAt(12, 12), (img::Rgba8{0, 255, 255, 255}));
        cmd("file.close")->trigger();
        QCOMPARE(w.currentSession(), s);

        // Mode d'empilement : coché selon l'objet
        cmd("layer.smartObjects.stackMode.maximum")->trigger();
        QVERIFY(active().smart->stackMode == img::StackStat::Maximum && cmd("layer.smartObjects.stackMode.maximum")->isChecked());
        QCOMPARE(label(s), QStringLiteral("Rendu de la pile d'images Maximum")); // PhotoCraft #18295
        cmd("layer.smartObjects.stackMode.none")->trigger();
        QVERIFY(!active().smart->stackMode && cmd("layer.smartObjects.stackMode.none")->isChecked());

        // Nouvel objet dynamique par Copier : un contenu à lui
        const uint64_t id = active().smart->contentsId;
        cmd("layer.smartObjects.newSmartObjectViaCopy")->trigger();
        QVERIFY(active().smart && active().smart->contentsId != id && active().name == "Rouge copie");

        // Exporter le contenu, puis Remplacer le contenu par une image verte : étirée au même cadre
        const QString exported = dir.filePath(QStringLiteral("contenu.png"));
        w.exportSmartContents(exported);
        QCOMPARE(QImage(exported).size(), QSize(8, 6));
        QVERIFY(cmd("layer.smartObjects.exportContents")->isEnabled());
        {
            // Avec un autre calque choisi, la commande est grisée et ne fait rien (PhotoCraft #27007)
            const int at = s->doc().active();
            s->selectLayerRange(at - 1, {at, at - 1});
            QVERIFY(!cmd("layer.smartObjects.exportContents")->isEnabled());
            w.exportSmartContents(dir.filePath(QStringLiteral("refus.png")));
            QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("refus.png"))));
            s->selectLayerRange(at, {at});
            // Le contenu enregistré avec une autre zone de travail remplit l'ancien cadre (PhotoCraft #27064)
            const img::Rect frame = img::contentBounds(active());
            cmd("layer.smartObjects.editContents")->trigger();
            Session* inside = w.currentSession();
            QVERIFY(inside != s && inside->smartParent() == s);
            inside->doc().layer(0).pixels.fillRect({-40, -40, 100, 100}, {0, 0, 255, 255});
            inside->crop(QRect(0, 0, 16, 6), true, QStringLiteral("Taille"), {});
            cmd("file.save")->trigger();
            cmd("file.close")->trigger();
            QCOMPARE(w.currentSession(), s);
            QCOMPARE(active().smart->contents->width(), 16);
            QCOMPARE(img::contentBounds(active()), frame);
        }
        QImage green(4, 4, QImage::Format_RGB32);
        green.fill(Qt::green);
        QVERIFY(green.save(dir.filePath(QStringLiteral("vert.png"))));
        w.replaceSmartContents(dir.filePath(QStringLiteral("vert.png")));
        QCOMPARE(label(s), QStringLiteral("Remplacer le contenu"));
        QCOMPARE(img::contentBounds(active()), (img::Rect{10, 10, 8, 6}));
        QCOMPARE(active().name, std::string("vert copie")); // « Rouge » était le nom de l'ancien fichier (PhotoCraft #31772)
        QCOMPARE(active().pixelAt(13, 12).g, uint8_t(255));

        // Convertir en objet lié ne lie que ce calque : une copie qui partageait son contenu le garde, ainsi que sa fenêtre
        // de contenu ouverte depuis l'un ou l'autre (PhotoCraft #26917)
        {
            const int one = s->doc().active(), at = s->history().index();
            const uint64_t shared = active().smart->contentsId;
            QVERIFY(s->duplicateLayer(QStringLiteral("Double")));
            const int two = s->doc().active();
            QCOMPARE(active().smart->contentsId, shared);
            cmd("layer.smartObjects.editContents")->trigger();
            Session* inside = w.currentSession();
            QVERIFY(inside != s);
            for (int k = 0; k < w.documentArea()->tabs()->count() && w.currentSession() != s; ++k) w.documentArea()->tabs()->setCurrentIndex(k);
            QCOMPARE(w.currentSession(), s);
            const QString alone = dir.filePath(QStringLiteral("seul.png"));
            const int states = s->history().index();
            w.convertToLinked(alone);
            QCOMPARE(s->history().index(), states + 1);
            QVERIFY(!s->doc().layer(two).smart->linkedPath.empty() && s->doc().layer(two).smart->contentsId != shared);
            QVERIFY(s->doc().layer(one).smart->linkedPath.empty() && s->doc().layer(one).smart->contentsId == shared);
            const auto kept = s->doc().layer(two).pixelAt(13, 12);
            for (int k = 0; k < w.documentArea()->tabs()->count() && w.currentSession() != inside; ++k) w.documentArea()->tabs()->setCurrentIndex(k);
            cmd("image.adjustments.invert")->trigger();
            cmd("file.save")->trigger();
            cmd("file.close")->trigger();
            QCOMPARE(w.currentSession(), s);
            QCOMPARE(s->doc().layer(two).pixelAt(13, 12), kept);
            QCOMPARE(s->doc().layer(one).pixelAt(13, 12).g, uint8_t(0));
            while (s->history().index() > at) s->undo();
            QCOMPARE(s->doc().active(), one);
        }
        // Convertir en objet lié, puis le fichier change : Mettre à jour le contenu modifié le relit
        const QString linkPath = dir.filePath(QStringLiteral("lien.png"));
        w.convertToLinked(linkPath);
        QVERIFY(!active().smart->linkedPath.empty() && QFileInfo::exists(linkPath));
        QVERIFY(cmd("layer.smartObjects.updateModifiedContent")->isEnabled() && cmd("layer.smartObjects.embedAllLinked")->isEnabled());
        QVERIFY(!cmd("layer.smartObjects.exportContents")->isEnabled()); // un objet lié a déjà son fichier
        QImage blue(4, 4, QImage::Format_RGB32);
        blue.fill(Qt::blue);
        QVERIFY(blue.save(linkPath));
        cmd("layer.smartObjects.updateModifiedContent")->trigger();
        QCOMPARE(active().pixelAt(13, 12).b, uint8_t(255));
        QCOMPARE(file->isVisible() ? w.findChild<QLabel*>(QStringLiteral("propertiesSmartFile"))->text() : linkPath, linkPath);
        // Etat du lien : à jour, modifié (le retour dans l'application le met à jour), manquant ; filtre du panneau Calques
        auto* panel = w.findChild<LayersPanel*>();
        QVERIFY(panel);
        QCOMPARE(linkState(*active().smart), LinkState::UpToDate);
        panel->setFilterOn(true);
        panel->setFilter(LayersPanel::Filter::SmartObject);
        QVERIFY(panel->smartButton(0)->isEnabled() && panel->smartButton(4)->isEnabled());
        panel->smartButton(0)->setChecked(true);
        auto* list = panel->findChild<QListWidget*>();
        QVERIFY(list);
        QCOMPARE(list->count(), 1);
        panel->smartButton(0)->setChecked(false);
        panel->smartButton(3)->setChecked(true);
        QCOMPARE(list->count(), 1); // l'objet incorporé « Rouge »
        panel->smartButton(3)->setChecked(false);
        panel->setFilterOn(false);
        QTest::qWait(20);
        QImage white(4, 4, QImage::Format_RGB32);
        white.fill(Qt::white);
        QVERIFY(white.save(linkPath));
        {
            QFile f(linkPath);
            QVERIFY(f.open(QIODevice::ReadWrite) && f.setFileTime(QDateTime::currentDateTime().addSecs(5), QFileDevice::FileModificationTime));
        }
        QCOMPARE(linkState(*active().smart), LinkState::Modified);
        QTRY_COMPARE_WITH_TIMEOUT(linkState(*active().smart), LinkState::UpToDate, 6000);
        QCOMPARE(active().pixelAt(13, 12), (img::Rgba8{255, 255, 255, 255}));
        QCOMPARE(label(s), QStringLiteral("Mettre à jour les objets dynamiques"));
        QVERIFY(QFile::rename(linkPath, linkPath + QStringLiteral(".bak")));
        QCOMPARE(linkState(*active().smart), LinkState::Missing);
        w.setStatusInfo(MainWindow::StatusInfo::SmartObjects);
        QTRY_COMPARE_WITH_TIMEOUT(w.statusInfoText(), QStringLiteral("Objets dynamiques : 1 manquant(s), 0 modifié(s)"), 6000);
        QVERIFY(QFile::rename(linkPath + QStringLiteral(".bak"), linkPath));
        cmd("layer.smartObjects.convertToEmbedded")->trigger();
        QVERIFY(active().smart->linkedPath.empty() && cmd("layer.smartObjects.embedAllLinked")->isEnabled()); // dès un objet (PhotoCraft #18459)

        // Convertir en calques : un calque de pixels à la place de l'objet (l'objet est à l'échelle : la transformation
        // est gardée sans question, comme après Oui et « Ne plus afficher »)
        QSettings().setValue(QStringLiteral("dialogs/convertToLayersRetainSkip"), true);
        cmd("layer.smartObjects.convertToLayers")->trigger();
        QVERIFY(!active().smart && active().name == "vert copie" && active().pixelAt(13, 12).b == 255);
        s->undo();
        // Avec un filtre dynamique, la question : Annuler ne change rien, Oui retenu garde le filtre sans redemander
        s->editLayers([](img::Document& d) {
            return img::editSmartFilters(d.layer(d.active()), d.bounds(), [](img::SmartObject& sm) {
                img::SmartFilter f;
                f.name = "Vert";
                f.fn = [](img::Plane& p, const img::Rect& r, const img::Mask&) { p.pixels.fillRect(r.translated(-p.x, -p.y), {0, 255, 0, 255}); return r; };
                sm.filters = {f};
            });
        }, QStringLiteral("Filtre"));
        for (const bool yes : {false, true}) {
            QTimer::singleShot(0, &w, [yes] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box && box->objectName() == QStringLiteral("convertToLayersBox"));
                if (!yes) return box->reject();
                box->checkBox()->setChecked(true);
                box->button(QMessageBox::Yes)->click();
            });
            cmd("layer.smartObjects.convertToLayers")->trigger();
            QCOMPARE(!active().smart, yes);
        }
        QCOMPARE(active().pixelAt(13, 12), (img::Rgba8{0, 255, 0, 255}));
        s->undo();
        cmd("layer.smartObjects.convertToLayers")->trigger();
        QVERIFY(!active().smart);
        s->undo();
        s->undo();
        for (const char* key : {"dialogs/convertToLayersSkip", "dialogs/convertToLayersKeep"}) QSettings().remove(QLatin1String(key));
        // Objet mis à l'échelle : la question de la transformation ; Non garde la taille du contenu (PhotoCraft #18468)
        QSettings().remove(QStringLiteral("dialogs/convertToLayersRetainSkip"));
        {
            QVERIFY(img::placementTransforms(active()));
            const int width = active().smart->contents->width();
            bool asked = false;
            QTimer::singleShot(0, &w, [&asked] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box && box->objectName() == QStringLiteral("convertToLayersRetainBox"));
                asked = true;
                box->button(QMessageBox::No)->click();
            });
            cmd("layer.smartObjects.convertToLayers")->trigger();
            QVERIFY(asked && !active().smart);
            QCOMPARE(img::contentBounds(active()).w, width);
            s->undo();
            QVERIFY(active().smart);
        }
        // Pixelliser
        cmd("layer.rasterize.smartObject")->trigger();
        QVERIFY(!active().smart);
        s->undo();
        QVERIFY(active().smart);

        // Enregistrement : l'objet est relu avec son contenu
        const QString saved = dir.filePath(QStringLiteral("objets.imagine"));
        QVERIFY(w.writeFile(canvas, saved));
        QVERIFY(w.openFile(saved, QStringLiteral("imagine"))); // le format nommé : une seconde copie, pas l'onglet déjà ouvert
        Session* reopened = w.currentSession();
        QVERIFY(reopened != s && reopened->doc().activeLayer()->smart && reopened->doc().activeLayer()->smart->contents->width() == 4);
        cmd("file.close")->trigger();
        QCOMPARE(w.currentSession(), s);

        // Importer et incorporer : centré, réduit pour tenir ; Echap retire l'objet, Entrée le garde
        QImage big(200, 100, QImage::Format_RGB32);
        big.fill(Qt::yellow);
        const QString bigPath = dir.filePath(QStringLiteral("grand.png"));
        QVERIFY(big.save(bigPath));
        const int count = s->doc().layerCount();
        w.placeFile(false, bigPath);
        QVERIFY(canvas->isTransforming() && s->doc().layerCount() == count + 1);
        canvas->cancelTransform();
        QCOMPARE(s->doc().layerCount(), count);
        w.placeFile(false, bigPath);
        canvas->commitTransform();
        QCOMPARE(s->doc().layerCount(), count + 1);
        QVERIFY(active().smart && active().name == "grand");
        // 200 × 100 réduit à 30 % : 60 × 30, centré (le bord adouci peut déborder d'un pixel)
        QVERIFY(img::contentBounds(active()).x == 0 && std::abs(img::contentBounds(active()).w - 60) <= 1);
        QVERIFY(std::abs(img::contentBounds(active()).y - 5) <= 1 && std::abs(img::contentBounds(active()).h - 30) <= 1);
        // Importer et lier : l'objet est lié au fichier
        w.placeFile(true, bigPath);
        canvas->commitTransform();
        QVERIFY(active().smart && active().smart->linkedPath == QFileInfo(bigPath).absoluteFilePath().toStdString());
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/objets-dynamiques.png"));
        }
        // Enregistrer le fichier lié met à jour l'objet dans les documents ouverts
        w.openFile(bigPath);
        cmd("image.adjustments.invert")->trigger();
        cmd("file.save")->trigger();
        QVERIFY(w.currentSession() != s);
        QCOMPARE(active().pixelAt(30, 20).b, uint8_t(255)); // le jaune inversé : bleu
        cmd("file.close")->trigger();

        // Ouvrir en tant qu'objet dynamique : un document de la taille du fichier, un seul calque, l'objet
        w.openAsSmartObject(bigPath);
        Session* opened = w.currentSession();
        QVERIFY(opened != s && opened->doc().width() == 200 && opened->doc().layerCount() == 1);
        QVERIFY(opened->doc().layer(0).smart && opened->doc().layer(0).name == "grand" && opened->title() == QStringLiteral("grand-1"));
        opened->markSaved({});
        cmd("file.close")->trigger();
        s->markSaved({});
    }

    void layerComps()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        auto* panel = w.findChild<LayerCompsPanel*>();
        QVERIFY(panel);
        QCOMPARE(panel->list()->count(), 1); // Dernier état du document
        QVERIFY(!w.command(QStringLiteral("file.export.layerCompsToFiles"))->isEnabled());
        s->newLayer(QStringLiteral("Rouge"), 0, img::BlendMode::Normal, 100, false, std::nullopt);
        const int red = d.active();
        d.layer(red).pixels.fillRect({10, 10, 20, 20}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 200, 100));
        s->commit(QStringLiteral("Remplir"));
        const auto accept = [&](std::function<void(QDialog*)> set = {}) {
            QTimer::singleShot(0, &w, [set] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    if (set) set(dlg);
                    dlg->accept();
                }
            });
        };
        // Créer une composition de calques : la boîte, le nom proposé
        accept([](QDialog* dlg) {
            QCOMPARE(dlg->objectName(), QStringLiteral("layerCompOptionsDialog"));
            QCOMPARE(dlg->findChild<QLineEdit*>(QStringLiteral("compName"))->text(), QStringLiteral("Composition de calques 1"));
            dlg->findChild<QPlainTextEdit*>(QStringLiteral("compComment"))->setPlainText(QStringLiteral("visible"));
        });
        panel->findChild<QToolButton*>(QStringLiteral("compNew"))->click();
        QCOMPARE(d.comps.list.size(), size_t(1));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Nouvelle composition de calques"));
        QCOMPARE(panel->list()->count(), 2);
        QVERIFY(w.command(QStringLiteral("file.export.layerCompsToFiles"))->isEnabled());
        // Deuxième disposition : le calque caché et déplacé
        s->setLayerVisible(red, false);
        d.moveLayerBy(red, 50, 0);
        s->commit(QStringLiteral("Déplacer"));
        accept();
        panel->newComp();
        QCOMPARE(d.comps.list.size(), size_t(2));
        // Appliquer la précédente (boucle), puis la suivante
        panel->findChild<QToolButton*>(QStringLiteral("compPrevious"))->click();
        QVERIFY(d.layer(red).visible);
        QCOMPARE(img::contentBounds(d.layer(red)).x, 10);
        QCOMPARE(d.comps.lastApplied, d.comps.list[0].id);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Appliquer la composition de calques"));
        panel->findChild<QToolButton*>(QStringLiteral("compNext"))->click();
        QVERIFY(!d.layer(red).visible);
        QCOMPARE(img::contentBounds(d.layer(red)).x, 60);
        // La case de gauche d'une ligne applique sa composition
        QListWidget* list = panel->list();
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualItemRect(list->item(1)).center() - QPoint(list->visualItemRect(list->item(1)).width() / 2 - 8, 0));
        QVERIFY(d.layer(red).visible);
        QCOMPARE(d.comps.lastApplied, d.comps.list[0].id);
        // Annuler : la composition suivante revient
        s->undo();
        QVERIFY(!d.layer(red).visible);
        // Mettre à jour la visibilité de la composition choisie
        list->setCurrentRow(1);
        s->setLayerVisible(red, true);
        panel->findChild<QToolButton*>(QStringLiteral("compUpdateVisibility"))->click();
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Mettre à jour la visibilité"));

        // Compositions de calques vers fichiers : un PNG par composition, rang et commentaire dans le nom
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const uint32_t applied = d.comps.lastApplied;
        const bool shown = d.layer(red).visible;
        const int before = s->history().index();
        QTimer closer;
        connect(&closer, &QTimer::timeout, &w, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        closer.start(20);
        accept([&](QDialog* dlg) {
            QCOMPARE(dlg->objectName(), QStringLiteral("layerCompsToFilesDialog"));
            dlg->findChild<QLineEdit*>(QStringLiteral("compsDir"))->setText(dir.path());
            dlg->findChild<QLineEdit*>(QStringLiteral("compsPrefix"))->setText(QStringLiteral("doc"));
            auto* type = dlg->findChild<QComboBox*>(QStringLiteral("compsType"));
            type->setCurrentIndex(type->findData(QStringLiteral("tga")));
            QVERIFY(dlg->findChild<QComboBox*>("compsTgaBits")->isVisible());
            type->setCurrentIndex(type->findData(QStringLiteral("png8")));
            QVERIFY(dlg->findChild<QCheckBox*>("compsPngTransparency")->isVisible());
            type->setCurrentIndex(type->findData(QStringLiteral("png")));
        });
        w.command(QStringLiteral("file.export.layerCompsToFiles"))->trigger();
        closer.stop();
        const QImage first(dir.filePath(QStringLiteral("doc_0000_Composition-de-calques-1_visible.png")));
        const QImage second(dir.filePath(QStringLiteral("doc_0001_Composition-de-calques-2.png")));
        QCOMPARE(first.size(), QSize(200, 100));
        QCOMPARE(first.pixelColor(15, 15), QColor(Qt::red));
        QCOMPARE(second.pixelColor(15, 15), QColor(Qt::white)); // calque caché dans la deuxième
        // Le document reste sur la dernière composition exportée, un état d'historique pour chacune
        QCOMPARE(d.comps.lastApplied, d.comps.list.back().id);
        QCOMPARE(d.layer(red).visible, false);
        QCOMPARE(s->history().index(), before + 2);
        s->undo();
        s->undo();
        QCOMPARE(d.comps.lastApplied, applied);
        QCOMPARE(d.layer(red).visible, shown);
        // Supprimer
        list->setCurrentRow(2);
        // La question : Non garde la composition, et « Ne plus afficher » ne compte qu'avec Oui (PhotoCraft #30484)
        QSettings().remove(QStringLiteral("dialogs/deleteLayerCompSkip"));
        const auto remove = [&](bool yes) {
            QTimer::singleShot(0, &w, [yes] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                QCOMPARE(box->objectName(), QStringLiteral("deleteCompPrompt"));
                box->checkBox()->setChecked(true);
                box->button(yes ? QMessageBox::Yes : QMessageBox::No)->click();
            });
            panel->findChild<QToolButton*>(QStringLiteral("compDelete"))->click();
        };
        const size_t comps = d.comps.list.size();
        remove(false);
        QCOMPARE(d.comps.list.size(), comps);
        QVERIFY(!QSettings().value(QStringLiteral("dialogs/deleteLayerCompSkip")).toBool());
        remove(true);
        QCOMPARE(d.comps.list.size(), size_t(1));
        QCOMPARE(panel->selectedComp(), 0u); // rien n'est choisi à sa place, puis la composition appliquée l'est
        panel->applyComp(d.comps.list.front().id);
        QCOMPARE(panel->selectedComp(), d.comps.list.front().id);
        QVERIFY(QSettings().value(QStringLiteral("dialogs/deleteLayerCompSkip")).toBool());
        QSettings().remove(QStringLiteral("dialogs/deleteLayerCompSkip"));
    }

    void artboardExport()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        QVERIFY(!w.command(QStringLiteral("file.export.artboardsToFiles"))->isEnabled()); // pas de plan
        QVERIFY(!w.command(QStringLiteral("file.export.artboardsToPdf"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("view.fitArtboardOnScreen"))->isEnabled());
        // Deux plans, le second au-dessus et noir
        const auto run = [&](const char* id, std::function<void(QDialog*)> set = {}) {
            QTimer::singleShot(0, &w, [set] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    if (set) set(dlg);
                    dlg->accept();
                }
            });
            w.command(QLatin1String(id))->trigger();
        };
        run("layer.new.artboard");
        run("layer.new.artboard", [](QDialog* dlg) {
            dlg->findChild<QComboBox*>(QStringLiteral("artboardDialogBackground"))->setCurrentIndex(1); // Noir
        });
        QVERIFY(w.command(QStringLiteral("file.export.artboardsToFiles"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("view.fitArtboardOnScreen"))->isEnabled());
        // Affichage › Ajuster le plan de travail à l'écran : le plan actif (le second, à droite) au centre de la vue
        w.command(QStringLiteral("view.fitArtboardOnScreen"))->trigger();
        const img::Rect r = d.layer(d.active()).artboard->rect;
        const QPointF centre = canvas->fromDoc(QPointF(r.x + r.w / 2.0, r.y + r.h / 2.0));
        // (à quelques pixels près : la hauteur de la vue peut changer après le zoom)
        QVERIFY(std::abs(centre.x() - canvas->width() / 2.0) < 10 && std::abs(centre.y() - canvas->height() / 2.0) < 10);
        QVERIFY(canvas->zoom() > 4); // le plan de 200 × 100 remplit la vue

        // Repères de plan de travail : un repère dans le second plan (300..500), un hors des plans
        s->setGuides({{true, 350, {}}, {true, 250, {}}}, QStringLiteral("Repères"));
        QVERIFY(canvas->guidePlace(d.guides[0]) && canvas->guidePlace(d.guides[1]));
        w.command(QStringLiteral("view.show.artboardGuides"))->setChecked(false);
        QVERIFY(!canvas->guidePlace(d.guides[0]) && canvas->guidePlace(d.guides[1]));
        w.command(QStringLiteral("view.show.canvasGuides"))->setChecked(false);
        QVERIFY(!canvas->guidePlace(d.guides[1]));
        w.command(QStringLiteral("view.show.all"))->trigger();
        QVERIFY(canvas->guidePlace(d.guides[0]) && canvas->guidePlace(d.guides[1]));
        // Repères commande ses deux sortes (PhotoCraft 0b5b557489) : aucune, la zone de travail, les deux
        QAction* guides = w.command(QStringLiteral("view.show.guides"));
        const auto states = [&] { return std::pair(w.command(QStringLiteral("view.show.canvasGuides"))->isChecked(), w.command(QStringLiteral("view.show.artboardGuides"))->isChecked()); };
        guides->trigger();
        QVERIFY(states() == std::pair(false, false) && !guides->isChecked());
        guides->trigger();
        QVERIFY(states() == std::pair(true, false) && guides->isChecked());
        guides->trigger();
        QVERIFY(states() == std::pair(true, true));
        s->setGuides({{true, 250, {}}}, QStringLiteral("Repères")); // aucun repère de plan : la zone de travail seule
        guides->trigger();
        QVERIFY(states() == std::pair(false, true) && !guides->isChecked());
        guides->trigger();
        QVERIFY(states() == std::pair(true, true) && guides->isChecked());
        s->undo();
        // Effacer les repères du plan de travail sélectionné
        QVERIFY(w.command(QStringLiteral("view.clearSelectedArtboardGuides"))->isEnabled());
        w.command(QStringLiteral("view.clearSelectedArtboardGuides"))->trigger();
        QCOMPARE(d.guides.size(), size_t(1));
        QCOMPARE(d.guides[0].position, 250.0);
        QVERIFY(!w.command(QStringLiteral("view.clearSelectedArtboardGuides"))->isEnabled());

        // Exporter sous montre la réunion des plans, sans le vide que le canevas garde autour, et écrit chaque plan à part
        {
            Session wide(d, QStringLiteral("Plans"));
            wide.doc().setSize(d.width() + 100, d.height() + 40);
            ExportAsDialog dlg(&w, &wide);
            QCOMPARE(dlg.findChild<QSpinBox*>(QStringLiteral("exportWidth"))->value(), d.width());
            QImage out;
            dlg.encoded(1, &out);
            QCOMPARE(out.size(), QSize(200, 100));
        }

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // Le message de fin de l'export se ferme tout seul
        QTimer closer;
        connect(&closer, &QTimer::timeout, &w, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        closer.start(20);
        // Plans de travail vers fichiers… : PNG-24, un fichier par plan, « <préfixe><nom> » avec des tirets
        run("file.export.artboardsToFiles", [&](QDialog* dlg) {
            QCOMPARE(dlg->objectName(), QStringLiteral("artboardsToFilesDialog"));
            dlg->findChild<QLineEdit*>(QStringLiteral("artboardsDir"))->setText(dir.path());
            dlg->findChild<QLineEdit*>(QStringLiteral("artboardsPrefix"))->setText(QStringLiteral("doc_"));
            auto* type = dlg->findChild<QComboBox*>(QStringLiteral("artboardsType"));
            type->setCurrentIndex(type->findData(QStringLiteral("tga")));
            QVERIFY(dlg->findChild<QComboBox*>("artboardsTgaBits")->isVisible());
            type->setCurrentIndex(type->findData(QStringLiteral("png8")));
            QVERIFY(dlg->findChild<QCheckBox*>("artboardsPngTransparency")->isVisible());
            type->setCurrentIndex(type->findData(QStringLiteral("png")));
            dlg->findChild<QCheckBox*>(QStringLiteral("artboardsSelected"))->setChecked(false);
            dlg->findChild<QRadioButton*>(QStringLiteral("artboardsContentOnly"))->setChecked(true);
        });
        const QImage first(dir.filePath(QStringLiteral("doc_Plan-de-travail-1.png")));
        const QImage second(dir.filePath(QStringLiteral("doc_Plan-de-travail-2.png")));
        QCOMPARE(first.size(), QSize(200, 100));
        QCOMPARE(first.pixelColor(10, 10), QColor(Qt::white));
        QCOMPARE(second.pixelColor(10, 10), QColor(Qt::black));
        // Exporter les plans de travail sélectionnés, sans l'arrière-plan, avec le nom du plan
        run("file.export.artboardsToFiles", [&](QDialog* dlg) {
            dlg->findChild<QLineEdit*>(QStringLiteral("artboardsDir"))->setText(dir.path());
            dlg->findChild<QLineEdit*>(QStringLiteral("artboardsPrefix"))->setText(QStringLiteral("sel_"));
            dlg->findChild<QCheckBox*>(QStringLiteral("artboardsSelected"))->setChecked(true);
            dlg->findChild<QCheckBox*>(QStringLiteral("artboardsBackground"))->setChecked(false);
            dlg->findChild<QCheckBox*>(QStringLiteral("artboardsName"))->setChecked(true);
        });
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("sel_Plan-de-travail-1.png"))));
        const QImage named(dir.filePath(QStringLiteral("sel_Plan-de-travail-2.png")));
        QCOMPARE(named.size(), QSize(200 + 2 * 15, 100 + 2 * 15)); // bordure de (200 + 100) / 20 px
        QCOMPARE(named.pixelColor(2, named.height() - 2), QColor(Qt::white)); // extension blanche
        QCOMPARE(named.pixelColor(20, 20), QColor(Qt::black)); // fond noir gardé
        // Plans de travail en PDF… : un document à plusieurs pages, puis un par plan
        run("file.export.artboardsToPdf", [&](QDialog* dlg) {
            QCOMPARE(dlg->objectName(), QStringLiteral("artboardsToPdfDialog"));
            dlg->findChild<QLineEdit*>(QStringLiteral("artboardsDir"))->setText(dir.path());
            dlg->findChild<QLineEdit*>(QStringLiteral("artboardsPrefix"))->setText(QStringLiteral("livre"));
            dlg->findChild<QCheckBox*>(QStringLiteral("artboardsSelected"))->setChecked(false);
            dlg->findChild<QRadioButton*>(QStringLiteral("artboardsMultiPage"))->setChecked(true);
        });
        QFile pdf(dir.filePath(QStringLiteral("livre.pdf")));
        QVERIFY(pdf.open(QIODevice::ReadOnly));
        const QByteArray bytes = pdf.readAll();
        QVERIFY(bytes.startsWith("%PDF") && bytes.contains("/Count 2") && bytes.contains("/DCTDecode"));
        const QByteArray media = "/MediaBox [0 0 " + QByteArray::number(std::round(200 * 72000.0 / d.resolution) / 1000) + ' ';
        QVERIFY2(bytes.contains(media), media.constData()); // à la résolution du document
        {
            // Le profil du document décrit les pages et choisit la version du PDF ; un profil qu'un PDF ne peut pas tenir est dit (PhotoCraft #13653)
            const auto before = d.color.profile;
            ArtboardExportOptions o;
            o.dir = dir.path();
            const auto exported = [&](std::vector<uint8_t> icc, bool include, QStringList& notes) {
                d.color.setProfile(img::IccProfile::parse(icc));
                o.prefix = QStringLiteral("profil");
                o.icc = include;
                notes.clear();
                QFile file(exportArtboardsToPdf(w.currentSession(), o, nullptr, &notes).value(0));
                return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
            };
            const std::vector<uint8_t> p3 = img::IccProfile::builtin("display-p3")->bytes();
            std::vector<uint8_t> abstract = p3;
            std::copy_n("abst", 4, abstract.begin() + 12);
            QStringList notes;
            QByteArray out = exported(p3, true, notes);
            QVERIFY(out.startsWith("%PDF-2.0") && out.contains("/ICCBased") && out.contains("/ID [<") && notes.isEmpty());
            out = exported(abstract, true, notes);
            QVERIFY(out.startsWith("%PDF-1.4") && !out.contains("/ICCBased"));
            QCOMPARE(notes, QStringList{QStringLiteral("Le profil ICC du document n'a pas pu être incorporé au PDF.")});
            out = exported(abstract, false, notes);
            QVERIFY(out.startsWith("%PDF-1.4") && notes.isEmpty());
            d.color.setProfile(before);
        }
        if (img::pdfImportAvailable()) {
            // Inverser l'ordre des pages ; une destination absente n'est pas créée et garde la boîte ouverte
            const QString missing = dir.filePath(QStringLiteral("absent"));
            run("file.export.artboardsToPdf", [&](QDialog* dlg) {
                QCOMPARE(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("artboardsQuality"))->value(), 8.0);
                auto* reverse = dlg->findChild<QCheckBox*>(QStringLiteral("artboardsReverse"));
                QVERIFY(!reverse->isChecked());
                reverse->setChecked(true);
                dlg->findChild<QLineEdit*>(QStringLiteral("artboardsDir"))->setText(missing);
                dlg->findChild<QLineEdit*>(QStringLiteral("artboardsPrefix"))->setText(QStringLiteral("inverse"));
                // La boîte revient après le message : cherchée jusqu'à ce qu'elle soit là (lent sous ASan)
                auto* retry = new QTimer(&w);
                connect(retry, &QTimer::timeout, &w, [&, retry] {
                    auto* again = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    if (!again || again->objectName() != QLatin1String("artboardsToPdfDialog")) return;
                    retry->stop();
                    again->findChild<QLineEdit*>(QStringLiteral("artboardsDir"))->setText(dir.path());
                    again->accept();
                });
                retry->start(50);
            });
            QVERIFY(!QFileInfo::exists(missing));
            QVERIFY(w.openFile(dir.filePath(QStringLiteral("inverse.pdf"))));
            const img::Document& back = w.currentSession()->doc();
            QCOMPARE(back.layerCount(), 4);
            const auto red = [&](int board) { return img::renderArtboard(back, board, false, true).at(4 * 50); };
            QVERIFY(red(1) < 10 && red(3) > 245); // le plan noir d'abord
            w.closeDocumentView(w.currentCanvas());
            QCOMPARE(w.currentCanvas(), canvas);
        }
        run("file.export.artboardsToPdf", [&](QDialog* dlg) {
            dlg->findChild<QLineEdit*>(QStringLiteral("artboardsDir"))->setText(dir.path());
            dlg->findChild<QLineEdit*>(QStringLiteral("artboardsPrefix"))->setText(QStringLiteral("p "));
            dlg->findChild<QRadioButton*>(QStringLiteral("artboardsPerArtboard"))->setChecked(true);
            auto* enc = dlg->findChild<QComboBox*>(QStringLiteral("artboardsEncoding"));
            enc->setCurrentIndex(enc->findData(true)); // ZIP
        });
        QFile one(dir.filePath(QStringLiteral("p Plan de travail 1.pdf")));
        QVERIFY(one.open(QIODevice::ReadOnly));
        const QByteArray onePdf = one.readAll();
        QVERIFY(onePdf.contains("/Count 1") && onePdf.contains("/FlateDecode") && !onePdf.contains("/DCTDecode"));
        QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("p Plan de travail 2.pdf"))));
        // JPEG : la qualité 12 garde la couleur de chaque pixel, celle d'origine la réduit de moitié (PhotoCraft pdf_quality_tests.rs)
        for (int i = 0; i < d.layerCount(); ++i)
            if (auto& board = d.layer(i).artboard) board->background = img::Artboard::Background::Custom, board->color = {220, 30, 40, 255}; // une image grise n'aurait qu'une composante
        for (const auto& [quality, sampling] : {std::pair{12.0, 0x11}, {8.0, 0x22}}) {
            run("file.export.artboardsToPdf", [&](QDialog* dlg) {
                dlg->findChild<QLineEdit*>(QStringLiteral("artboardsDir"))->setText(dir.path());
                dlg->findChild<QLineEdit*>(QStringLiteral("artboardsPrefix"))->setText(QStringLiteral("q%1").arg(quality));
                dlg->findChild<QRadioButton*>(QStringLiteral("artboardsMultiPage"))->setChecked(true);
                dlg->findChild<QDoubleSpinBox*>(QStringLiteral("artboardsQuality"))->setValue(quality);
                auto* enc = dlg->findChild<QComboBox*>(QStringLiteral("artboardsEncoding"));
                enc->setCurrentIndex(enc->findData(false));
            });
            QFile file(dir.filePath(QStringLiteral("q%1.pdf").arg(quality)));
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QByteArray content = file.readAll();
            const qsizetype soi = content.indexOf("\xFF\xD8\xFF");
            QVERIFY(soi > 0);
            const QImage page = QImage::fromData(content.mid(soi), "jpeg");
            QCOMPARE(page.size(), QSize(200, 100));
            QVERIFY(std::abs(page.pixelColor(10, 10).red() - 220) < 4 && std::abs(page.pixelColor(10, 10).green() - 30) < 4);
            const auto byte = [&](qsizetype i) { return static_cast<uchar>(content.at(i)); };
            qsizetype at = soi + 2;
            while (at + 12 < content.size() && byte(at) == 0xFF && byte(at + 1) != 0xC0 && byte(at + 1) != 0xDA) at += 2 + (byte(at + 2) << 8 | byte(at + 3));
            QCOMPARE(int(byte(at + 1)), 0xC0);
            QCOMPARE(int(byte(at + 11)), sampling); // échantillonnage de la luminance
        }
        closer.stop();
    }

    // Clic droit pendant une transformation : les rotations d'un quart de tour sont proposées
    void transformContextMenu()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(100, 60, true));
        CanvasWidget* canvas = w.currentCanvas();
        canvas->session()->addLayer();
        canvas->session()->fill({255, 0, 0, 255}, img::FillOptions{}, QStringLiteral("Remplir"));
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(canvas->isTransforming());
        int turns = 0;
        for (const auto& it : w.canvasContextItems({50, 30}))
            if (it.label.startsWith(QStringLiteral("Rotation de")) && it.enabled) ++turns;
        QCOMPARE(turns, 3);
        // Le menu mesuré de PhotoCraft (#16728) : groupes, lignes grisées, aucune case
        const auto name = [&](const MainWindow::ContextItem& it) { return QString(it.label.isEmpty() ? w.command(it.id)->text() : it.label).remove(QLatin1Char('&')); };
        bool checks = false;
        const auto groups = [&] {
            QList<QStringList> out{{}};
            for (const auto& it : w.canvasContextItems({50, 30})) {
                if (it.label.isEmpty() && it.id.isEmpty()) out << QStringList();
                else out.last() << name(it);
                checks = checks || it.checked != -1;
            }
            return out;
        };
        const QList<QStringList> box = groups();
        QVERIFY(!checks);
        QCOMPARE(box.size(), 9);
        QCOMPARE(box[0], QStringList{QStringLiteral("Transformation manuelle")});
        QCOMPARE(box[1].size(), 5);
        QCOMPARE(box[2].size(), 5);
        QCOMPARE(box[5].size(), 2);
        QCOMPARE(box[6], QStringList{QStringLiteral("Faire pivoter l'objet")});
        QCOMPARE(box[8].size(), 2);
        const auto enabled = [&](const QString& label) {
            for (const auto& it : w.canvasContextItems({50, 30}))
                if ((!it.label.isEmpty() || !it.id.isEmpty()) && name(it) == label) return it.enabled && (it.id.isEmpty() || w.command(it.id)->isEnabled());
            return true;
        };
        QVERIFY(!enabled(box[5][0]) && !enabled(box[5][1]) && !enabled(box[2][1]) && !enabled(QStringLiteral("Afficher/masquer les repères")));
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        QVERIFY(enabled(QStringLiteral("Afficher/masquer les repères"))); // sur la grille ouverte
        canvas->cancelTransform();
        // Objet dynamique incorporé : le menu du placement, Placer et Annuler en tête, puis les symétries à la fin
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(canvas->isTransforming());
        const QList<QStringList> placed = groups();
        QCOMPARE(placed.size(), 8);
        QCOMPARE(placed[0], (QStringList{QStringLiteral("Placer"), QStringLiteral("Annuler")}));
        QCOMPARE(placed[1].size(), 5);
        QCOMPARE(placed[2], QStringList{QStringLiteral("Faire pivoter l'objet")});
        QCOMPARE(placed[7].size(), 2);
        for (const auto& it : w.canvasContextItems({50, 30}))
            if (it.label == QStringLiteral("Annuler")) it.run();
        QVERIFY(!canvas->isTransforming());
    }

    // PSD et PSB : ouvrir, glisser, importer, enregistrer, et les exports et traitements par lot qui en écrivent
    void psdMergedHistory()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("source.psd"));
        img::Document doc(6, 4);
        doc.addLayer("Rouge");
        doc.layer(0).pixels.fillRect(doc.bounds(), {255, 0, 0, 255});
        QString error;
        QVERIFY(psdfiles::write(path, doc, error, nullptr, true));
        QFile input(path);
        QVERIFY(input.open(QIODevice::ReadOnly));
        const QByteArray original = input.readAll();
        input.close();
        auto file = img::psd::parseFile({reinterpret_cast<const uint8_t*>(original.constData()), static_cast<size_t>(original.size())});
        QCOMPARE(file.header.channels, 3);
        const img::psd::Bytes blue = [] {
            img::psd::Bytes data(72);
            std::fill_n(data.begin() + 48, 24, 255);
            return data;
        }();
        file.mergedCompression = static_cast<uint16_t>(img::psd::Compression::Raw);
        file.merged = blue;
        const auto bytes = img::psd::writeFile(file);
        QVERIFY(input.open(QIODevice::WriteOnly));
        QCOMPARE(input.write(reinterpret_cast<const char*>(bytes.data()), bytes.size()), qint64(bytes.size()));
        input.close();
        MainWindow w;
        QVERIFY(w.openFile(path));
        Session* s = w.currentSession();
        const auto keepsBlue = [&] {
            const QString copy = dir.filePath(QStringLiteral("copie.psd"));
            if (!psdfiles::write(copy, s->doc(), error, nullptr, true)) return false;
            QFile out(copy);
            if (!out.open(QIODevice::ReadOnly)) return false;
            const QByteArray saved = out.readAll();
            const auto back = img::psd::parseFile({reinterpret_cast<const uint8_t*>(saved.constData()), static_cast<size_t>(saved.size())});
            return back.mergedCompression == file.mergedCompression && std::ranges::equal(back.merged, blue);
        };
        QVERIFY(keepsBlue());
        s->addLayer();
        QVERIFY(!keepsBlue());
        s->undo();
        QVERIFY(keepsBlue());
        s->redo();
        QVERIFY(!keepsBlue());
    }

    void psdFrameEditing()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(320, 220, true)->session();
        const int child = s->doc().addLayer("Image");
        s->doc().layer(child).pixels.fillRect({40, 30, 200, 160}, {255, 0, 0, 255});
        img::ShapeStroke stroke;
        stroke.width = 3.5f;
        stroke.color = {0, 0, 1};
        s->makeFrame(img::rectShape(80, 60, 120, 80), stroke, QStringLiteral("Cadre"), child);
        QString error;
        for (const QString& name : {QStringLiteral("cadre.psd"), QStringLiteral("cadre.psb")}) {
            const QString file = dir.filePath(name);
            QVERIFY2(psdfiles::write(file, s->doc(), error, nullptr, true), qPrintable(error));
            QVERIFY(w.openFile(file));
            auto* c = w.currentCanvas();
            auto* opened = c->session();
            const auto& d = opened->doc();
            QCOMPARE(d.layerCount(), 3);
            QVERIFY(d.layer(2).frame && d.layer(2).vmask && d.layer(1).smart);
            QCOMPARE(d.layer(2).stroke, std::optional(stroke));
            w.setTool(Tool::Frame);
            opened->selectFrame(2, Session::FrameTarget::Frame);
            c->zoomTo(1, c->rect().center());
            const QPoint handle = c->fromDoc({200, 100}).toPoint();
            const auto before = img::contentBounds(d.layer(1));
            QTest::mousePress(c, Qt::LeftButton, {}, handle);
            QTest::mouseRelease(c, Qt::LeftButton, {}, handle + QPoint(20, 0));
            QCOMPARE((*d.layer(2).vmask->path.controlBounds())[2], 220.0);
            QCOMPARE(img::contentBounds(d.layer(1)), before);
            QVERIFY(opened->isModified());
            w.command(QStringLiteral("file.save"))->trigger();
            QVERIFY(!opened->isModified());
            img::Document again(1, 1);
            QVERIFY2(psdfiles::read(file, again, error), qPrintable(error));
            QCOMPARE(again.layerCount(), 3);
            QVERIFY(again.layer(2).frame && again.layer(2).vmask && again.layer(1).smart);
            QCOMPARE((*again.layer(2).vmask->path.controlBounds())[2], 220.0);
            QCOMPARE(again.layer(2).stroke, std::optional(stroke));
            QCOMPARE(img::contentBounds(again.layer(1)), before);
        }
    }

    void savePreviewChoices()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto initial = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(initial); });
        auto prefs = initial;
        prefs.imagePreviews = 2;
        prefs.maximizePsd = 0;
        prefs.save();
        MainWindow w;
        auto* s = w.newDocument(40, 30, true)->session();
        const auto contents = [](const QString& name) {
            QFile file(name);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        const auto hasMerged = [](const QByteArray& data) {
            return img::readPsdPreview({reinterpret_cast<const uint8_t*>(data.constData()), size_t(data.size())}).has_value();
        };
        const auto hasJpeg = [](const QByteArray& data) {
            return img::psd::parseFile({reinterpret_cast<const uint8_t*>(data.constData()), size_t(data.size())}).resource(1036) != nullptr;
        };
        for (const auto& name : {QStringLiteral("projet.imagine"), QStringLiteral("calques.psd")}) {
            const auto path = dir.filePath(name);
            for (const auto answer : {QMessageBox::Yes, QMessageBox::Cancel, QMessageBox::No}) {
                const auto before = contents(path);
                bool asked = false;
                QTimer::singleShot(0, &w, [&] {
                    if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                        asked = true;
                        box->button(answer)->click();
                    }
                });
                QCOMPARE(w.writeSessionFile(s, path, true), answer != QMessageBox::Cancel);
                QVERIFY(asked);
                const auto after = contents(path);
                QVERIFY(!after.isEmpty());
                if (answer == QMessageBox::Cancel) QCOMPARE(after, before);
                else QCOMPARE(name.endsWith(".psd") ? hasJpeg(after) : after.contains("THMB"), answer == QMessageBox::Yes);
            }
        }
        prefs.maximizePsd = 2;
        prefs.save();
        const auto path = dir.filePath("calques.psb");
        for (bool thumb : {false, true}) {
            bool asked = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                auto* a = dlg->findChild<QCheckBox*>("savePreview");
                auto* b = dlg->findChild<QCheckBox*>("saveMerged");
                if (a && b) {
                    a->setChecked(thumb);
                    b->setChecked(!thumb);
                    asked = true;
                }
                dlg->accept();
            });
            QVERIFY(w.writeSessionFile(s, path, true));
            QVERIFY(asked);
            const auto data = contents(path);
            QCOMPARE(hasJpeg(data), thumb);
            QCOMPARE(hasMerged(data), !thumb);
        }
        // En écriture non interactive, les deux options restent actives par défaut.
        QString error;
        QVERIFY(w.writeSessionFile(s, path, true, &error));
        QVERIFY(hasJpeg(contents(path)) && hasMerged(contents(path)));
        QCOMPARE(Preferences::load().imagePreviews, 2);
        QCOMPARE(Preferences::load().maximizePsd, 2);
    }

    void psdAdjustmentChannels()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(40, 30, false)->session();
        for (auto mode : {img::ColorMode::Cmyk, img::ColorMode::Lab}) {
            const bool ink = mode == img::ColorMode::Cmyk;
            img::Document doc(40, 30);
            doc.color.format = {mode, img::SampleType::U16};
            doc.addLayer("Fond");
            doc.layer(0).pixels.fillRect(doc.bounds(), {54, 94, 139, 255});
            s->replaceColors(std::move(doc), QStringLiteral("Mode"));
            for (const QString& name : {QStringLiteral("levels"), QStringLiteral("curves"), QStringLiteral("channelMixer")}) {
                const bool mixer = name == QStringLiteral("channelMixer");
                if (mixer && !ink) { // pas de Mélangeur de couches en Lab
                    QTRY_VERIFY(!w.command(QStringLiteral("layer.newAdjustmentLayer.channelMixer"))->isEnabled());
                    continue;
                }
                auto* action = w.command(QStringLiteral("layer.newAdjustmentLayer.") + name);
                QVERIFY(action);
                QTRY_VERIFY(action->isEnabled());
                QTimer::singleShot(0, &w, [] {
                    if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
                });
                action->trigger();
                auto* editor = w.propertiesPanel()->adjustmentEditor();
                QVERIFY(editor);
                auto* channel = editor->findChild<QComboBox*>(mixer ? QStringLiteral("output") : QStringLiteral("channel"));
                QVERIFY(channel);
                QCOMPARE(channel->count(), ink ? (mixer ? 4 : 5) : 3);
                channel->setCurrentIndex(channel->count() - 1);
                QCOMPARE(channel->currentText(), ink ? QStringLiteral("Noir") : QStringLiteral("b"));
                if (!mixer) QCOMPARE(channel->currentData().toInt(), ink ? 4 : 3);
                editor->flush();
                const auto& a = s->doc().activeLayer()->adjustment;
                QVERIFY(a);
                QCOMPARE(a->toneSpace, ink ? img::Adjustment::ToneSpace::Cmyk : img::Adjustment::ToneSpace::Lab);
            }
        }
    }

    // Un PSD que la mémoire de l'ordinateur ne laisserait pas rouvrir : l'enregistrement le dit (PhotoCraft #11697)
    void psdReopeningWarning()
    {
        QTemporaryDir dir;
        const auto reset = qScopeGuard([] { psdfiles::setReadBudget(0); });
        img::Document doc(300, 200), back(1, 1);
        doc.addLayer("a");
        doc.layer(0).pixels.fillRect(doc.bounds(), {200, 30, 30, 255});
        const QString path = dir.filePath(QStringLiteral("grand.psd"));
        QString error;
        QStringList notes;
        QVERIFY2(psdfiles::write(path, doc, error, &notes), qPrintable(error));
        QCOMPARE(notes, QStringList());
        QVERIFY2(psdfiles::read(path, back, error), qPrintable(error));
        psdfiles::setReadBudget(100000);
        QVERIFY2(psdfiles::write(path, doc, error, &notes), qPrintable(error));
        QCOMPARE(notes.size(), 1);
        QVERIFY2(notes.first().startsWith(QStringLiteral("Rouvrir ce fichier demanderait")), qPrintable(notes.first()));
        QVERIFY(!psdfiles::read(path, back, error)); // l'ouverture le refuse bien
    }

    void psdFiles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString fixtures = QStringLiteral(IMAGINE_TEST_FIXTURES "/psd/");
        const auto parse = [](const QString& path) {
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly)) return img::psd::File{};
            static QByteArray bytes; // le fichier lu pointe dans ses octets
            bytes = f.readAll();
            return img::psd::parseFile({reinterpret_cast<const uint8_t*>(bytes.constData()), static_cast<size_t>(bytes.size())});
        };
        const auto has = [](const img::psd::File& f, uint16_t id) { return f.resource(id) != nullptr; };
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        // Ouvrir : le contenu décide, même sous un autre nom
        const QString renamed = dir.filePath(QStringLiteral("sans-nom.dat"));
        QVERIFY(QFile::copy(fixtures + QStringLiteral("ressources.psd"), renamed));
        QVERIFY(w.openFile(renamed));
        Session* s = w.currentSession();
        QCOMPARE(s->doc().layerCount(), 4);
        QCOMPARE(int(s->doc().comps.list.size()), 2);
        const QImage first = s->render();
        // Informations changées, puis Enregistrer sous, en PSD et en PSB : les calques restent, la vignette est là
        s->doc().info.title = "Un titre";
        for (const char* name : {"copie.psd", "copie.psb"}) {
            const QString path = dir.filePath(QLatin1String(name));
            QVERIFY(w.writeSessionFile(s, path, true));
            const auto file = parse(path);
            QCOMPARE(file.header.big, path.endsWith(QLatin1String("b")));
            QVERIFY(has(file, 1036) && has(file, 1060));
            QVERIFY(w.openFile(path));
            QCOMPARE(w.currentSession()->doc().layerCount(), 4);
            QCOMPARE(w.currentSession()->doc().info.title, std::string("Un titre"));
            QCOMPARE(w.currentSession()->render(), first);
        }
        // Enregistrer un PSD le récrit à sa place, avec tous ses calques
        {
            CanvasWidget* c = qobject_cast<CanvasWidget*>(w.findChild<DocumentArea*>()->documentAt(w.findChild<DocumentArea*>()->count() - 1));
            QVERIFY(c && c->session()->path().endsWith(QLatin1String("copie.psb")));
            c->session()->editLayers([](img::Document& d) { d.layer(1).name = "Nouveau nom"; return true; }, QStringLiteral("Test"));
            QVERIFY(c->session()->isModified());
            w.command(QStringLiteral("file.save"))->trigger();
            QVERIFY(!c->session()->isModified());
            img::Document again(1, 1);
            QString error;
            QVERIFY(psdfiles::read(c->session()->path(), again, error));
            QCOMPARE(again.layer(1).name, std::string("Nouveau nom"));
        }
        // Glisser un PSD sur la fenêtre
        {
            const int before = w.findChild<DocumentArea*>()->count();
            QMimeData data;
            data.setUrls({QUrl::fromLocalFile(fixtures + QStringLiteral("texte_deforme.psd"))});
            QDragEnterEvent enter(QPoint(50, 50), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(&w, &enter);
            QVERIFY(enter.isAccepted());
            QDropEvent drop(QPointF(50, 50), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(&w, &drop);
            QCOMPARE(w.findChild<DocumentArea*>()->count(), before + 1);
            QVERIFY(w.currentSession()->doc().layer(1).text);
        }
        // Un fichier abîmé : une raison, pas de document
        {
            QFile bad(dir.filePath(QStringLiteral("abime.psd")));
            QVERIFY(bad.open(QIODevice::WriteOnly));
            bad.write(QByteArray("8BPS\0\1 et puis plus rien", 25));
            bad.close();
            img::Document d(1, 1);
            QString error;
            QVERIFY(!psdfiles::read(bad.fileName(), d, error) && !error.isEmpty());
        }
        // Importer et incorporer un PSD ; l'enregistrer dans un PSD garde l'objet et son contenu
        {
            CanvasWidget* c = w.newDocument(300, 200, true);
            w.placeFile(false, fixtures + QStringLiteral("effet_superpositions.psd"));
            const img::Layer* placed = c->session()->doc().activeLayer();
            QVERIFY(placed && placed->smart && placed->smart->contents->layerCount() == 2);
            const QString path = dir.filePath(QStringLiteral("objet.psd"));
            QVERIFY(w.writeSessionFile(c->session(), path, true));
            QVERIFY(w.openFile(path));
            const img::Layer& back = w.currentSession()->doc().layer(1);
            QVERIFY(back.smart && back.smart->contents->layerCount() == 2 && back.smart->contents->layer(1).style);
            // Exporter le contenu en PSD
            w.currentSession()->setActiveLayer(1);
            w.exportSmartContents(dir.filePath(QStringLiteral("contenu.psd")));
            QCOMPARE(int(parse(dir.filePath(QStringLiteral("contenu.psd"))).layers.size()), 2);
        }
        // Un filtre dynamique lu dans un PSD prend le nom de sa commande
        {
            CanvasWidget* c = w.newDocument(80, 60, true);
            c->session()->editLayers([](img::Document& d) {
                img::Document inside(40, 30);
                inside.addLayer("Contenu");
                inside.layer(0).pixels.fillRect({10, 8, 20, 14}, {255, 0, 0, 255});
                std::vector<img::Layer> layers = d.layers();
                layers.push_back(img::smartLayerFromDocument(inside, "Objet", "objet.png", {}));
                img::SmartObject sm = *layers.back().smart;
                img::SmartFilter f;
                f.command = "filter.blur.gaussianBlur";
                f.values = {"b:1", "s:2"};
                sm.filters.push_back(f);
                layers.back().smart = std::make_shared<const img::SmartObject>(std::move(sm));
                d.restore(std::move(layers), 1);
                return true;
            }, QStringLiteral("Test"));
            const QString path = dir.filePath(QStringLiteral("filtre.psd"));
            QVERIFY(w.writeSessionFile(c->session(), path, true));
            QVERIFY(w.openFile(path));
            const img::SmartObject& sm = *w.currentSession()->doc().layer(1).smart;
            QCOMPARE(int(sm.filters.size()), 1);
            QCOMPARE(QString::fromStdString(sm.filters[0].name), w.command(QStringLiteral("filter.blur.gaussianBlur"))->text().remove(QLatin1Char('&')).remove(QStringLiteral("…")).remove(QStringLiteral("...")));
            QVERIFY(sm.filters[0].fn);
        }
        // Calques vers fichiers : chaque calque dans ses groupes ; rogné, le canevas suit ses pixels
        {
            const QString out = dir.filePath(QStringLiteral("calques"));
            QVERIFY(QDir().mkpath(out));
            QVERIFY(w.exportLayers(s, out, QStringLiteral("doc"), QStringLiteral("psd"), false, false) == 3);
            img::Document d(1, 1);
            QString error;
            QVERIFY2(psdfiles::read(out + QStringLiteral("/doc_0000s_0000_B.psd"), d, error), qPrintable(error + QDir(out).entryList().join(QLatin1Char(' '))));
            QVERIFY(d.layerCount() == 2 && d.layer(1).group && d.width() == s->doc().width());
            const auto trimmed = psdfiles::layerDocument(s->doc(), 1, true);
            QVERIFY(trimmed && trimmed->width() < s->doc().width() && trimmed->layerCount() == 1);
        }
        // Compositions et plans de travail vers fichiers
        {
            LayerCompExportOptions o;
            o.dir = dir.path();
            o.prefix = QStringLiteral("comp");
            o.format = QStringLiteral("psd");
            QString error;
            const QStringList files = exportLayerCompsToFiles(s, o, &error);
            QVERIFY2(files.size() == 2, qPrintable(error));
            QCOMPARE(int(parse(files[0]).layers.size()), 5); // quatre calques, et la fin du groupe
            img::Document boards(200, 100);
            for (int k = 0; k < 2; ++k) {
                const int b = img::makeArtboard(boards, {k * 60, 0, 100, 80}, {}, "Plan " + std::to_string(k + 1), false);
                boards.setActive(b);
            }
            Session session(std::move(boards), QStringLiteral("Test"));
            ArtboardExportOptions a;
            a.dir = dir.path();
            a.prefix = QStringLiteral("p");
            a.format = QStringLiteral("psd");
            const QStringList plans = exportArtboardsToFiles(&session, a, &error);
            QVERIFY2(plans.size() == 2, qPrintable(error));
            QVERIFY(QFileInfo(plans[0]).fileName() == QLatin1String("pPlan 1.psd")); // les espaces restent
            img::Document one(1, 1);
            QVERIFY(psdfiles::read(plans[0], one, error));
            QVERIFY(one.width() == 100 && one.height() == 80);
            // Le plan qui le chevauche devient un groupe ordinaire, découpé, sur son fond
            QVERIFY(one.layer(0).artboard && one.layerCount() == 3 && one.layer(2).group && !one.layer(2).artboard && one.layer(2).mask);
            QCOMPARE(one.layer(1).name, std::string("Arrière-plan de Plan 2"));
        }
        // Processeur d'images et Correction de l'objectif
        {
            ImageProcessorSettings st;
            st.useOpen = false;
            st.inputDir = dir.filePath(QStringLiteral("calques"));
            st.jpeg = false;
            st.psd = true;
            st.psdResize = true;
            st.psdWidth = st.psdHeight = 50;
            QStringList written, errors;
            processImages(st, w.processorSources(st), written, errors);
            QVERIFY2(errors.isEmpty() && written.size() == 3, qPrintable(errors.join(QLatin1Char(' '))));
            QVERIFY(written[0].contains(QLatin1String("/PSD/")));
            QCOMPARE(std::max(parse(written[0]).header.width, parse(written[0]).header.height), 50);
            LensBatchSettings lens;
            lens.input = st.inputDir;
            lens.output = dir.filePath(QStringLiteral("objectif"));
            lens.format = QStringLiteral("psd");
            written.clear();
            runLensBatch(lens, written, errors);
            QVERIFY2(errors.isEmpty() && written.size() == 3, qPrintable(errors.join(QLatin1Char(' '))));
            QVERIFY(psdfiles::matches(written[0]));
        }
        // Une annulation de la question de compatibilité précède toute écriture.
        {
            Preferences prefs = Preferences::load();
            const auto before = prefs;
            prefs.maximizePsd = 2;
            prefs.save();
            const auto path = dir.filePath(QStringLiteral("confirmation.psb"));
            bool asked = false;
            QTimer::singleShot(0, &w, [&] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    asked = true;
                    box->button(QMessageBox::Cancel)->click();
                }
            });
            const bool saved = w.writeSessionFile(s, path, true);
            restorePreferences(before);
            QVERIFY(asked && !saved && !QFileInfo::exists(path));
        }
        // Préférences : ni vignette, ni image fusionnée véritable
        {
            Preferences p = Preferences::load();
            const Preferences saved = p;
            p.imagePreviews = p.maximizePsd = 1;
            p.save();
            QString error;
            const QString path = dir.filePath(QStringLiteral("sobre.psd"));
            const bool ok = psdfiles::write(path, s->doc(), error);
            restorePreferences(saved);
            QVERIFY(ok && !has(parse(path), 1036));
            img::Document d(1, 1);
            QVERIFY(psdfiles::read(path, d, error) && d.layerCount() == 4);
        }
    }

    // Les tons directs s'impriment en /Separation par-dessus l'image ; un document Multicouche n'est que ses encres (PhotoCraft)
    void pdfSpotPlates()
    {
        const auto count = [](const QByteArray& pdf, const char* what) { return int(pdf.count(what)); };
        const auto spot = [](const char* name, std::array<float, 3> color, img::Rect r) {
            img::AlphaChannel c;
            c.name = name;
            c.spot = true;
            c.color = color;
            c.plane = img::channelFromSelection(img::Mask::rect(40, 20, r));
            return c;
        };
        img::Document d(40, 20);
        d.addLayer("Fond");
        d.layer(0).pixels.fillRect({0, 0, 40, 20}, {200, 40, 60, 255});
        const PdfSaveResult plain = documentToPdf(d);
        QCOMPARE(plain.warnings.size(), 1);
        img::AlphaChannel alpha = spot("Alpha", {}, {0, 0, 5, 5});
        alpha.spot = false;
        d.channels = {alpha};
        QCOMPARE(documentToPdf(d).bytes, plain.bytes); // une couche alpha n'est pas une encre : les mêmes octets
        QCOMPARE(imageToPdf(d, {0, 0, 40, 20}).count("Separation"), 0);
        d.channels = {spot("Or", {0.8f, 0.6f, 0.1f}, {0, 0, 20, 20}), alpha, spot("Vert vif", {0, 0.8f, 0.2f}, {10, 0, 10, 10})};
        const PdfSaveResult two = documentToPdf(d);
        QVERIFY(two.error.isEmpty() && two.warnings.size() == 2 && two.warnings[1].contains(QStringLiteral("Or, Vert vif")));
        QCOMPARE(count(two.bytes, "/Separation /"), 2);
        QVERIFY(two.bytes.contains("/Separation /Or ") && two.bytes.contains("/Separation /Vert#20vif ") && two.bytes.contains("<pcsp:name>Vert vif</pcsp:name>"));
        QVERIFY(two.bytes.contains("/ColorSpace /DeviceRGB") && two.bytes.contains("/OP true /op true /OPM 1"));
        QCOMPARE(count(imageToPdf(d, {0, 0, 40, 20}), "/Separation /"), 2);
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            QFile f(out + QStringLiteral("/tons-directs.pdf"));
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(two.bytes) == two.bytes.size());
        }
        // Multicouche : ni image composite, ni avertissement d'aplatissement ; la couche alpha est une encre
        img::convertToMultichannel(d, {"Cyan", "Magenta", "Jaune", "Noir", "Alpha"}, "Fond");
        const int inks = int(d.channels.size());
        QVERIFY(inks >= 3);
        const PdfSaveResult multi = documentToPdf(d);
        QVERIFY2(multi.error.isEmpty(), qPrintable(multi.error));
        QCOMPARE(multi.warnings.size(), 1);
        QCOMPARE(count(multi.bytes, "/Separation /"), inks);
        QVERIFY(!multi.bytes.contains("/Im0") && !multi.bytes.contains("/ColorSpace /Device"));
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            QFile f(out + QStringLiteral("/multicouche.pdf"));
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(multi.bytes) == multi.bytes.size());
        }
        d.channels.clear();
        const PdfSaveResult none = documentToPdf(d);
        QVERIFY(none.bytes.isEmpty() && !none.error.isEmpty());
        // Plans de travail : chaque page a ses encres, à sa place
        img::Document boards(40, 20);
        for (int k = 0; k < 2; ++k) {
            img::Layer b;
            b.name = k ? "Droite" : "Gauche";
            b.group = true;
            img::Artboard board;
            board.rect = {k * 20, 0, 20, 20};
            b.artboard = board;
            std::vector<img::Layer> stack = boards.layers();
            stack.push_back(b);
            boards.restore(stack, 0);
        }
        boards.channels = {spot("Or", {0.8f, 0.6f, 0.1f}, {20, 0, 20, 20})};
        const PdfSaveResult pages = documentToPdf(boards);
        QVERIFY2(pages.error.isEmpty(), qPrintable(pages.error));
        QCOMPARE(count(pages.bytes, "/Separation /Or "), 2);
        std::vector<QByteArray> planes;
        for (qsizetype at = pages.bytes.indexOf("[/Separation"); at >= 0; at = pages.bytes.indexOf("[/Separation", at + 1)) {
            const qsizetype from = pages.bytes.indexOf("stream\n", at) + 7, to = pages.bytes.indexOf("\nendstream", from);
            planes.push_back(qUncompress(QByteArray("\0\x10\0\0", 4) + pages.bytes.mid(from, to - from)));
        }
        QCOMPARE(planes, (std::vector<QByteArray>{QByteArray(400, '\0'), QByteArray(400, '\xff')}));
    }

    // « All » imprimerait l'encre sur toutes les plaques et « None » sur aucune : le PDF leur donne un autre nom, et le dit
    void pdfReservedInkNames()
    {
        img::Document d(20, 10);
        d.addLayer("Fond");
        d.layer(0).pixels.fillRect({0, 0, 20, 10}, {200, 200, 200, 255});
        for (const char* name : {"All", "None", "Spot None", "all"}) {
            img::AlphaChannel c;
            c.name = name;
            c.spot = true;
            c.plane = img::channelFromSelection(img::Mask::rect(20, 10, {0, 0, 10, 10}));
            d.channels.push_back(c);
        }
        const PdfSaveResult r = documentToPdf(d);
        QVERIFY(r.error.isEmpty());
        for (const char* ink : {"/Separation /Spot#20All ", "/Separation /Spot#20None#202 ", "/Separation /Spot#20None ", "/Separation /all "}) QCOMPARE(int(r.bytes.count(ink)), 1);
        QVERIFY(!r.bytes.contains("/Separation /All ") && !r.bytes.contains("/Separation /None "));
        QCOMPARE(int(r.warnings.size()), 4); // aplati, les encres, et une ligne par nom changé
        QVERIFY(r.warnings[2].contains(QStringLiteral("Spot All")) && r.warnings[3].contains(QStringLiteral("Spot None 2")));
        QCOMPARE(d.channels[0].name, std::string("All"));
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            QFile f(out + QStringLiteral("/encres-reservees.pdf"));
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(r.bytes) == r.bytes.size());
        }
    }

    // Plans de travail en PDF : les tons directs du document par-dessus chaque page, à leur place, en JPEG comme en ZIP
    void artboardPdfSpotPlates()
    {
        img::Document boards(40, 20);
        for (int k = 0; k < 2; ++k) {
            img::Layer b;
            b.name = k ? "Droite" : "Gauche";
            b.group = true;
            img::Artboard board;
            board.rect = {k * 20, 0, 20, 20};
            b.artboard = board;
            std::vector<img::Layer> stack = boards.layers();
            stack.push_back(b);
            boards.restore(stack, 0);
        }
        QTemporaryDir dir;
        ArtboardExportOptions o;
        o.dir = dir.path();
        o.format = QStringLiteral("pdf");
        const auto written = [&](const QString& name, QStringList* warnings) {
            const Session s(boards, QStringLiteral("Plans"));
            o.prefix = name;
            QString error;
            const QStringList files = exportArtboardsToPdf(&s, o, &error, warnings);
            QFile f(files.value(0));
            return error.isEmpty() && f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        QStringList warnings;
        const QByteArray plain = written(QStringLiteral("sans"), &warnings);
        QVERIFY(!plain.isEmpty() && warnings.isEmpty() && !plain.contains("Separation") && !plain.contains("/ExtGState") && !plain.contains("/Metadata"));
        img::AlphaChannel ink;
        ink.name = "Or";
        ink.plane = img::channelFromSelection(img::Mask::rect(40, 20, {20, 0, 20, 20}));
        boards.channels = {ink};
        QCOMPARE(written(QStringLiteral("alpha"), &warnings), plain); // une couche alpha n'est pas une encre : les mêmes octets
        boards.channels[0].spot = true;
        boards.channels[0].color = {0.8f, 0.6f, 0.1f};
        const auto planes = [](const QByteArray& pdf) {
            std::vector<QByteArray> out;
            for (qsizetype at = pdf.indexOf("[/Separation /Or "); at >= 0; at = pdf.indexOf("[/Separation /Or ", at + 1)) {
                const qsizetype from = pdf.indexOf("stream\n", at) + 7, to = pdf.indexOf("\nendstream", from);
                out.push_back(qUncompress(QByteArray("\0\x10\0\0", 4) + pdf.mid(from, to - from)));
            }
            return out;
        };
        for (const bool zip : {false, true}) {
            o.zip = zip;
            const QByteArray pdf = written(zip ? QStringLiteral("zip") : QStringLiteral("jpeg"), &warnings);
            QCOMPARE(planes(pdf), (std::vector<QByteArray>{QByteArray(400, '\0'), QByteArray(400, '\xff')}));
            QVERIFY(pdf.contains("/OP true /op true /OPM 1") && pdf.contains("<pcsp:name>Or</pcsp:name>") && pdf.contains("/Metadata"));
            QCOMPARE(int(pdf.count("/GS0 gs")), 2);
        }
        QCOMPARE(int(warnings.size()), 2); // un par export
        QVERIFY(warnings[0].contains(QStringLiteral("Or")));
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            for (const char* name : {"jpeg", "zip"}) QVERIFY(QFile::copy(dir.filePath(QLatin1String(name) + QStringLiteral(".pdf")), out + QStringLiteral("/plans-") + QLatin1String(name) + QStringLiteral(".pdf")));
        }
        // Avec le nom du plan, la bordure de 2 px n'a pas d'encre
        o.name.enabled = true;
        const std::vector<QByteArray> named = planes(written(QStringLiteral("nom"), nullptr));
        QCOMPARE(int(named.size()), 2);
        QCOMPARE(int(named[1].size()), 24 * 24);
        for (int y = 0; y < 24; ++y)
            for (int x = 0; x < 24; ++x) QCOMPARE(uchar(named[1][y * 24 + x]), uchar(x >= 2 && y >= 2 && x < 22 && y < 22 ? 255 : 0));
    }

    // Options de nom : le style de la police, comme sa famille (PhotoCraft)
    void artboardNameStyle()
    {
        QSettings().remove(QStringLiteral("export/artboards"));
        MainWindow w;
        w.show();
        CanvasWidget* canvas = w.newDocument(300, 300, true);
        QVERIFY(canvas);
        const auto run = [&](const char* id, std::function<void(QDialog*)> set) {
            QTimer::singleShot(0, &w, [set] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    set(dlg);
                    dlg->accept();
                }
            });
            w.command(QLatin1String(id))->trigger();
        };
        run("layer.new.artboard", [](QDialog*) {});
        const QString family = QFontDatabase::systemFont(QFontDatabase::GeneralFont).family();
        QTemporaryDir dir;
        QTimer closer;
        connect(&closer, &QTimer::timeout, &w, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        closer.start(20);
        std::vector<QImage> images;
        for (const int style : {0, 1, 2, 3, 4}) {
            run("file.export.artboardsToFiles", [&](QDialog* dlg) {
                dlg->findChild<QLineEdit*>(QStringLiteral("artboardsDir"))->setText(dir.path());
                dlg->findChild<QLineEdit*>(QStringLiteral("artboardsPrefix"))->setText(QStringLiteral("s%1").arg(style));
                auto* type = dlg->findChild<QComboBox*>(QStringLiteral("artboardsType"));
                type->setCurrentIndex(type->findData(QStringLiteral("png")));
                dlg->findChild<QCheckBox*>(QStringLiteral("artboardsName"))->setChecked(true);
                for (const bool again : {false, true}) { // la boîte rouverte montre le style choisi
                    QTimer::singleShot(0, dlg, [&, again] {
                        auto* box = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                        QVERIFY(box && box->objectName() == QLatin1String("artboardNameOptionsDialog"));
                        auto* styles = box->findChild<QComboBox*>(QStringLiteral("artboardNameStyle"));
                        QCOMPARE(styles->count(), 5);
                        QCOMPARE(styles->currentIndex(), again ? style : 0);
                        styles->setCurrentIndex(style);
                        box->findChild<QFontComboBox*>(QStringLiteral("artboardNameFont"))->setCurrentFont(QFont(family));
                        box->accept();
                    });
                    dlg->findChild<QPushButton*>(QStringLiteral("artboardsNameOptions"))->click();
                }
            });
            images.emplace_back(dir.filePath(QStringLiteral("s%1Plan-de-travail-1.png").arg(style)));
            QCOMPARE(images.back().size(), QSize(360, 360));
        }
        closer.stop();
        for (size_t a = 0; a < 3; ++a) // Normal, Italique et Gras se distinguent
            for (size_t b = a + 1; b < 3; ++b) QVERIFY2(images[a] != images[b], qPrintable(QStringLiteral("%1 %2 %3").arg(a).arg(b).arg(family)));
        QVERIFY(images[3] != images[1] && images[3] != images[2]);
        ArtboardExportOptions plain; // sans choix : le style Normal d'avant
        plain.name.enabled = true;
        QCOMPARE(plain.name.weight, int(QFont::Normal));
        QVERIFY(!plain.name.italic);
    }

    // Enregistrer en PDF garde le mode du document (RVB, gris, CMJN) et son profil ICC, pour l'image et pour les tracés
    void pdfKeepsColorMode()
    {
        // Le flux décompressé qui suit la première occurrence de marker
        const auto stream = [](const QByteArray& pdf, const QByteArray& marker) {
            const qsizetype at = pdf.indexOf(marker), from = at < 0 ? -1 : pdf.indexOf("stream\n", at) + 7, to = from < 0 ? -1 : pdf.indexOf("\nendstream", from);
            return at < 0 ? QByteArray() : qUncompress(QByteArray("\0\x10\0\0", 4) + pdf.mid(from, to - from));
        };
        QTemporaryDir dir;
        const auto make = [](img::ColorMode mode, img::SampleType sample, const char* profile, bool shape) {
            img::Document d(40, 20);
            d.addLayer("Fond");
            d.layer(0).pixels.fillRect({0, 0, 20, 20}, {200, 40, 60, 255}); // à droite : transparent, donc du papier
            d.color.setProfile(img::IccProfile::builtin("display-p3"));
            if (sample != img::SampleType::U8) img::convertDepth(d, sample, false, "Fond", "Fusion");
            if (mode != img::ColorMode::Rgb) img::convertMode(d, mode, false, "Fond");
            if (profile) img::convertToProfile(d, img::IccProfile::builtin(profile), {});
            else d.color.setProfile(nullptr);
            if (shape) {
                img::Layer l;
                l.name = "Forme";
                l.shape = true;
                img::FillContent fill;
                fill.color = {0.1f, 0.6f, 0.3f};
                l.fill = std::make_shared<const img::FillContent>(fill);
                l.vmask = img::VectorMask{img::rectShape(5, 5, 10, 10)};
                std::vector<img::Layer> stack = d.layers();
                stack.push_back(l);
                d.restore(stack, 1);
            }
            return d;
        };
        struct Case { img::ColorMode mode; img::SampleType sample; const char* profile; const char* device; int channels; };
        for (const Case& c : {Case{img::ColorMode::Rgb, img::SampleType::U8, "display-p3", "/DeviceRGB", 3}, {img::ColorMode::Rgb, img::SampleType::U16, "adobe-rgb-compat", "/DeviceRGB", 3},
                              {img::ColorMode::Grayscale, img::SampleType::U8, "gray-gamma-2.2", "/DeviceGray", 1}, {img::ColorMode::Cmyk, img::SampleType::U8, "coated-fogra39", "/DeviceCMYK", 4},
                              {img::ColorMode::Cmyk, img::SampleType::U16, "coated-cmyk", "/DeviceCMYK", 4}, {img::ColorMode::Rgb, img::SampleType::F32, "display-p3", "/DeviceRGB", 3}}) {
            const img::Document d = make(c.mode, c.sample, c.profile, true);
            const QByteArray tagged = documentToPdf(d).bytes, bare = documentToPdf(d, false).bytes;
            const QByteArray pixels = stream(tagged, "/Subtype /Image");
            QCOMPARE(pixels.size(), qsizetype(40 * 20 * c.channels));
            QCOMPARE(stream(bare, "/Subtype /Image"), pixels); // le profil ne change pas les valeurs
            QVERIFY(tagged.contains("/ColorSpace [/ICCBased ") && !tagged.contains(QByteArray("/ColorSpace ") + c.device));
            QVERIFY(!bare.contains("ICCBased") && !bare.contains("/Alternate") && bare.contains(QByteArray("/ColorSpace ") + c.device));
            // Les octets mêmes du profil (en 32 bits par couche : celui à la courbe du sRVB)
            const QByteArray icc = stream(tagged, "/Alternate");
            const img::IccProfilePtr used = c.sample == img::SampleType::F32 ? img::compositeProfile(d.color) : d.color.profile;
            const std::vector<uint8_t>& own = used->bytes();
            QCOMPARE(icc, QByteArray(reinterpret_cast<const char*>(own.data()), qsizetype(own.size())));
            // Le papier : blanc, ou sans encre
            for (int k = 0; k < c.channels; ++k) QCOMPARE(int(uchar(pixels[30 * c.channels + k])), c.channels == 4 ? 0 : 255);
            // Les valeurs du document mêmes
            std::vector<float> px(size_t(d.color.format.channels()));
            d.compositeChannels({2, 2, 1, 1}, px.data(), true);
            for (int k = 0; k < c.channels; ++k) {
                const float v = c.sample == img::SampleType::F32 ? img::linearToSrgb(px[size_t(k)]) : px[size_t(k)];
                QVERIFY(std::abs(int(uchar(pixels[(2 * 40 + 2) * c.channels + k])) - int(std::lround(v * 255))) <= 1);
            }
            // La forme reste un tracé, dans l'espace de la page
            const QByteArray content = stream(tagged, "4 0 obj");
            QVERIFY2(content.contains("/CS0 cs ") && content.contains(" sc\n") && !content.contains(" rg\n"), content.constData());
            QVERIFY(stream(bare, "4 0 obj").contains(c.channels == 4 ? " k\n" : c.channels == 1 ? " g\n" : " rg\n"));
            // Relu, le PDF a les couleurs que le document montre à l'écran (le lecteur a son propre calcul des profils CMJN)
            if (!img::pdfImportAvailable()) continue;
            img::PdfImportOptions o;
            o.dpi = d.resolution;
            const img::PdfImportResult back = img::importPdf(reinterpret_cast<const uint8_t*>(tagged.constData()), size_t(tagged.size()), o);
            QVERIFY(back.error.empty());
            const auto shown = [](const img::Document& doc, int x, int y) {
                QImage image(doc.width(), doc.height(), QImage::Format_RGBA8888_Premultiplied);
                doc.composite(doc.bounds(), image.bits(), image.bytesPerLine());
                colorui::toScreen(doc.color, image);
                return image.pixelColor(x, y);
            };
            for (const QPoint at : {QPoint(2, 2), QPoint(10, 10), QPoint(30, 10)}) {
                const QColor want = shown(d, at.x(), at.y()), got = shown(back.doc, at.x(), at.y());
                const int off = std::max({std::abs(want.red() - got.red()), std::abs(want.green() - got.green()), std::abs(want.blue() - got.blue())});
                QVERIFY2(off <= (c.channels == 4 ? 12 : 8) || want.alpha() == 0, qPrintable(QStringLiteral("%1 %2 : %3 au lieu de %4").arg(c.profile).arg(at.x()).arg(got.name(), want.name())));
            }
        }
        // Sans profil : les couches du périphérique ; un document RVB ordinaire ne change pas
        QVERIFY(documentToPdf(make(img::ColorMode::Cmyk, img::SampleType::U8, nullptr, false)).bytes.contains("/ColorSpace /DeviceCMYK"));
        const QByteArray plain = documentToPdf(make(img::ColorMode::Rgb, img::SampleType::U8, nullptr, true)).bytes;
        QVERIFY(plain.startsWith("%PDF-1.4") && plain.contains("/ColorSpace /DeviceRGB") && !plain.contains("ICCBased") && stream(plain, "4 0 obj").contains(" rg\n"));
        QCOMPARE(stream(plain, "/Subtype /Image").left(3), QByteArray("\xC8\x28\x3C", 3));
        // Des encres exactes que le RVB ne distingue pas arrivent telles quelles dans l'image et dans le tracé
        {
            img::Document d = make(img::ColorMode::Cmyk, img::SampleType::U8, "coated-cmyk", true);
            const std::vector<float> rich{0.6f, 0.4f, 0.4f, 1.f, 1.f};
            for (int x = 0; x < 20; ++x) img::writeNative(d.layer(0).pixels, d.color, {x, 0, 1, 1}, rich.data());
            img::FillContent fill = *d.layer(1).fill;
            fill.color = fill.inks.add({0, 0, 0}, {0, 0, 0, 1});
            d.layer(1).fill = std::make_shared<const img::FillContent>(fill);
            const QByteArray pdf = documentToPdf(d).bytes;
            QCOMPARE(stream(pdf, "/Subtype /Image").left(4), QByteArray("\x99\x66\x66\xFF", 4));
            QVERIFY(stream(pdf, "4 0 obj").contains("/CS0 cs 0 0 0 1 sc\n"));
        }
        // Une page par plan de travail, chacune en CMJN, et le profil une seule fois
        {
            img::Document d(100, 50);
            img::makeArtboard(d, {0, 0, 40, 40}, img::Artboard{}, "Plan A", false);
            img::makeArtboard(d, {50, 0, 60, 40}, img::Artboard{}, "Plan B", false); // il sort du document
            img::convertToProfile(d, img::IccProfile::builtin("coated-cmyk"), {});
            const QByteArray pdf = documentToPdf(d).bytes;
            QVERIFY(pdf.contains("/Count 2") && pdf.count("/ColorSpace [/ICCBased ") == 2 && pdf.count("/N 4 /Alternate") == 1);
            QCOMPARE(stream(pdf, "/Width 60 "), QByteArray(60 * 40 * 4, '\0'));
        }
        // Calques vers fichiers : le calque de pixels garde le mode, et « Inclure le profil ICC » décide du profil
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(40, 20, true));
        Session* s = w.currentSession();
        s->replaceColors(make(img::ColorMode::Cmyk, img::SampleType::U8, "coated-cmyk", false), QStringLiteral("CMJN"));
        for (const bool icc : {true, false}) {
            const QString prefix = icc ? QStringLiteral("avec") : QStringLiteral("sans");
            QCOMPARE(w.exportLayers(s, dir.path(), prefix, QStringLiteral("pdf"), true, true, icc), 1);
            QFile f(dir.filePath(prefix + QStringLiteral("_0000_Fond.pdf")));
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QByteArray pdf = f.readAll();
            QVERIFY(pdf.contains("/Width 20 /Height 20 ") && pdf.contains(icc ? "/ColorSpace [/ICCBased " : "/ColorSpace /DeviceCMYK"));
        }
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
            for (const auto& [mode, profile, name] : {std::tuple{img::ColorMode::Cmyk, "coated-fogra39", "cmjn"}, {img::ColorMode::Grayscale, "gray-gamma-2.2", "gris"}, {img::ColorMode::Rgb, "display-p3", "rvb"}}) {
                QFile f(shots + QStringLiteral("/mode-%1.pdf").arg(QLatin1String(name)));
                QVERIFY(f.open(QIODevice::WriteOnly));
                f.write(documentToPdf(make(mode, img::SampleType::U8, profile, true)).bytes);
            }
        }
    }

    // Enregistrer en PDF : fond aplati, forme et texte en vecteurs ; la relecture redonne l'image
    void pdfRoundTrip()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(400, 200, true));
        Session* s = w.currentSession();
        s->doc().resolution = 300;
        s->newShapeLayer(img::rectShape(20, 20, 60, 40), {200, 30, 30, 255}, QStringLiteral("Rectangle"));
        img::TextContent t;
        t.text = "Été à Nîmes\nligne deux";
        t.size = 36;
        t.m = {1, 0, 0, 1, 100, 80};
        t.styles |= img::TextContent::FauxItalic;
        s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        const int layers = s->doc().layerCount();
        const QImage before = s->render();
        const QString path = dir.filePath(QStringLiteral("doc.pdf"));
        QVERIFY(w.writeFile(w.currentCanvas(), path));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray bytes = file.readAll();
        QVERIFY(bytes.startsWith("%PDF-1.4") && bytes.contains("/MediaBox [0 0 96.00 48.00]") && bytes.contains("<0067>"));
        QCOMPARE(s->doc().layerCount(), layers); // le document ouvert garde ses calques
        // Un emoji en couleurs n'a pas de contour : son calque reste en pixels
        {
            img::Document emoji(200, 100);
            img::Layer l;
            img::TextContent face;
            face.text = "a\xF0\x9F\x98\x80";
            face.size = 40;
            face.m = {1, 0, 0, 1, 20, 60};
            l.text = std::make_shared<const img::TextContent>(face);
            renderTextLayer(l);
            emoji.restore({l}, 0, emoji.selection());
            bool colored = false;
            const auto info = layoutText(*l.text);
            for (const auto& layout : info->layouts)
                for (const QGlyphRun& run : layout->glyphRuns()) colored = colored || !run.rawFont().fontTable("CBLC").isEmpty();
            QCOMPARE(documentToPdf(emoji).bytes.contains("<D83DDE00>"), !colored);
        }
        // Deux couleurs et deux corps dans un texte : il reste en tracés, chacun dans sa couleur ; un faux gras, en pixels
        {
            img::Document two(200, 100);
            img::Layer l;
            img::TextContent c;
            c.text = "ab";
            c.size = 40;
            c.color = {1, 0, 0};
            c.m = {1, 0, 0, 1, 20, 60};
            img::CharStyle blue = c;
            blue.color = {0, 0, 1};
            blue.size = 20;
            c.runs = {{1, blue}};
            l.text = std::make_shared<const img::TextContent>(c);
            auto glyphs = textGlyphs(*layoutText(c));
            QCOMPARE(glyphs.size(), size_t(2));
            if (glyphs[0].color != c.color) std::swap(glyphs[0], glyphs[1]); // Qt range les glyphes par police
            QVERIFY(glyphs.size() == 2 && glyphs[0].color == c.color && glyphs[1].color == blue.color);
            QVERIFY(glyphs[0].path.boundingRect().height() < 2 * glyphs[1].path.boundingRect().height());
            renderTextLayer(l);
            two.restore({l}, 0, two.selection());
            QVERIFY(documentToPdf(two).bytes.contains("<0062>"));
            c.runs[0].style.styles |= img::TextContent::FauxBold;
            two.layer(0).text = std::make_shared<const img::TextContent>(c);
            QVERIFY(!documentToPdf(two).bytes.contains("<0062>"));
        }
        // Un fichier illisible, quelle que soit l'extension
        QFile broken(dir.filePath(QStringLiteral("postscript.ai")));
        QVERIFY(broken.open(QIODevice::WriteOnly));
        broken.write("%!PS-Adobe-3.0");
        broken.close();
        QString why;
        QTimer::singleShot(0, &w, [&why] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                why = box->text();
                box->accept();
            }
        });
        QVERIFY(!w.openFile(broken.fileName()) && why.contains(QStringLiteral("PostScript")));
        // Calques vers fichiers, type PDF
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("calques")));
        const QString out = dir.filePath(QStringLiteral("calques"));
        QCOMPARE(w.exportLayers(s, out, QStringLiteral("doc"), QStringLiteral("pdf"), true, false), layers);
        QCOMPARE(QDir(out).entryList({QStringLiteral("*.pdf")}).size(), layers);
        if (!img::pdfImportAvailable()) QSKIP("sans PDFium");

        // Le même contenu, même avec l'extension .ai
        const QString ai = dir.filePath(QStringLiteral("doc.ai"));
        QVERIFY(QFile::copy(path, ai));
        QVERIFY(w.openFile(ai));
        Session* back = w.currentSession();
        QCOMPARE(back->doc().bounds(), (img::Rect{0, 0, 400, 200}));
        QCOMPARE(back->doc().resolution, 300.0);
        QCOMPARE(QString::fromStdString(back->doc().layer(1).name), QStringLiteral("Page 1"));
        const QImage after = back->render();
        double sum = 0;
        long long ink = 0;
        for (int y = 0; y < 200; ++y)
            for (int x = 0; x < 400; ++x) {
                sum += std::abs(qGreen(after.pixel(x, y)) - qGreen(before.pixel(x, y)));
                ink += 255 - qGreen(before.pixel(x, y));
            }
        QCOMPARE(after.pixelColor(50, 40), QColor(200, 30, 30));
        QVERIFY2(sum < ink * 0.15, qPrintable(QStringLiteral("%1 / %2").arg(sum).arg(ink))); // même contours, lissage différent
    }

    void artboardAndFrameCommands()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto label = [&] { return s->history().label(s->history().index()); };
        // Valide la boîte ouverte par la commande, après set (réglages)
        const auto run = [&](const char* id, std::function<void(QDialog*)> set = {}) {
            QTimer::singleShot(0, &w, [set] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    if (set) set(dlg);
                    dlg->accept();
                }
            });
            w.command(QLatin1String(id))->trigger();
        };
        QVERIFY(!w.command(QStringLiteral("view.show.artboardNames"))->isEnabled()); // pas de plan
        QVERIFY(!w.command(QStringLiteral("layer.frame.convert"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("layer.new.artboardFromGroup"))->isEnabled());

        // Calque › Nouveau › Plan de travail… : la taille du canevas à l'origine, puis à droite du premier
        run("layer.new.artboard");
        QCOMPARE(d.layerCount(), 2);
        QVERIFY(d.layer(1).artboard && d.layer(1).artboard->rect == (img::Rect{0, 0, 200, 100}));
        QCOMPARE(label(), QStringLiteral("Nouveau plan de travail"));
        QVERIFY(w.command(QStringLiteral("view.show.artboardNames"))->isEnabled());
        {
            // Un clic sur le nom d'un plan de travail masqué vise son masque ; la couche de couleur choisie s'en va
            // (PhotoCraft #28376)
            const int at = s->history().index();
            auto* layers = w.findChild<LayersPanel*>();
            layers->fillNameClicked(1);
            QVERIFY(!s->editingMask()); // sans masque
            QVERIFY(s->addMask(Session::MaskKind::RevealAll));
            s->setEditingMask(false);
            s->selectChannel(0, false);
            QVERIFY(!s->allColorsTargeted() && !s->editingMask());
            layers->fillNameClicked(1);
            QVERIFY(s->editingMask() && s->allColorsTargeted());
            s->setEditingMask(false);
            s->jumpTo(at);
        }
        run("layer.new.artboard", [](QDialog* dlg) {
            dlg->findChild<QComboBox*>(QStringLiteral("artboardDialogPreset"))->setCurrentIndex(4); // Android 1080p
            dlg->findChild<QComboBox*>(QStringLiteral("artboardDialogBackground"))->setCurrentIndex(1); // Noir
        });
        const int second = d.active();
        QCOMPARE(d.layer(second).name, std::string("Plan de travail 2"));
        QCOMPARE(d.layer(second).artboard->preset, std::string("Android 1080p"));
        QVERIFY(d.layer(second).artboard->rect == (img::Rect{300, 0, 360, 640}) && d.layer(second).artboard->background == img::Artboard::Background::Black);
        QCOMPARE(d.width(), 660);
        s->undo();
        s->undo();
        QCOMPARE(d.layerCount(), 1);

        // Plan de travail d'après un groupe
        s->setActiveLayer(0);
        s->newLayer(QStringLiteral("Calque 1"), 0, img::BlendMode::Normal, 100, false, std::nullopt);
        const int px = d.active();
        d.layer(px).pixels.fillRect({20, 20, 40, 30}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 200, 100));
        s->commit(QStringLiteral("Remplir"));
        s->groupSelected(QStringLiteral("Groupe 1"), img::BlendMode::PassThrough, 100);
        QVERIFY(w.command(QStringLiteral("layer.new.artboardFromGroup"))->isEnabled());
        w.command(QStringLiteral("layer.new.artboardFromGroup"))->trigger();
        QVERIFY(d.activeLayer()->artboard && d.activeLayer()->artboard->rect == (img::Rect{20, 20, 40, 30}));
        QCOMPARE(label(), QStringLiteral("Plan de travail d'après un groupe"));
        QCOMPARE(w.tools().tool, Tool::Artboard); // l'outil Plan de travail devient l'outil courant (PhotoCraft)
        // Un calque libre déplacé hors du canevas l'agrandit d'un canevas, dans un document à plans de travail
        d.setActive(0);
        d.layer(0).background = false;
        s->moveActiveLayerBy(50, 0);
        s->commitMove(QStringLiteral("Déplacement"));
        QCOMPARE(d.width(), 400);
        s->undo();
        QCOMPARE(d.width(), 200);
        s->undo();
        s->undo();

        // Cadre d'après des calques : le calque devient l'image d'un cadre de taille choisie
        s->setActiveLayer(px);
        run("layer.new.frameFromLayers", [](QDialog* dlg) { dlg->findChild<QDoubleSpinBox*>(QStringLiteral("frameWidth"))->setValue(20); });
        const int f = d.active();
        QVERIFY(d.layer(f).frame && img::frameContent(d, f) == px);
        QCOMPARE(d.layer(f).name, std::string("Cadre 1"));
        QCOMPARE(label(), QStringLiteral("Ajouter un cadre aux calques"));
        const auto cb = d.layer(f).vmask->path.controlBounds();
        QVERIFY(cb && (*cb)[0] == 30 && (*cb)[2] == 50);
        s->undo();

        // Convertir en cadre : un calque de forme devient un cadre vide de sa forme
        s->setActiveLayer(px);
        s->newShapeLayer(img::ellipseShape(100, 10, 50, 40), img::Rgba8{0, 0, 255, 255}, QStringLiteral("Ellipse"));
        QVERIFY(w.command(QStringLiteral("layer.frame.convert"))->isEnabled());
        run("layer.frame.convert");
        QVERIFY(d.activeLayer()->frame && !d.activeLayer()->shape);
        QCOMPARE(d.activeLayer()->name, std::string("Ellipse 1"));
        QCOMPARE(label(), QStringLiteral("Convertir en cadre"));

        // Une taille laissée telle quelle garde celle de la forme, au centième ; l'étape ne la retient pas, et se rejoue à la
        // taille du calque de chacun (PhotoCraft #19453, #19620)
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Cadre"}}}});
        const auto& steps = panel->sets()[0].actions[0].steps;
        const auto shape = [&](double width, double height) {
            s->setActiveLayer(px);
            s->newShapeLayer(img::ellipseShape(100, 10, width, height), img::Rgba8{0, 0, 255, 255}, QStringLiteral("Ellipse"));
        };
        const auto size = [&] {
            const auto r = *d.activeLayer()->vmask->path.controlBounds();
            return QSizeF(r[2] - r[0], r[3] - r[1]);
        };
        const auto near = [](QSizeF a, double x, double y) { return std::abs(a.width() - x) < 0.001 && std::abs(a.height() - y) < 0.001; };
        shape(50.4, 2.5);
        panel->select({0, 0, -1});
        panel->startRecording();
        run("layer.frame.convert", [](QDialog* dlg) {
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("frameWidth"))->value(), 50.);
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("frameHeight"))->value(), 4.); // le moins que le champ prend
        });
        QVERIFY(near(size(), 50.4, 2.5));
        shape(50.4, 20);
        run("layer.frame.convert", [](QDialog* dlg) { dlg->findChild<QDoubleSpinBox*>(QStringLiteral("frameHeight"))->setValue(30); });
        QVERIFY(near(size(), 50.4, 30));
        panel->stop();
        std::vector<img::ActionStep> converts;
        for (const img::ActionStep& step : steps)
            if (step.command == "layer.frame.convert") converts.push_back(step);
        QCOMPARE(converts.size(), size_t(2));
        QCOMPARE(converts[0].values.size(), size_t(3));
        QVERIFY(converts[0].values[1] == "-" && converts[0].values[2] == "-");
        QVERIFY(converts[1].values[1] == "-" && converts[1].values[2] == "s:30");
        shape(70.2, 41);
        QVERIFY(panel->playSteps({converts[0]}));
        QVERIFY(near(size(), 70.2, 41));
        shape(70.2, 30.3);
        QVERIFY(panel->playSteps({converts[1]})); // la hauteur retenue vaut telle quelle
        QVERIFY(near(size(), 70.2, 30));

        // Un texte : le cadre a le contour de ses lettres, creux compris
        s->setActiveLayer(px);
        img::TextContent word;
        word.text = "OI";
        word.size = 40;
        word.m = {1, 0, 0, 1, 20, 60};
        s->newTextLayer(word);
        s->commitText(QStringLiteral("Texte"));
        const img::Path letters = textOutline(*d.activeLayer()->text);
        run("layer.frame.convert");
        QVERIFY(d.activeLayer()->frame && !d.activeLayer()->text);
        QCOMPARE(d.activeLayer()->vmask->path.subpaths.size(), size_t(3)); // le O et son creux, le I
        QVERIFY(d.activeLayer()->vmask->path == letters);

        // Affichage › Afficher › Noms des plans de travail
        QAction* names = w.command(QStringLiteral("view.show.artboardNames"));
        QVERIFY(names->isCheckable() && names->isChecked());
    }

    void artHistoryDepthRefusals()
    {
        img::Document doc(80, 60);
        doc.color.format = {img::ColorMode::Rgb, img::SampleType::U16};
        doc.addLayer("Photo");
        doc.layer(0).background = true;
        doc.layer(0).pixels.fillRect(doc.bounds(), {125, 97, 60, 255});
        Session s(std::move(doc), QStringLiteral("Ouvrir"));
        ToolState tools;
        tools.tool = Tool::ArtHistoryBrush;
        CanvasWidget canvas(&s, &tools);
        canvas.resize(400, 300);
        canvas.show();
        QVERIFY(QTest::qWaitForWindowExposed(&canvas));
        QSignalSpy refused(&canvas, &CanvasWidget::refused);
        const auto check = [&](const QString& part) {
            const int index = s.history().index();
            const auto version = s.doc().layer(0).pixels.revision();
            const auto targetVersion = s.doc().activeLayer()->pixels.revision();
            refused.clear();
            QTest::mouseClick(&canvas, Qt::LeftButton, {}, canvas.fromDoc({20, 20}).toPoint());
            QCOMPARE(refused.count(), 1);
            const auto reason = refused.first().first().toString();
            QVERIFY2(reason.contains(part), qPrintable(reason));
            QCOMPARE(s.doc().layer(0).pixels.revision(), version);
            QCOMPARE(s.doc().activeLayer()->pixels.revision(), targetVersion);
            QCOMPARE(s.history().index(), index);
        };
        check(QStringLiteral("16 bits"));
        s.resizeCanvas(QRect(0, 0, 90, 60), {255, 255, 255, 255});
        check(QStringLiteral("16 bits")); // même si la source n’a pas les mêmes dimensions
        s.undo();
        s.doc().layer(0).background = false;
        check(QStringLiteral("directement modifiables"));
        s.addLayer();
        check(QStringLiteral("directement modifiables"));
        auto& layer = *s.doc().activeLayer();
        layer.locks = img::LockTransparency;
        check(QStringLiteral("directement modifiables"));
        layer.locks = img::LockPixels;
        check(QStringLiteral("verrouillé"));
        layer.locks = img::LockAll;
        check(QStringLiteral("16 bits"));
        layer.locks = 0;
        layer.visible = false;
        check(QStringLiteral("16 bits"));
        layer.visible = true;
        s.newGroup(QStringLiteral("Groupe"));
        check(QStringLiteral("16 bits"));
        const int group = s.doc().active();
        s.addLayer();
        s.doc().setActive(group + 1);
        QVERIFY(s.doc().activeLayer()->group);
        check(QStringLiteral("groupe"));
    }

    void artHistoryPressureAndModes()
    {
        MainWindow w;
        w.resize(1480, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(180, 90, true);
        QTRY_VERIFY(canvas->width() > 200);
        canvas->zoomActual();
        auto* s = canvas->session();
        const auto& d = s->doc();
        s->doc().layer(0).pixels.fillRect(d.bounds(), {0, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 180, 90));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::ArtHistoryBrush);
        auto* mode = w.findChild<QComboBox*>(QStringLiteral("artHistoryMode"));
        QVERIFY(mode && mode->isVisible());
        auto* model = qobject_cast<QStandardItemModel*>(mode->model());
        QVERIFY(model && model->rowCount() == 7);
        QVERIFY(model->item(1)->isEnabled() && model->item(2)->isEnabled());
        for (int i = 3; i < 7; ++i) QVERIFY(!model->item(i)->isEnabled());
        // Touche sans Zone : un seul trait, sur place ; les traits semés autour sont vérifiés dans core_test
        auto* area = w.findChild<QSpinBox*>(QStringLiteral("artArea"));
        QVERIFY(area && area->value() == 50);
        w.findChild<QComboBox*>(QStringLiteral("artStyle"))->setCurrentIndex(5);
        area->setValue(0);
        QVERIFY(w.tools().artStyle == img::ArtStyle::Dab && w.tools().artArea == 0);
        const auto point = canvas->fromDoc({75, 20}).toPoint();
        mode->setCurrentIndex(1);
        QCOMPARE(w.tools().artHistoryBrush.mode, img::BlendMode::Darken);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, point);
        QCOMPARE(d.layer(0).pixelAt(75, 20).r, uint8_t(0));
        mode->setCurrentIndex(2);
        QCOMPARE(w.tools().artHistoryBrush.mode, img::BlendMode::Lighten);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, point);
        QVERIFY(d.layer(0).pixelAt(75, 20).r > 240);
        mode->setCurrentIndex(0);
        auto* opacity = mode->parentWidget()->findChild<QToolButton*>(QStringLiteral("pressureOpacity"));
        auto* size = mode->parentWidget()->findChild<QToolButton*>(QStringLiteral("artPressureSize"));
        QVERIFY(opacity && size);
        opacity->setChecked(true);
        size->setChecked(true);
        auto& b = w.tools().artHistoryBrush;
        QVERIFY(b.pressureSize && b.pressureOpacity);
        b.size = 40;
        b.hardness = 1;
        const auto pen = [&](double x, double pressure) {
            const QPointF pos = canvas->fromDoc({x, 45.5});
            for (const bool press : {true, false}) {
                QTabletEvent event(press ? QEvent::TabletPress : QEvent::TabletRelease, QPointingDevice::primaryPointingDevice(),
                                   pos, canvas->mapToGlobal(pos), pressure, 0, 0, 0, 0, 0, {}, Qt::LeftButton, press ? Qt::LeftButton : Qt::NoButton);
                QApplication::sendEvent(canvas, &event);
            }
        };
        pen(30.5, 0.5);
        QVERIFY(std::abs(int(d.layer(0).pixelAt(30, 45).r) - 128) <= 1);
        QCOMPARE(d.layer(0).pixelAt(30, 62).r, uint8_t(0)); // pointe de 20 px, et un trait de 3 px au plus
        pen(90.5, 1);
        QCOMPARE(d.layer(0).pixelAt(90, 62).r, uint8_t(255)); // pointe de 40 px
        b.hardness = 0.4f;
        pen(145.5, 0.5);
        QCOMPARE(d.layer(0).pixelAt(145, 45).r, uint8_t(255));
        QCOMPARE(d.layer(0).pixelAt(145, 62).r, uint8_t(0));
        const auto change = [&](img::ColorMode space) {
            img::Document doc(180, 90);
            doc.color.format = {space, img::SampleType::U8};
            doc.addLayer("Dessin");
            s->replaceColors(std::move(doc), QStringLiteral("Mode"));
        };
        change(img::ColorMode::Lab);
        QTRY_VERIFY(model->item(3)->isEnabled());
        QVERIFY(!model->item(1)->isEnabled() && !model->item(2)->isEnabled());
        for (int i = 3; i < 7; ++i) QVERIFY(model->item(i)->isEnabled());
        mode->setCurrentIndex(5);
        QCOMPARE(b.mode, img::BlendMode::Color);
        s->selectChannel(0, false);
        QTRY_COMPARE(mode->currentIndex(), 0);
        QVERIFY(!model->item(5)->isEnabled());
        size->click();
        QCOMPARE(b.mode, img::BlendMode::Color);
        s->selectChannel(-1, false);
        QTRY_COMPARE(mode->currentIndex(), 5);
        change(img::ColorMode::Grayscale);
        QTRY_COMPARE(mode->currentIndex(), 0);
        QCOMPARE(b.mode, img::BlendMode::Color);
        change(img::ColorMode::Cmyk);
        QTRY_COMPARE(mode->currentIndex(), 5);
        QVERIFY(model->item(6)->isEnabled());
    }

    void artHistoryBrush()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true); // arrière-plan blanc : l'instantané d'ouverture
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 200, 100}, {0, 0, 255, 255});
        s->notifyPixels(QRect(0, 0, 200, 100));
        s->commit(QStringLiteral("Pinceau"));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        w.setTool(Tool::ArtHistoryBrush);
        QCOMPARE(w.tools().tool, Tool::ArtHistoryBrush);
        // Les dix styles, dont les deux boucles longues, sont disponibles.
        auto* style = w.findChild<QComboBox*>(QStringLiteral("artStyle"));
        QVERIFY(style && style->isVisible() && style->count() == 10);
        QCOMPARE(style->currentText(), QStringLiteral("Serré court"));
        auto* model = qobject_cast<QStandardItemModel*>(style->model());
        QVERIFY(model);
        for (int i = 0; i < style->count(); ++i) QVERIFY(model->item(i)->isEnabled());
        style->setCurrentIndex(7);
        QCOMPARE(w.tools().artStyle, img::ArtStyle::TightCurlLong);
        style->setCurrentIndex(9);
        QCOMPARE(w.tools().artStyle, img::ArtStyle::LooseCurlLong);
        style->setCurrentIndex(0);
        QCOMPARE(w.tools().artArea, 50);
        w.findChild<QSpinBox*>(QStringLiteral("artArea"))->setValue(0); // les traits partent du geste, pas d'autour
        w.tools().artHistoryBrush.size = 20;
        w.tools().artHistoryBrush.hardness = 1;
        // Un trait horizontal : le blanc de l'instantané revient le long du trait
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(40, 50));
        for (int x = 45; x <= 160; x += 5) {
            QMouseEvent move(QEvent::MouseMove, QPointF(at(x, 50)), canvas->mapToGlobal(QPointF(at(x, 50))), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(canvas, &move);
        }
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(160, 50));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Forme d'historique artistique"));
        QVERIFY(d.layer(0).pixels.pixel(100, 50) == (img::Rgba8{255, 255, 255, 255}));
        QVERIFY(d.layer(0).pixels.pixel(100, 10) == (img::Rgba8{0, 0, 255, 255}));
        // Tolérance élevée, source bleue : seules les zones très différentes d'elle sont peintes (presque bleu à gauche :
        // laissé ; noir à droite : repeint)
        s->undo();
        const int blue = s->history().index();
        const auto across = [&](img::Rgba8 left, img::Rgba8 right) {
            d.layer(0).pixels.fillRect({0, 0, 100, 100}, left);
            d.layer(0).pixels.fillRect({100, 0, 100, 100}, right);
            s->notifyPixels(QRect(0, 0, 200, 100));
            s->commit(QStringLiteral("Pinceau"));
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(20, 50));
            for (int x = 25; x <= 180; x += 5) {
                QMouseEvent move(QEvent::MouseMove, QPointF(at(x, 50)), canvas->mapToGlobal(QPointF(at(x, 50))), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(180, 50));
        };
        w.tools().artTolerance = 50;
        QVERIFY(s->setHistorySource(blue));
        across({10, 10, 250, 255}, {0, 0, 0, 255});
        QVERIFY(d.layer(0).pixels.pixel(50, 50) == (img::Rgba8{10, 10, 250, 255}));
        QVERIFY(d.layer(0).pixels.pixel(150, 50) == (img::Rgba8{0, 0, 255, 255}));
        // Source blanche : un trait part aussi du gris presque blanc, proche du blanc (PhotoCraft #28459)
        QVERIFY(s->setHistorySource(0));
        across({250, 250, 250, 255}, {0, 0, 255, 255});
        QVERIFY(d.layer(0).pixels.pixel(50, 50) == (img::Rgba8{255, 255, 255, 255}));
        QVERIFY(d.layer(0).pixels.pixel(150, 50) == (img::Rgba8{255, 255, 255, 255}));
        w.tools().artTolerance = 0;
    }

    // Bouton maintenu : la Forme d'historique artistique continue de peindre dans la Zone, en un seul état (PhotoCraft #12625)
    // Mode Masque entré sans sélection : la flèche simple, jusqu'à ce qu'une autre couche soit la cible (PhotoCraft #19629)
    void quickMaskMoveCursor()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, false);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::Move);
        const QCursor move = paintcursors::arrowWithIcon(QLatin1String(toolInfo(Tool::Move).icon), canvas->devicePixelRatioF());
        const auto at = [&](double x, double y) {
            const QPointF p = canvas->fromDoc({x, y});
            QEnterEvent enter(p, p, canvas->mapToGlobal(p));
            QApplication::sendEvent(canvas, &enter);
            QMouseEvent over(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::NoButton, QGuiApplication::keyboardModifiers());
            QApplication::sendEvent(canvas, &over);
            return canvas->cursor();
        };
        QCOMPARE(at(100, 50), move);
        s->toggleQuickMask();
        QCOMPARE(at(101, 50).shape(), Qt::ArrowCursor);
        QTest::keyPress(canvas, Qt::Key_Alt, Qt::AltModifier);
        QCOMPARE(canvas->cursor().shape(), Qt::DragCopyCursor);
        QTest::keyRelease(canvas, Qt::Key_Alt, Qt::NoModifier);
        s->toggleQuickMask();
        QCOMPARE(at(100, 50), move);
        // Entré avec une sélection : la croix de l'outil
        s->selectMask(img::Mask::rect(200, 100, {20, 20, 20, 20}), QStringLiteral("Sélection"));
        s->toggleQuickMask();
        QCOMPARE(at(30, 30), move);
        QCOMPARE(at(120, 50), move);
        s->toggleQuickMask();
        s->setUnsaved(false);
    }

    // Préférences › Journal de l'historique : une ligne par état dans un fichier texte (PhotoCraft, history_log)
    void historyLogFile()
    {
        const Preferences saved = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(saved); });
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("journal.txt"));
        const auto lines = [&] {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts) : QStringList();
        };
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto choose = [&](bool on, const QString& file, int detail) {
            QTimer::singleShot(0, &w, [=] {
                QWidget* dlg = QApplication::activeModalWidget();
                auto* box = dlg->findChild<QCheckBox*>(QStringLiteral("prefHistoryLog"));
                auto* field = dlg->findChild<QLineEdit*>(QStringLiteral("prefHistoryLogFile"));
                auto* items = dlg->findChild<QComboBox*>(QStringLiteral("prefHistoryLogDetail"));
                QVERIFY(box && field && items);
                field->setText(file);
                box->setChecked(on);
                QCOMPARE(field->isEnabled(), on);
                items->setCurrentIndex(detail);
                static_cast<QDialog*>(dlg)->accept();
            });
            w.command(QStringLiteral("edit.preferences.historyLog"))->trigger();
        };
        Session* s = w.newDocument(40, 30, false)->session();
        QVERIFY(lines().isEmpty()); // décoché au départ
        choose(true, path, 1);
        s->fill(img::Rgba8{255, 0, 0, 255}, {}, QStringLiteral("Remplir"));
        w.command(QStringLiteral("edit.undo"))->trigger();
        w.command(QStringLiteral("edit.redo"))->trigger();
        QCOMPARE(lines(), (QStringList{QStringLiteral("Remplir"), QStringLiteral("Annuler"), QStringLiteral("Rétablir")}));
        choose(true, path, 2); // la commande en plus
        w.command(QStringLiteral("select.all"))->trigger();
        QVERIFY2(lines().last().endsWith(QStringLiteral("  select.all")), qPrintable(lines().last()));
        choose(true, path, 0); // les documents seulement
        const auto count = lines().size();
        s->fill(img::Rgba8{0, 0, 255, 255}, {}, QStringLiteral("Remplir"));
        QCOMPARE(lines().size(), count);
        w.newDocument(10, 10, false)->session()->setUnsaved(false);
        QCOMPARE(lines().size(), count + 1);
        // Un fichier qui ne s'écrit pas : le message le dit, l'état reste
        choose(true, dir.filePath(QStringLiteral("absent/journal.txt")), 1);
        const int at = s->history().index();
        s->fill(img::Rgba8{0, 255, 0, 255}, {}, QStringLiteral("Remplir"));
        QCOMPARE(s->history().index(), at + 1);
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("absent/journal.txt")));
        choose(false, path, 1);
        s->fill(img::Rgba8{0, 0, 0, 255}, {}, QStringLiteral("Remplir"));
        QCOMPARE(lines().size(), count + 1);
        s->setUnsaved(false);
    }

    void artHistoryHeldPress()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 200, 100}, {0, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 200, 100));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::ArtHistoryBrush);
        w.tools().artArea = 50;
        w.tools().artHistoryBrush.size = 4;
        w.tools().artHistoryBrush.hardness = 1;
        const auto restored = [&] {
            int n = 0;
            for (int y = 0; y < 100; ++y)
                for (int x = 0; x < 200; ++x) n += s->doc().layer(0).pixels.pixel(x, y).r > 128;
            return n;
        };
        const int states = s->history().count();
        const QPoint at = canvas->fromDoc({100, 50}).toPoint();
        QTest::mousePress(canvas, Qt::LeftButton, {}, at);
        const int click = restored();
        QVERIFY(click > 0);
        QTRY_VERIFY_WITH_TIMEOUT(restored() > click, 3000);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at);
        const int held = restored();
        QTest::qWait(60);
        QCOMPARE(restored(), held); // plus rien après le relâchement
        QCOMPARE(s->history().count(), states + 1);
        s->undo();
        QCOMPARE(restored(), 0);
        s->setUnsaved(false);
    }

    void backgroundEraserOnBackground()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        QVERIFY(s->doc().layer(0).background);
        w.setTool(Tool::BackgroundEraser);
        const QPoint p = canvas->fromDoc({100, 50}).toPoint();
        const int states = s->history().count();
        QTest::mousePress(canvas, Qt::LeftButton, {}, p);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, p);
        // L'arrière-plan devient « Calque 0 » dans le même état que le trait
        QVERIFY(!s->doc().layer(0).background);
        QCOMPARE(s->doc().layer(0).name, std::string("Calque 0"));
        QCOMPARE(s->doc().layer(0).pixels.pixel(100, 50).a, 0);
        QCOMPARE(s->history().count(), states + 1);
        s->undo();
        QVERIFY(s->doc().layer(0).background);
    }

    void redEyeTool()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({40, 40, 20, 20}, {240, 20, 20, 255});
        s->commit("Pinceau");
        w.setTool(Tool::RedEye);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({50, 50}).toPoint());
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Outil Yeux rouges"));
        QVERIFY(s->doc().layer(0).pixels.pixel(50, 50).r < 150);
        // Pas de rouge près du clic (taille de pupille 1 : rayon de 8 px) : aucun état
        w.tools().redEye.pupil = 1;
        const int states = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({5, 5}).toPoint());
        QCOMPARE(s->history().count(), states);
        // Un rectangle tracé autour de l'œil : la recherche couvre tout le rectangle (Photoshop)
        s->doc().layer(0).pixels.fillRect({5, 70, 20, 20}, {240, 20, 20, 255});
        s->commit("Pinceau");
        QTest::mousePress(canvas, Qt::LeftButton, {}, canvas->fromDoc({2, 65}).toPoint());
        QTest::mouseMove(canvas, canvas->fromDoc({30, 80}).toPoint());
        QTest::mouseMove(canvas, canvas->fromDoc({30, 95}).toPoint());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->fromDoc({30, 95}).toPoint());
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Outil Yeux rouges"));
        QVERIFY(s->doc().layer(0).pixels.pixel(15, 80).r < 150);
    }

    void ruler()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::Ruler);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](Qt::KeyboardModifiers mods, QPointF a, QPointF b) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(a.x(), a.y()));
            QTest::mouseMove(canvas, at(b.x(), b.y()));
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(b.x(), b.y()));
        };
        drag({}, {20, 50}, {180, 40});
        QVERIFY(canvas->ruler());
        // La ligne est gardée dans le document (et le fichier), hors de l'historique (règle de PhotoCraft)
        {
            QVERIFY(s->doc().ruler);
            QCOMPARE(s->doc().ruler->x2, canvas->ruler()->end.x());
            const std::vector<uint8_t> bytes = img::encodeDocument(s->doc());
            img::Document back(1, 1);
            std::string error;
            QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), back, error));
            QVERIFY(back.ruler && back.ruler->x1 == s->doc().ruler->x1 && !back.ruler->protractor);
            QCOMPARE(s->history().count(), 1); // pas d'état d'historique
            Session reopened(std::move(back), QStringLiteral("Ouvrir"));
            CanvasWidget view(&reopened, &w.tools());
            QVERIFY(view.ruler() && view.ruler()->start == canvas->ruler()->start);
        }
        auto* angle = w.findChild<QLabel*>(QStringLiteral("ruler4"));
        QVERIFY(angle && angle->text().startsWith(QStringLiteral("3.")));
        // Panneau Informations : A et D de la règle, X et Y à son début, L et H sa taille (PhotoCraft #11991)
        {
            QTest::mouseMove(canvas, at(100, 80));
            auto* info = w.findChild<QLabel*>(QStringLiteral("infoAngle"));
            QVERIFY(info);
            QTRY_VERIFY(!info->parentWidget()->isHidden());
            QTRY_COMPARE(info->text(), QLocale().toString(std::atan2(10.0, 160.0) * 180 / M_PI, 'f', 1) + QStringLiteral("°"));
            QTRY_COMPARE(w.findChild<QLabel*>(QStringLiteral("infoLength"))->text(), QLocale().toString(std::hypot(160.0, 10.0), 'f', 2));
            // Un angle à peine négatif, arrondi à zéro : « 0,0° », pas « -0,0° » (PhotoCraft #24077)
            {
                const img::Document::RulerLine keep = *s->doc().ruler;
                s->doc().ruler->y2 = s->doc().ruler->y1 + 0.1;
                s->doc().ruler->x2 = s->doc().ruler->x1 + 200;
                QTest::mouseMove(canvas, at(101, 80));
                QTRY_COMPARE(info->text(), QLocale().toString(0.0, 'f', 1) + QStringLiteral("°"));
                *s->doc().ruler = keep;
                QTest::mouseMove(canvas, at(100, 80));
            }
            w.setTool(Tool::Brush);
            QVERIFY(info->parentWidget()->isHidden());
            w.setTool(Tool::Ruler);
            QTest::mouseMove(canvas, at(100, 80));
            QVERIFY(!info->parentWidget()->isHidden());
        }
        // « Utiliser l'échelle de mesure » : longueurs dans les unités de l'échelle
        s->doc().scale = {10, 1, "mm"};
        auto* l1 = w.findChild<QLabel*>(QStringLiteral("ruler5"));
        QVERIFY(l1->text().endsWith(QStringLiteral(" px")));
        // Les longueurs sont dans l'unité des règles ; en pixels quand elles sont cachées (PhotoCraft)
        {
            auto* x = w.findChild<QLabel*>(QStringLiteral("ruler0"));
            auto* width = w.findChild<QLabel*>(QStringLiteral("ruler2"));
            const double length = std::hypot(160.0, 10.0), dpi = s->doc().resolution;
            QCOMPARE(l1->text(), QString::number(length, 'f', 2) + QStringLiteral(" px"));
            QCOMPARE(width->text(), QStringLiteral("160 px"));
            w.setRulerUnit(1);
            QCOMPARE(width->text(), QStringLiteral("160 px"));
            w.command(QStringLiteral("view.rulers"))->trigger();
            QCOMPARE(width->text(), QString::number(160 / dpi, 'f', 3) + QStringLiteral(" in"));
            QCOMPARE(l1->text(), QString::number(length / dpi, 'f', 3) + QStringLiteral(" in"));
            w.setRulerUnit(6);
            QCOMPARE(width->text(), QStringLiteral("80.0 %"));
            QVERIFY(l1->text().isEmpty() && x->text().endsWith(QStringLiteral(" %")));
            // Le panneau Informations aussi (menu de ses unités : 0d7b3509b4)
            // (hors de la Règle : sa mesure remplace X/Y et L/H)
            w.setTool(Tool::Brush);
            auto* info = w.findChild<InfoPanel*>();
            info->setAreaSize(QSizeF(50, 20));
            QVERIFY(info->text().contains(QStringLiteral("25")));
            info->setPointer({{}, QPointF(50, 20)});
            QVERIFY(info->text().contains(QStringLiteral("25.0%")));
            info->setAreaSize({});
            w.setTool(Tool::Ruler);
            w.setRulerUnit(0);
            w.command(QStringLiteral("view.rulers"))->trigger();
        }
        w.findChild<QCheckBox*>(QStringLiteral("rulerUseScale"))->setChecked(true);
        QCOMPARE(l1->text(), QStringLiteral("%1 mm").arg(QString::number(std::hypot(160.0, 10.0) / 10, 'f', 2)));
        w.findChild<QCheckBox*>(QStringLiteral("rulerUseScale"))->setChecked(false);
        s->doc().scale = {};
        // Rapporteur : Alt depuis l'origine
        drag(Qt::AltModifier, {20, 50}, {20, 10});
        QVERIFY(canvas->ruler()->protractor);
        QVERIFY(!w.findChild<QLabel*>(QStringLiteral("ruler6"))->text().isEmpty());
        // Redresser l'arrière-plan : le document tourne puis est recadré, en un seul état
        const int states = s->history().count();
        QVERIFY(canvas->straightenLayer(false));
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Redresser le calque"));
        QVERIFY(s->doc().width() < 200 && s->doc().width() > 150);
        QVERIFY(!canvas->ruler());
        QVERIFY(!s->doc().ruler);
        s->undo();
        QCOMPARE(s->doc().width(), 200);
        // Un calque ordinaire tourne seul, la taille reste
        s->addLayer();
        s->doc().layer(1).pixels.fillRect({50, 40, 100, 20}, {255, 0, 0, 255});
        drag({}, {20, 50}, {180, 40});
        QVERIFY(canvas->straightenLayer(false));
        QCOMPARE(s->doc().width(), 200);
        QVERIFY(s->doc().layer(1).bounds().h > 20);
        // Un clic sans glisser garde la ligne (PhotoCraft #11980)
        drag({}, {20, 50}, {180, 40});
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(100, 80));
        QVERIFY(canvas->ruler());
    }

    void longMenusScroll()
    {
        // Un menu plus haut que l'écran défile (flèches en haut et en bas) au lieu de dépasser, comme Photoshop
        QMenu menu;
        for (int i = 0; i < 300; ++i) menu.addAction(QStringLiteral("Commande %1").arg(i));
        QVERIFY(menu.style()->styleHint(QStyle::SH_Menu_Scrollable, nullptr, &menu));
        const QRect screen = QGuiApplication::primaryScreen()->availableGeometry();
        menu.popup(screen.topLeft());
        QVERIFY(QTest::qWaitForWindowExposed(&menu));
        QTRY_VERIFY2(menu.geometry().bottom() <= screen.bottom(),
                      qPrintable(QStringLiteral("%1,%2 %3x%4 écran %5").arg(menu.x()).arg(menu.y()).arg(menu.width())
                                     .arg(menu.height()).arg(screen.height())));
        // Changement de thème après l'ouverture (X11) : le menu reste dans l'écran
        QEvent theme(QEvent::StyleChange);
        QApplication::sendEvent(&menu, &theme);
        QVERIFY(menu.geometry().bottom() <= screen.bottom());
        QVERIFY(menu.height() > screen.height() / 2);
        QVERIFY(menu.width() < 400); // une seule colonne
        menu.close();
    }

    void beautyRetouchLayer()
    {
        const QString dir = QStringLiteral(IMAGINE_TEST_FIXTURES "/../../examples/plugins/beauty-retouch-c");
        QSettings().setValue(QStringLiteral("prefs/extraPluginsOn"), true);
        QSettings().setValue(QStringLiteral("prefs/extraPluginsFolder"), dir);
        const auto restore = qScopeGuard([] {
            QSettings().remove(QStringLiteral("prefs/extraPluginsOn"));
            QSettings().remove(QStringLiteral("prefs/extraPluginsFolder"));
            QSettings().remove(QStringLiteral("plugins/params/org.imagine.beauty-retouch"));
            img::plugin::registry::clear();
        });
        MainWindow w;
        Session* s = w.newDocument(40, 30, false)->session();
        img::Document& doc = s->doc();
        doc.layer(0).pixels.fillRect(doc.bounds(), {100, 75, 58, 128});
        const img::Rgba8 red{113, 70, 56, 128};
        doc.layer(0).pixels.fillRect({10, 12, 2, 2}, red);
        doc.layer(0).pixels.fillRect({24, 12, 2, 2}, red);
        doc.setSelection(img::Mask::rect(40, 30, {5, 5, 15, 20}));
        doc.layer(0).mask.emplace(210);
        s->commit(QStringLiteral("Portrait"));
        const int initial = s->history().index();
        const auto source = doc.layer(0).pixels;
        const QString id = QStringLiteral("org.imagine.beauty-retouch");
        QVERIFY(img::plugin::registry::get(id.toStdString()));
        auto run = [&](bool accept, bool neutral) {
            QTimer::singleShot(0, [=] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                const QList<QDoubleSpinBox*> tones{dlg->findChild<QDoubleSpinBox*>(QStringLiteral("plugin_lissage_fin")),
                                                   dlg->findChild<QDoubleSpinBox*>(QStringLiteral("plugin_lissage_moyen")),
                                                   dlg->findChild<QDoubleSpinBox*>(QStringLiteral("plugin_lissage_large"))};
                auto* redness = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("plugin_corriger_les_rougeurs"));
                QVERIFY(!tones.contains(nullptr) && redness);
                QVERIFY(dlg->findChild<QComboBox*>(QStringLiteral("plugin_affichage")));
                auto* presets = dlg->findChild<QComboBox*>("pluginPresets");
                auto* sections = dlg->findChild<QTabBar*>("pluginSections");
                QVERIFY(presets && presets->count() == 5 && sections && sections->count() == 3);
                if (!accept) {
                    QVERIFY(tones[0]->isVisible() && !redness->isVisible());
                    presets->setCurrentText(QStringLiteral("Rougeurs"));
                    QCOMPARE(redness->value(), 80.);
                    QCOMPARE(tones[0]->value(), 0.);
                    sections->setCurrentIndex(1);
                    QVERIFY(!tones[0]->isVisible() && redness->isVisible());
                    redness->setValue(73);
                    QTRY_COMPARE(presets->currentIndex(), -1);
                    sections->setCurrentIndex(2);
                    QVERIFY(dlg->findChild<QCheckBox*>("plugin_cibler_la_peau")->isVisible());
                    auto* display = dlg->findChild<QComboBox*>("plugin_affichage");
                    QVERIFY(display->isVisible());
                    display->setCurrentIndex(1);
                    presets->setCurrentText(QStringLiteral("Naturel"));
                    QCOMPARE(display->currentIndex(), 0);
                    QCOMPARE(tones[0]->value(), 5.);
                    presets->setCurrentIndex(0);
                    QCOMPARE(tones[0]->value(), 15.);
                    QCOMPARE(redness->value(), 50.);
                }
                for (QDoubleSpinBox* tone : tones) tone->setValue(neutral ? 0 : 60);
                redness->setValue(neutral ? 0 : 100);
                if (accept) dlg->accept();
                else dlg->reject();
            });
            w.runPlugin(id);
        };
        run(false, false);
        run(true, true);
        QCOMPARE(doc.layerCount(), 1);
        QCOMPARE(s->history().index(), initial);
        QVERIFY(doc.layer(0).pixels.sameTiles(source));
        run(true, false);
        QCOMPARE(doc.layerCount(), 2);
        QCOMPARE(doc.active(), 1);
        QCOMPARE(s->history().index(), initial + 1);
        QVERIFY(doc.layer(0).pixels.sameTiles(source));
        QVERIFY(!doc.layer(0).visible && doc.layer(1).visible);
        QVERIFY(doc.layer(1).mask && doc.layer(1).mask->outside() == 210);
        const auto corrected = doc.layer(1).pixels.pixel(10, 12);
        QVERIFY(corrected.r < red.r && corrected.a == red.a);
        QCOMPARE(doc.layer(1).pixels.pixel(24, 12), red);
        const auto saved = img::encodeDocument(doc);
        img::Document reopened;
        std::string error;
        QVERIFY(img::decodeDocument(saved.data(), saved.size(), reopened, error));
        QCOMPARE(reopened.layerCount(), 2);
        QCOMPARE(reopened.layer(0).pixels.pixel(10, 12), red);
        QCOMPARE(reopened.layer(1).pixels.pixel(10, 12), corrected);
        s->undo();
        QCOMPARE(doc.layerCount(), 1);
        QVERIFY(doc.layer(0).visible);
        w.command(QStringLiteral("filter.lastFilter"))->trigger();
        QCOMPARE(doc.layerCount(), 2);
        QCOMPARE(doc.layer(1).pixels.pixel(10, 12), corrected);
        QVERIFY(doc.layer(0).pixels.sameTiles(source));
    }

    // Aperçu des modules externes : zone visible calculée à la résolution affichée, zoom, déplacement, séparateur
    void pluginPreview()
    {
        img::plugin::Error e;
        const auto plugin = img::plugin::registry::loadFile(IMAGINE_TEST_FIXTURES "/../../examples/plugins/beauty-retouch-c/beauty-retouch.wasm", {}, &e);
        QVERIFY2(plugin, e.message.c_str());
        const auto params = [](const char* text) { return *img::json::parse(text); };

        // Longueurs « px » à l'échelle de l'aperçu, jamais sous un minimum positif
        const auto bounded = img::plugin::Manifest::parse(
            R"({"id":"a","name":"A","kind":"filter","params":{"r":{"type":"int","min":2,"max":40,"default":8,"unit":"px"},"n":{"type":"int","min":1,"max":9,"default":3}}})", &e);
        QVERIFY(bounded);
        QCOMPARE(bounded->previewScale(params("{}"), 0.1), 0.25);
        QCOMPARE(bounded->previewScale(params(R"({"r":40})"), 0.1), 0.1);
        QCOMPARE(bounded->scaled(params(R"({"r":40,"n":3})"), 0.25).find("r")->toNumber(), 10.0);
        QCOMPARE(bounded->scaled(params(R"({"r":40,"n":3})"), 0.25).find("n")->toNumber(), 3.0);

        MainWindow w;
        Session* s = w.newDocument(3000, 2000, false)->session();
        img::Document& doc = s->doc();
        doc.layer(0).pixels.fillRect(doc.bounds(), {200, 150, 120, 255});
        doc.layer(0).pixels.fillRect({1000, 900, 40, 40}, {190, 142, 114, 255}); // plaque plus sombre
        doc.setSelection(img::Mask::rect(3000, 2000, {500, 0, 1500, 2000}));
        s->commit(QStringLiteral("Portrait"));
        const auto source = doc.layer(0).pixels;

        PluginPreview view(s, plugin);
        view.resize(620, 420);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const char* mask = R"({"affichage":"Masque de peau"})";
        view.setParams(params(mask));
        QTRY_VERIFY(view.settled());
        QVERIFY(!view.error());
        QCOMPARE(view.zoom(), 0.2);
        // Le masque de peau est blanc dans la sélection, l'image est intacte dehors et dans le document
        QCOMPARE(view.resultAt({1500, 1000}), QColor(255, 255, 255));
        QCOMPARE(view.resultAt({200, 1000}), QColor(200, 150, 120));
        QVERIFY(doc.layer(0).pixels.sameTiles(source));

        // Séparateur au milieu : avant à gauche, après à droite
        const auto at = [&](QPoint p) { return view.grab().toImage().pixelColor(p * view.devicePixelRatioF()); };
        QCOMPARE(at({250, 100}), QColor(200, 150, 120));
        QCOMPARE(at({360, 100}), QColor(255, 255, 255));
        const QPoint grip(310, 210);
        QTest::mousePress(&view, Qt::LeftButton, {}, grip);
        QTest::mouseMove(&view, QPoint(155, 210));
        QTest::mouseRelease(&view, Qt::LeftButton, {}, QPoint(155, 210));
        QCOMPARE(view.split(), 0.25);
        QCOMPARE(at({250, 100}), QColor(255, 255, 255));
        QTest::mouseDClick(&view, Qt::LeftButton, {}, QPoint(155, 100));
        QCOMPARE(view.split(), 0.5);
        view.setCompared(false);
        QCOMPARE(at({250, 100}), QColor(255, 255, 255));
        view.setEffectShown(false);
        QCOMPARE(at({360, 100}), QColor(200, 150, 120));
        view.setEffectShown(true);

        // À 100 %, l'aperçu rend les pixels qu'OK appliquera ; un déplacement calcule la nouvelle zone
        const char* smooth = R"({"lissage_large":100,"lissage_moyen":100,"rayon":10})";
        view.setParams(params(smooth));
        view.zoomTo(1);
        QTRY_VERIFY(view.settled());
        QTest::mousePress(&view, Qt::LeftButton, {}, QPoint(50, 50));
        QTest::mouseMove(&view, QPoint(530, 130));
        QTest::mouseRelease(&view, Qt::LeftButton, {}, QPoint(530, 130));
        QTRY_VERIFY(view.settled());
        auto error = std::make_shared<std::optional<img::plugin::Error>>();
        auto fn = pluginFilterFn(plugin, params(smooth), QSize(3000, 2000), error);
        img::Plane whole = doc.layer(0), cropped = doc.layer(0);
        makePluginFilter(s, fn, error, true)(whole, doc.bounds(), doc.selection());
        makePluginFilter(s, fn, error, true, plugin->manifest().overlap)(cropped, doc.bounds(), doc.selection());
        for (const QPoint p : {QPoint(1002, 920), QPoint(1020, 920), QPoint(995, 899), QPoint(1100, 920)}) {
            const auto px = whole.pixels.pixel(p.x(), p.y());
            QCOMPARE(view.resultAt(p), QColor(px.r, px.g, px.b));
            QCOMPARE(cropped.pixels.pixel(p.x(), p.y()), px); // sélection : même résultat sans calculer toute l'image
        }
        QVERIFY(whole.pixels.pixel(1002, 920) != source.pixel(1002, 920));

        // Fermer pendant un calcul est sans danger
        for (int i = 0; i < 5; ++i) {
            PluginPreview closing(s, plugin);
            closing.resize(600, 400);
            closing.show();
            closing.setParams(params(smooth));
            QCoreApplication::processEvents();
        }
    }

    // Un module reçoit les couches du document : même résultat dans l'aperçu et à OK
    void pluginsOnExactValues()
    {
        QFile file(QStringLiteral(IMAGINE_TEST_FIXTURES "/invert.wasm"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray bytes = file.readAll();
        img::plugin::Error e;
        const auto plugin = img::plugin::Plugin::load(std::vector<uint8_t>(bytes.begin(), bytes.end()), {}, &e);
        QVERIFY(plugin);
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(700, 520, false);
        Session* s = canvas->session();
        w.command(QStringLiteral("image.mode.cmyk"))->trigger();
        w.command(QStringLiteral("image.mode.bits16"))->trigger();
        std::vector<float> px;
        for (int i = 0; i < 700 * 520; ++i) px.insert(px.end(), {.1234f, .2345f, .3456f, .9f, 1.f});
        img::writeNative(s->doc().layer(0).pixels, s->doc().color, s->doc().bounds(), px.data());
        s->pixelsChanged(QRect(0, 0, 700, 520));
        s->commit(QStringLiteral("Image"));
        auto error = std::make_shared<std::optional<img::plugin::Error>>();
        const auto fn = pluginFilterFn(plugin, img::json::Value::object(), QSize(700, 520), error);
        {
            PluginPreview view(s, plugin);
            view.resize(500, 400);
            view.show();
            QVERIFY(QTest::qWaitForWindowExposed(&view));
            view.setParams(img::json::Value::object());
            QTRY_VERIFY(view.settled());
            QVERIFY(!view.error());
            img::Plane whole = s->doc().layer(0);
            makePluginFilter(s, fn, error)(whole, s->doc().bounds(), s->doc().selection());
            const auto same = [&](QPoint p) {
                const QColor shown = view.resultAt(p);
                const img::Rgba8 want = whole.pixels.pixel(p.x(), p.y());
                return std::abs(shown.red() - want.r) <= 1 && std::abs(shown.green() - want.g) <= 1 && std::abs(shown.blue() - want.b) <= 1;
            };
            QVERIFY(same({300, 200})); // réduit
            view.zoomTo(1);
            QTRY_VERIFY(view.settled());
            QVERIFY(same({350, 260})); // pleine taille
        }
        QVERIFY(s->applyFilterNow(makePluginFilter(s, fn, error), QStringLiteral("Invert")));
        std::array<float, 5> v{};
        img::readNative(s->doc().layer(0).pixels, s->doc().color, {10, 10, 1, 1}, v.data());
        const std::array<float, 5> want{.8766f, .7655f, .6544f, .1f, 1.f};
        for (size_t c = 0; c < 5; ++c) QVERIFY2(std::abs(v[c] - want[c]) < 3e-5f, qPrintable(QString::number(v[c])));
        // Un calque qui dépasse du document : le module le change aussi dehors, sauf avec une sélection
        const auto beyond = [] {
            img::Plane layer;
            layer.pixels.fillRect({-20, 0, 60, 40}, {10, 20, 30, 255});
            return layer;
        };
        img::Plane wide = beyond();
        const auto inverted = pluginFilterFn(plugin, img::json::Value::object(), QSize(20, 20), error);
        QCOMPARE(makePluginFilter(s, inverted, error)(wide, img::Rect{0, 0, 20, 20}, {}), (img::Rect{-20, 0, 60, 40}));
        QVERIFY(wide.pixelAt(-15, 5).r == 245 && wide.pixelAt(5, 5).r == 245 && wide.pixelAt(35, 35).b == 225);
        wide = beyond();
        makePluginFilter(s, inverted, error, false, 0)(wide, img::Rect{0, 0, 20, 20}, img::Mask::rect(20, 20, {0, 0, 10, 10}));
        QVERIFY(wide.pixelAt(-15, 5).r == 10 && wide.pixelAt(5, 5).r == 245 && wide.pixelAt(15, 5).r == 10);
        // Une copie du calque (extension d'Imagine) reçoit toujours du RVB : Retouche beauté marche en CMJN et en 32 bits
        QFile beauty(QStringLiteral(IMAGINE_TEST_FIXTURES "/../../examples/plugins/beauty-retouch-c/beauty-retouch.wasm"));
        QVERIFY(beauty.open(QIODevice::ReadOnly));
        const QByteArray code = beauty.readAll();
        const auto retouch = img::plugin::Plugin::load(std::vector<uint8_t>(code.begin(), code.end()), {}, &e);
        QVERIFY(retouch);
        const auto skin = pluginFilterFn(retouch, *img::json::parse(R"({"affichage":"Masque de peau"})"), QSize(700, 520), error);
        for (const img::PixelFormat f : {img::PixelFormat{img::ColorMode::Cmyk, img::SampleType::U16}, img::PixelFormat{img::ColorMode::Rgb, img::SampleType::F32}}) {
            img::DocumentColor c;
            c.format = f;
            img::Plane layer;
            layer.pixels.setColor(std::make_shared<const img::DocumentColor>(c));
            const auto tone = img::PaintColor::fromSrgb(c, {200 / 255.f, 150 / 255.f, 120 / 255.f, 1}).native;
            std::vector<float> tones;
            for (int i = 0; i < 700 * 520; ++i) tones.insert(tones.end(), tone.begin(), tone.begin() + f.channels());
            img::writeNative(layer.pixels, c, {0, 0, 700, 520}, tones.data());
            QVERIFY(!makePluginFilter(s, skin, error, true, retouch->manifest().overlap)(layer, img::Rect{0, 0, 700, 520}, {}).empty());
            QVERIFY(!error->has_value());
            const img::Rgba8 p = layer.pixels.pixel(350, 260); // de la peau : blanc
            QVERIFY(p.r > 250 && p.g > 250 && p.b > 250);
        }
        // Un masque 16 bits : une seule couche, à sa profondeur
        img::Plane mask;
        const std::vector<float> gray(700 * 520, .1234f);
        img::writeCoverage(mask.pixels, img::SampleType::U16, {0, 0, 700, 520}, gray.data());
        img::applyCoverageFilter(mask, {0, 0, 700, 520}, {}, fn.exact.native);
        float one = 0;
        img::readCoverage(mask.pixels, 30, 30, 1, &one);
        QVERIFY(std::abs(one - .8766f) < 3e-5f);
    }

    void filterFactoryPlugins()
    {
        // Filtres Filter Factory dans le dossier supplémentaire : un .8bf avec boîte (catégorie « Essais »), un .8bf
        // sans boîte rangé dans la catégorie « Bruit » (sous-menu de Photoshop qui existe déjà), un .afs
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto write = [&](const QString& name, const std::vector<uint8_t>& bytes) {
            QFile f(dir.filePath(name));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<qint64>(bytes.size()));
        };
        ffbuild::Spec boxed;
        boxed.title = "Décalage";
        boxed.ctlUsed[0] = true;
        boxed.ctlLabel[0] = "Quantité";
        boxed.val[0] = 40;
        boxed.formula = {"x * 6 + ctl(0) - 40", "a", "255 - b", "a"};
        write(QStringLiteral("decalage.8bf"), ffbuild::plugin(boxed));
        ffbuild::Spec quiet;
        quiet.category = "Bruit";
        quiet.title = "Rouge plein";
        quiet.popDialog = false;
        quiet.formula = {"255", "g", "b", "a"};
        write(QStringLiteral("rouge.8bf"), ffbuild::plugin(quiet));
        const std::string afs = ffbuild::settings({}, {"r", "g", "b", "a"});
        write(QStringLiteral("Identique.afs"), std::vector<uint8_t>(afs.begin(), afs.end()));
        QSettings().setValue(QStringLiteral("prefs/extraPluginsOn"), true);
        QSettings().setValue(QStringLiteral("prefs/extraPluginsFolder"), dir.path());
        QSettings().remove(QStringLiteral("plugins/params"));
        const auto restore = qScopeGuard([] {
            QSettings().remove(QStringLiteral("prefs/extraPluginsOn"));
            QSettings().remove(QStringLiteral("prefs/extraPluginsFolder"));
            QSettings().remove(QStringLiteral("plugins/params"));
            img::plugin::registry::clear();
        });

        MainWindow w;
        w.resize(1000, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QCOMPARE(img::plugin::registry::list().size(), size_t(3));
        CanvasWidget* canvas = w.newDocument(40, 30, true); // arrière-plan : trois couches, sans alpha
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 40, 30}, {60, 120, 200, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };

        // Menu Filtre : un sous-menu par catégorie avant « Modules externes » ; une catégorie qui porte le nom d'un
        // sous-menu existant s'y ajoute, après un séparateur ; « Modules externes » reste vide
        QMenu* filterMenu = nullptr;
        for (QAction* m : w.menuBar()->actions())
            if (m->menu() && m->menu()->title() == QStringLiteral("Filtre")) filterMenu = m->menu();
        QVERIFY(filterMenu);
        emit filterMenu->aboutToShow();
        auto* pluginMenu = w.findChild<QMenu*>(QStringLiteral("pluginMenu"));
        QVERIFY(pluginMenu);
        const QList<QAction*> top = filterMenu->actions();
        QCOMPARE(top.last()->menu(), pluginMenu);
        QCOMPARE(top[top.size() - 2]->menu() ? top[top.size() - 2]->menu()->title() : QString(), QStringLiteral("Filter Factory"));
        QCOMPARE(top[top.size() - 3]->menu() ? top[top.size() - 3]->menu()->title() : QString(), QStringLiteral("Essais"));
        QVERIFY(top[top.size() - 4]->isSeparator());
        QMenu* essais = top[top.size() - 3]->menu();
        QCOMPARE(essais->actions().size(), 1);
        QAction* boxedItem = essais->actions().first();
        QCOMPARE(boxedItem->text(), QStringLiteral("Décalage…"));
        QCOMPARE(boxedItem->toolTip(), QStringLiteral("(c) Imagine\nLes tests"));
        QVERIFY(top[top.size() - 2]->menu()->findChild<QAction*>(QStringLiteral("plugin:ff.Identique")));
        QMenu* noise = nullptr;
        for (QAction* a : top)
            if (a->menu() && a->menu()->title() == QStringLiteral("Bruit")) noise = a->menu();
        QVERIFY(noise && noise->actions().size() >= 2);
        QVERIFY(noise->actions()[noise->actions().size() - 2]->isSeparator());
        QAction* quietItem = noise->actions().last();
        QCOMPARE(quietItem->text(), QStringLiteral("Rouge plein"));
        QVERIFY(pluginMenu->actions().first()->isVisible()); // « Aucun module externe installé »
        int pluginItems = 0;
        for (QAction* a : pluginMenu->actions()) pluginItems += a->objectName().startsWith(QStringLiteral("plugin:"));
        QCOMPARE(pluginItems, 0);
        emit filterMenu->aboutToShow(); // sans changement : rien n'est refait
        QCOMPARE(filterMenu->actions().size(), top.size());

        // Sans boîte : appliqué tout de suite ; Dernier filtre le refait
        quietItem->trigger();
        QCOMPARE(label(), QStringLiteral("Rouge plein"));
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{255, 120, 200, 255}));
        s->undo();

        // Boîte : curseur nommé d'après le filtre ; aperçu échantillonné égal au résultat ; alpha absent (a = 0)
        d.setSelection(img::Mask::rect(40, 30, {10, 0, 20, 30})); // X = 20, x = 0 au bord gauche de la sélection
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
        bool seen = false;
        whenDialog(QStringLiteral("Décalage"), [&](QDialog* box) {
            const auto close = qScopeGuard([box] { if (box->isVisible()) box->reject(); });
            auto* amount = box->findChild<QDoubleSpinBox*>(QStringLiteral("plugin_ctl0"));
            QVERIFY(amount);
            QCOMPARE(amount->value(), 40.0);
            bool labelled = false;
            for (QLabel* l : box->findChildren<QLabel*>()) labelled |= l->text() == QStringLiteral("Quantité :");
            QVERIFY(labelled);
            amount->setValue(43);
            auto* view = box->findChild<PluginPreview*>();
            QVERIFY(view);
            QTRY_VERIFY(view->settled() && view->resultAt({15, 5}) == QColor(5 * 6 + 3, 0, 55));
            QCOMPARE(view->resultAt({5, 5}), QColor(60, 120, 200)); // hors de la sélection
            seen = true;
            box->accept();
        });
        boxedItem->trigger();
        QVERIFY(seen);
        QCOMPARE(label(), QStringLiteral("Décalage…"));
        QCOMPARE(d.layer(0).pixels.pixel(15, 5), (img::Rgba8{33, 0, 55, 255}));
        QCOMPARE(d.layer(0).pixels.pixel(29, 5), (img::Rgba8{19 * 6 + 3, 0, 55, 255}));
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{60, 120, 200, 255}));
        s->undo();

        // Dernier filtre sur un calque transparent : quatre couches (a lu)
        s->addLayer();
        QVERIFY(!d.activeLayer()->background);
        d.activeLayer()->pixels.fillRect({0, 0, 40, 30}, {10, 20, 30, 128});
        s->commit(QStringLiteral("Remplir"));
        w.command(QStringLiteral("filter.lastFilter"))->trigger();
        QCOMPARE(label(), QStringLiteral("Décalage…"));
        const img::Rgba8 p = d.activeLayer()->pixels.pixel(15, 5); // prémultiplié dans le calque
        QCOMPARE(int(p.a), 128);
        QVERIFY(std::abs(int(p.g) - 64) <= 1); // vert : a = 128, prémultiplié par 128 / 255
    }

    void wasmPlugins()
    {
        // Dossier de modules externes supplémentaires (Préférences › Modules externes) : Invert de PhotoCraft,
        // Postérisation d'Imagine (réglages), un module qui échoue toujours, un fichier qui n'est pas un module
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString fixtures = QStringLiteral(IMAGINE_TEST_FIXTURES);
        QVERIFY(QFile::copy(fixtures + QStringLiteral("/invert.wasm"), dir.filePath(QStringLiteral("invert.wasm"))));
        QVERIFY(QFile::copy(fixtures + QStringLiteral("/posterize.wasm"), dir.filePath(QStringLiteral("posterize.wasm"))));
        wasmtest::Options failing;
        failing.manifest = R"({"id":"test.failing","name":"Échoue toujours","kind":"filter"})";
        failing.filter = {0x00, 0x0B}; // unreachable
        const wasmtest::Bytes failingBytes = wasmtest::module(failing);
        {
            QFile f(dir.filePath(QStringLiteral("failing.wasm")));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(reinterpret_cast<const char*>(failingBytes.data()), static_cast<qint64>(failingBytes.size()));
            QFile bad(dir.filePath(QStringLiteral("bad.wasm")));
            QVERIFY(bad.open(QIODevice::WriteOnly));
            bad.write("MZ pas un module");
        }
        QSettings().setValue(QStringLiteral("prefs/extraPluginsOn"), true);
        QSettings().setValue(QStringLiteral("prefs/extraPluginsFolder"), dir.path());
        const auto restore = qScopeGuard([] {
            QSettings().remove(QStringLiteral("prefs/extraPluginsOn"));
            QSettings().remove(QStringLiteral("prefs/extraPluginsFolder"));
            QSettings().remove(QStringLiteral("plugins/disabled"));
            QFile::remove(MainWindow::pluginsFolder() + QStringLiteral("/generator.wasm")); // même après un échec
            img::plugin::registry::clear();
        });
        QFile::remove(MainWindow::pluginsFolder() + QStringLiteral("/generator.wasm"));

        MainWindow w;
        w.resize(1000, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QCOMPARE(img::plugin::registry::list().size(), size_t(3));
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("bad.wasm")));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 40, 30}, {60, 120, 200, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };

        // En bas du menu Filtre : le sous-menu Modules externes (par nom) ; l'installation est dans le menu
        // Modules externes, comme dans Photoshop
        QMenu* filterMenu = nullptr;
        for (QAction* m : w.menuBar()->actions())
            if (m->menu() && m->menu()->title() == QStringLiteral("Filtre")) filterMenu = m->menu();
        QVERIFY(filterMenu);
        emit filterMenu->aboutToShow();
        auto* pluginMenu = w.findChild<QMenu*>(QStringLiteral("pluginMenu"));
        QVERIFY(pluginMenu);
        QCOMPARE(filterMenu->actions().last()->menu(), pluginMenu);
        QCOMPARE(filterMenu->actions()[filterMenu->actions().size() - 2]->isSeparator(), true);
        const QList<QAction*> all = pluginMenu->actions();
        QList<QAction*> items;
        for (QAction* a : all)
            if (a->objectName().startsWith(QStringLiteral("plugin:"))) items << a;
        QCOMPARE(items.size(), 3);
        QCOMPARE(items[0]->text(), QStringLiteral("Échoue toujours"));
        QCOMPARE(items[1]->text(), QStringLiteral("Invert (WebAssembly)"));
        QCOMPARE(items[2]->text(), QStringLiteral("Postérisation (WebAssembly)…"));
        QVERIFY(items.last()->isEnabled());
        QCOMPARE(all.last()->objectName(), QStringLiteral("pluginNone"));
        QVERIFY(!all.last()->isVisible());
        const auto item = [&](int fromEnd) { return items[items.size() - fromEnd]; };

        // Sans réglage : appliqué tout de suite, un état d'historique ; Dernier filtre le refait
        item(2)->trigger();
        QCOMPARE(label(), QStringLiteral("Invert (WebAssembly)"));
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{195, 135, 55, 255}));
        w.command(QStringLiteral("filter.lastFilter"))->trigger();
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{60, 120, 200, 255}));
        s->undo();
        s->undo();

        // Avec réglages : boîte générée d'après le manifeste, aperçu en direct, valeurs retenues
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
        bool seen = false;
        QSettings().remove(QStringLiteral("plugins/params")); // valeurs retenues d'une autre exécution
        whenDialog(QStringLiteral("Postérisation (WebAssembly)"), [&](QDialog* box) {
            const auto close = qScopeGuard([box] { if (box->isVisible()) box->reject(); }); // même après un échec
            auto* levels = box->findChild<QDoubleSpinBox*>(QStringLiteral("plugin_niveaux"));
            auto* gray = box->findChild<QCheckBox*>(QStringLiteral("plugin_gris"));
            auto* channels = box->findChild<QComboBox*>(QStringLiteral("plugin_couches"));
            QVERIFY(levels && gray && channels && box->findChild<QDoubleSpinBox*>(QStringLiteral("plugin_intensite")));
            QCOMPARE(levels->value(), 4.0);
            QCOMPARE(channels->count(), 4);
            levels->setValue(2);
            auto* view = box->findChild<PluginPreview*>();
            QVERIFY(view);
            QTRY_VERIFY(view->settled() && view->resultAt({5, 5}) == QColor(0, 0, 255));
            QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{60, 120, 200, 255})); // le document attend OK
            seen = true;
            box->accept();
        });
        items.last()->trigger();
        QVERIFY(seen);
        QCOMPARE(label(), QStringLiteral("Postérisation (WebAssembly)…"));
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{0, 0, 255, 255}));
        whenDialog(QStringLiteral("Postérisation (WebAssembly)"), [&](QDialog* box) {
            const auto close = qScopeGuard([box] { if (box->isVisible()) box->reject(); });
            QCOMPARE(box->findChild<QDoubleSpinBox*>(QStringLiteral("plugin_niveaux"))->value(), 2.0); // retenu
            box->reject();
        });
        items.last()->trigger();
        s->undo();

        // Un module qui échoue : message, pas d'état d'historique, pixels intacts
        const int states = s->history().count();
        bool warned = false;
        QTimer::singleShot(50, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            warned = box->text().contains(QStringLiteral("unreachable"));
            box->accept();
        });
        item(3)->trigger();
        QVERIFY(warned);
        QCOMPARE(s->history().count(), states);
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{60, 120, 200, 255}));

        // Installer un module externe : vérifié, copié dans le dossier d'Imagine, ajouté au menu ; un fichier qui
        // n'est pas un module est refusé (message)
        QTemporaryDir other;
        const QString sample = other.filePath(QStringLiteral("generator.wasm"));
        wasmtest::Options gen;
        gen.manifest = R"({"id":"test.installed","name":"Installé","kind":"filter"})";
        const wasmtest::Bytes genBytes = wasmtest::module(gen);
        {
            QFile f(sample);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(reinterpret_cast<const char*>(genBytes.data()), static_cast<qint64>(genBytes.size()));
        }
        QVERIFY(w.installPlugins({sample}));
        const QString copied = MainWindow::pluginsFolder() + QStringLiteral("/generator.wasm");
        QVERIFY(QFile::exists(copied));
        QVERIFY(img::plugin::registry::get("test.installed"));
        QCOMPARE(img::plugin::registry::list().size(), size_t(4));
        emit filterMenu->aboutToShow();
        QVERIFY(pluginMenu->findChild<QAction*>(QStringLiteral("plugin:test.installed")));
        bool refused = false;
        QTimer::singleShot(50, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            refused = box->text().contains(QStringLiteral("bad.wasm"));
            box->accept();
        });
        QVERIFY(!w.installPlugins({dir.filePath(QStringLiteral("bad.wasm"))}));
        QVERIFY(refused);

        // Menu Modules externes, entre Affichage et Fenêtre comme dans Photoshop : le panneau et la boutique (modules
        // UXP, Creative Cloud) grisés, « Gérer les modules externes… » actif même sans document
        QStringList bar;
        for (QAction* m : w.menuBar()->actions()) bar << m->text().remove(QLatin1Char('&'));
        const qsizetype pluginsAt = bar.indexOf(QStringLiteral("Modules externes"));
        QVERIFY(pluginsAt > 0);
        QCOMPARE(bar[pluginsAt - 1], QStringLiteral("Affichage"));
        QCOMPARE(bar[pluginsAt + 1], QStringLiteral("Fenêtre"));
        QVERIFY(!w.command(QStringLiteral("plugins.panel"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("plugins.browse"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("plugins.manage"))->isEnabled());
        QCOMPARE(w.command(QStringLiteral("plugins.manage"))->text(), QStringLiteral("Gérer les modules externes…"));

        // Gérer les modules externes : la liste, une case Activé par module ; Désinstaller seulement pour un module du
        // dossier d'Imagine (pas d'un dossier supplémentaire)
        const QString fromExtra = [&] {
            for (const auto& p : img::plugin::registry::list())
                if (QFileInfo(QString::fromStdString(p->source())).fileName() == QStringLiteral("invert.wasm")) return QString::fromStdString(p->id());
            return QString();
        }();
        QVERIFY(!fromExtra.isEmpty());
        bool managed = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("managePluginsDialog"));
            const auto close = qScopeGuard([dlg] { dlg->accept(); });
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Gérer les modules externes"));
            auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("pluginList"));
            auto* uninstall = dlg->findChild<QPushButton*>(QStringLiteral("pluginUninstall"));
            QVERIFY(tree && uninstall && dlg->findChild<QPushButton*>(QStringLiteral("pluginInstall")) && dlg->findChild<QPushButton*>(QStringLiteral("pluginFolder")));
            QCOMPARE(tree->topLevelItemCount(), 4);
            const auto find = [tree](const QString& id) -> QTreeWidgetItem* {
                for (int i = 0; i < tree->topLevelItemCount(); ++i)
                    if (tree->topLevelItem(i)->data(0, Qt::UserRole).toString() == id) return tree->topLevelItem(i);
                return nullptr;
            };
            QTreeWidgetItem* installed = find(QStringLiteral("test.installed"));
            QVERIFY(installed && installed->checkState(0) == Qt::Checked);
            QCOMPARE(installed->text(1), QStringLiteral("WebAssembly"));
            QCOMPARE(installed->text(4), QStringLiteral("generator.wasm"));
            tree->setCurrentItem(installed);
            QVERIFY(uninstall->isEnabled());
            tree->setCurrentItem(find(fromExtra));
            QVERIFY(!uninstall->isEnabled());
            // Décocher : retiré du registre (et du menu Filtre), mais toujours dans la liste
            find(QStringLiteral("test.installed"))->setCheckState(0, Qt::Unchecked);
            QVERIFY(!img::plugin::registry::get("test.installed"));
            QTRY_VERIFY(find(QStringLiteral("test.installed")) && find(QStringLiteral("test.installed"))->checkState(0) == Qt::Unchecked);
            QCOMPARE(tree->topLevelItemCount(), 4);
            managed = true;
        });
        w.command(QStringLiteral("plugins.manage"))->trigger();
        QVERIFY(managed);
        // Désactivé : hors du menu Filtre, et le reste au prochain chargement
        emit filterMenu->aboutToShow();
        for (QAction* a : pluginMenu->actions()) QVERIFY(a->objectName() != QStringLiteral("plugin:test.installed"));
        w.loadPlugins(true);
        QVERIFY(!img::plugin::registry::get("test.installed"));
        QCOMPARE(w.pluginList().size(), size_t(4));
        w.setPluginEnabled(QStringLiteral("test.installed"), true);
        QVERIFY(img::plugin::registry::get("test.installed"));
        QVERIFY(!QSettings().contains(QStringLiteral("plugins/disabled")));
        // Désinstaller : le fichier quitte le dossier d'Imagine ; un module d'un dossier supplémentaire est gardé
        QVERIFY(!w.uninstallPlugin(fromExtra));
        QVERIFY(QFile::exists(dir.filePath(QStringLiteral("invert.wasm"))));
        QVERIFY(w.uninstallPlugin(QStringLiteral("test.installed")));
        QVERIFY(!QFile::exists(copied));
        QVERIFY(!img::plugin::registry::get("test.installed"));
        QCOMPARE(img::plugin::registry::list().size(), size_t(3));
    }

    void shapeBlurPresets()
    {
        const auto clear = [] {
            QSettings settings;
            for (const auto* key : {"shapeBlurRadius", "shapeBlurPreset", "shapeBlurShape"})
                settings.remove(QStringLiteral("filter/") + QLatin1String(key));
        };
        clear();
        const auto restore = qScopeGuard(clear);
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(120, 80, false);
        auto* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 120, 80}, {0, 0, 0, 255});
        s->doc().layer(0).pixels.fillRect({58, 38, 4, 4}, {255, 255, 255, 255});
        s->pixelsChanged(s->docRect());
        s->commit(QStringLiteral("Point"));
        const auto plain = s->render();
        const auto open = [&](std::function<void(QDialog*, QComboBox*, ShapePicker*)> edit) {
            QTimer::singleShot(20, &w, [edit] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                auto* preset = dlg->findChild<QComboBox*>("shapeBlurPreset");
                auto* picker = dlg->findChild<ShapePicker*>("shapeBlurShapes");
                QVERIFY(preset && picker);
                edit(dlg, preset, picker);
            });
            w.command(QStringLiteral("filter.blur.shapeBlur"))->trigger();
        };
        std::vector<std::string> values, details;
        open([&](QDialog* dlg, QComboBox* preset, ShapePicker* picker) {
            QCOMPARE(preset->count(), 10);
            const auto compact = dlg->height();
            QCOMPARE(preset->currentText(), QStringLiteral("Cercle"));
            QVERIFY(!picker->isVisible());
            for (int i = 0; i < 9; ++i) {
                preset->setCurrentIndex(i);
                QVERIFY(!preset->itemIcon(i).isNull());
                QCOMPARE(dlg->findChild<QLineEdit*>("shapeBlurPath")->text(), QStringLiteral("[%1]").arg(i));
            }
            preset->setCurrentIndex(1);
            QCOMPARE(preset->currentText(), QStringLiteral("Anneau"));
            QCoreApplication::processEvents();
            const auto ring = s->render();
            QVERIFY(plain != ring);
            QCOMPARE(ring.pixelColor(60, 40).red(), 0);
            QVERIFY(ring.pixelColor(68, 40).red() > 0);
            ActionsPanel::captureDialog(dlg, values, details);
            preset->setCurrentIndex(9);
            QVERIFY(picker->isVisible());
            picker->choose(0, 0);
            QCoreApplication::processEvents();
            QVERIFY(s->render() != ring);
            QVERIFY(dlg->height() > compact);
            ActionsPanel::applyDialog(dlg, values);
            QCOMPARE(preset->currentIndex(), 1);
            QVERIFY(!picker->isVisible());
            QCoreApplication::processEvents();
            QCOMPARE(s->render(), ring);
            QCOMPARE(dlg->height(), compact);
            if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
                dlg->grab().save(dir + QStringLiteral("/flou-anneau.png"));
            dlg->accept();
        });
        const auto filtered = s->render();
        QVERIFY(plain != filtered);
        s->undo();
        open([](QDialog* dlg, QComboBox* preset, ShapePicker*) {
            QCOMPARE(preset->currentIndex(), 1);
            preset->setCurrentIndex(3);
            dlg->reject();
        });
        QCOMPARE(s->render(), plain);
        QCOMPARE(QSettings().value(QStringLiteral("filter/shapeBlurPreset")).toInt(), 1);
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        open([&](QDialog* dlg, QComboBox* preset, ShapePicker*) {
            preset->setCurrentIndex(8);
            ActionsPanel::applyDialog(dlg, values);
            dlg->accept();
        });
        QCOMPARE(s->render(), filtered);
        QCOMPARE(s->doc().activeLayer()->smart->filters.size(), size_t(1));
    }

    // Le masque d'un calque de réglage : la Galerie de filtres s'y ouvre, la Galerie d'effets de flou est grisée, et le Dernier filtre
    // suit celui qu'il répète (PhotoCraft #30210)
    void adjustmentMaskFilters()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(80, 60, true)->session();
        const auto on = [&](const char* id) { return w.command(QLatin1String(id))->isEnabled(); };
        const auto accept = [&](const char* id) {
            auto* wait = new QTimer(&w);
            QObject::connect(wait, &QTimer::timeout, &w, [wait] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                wait->stop();
                wait->deleteLater();
                dlg->accept();
            });
            wait->start(50);
            w.command(QLatin1String(id))->trigger();
        };
        QTRY_VERIFY(on("filter.blurGallery.fieldBlur"));
        const int layer = s->newAdjustmentLayer({}, QStringLiteral("Réglage"), QStringLiteral("Réglage"));
        img::Layer& l = s->doc().layer(layer);
        l.mask = img::LayerMask(255);
        l.mask->pixels.fillRect({20, 10, 30, 30}, {0, 0, 0, 255});
        s->setEditingMask(true);
        s->commit(QStringLiteral("Masque"));
        QTRY_VERIFY(on("filter.filterGallery"));
        for (const char* id : {"fieldBlur", "irisBlur", "tiltShift", "pathBlur", "spinBlur"}) QVERIFY2(!on(qPrintable(QStringLiteral("filter.blurGallery.%1").arg(QLatin1String(id)))), id);
        QVERIFY(on("filter.blur.blur"));
        const int step = s->history().index();
        accept("filter.filterGallery");
        QCOMPARE(s->history().index(), step + 1);
        QVERIFY(l.mask && !l.hasPixels());
        QTRY_VERIFY(on("filter.lastFilter"));
        // Un flou de la galerie passé sur les pixels du fond ne se répète pas sur ce masque
        s->setActiveLayer(0);
        QTRY_VERIFY(on("filter.blurGallery.fieldBlur"));
        accept("filter.blurGallery.fieldBlur");
        s->setActiveLayer(layer);
        s->setEditingMask(true);
        QTRY_VERIFY(!on("filter.lastFilter") && !on("filter.blurGallery.fieldBlur"));
    }

    void smartFlareAndShape()
    {
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(300, 240, true);
        auto* s = canvas->session();
        s->editLayers([](img::Document& d) {
            const int layer = d.addLayer("Noir");
            d.layer(layer).pixels.fillRect({60, 45, 160, 100}, {0, 0, 0, 255});
            return true;
        }, QStringLiteral("Noir"));
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        const auto modal = [&](std::function<void(QDialog*)> edit) {
            QTimer::singleShot(20, &w, [edit] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                edit(dlg);
            });
        };
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        const int layer = s->doc().active();
        const auto active = [&]() -> const img::Layer& { return s->doc().layer(layer); };
        QVERIFY(active().smart);
        QVERIFY(cmd("filter.render.lensFlare")->isEnabled());
        QVERIFY(cmd("filter.blur.shapeBlur")->isEnabled());
        modal([](QDialog* dlg) {
            auto* center = dlg->findChild<QWidget*>("flareCenter");
            QVERIFY(center);
            QCOMPARE(center->size(), QSize(300, 187));
            QTest::mouseClick(center, Qt::LeftButton, {}, QPoint(75, 140));
            dlg->findChild<QRadioButton*>("flareLens1")->click();
            dlg->findChild<QDoubleSpinBox*>()->setValue(120);
            dlg->accept();
        });
        cmd("filter.render.lensFlare")->trigger();
        QCOMPARE(active().smart->filters.size(), size_t(1));
        const auto flare = s->render();
        QVERIFY(active().pixelAt(100, 120).r > 120);
        QVERIFY(active().pixelAt(100, 120).r > active().pixelAt(80, 175).r);
        modal([](QDialog* dlg) {
            const auto v = QJsonDocument::fromJson(dlg->findChild<QLineEdit*>("flarePosition")->text().toUtf8()).array();
            QCOMPARE(v.size(), 2);
            QCOMPARE(v[0].toDouble(), 0.25);
            QCOMPARE(v[1].toDouble(), 140. / 187);
            QVERIFY(dlg->findChild<QRadioButton*>("flareLens1")->isChecked());
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>()->value(), 120.);
            QTest::mouseClick(dlg->findChild<QWidget*>("flareCenter"), Qt::LeftButton, {}, QPoint(230, 34));
            dlg->reject();
        });
        w.editSmartFilter(layer, 0);
        QCOMPARE(s->render(), flare);
        // Le PSD restitue le même halo, recalculé après extinction puis rallumage des filtres.
        {
            QTemporaryDir directory;
            const auto psd = directory.filePath(QStringLiteral("halo.psd"));
            QString error;
            QVERIFY2(psdfiles::write(psd, s->doc(), error, nullptr, true), qPrintable(error));
            QVERIFY(w.openFile(psd));
            auto* reopened = w.currentSession();
            reopened->setActiveLayer(layer);
            const auto& object = reopened->doc().layer(layer);
            QVERIFY(object.smart && object.smart->filters.size() == 1 && object.smart->filters[0].fn);
            cmd("layer.smartFilter.disableSmartFilters")->trigger();
            QVERIFY(reopened->render() != flare);
            cmd("layer.smartFilter.disableSmartFilters")->trigger();
            QCOMPARE(reopened->render(), flare);
            modal([](QDialog* dlg) {
                QCOMPARE(dlg->findChild<QDoubleSpinBox*>()->value(), 120.);
                QVERIFY(dlg->findChild<QRadioButton*>("flareLens1")->isChecked());
                const auto v = QJsonDocument::fromJson(dlg->findChild<QLineEdit*>("flarePosition")->text().toUtf8()).array();
                QCOMPARE(v[0].toDouble(), 0.25);
                QCOMPARE(v[1].toDouble(), 140. / 187);
                dlg->reject();
            });
            w.editSmartFilter(layer, 0);
            reopened->markSaved(psd);
            cmd("file.close")->trigger();
            QCOMPARE(w.currentSession(), s);
        }
        TransformState t;
        t.box = QRectF(60, 45, 160, 100);
        t.x = t.box.center().x() + 30;
        t.y = t.box.center().y() + 16;
        t.scaleX = t.scaleY = 1;
        QVERIFY(canvas->repeatTransform(t));
        QCOMPARE(s->render().copy(90, 61, 160, 100), flare.copy(60, 45, 160, 100));

        // Un tracé à trou qui n'appartient à aucune bibliothèque installée.
        auto path = *img::parseShape("M 0 0 L 100 0 L 100 100 L 0 100 Z ! O 50 50 30");
        path.subpaths.front().knots.front().out.y = 1. / 3;
        const img::ShapePreset custom{"Cadre fin", path};
        QString recorded;
        std::vector<std::string> values, details;
        modal([&](QDialog* dlg) {
            auto* picker = dlg->findChild<ShapePicker*>("shapeBlurShapes");
            auto* state = dlg->findChild<QLineEdit*>("shapeBlurPath");
            auto* current = dlg->findChild<QLabel*>("shapeBlurName");
            QVERIFY(picker && state && current);
            dlg->findChild<QDoubleSpinBox*>()->setValue(7);
            picker->chosen(custom);
            QCOMPARE(current->text(), QStringLiteral("Cadre fin"));
            recorded = state->text();
            ActionsPanel::captureDialog(dlg, values, details);
            picker->choose(0, 0);
            QVERIFY(state->text() != recorded);
            ActionsPanel::applyDialog(dlg, values);
            QCOMPARE(state->text(), recorded);
            state->setText(QStringLiteral("[\"Invalid\",\"?\"]"));
            QCOMPARE(state->text(), recorded);
            QCoreApplication::processEvents();
            QCOMPARE(dlg->findChild<QLabel*>("shapeBlurSample")->size(), QSize(32, 32));
            if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
                dlg->grab().save(dir + QStringLiteral("/flou-forme.png"));
            dlg->accept();
        });
        cmd("filter.blur.shapeBlur")->trigger();
        QCOMPARE(active().smart->filters.size(), size_t(2));
        const auto filtered = s->render();
        s->undo();
        QVERIFY(s->render() != filtered);
        cmd("filter.lastFilter")->trigger();
        QCOMPARE(s->render(), filtered);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto file = dir.filePath(QStringLiteral("halo.imagine"));
        QVERIFY(w.writeFile(canvas, file));
        QSettings().remove(QStringLiteral("filter/shapeBlurShape"));
        QSettings().setValue(QStringLiteral("filter/flareLens"), 3);
        s->markSaved(QString()); // sinon son onglet reviendrait
        QVERIFY(w.openFile(file));
        auto* reopened = w.currentSession();
        QVERIFY(reopened != s);
        reopened->setActiveLayer(layer);
        const auto smart = reopened->doc().layer(layer).smart;
        QVERIFY(smart && smart->filters.size() == 2 && smart->filters[0].fn && smart->filters[1].fn);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QVERIFY(reopened->render() != filtered);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(reopened->render(), filtered);
        modal([&](QDialog* dlg) {
            QCOMPARE(dlg->findChild<QLineEdit*>("shapeBlurPath")->text(), recorded);
            QCOMPARE(dlg->findChild<QLabel*>("shapeBlurName")->text(), QStringLiteral("Cadre fin"));
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>()->value(), 7.);
            dlg->findChild<ShapePicker*>("shapeBlurShapes")->choose(0, 0);
            dlg->accept();
        });
        w.editSmartFilter(layer, 1);
        QVERIFY(reopened->render() != filtered);
        reopened->undo();
        QCOMPARE(reopened->render(), filtered);
    }

    // Sous Wayland et XWayland, la fenêtre posée sur l'image est une fille de celle de l'image : elle passait devant la boîte
    // (Eclairage impossible à déplacer) ou la couvrait de noir (Flamme, Cadre photo)
    void pickWindowStaysUnderItsDialog()
    {
        imagepick::setEmbedded(true);
        const auto restore = qScopeGuard([] { imagepick::setEmbedded(false); });
        MainWindow w;
        w.resize(1410, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(240, 160, false);
        auto* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 240, 160}, {90, 120, 90, 255});
        s->pixelsChanged(s->docRect());
        s->commit(QStringLiteral("Vert"));
        const auto open = [&](const char* id, std::function<void(QDialog*)> edit) {
            bool seen = false;
            QTimer::singleShot(40, &w, [&, edit] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                seen = true;
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                edit(dlg);
            });
            w.command(QLatin1String(id))->trigger();
            QVERIFY2(seen, id);
        };
        const auto child = [&](QWidget* o, QWidget* box) {
            QTRY_VERIFY(o->isVisible());
            QCOMPARE(o->windowHandle()->parent(), w.windowHandle());
            QCOMPARE(o->windowHandle()->transientParent(), box->windowHandle()); // la boîte modale ne la bloque pas
            QCOMPARE(o->geometry(), QRect(canvas->mapTo(&w, QPoint()), canvas->size()));
            QVERIFY(o->mask().isEmpty());
        };
        for (const char* id : {"filter.render.flame", "filter.render.pictureFrame", "filter.render.tree"})
            open(id, [&](QDialog* dlg) { child(dlg->findChild<QWidget*>("canvasDrag"), dlg); });
        open("filter.render.lightingEffects", [&](QDialog* dlg) {
            auto* overlay = dlg->findChild<QWidget*>("canvasDrag");
            child(overlay, dlg);
            auto* state = dlg->findChild<QLineEdit*>("lightingState");
            const QString start = state->text();
            const auto at = [&](QPointF p) { return overlay->mapFromGlobal(canvas->mapToGlobal(canvas->fromDoc(p).toPoint())); };
            QTest::mousePress(overlay, Qt::LeftButton, {}, at({60, 32}));
            QTest::mouseMove(overlay, at({90, 60}));
            QTest::mouseRelease(overlay, Qt::LeftButton, {}, at({90, 60}));
            QVERIFY(state->text() != start);
        });
        // Une pipette armée : Échap et un clic dans la boîte l'arrêtent sans atteindre la boîte
        open("image.adjustments.hueSaturation", [&](QDialog* dlg) {
            auto* tool = dlg->findChild<QToolButton*>("huePick0");
            const auto arm = [&] {
                tool->click();
                QVERIFY(imagepick::active());
            };
            arm();
            QTest::keyClick(dlg, Qt::Key_Escape);
            QVERIFY(!imagepick::active() && dlg->isVisible());
            arm();
            QTest::mouseClick(tool, Qt::LeftButton);
            QVERIFY(!imagepick::active() && !tool->isChecked());
        });
    }

    // Paramètres prédéfinis de l'utilisateur et couleur de l'ambiance
    void lightingPresets()
    {
        QSettings().remove(QStringLiteral("filter/lightingPresets"));
        const auto clear = qScopeGuard([] { QSettings().remove(QStringLiteral("filter/lightingPresets")); });
        const bool native = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([native] { QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native); });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        MainWindow w;
        w.resize(1410, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(120, 80, false)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 120, 80}, {120, 120, 120, 255});
        s->pixelsChanged(s->docRect());
        s->commit(QStringLiteral("Gris"));
        const auto open = [&](const std::function<void(QDialog*)>& edit) {
            bool seen = false;
            QTimer::singleShot(40, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                edit(dlg);
                seen = true;
            });
            w.command(QStringLiteral("filter.render.lightingEffects"))->trigger();
            return seen;
        };
        const auto pick = [&](QAction* action, const QString& path) {
            QTimer::singleShot(40, &w, [path] {
                auto* files = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                QVERIFY(files);
                const auto close = qScopeGuard([&] { if (files->isVisible()) files->reject(); });
                files->setDirectory(QFileInfo(path).path());
                files->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))->setText(path);
                static_cast<QDialog*>(files)->accept();
            });
            action->trigger();
        };
        const auto look = [](QDialog* d) { return d->findChild<QLineEdit*>("lightingState")->text(); };
        const QString file = dir.filePath(QStringLiteral("Couchant.json"));
        QString saved, start;
        QImage lit;
        QVERIFY(open([&](QDialog* d) {
            auto* names = d->findChild<QComboBox*>("lightPresets");
            auto* remove = d->findChild<QAction*>("lightPresetsDelete");
            auto* ambient = static_cast<ColorSwatch*>(d->findChild<QPushButton*>("lightAmbientColor"));
            QVERIFY(names && names->isEnabled() && remove && ambient);
            QCOMPARE(names->count(), 2);
            QCOMPARE(names->currentIndex(), 0);
            QVERIFY(!remove->isEnabled());
            QCOMPARE(ambient->color(), QColor(Qt::white));
            start = look(d);
            QVERIFY(start.contains(QStringLiteral("\"version\":1")) && !start.contains(QStringLiteral("ambient")));
            // Personnalisé ne se choisit pas : il dit seulement que les réglages ont changé
            names->setCurrentIndex(1);
            QCOMPARE(names->currentIndex(), 0);
            ambient->setColor(QColor(255, 128, 0));
            d->findChild<QDoubleSpinBox*>("lightAmbience")->setValue(60);
            QCOMPARE(names->currentIndex(), 1);
            saved = look(d);
            QVERIFY(saved.contains(QStringLiteral("\"version\":2")));
            pick(d->findChild<QAction*>("lightPresetsSave"), file);
            QVERIFY(QFile::exists(file));
            QCOMPARE(names->count(), 3);
            QCOMPARE(names->currentText(), QStringLiteral("Couchant"));
            QVERIFY(remove->isEnabled());
            if (const auto shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) d->grab().save(shots + QStringLiteral("/eclairage-prereglage.png"));
            names->setCurrentIndex(0);
            QCOMPARE(look(d), start);
            names->setCurrentIndex(2);
            QCOMPARE(look(d), saved);
            // Changer de lumière choisie ne quitte pas le préréglage ; la changer, si
            d->findChild<QPushButton*>("addPointLight")->click();
            QCOMPARE(names->currentIndex(), 1);
            names->setCurrentIndex(2);
            QCOMPARE(d->findChild<QComboBox*>("lightChoice")->count(), 1);
            d->accept();
        }));
        lit = s->render();
        QVERIFY(lit.pixelColor(2, 77).red() > lit.pixelColor(2, 77).blue() + 10); // loin du spot, l'ambiance orange seule
        const auto fn = recordedLighting({"l:" + saved.toStdString()}, s->doc().bounds());
        QString bad = saved;
        bad.replace(QStringLiteral("\"ambient\":[1,"), QStringLiteral("\"ambient\":[2,"));
        QVERIFY(fn && bad != saved && !recordedLighting({"l:" + bad.toStdString()}, s->doc().bounds()));
        // Une autre boîte retrouve le préréglage ; chargé d'un fichier, il prend un autre nom ; un fichier étranger est refusé
        QVERIFY(open([&](QDialog* d) {
            auto* names = d->findChild<QComboBox*>("lightPresets");
            QCOMPARE(names->count(), 3);
            pick(d->findChild<QAction*>("lightPresetsLoad"), file);
            QCOMPARE(names->count(), 4);
            QCOMPARE(names->currentText(), QStringLiteral("Couchant (2)"));
            QCOMPARE(look(d), saved);
            const QString other = dir.filePath(QStringLiteral("autre.json"));
            {
                QFile f(other);
                QVERIFY(f.open(QIODevice::WriteOnly) && f.write("{}") == 2);
            }
            bool warned = false;
            QTimer::singleShot(400, &w, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                warned = box;
                if (box) box->accept();
            });
            pick(d->findChild<QAction*>("lightPresetsLoad"), other);
            QVERIFY(warned);
            QCOMPARE(names->count(), 4);
            // Supprimer garde l'éclairage et le fichier
            d->findChild<QAction*>("lightPresetsDelete")->trigger();
            QCOMPARE(names->count(), 3);
            QCOMPARE(names->currentText(), QStringLiteral("Couchant"));
            d->findChild<QAction*>("lightPresetsDelete")->trigger();
            QCOMPARE(names->count(), 2);
            QCOMPARE(names->currentIndex(), 1);
            QCOMPARE(look(d), saved);
            QVERIFY(QFile::exists(file) && QSettings().value(QStringLiteral("filter/lightingPresets")).toList().isEmpty());
            d->reject();
        }));
        s->markSaved({});
    }

    void lightingEffects()
    {
        MainWindow w;
        w.resize(1410, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(240, 160, false);
        auto* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 240, 160}, {90, 90, 90, 255});
        s->doc().layer(0).pixels.fillRect({70, 32, 60, 85}, {140, 80, 110, 255});
        s->pixelsChanged(s->docRect());
        s->commit(QStringLiteral("Gris"));
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        const auto at = [&](QPointF p) { return canvas->mapToGlobal(canvas->viewRotation().map(canvas->fromDoc(p)).toPoint()); };
        const auto modal = [&](std::function<void(QDialog*)> edit) {
            QTimer::singleShot(40, &w, [edit] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                edit(dlg);
            });
        };
        const auto open = [&](std::function<void(QDialog*)> edit) {
            auto* action = cmd("filter.render.lightingEffects");
            QVERIFY(action->isEnabled());
            modal(edit);
            action->trigger();
        };
        canvas->zoomTo(2, QPointF(canvas->rect().center()));
        canvas->setViewAngle(90);
        const auto plain = s->render();
        const int history = s->history().index();
        std::vector<std::string> values, details;
        open([&](QDialog* dlg) {
            const auto field = [&](const char* id) { return dlg->findChild<QDoubleSpinBox*>(QLatin1String(id)); };
            auto* overlay = dlg->findChild<QWidget*>("canvasDrag");
            auto* lights = dlg->findChild<QComboBox*>("lightChoice");
            auto* kind = dlg->findChild<QComboBox*>("lightKind");
            auto* color = static_cast<ColorSwatch*>(dlg->findChild<QPushButton*>("lightColor"));
            auto* texture = dlg->findChild<QComboBox*>("lightTexture");
            auto* white = dlg->findChild<QCheckBox*>("lightWhiteHigh");
            auto* remove = dlg->findChild<QPushButton*>("removeLight");
            auto* show = dlg->findChild<QCheckBox*>("lightShowControls");
            auto* state = dlg->findChild<QLineEdit*>("lightingState");
            QVERIFY(overlay && lights && kind && color && texture && white && remove && state && show);
            QTRY_VERIFY(overlay->isVisible());
            QCOMPARE(lights->count(), 1);
            QVERIFY(!remove->isEnabled());
            QCOMPARE(kind->currentIndex(), 1);
            QCOMPARE(field("lightCone")->value(), 45.);
            QVERIFY(!field("lightRadius")->isVisible());
            QVERIFY(!field("textureHeight")->isEnabled() && !white->isEnabled());
            const QString start = state->text();
            const auto initial = overlay->grab().toImage();
            const auto pos = overlay->mapFromGlobal(at({46, 40}));
            QTest::mousePress(overlay, Qt::LeftButton, {}, pos);
            QVERIFY(state->text() != start);
            QTest::keyClick(dlg, Qt::Key_Escape);
            QTest::mouseRelease(overlay, Qt::LeftButton, {}, pos);
            QCOMPARE(state->text(), start);
            imagepick::dragAt(dlg, at({60, 32}), at({70, 80}));
            imagepick::dragAt(dlg, at({120, 88}), at({130, 80}));
            field("lightZ")->setValue(0.3);
            field("lightCone")->setValue(30);
            imagepick::dragAt(dlg, at({130, 124.5}), at({130, 144}));
            QCOMPARE(field("lightCone")->value(), 40.);
            // Les champs X et Y suivent les gestes et placent la source et la cible
            QCOMPARE(field("lightX")->value(), 0.29);
            QCOMPARE(field("lightTargetY")->value(), 0.5);
            const auto geometry = [&](int i) { return QJsonDocument::fromJson(state->text().toUtf8()).object()["lights"].toArray()[0].toArray()[i].toDouble(); };
            const double exactX = geometry(1), aimY = geometry(5);
            field("lightY")->setValue(0.25);
            QCOMPARE(geometry(2), 0.25);
            QCOMPARE(geometry(1), exactX); // l'affichage arrondi ne touche pas l'autre coordonnée
            field("lightY")->setValue(0.5);
            field("lightTargetX")->setValue(0.7);
            QCOMPARE(float(geometry(4)), 0.7f);
            QCOMPARE(geometry(5), aimY);
            imagepick::dragAt(dlg, at({168, 80}), at({130, 80}));
            QVERIFY(std::abs(geometry(4) - 130. / 240) < 0.005);
            color->setColor(QColor(220, 100, 50));
            field("lightIntensity")->setValue(62);
            dlg->findChild<QPushButton*>("addPointLight")->click();
            QCOMPARE(lights->count(), 2);
            QCOMPARE(lights->currentIndex(), 1);
            QCOMPARE(kind->currentIndex(), 0);
            QVERIFY(!field("lightCone")->isVisible() && field("lightRadius")->isVisible());
            color->setColor(QColor(32, 115, 255));
            field("lightRadius")->setValue(0.2);
            imagepick::dragAt(dlg, at({180, 90}), at({180, 80}));
            imagepick::dragAt(dlg, at({212, 80}), at({228, 80}));
            QCOMPARE(field("lightRadius")->value(), 0.3);
            dlg->findChild<QPushButton*>("addInfiniteLight")->click();
            QCOMPARE(lights->count(), 3);
            QCOMPARE(kind->currentIndex(), 2);
            QVERIFY(!field("lightZ")->isVisible() && field("lightAngle")->isVisible());
            QVERIFY(!field("lightX")->isVisible() && !field("lightTargetX")->isVisible());
            field("lightIntensity")->setValue(10);
            imagepick::dragAt(dlg, at({120, 50}), at({120, 40}));
            QCOMPARE(field("lightElevation")->value(), 45.);
            QCOMPARE(field("lightAngle")->value(), 90.);
            texture->setCurrentIndex(1);
            QVERIFY(white->isEnabled() && white->isChecked() && field("textureHeight")->isEnabled());
            white->click();
            QTest::keyClick(dlg, Qt::Key_PageDown);
            QCOMPARE(lights->currentIndex(), 0);
            QCOMPARE(color->color(), QColor(220, 100, 50));
            QCOMPARE(field("lightIntensity")->value(), 62.);
            QCoreApplication::processEvents();
            QVERIFY(s->render() != plain);
            const auto shot = overlay->grab().toImage();
            QVERIFY(shot != initial);
            if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
                dlg->grab().save(dir + QStringLiteral("/eclairage-reglages.png"));
                QPixmap pix = canvas->grab();
                QPainter painter(&pix);
                painter.drawImage(0, 0, shot);
                painter.end();
                pix.save(dir + QStringLiteral("/eclairage.png"));
            }
            show->click();
            QVERIFY(overlay->grab().toImage() != shot);
            const auto saved = state->text();
            imagepick::dragAt(dlg, at({5, 5}), at({80, 55}));
            QCOMPARE(state->text(), saved);
            ActionsPanel::captureDialog(dlg, values, details);
            QVERIFY(recordedLighting(values, s->doc().bounds()));
            QVERIFY(!recordedLighting({"l:{}"}, s->doc().bounds()));
            QString invalid = saved;
            invalid.replace(QStringLiteral("\"selected\":0"), QStringLiteral("\"selected\":7"));
            QVERIFY(invalid != saved);
            state->setText(invalid);
            QCOMPARE(state->text(), saved);
            QVERIFY(!recordedLighting({"l:" + invalid.toStdString()}, s->doc().bounds()));
            remove->click();
            QCOMPARE(lights->count(), 2);
            ActionsPanel::applyDialog(dlg, values);
            QCOMPARE(lights->count(), 3);
            QCOMPARE(state->text(), saved);
            dlg->accept();
        });
        QCOMPARE(s->history().index(), history + 1);
        const auto lit = s->render();
        QVERIFY(lit != plain);
        s->undo();
        cmd("filter.lastFilter")->trigger();
        QCOMPARE(s->render(), lit);
        s->undo();
        // La même action et Dernier filtre doivent replacer les lumières sur la nouvelle page.
        auto* other = w.newDocument(120, 80, false)->session();
        other->doc().layer(0).pixels.fillRect({0, 0, 120, 80}, {110, 110, 110, 255});
        other->pixelsChanged(other->docRect());
        other->commit(QStringLiteral("Gris"));
        cmd("filter.lastFilter")->trigger();
        const auto repeated = other->render();
        other->undo();
        QVERIFY(other->render() != repeated);
        open([&](QDialog* dlg) {
            ActionsPanel::applyDialog(dlg, values);
            dlg->accept();
        });
        QCOMPARE(other->render(), repeated);
        other->markSaved(QString());
        cmd("file.close")->trigger();
        QCOMPARE(w.currentSession(), s);
        open([](QDialog* dlg) {
            auto* add = dlg->findChild<QPushButton*>("addSpotLight");
            auto* choice = dlg->findChild<QComboBox*>("lightChoice");
            for (int i = 0; i < 16; ++i) add->click();
            QCOMPARE(choice->count(), 16);
            QVERIFY(!add->isEnabled());
            dlg->findChild<QPushButton*>("removeLight")->click();
            QVERIFY(add->isEnabled());
            QCOMPARE(choice->count(), 15);
            dlg->reject();
        });
        QCOMPARE(s->render(), plain);
        QCOMPARE(s->history().index(), history);
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        const int layer = s->doc().active();
        open([&](QDialog* dlg) {
            ActionsPanel::applyDialog(dlg, values);
            QCOMPARE(dlg->findChild<QComboBox*>("lightChoice")->count(), 3);
            dlg->accept();
        });
        QCOMPARE(s->render(), lit);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto file = dir.filePath(QStringLiteral("lumieres.imagine"));
        QVERIFY(w.writeFile(canvas, file));
        s->markSaved(QString()); // sinon son onglet reviendrait
        QVERIFY(w.openFile(file));
        auto* reopened = w.currentSession();
        QVERIFY(reopened != s);
        reopened->setActiveLayer(layer);
        const auto smart = reopened->doc().layer(layer).smart;
        QVERIFY(smart && smart->filters.size() == 1 && smart->filters[0].fn);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(reopened->render(), plain);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(reopened->render(), lit);
        modal([](QDialog* dlg) {
            auto* lights = dlg->findChild<QComboBox*>("lightChoice");
            QCOMPARE(lights->count(), 3);
            lights->setCurrentIndex(1);
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>("lightRadius")->value(), 0.3);
            QCOMPARE(static_cast<ColorSwatch*>(dlg->findChild<QPushButton*>("lightColor"))->color(), QColor(32, 115, 255));
            QVERIFY(!dlg->findChild<QCheckBox*>("lightWhiteHigh")->isChecked());
            dlg->findChild<QPushButton*>("removeLight")->click();
            dlg->accept();
        });
        w.editSmartFilter(layer, 0);
        QVERIFY(reopened->render() != lit);
        reopened->undo();
        QCOMPARE(reopened->render(), lit);
    }

    void blurGallerySmartFilter()
    {
        QSettings().remove(QStringLiteral("filter/blurGallery"));
        const auto clear = qScopeGuard([] { QSettings().remove(QStringLiteral("filter/blurGallery")); });
        QSettings().remove(QStringLiteral("view/editPins"));
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(320, 220, true);
        auto* s = canvas->session();
        s->editLayers([](img::Document& d) {
            const int layer = d.addLayer("Rayures");
            for (int x = 56; x < 216; x += 2) {
                const uint8_t v = x % 4 ? 255 : 0;
                d.layer(layer).pixels.fillRect({x, 50, 2, 100}, {v, v, v, 255});
            }
            return true;
        }, QStringLiteral("Rayures"));
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        const int layer = s->doc().active();
        const auto active = [&]() -> const img::Layer& { return s->doc().layer(layer); };
        QVERIFY(active().smart);
        canvas->zoomTo(2, QPointF(canvas->rect().center()));
        const auto at = [&](QPointF p) { return canvas->mapToGlobal(canvas->fromDoc(p).toPoint()); };
        const auto modal = [&](std::function<void(QDialog*)> edit) {
            QTimer::singleShot(40, &w, [edit] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                edit(dlg);
            });
        };
        std::vector<std::string> values, details;
        modal([&](QDialog* dlg) {
            auto* pins = dlg->findChild<QComboBox*>("galleryPin");
            auto* amount = dlg->findChild<QDoubleSpinBox*>("galleryAmount");
            auto* effects = dlg->findChild<QListWidget*>("galleryEffects");
            QVERIFY(pins && amount && effects);
            amount->setValue(0);
            imagepick::dragAt(dlg, at({136, 100}), at({80, 100}));
            QCOMPARE(pins->count(), 1);
            imagepick::dragAt(dlg, at({188, 100}), at({192, 100}));
            QCOMPARE(pins->count(), 2);
            amount->setValue(14);
            effects->item(1)->setCheckState(Qt::Checked);
            amount->setValue(3);
            imagepick::dragAt(dlg, at({88, 70}), at({88, 70}));
            QCOMPARE(pins->count(), 2);
            effects->setCurrentRow(0);
            ActionsPanel::captureDialog(dlg, values, details);
            QVERIFY(recordedBlurGallery(values));
            pins->setCurrentIndex(0);
            amount->setValue(18);
            ActionsPanel::applyDialog(dlg, values);
            QCOMPARE(pins->currentIndex(), 1);
            QCOMPARE(amount->value(), 14.);
            auto* state = dlg->findChild<QLineEdit*>("blurGalleryState");
            QVERIFY(state);
            const auto before = state->text();
            QString invalid = before;
            invalid.replace(QStringLiteral("\"selected\":1"), QStringLiteral("\"selected\":64"));
            QVERIFY(invalid != before);
            state->setText(invalid);
            QCOMPARE(state->text(), before);
            QVERIFY(!recordedBlurGallery({"l:" + invalid.toStdString()}));
            QVERIFY(!recordedBlurGallery({"l:{}", "l:[", "l:" + std::string(150000, '0')}));
            dlg->accept();
        });
        QVERIFY(cmd("filter.blurGallery.fieldBlur")->isEnabled());
        cmd("filter.blurGallery.fieldBlur")->trigger();
        QCOMPARE(active().smart->filters.size(), size_t(1));
        const auto first = active().smart->filters.front().values;
        QVERIFY(recordedBlurGallery(first));
        QVERIFY(active().pixelAt(216, 100).a > 0);
        const QImage blurred = s->render();
        modal([](QDialog* dlg) {
            auto* pins = dlg->findChild<QComboBox*>("galleryPin");
            auto* amount = dlg->findChild<QDoubleSpinBox*>("galleryAmount");
            auto* effects = dlg->findChild<QListWidget*>("galleryEffects");
            QVERIFY(pins && amount && effects);
            QCOMPARE(pins->count(), 2);
            QCOMPARE(pins->currentIndex(), 1);
            QCOMPARE(amount->value(), 14.);
            pins->setCurrentIndex(0);
            QCOMPARE(amount->value(), 0.);
            QCOMPARE(effects->item(1)->checkState(), Qt::Checked);
            effects->setCurrentRow(1);
            QCOMPARE(pins->count(), 2);
            QCOMPARE(amount->value(), 3.);
            amount->setValue(8);
            dlg->accept();
        });
        w.editSmartFilter(layer, 0);
        QCOMPARE(active().smart->filters.size(), size_t(1));
        QVERIFY(active().smart->filters.front().values != first);
        QVERIFY(s->render() != blurred);
        s->undo();
        QCOMPARE(s->render(), blurred);
        TransformState t;
        t.box = QRectF(56, 50, 160, 100);
        t.x = t.box.center().x() + 40;
        t.y = t.box.center().y() + 20;
        t.scaleX = t.scaleY = 1;
        QVERIFY(canvas->repeatTransform(t));
        const auto moved = s->render();
        QCOMPARE(moved.copy(90, 64, 172, 112), blurred.copy(50, 44, 172, 112));
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto file = dir.filePath(QStringLiteral("epingles.imagine"));
        QVERIFY(w.writeFile(canvas, file));
        s->markSaved(QString()); // sinon son onglet reviendrait
        QVERIFY(w.openFile(file));
        auto* reopened = w.currentSession();
        QVERIFY(reopened != s);
        reopened->setActiveLayer(layer);
        const auto smart = reopened->doc().layer(layer).smart;
        QVERIFY(smart && smart->filters.size() == 1 && smart->filters.front().fn);
        QCOMPARE(smart->filters.front().values, first);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QVERIFY(reopened->render() != moved);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(reopened->render(), moved);
    }

    // Bokeh et bruit : leurs curseurs changent l'image là où elle est floue, se gardent avec le filtre dynamique, se
    // réinitialisent ; un état d'avant ces réglages se relit, et sans eux l'état ne change pas de version
    void blurGalleryEffects()
    {
        QSettings().remove(QStringLiteral("filter/blurGallery"));
        const auto clear = qScopeGuard([] { QSettings().remove(QStringLiteral("filter/blurGallery")); });
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        for (const auto sample : {img::SampleType::U8, img::SampleType::U16, img::SampleType::F32}) {
            auto* canvas = w.newDocument(200, 140, true);
            auto* s = canvas->session();
            if (sample != img::SampleType::U8) w.command(sample == img::SampleType::U16 ? QStringLiteral("image.mode.bits16") : QStringLiteral("image.mode.bits32"))->trigger();
            QVERIFY(s->doc().color.format.sample == sample);
            s->editLayers([](img::Document& d) {
                const int layer = d.addLayer("Points");
                d.layer(layer).pixels.fillRect({0, 0, 200, 140}, {60, 60, 60, 255});
                for (int x = 10; x < 200; x += 20)
                    for (int y = 10; y < 140; y += 20) d.layer(layer).pixels.fillRect({x, y, 5, 5}, {255, 220, 180, 255});
                return true;
            }, QStringLiteral("Points"));
            w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
            const int layer = s->doc().active();
            const auto values = [&] { return s->doc().layer(layer).smart->filters.at(0).values; };
            const auto open = [&](const std::function<void(QDialog*)>& edit, const std::function<void()>& run) {
                bool seen = false;
                QTimer::singleShot(40, &w, [&] {
                    auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    QVERIFY(dlg);
                    const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                    edit(dlg);
                    seen = true;
                    dlg->accept();
                });
                run();
                return seen;
            };
            const auto field = [](QDialog* d, const char* name) { return d->findChild<QDoubleSpinBox*>(QLatin1String(name)); };
            const auto state = [](QDialog* d) { return d->findChild<QLineEdit*>(QStringLiteral("blurGalleryState"))->text(); };
            QString old;
            QVERIFY(open([&](QDialog* d) {
                field(d, "galleryAmount")->setValue(6);
                old = state(d);
                QVERIFY(old.contains(QStringLiteral("\"version\":1")));
                for (const char* name : {"galleryBokehLight", "galleryBokehColor", "galleryNoise"}) QCOMPARE(field(d, name)->value(), 0.);
            }, [&] { w.command(QStringLiteral("filter.blurGallery.fieldBlur"))->trigger(); }));
            const QImage plain = s->render();
            QVERIFY(open([&](QDialog* d) {
                field(d, "galleryBokehLight")->setValue(70);
                QVERIFY(state(d).contains(QStringLiteral("\"version\":3")));
                // Les bornes de la gamme se poussent
                field(d, "galleryRangeHigh")->setValue(100);
                QCOMPARE(field(d, "galleryRangeLow")->value(), 100.);
                field(d, "galleryRangeLow")->setValue(150);
                QCOMPARE(field(d, "galleryRangeHigh")->value(), 150.);
                field(d, "galleryRangeHigh")->setValue(255);
                field(d, "galleryNoise")->setValue(30);
                field(d, "galleryNoiseSize")->setValue(40);
                const QString now = state(d);
                // Un état abîmé est refusé ; un état d'avant ces réglages les remet au départ
                QString bad = now;
                bad.replace(QStringLiteral("\"extra\":[70,"), QStringLiteral("\"extra\":[170,"));
                QVERIFY(bad != now && !recordedBlurGallery({"l:" + bad.toStdString()}));
                d->findChild<QLineEdit*>(QStringLiteral("blurGalleryState"))->setText(old);
                QCOMPARE(field(d, "galleryNoise")->value(), 0.);
                d->findChild<QLineEdit*>(QStringLiteral("blurGalleryState"))->setText(now);
                QCOMPARE(field(d, "galleryNoiseSize")->value(), 40.);
                if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty() && sample == img::SampleType::U8) {
                    d->grab().save(dir + QStringLiteral("/galerie-effets.png"));
                    d->findChild<QTabWidget*>(QStringLiteral("galleryExtras"))->setCurrentIndex(2);
                    d->grab().save(dir + QStringLiteral("/galerie-bruit.png"));
                }
            }, [&] { w.editSmartFilter(layer, 0); }));
            const QImage fx = s->render();
            QVERIFY(fx != plain);
            const auto light = [](const QImage& i) {
                double sum = 0;
                for (int y = 0; y < i.height(); ++y)
                    for (int x = 0; x < i.width(); ++x) sum += qGray(i.pixel(x, y));
                return sum / (i.width() * i.height());
            };
            QVERIFY2(light(fx) > light(plain) + 2, qPrintable(QStringLiteral("%1 %2").arg(light(fx)).arg(light(plain))));
            // Relu : le même calcul
            const auto kept = values();
            w.command(QStringLiteral("layer.smartFilter.disableSmartFilters"))->trigger();
            w.command(QStringLiteral("layer.smartFilter.disableSmartFilters"))->trigger();
            QCOMPARE(s->render(), fx);
            // Remis à zéro : les pixels d'avant, et l'état d'avant
            QVERIFY(open([&](QDialog* d) {
                QCOMPARE(field(d, "galleryBokehLight")->value(), 70.);
                QCOMPARE(field(d, "galleryNoiseSize")->value(), 40.);
                QCOMPARE(field(d, "galleryRangeLow")->value(), 150.);
                field(d, "galleryBokehLight")->setValue(0);
                field(d, "galleryNoise")->setValue(0);
            }, [&] { w.editSmartFilter(layer, 0); }));
            QCOMPARE(s->render(), plain);
            QVERIFY(values() != kept);
            s->markSaved({});
        }
    }

    void blurGalleryPins()
    {
        QSettings().remove(QStringLiteral("filter/blurGallery"));
        const auto clear = qScopeGuard([] { QSettings().remove(QStringLiteral("filter/blurGallery")); });
        QSettings().remove(QStringLiteral("view/editPins"));
        MainWindow w;
        w.resize(1500, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(240, 160, false);
        auto* s = canvas->session();
        for (int x = 0; x < 240; x += 2) {
            const uint8_t v = (x / 2) % 2 ? 255 : 0;
            s->doc().layer(0).pixels.fillRect({x, 0, 2, 160}, {v, v, v, 255});
        }
        s->pixelsChanged(s->docRect());
        s->commit(QStringLiteral("Rayures"));
        const QImage original = s->render();
        const int history = s->history().index();
        canvas->zoomTo(2, QPointF(canvas->rect().center()));
        canvas->setViewAngle(90);
        const auto at = [&](QPointF p) { return canvas->mapToGlobal(canvas->viewRotation().map(canvas->fromDoc(p)).toPoint()); };
        const auto show = [&](const char* command, std::function<void(QDialog*, QWidget*)> edit) {
            QTimer::singleShot(40, &w, [&, edit] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                auto* overlay = dlg->findChild<QWidget*>("canvasDrag");
                QVERIFY(overlay);
                QTRY_VERIFY(overlay->isVisible());
                edit(dlg, overlay);
            });
            w.command(QLatin1String(command))->trigger();
        };
        show("filter.blurGallery.fieldBlur", [&](QDialog* dlg, QWidget* overlay) {
            auto* pins = dlg->findChild<QComboBox*>("galleryPin");
            auto* remove = dlg->findChild<QPushButton*>("galleryRemovePin");
            auto* amount = dlg->findChild<QDoubleSpinBox*>("galleryAmount");
            auto* effects = dlg->findChild<QListWidget*>("galleryEffects");
            QVERIFY(pins && remove && amount && effects);
            QCOMPARE(effects->count(), 5);
            QCOMPARE(pins->count(), 1);
            QVERIFY(!remove->isEnabled());
            QCOMPARE(amount->value(), 15.);
            // Échap reprend la pose, puis le relâchement ne fait rien.
            const auto temp = overlay->mapFromGlobal(at({50, 30}));
            QTest::mousePress(overlay, Qt::LeftButton, {}, temp);
            QCOMPARE(pins->count(), 2);
            QTest::keyClick(dlg, Qt::Key_Escape);
            QTest::mouseRelease(overlay, Qt::LeftButton, {}, temp);
            QCOMPARE(pins->count(), 1);
            QVERIFY(dlg->isVisible());
            imagepick::dragAt(dlg, at({131, 80}), at({120, 91}));
            QCOMPARE(amount->value(), 140.); // un quart de tour de la couronne
            amount->setValue(0);
            imagepick::dragAt(dlg, at({120, 80}), at({40, 80}));
            QCOMPARE(pins->count(), 1);
            imagepick::dragAt(dlg, at({190, 80}), at({200, 80}));
            QCOMPARE(pins->count(), 2);
            QCOMPARE(pins->currentIndex(), 1);
            QVERIFY(remove->isEnabled());
            QCOMPARE(amount->value(), 0.); // la nouvelle épingle reprend l'intensité de la précédente
            // Les flèches déplacent l'épingle choisie dans le sens de l'écran, ici tourné de 90° ; Ctrl + clic ne la touche pas
            const auto pinAt = [dlg](int i) {
                const auto text = dlg->findChild<QLineEdit*>("blurGalleryState")->text();
                const auto pin = QJsonDocument::fromJson(text.toUtf8()).object()["effects"].toArray()[0].toObject()["pins"].toArray()[i].toArray();
                return QPointF(pin[0].toDouble() * 240, pin[1].toDouble() * 160);
            };
            const QPointF was = pinAt(1);
            QTest::keyClick(dlg, Qt::Key_Down);
            QTest::keyClick(dlg, Qt::Key_Down, Qt::ShiftModifier);
            QVERIFY(QLineF(pinAt(1), was + QPointF(11, 0)).length() < 0.01);
            QTest::keyClick(dlg, Qt::Key_Up);
            QTest::keyClick(dlg, Qt::Key_Up, Qt::ShiftModifier);
            QVERIFY(QLineF(pinAt(1), was).length() < 0.01);
            imagepick::dragAt(dlg, at({60, 120}), at({70, 120}), Qt::ControlModifier);
            QCOMPARE(pins->count(), 2);
            // Vue : Ctrl+1, Ctrl+plus, puis Espace et le bouton du milieu qui la déplacent
            QTest::keyClick(dlg, Qt::Key_1, Qt::ControlModifier);
            QCOMPARE(canvas->zoom(), 1.);
            QTest::keyClick(dlg, Qt::Key_Plus, Qt::ControlModifier);
            QCOMPARE(canvas->zoom(), 2.);
            QPoint home = at({120, 80});
            QTest::keyPress(dlg, Qt::Key_Space);
            imagepick::dragAt(dlg, at({60, 120}), at({60, 120}) + QPoint(20, -10));
            QTest::keyRelease(dlg, Qt::Key_Space);
            QVERIFY((at({120, 80}) - home - QPoint(20, -10)).manhattanLength() <= 2);
            QTest::mousePress(overlay, Qt::MiddleButton, {}, QPoint(100, 100));
            QTest::mouseMove(overlay, QPoint(80, 110));
            QTest::mouseRelease(overlay, Qt::MiddleButton, {}, QPoint(80, 110));
            QVERIFY((at({120, 80}) - home).manhattanLength() <= 2);
            QCOMPARE(pins->count(), 2);
            canvas->zoomTo(2, QPointF(canvas->rect().center()));
            amount->setValue(30);
            QTest::keyClick(dlg, Qt::Key_PageUp);
            QCOMPARE(amount->value(), 0.);
            QTest::keyClick(dlg, Qt::Key_PageDown);
            QCOMPARE(amount->value(), 30.);
            QTest::mouseClick(overlay, Qt::LeftButton, {}, overlay->mapFromGlobal(at({40, 80})));
            QCOMPARE(pins->currentIndex(), 0);
            QCOMPARE(amount->value(), 0.);
            imagepick::dragAt(dlg, at({30, 30}), at({30, 30}));
            QCOMPARE(pins->count(), 3);
            remove->click();
            QCOMPARE(pins->count(), 2);
            QCOMPARE(pins->currentIndex(), 1);
            QCOMPARE(amount->value(), 30.);
            effects->item(1)->setCheckState(Qt::Checked);
            QCOMPARE(effects->currentRow(), 1);
            QCOMPARE(pins->count(), 1);
            effects->item(1)->setCheckState(Qt::Unchecked);
            effects->setCurrentRow(0);
            QCOMPARE(pins->count(), 2);
            QCOMPARE(amount->value(), 30.);
            dlg->accept();
        });
        QCOMPARE(s->history().index(), history + 1);
        const QImage result = s->render();
        QVERIFY(result != original);
        QVERIFY(result.pixelColor(40, 80).red() < 5);
        const int right = result.pixelColor(200, 80).red();
        QVERIFY(right > 60 && right < 195);
        s->undo();
        w.command(QStringLiteral("filter.lastFilter"))->trigger();
        QCOMPARE(s->render(), result);
        s->undo();
        canvas->setViewAngle(0);
        for (int attempt = 0; attempt < 2; ++attempt) {
            show("filter.blurGallery.fieldBlur", [](QDialog* dlg, QWidget*) {
                auto* amount = dlg->findChild<QDoubleSpinBox*>("galleryAmount");
                QCOMPARE(dlg->findChild<QComboBox*>("galleryPin")->count(), 1);
                QCOMPARE(amount->value(), 30.);
                amount->setValue(8);
                dlg->reject();
            });
        }
        show("filter.blurGallery.irisBlur", [&](QDialog* dlg, QWidget* overlay) {
            auto* pins = dlg->findChild<QComboBox*>("galleryPin");
            auto* effects = dlg->findChild<QListWidget*>("galleryEffects");
            QVERIFY(effects && pins);
            const auto shot = [&] { return overlay->grab().toImage(); };
            const auto start = shot();
            // Quatre poignées d'axe, contour progressif, puis réglage de l'arrondi.
            imagepick::dragAt(dlg, at({176, 80}), at({190, 80}));
            const auto wider = shot();
            QVERIFY(start != wider);
            imagepick::dragAt(dlg, at({145, 94}), at({161, 103}));
            const auto feathered = shot();
            QVERIFY(feathered != wider);
            imagepick::dragAt(dlg, at({169.5, 51.5}), at({182, 44}));
            QVERIFY(shot() != feathered);
            QCOMPARE(pins->count(), 1);
            QCoreApplication::processEvents();
            QVERIFY(s->render() != original);
            if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
                dlg->grab().save(dir + QStringLiteral("/flou-epingles.png"));
                QPixmap pix = canvas->grab();
                QPainter painter(&pix);
                painter.drawImage(0, 0, shot());
                painter.end();
                pix.save(dir + QStringLiteral("/flou-diaphragme.png"));
            }
            effects->item(2)->setCheckState(Qt::Checked);
            QVERIFY(!pins->isVisible());
            const auto band = shot();
            imagepick::dragAt(dlg, at({70, 96}), at({70, 103}));
            const auto widerBand = shot();
            QVERIFY(widerBand != band);
            imagepick::dragAt(dlg, at({70, 127}), at({70, 142}));
            QVERIFY(shot() != widerBand);
            effects->item(4)->setCheckState(Qt::Checked);
            imagepick::dragAt(dlg, at({30, 30}), at({25, 30}));
            QCOMPARE(pins->count(), 2);
            auto* amount = dlg->findChild<QDoubleSpinBox*>("galleryAmount");
            QVERIFY(amount);
            QCOMPARE(amount->maximum(), 360.);
            QTest::keyClick(dlg, Qt::Key_Delete);
            QCOMPARE(pins->count(), 1);
            dlg->reject();
        });
        QCOMPARE(s->history().index(), history);
        QCOMPARE(s->render(), original);
    }

    // Flou de tracé à plusieurs tracés : ajout, choix, déplacement, retrait ; un seul tracé garde l'ancien état, lisible
    // par les versions précédentes
    void blurGalleryPaths()
    {
        QSettings().remove(QStringLiteral("view/editPins"));
        MainWindow w;
        w.resize(1500, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(240, 160, false);
        auto* s = canvas->session();
        for (int y = 0; y < 160; y += 8)
            for (int x = 0; x < 240; x += 8) {
                const uint8_t v = ((x + y) / 8) % 2 ? 255 : 0;
                s->doc().layer(0).pixels.fillRect({x, y, 8, 8}, {v, v, v, 255});
            }
        s->pixelsChanged(s->docRect());
        s->commit(QStringLiteral("Damier"));
        const QImage original = s->render();
        canvas->zoomTo(2, QPointF(canvas->rect().center()));
        const auto at = [&](QPointF p) { return canvas->mapToGlobal(canvas->fromDoc(p).toPoint()); };
        std::vector<std::string> values, details, single;
        bool done = false;
        QTimer::singleShot(40, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            QTRY_VERIFY(dlg->isActiveWindow()); // Suppr est un raccourci ; qWaitForWindowActive se contente de la fenêtre parente
            auto* choice = dlg->findChild<QComboBox*>("galleryPin");
            auto* remove = dlg->findChild<QPushButton*>("galleryRemovePin");
            auto* speed = dlg->findChild<QDoubleSpinBox*>("galleryAmount");
            auto* state = dlg->findChild<QLineEdit*>("blurGalleryState");
            QVERIFY(choice && remove && speed && state && choice->isVisible());
            const auto json = [&] { return QJsonDocument::fromJson(state->text().toUtf8()).object(); };
            const auto point = [&](int path, int i) {
                const auto p = json()["paths"].toArray()[path].toObject()["points"].toArray()[i].toArray();
                return QPointF(p[0].toDouble() * 240, p[1].toDouble() * 160);
            };
            QCOMPARE(choice->currentText(), QStringLiteral("Tracé 1"));
            QVERIFY(!remove->isEnabled());
            QCOMPARE(json()["version"].toInt(), 1);
            QCOMPARE(json()["points"].toArray().size(), 2);
            QVERIFY(!json().contains("paths"));
            ActionsPanel::captureDialog(dlg, single, details);
            speed->setValue(20);
            // Un clic ne trace rien ; un glisser ajoute un tracé qui reprend la vitesse
            imagepick::dragAt(dlg, at({40, 30}), at({40, 30}));
            QCOMPARE(choice->count(), 1);
            imagepick::dragAt(dlg, at({200, 20}), at({200, 60}));
            QCOMPARE(choice->count(), 2);
            QCOMPARE(choice->currentText(), QStringLiteral("Tracé 2"));
            QCOMPARE(speed->value(), 20.);
            speed->setValue(60);
            QCOMPARE(json()["version"].toInt(), 2);
            QVERIFY(QLineF(point(1, 1), QPointF(200, 60)).length() < 1);
            // La ligne choisit et déplace le tracé entier, sans quitter l'image
            imagepick::dragAt(dlg, at({120, 80}), at({120, 90}));
            QCOMPARE(choice->currentIndex(), 0);
            QCOMPARE(speed->value(), 20.);
            QVERIFY(QLineF(point(0, 0), QPointF(48, 90)).length() < 1);
            QTest::keyClick(dlg, Qt::Key_Down, Qt::ShiftModifier);
            QVERIFY(QLineF(point(0, 1), QPointF(192, 100)).length() < 1);
            QTest::keyClick(dlg, Qt::Key_PageDown);
            QCOMPARE(choice->currentIndex(), 1);
            imagepick::dragAt(dlg, at({200, 40}), at({400, 40}));
            QVERIFY(QLineF(point(1, 0), QPointF(240, 20)).length() < 1);
            // Retirer, puis Échap pendant une pose
            imagepick::dragAt(dlg, at({20, 120}), at({60, 150}));
            QCOMPARE(choice->count(), 3);
            QTest::keyClick(dlg, Qt::Key_Delete);
            QCOMPARE(choice->count(), 2);
            QCoreApplication::processEvents();
            QVERIFY(s->render() != original);
            if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) dlg->grab().save(dir + QStringLiteral("/flou-traces.png"));
            // Autre effet : les épingles reprennent leurs libellés
            auto* effects = dlg->findChild<QListWidget*>("galleryEffects");
            effects->setCurrentRow(0);
            QCOMPARE(choice->currentText(), QStringLiteral("Épingle 1"));
            effects->setCurrentRow(3);
            QCOMPARE(choice->count(), 2);
            ActionsPanel::captureDialog(dlg, values, details);
            // Les deux états se relisent dans la boîte
            const QString two = state->text();
            ActionsPanel::applyDialog(dlg, single);
            QCOMPARE(choice->count(), 1);
            QCOMPARE(speed->value(), 50.);
            ActionsPanel::applyDialog(dlg, values);
            QCOMPARE(state->text(), two);
            dlg->accept();
            done = true;
        });
        w.command(QStringLiteral("filter.blurGallery.pathBlur"))->trigger();
        QVERIFY(done);
        const QImage result = s->render();
        // Le même flou depuis l'état enregistré
        const auto recorded = recordedBlurGallery(values);
        QVERIFY(recorded && recordedBlurGallery(single));
        s->undo();
        QCOMPARE(s->render(), original);
        QVERIFY(s->applyFilterNow(makeFilter(s, *recorded), QStringLiteral("Flou")));
        QCOMPARE(s->render(), result);
        // Un état abîmé est refusé
        for (const auto& [from, to] : {std::pair{"\"selectedPath\":1", "\"selectedPath\":2"}, std::pair{"\"version\":2", "\"version\":3"}}) {
            auto bad = values;
            for (auto& v : bad)
                if (const auto i = v.find(from); i != std::string::npos) v.replace(i, std::strlen(from), to);
            QVERIFY(bad != values && !recordedBlurGallery(bad));
        }
    }

    // Une liste de tracés vide (PhotoCraft #31526) : aucun pixel ne change, une étape d'historique, la liste gardée par le filtre
    // dynamique et le fichier ; la boîte n'en montre aucun, et un glissé en pose un
    void blurGalleryWithoutPaths()
    {
        QSettings().remove(QStringLiteral("filter/blurGallery"));
        QSettings().remove(QStringLiteral("view/editPins"));
        const auto clear = qScopeGuard([] { QSettings().remove(QStringLiteral("filter/blurGallery")); });
        MainWindow w;
        w.resize(1500, 1000);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(240, 160, false);
        auto* s = canvas->session();
        s->editLayers([](img::Document& d) {
            for (int x = 0; x < 240; x += 8) d.layer(0).pixels.fillRect({x, 0, 4, 160}, {0, 0, 0, 255});
            return true;
        }, QStringLiteral("Bandes"));
        const QImage striped = s->render();
        const QString empty = QStringLiteral(R"({"version":2,"current":3,"selectedPath":0,"paths":[],"effects":[%1,%1,%1,%2,%1]})")
                                  .arg(QStringLiteral(R"({"enabled":false,"selected":0,"pins":[[0.5,0.5,15,0.3,0.3,0,0,0.5,0.1,0.15]]})"),
                                       QStringLiteral(R"({"enabled":true,"selected":0,"pins":[[0.5,0.5,15,0.3,0.3,0,0,0.5,0.1,0.15]]})"));
        const auto recorded = recordedBlurGallery({"l:" + empty.toStdString()});
        QVERIFY(recorded);
        int states = s->history().count();
        QVERIFY(s->applyFilterNow(makeFilter(s, *recorded), QStringLiteral("Flou")));
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(s->render(), striped);
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        const auto open = [&](const std::function<void(QDialog*)>& edit, const std::function<void()>& run) {
            bool seen = false;
            QTimer::singleShot(40, &w, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
                edit(d);
                seen = true;
                d->accept();
            });
            run();
            return seen;
        };
        const auto paths = [](QDialog* d) -> QJsonValue {
            return QJsonDocument::fromJson(d->findChild<QLineEdit*>(QStringLiteral("blurGalleryState"))->text().toUtf8()).object()["paths"];
        };
        QVERIFY(open([&](QDialog* d) {
            d->findChild<QLineEdit*>(QStringLiteral("blurGalleryState"))->setText(empty);
            QVERIFY(paths(d).isArray() && paths(d).toArray().isEmpty());
            QCOMPARE(d->findChild<QComboBox*>(QStringLiteral("galleryPin"))->count(), 0);
            QTest::keyClick(d, Qt::Key_Right); // rien à déplacer
            QTest::keyClick(d, Qt::Key_Delete);
            QVERIFY(paths(d).toArray().isEmpty());
        }, [&] { w.command(QStringLiteral("filter.blurGallery.pathBlur"))->trigger(); }));
        const auto filters = [](const img::Document& d) -> const auto& { return d.activeLayer()->smart->filters; };
        QCOMPARE(filters(s->doc()).size(), size_t(1));
        QCOMPARE(s->render(), striped);
        img::Document back;
        std::string error;
        const auto bytes = img::encodeDocument(s->doc());
        QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), back, error));
        QVERIFY(filters(back)[0].values == filters(s->doc())[0].values);
        QVERIFY(std::ranges::any_of(filters(back)[0].values, [](const std::string& v) { return v.find("\"paths\":[]") != std::string::npos; }));
        // Rouvert, il n'a toujours aucun tracé ; un glissé pose le premier
        const auto at = [&](QPointF p) { return canvas->mapToGlobal(canvas->fromDoc(p).toPoint()); };
        QVERIFY(open([&](QDialog* d) {
            auto* choice = d->findChild<QComboBox*>(QStringLiteral("galleryPin"));
            QCOMPARE(choice->count(), 0);
            imagepick::dragAt(d, at({40, 80}), at({200, 80}));
            QCOMPARE(choice->count(), 1);
        }, [&] { w.editSmartFilter(s->doc().active(), 0); }));
        QVERIFY(s->render() != striped);
    }

    // Flou centré, formes de flou, point de rotation, stroboscope et types de bruit : réglés sur l'image ou au clavier,
    // gardés par l'état et le filtre dynamique ; sans eux, l'état et les pixels d'avant
    void blurGalleryMotion()
    {
        QSettings().remove(QStringLiteral("filter/blurGallery"));
        QSettings().remove(QStringLiteral("view/editPins"));
        const auto clear = qScopeGuard([] { QSettings().remove(QStringLiteral("filter/blurGallery")); });
        MainWindow w;
        w.resize(1500, 1000);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(240, 160, false);
        auto* s = canvas->session();
        s->editLayers([](img::Document& d) {
            for (int y = 0; y < 160; y += 16)
                for (int x = 0; x < 240; x += 16) {
                    const uint8_t v = ((x + y) / 16) % 2 ? 230 : 30;
                    d.layer(0).pixels.fillRect({x, y, 16, 16}, {v, v, v, 255});
                }
            return true;
        }, QStringLiteral("Damier"));
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        const int layer = s->doc().active();
        canvas->zoomTo(2, QPointF(canvas->rect().center()));
        const auto at = [&](QPointF p) { return canvas->mapToGlobal(canvas->fromDoc(p).toPoint()); };
        const auto open = [&](const std::function<void(QDialog*)>& edit, const std::function<void()>& run) {
            bool seen = false;
            QTimer::singleShot(40, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                edit(dlg);
                seen = true;
                dlg->accept();
            });
            run();
            return seen;
        };
        const auto field = [](QDialog* d, const char* name) { return d->findChild<QDoubleSpinBox*>(QLatin1String(name)); };
        const auto json = [](QDialog* d) { return QJsonDocument::fromJson(d->findChild<QLineEdit*>(QStringLiteral("blurGalleryState"))->text().toUtf8()).object(); };
        const auto shot = [](QWidget* q, const char* name) {
            if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) q->grab().save(dir + u'/' + QLatin1String(name));
        };
        QVERIFY(open([&](QDialog* d) { QCOMPARE(json(d)["version"].toInt(), 1); }, [&] { w.command(QStringLiteral("filter.blurGallery.pathBlur"))->trigger(); }));
        const QImage plain = s->render();
        QString shaped;
        QVERIFY(open([&](QDialog* d) {
            auto* centered = d->findChild<QCheckBox*>("galleryCentered");
            auto* shapes = d->findChild<QCheckBox*>("galleryEditShapes");
            QVERIFY(centered && shapes && centered->isChecked() && centered->isEnabled() && !shapes->isChecked());
            QVERIFY(!field(d, "galleryEndSpeed")->isVisible());
            shapes->setChecked(true);
            QVERIFY(field(d, "galleryEndSpeed")->isVisible());
            QCOMPARE(json(d)["version"].toInt(), 1); // montrer les flèches ne change rien
            // La flèche du dernier point (192, 80), longue de 50 px après l'anneau (11 px à 200 %) : pointée vers le bas, deux fois moins
            imagepick::dragAt(d, at({253, 80}), at({192, 116}));
            QVERIFY(std::abs(field(d, "galleryEndSpeed")->value() - 50) <= 2);
            QVERIFY(std::abs(field(d, "galleryEndAngle")->value() - 90) <= 1);
            QCOMPARE(field(d, "galleryStartSpeed")->value(), 100.);
            shot(d, "flou-formes.png");
            shot(d->findChild<QWidget*>("canvasDrag"), "flou-formes-image.png");
            centered->setChecked(false);
            QCOMPARE(json(d)["version"].toInt(), 4);
            const auto path = json(d)["paths"].toArray()[0].toObject();
            QVERIFY(!path["centered"].toBool() && path["ends"].toArray().size() == 4);
            shaped = d->findChild<QLineEdit*>("blurGalleryState")->text();
            // Un tracé ajouté reprend ces réglages
            imagepick::dragAt(d, at({30, 130}), at({90, 130}));
            QVERIFY(!centered->isChecked());
            QCOMPARE(json(d)["paths"].toArray().size(), 2);
            d->findChild<QPushButton*>("galleryRemovePin")->click();
            QVERIFY(json(d)["paths"].toArray().size() == 1);
        }, [&] { w.editSmartFilter(layer, 0); }));
        const QImage trail = s->render();
        QVERIFY(trail != plain);
        // Les réglages reviennent, et remis au départ, les pixels d'avant
        QVERIFY(open([&](QDialog* d) {
            QCOMPARE(d->findChild<QLineEdit*>("blurGalleryState")->text(), shaped);
            d->findChild<QCheckBox*>("galleryCentered")->setChecked(true);
            field(d, "galleryEndSpeed")->setValue(100);
            field(d, "galleryEndAngle")->setValue(0);
            QCOMPARE(json(d)["version"].toInt(), 1);
        }, [&] { w.editSmartFilter(layer, 0); }));
        QCOMPARE(s->render(), plain);
        // Un état abîmé est refusé
        for (const auto& [from, to] : {std::pair{"\"ends\":[100,", "\"ends\":[300,"}, std::pair{"\"noise\":0", "\"noise\":3"}, std::pair{"\"strobe\":[0,4,", "\"strobe\":[0,0,"}}) {
            QString bad = shaped;
            bad.replace(QLatin1String(from), QLatin1String(to));
            QVERIFY(bad != shaped && !recordedBlurGallery({"l:" + bad.toStdString()}));
        }
        QVERIFY(recordedBlurGallery({"l:" + shaped.toStdString()}));

        // Flou de rotation sur le même objet : Alt + glisser le centre pose le point de rotation, qui revient au centre quand on l'y ramène
        QImage spun;
        QVERIFY(open([&](QDialog* d) {
            const auto turn = [&] {
                const auto pin = json(d)["effects"].toArray()[4].toObject()["pins"].toArray()[0].toArray();
                return pin.size() == 12 ? QPointF(pin[10].toDouble(), pin[11].toDouble()) : QPointF();
            };
            d->findChild<QListWidget*>("galleryEffects")->item(3)->setCheckState(Qt::Unchecked);
            d->findChild<QListWidget*>("galleryEffects")->item(4)->setCheckState(Qt::Checked);
            QCOMPARE(json(d)["version"].toInt(), 1);
            imagepick::dragAt(d, at({120, 80}), at({144, 80}), Qt::AltModifier);
            QVERIFY(QLineF(turn(), QPointF(0.5, 0)).length() < 0.03);
            imagepick::dragAt(d, at({144, 80}), at({120, 81}));
            QVERIFY(turn().isNull());
            QCOMPARE(json(d)["version"].toInt(), 1);
            imagepick::dragAt(d, at({120, 80}), at({120, 104}), Qt::AltModifier);
            field(d, "galleryStrobe")->setValue(100);
            field(d, "galleryFlashes")->setValue(3);
            field(d, "galleryFlashDuration")->setValue(5);
            d->findChild<QTabWidget*>("galleryExtras")->setCurrentIndex(1);
            shot(d, "galerie-mouvement.png");
            shot(d->findChild<QWidget*>("canvasDrag"), "flou-rotation-image.png");
            QCOMPARE(json(d)["motion"].toObject()["strobe"].toArray(), (QJsonArray{100, 3, 5}));
        }, [&] { w.editSmartFilter(layer, 0); }));
        spun = s->render();
        QVERIFY(spun != plain && spun != trail);

        // Bruit : Taille et Rugosité seulement pour le grain ; chaque type a ses pixels
        std::vector<QImage> noises;
        for (const int kind : {0, 1, 2}) {
            QVERIFY(open([&](QDialog* d) {
                auto* type = d->findChild<QComboBox*>("galleryNoiseKind");
                QVERIFY(type);
                field(d, "galleryNoise")->setValue(40);
                type->setCurrentIndex(kind);
                QCOMPARE(field(d, "galleryNoiseSize")->isEnabled(), kind == 0);
                QCOMPARE(field(d, "galleryNoiseRoughness")->isEnabled(), kind == 0);
                QVERIFY(field(d, "galleryNoiseColor")->isEnabled());
            }, [&] { w.editSmartFilter(layer, 0); }));
            noises.push_back(s->render());
        }
        QVERIFY(noises[0] != spun && noises[0] != noises[1] && noises[1] != noises[2] && noises[0] != noises[2]);
        s->undo();
        QCOMPARE(s->render(), noises[1]);
        w.command(QStringLiteral("layer.smartFilter.disableSmartFilters"))->trigger();
        w.command(QStringLiteral("layer.smartFilter.disableSmartFilters"))->trigger();
        QCOMPARE(s->render(), noises[1]);
        s->markSaved({});
    }

    void lensBlurFocus()
    {
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(120, 80, false);
        auto* s = canvas->session();
        auto& d = s->doc();
        auto& layer = d.layer(0);
        layer.x = 7;
        layer.y = 3;
        layer.pixels.fillRect({0, 0, 90, 60}, {190, 80, 20, 255});
        layer.pixels.fillRect({23, 17, 1, 1}, {40, 0, 0, 51});
        layer.mask.emplace(255);
        layer.mask->pixels.fillRect({30, 20, 1, 1}, {101, 101, 101, 255});
        d.channels.push_back({});
        d.channels.back().name = "Profondeur";
        d.channels.back().plane.pixels.fillRect({30, 20, 1, 1}, {197, 197, 197, 255});
        s->pixelsChanged(s->docRect());
        s->commit(QStringLiteral("Carte de profondeur"));
        const QImage before = s->render();
        const int history = s->history().index();
        canvas->zoomTo(2, QPointF(canvas->rect().center()));
        QTimer::singleShot(50, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            auto* source = dlg->findChild<QComboBox*>("lensDepth");
            auto* focal = dlg->findChild<QDoubleSpinBox*>("lensFocal");
            auto* invert = dlg->findChild<QCheckBox*>("lensInvert");
            auto* accurate = dlg->findChild<QRadioButton*>("lensAccurate");
            auto* faster = dlg->findChild<QRadioButton*>("lensFaster");
            auto* pick = dlg->findChild<QWidget*>("canvasPick");
            QVERIFY(source && focal && invert && accurate && faster && pick);
            QTRY_VERIFY(pick->isVisible());
            const auto focus = [&] {
                const QPoint at = canvas->mapToGlobal(canvas->fromDoc({30.5, 20.5}).toPoint());
                QTest::mouseClick(pick, Qt::LeftButton, {}, pick->mapFromGlobal(at));
            };
            QCOMPARE(source->currentIndex(), 0);
            QVERIFY(!focal->isEnabled() && !invert->isEnabled());
            focus();
            QCOMPARE(focal->value(), 0.);
            QVERIFY(faster->isChecked() && accurate->isEnabled());
            accurate->click();
            QVERIFY(accurate->isChecked() && !faster->isChecked());
            source->setCurrentIndex(1);
            QVERIFY(focal->isEnabled() && invert->isEnabled());
            QCOMPARE(pick->cursor().shape(), Qt::CrossCursor);
            QCoreApplication::processEvents();
            focus();
            QCOMPARE(focal->value(), 51.); // opacité d'origine même si l'aperçu a modifié le calque
            invert->click();
            focus();
            QCOMPARE(focal->value(), 204.);
            invert->click();
            source->setCurrentIndex(source->findText(QStringLiteral("Masque de fusion")));
            focus();
            QCOMPARE(focal->value(), 101.);
            source->setCurrentIndex(source->findText(QStringLiteral("Profondeur")));
            focus();
            QCOMPARE(focal->value(), 197.);
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
                dlg->grab().save(dir + QStringLiteral("/flou-distance.png"));
            source->setCurrentIndex(0);
            QCOMPARE(pick->cursor().shape(), Qt::BitmapCursor); // le repère de l'aperçu
            QVERIFY(!focal->isEnabled());
        });
        w.command(QStringLiteral("filter.blur.lensBlur"))->trigger();
        QCOMPARE(s->render(), before);
        QCOMPARE(s->history().index(), history);
    }

    void smartDisplace()
    {
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* map = w.newDocument(8, 8, false)->session();
        const auto paintMap = [&](uint8_t r) {
            map->doc().layer(0).pixels.fillRect({0, 0, 8, 8}, {r, 128, 0, 255});
            map->pixelsChanged(map->docRect());
        };
        paintMap(148);
        auto* canvas = w.newDocument(64, 40, true);
        auto* s = canvas->session();
        s->editLayers([](img::Document& d) {
            const int layer = d.addLayer("Rouge");
            d.layer(layer).pixels.fillRect({25, 10, 15, 20}, {255, 0, 0, 255});
            return true;
        }, QStringLiteral("Rouge"));
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        const int layer = s->doc().active();
        const auto active = [&]() -> const img::Layer& { return s->doc().layer(layer); };
        const auto checkShift = [&](int dx) {
            QVERIFY(img::contentBounds(active()) == (img::Rect{25 + dx, 10, 15, 20}));
        };
        const auto modal = [&](std::function<void(QDialog*, QComboBox*, QDoubleSpinBox*)> edit) {
            QTimer::singleShot(20, &w, [edit] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                auto* source = dlg->findChild<QComboBox*>("displaceSource");
                auto* horizontal = dlg->findChild<QDoubleSpinBox*>();
                QVERIFY(source && horizontal);
                edit(dlg, source, horizontal);
            });
        };
        auto* command = cmd("filter.distort.displace");
        QVERIFY(command && command->isEnabled());
        modal([](QDialog* dlg, QComboBox* source, QDoubleSpinBox* x) {
            QCOMPARE(source->currentIndex(), 0);
            QCOMPARE(lastDocument(source), 2); // le fichier à choisir et les deux documents ouverts
            QCOMPARE(source->count(), 5);
            QCOMPARE(source->itemText(3), QStringLiteral("Ce qui se trouve sous le calque"));
            QCOMPARE(source->itemText(4), QStringLiteral("Calque « Arrière-plan »")); // pas « Rouge », l'objet lui-même
            source->setCurrentIndex(1);
            x->setValue(10);
            dlg->accept();
        });
        command->trigger();
        QCOMPARE(active().smart->filters.size(), size_t(1));
        QVERIFY(active().smart->filters[0].displacement);
        const auto original = *active().smart->filters[0].displacement;
        QVERIFY(original.map && original.map->valid());
        QCOMPARE(original.map->planes[0][0], uint8_t(148));
        checkShift(-2);
        const QImage first = s->render();
        paintMap(108); // la carte ouverte change, la Dispersion garde la copie validée
        const int history = s->history().index();
        modal([&](QDialog* dlg, QComboBox* source, QDoubleSpinBox* x) {
            QCOMPARE(source->currentText(), QObject::tr("Carte incorporée"));
            QCOMPARE(x->value(), 10.);
            QCOMPARE(s->render(), first);
            x->setValue(20);
            QTRY_VERIFY(active().pixelAt(21, 12).a == 255);
            if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
                dlg->grab().save(dir + QStringLiteral("/dispersion-dynamique.png"));
            dlg->reject();
        });
        w.editSmartFilter(layer, 0);
        QCOMPARE(s->history().index(), history);
        QCOMPARE(s->render(), first);
        modal([](QDialog* dlg, QComboBox*, QDoubleSpinBox* x) {
            x->setValue(20);
            dlg->accept();
        });
        w.editSmartFilter(layer, 0);
        checkShift(-4);
        QCOMPARE(active().smart->filters.size(), size_t(1));
        QVERIFY(active().smart->filters[0].displacement->map == original.map);
        modal([](QDialog* dlg, QComboBox* source, QDoubleSpinBox* x) {
            QCOMPARE(x->value(), 20.);
            source->setCurrentIndex(2); // remplacer la carte par celle du document modifié
            dlg->accept();
        });
        w.editSmartFilter(layer, 0);
        checkShift(4);
        s->undo();
        checkShift(-4);
        s->redo();
        checkShift(4);
        cmd("filter.lastFilter")->trigger();
        QCOMPARE(active().smart->filters.size(), size_t(2));
        QVERIFY(active().smart->filters[1].displacement == active().smart->filters[0].displacement);
        checkShift(8);
        s->undo();
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("dispersion.imagine"));
        const QImage last = s->render();
        QVERIFY(w.writeFile(canvas, path));
        QVERIFY(w.openFile(path));
        s = w.currentSession();
        s->setActiveLayer(layer);
        QVERIFY(active().smart && active().smart->filters[0].displacement);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        checkShift(0);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(s->render(), last);
        modal([](QDialog* dlg, QComboBox* source, QDoubleSpinBox* x) {
            QCOMPARE(source->currentIndex(), 0);
            QCOMPARE(source->currentText(), QObject::tr("Carte incorporée"));
            QCOMPARE(x->value(), 20.);
            x->setValue(5);
            dlg->accept();
        });
        w.editSmartFilter(layer, 0);
        checkShift(1);

        const auto psd = dir.filePath(QStringLiteral("dispersion.psd"));
        QString error;
        QVERIFY2(psdfiles::write(psd, s->doc(), error, nullptr, true), qPrintable(error));
        QVERIFY(w.openFile(psd));
        s = w.currentSession();
        s->setActiveLayer(layer);
        QVERIFY(active().smart && active().smart->filters.size() == 1);
        const auto& fromPsd = active().smart->filters.front();
        QVERIFY(fromPsd.displacement && !fromPsd.name.empty());
        QCOMPARE(fromPsd.displacement->horizontal, 5);
        modal([](QDialog* dlg, QComboBox* source, QDoubleSpinBox* x) {
            QCOMPARE(source->currentText(), QObject::tr("Carte incorporée"));
            QCOMPARE(x->value(), 5.);
            x->setValue(-10);
            dlg->accept();
        });
        w.editSmartFilter(layer, 0);
        checkShift(-2);
    }

    // Une carte CMJN ou Lab décale par ses propres couches (PhotoCraft #29500), et une zone vide compte pour du blanc
    void displaceInkMaps()
    {
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* map = w.newDocument(8, 8, false)->session();
        auto* s = w.newDocument(40, 30, false)->session();
        auto& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 20, 30}, {0, 0, 0, 255});
        d.layer(0).pixels.fillRect({20, 0, 20, 30}, {255, 255, 255, 255});
        s->pixelsChanged(s->docRect());
        s->commit(QStringLiteral("Deux moitiés"));
        QSettings().setValue(QStringLiteral("filter/displaceX"), 10);
        QSettings().setValue(QStringLiteral("filter/displaceY"), 0);
        const auto displaced = [&] {
            QTimer::singleShot(30, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                auto* source = dlg->findChild<QComboBox*>("displaceSource");
                QVERIFY(source);
                source->setCurrentIndex(source->findText(map->title()));
                dlg->accept();
            });
            w.command(QStringLiteral("filter.distort.displace"))->trigger();
            const int v = d.layer(0).pixels.pixel(19, 15).r;
            s->undo();
            return v;
        };
        const auto fill = [&](img::ColorMode mode, const std::vector<float>& ink) {
            QVERIFY(map->doc().color.format.mode == mode || img::convertMode(map->doc(), mode, true, "Fond"));
            std::vector<float> px;
            for (int i = 0; i < 64; ++i) px.insert(px.end(), ink.begin(), ink.end());
            img::writeNative(map->doc().layer(0).pixels, map->doc().color, {0, 0, 8, 8}, px.data());
        };
        fill(img::ColorMode::Cmyk, {0, 0, 0, 1, 1}); // du noir sans cyan ni magenta : le bout positif, là où son rouge est nul
        QCOMPARE(displaced(), 255);
        fill(img::ColorMode::Cmyk, {1, 0, 0, 0, 1});
        QCOMPARE(displaced(), 0);
        QVERIFY(img::convertMode(map->doc(), img::ColorMode::Rgb, true, "Fond"));
        fill(img::ColorMode::Lab, {128 / 255.f, 1, 128 / 255.f, 1}); // L moyen : aucun décalage, malgré son rouge vif
        QCOMPARE(displaced(), 0);
        fill(img::ColorMode::Lab, {1, 128 / 255.f, 128 / 255.f, 1});
        QCOMPARE(displaced(), 255);
        QVERIFY(img::convertMode(map->doc(), img::ColorMode::Rgb, true, "Fond"));
        map->doc().layer(0).pixels.clear();
        QCOMPARE(displaced(), 255);
    }

    void displaceSource()
    {
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([previous] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* map = w.newDocument(8, 8, false)->session();
        map->doc().layer(0).pixels.fillRect({0, 0, 8, 8}, {255, 128, 128, 255});
        map->pixelsChanged(map->docRect());
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("carte.psd"));
        QString error;
        QVERIFY2(psdfiles::write(path, map->doc(), error), qPrintable(error));
        auto* s = w.newDocument(40, 30, false)->session();
        auto& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 20, 30}, {0, 0, 0, 255});
        d.layer(0).pixels.fillRect({20, 0, 20, 30}, {255, 255, 255, 255});
        s->pixelsChanged(s->docRect());
        s->commit(QStringLiteral("Deux moitiés"));
        const int before = s->history().index();
        const auto value = [&] { return d.layer(0).pixels.pixel(19, 15).r; };
        QSettings().setValue(QStringLiteral("filter/displaceX"), 10);
        QSettings().setValue(QStringLiteral("filter/displaceY"), 0);
        const auto run = [&] { w.command(QStringLiteral("filter.distort.displace"))->trigger(); };
        // Les réglages précèdent le choix du fichier. Annuler à l'une ou l'autre étape ne touche à rien.
        bool fileShown = false;
        const auto choose = [&](bool confirm, bool useFile) {
            QTimer::singleShot(30, &w, [&, confirm, useFile] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                QCOMPARE(dlg->windowTitle(), QStringLiteral("Dispersion"));
                auto* source = dlg->findChild<QComboBox*>("displaceSource");
                auto* preview = dlg->findChild<QCheckBox*>("preview");
                QVERIFY(source && preview);
                QCOMPARE(source->currentIndex(), 0);
                QVERIFY(!preview->isEnabled());
                if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
                    dlg->grab().save(dir + QStringLiteral("/dispersion.png"));
                if (!confirm) return;
                dlg->accept();
                QTimer::singleShot(30, &w, [&, useFile] {
                    auto* file = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                    QVERIFY(file);
                    QTimer::singleShot(3000, file, &QDialog::reject);
                    fileShown = true;
                    QCOMPARE(s->history().index(), before);
                    if (!useFile) return file->reject();
                    auto* field = file->findChild<QLineEdit*>("fileNameEdit");
                    QVERIFY(field);
                    field->setText(path);
                    QMetaObject::invokeMethod(file, "accept", Qt::QueuedConnection);
                });
            });
            run();
        };
        choose(false, false);
        QVERIFY(!fileShown);
        choose(true, false);
        QVERIFY(fileShown);
        QCOMPARE(s->history().index(), before);
        QCOMPARE(value(), 0);
        QVERIFY(!w.command(QStringLiteral("filter.lastFilter"))->isEnabled());
        fileShown = false;
        choose(true, true);
        QVERIFY(fileShown);
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(value(), 255);
        s->undo();
        // L'aperçu d'un document ouvert est réversible. Revenir au fichier efface le déplacement.
        QTimer::singleShot(30, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            auto* source = dlg->findChild<QComboBox*>("displaceSource");
            auto* preview = dlg->findChild<QCheckBox*>("preview");
            QVERIFY(source && preview);
            const int index = source->findText(map->title());
            QVERIFY(index > 0);
            source->setCurrentIndex(index);
            QTRY_VERIFY(preview->isEnabled());
            QTRY_COMPARE(value(), 255);
            preview->click();
            QTRY_COMPARE(value(), 0);
            preview->click();
            QTRY_COMPARE(value(), 255);
            source->setCurrentIndex(0);
            QTRY_COMPARE(value(), 0);
            QCOMPARE(s->history().index(), before);
            source->setCurrentIndex(index);
            dlg->accept(); // validation avant le rafraîchissement différé
        });
        run();
        QCOMPARE(value(), 255);
        QCOMPARE(s->history().index(), before + 1);
        s->undo();
        map->doc().layer(0).pixels.fillRect({0, 0, 8, 8}, {128, 128, 128, 255});
        w.command(QStringLiteral("filter.lastFilter"))->trigger();
        QCOMPARE(value(), 255); // le dernier filtre a gardé sa carte
    }

    // La boîte en 8, 16 et 32 bits, le lien suivi, changé, figé et retrouvé ; annuler, refaire, fichier
    void displaceFromLayer()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        const QString below = QStringLiteral("Ce qui se trouve sous le calque"), named = QStringLiteral("Calque « Carte »"), frozen = QStringLiteral("Carte figée du dernier calque");
        using Source = img::DisplaceLink::Source;
        for (const int bits : {8, 16, 32}) {
            MainWindow w;
            w.resize(1200, 800);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            DisplaceScene scene = displaceScene(w, 160, 60, false);
            Session* s = scene.s;
            if (bits != 8) w.command(QStringLiteral("image.mode.bits%1").arg(bits))->trigger();
            s->setActiveLayer(scene.indexOf(scene.object));
            w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
            scene.object = s->doc().activeLayer()->uid;
            // À 50 % : (148 − 128) / 2 en 8 bits, un peu plus en 16, et en lumière linéaire le même gris est sous la moitié
            const int moved = bits == 32 ? 86 : 50, back = bits == 32 ? 105 : 70; // la carte à 108 décale de l'autre côté
            const auto near = [](int a, int b) { return std::abs(a - b) <= 1; };
            QAction* const command = w.command(QStringLiteral("filter.distort.displace"));
            const QImage plain = s->render();
            const int start = s->history().index();
            bool opened = false;
            const auto choose = [&](bool accept) {
                inDisplace(w, &opened, [&, accept](QDialog* dlg, QComboBox* source, QDoubleSpinBox* x, QDoubleSpinBox* y) {
                    auto* fit = dlg->findChild<QRadioButton*>();
                    QCOMPARE(source->currentIndex(), 0);
                    QVERIFY(fit && fit->isEnabled());
                    QVERIFY(choiceAt(source, below) > 0 && choiceAt(source, QStringLiteral("Calque « Objet »")) < 0); // pas l'objet lui-même
                    x->setValue(50);
                    y->setValue(0);
                    source->setCurrentIndex(choiceAt(source, named));
                    QCOMPARE(source->currentText().trimmed(), named);
                    QVERIFY(!fit->isEnabled()); // posée sur la zone de travail
                    QTRY_VERIFY(near(scene.x(), moved)); // l'aperçu
                    if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) dlg->grab().save(dir + QStringLiteral("/dispersion-calque-%1.png").arg(bits));
                    if (accept) dlg->accept();
                });
                command->trigger();
            };
            choose(false);
            QVERIFY(opened);
            QCOMPARE(s->render(), plain);
            QCOMPARE(s->history().index(), start);
            choose(true);
            QVERIFY(opened);
            QCOMPARE(s->history().index(), start + 1);
            QVERIFY(near(scene.x(), moved));
            QVERIFY(scene.set().link && scene.set().link->source == Source::Layer && scene.set().link->layer == scene.map);
            const auto map = img::displacementMap(scene.set());
            QVERIFY(map && map->bits() == bits && map->w == 160 && map->h == 60);
            if (bits == 8) QCOMPARE(int(map->planes[0][0]), 148);
            if (bits == 16) QCOMPARE(int(map->words[0][0]), 148 * 257);
            if (bits == 32) QVERIFY(std::abs(map->floats[0][0] - img::srgbToLinear(148 / 255.f)) < 1e-4f);
            const QImage first = s->render();

            // La carte change : l'objet suit dans le même état ; annuler et rétablir rendent les deux
            scene.paint(108);
            QCOMPARE(s->history().index(), start + 2);
            QVERIFY(near(scene.x(), back));
            const QImage second = s->render();
            s->undo();
            QCOMPARE(s->render(), first);
            s->redo();
            QCOMPARE(s->render(), second);
            s->undo();
            QVERIFY(near(scene.x(), moved));

            // Rouverte : le calque suivi est choisi. Rechoisir le même ne fait pas d'autre carte ; puis le dessous
            const int index = scene.indexOf(scene.object);
            inDisplace(w, &opened, [&](QDialog* dlg, QComboBox* source, QDoubleSpinBox* x, QDoubleSpinBox*) {
                QCOMPARE(source->currentText().trimmed(), named);
                QVERIFY(choiceAt(source, frozen) < 0 && choiceAt(source, QStringLiteral("Carte incorporée")) < 0);
                QCOMPARE(x->value(), 50.);
                source->setCurrentIndex(choiceAt(source, below));
                QTRY_COMPARE(scene.x(), 60); // rien de visible dessous : aucun décalage
                source->setCurrentIndex(choiceAt(source, named));
                QTRY_VERIFY(near(scene.x(), moved));
                source->setCurrentIndex(choiceAt(source, below));
                dlg->accept(); // avant le rafraîchissement différé
            });
            w.editSmartFilter(index, 0);
            QVERIFY(opened);
            QCOMPARE(scene.set().link->source, Source::Below);
            QCOMPARE(scene.x(), 60);
            s->setLayerVisible(scene.indexOf(scene.map), true); // montré, le calque entre dans ce qui est dessous
            QVERIFY(near(scene.x(), moved));
            s->undo();
            QCOMPARE(scene.x(), 60);
            s->undo();
            QCOMPARE(scene.set().link->source, Source::Layer);
            QCOMPARE(s->render(), first);

            // Calque supprimé : la carte reste, et la boîte le dit. Rétabli, il est de nouveau suivi
            s->setActiveLayer(scene.indexOf(scene.map));
            w.command(QStringLiteral("layer.delete"))->trigger();
            QCOMPARE(scene.indexOf(scene.map), -1);
            QCOMPARE(s->render(), first);
            s->setActiveLayer(scene.indexOf(scene.object));
            inDisplace(w, &opened, [&](QDialog* dlg, QComboBox* source, QDoubleSpinBox* x, QDoubleSpinBox*) {
                QCOMPARE(source->currentIndex(), 0);
                QCOMPARE(source->currentText(), frozen);
                QVERIFY(!dlg->findChild<QRadioButton*>()->isEnabled());
                x->setValue(100);
                dlg->accept();
            });
            w.editSmartFilter(scene.indexOf(scene.object), 0);
            QVERIFY(opened);
            QVERIFY(near(scene.x(), bits == 32 ? 112 : bits == 16 ? 39 : 40));
            s->undo();
            QCOMPARE(s->render(), first);
            s->undo();
            QVERIFY(scene.indexOf(scene.map) >= 0);
            QCOMPARE(s->render(), first);
            scene.paint(108);
            QCOMPARE(s->render(), second);

            // Enregistré et relu, le lien vit encore
            QTemporaryDir dir;
            const QString path = dir.filePath(QStringLiteral("lien.imagine"));
            QVERIFY(w.writeFile(w.currentCanvas(), path));
            s->markSaved(QString()); // sinon son onglet reviendrait
            QVERIFY(w.openFile(path));
            DisplaceScene again{w.currentSession()};
            QVERIFY(again.s != s);
            QCOMPARE(again.s->render(), second);
            again.map = again.s->doc().layer(scene.indexOf(scene.map)).uid;
            again.object = again.s->doc().layer(scene.indexOf(scene.object)).uid;
            again.paint(148);
            QCOMPARE(again.s->render(), first);
        }
    }

    // Un objet ne peut pas dépendre de lui-même : ces choix sont grisés, avec la raison
    void displaceCycles()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const DisplaceScene scene = displaceScene(w);
        Session* s = scene.s;
        // « Second », un objet dynamique au-dessus de tout, qui suit « Objet »
        s->editLayers([](img::Document& d) {
            const int i = d.addLayer("Second");
            d.layer(i).pixels.fillRect({10, 5, 20, 20}, {0, 0, 255, 255});
            return true;
        }, QStringLiteral("Second"));
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        const int second = s->doc().active();
        bool opened = false;
        const auto pick = [&](const QString& name) {
            inDisplace(w, &opened, [&, name](QDialog* dlg, QComboBox* source, QDoubleSpinBox*, QDoubleSpinBox*) {
                const int i = choiceAt(source, name);
                QVERIFY(i > 0 && choiceEnabled(source, i));
                source->setCurrentIndex(i);
                dlg->accept();
            });
            w.command(QStringLiteral("filter.distort.displace"))->trigger();
        };
        pick(QStringLiteral("Calque « Objet »"));
        QVERIFY(opened && s->doc().layer(second).smart->filters.at(0).displacement->link->layer == scene.object);
        // « Objet » dans un groupe avec « Second » par-dessus
        s->setActiveLayer(scene.indexOf(scene.object));
        const auto dialog = [&](std::function<void(QComboBox*)> check) {
            inDisplace(w, &opened, [&, check](QDialog*, QComboBox* source, QDoubleSpinBox*, QDoubleSpinBox*) { check(source); });
            w.command(QStringLiteral("filter.distort.displace"))->trigger();
            QVERIFY(opened);
        };
        dialog([&](QComboBox* source) {
            const int i = choiceAt(source, QStringLiteral("Calque « Second »"));
            QVERIFY(i > 0 && !choiceEnabled(source, i));
            QCOMPARE(source->itemData(i, Qt::ToolTipRole).toString(), QStringLiteral("Cette carte dépend déjà de « Objet » : il dépendrait de lui-même."));
            QVERIFY(choiceEnabled(source, choiceAt(source, QStringLiteral("Calque « Carte »"))));
            QVERIFY(choiceEnabled(source, choiceAt(source, QStringLiteral("Ce qui se trouve sous le calque"))));
        });
        w.command(QStringLiteral("layer.groupLayers"))->trigger();
        int group = -1;
        for (int i = 0; i < s->doc().layerCount(); ++i)
            if (s->doc().layer(i).group) group = i;
        QVERIFY(group >= 0);
        const QString name = QStringLiteral("Groupe « %1 »").arg(QString::fromStdString(s->doc().layer(group).name));
        s->setActiveLayer(scene.indexOf(scene.object));
        dialog([&](QComboBox* source) {
            const int i = choiceAt(source, name);
            QVERIFY(i > 0 && !choiceEnabled(source, i));
            QCOMPARE(source->itemData(i, Qt::ToolTipRole).toString(), QStringLiteral("Ce groupe contient « Objet » : il ne peut pas être sa carte de déplacement."));
        });
        // Un calque de pixels lit sa carte une fois : rien à refuser, lui-même compris
        s->setActiveLayer(scene.indexOf(scene.map));
        const bool shown = s->doc().activeLayer()->visible;
        s->doc().activeLayer()->visible = true; // masqué, il n'ouvrirait aucun filtre (PhotoCraft #27088)
        emit s->layersChanged();
        dialog([&](QComboBox* source) {
            for (int i = 0; i < source->count(); ++i) QVERIFY2(choiceEnabled(source, i), qPrintable(source->itemText(i)));
            QVERIFY(choiceAt(source, QStringLiteral("Calque « Carte »")) > 0);
        });
        s->doc().activeLayer()->visible = shown;
        emit s->layersChanged();
        // Le groupe comme carte d'un troisième objet : là où le rouge de « Objet » est posé (de 60 à 90), il lit 51 pixels à gauche.
        // L'œil d'un calque du groupe compte
        s->setActiveLayer(s->doc().layerCount() - 1);
        s->editLayers([](img::Document& d) {
            const int i = d.addLayer("Tiers");
            d.layer(i).pixels.fillRect({20, 20, 30, 20}, {0, 255, 0, 255});
            return true;
        }, QStringLiteral("Tiers"));
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        const int third = s->doc().active();
        const auto right = [&] { return img::contentBounds(s->doc().layer(third)).right(); };
        QCOMPARE(right(), 50);
        inDisplace(w, &opened, [&](QDialog* dlg, QComboBox* source, QDoubleSpinBox* x, QDoubleSpinBox* y) {
            const int i = choiceAt(source, name);
            QVERIFY(i > 0 && choiceEnabled(source, i));
            source->setCurrentIndex(i);
            x->setValue(-40);
            y->setValue(0);
            dlg->accept();
        });
        w.command(QStringLiteral("filter.distort.displace"))->trigger();
        QVERIFY(opened);
        QCOMPARE(right(), 90);
        s->setLayerVisible(scene.indexOf(scene.object), false);
        QCOMPARE(right(), 50);
        s->undo();
        QCOMPARE(right(), 90);
    }

    // Sur des pixels, la carte est lue une fois ; Dernier filtre la relit dans le document
    void displaceLayerAgain()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const DisplaceScene scene = displaceScene(w, 160, 60, false);
        Session* s = scene.s;
        QAction* const last = w.command(QStringLiteral("filter.lastFilter"));
        bool opened = false;
        inDisplace(w, &opened, [&](QDialog* dlg, QComboBox* source, QDoubleSpinBox* x, QDoubleSpinBox* y) {
            source->setCurrentIndex(choiceAt(source, QStringLiteral("Calque « Carte »")));
            x->setValue(50);
            y->setValue(0);
            dlg->accept();
        });
        w.command(QStringLiteral("filter.distort.displace"))->trigger();
        QVERIFY(opened);
        QCOMPARE(scene.x(), 50);
        scene.paint(108);
        QCOMPARE(scene.x(), 50); // les pixels ne suivent plus rien
        last->trigger();
        QCOMPARE(scene.x(), 60); // la carte d'aujourd'hui décale de l'autre côté
        // Sur un objet dynamique, il garde le lien
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        const DisplaceScene smart{s, scene.map, s->doc().activeLayer()->uid};
        last->trigger();
        QCOMPARE(smart.x(), 70);
        QVERIFY(smart.set().link && smart.set().link->source == img::DisplaceLink::Source::Layer && smart.set().link->layer == scene.map);
        smart.paint(148);
        QCOMPARE(smart.x(), 50);
        // Dans un autre document, où ce calque n'est pas : la carte lue par la boîte (148), figée
        const DisplaceScene other = displaceScene(w);
        QVERIFY(other.s != s);
        last->trigger();
        QCOMPARE(other.x(), 50);
        QCOMPARE(other.set().link->source, img::DisplaceLink::Source::Frozen);
        other.paint(108);
        other.paint(200);
        QCOMPARE(other.x(), 50);
    }

    // Une action retrouve le calque par son nom et ceux de ses groupes, pas par son rang ; absent, elle le dit et s'arrête
    void displaceLayerAction()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Objet"}, img::Action{.name = "Filtre"}}}});
        const auto record = [&](int action, const QString& command) {
            panel->select({0, action, -1});
            panel->startRecording();
            bool opened = false;
            inDisplace(w, &opened, [&](QDialog* dlg, QComboBox* source, QDoubleSpinBox* x, QDoubleSpinBox* y) {
                source->setCurrentIndex(choiceAt(source, QStringLiteral("Calque « Carte »")));
                x->setValue(50);
                y->setValue(0);
                dlg->accept();
            });
            w.command(command)->trigger();
            panel->stop();
            QVERIFY(opened);
            QCOMPARE(panel->sets()[0].actions[size_t(action)].steps.size(), size_t(1));
            const auto& values = panel->sets()[0].actions[size_t(action)].steps[0].values;
            QVERIFY(std::ranges::any_of(values, [](const std::string& v) { return v.ends_with("\nlayer:Carte"); }));
        };
        const DisplaceScene scene = displaceScene(w);
        record(0, QStringLiteral("filter.distort.displace"));
        QCOMPARE(scene.x(), 50);
        record(1, QStringLiteral("layer.newFilterLayer.distort.displace"));
        QVERIFY(scene.s->doc().activeLayer()->filterLayer);
        // Ailleurs, d'autres calques et un document ouvert de plus changent les rangs ; un « Carte » d'un groupe n'est pas le bon
        w.newDocument(20, 20, true);
        const DisplaceScene other = displaceScene(w);
        other.s->editLayers([&](img::Document& d) {
            const int decoy = d.addLayer("Carte");
            d.layer(decoy).pixels.fillRect(d.bounds(), {30, 30, 30, 255});
            d.layer(decoy).visible = false;
            return true;
        }, QStringLiteral("Leurre"));
        w.command(QStringLiteral("layer.groupLayers"))->trigger();
        other.s->setActiveLayer(other.indexOf(other.object));
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(other.x(), 50);
        QCOMPARE(other.set().link->layer, other.map);
        QVERIFY(panel->playAction(0, 1));
        const auto filter = other.s->doc().activeLayer()->filterLayer;
        QVERIFY(filter && filter->kind == img::FilterLayer::Kind::Displace && filter->displacement && filter->displacement->link->layer == other.map);
        other.s->undo();
        // Sans ce calque
        other.s->editLayers([&](img::Document& d) {
            d.layer(other.indexOf(other.map)).name = "Renommé";
            return true;
        }, QStringLiteral("Nom"));
        for (const int action : {0, 1}) {
            other.s->setActiveLayer(other.indexOf(other.object));
            const int before = other.s->history().index();
            const QImage shown = other.s->render();
            QString said;
            expectBox(w, &said);
            panel->playAction(0, action);
            QCOMPARE(said, QStringLiteral("Le calque « Carte » de la carte de déplacement est introuvable dans ce document."));
            QCOMPARE(other.s->history().index(), before);
            QCOMPARE(other.s->render(), shown);
        }
    }

    // Un grand document refait l'objet dans un autre fil, dans le même état d'historique
    void lateDisplaceLinks()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        QTemporaryDir dir;
        auto w = std::make_unique<MainWindow>();
        w->resize(1200, 800);
        w->show();
        QVERIFY(QTest::qWaitForWindowExposed(w.get()));
        const auto linked = [&](int side) {
            const DisplaceScene scene = displaceScene(*w, side, side);
            bool opened = false;
            inDisplace(*w, &opened, [](QDialog* dlg, QComboBox* source, QDoubleSpinBox* x, QDoubleSpinBox* y) {
                source->setCurrentIndex(choiceAt(source, QStringLiteral("Calque « Carte »")));
                x->setValue(50);
                y->setValue(0);
                dlg->accept();
            });
            w->command(QStringLiteral("filter.distort.displace"))->trigger();
            scene.s->finishLate();
            return scene;
        };
        const DisplaceScene scene = linked(1100);
        Session* s = scene.s;
        QCOMPARE(scene.x(), 50);
        const int start = s->history().index();
        scene.paint(108);
        QVERIFY(s->isLate());
        QCOMPARE(scene.x(), 50); // en attendant, l'image d'avant
        QCOMPARE(s->history().index(), start + 1);
        QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
        QCOMPARE(scene.x(), 70);
        QCOMPARE(s->history().index(), start + 1);
        QVERIFY(img::staleDisplaceLinks(s->doc()).empty());
        s->undo();
        QVERIFY(!s->isLate());
        QCOMPARE(scene.x(), 50);
        s->redo();
        QVERIFY(!s->isLate()); // déjà dans cet état : rien à refaire
        QCOMPARE(scene.x(), 70);
        // Une autre modification pendant le calcul : chaque état garde la sienne
        scene.paint(128);
        QVERIFY(s->isLate());
        scene.paint(168);
        QVERIFY(s->isLate());
        s->finishLate();
        QCOMPARE(scene.x(), 40);
        s->undo();
        QCOMPARE(scene.x(), 60);
        s->undo();
        QCOMPARE(scene.x(), 70);
        // Annuler et rétablir pendant le calcul
        scene.paint(148);
        QVERIFY(s->isLate());
        s->undo();
        QVERIFY(!s->isLate());
        QCOMPARE(scene.x(), 70);
        s->redo();
        QCOMPARE(scene.x(), 50);
        // L'objet déplacé et la source supprimée pendant le calcul
        scene.paint(108);
        QVERIFY(s->isLate());
        s->setActiveLayer(scene.indexOf(scene.map));
        w->command(QStringLiteral("layer.delete"))->trigger();
        s->finishLate();
        QCOMPARE(scene.indexOf(scene.map), -1);
        QCOMPARE(scene.x(), 70);
        s->undo();
        QCOMPARE(scene.x(), 70);
        // Enregistré pendant le calcul : le fichier a la carte d'aujourd'hui
        scene.paint(148);
        QVERIFY(s->isLate());
        const QString path = dir.filePath(QStringLiteral("grand.imagine"));
        s->markSaved(path);
        w->command(QStringLiteral("file.save"))->trigger();
        QVERIFY(!s->isLate());
        const QByteArray bytes = readBytes(path);
        img::Document back(1, 1);
        std::string error;
        QVERIFY2(img::decodeDocument(reinterpret_cast<const uint8_t*>(bytes.constData()), size_t(bytes.size()), back, error), error.c_str());
        QCOMPARE(img::contentBounds(back.layer(scene.indexOf(scene.object))).x, 50);
        // Un petit document est refait sur place
        const DisplaceScene small = linked(200);
        small.paint(108);
        QVERIFY(!small.s->isLate());
        QCOMPARE(small.x(), 70);
        // Le document, puis la fenêtre, fermés pendant le calcul
        const DisplaceScene closed = linked(1100);
        QPointer<Session> gone = closed.s;
        closed.paint(108);
        QVERIFY(gone->isLate());
        gone->markSaved(dir.filePath(QStringLiteral("x.png")));
        QTimer::singleShot(0, w.get(), [] {
            for (QWidget* top : QApplication::topLevelWidgets())
                if (auto* box = qobject_cast<QMessageBox*>(top); box && box->isVisible())
                    if (auto* no = box->button(QMessageBox::Discard)) no->click();
        });
        w->command(QStringLiteral("file.close"))->trigger();
        QTRY_VERIFY(!gone);
        const DisplaceScene lastOne = linked(1100);
        lastOne.paint(108);
        QVERIFY(lastOne.s->isLate());
        w.reset();
    }

    // Pendant un geste sur la source, la vue montre l'effet ; le document le reçoit au relâchement
    void liveDisplaceLinks_data()
    {
        QTest::addColumn<int>("bits");
        QTest::addColumn<int>("side");
        for (const int bits : {8, 16, 32}) QTest::addRow("%d bits", bits) << bits << 1100;
        QTest::addRow("petit") << 8 << 300;
    }
    void liveDisplaceLinks()
    {
        QFETCH(int, bits);
        QFETCH(int, side);
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        QSettings().setValue(QStringLiteral("prefs/brushResultPreview"), false); // le prochain clic, sous la pointe, change l'image
        MainWindow w;
        w.resize(1400, 1000);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.command(QStringLiteral("view.snap"))->trigger();
        const LiveScene scene = liveScene(w, side, bits);
        Session* s = scene.s;
        CanvasWidget* canvas = scene.canvas;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto picture = [&] { return canvas->grab().toImage(); };
        const double unit = side / 1100.0;
        const auto stale = [&] { return !img::staleDisplaceLinks(s->doc()).empty(); };
        const int rest = scene.x();
        QVERIFY(rest != 100);
        img::Plane still = scene.layer();
        // Le geste en cours : l'image a changé, le document et l'historique non ; puis ce que le relâchement enregistre
        const auto follows = [&](int start) {
            const auto shown = [&] { return scene.shown().layer(scene.indexOf(scene.object)); };
            QTRY_VERIFY_WITH_TIMEOUT(s->showsLive() && !sameValues(shown(), still), 60000);
            QTRY_VERIFY_WITH_TIMEOUT(!s->computesLive(), 60000);
            QCOMPARE(s->history().index(), start);
            QVERIFY(scene.layer().pixels.revision() == still.pixels.revision() && scene.x() == rest);
            img::Document exact = s->doc();
            img::refreshDisplaceLinks(exact);
            QVERIFY(!sameValues(exact.layer(scene.indexOf(scene.object)), still));
            QVERIFY(std::abs(img::contentBounds(exact.layer(scene.indexOf(scene.object))).x - scene.shownX()) <= 2);
        };
        const auto kept = [&](int start) {
            QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
            QTRY_VERIFY(!s->showsLive() && !s->computesLive());
            QCOMPARE(s->history().index(), start + 1);
            QVERIFY(!stale());
            // Le même calcul, sur place, à partir de l'état d'avant
            img::Document exact = s->doc();
            img::Layer& l = exact.layer(scene.indexOf(scene.object));
            static_cast<img::Plane&>(l) = still;
            QVERIFY(img::editSmartFilters(l, exact.bounds(), [](img::SmartObject&) {}));
            QVERIFY(sameValues(l, scene.layer()));
            s->setActiveLayer(scene.indexOf(scene.map));
            const QImage after = picture();
            const int moved = scene.x();
            s->undo();
            QCOMPARE(scene.x(), rest);
            QVERIFY(sameValues(scene.layer(), still) && !stale());
            QTRY_VERIFY(!s->showsLive());
            s->redo();
            QCOMPARE(scene.x(), moved);
            s->setActiveLayer(scene.indexOf(scene.map));
            const auto active = s->doc().active();
            QCOMPARE(picture(), after);
            s->undo();
            s->setActiveLayer(active);
        };

        // Déplacer : à taille réelle, l'image du geste est celle du relâchement
        s->setActiveLayer(scene.indexOf(scene.map));
        w.setTool(Tool::Move);
        const QImage idle = picture();
        int start = s->history().index();
        const QPoint from = at(200 * unit, 300 * unit), to = at(760 * unit, 300 * unit);
        QTest::mousePress(canvas, Qt::LeftButton, {}, from);
        QTest::mouseMove(canvas, (from + to) / 2);
        QTest::mouseMove(canvas, to);
        follows(start);
        if (QTest::currentTestFailed()) return;
        // Enregistré pendant le geste, le document garde sa carte
        {
            const auto bytes = img::encodeDocument(s->doc());
            img::Document back(1, 1);
            std::string error;
            QVERIFY2(img::decodeDocument(bytes.data(), bytes.size(), back, error), error.c_str());
            QCOMPARE(img::contentBounds(back.layer(scene.indexOf(scene.object))).x, rest);
        }
        // La carte revient sous la souris : l'effet aussi, puis Échap
        QTest::mouseMove(canvas, from);
        QTRY_VERIFY_WITH_TIMEOUT(!s->computesLive() && scene.shownX() == rest, 60000);
        QTest::mouseMove(canvas, to);
        follows(start);
        if (QTest::currentTestFailed()) return;
        const QRect around(at(60 * unit, 460 * unit), at(240 * unit, 540 * unit)); // au-dessus du repère commenté du milieu
        const QImage shown = picture().copy(around);
        QVERIFY(shown != idle.copy(around));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
        if (bits == 8) QCOMPARE(picture().copy(around), shown);
        kept(start);
        if (QTest::currentTestFailed()) return;
        QTRY_COMPARE(picture(), idle);

        // Peindre, effacer, retoucher dans la carte : le trait passe sous l'objet
        const QPoint a = at(130 * unit, 520 * unit), b = at(260 * unit, 560 * unit);
        for (const Tool tool : {Tool::Brush, Tool::Eraser, Tool::Burn}) {
            start = s->history().index();
            w.setTool(tool);
            w.tools().brush = startBrush(static_cast<float>(400 * unit), 1);
            w.tools().foreground = QColor(20, 128, 0);
            QTest::mousePress(canvas, Qt::LeftButton, {}, a);
            for (int k = 1; k <= 4; ++k) QTest::mouseMove(canvas, a + (b - a) * k / 4);
            follows(start);
            if (QTest::currentTestFailed()) return;
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, b);
            kept(start);
            if (QTest::currentTestFailed()) return;
        }

        // Transformer, abandonné par Échap puis validé
        for (const bool valid : {false, true}) {
            start = s->history().index();
            s->setActiveLayer(scene.indexOf(scene.map));
            w.setTool(Tool::Move);
            QVERIFY(canvas->beginTransform());
            w.tools().transform.x += 700 * unit;
            emit canvas->transformChanged();
            follows(start);
            if (QTest::currentTestFailed()) return;
            if (valid) {
                QVERIFY(canvas->commitTransform());
                kept(start);
                if (QTest::currentTestFailed()) return;
            } else {
                QTest::keyClick(canvas, Qt::Key_Escape);
                QVERIFY(!canvas->isTransforming());
                QTRY_VERIFY(!s->showsLive() && !s->computesLive());
                QCOMPARE(s->history().index(), start);
                QVERIFY(!stale() && sameValues(scene.layer(), still));
            }
        }

        // L'opacité par le curseur
        start = s->history().index();
        s->setSelectedOpacity(0);
        follows(start);
        if (QTest::currentTestFailed()) return;
        s->commitLayerOpacity();
        kept(start);
        if (QTest::currentTestFailed()) return;

        // Ses pixels sélectionnés
        s->selectMask(img::Mask::rect(side, side, {0, 0, side / 2, side}), QStringLiteral("Sélection"));
        start = s->history().index();
        s->setActiveLayer(scene.indexOf(scene.map));
        w.setTool(Tool::Move);
        QTest::mousePress(canvas, Qt::LeftButton, {}, from);
        QTest::mouseMove(canvas, (from + to) / 2);
        QTest::mouseMove(canvas, to);
        follows(start);
        if (QTest::currentTestFailed()) return;
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        kept(start);
        if (QTest::currentTestFailed()) return;
        s->deselect();

        // Son masque
        start = s->history().index();
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        QTRY_VERIFY(!s->isLate());
        still = scene.layer(); // les mêmes pixels, refaits avec le masque
        start = s->history().index();
        s->setEditingMask(true);
        w.tools().foreground = Qt::black;
        w.setTool(Tool::Brush);
        QTest::mousePress(canvas, Qt::LeftButton, {}, a);
        QTest::mouseMove(canvas, b);
        follows(start);
        if (QTest::currentTestFailed()) return;
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, b);
        kept(start);
        if (QTest::currentTestFailed()) return;
    }

    // Les autres liens, et ce qui interrompt le calcul
    void liveDisplaceCases()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        using Source = img::DisplaceLink::Source;
        auto w = std::make_unique<MainWindow>();
        w->resize(1400, 1000);
        w->show();
        QVERIFY(QTest::qWaitForWindowExposed(w.get()));
        const auto settled = [](Session* s) { return s->showsLive() && !s->computesLive(); };
        const auto boundsOf = [](const img::Document& d, uint64_t uid) { return img::contentBounds(d.layer(img::layerIndex(d, uid))); };
        const auto moveMap = [](const LiveScene& scene, int dx) { // la moitié d'un geste de l'outil Déplacement
            scene.s->setActiveLayer(scene.indexOf(scene.map));
            scene.s->moveActiveLayerBy(dx, 0);
        };
        const auto exactly = [](Session* s) {
            img::Document exact = s->doc();
            img::refreshDisplaceLinks(exact);
            return exact;
        };
        {
            // Une chaîne : l'objet déplacé fait lui-même la carte d'un autre
            LiveScene scene = liveScene(*w, 1100);
            Session* s = scene.s;
            uint64_t last = 0;
            s->editLayers([&](img::Document& d) {
                const int i = d.addLayer("Dernier");
                d.layer(i).pixels.fillRect({150, 520, 100, 40}, {0, 0, 255, 255});
                d.setActive(i);
                last = d.layer(i).uid;
                return img::convertToSmartObject(d);
            }, QStringLiteral("Dernier"));
            last = s->doc().activeLayer()->uid;
            followLayer(s, last, Source::Layer, scene.object);
            const img::Plane was = s->doc().layer(scene.indexOf(last));
            const int start = s->history().index();
            moveMap(scene, 600);
            QTRY_VERIFY_WITH_TIMEOUT(settled(s), 60000);
            const img::Document exact = exactly(s), shown = s->shownDocument();
            QVERIFY(!sameValues(exact.layer(scene.indexOf(last)), was));
            QVERIFY(sameValues(exact.layer(scene.indexOf(last)), shown.layer(scene.indexOf(last))));
            QVERIFY(sameValues(exact.layer(scene.indexOf(scene.object)), shown.layer(scene.indexOf(scene.object))));
            s->commit(QStringLiteral("Déplacement"));
            QTRY_VERIFY_WITH_TIMEOUT(!s->isLate() && !s->showsLive(), 60000);
            QCOMPARE(s->history().index(), start + 1);
            QVERIFY(sameValues(s->doc().layer(scene.indexOf(last)), exact.layer(scene.indexOf(last))));

            // La source supprimée : la dernière carte reste, plus rien à suivre
            s->setActiveLayer(scene.indexOf(scene.map));
            w->command(QStringLiteral("layer.delete"))->trigger();
            s->finishLate();
            const int kept = scene.x();
            s->setActiveLayer(scene.indexOf(last));
            s->moveActiveLayerBy(5, 0);
            QCoreApplication::processEvents();
            s->commit(QStringLiteral("Déplacement"));
            QTRY_VERIFY_WITH_TIMEOUT(!s->isLate() && !s->showsLive(), 60000);
            QCOMPARE(scene.x(), kept);
        }
        {
            // Ce qui se trouve sous le calque, un groupe entier, puis le même geste annulé
            LiveScene scene = liveScene(*w, 1100);
            Session* s = scene.s;
            s->editLayers([&](img::Document& d) {
                return img::editSmartFilters(d.layer(scene.indexOf(scene.object)), d.bounds(), [](img::SmartObject& sm) { sm.filters.clear(); });
            }, QStringLiteral("Sans filtre"));
            s->setActiveLayer(scene.indexOf(scene.map));
            w->command(QStringLiteral("layer.groupLayers"))->trigger();
            const uint64_t group = s->doc().activeLayer()->uid;
            QVERIFY(s->doc().activeLayer()->group);
            for (const bool below : {true, false}) {
                followLayer(s, scene.object, below ? Source::Below : Source::Layer, below ? 0 : group);
                const int rest = scene.x(), start = s->history().index();
                s->setActiveLayer(scene.indexOf(group));
                s->moveActiveLayerBy(600, 0);
                QTRY_VERIFY_WITH_TIMEOUT(settled(s), 60000);
                QVERIFY(scene.shownX() != rest);
                QCOMPARE(scene.x(), rest);
                QCOMPARE(scene.shownX(), boundsOf(exactly(s), scene.object).x);
                s->commit(QStringLiteral("Déplacement"));
                QTRY_VERIFY_WITH_TIMEOUT(!s->isLate() && !s->showsLive(), 60000);
                s->undo();
                QCOMPARE(scene.x(), rest);
                QCOMPARE(s->history().index(), start);
                // Le groupe transformé, par la boîte
                s->setActiveLayer(scene.indexOf(group));
                w->setTool(Tool::Move);
                QVERIFY(scene.canvas->beginTransform());
                w->tools().transform.x += 600;
                emit scene.canvas->transformChanged();
                QTRY_VERIFY_WITH_TIMEOUT(settled(s), 60000);
                QVERIFY(scene.shownX() != rest);
                QVERIFY(scene.canvas->commitTransform());
                QTRY_VERIFY_WITH_TIMEOUT(!s->isLate() && !s->showsLive(), 60000);
                QCOMPARE(s->history().index(), start + 1);
                QVERIFY(scene.x() != rest);
                s->undo();
                QCOMPARE(scene.x(), rest);
                s->undo(); // la Dispersion
                s->finishLate();
            }
        }
        {
            // Un calque de filtre, dont la vue se recompose à part
            LiveScene scene = liveScene(*w, 1100);
            Session* s = scene.s;
            uint64_t filter = 0;
            s->editLayers([&](img::Document& d) {
                img::FilterLayer f{img::FilterLayer::Kind::Displace, {50, 0}};
                f.displacement = std::make_shared<const img::Displacement>(img::Displacement{nullptr, 50, 0, true, false, img::displaceLink(d, d.layerCount(), Source::Layer, scene.map)});
                filter = d.layer(d.addLayer("Dispersion", std::make_shared<const img::FilterLayer>(f))).uid;
                return true;
            }, QStringLiteral("Calque de filtre"));
            s->finishLate();
            QVERIFY(img::staleDisplaceLinks(s->doc()).empty());
            const auto layer = s->doc().layer(scene.indexOf(filter)).filterLayer;
            s->setActiveLayer(scene.indexOf(scene.map)); // celui qu'annuler rendra
            const QImage idle = scene.canvas->grab().toImage();
            moveMap(scene, 600);
            QTRY_VERIFY_WITH_TIMEOUT(settled(s), 60000);
            QVERIFY(s->doc().layer(scene.indexOf(filter)).filterLayer == layer);
            QVERIFY(s->shownDocument().layer(scene.indexOf(filter)).filterLayer != layer);
            QTRY_VERIFY_WITH_TIMEOUT(!scene.canvas->pictureLate(), 60000);
            const QImage during = scene.canvas->grab().toImage();
            QVERIFY(during != idle);
            s->commit(QStringLiteral("Déplacement"));
            QTRY_VERIFY_WITH_TIMEOUT(!s->isLate() && !s->showsLive(), 60000);
            QTRY_COMPARE_WITH_TIMEOUT(scene.canvas->grab().toImage(), during, 60000);
            s->undo();
            QTRY_COMPARE_WITH_TIMEOUT(scene.canvas->grab().toImage(), idle, 60000);
        }
        // Un autre document pendant le calcul, puis le retour
        LiveScene scene = liveScene(*w, 1100);
        const int rest = scene.x();
        moveMap(scene, 600);
        QTRY_VERIFY(scene.s->computesLive());
        CanvasWidget* other = w->newDocument(200, 200, false);
        QTRY_VERIFY_WITH_TIMEOUT(!scene.s->computesLive(), 60000);
        QVERIFY(!other->session()->showsLive());
        QCOMPARE(scene.x(), rest);
        scene.s->commit(QStringLiteral("Déplacement"));
        QTRY_VERIFY_WITH_TIMEOUT(!scene.s->isLate() && !scene.s->showsLive(), 60000);
        QVERIFY(scene.x() != rest);
        // Annuler, puis fermer le document et la fenêtre pendant le calcul
        LiveScene closed = liveScene(*w, 1100);
        const int before = closed.x();
        moveMap(closed, 600);
        QTRY_VERIFY(closed.s->computesLive());
        closed.s->commit(QStringLiteral("Déplacement"));
        closed.s->undo();
        QCOMPARE(closed.x(), before);
        QVERIFY(!closed.s->showsLive() && !closed.s->isLate());
        moveMap(closed, 600);
        QTRY_VERIFY(closed.s->computesLive());
        QPointer<Session> gone = closed.s;
        closed.s->markSaved(QStringLiteral("x.png"));
        w->command(QStringLiteral("file.close"))->trigger();
        QTRY_VERIFY(!gone);
        const LiveScene lastOne = liveScene(*w, 1100);
        moveMap(lastOne, 600);
        QTRY_VERIFY(lastOne.s->computesLive());
        w.reset();
    }

    // Calque de filtre Dispersion : le dessous comme carte, puis un calque du document
    void displaceFilterLayer()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        const QString below = QStringLiteral("Ce qui se trouve sous le calque"), named = QStringLiteral("Calque « Carte »");
        for (const int bits : {8, 16, 32}) {
            MainWindow w;
            w.resize(1200, 800);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            DisplaceScene scene = displaceScene(w, 160, 60, false);
            Session* s = scene.s;
            if (bits != 8) {
                w.command(QStringLiteral("image.mode.bits%1").arg(bits))->trigger();
                s->setActiveLayer(scene.indexOf(scene.object));
            }
            const auto& d = s->doc();
            // Le premier pixel rouge de la rangée 30 dans l'image composée
            const auto left = [&] {
                const QImage shown = s->render();
                for (int x = 0; x < shown.width(); ++x)
                    if (shown.pixelColor(x, 30).alpha() > 127) return x;
                return -1;
            };
            const auto near = [](int a, int b) { return std::abs(a - b) <= 1; };
            const int moved = bits == 32 ? 86 : 50, back = bits == 32 ? 105 : 70;
            QCOMPARE(left(), 60);
            const QImage plain = s->render();
            QAction* const create = w.command(QStringLiteral("layer.newFilterLayer.distort.displace"));
            QVERIFY(create && create->isEnabled());
            QCOMPARE(create->text(), QStringLiteral("Calque Dispersion…"));
            const int start = s->history().index();
            bool opened = false;
            // Annulée : rien
            inDisplace(w, &opened, [&](QDialog*, QComboBox* source, QDoubleSpinBox* x, QDoubleSpinBox* y) {
                QCOMPARE(source->currentText(), below);
                x->setValue(20);
                y->setValue(0);
                QTRY_VERIFY(s->render() != plain);
            });
            create->trigger();
            QVERIFY(opened);
            QCOMPARE(d.layerCount(), 3);
            QCOMPARE(s->render(), plain);
            QCOMPARE(s->history().index(), start);
            // Le dessous est sa propre carte : le rouge (255) lit 127 × 20 % plus loin
            inDisplace(w, &opened, [&](QDialog* dlg, QComboBox*, QDoubleSpinBox* x, QDoubleSpinBox* y) {
                x->setValue(20);
                y->setValue(0);
                dlg->accept();
            });
            create->trigger();
            QCOMPARE(s->history().index(), start + 1);
            const int at = d.active();
            const auto filter = [&] { return *d.layer(at).filterLayer; };
            QVERIFY(filter().kind == img::FilterLayer::Kind::Displace && !filter().displacement);
            QCOMPARE(filter().params, (std::array<float, 3>{20, 0, 0}));
            QCOMPARE(left(), 60);
            QCOMPARE(s->render().pixelColor(63, 30).alpha(), 255);  // 25 pixels plus loin, encore du rouge
            QCOMPARE(s->render().pixelColor(67, 30).alpha(), 0);    // ici, le vide d'après
            // Modifié : le calque « Carte », même masqué
            const auto change = [&](const QString& from, const QString& to) {
                inDisplace(w, &opened, [&, from, to](QDialog* dlg, QComboBox* source, QDoubleSpinBox* x, QDoubleSpinBox*) {
                    QCOMPARE(source->currentText().trimmed(), from);
                    QVERIFY(choiceEnabled(source, choiceAt(source, to)));
                    source->setCurrentIndex(choiceAt(source, to));
                    x->setValue(50);
                    if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) dlg->grab().save(dir + QStringLiteral("/calque-dispersion.png"));
                    if (to == named) QTRY_VERIFY(near(left(), moved)); // l'aperçu
                    dlg->accept();
                });
                w.command(QStringLiteral("layer.layerContentOptions"))->trigger();
            };
            change(below, named);
            QVERIFY(opened);
            QCOMPARE(s->history().index(), start + 2);
            QVERIFY(filter().displacement && filter().displacement->link->layer == scene.map);
            QVERIFY(near(left(), moved));
            const QImage linked = s->render();
            // Le même réglage rechoisi ne fait pas d'état
            change(named, named);
            QCOMPARE(s->history().index(), start + 2);
            // La carte change : le calque de filtre suit, dans le même état
            scene.paint(108);
            QCOMPARE(s->history().index(), start + 3);
            QVERIFY(near(left(), back));
            const QImage followed = s->render();
            s->undo();
            QCOMPARE(s->render(), linked);
            s->redo();
            QCOMPARE(s->render(), followed);
            // Elle disparaît : la dernière reste ; rétablie, elle est suivie
            s->setActiveLayer(scene.indexOf(scene.map));
            w.command(QStringLiteral("layer.delete"))->trigger();
            QCOMPARE(s->render(), followed);
            s->setActiveLayer(d.layerCount() - 1);
            QVERIFY(d.activeLayer()->filterLayer);
            inDisplace(w, &opened, [&](QDialog*, QComboBox* source, QDoubleSpinBox*, QDoubleSpinBox*) {
                QCOMPARE(source->currentText(), QStringLiteral("Carte figée du dernier calque"));
            });
            w.command(QStringLiteral("layer.layerContentOptions"))->trigger();
            QVERIFY(opened);
            s->undo();
            scene.paint(148);
            QCOMPARE(s->render(), linked);
            // Relu, il montre la même image et suit encore
            QTemporaryDir dir;
            const QString path = dir.filePath(QStringLiteral("filtre.imagine"));
            QVERIFY(w.writeFile(w.currentCanvas(), path));
            const int map = scene.indexOf(scene.map);
            QVERIFY(w.openFile(path));
            const DisplaceScene again{w.currentSession(), w.currentSession()->doc().layer(map).uid, 0};
            QCOMPARE(again.s->render(), linked);
            again.paint(108);
            QCOMPARE(again.s->render(), followed);
        }
    }

    void customKernelFiles()
    {
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restoreDialogs = qScopeGuard([&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto input = directory.filePath(QStringLiteral("Entrée.ACF"));
        const auto output = directory.filePath(QStringLiteral("Copie"));
        const auto invalid = directory.filePath(QStringLiteral("Invalide.acf"));
        // Exemple indépendant du convertisseur : −999, +999, 2 au centre, échelle 2 et décalage −10.
        const QByteArray acf = QByteArray::fromHex("fc1903e7") + QByteArray(20, 0) + QByteArray::fromHex("0002") +
                               QByteArray(24, 0) + QByteArray::fromHex("0002fff6");
        const auto write = [](const QString& path, const QByteArray& bytes) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
        };
        QVERIFY(write(input, acf));
        QSettings prefs;
        prefs.beginGroup(QStringLiteral("filter"));
        QMap<QString, QVariant> restore;
        for (const auto& k : QStringList{"customKernel", "customScale", "customOffset"}) {
            restore[k] = prefs.value(k);
            prefs.remove(k);
        }
        const auto guard = qScopeGuard([&] {
            for (auto it = restore.begin(); it != restore.end(); ++it) {
                if (it.value().isValid()) prefs.setValue(it.key(), it.value());
                else prefs.remove(it.key());
            }
        });
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(32, 24, false)->session();
        s->doc().layer(0).pixels.fillRect(s->doc().bounds(), {100, 100, 100, 255});
        s->commit(QStringLiteral("Photo"));
        const auto pixel = [&] { return int(s->doc().layer(0).pixelAt(10, 10).r); };
        const int before = s->history().index();
        for (bool confirm : {false, true}) {
            bool opened = false;
            QTimer::singleShot(30, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                auto* load = dlg->findChild<QPushButton*>("loadKernel");
                auto* save = dlg->findChild<QPushButton*>("saveKernel");
                QVERIFY(load && save && load->isEnabled() && save->isEnabled());
                const auto value = [&](int i) {
                    auto* spin = dlg->findChild<QSpinBox*>(QStringLiteral("kernel%1").arg(i));
                    return spin ? spin->value() : -10000;
                };
                const auto choose = [&](QPushButton* command, const QString& path, bool bad = false) {
                    bool picked = false, warned = false;
                    QTimer timer;
                    connect(&timer, &QTimer::timeout, dlg, [&] {
                        auto* active = QApplication::activeModalWidget();
                        if (auto* warning = qobject_cast<QMessageBox*>(active)) {
                            warned = warning->text().contains(QStringLiteral("ACF"));
                            warning->accept();
                        } else if (auto* picker = qobject_cast<QFileDialog*>(active); picker && !picked) {
                            auto* name = picker->findChild<QLineEdit*>("fileNameEdit");
                            if (!name) return picker->reject();
                            picked = true;
                            QTimer::singleShot(3000, picker, &QDialog::reject);
                            name->setText(path);
                            QMetaObject::invokeMethod(picker, "accept", Qt::QueuedConnection);
                        }
                    });
                    timer.start(20);
                    command->click();
                    timer.stop();
                    QVERIFY(picked);
                    QCOMPARE(warned, bad);
                };
                QCOMPARE(value(12), 1);
                choose(load, input);
                QCOMPARE(value(0), -999);
                QCOMPARE(value(1), 999);
                QCOMPARE(value(12), 2);
                QCOMPARE(value(25), 2);
                QCOMPARE(value(26), -10);
                QTRY_COMPARE(pixel(), 90);
                if (!confirm) {
                    auto range = acf;
                    range[0] = 0;
                    range[50] = 0;
                    range[51] = 0; // échelle interdite
                    for (const auto& bytes : {acf.left(53), acf + 'x', range}) {
                        QVERIFY(write(invalid, bytes));
                        choose(load, invalid, true);
                        QCOMPARE(value(0), -999);
                        QCOMPARE(value(25), 2);
                        QCOMPARE(pixel(), 90);
                    }
                    choose(save, output);
                    QFile result(output + QStringLiteral(".acf"));
                    QVERIFY(result.open(QIODevice::ReadOnly));
                    QCOMPARE(result.readAll(), acf);
                }
                opened = true;
                if (confirm) dlg->accept();
            });
            w.command(QStringLiteral("filter.other.custom"))->trigger();
            QVERIFY(opened);
            QCOMPARE(s->history().index(), before + int(confirm));
            QCOMPARE(pixel(), confirm ? 90 : 100);
        }
        s->undo();
        QCOMPARE(pixel(), 100);
    }

    void advancedNoise()
    {
        img::DenoiseSpec preset;
        preset.advanced = preset.jpeg = true;
        preset.rgb[0] = {9, 20};
        preset.rgb[2] = {6, 40};
        const auto json = encodeDenoisePreset(preset);
        QVERIFY(decodeDenoisePreset(json) == preset);
        QVERIFY(!decodeDenoisePreset(json.left(json.size() / 2)));
        preset.rgb[2].strength = 11;
        QVERIFY(!decodeDenoisePreset(encodeDenoisePreset(preset)));
        const QStringList keys{"denoiseChannels", "denoiseStrength", "denoisePreserve", "denoiseColor", "denoiseSharpen", "denoiseJpeg"};
        QSettings prefs;
        prefs.beginGroup("filter");
        QMap<QString, QVariant> restore;
        for (const auto& k : keys) {
            restore[k] = prefs.value(k);
            prefs.remove(k);
        }
        const auto guard = qScopeGuard([&] {
            for (const auto& k : keys) {
                if (restore[k].isValid()) prefs.setValue(k, restore[k]);
                else prefs.remove(k);
            }
        });
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(60, 42, true)->session();
        auto& pixels = s->doc().layer(0).pixels;
        for (int x = 0; x < 60; ++x)
            pixels.fillRect({x, 0, 1, 42}, {uint8_t(x % 2 ? 132 : 124), 95, 140, 255});
        s->notifyPixels(s->docRect());
        s->commit("Bruit");
        const auto before = s->render();
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { dlg->accept(); });
            auto* advanced = dlg->findChild<QRadioButton*>("denoiseAdvanced");
            QVERIFY(advanced && advanced->isEnabled() && !advanced->isChecked());
            advanced->click();
            auto* amount = dlg->findChild<QSpinBox*>("denoiseAmount0");
            QVERIFY(amount && amount->isVisible());
            for (const auto name : {"denoiseStrength", "denoiseColor", "denoiseSharpen"})
                dlg->findChild<QDoubleSpinBox*>(name)->setValue(0);
            amount->setValue(10);
            dlg->findChild<QSpinBox*>("denoiseKeep0")->setValue(0);
            QTRY_VERIFY(s->render() != before);
            auto* view = dlg->findChild<QWidget*>("filterPane");
            QVERIFY(view && view->isVisible());
            const auto image = view->grab().toImage();
            QCOMPARE(image.pixelColor(qRound((image.width() - 60) / 2.) + 30, qRound((image.height() - 42) / 2.) + 21), s->render().pixelColor(30, 21));
            if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) dlg->grab().save(dir + "/bruit-avance.png");
            dlg->findChild<QCheckBox*>("preview")->setChecked(false);
            QTRY_COMPARE(s->render(), before);
        });
        QVERIFY(runReduceNoise(&w, s));
        const auto after = s->render();
        QVERIFY(after != before);
        QCOMPARE(after.pixelColor(30, 21).green(), 95);
        QCOMPARE(after.pixelColor(30, 21).blue(), 140);
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { dlg->reject(); });
            QVERIFY(dlg->findChild<QRadioButton*>("denoiseAdvanced")->isChecked());
            auto* amount = dlg->findChild<QSpinBox*>("denoiseAmount0");
            QCOMPARE(amount->value(), 10);
            amount->setValue(1);
        });
        QVERIFY(!runReduceNoise(&w, s));
        QCOMPARE(s->render(), after);
        s->undo();
        QCOMPARE(s->render(), before);
    }

    void waveScale()
    {
        QSettings prefs;
        const QString group = QStringLiteral("filter");
        prefs.beginGroup(group);
        QVariantMap original;
        for (const auto& k : prefs.childKeys())
            if (k.startsWith(QStringLiteral("wave"))) original.insert(k, prefs.value(k));
        const auto clear = [&] {
            for (const auto& k : prefs.childKeys())
                if (k.startsWith(QStringLiteral("wave"))) prefs.remove(k);
        };
        clear();
        setFilterSeedOverride(136);
        const auto restore = qScopeGuard([&] {
            clear();
            for (auto it = original.cbegin(); it != original.cend(); ++it) prefs.setValue(it.key(), it.value());
            setFilterSeedOverride(std::nullopt);
        });
        MainWindow w;
        auto* s = w.newDocument(128, 128, true)->session();
        auto& doc = s->doc();
        std::vector<uint8_t> grid(128 * 128 * 4, 255);
        for (int y = 0; y < 128; ++y)
            for (int x = 0; x < 128; ++x) {
                const int index = (y * 128 + x) * 4;
                grid[index] = uint8_t(2 * x);
                grid[index + 1] = uint8_t(2 * y);
            }
        doc.layer(0).pixels.writeRect({0, 0, 128, 128}, grid.data(), 128 * 4);
        s->pixelsChanged(QRect(0, 0, 128, 128));
        s->commit(QStringLiteral("Mire"));
        const auto source = doc.layer(0).pixels;
        const int steps = s->history().count();
        auto* command = w.command(QStringLiteral("filter.distort.wave"));
        for (int pass = 0; pass <= 1; ++pass) {
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                auto* h = dlg->findChild<QSpinBox*>("waveScaleH");
                auto* v = dlg->findChild<QSpinBox*>("waveScaleV");
                QVERIFY(h && h->isEnabled() && v && v->isEnabled());
                QCOMPARE(h->value(), pass ? 1 : 100);
                QCOMPARE(v->value(), pass ? 75 : 100);
                if (pass) {
                    h->setValue(50);
                    v->setValue(10);
                    return;
                }
                h->setValue(1);
                v->setValue(75);
                if (const auto dest = qEnvironmentVariable("IMAGINE_CAPTURES"); !dest.isEmpty())
                    dlg->grab().save(dest + QStringLiteral("/onde.png"));
                dlg->accept();
            });
            command->trigger();
        }
        QCOMPARE(prefs.value(QStringLiteral("waveScaleH")).toInt(), 1);
        QCOMPARE(prefs.value(QStringLiteral("waveScaleV")).toInt(), 75);
        QCOMPARE(s->history().count(), steps + 1);
        int deltaX = 0, deltaY = 0;
        for (int y = 35; y < 93; ++y)
            for (int x = 35; x < 93; ++x) {
                const auto a = source.pixel(x, y), b = doc.layer(0).pixels.pixel(x, y);
                deltaX = std::max(deltaX, std::abs(int(a.r) - b.r));
                deltaY = std::max(deltaY, std::abs(int(a.g) - b.g));
            }
        QVERIFY(deltaX <= 1);
        QVERIFY(deltaY > 3);
        s->undo();
        QCOMPARE(doc.layer(0).pixels.pixel(44, 44), source.pixel(44, 44));
    }

    void halftoneChannels()
    {
        QSettings prefs;
        prefs.beginGroup(QStringLiteral("filter"));
        const QStringList keys{QStringLiteral("halftoneRadius"), QStringLiteral("halftoneAngle1"), QStringLiteral("halftoneAngle2"),
                               QStringLiteral("halftoneAngle3"), QStringLiteral("halftoneAngle4")};
        QVariantList saved;
        for (const auto& k : keys) {
            saved.append(prefs.value(k));
            prefs.remove(k);
        }
        const auto restore = qScopeGuard([&] {
            for (int i = 0; i < keys.size(); ++i) {
                if (saved[i].isValid()) prefs.setValue(keys[i], saved[i]);
                else prefs.remove(keys[i]);
            }
        });
        MainWindow w;
        constexpr int width = 158, height = 88;
        auto* s = w.newDocument(width, height, false)->session();
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        const auto modal = [&](std::function<void(QDialog*)> edit) {
            QTimer::singleShot(0, &w, [edit] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                edit(dlg);
            });
        };
        auto* filter = cmd("filter.pixelate.colorHalftone");
        modal([](QDialog* dlg) {
            QVERIFY(dlg->findChild<QSpinBox*>("halftoneAngle3")->isEnabled());
            QVERIFY(!dlg->findChild<QSpinBox*>("halftoneAngle4")->isEnabled());
            dlg->reject();
        });
        filter->trigger();
        cmd("image.mode.cmyk")->trigger();
        cmd("image.mode.bits16")->trigger();
        auto& doc = s->doc();
        const auto color = doc.color;
        QCOMPARE(color.format.mode, img::ColorMode::Cmyk);
        QCOMPARE(color.format.sample, img::SampleType::U16);
        std::vector<float> ink(width * height * 5, 1.f);
        for (int i = 0; i < width * height; ++i)
            for (int c = 0; c < 4; ++c) ink[5 * i + c] = float(128 + (i % width) + c * 11) / 512.f;
        img::writeNative(doc.layer(0).pixels, color, doc.bounds(), ink.data());
        s->pixelsChanged(QRect(0, 0, width, height));
        s->commit(QStringLiteral("Encres"));
        const auto read = [&] {
            std::vector<float> out(ink.size());
            img::readNative(doc.layer(0).pixels, color, doc.bounds(), out.data());
            return out;
        };
        const auto source = read();
        std::vector<float> previous;
        for (const int angle : {45, -360}) {
            modal([&](QDialog* dlg) {
                auto* black = dlg->findChild<QSpinBox*>("halftoneAngle4");
                QVERIFY(black && black->isEnabled());
                QVERIFY(black->accessibleName().contains(QObject::tr("Noir")));
                QCOMPARE(black->minimum(), -360); // PhotoCraft #27322
                QCOMPARE(black->maximum(), 360);
                black->setValue(angle);
                if (const auto dest = qEnvironmentVariable("IMAGINE_CAPTURES"); !dest.isEmpty())
                    dlg->grab().save(dest + QStringLiteral("/trame.png"));
                dlg->accept();
            });
            filter->trigger();
            const auto rendered = read();
            QVERIFY(rendered != source);
            if (!previous.empty()) {
                int count = 0;
                for (size_t i = 0; i < rendered.size(); ++i) {
                    if (i % 5 == 3) count += previous[i] != rendered[i];
                    else QCOMPARE(previous[i], rendered[i]);
                }
                QVERIFY(count > width * height / 4);
            }
            previous = rendered;
            s->undo();
            QVERIFY(read() == source);
        }
        modal([](QDialog* dlg) {
            auto* black = dlg->findChild<QSpinBox*>("halftoneAngle4");
            QCOMPARE(black->value(), -360);
            for (auto* b : dlg->findChildren<QPushButton*>())
                if (b->text() == QObject::tr("Par défaut")) b->click();
            QCOMPARE(black->value(), 45);
            dlg->reject();
        });
        filter->trigger();
        QCOMPARE(prefs.value(QStringLiteral("halftoneAngle4")).toInt(), -360);
        QVERIFY(read() == source);
        // Des angles enregistrés plus loin (filtre dynamique, action) restent tels quels tant qu'on n'y touche pas
        modal([](QDialog* dlg) {
            std::vector<std::string> values, details, kept;
            ActionsPanel::captureDialog(dlg, values, details);
            const auto at = std::ranges::find(values, std::string("s:108")), end = values.end();
            QVERIFY(at != end);
            *at = "s:400";
            *(at + 1) = "s:-400";
            ActionsPanel::applyDialog(dlg, values);
            auto *first = dlg->findChild<QSpinBox*>("halftoneAngle1"), *second = dlg->findChild<QSpinBox*>("halftoneAngle2");
            dlg->findChild<QSpinBox*>("halftoneRadius")->setValue(12);
            QCOMPARE(first->value(), 400);
            QCOMPARE(second->value(), -400);
            ActionsPanel::captureDialog(dlg, kept, details);
            QVERIFY(std::ranges::count(kept, std::string("s:400")) == 1 && std::ranges::count(kept, std::string("s:-400")) == 1);
            first->setValue(20);
            QCOMPARE(first->maximum(), 360);
            second->setValue(-390);
            QCOMPARE(second->value(), -360);
            dlg->reject();
        });
        filter->trigger();
    }

    // Mode Masque d'un document RVB 32 bits : la cellule CMJN du panneau Informations lit le masque en noir (PhotoCraft #28223)
    void quickMaskInk()
    {
        for (const auto depth : {img::SampleType::F32, img::SampleType::U8}) {
            img::Document d(32, 32);
            d.color.format = {img::ColorMode::Rgb, depth};
            d.addLayer("Fond");
            d.layer(0).pixels.fillRect({0, 0, 32, 32}, {200, 30, 30, 255});
            QTemporaryDir dir;
            const QString path = dir.filePath(QStringLiteral("masque.imagine"));
            QString error;
            QVERIFY(Session(std::move(d), QStringLiteral("masque")).writeNative(path, error));
            MainWindow w;
            w.resize(1200, 800);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w) && w.openFile(path));
            Session* s = w.currentSession();
            auto* canvas = w.currentCanvas();
            auto* panel = w.findChild<InfoPanel*>();
            const auto at = [&](QPointF p) {
                QTest::mouseMove(canvas, canvas->fromDoc({2, 2}).toPoint());
                QTest::mouseMove(canvas, canvas->fromDoc(p).toPoint());
                [&] { QTRY_VERIFY(panel->text().contains(QStringLiteral("X : 17 Y : 17"))); }(); // l'affichage suit au prochain tour
                return panel->text();
            };
            const QString before = at({16.5, 16.5});
            s->toggleQuickMask();
            QVERIFY(s->inQuickMask());
            s->doc().channels.back().plane.pixels.fillRect({8, 8, 16, 16}, {64, 64, 64, 255});
            // La première lecture : le masque seul, en noir ; sans lui, le rouge, le vert et le bleu (#17797)
            QVERIFY(before.contains(QStringLiteral("R : ")) && !before.contains(QStringLiteral("N : 64")));
            const QString masked = at({16.5, 16.5});
            QVERIFY2(masked.contains(QStringLiteral("N : 64")) && !masked.contains(QStringLiteral("R : ")), qPrintable(masked));
            if (depth == img::SampleType::U8) {
                const auto inks = [](const QString& text) { return text.mid(text.indexOf(QStringLiteral("C : "))); };
                QCOMPARE(inks(masked), inks(before)); // les encres restent celles de l'image
                s->toggleQuickMask();
                QVERIFY(at({16.5, 16.5}).startsWith(before.left(before.indexOf(QStringLiteral("C : ")))));
                continue;
            }
            QVERIFY(at({16.5, 16.5}) != before);
            QVERIFY2(panel->text().contains(QStringLiteral("75%")), qPrintable(panel->text()));
            const auto ink = s->quickMaskInk({2, 2});
            QVERIFY(ink && *ink == 0);
        }
    }

    // Fibres : Alt + Réinitialiser rend les valeurs et le motif de l'ouverture (PhotoCraft #29844)
    void fibersReset()
    {
        QSettings prefs;
        prefs.remove(QStringLiteral("filter/fibersVariance"));
        prefs.remove(QStringLiteral("filter/fibersStrength"));
        const auto was = setFilterSeedOverride(77);
        const auto restore = qScopeGuard([&] {
            setFilterSeedOverride(was);
            QSettings().remove(QStringLiteral("filter/fibersVariance"));
            QSettings().remove(QStringLiteral("filter/fibersStrength"));
        });
        MainWindow w;
        Session* s = w.newDocument(60, 40, false)->session();
        const auto run = [&](const char* id, std::function<void(QDialog*)> edit) {
            bool ran = false;
            QTimer::singleShot(100, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                edit(dlg);
                ran = true;
            });
            w.command(QLatin1String(id))->trigger();
            QVERIFY(ran);
        };
        const auto fields = [](QDialog* dlg) {
            QList<QDoubleSpinBox*> out;
            for (auto* f : dlg->findChildren<QDoubleSpinBox*>())
                if (f->isVisible() && f->objectName() != QLatin1String("filterPaneZoom")) out << f;
            return out;
        };
        QImage plain, reset;
        run("filter.render.fibers", [&](QDialog* dlg) { dlg->accept(); });
        plain = s->render();
        s->undo();
        run("filter.render.fibers", [&](QDialog* dlg) {
            const auto f = fields(dlg);
            QCOMPARE(f.size(), 2);
            f[0]->setValue(64);
            f[1]->setValue(60);
            QPushButton* cancel = nullptr;
            for (auto* b : dlg->findChildren<QPushButton*>()) {
                if (b->text() == QObject::tr("Randomiser")) b->click();
                if (b->text() == AdjustDialog::tr("Annuler")) cancel = b;
            }
            QVERIFY(cancel);
            QTest::keyPress(dlg, Qt::Key_Alt, Qt::AltModifier);
            cancel->click();
            QTest::keyRelease(dlg, Qt::Key_Alt);
            QVERIFY(dlg->isVisible());
            QCOMPARE(f[0]->value(), 16.0);
            QCOMPARE(f[1]->value(), 4.0);
            dlg->accept();
        });
        QCOMPARE(s->render(), plain);
    }

    // Dans quinze boîtes de filtre, Alt + Réinitialiser rend les valeurs que la boîte montrait à son ouverture, celles du dernier OK
    // ou du filtre dynamique, non celles du premier emploi (PhotoCraft #30274)
    void filterResetsToOpening_data()
    {
        QTest::addColumn<QString>("id");
        for (const char* id : {"filter.blur.gaussianBlur", "filter.distort.polarCoordinates", "filter.distort.ripple", "filter.distort.shear", "filter.distort.spherize",
                               "filter.distort.twirl", "filter.blur.shapeBlur", "filter.noise.median", "filter.noise.reduceNoise", "filter.other.highPass", "filter.other.hsbHsl",
                               "filter.other.maximum", "filter.other.minimum", "filter.other.offset", "filter.pixelate.mezzotint", "filter.stylize.traceContour"})
            QTest::newRow(id) << QString::fromLatin1(id);
    }
    void filterResetsToOpening()
    {
        QFETCH(QString, id);
        QSettings().remove(QStringLiteral("filter"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("filter")); });
        MainWindow w;
        Session* s = w.newDocument(60, 40, false)->session();
        s->doc().layer(0).pixels.fillRect({10, 5, 30, 20}, {200, 90, 30, 255});
        s->commit(QStringLiteral("Motif"));
        // Un moment après l'ouverture : la boîte relève ses valeurs une fois affichée
        const auto whenOpen = [&](std::function<void()> act) {
            auto* wait = new QTimer(&w);
            QObject::connect(wait, &QTimer::timeout, &w, [wait, act] {
                QWidget* dlg = QApplication::activeModalWidget();
                if (!dlg || !dlg->property("openingRead").toBool()) return;
                wait->stop();
                wait->deleteLater();
                act();
            });
            wait->start(20);
        };
        const auto run = [&](std::function<void(QDialog*)> edit) {
            bool ran = false;
            whenOpen([&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                edit(dlg);
                ran = true;
            });
            w.command(id)->trigger();
            QVERIFY(ran);
        };
        // Les réglages de la boîte, comme une action les relève ; sans la case Aperçu
        const auto read = [](QDialog* dlg) {
            auto* preview = dlg->findChild<QCheckBox*>(QStringLiteral("preview"));
            const bool shown = preview->isChecked();
            const QSignalBlocker quiet(preview);
            preview->setChecked(true);
            std::vector<std::string> values, details;
            ActionsPanel::captureDialog(dlg, values, details);
            preview->setChecked(shown);
            return values;
        };
        // Chaque réglage change : nombres, listes, boutons et courbe
        const auto change = [](QDialog* dlg, double by) {
            for (auto* f : dlg->findChildren<QDoubleSpinBox*>())
                if (f->objectName() != QLatin1String("filterPaneZoom")) f->setValue(f->value() + by < f->maximum() ? f->value() + by : f->value() - by);
            for (auto* f : dlg->findChildren<QSpinBox*>()) f->setValue(f->value() + int(by) < f->maximum() ? f->value() + int(by) : f->value() - int(by));
            for (auto* c : dlg->findChildren<QComboBox*>()) c->setCurrentIndex((c->currentIndex() + 1) % c->count());
            for (auto* g : dlg->findChildren<QGroupBox*>()) {
                const auto buttons = g->findChildren<QRadioButton*>();
                for (qsizetype i = 0; i < buttons.size(); ++i)
                    if (buttons[i]->isChecked()) {
                        buttons[(i + 1) % buttons.size()]->click();
                        break;
                    }
            }
            if (auto* curve = dlg->findChild<QLineEdit*>(QStringLiteral("curveText"))) curve->setText(QStringLiteral("0;0;0.5;%1;1;0").arg(by / 10));
        };
        const auto reset = [](QDialog* dlg) {
            QPushButton* cancel = nullptr;
            for (auto* b : dlg->findChildren<QPushButton*>())
                if (b->text() == AdjustDialog::tr("Annuler")) cancel = b;
            QVERIFY(cancel);
            QTest::keyPress(dlg, Qt::Key_Alt, Qt::AltModifier);
            cancel->click();
            QTest::keyRelease(dlg, Qt::Key_Alt);
            QVERIFY(dlg->isVisible());
        };
        // Un premier OK, puis la boîte rouverte et changée : Réinitialiser rend ce qu'elle montrait
        std::vector<std::string> first;
        run([&](QDialog* dlg) {
            first = read(dlg);
            change(dlg, 3);
            QVERIFY(read(dlg) != first);
            dlg->accept();
        });
        run([&](QDialog* dlg) {
            const auto opened = read(dlg);
            QVERIFY(opened != first || id == QLatin1String("filter.distort.shear"));
            change(dlg, 5);
            QVERIFY(read(dlg) != opened);
            auto* preview = dlg->findChild<QCheckBox*>(QStringLiteral("preview"));
            preview->setChecked(false);
            reset(dlg);
            QCOMPARE(read(dlg), opened);
            QVERIFY(!preview->isChecked()); // pas un réglage
        });
        // Un filtre dynamique : ses propres réglages
        QVERIFY(img::convertToSmartObject(s->doc()));
        s->commit(QStringLiteral("Objet dynamique"));
        std::vector<std::string> own;
        run([&](QDialog* dlg) {
            change(dlg, 2);
            own = read(dlg);
            dlg->accept();
        });
        QVERIFY(s->doc().activeLayer()->smart && s->doc().activeLayer()->smart->filters.size() == 1);
        QSettings().remove(QStringLiteral("filter"));
        bool ran = false;
        whenOpen([&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            QCOMPARE(read(dlg), own);
            change(dlg, 4);
            QVERIFY(read(dlg) != own);
            reset(dlg);
            QCOMPARE(read(dlg), own);
            ran = true;
        });
        w.editSmartFilter(s->doc().active(), 0);
        QVERIFY(ran);
    }

    // Contraction, Ondulation, Sphérisation et Tourbillon se rouvrent avec les valeurs du dernier passage, même joué par une action
    // (PhotoCraft #31643, #31800, #32056, #32310)
    void distortDialogsFollowActions()
    {
        QSettings().remove(QStringLiteral("filter"));
        MainWindow w;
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
        for (const char* id : {"filter.distort.pinch", "filter.distort.ripple", "filter.distort.spherize", "filter.distort.twirl"}) {
            const auto run = [&](std::optional<double> value, bool ok = true) {
                double shown = 0;
                QTimer::singleShot(100, &w, [&] {
                    auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    QVERIFY(dlg);
                    const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                    for (auto* f : dlg->findChildren<QDoubleSpinBox*>()) {
                        if (f->objectName() == QLatin1String("filterPaneZoom")) continue;
                        shown = f->value();
                        if (value) f->setValue(*value);
                    }
                    if (value && ok) dlg->accept();
                });
                w.command(QLatin1String(id))->trigger();
                return shown;
            };
            panel->setSets({img::ActionSet{.name = "Essai", .actions = {img::Action{.name = "Plie"}}}});
            panel->select({0, 0, -1});
            panel->startRecording();
            run(33);
            panel->stop();
            run(21);
            run(60, false); // annulé : ne compte pas
            QCOMPARE(run({}), 21.0);
            QVERIFY(panel->playAction(0, 0));
            QCOMPARE(run({}), 33.0);
        }
    }

    // Un dossier de modules et un profil de travail sur un partage réseau éteint ne retiennent pas la fenêtre ; ils servent dès
    // que le partage répond (PhotoCraft #33076)
    void silentShare()
    {
        QTemporaryDir dir;
        {
            QFile f(dir.filePath(QStringLiteral("rouge.8bf")));
            QVERIFY(f.open(QIODevice::WriteOnly));
            ffbuild::Spec red;
            red.category = "Bruit";
            red.title = "Rouge plein";
            red.popDialog = false;
            red.formula = {"255", "g", "b", "a"};
            const auto bytes = ffbuild::plugin(red);
            f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<qint64>(bytes.size()));
        }
        const QString icc = dir.filePath(QStringLiteral("travail.icc"));
        {
            QFile f(icc);
            const auto& bytes = img::IccProfile::builtin("display-p3")->bytes();
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(reinterpret_cast<const char*>(bytes.data()), qint64(bytes.size())) == qint64(bytes.size()));
        }
        QSettings().setValue(QStringLiteral("prefs/extraPluginsOn"), true);
        QSettings().setValue(QStringLiteral("prefs/extraPluginsFolder"), dir.path());
        QSettings().setValue(QStringLiteral("color/workingRgb"), icc);
        const img::ColorSettings colors = img::colorSettings();
        auto server = std::make_shared<std::counting_semaphore<100>>(0);
        const std::string share = dir.path().toStdString();
        img::silentpath::setProbe([server, share](const std::string& path) {
            if (!path.starts_with(share)) return true;
            server->acquire();
            server->release();
            return true;
        });
        const auto restore = qScopeGuard([&] {
            server->release();
            img::silentpath::setProbe({});
            for (const char* key : {"prefs/extraPluginsOn", "prefs/extraPluginsFolder", "color/workingRgb"}) QSettings().remove(QLatin1String(key));
            img::plugin::registry::clear();
            img::colorSettings() = colors;
        });
        MainWindow w;
        const auto listed = [] { return img::plugin::registry::list().size(); };
        const size_t others = listed();
        QCOMPARE(img::colorSettings().rgb, img::ColorSettings().rgb);
        // Enregistrer les réglages pendant l'attente garde le profil choisi
        colorui::saveSettings();
        QCOMPARE(QSettings().value(QStringLiteral("color/workingRgb")).toString(), icc);
        // Une conversion attend le profil au lieu de prendre le sRVB qui le remplace à l'écran (PhotoCraft await_untagged)
        Session* s = w.newDocument(8, 8, false)->session();
        s->addLayer();
        QVERIFY(s->fill({200, 40, 30, 255}, {}, QStringLiteral("Remplir")));
        QVERIFY(!img::embeddedProfile(s->doc().color));
        img::Document expected = s->doc();
        {
            const std::string standIn = std::exchange(img::colorSettings().rgb, icc.toStdString());
            QVERIFY(img::convertMode(expected, img::ColorMode::Lab, false, "Fond"));
            img::colorSettings().rgb = standIn;
        }
        std::thread late([server] {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            server->release();
        });
        w.command(QStringLiteral("image.mode.lab"))->trigger();
        late.join();
        QCOMPARE(s->doc().color.format.mode, img::ColorMode::Lab);
        QCOMPARE(img::colorSettings().rgb, icc.toStdString());
        QCOMPARE(s->render(), Session(expected, QStringLiteral("P3")).render());
        QTRY_COMPARE(listed(), others + 1);
        QTRY_COMPARE(QString::fromStdString(img::colorSettings().rgb), icc);
    }

    void smartSharpenRemove()
    {
        QSettings prefs;
        prefs.beginGroup(QStringLiteral("filter"));
        const QStringList keys{QStringLiteral("smartSharpenAmount"), QStringLiteral("smartSharpenRadius"), QStringLiteral("smartSharpenNoise"),
                               QStringLiteral("smartSharpenRemove"), QStringLiteral("smartSharpenAngle")};
        QVariantList saved;
        for (const auto& k : keys) {
            saved.append(prefs.value(k));
            prefs.remove(k);
        }
        const auto restore = qScopeGuard([&] {
            for (int i = 0; i < keys.size(); ++i) {
                if (saved[i].isValid()) prefs.setValue(keys[i], saved[i]);
                else prefs.remove(keys[i]);
            }
        });
        MainWindow w;
        auto* s = w.newDocument(100, 72, true)->session();
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        const auto modal = [&](std::function<void(QDialog*)> edit) {
            QTimer::singleShot(0, &w, [edit] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                edit(dlg);
            });
        };
        auto& doc = s->doc();
        doc.layer(0).pixels.fillRect({0, 0, 100, 72}, {128, 128, 128, 255});
        doc.layer(0).pixels.fillRect({50, 36, 1, 1}, {168, 168, 168, 255});
        s->pixelsChanged(QRect(0, 0, 100, 72));
        s->commit(QStringLiteral("Mire"));
        const auto original = s->render();
        std::vector<std::string> values, details;
        modal([&](QDialog* dlg) {
            auto* remove = dlg->findChild<QComboBox*>("sharpenRemove");
            auto* angle = dlg->findChild<QSpinBox*>("sharpenAngle");
            auto* dial = dlg->findChild<QWidget*>("sharpenDial");
            QVERIFY(remove && remove->isEnabled() && angle && dial);
            QCOMPARE(remove->currentIndex(), 0);
            QVERIFY(!angle->isEnabled() && !dial->isEnabled());
            dlg->findChildren<QDoubleSpinBox*>().at(1)->setValue(4);
            remove->setCurrentIndex(1);
            QVERIFY(!angle->isEnabled());
            remove->setCurrentIndex(2);
            QVERIFY(angle->isEnabled() && dial->isEnabled());
            QTest::keyClick(dial, Qt::Key_PageDown);
            QCOMPARE(angle->value(), -45);
            QTest::keyClick(dial, Qt::Key_PageUp);
            QCOMPARE(angle->value(), 0);
            angle->setValue(90);
            ActionsPanel::captureDialog(dlg, values, details);
            QCOMPARE(values.size(), size_t(21));
            QCOMPARE(values[7], std::string("c:2"));
            QCOMPARE(values.back(), std::string("s:90"));
            if (const auto dest = qEnvironmentVariable("IMAGINE_CAPTURES"); !dest.isEmpty())
                dlg->grab().save(dest + QStringLiteral("/direction.png"));
            dlg->accept();
        });
        cmd("filter.sharpen.smartSharpen")->trigger();
        const auto vertical = s->render();
        QVERIFY(vertical.pixelColor(50, 35).red() < 128);
        QCOMPARE(vertical.pixelColor(51, 36).red(), 128);
        s->undo();
        QCOMPARE(s->render(), original);
        const auto check = [&](QDialog* dlg) {
            QCOMPARE(dlg->findChild<QComboBox*>("sharpenRemove")->currentIndex(), 2);
            QCOMPARE(dlg->findChild<QSpinBox*>("sharpenAngle")->value(), 90);
            dlg->findChild<QComboBox*>("sharpenRemove")->setCurrentIndex(1);
            dlg->reject();
        };
        modal(check);
        cmd("filter.sharpen.smartSharpen")->trigger();
        QCOMPARE(s->render(), original);
        modal([](QDialog* dlg) { dlg->accept(); });
        cmd("layer.newFilterLayer.sharpen.smartSharpen")->trigger();
        QCOMPARE(doc.layerCount(), 2);
        const auto filter = doc.layer(1).filterLayer;
        QVERIFY(filter && filter->remove == img::SharpenBlur::Motion && filter->angle == 90);
        QCOMPARE(s->render(), vertical);
        modal(check);
        cmd("layer.layerContentOptions")->trigger();
        QCOMPARE(s->render(), vertical);
        s->undo();
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        modal([&](QDialog* dlg) {
            ActionsPanel::applyDialog(dlg, values);
            dlg->accept();
        });
        cmd("filter.sharpen.smartSharpen")->trigger();
        const int index = doc.active();
        QVERIFY(doc.layer(index).smart && doc.layer(index).smart->filters.size() == 1);
        QCOMPARE(s->render(), vertical);
        modal(check);
        w.editSmartFilter(index, 0);
        QTemporaryDir directory;
        QString error;
        const auto file = directory.filePath(QStringLiteral("direction.psb"));
        QVERIFY2(psdfiles::write(file, doc, error, nullptr, true), qPrintable(error));
        QVERIFY(w.openFile(file));
        auto* reopened = w.currentSession();
        reopened->setActiveLayer(index);
        const auto& object = reopened->doc().layer(index);
        QVERIFY(object.smart && object.smart->filters.size() == 1 && object.smart->filters[0].fn);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(reopened->render(), original);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(reopened->render(), vertical);
        modal([](QDialog* dlg) {
            QCOMPARE(dlg->findChild<QSpinBox*>("sharpenAngle")->value(), 90);
            dlg->findChild<QComboBox*>("sharpenRemove")->setCurrentIndex(1);
            dlg->accept();
        });
        w.editSmartFilter(index, 0);
        const auto lens = reopened->render();
        QVERIFY(lens != vertical && lens.pixelColor(51, 36).red() < 128);
        reopened->undo();
        QCOMPARE(reopened->render(), vertical);
    }

    void smartSharpenTones()
    {
        MainWindow w;
        auto* s = w.newDocument(128, 64, true)->session();
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        const auto modal = [&](std::function<void(QDialog*)> edit) {
            QTimer::singleShot(0, &w, [edit] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                edit(dlg);
            });
        };
        auto& doc = s->doc();
        for (int x = 0; x < 128; ++x) {
            const auto v = static_cast<uint8_t>((x < 64 ? 31 : 218) + (x % 6 < 3 ? 9 : -9));
            doc.layer(0).pixels.fillRect({x, 0, 1, 64}, {v, v, v, 255});
        }
        s->pixelsChanged(QRect(0, 0, 128, 64));
        s->commit(QStringLiteral("Mire"));
        const QImage original = s->render();
        const QStringList names{QStringLiteral("sharpenShadowFade"), QStringLiteral("sharpenShadowWidth"), QStringLiteral("sharpenShadowRadius"),
                                QStringLiteral("sharpenHighlightFade"), QStringLiteral("sharpenHighlightWidth"), QStringLiteral("sharpenHighlightRadius")};
        const int expected[] = {54, 22, 51, 38, 73, 15};
        std::vector<std::string> values, details;
        const auto set = [&](QDialog* dlg) {
            auto* open = dlg->findChild<QToolButton*>("sharpenTones");
            QVERIFY(open && !open->isChecked());
            open->click();
            for (int i = 0; i < names.size(); ++i) {
                auto* box = dlg->findChild<QDoubleSpinBox*>(names[i]);
                QVERIFY(box && box->isVisible());
                QCOMPARE(box->value(), i % 3 == 0 ? 0. : i % 3 == 1 ? 50. : 1.);
                box->setValue(expected[i]);
            }
            ActionsPanel::captureDialog(dlg, values, details);
            QCOMPARE(values.size(), size_t(21));
            if (const auto dest = qEnvironmentVariable("IMAGINE_CAPTURES"); !dest.isEmpty())
                dlg->grab().save(dest + QStringLiteral("/nettete.png"));
            dlg->accept();
        };
        const auto check = [&](QDialog* dlg) {
            QVERIFY(dlg->findChild<QToolButton*>("sharpenTones")->isChecked());
            for (int i = 0; i < names.size(); ++i)
                QCOMPARE(dlg->findChild<QDoubleSpinBox*>(names[i])->value(), double(expected[i]));
            dlg->findChild<QDoubleSpinBox*>(names[0])->setValue(0);
            dlg->reject();
        };
        modal(set);
        cmd("filter.sharpen.smartSharpen")->trigger();
        const auto applied = s->render();
        QVERIFY(applied != original);
        s->undo();
        QCOMPARE(s->render(), original);
        modal([&](QDialog* dlg) {
            ActionsPanel::applyDialog(dlg, values);
            check(dlg);
        });
        cmd("filter.sharpen.smartSharpen")->trigger();
        QCOMPARE(s->render(), original);
        modal(set);
        cmd("layer.newFilterLayer.sharpen.smartSharpen")->trigger();
        QCOMPARE(doc.layerCount(), 2);
        const auto layer = doc.layer(1).filterLayer;
        QVERIFY(layer && layer->tones[0].fade == 54 && layer->tones[1].radius == 15);
        QCOMPARE(s->render(), applied);
        modal(check);
        cmd("layer.layerContentOptions")->trigger();
        QCOMPARE(s->render(), applied);
        s->undo();
        QCOMPARE(doc.layerCount(), 1);
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        modal(set);
        cmd("filter.sharpen.smartSharpen")->trigger();
        const int index = doc.active();
        QVERIFY(doc.layer(index).smart && doc.layer(index).smart->filters.size() == 1);
        QCOMPARE(s->render(), applied);
        modal(check);
        w.editSmartFilter(index, 0);
        QTemporaryDir directory;
        QString error;
        const auto file = directory.filePath(QStringLiteral("nettete.psd"));
        QVERIFY2(psdfiles::write(file, doc, error, nullptr, true), qPrintable(error));
        QVERIFY(w.openFile(file));
        auto* reopened = w.currentSession();
        reopened->setActiveLayer(index);
        const auto& object = reopened->doc().layer(index);
        QVERIFY(object.smart && object.smart->filters.size() == 1 && object.smart->filters[0].fn);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(reopened->render(), original);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(reopened->render(), applied);
        modal(check);
        w.editSmartFilter(index, 0);
    }

    void smartRadialBlur()
    {
        MainWindow w;
        auto* s = w.newDocument(180, 130, true)->session();
        const img::Rect box{20, 32, 96, 64};
        s->editLayers([&](img::Document& d) {
            auto& pixels = d.layer(d.addLayer("Mire")).pixels;
            pixels.fillRect(box, {0, 0, 0, 255});
            pixels.fillRect({68, 32, 48, 64}, {255, 255, 255, 255});
            return true;
        }, QStringLiteral("Mire"));
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        const auto modal = [&](std::function<void(QDialog*)> edit) {
            QTimer::singleShot(0, &w, [edit] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                edit(dlg);
            });
        };
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        const int layer = s->doc().active();
        const auto active = [&]() -> const img::Layer& { return s->doc().layer(layer); };
        QVERIFY(active().smart);
        std::vector<std::string> values, details;
        modal([&](QDialog* dlg) {
            auto* center = dlg->findChild<QWidget*>("radialCenter");
            QVERIFY(center);
            dlg->findChild<QDoubleSpinBox*>("radialAmount")->setValue(75);
            dlg->findChild<QRadioButton*>("radialZoom")->click();
            QTest::mouseClick(center, Qt::LeftButton, {}, QPoint(31, 79));
            ActionsPanel::captureDialog(dlg, values, details);
            QCOMPARE(values.size(), size_t(9));
            QCOMPARE(values.back(), std::string("l:[0.234375,0.609375]"));
            QTest::keyClick(center, Qt::Key_Home);
            ActionsPanel::applyDialog(dlg, values);
            QCOMPARE(dlg->findChild<QLineEdit*>("radialPosition")->text(), QStringLiteral("[0.234375,0.609375]"));
            dlg->accept();
        });
        cmd("filter.blur.radialBlur")->trigger();
        QCOMPARE(active().smart->filters.size(), size_t(1));
        // Les couleurs de dessin suivent les réglages de la boîte dans Imagine.
        const auto& recorded = active().smart->filters[0].values;
        QVERIFY(recorded.size() >= values.size() && std::equal(values.begin(), values.end(), recorded.begin()));
        QVERIFY(active().pixelAt(69, 64).r < 200);
        const auto rendered = s->render();
        const auto edit = [&](QDialog* dlg) {
            auto* position = dlg->findChild<QLineEdit*>("radialPosition");
            QVERIFY(position);
            QCOMPARE(position->text(), QStringLiteral("[0.234375,0.609375]"));
            QTest::keyClick(dlg->findChild<QWidget*>("radialCenter"), Qt::Key_Home);
            QCOMPARE(position->text(), QStringLiteral("[0.5,0.5]"));
            dlg->reject();
        };
        modal(edit);
        w.editSmartFilter(layer, 0);
        QCOMPARE(s->render(), rendered);
        values.front() = "-"; // Aucun champ Aperçu dans le descripteur PSD.
        QTemporaryDir directory;
        for (const auto& ext : {QStringLiteral("psd"), QStringLiteral("psb")}) {
            const QString file = directory.filePath(QStringLiteral("radial.") + ext);
            QString error;
            QVERIFY2(psdfiles::write(file, s->doc(), error, nullptr, true), qPrintable(error));
            QVERIFY(w.openFile(file));
            auto* reopened = w.currentSession();
            reopened->setActiveLayer(layer);
            const auto& object = reopened->doc().layer(layer);
            QVERIFY(object.smart && object.smart->filters.size() == 1 && object.smart->filters[0].fn);
            QVERIFY(object.smart->filters[0].values == values);
            cmd("layer.smartFilter.disableSmartFilters")->trigger();
            QVERIFY(reopened->render() != rendered);
            cmd("layer.smartFilter.disableSmartFilters")->trigger();
            QCOMPARE(reopened->render(), rendered);
            modal(edit);
            w.editSmartFilter(layer, 0);
            reopened->markSaved(file);
            cmd("file.close")->trigger();
            QCOMPARE(w.currentSession(), s);
        }
        img::Layer copy = active();
        QVERIFY(img::transformSmartObject(copy, img::homographyOf(img::Affine::translation(39, -23))));
        for (int y = box.y; y < box.bottom(); ++y)
            for (int x = box.x; x < box.right(); ++x)
                QVERIFY(copy.pixelAt(x + 39, y - 23) == active().pixelAt(x, y));
    }

    void radialBlurCenter()
    {
        QSettings prefs;
        const QStringList keys{QStringLiteral("filter/radialAmount"), QStringLiteral("filter/radialMethod"), QStringLiteral("filter/radialQuality")};
        QVariantList saved;
        for (const auto& k : keys) {
            saved.append(prefs.value(k));
            prefs.remove(k);
        }
        const auto restore = qScopeGuard([&] {
            for (int i = 0; i < keys.size(); ++i) {
                if (saved[i].isValid()) prefs.setValue(keys[i], saved[i]);
                else prefs.remove(keys[i]);
            }
        });
        MainWindow w;
        auto* s = w.newDocument(64, 64, true)->session();
        auto& doc = s->doc();
        doc.layer(0).pixels.fillRect({0, 0, 32, 64}, {0, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 64, 64));
        s->commit(QStringLiteral("Mire"));
        const auto before = doc.layer(0).pixels;
        const int steps = s->history().count();
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            auto* center = dlg->findChild<QWidget*>("radialCenter");
            auto* amount = dlg->findChild<QDoubleSpinBox*>("radialAmount");
            auto* zoom = dlg->findChild<QRadioButton*>("radialZoom");
            QVERIFY(center && amount && zoom);
            center->setFocus();
            const auto view = [center] { return center->grab().toImage().copy(1, 1, 128, 128); };
            const auto initial = view();
            amount->setValue(100);
            const auto spin = view();
            QVERIFY(initial != spin);
            zoom->click();
            const auto radial = view();
            QVERIFY(radial != spin);
            QTest::mouseClick(center, Qt::RightButton, Qt::NoModifier, QPoint(33, 65));
            QCOMPARE(view(), radial);
            QTest::mouseClick(center, Qt::LeftButton, Qt::NoModifier, QPoint(33, 65));
            const auto shifted = view();
            QVERIFY(shifted != radial);
            QTest::keyClick(center, Qt::Key_Left);
            QVERIFY(view() != shifted);
            QTest::keyClick(center, Qt::Key_Home);
            QCOMPARE(view(), radial);
            QTest::mousePress(center, Qt::LeftButton, Qt::NoModifier, QPoint(65, 65));
            const QPoint at(33, 65);
            QMouseEvent move(QEvent::MouseMove, at, center->mapToGlobal(at), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(center, &move);
            QTest::mouseRelease(center, Qt::LeftButton, Qt::NoModifier, at);
            QCOMPARE(view(), shifted);
            QTRY_VERIFY(doc.layer(0).pixels.pixel(33, 32).r < 200);
            if (const auto dest = qEnvironmentVariable("IMAGINE_CAPTURES"); !dest.isEmpty())
                dlg->grab().save(dest + QStringLiteral("/flou-radial.png"));
            dlg->accept();
        });
        w.command(QStringLiteral("filter.blur.radialBlur"))->trigger();
        QCOMPARE(s->history().count(), steps + 1);
        QVERIFY(doc.layer(0).pixels.pixel(33, 32).r < 200);
        QCOMPARE(doc.layer(0).pixels.pixel(16, 32), before.pixel(16, 32));
        s->undo();
        QCOMPARE(doc.layer(0).pixels.pixel(33, 32), before.pixel(33, 32));
    }

    void editLastDisplacement()
    {
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* map = w.newDocument(8, 8, false);
        map->session()->doc().layer(0).pixels.fillRect({0, 0, 8, 8}, {148, 128, 0, 255});
        map->session()->pixelsChanged(map->session()->docRect());
        const auto title = map->session()->title();
        auto* canvas = w.newDocument(64, 40, true);
        auto* s = canvas->session();
        s->editLayers([](img::Document& d) {
            const int layer = d.addLayer("Rouge");
            d.layer(layer).pixels.fillRect({25, 10, 15, 20}, {255, 0, 0, 255});
            return true;
        }, QStringLiteral("Rouge"));
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        QAction* last = cmd("filter.lastFilter");
        QMenu* menu = nullptr;
        for (auto* object : last->associatedObjects())
            if (auto* m = qobject_cast<QMenu*>(object)) menu = m;
        QVERIFY(menu);
        const auto click = [&](Qt::KeyboardModifiers mods) {
            menu->popup(w.mapToGlobal(QPoint(50, 50)));
            QCoreApplication::processEvents();
            const auto pt = menu->actionGeometry(last).center();
            QCOMPARE(menu->actionAt(pt), last);
            menu->setActiveAction(last);
            const auto name = last->text();
            if (mods.testFlag(Qt::AltModifier)) {
                QTest::keyPress(menu, Qt::Key_Alt);
                QVERIFY(menu->isVisible());
                QCOMPARE(last->text(), last->statusTip().isEmpty() ? name : name + QChar(0x2026));
            }
            QTest::mouseClick(menu, Qt::LeftButton, mods, pt);
            if (mods.testFlag(Qt::AltModifier)) QTest::keyRelease(menu, Qt::Key_Alt);
            QCOMPARE(last->text(), name);
        };
        const auto bounds = [&] { return img::contentBounds(*s->doc().activeLayer()); };
        const auto initial = s->render();
        bool opened = false;
        const auto edit = [&](int expected, int horizontal, bool accept) {
            opened = false;
            auto* timer = new QTimer(&w);
            connect(timer, &QTimer::timeout, &w, [&, timer, expected, horizontal, accept] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                timer->stop();
                timer->deleteLater();
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                auto* source = dlg->findChild<QComboBox*>("displaceSource");
                auto fields = dlg->findChildren<QDoubleSpinBox*>();
                QVERIFY(source && fields.size() >= 2);
                opened = true;
                if (expected) {
                    QCOMPARE(source->currentIndex(), 0);
                    QCOMPARE(source->currentText(), QObject::tr("Carte précédente"));
                    QCOMPARE(fields[0]->value(), double(expected));
                    QCOMPARE(fields[1]->value(), 0.);
                    QTRY_VERIFY(dlg->findChild<QCheckBox*>("preview")->isEnabled());
                    if (qEnvironmentVariableIsSet("IMAGINE_CAPTURES"))
                        dlg->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/dispersion-reprise.png"));
                } else {
                    const int index = source->findText(title);
                    QVERIFY(index > 0);
                    source->setCurrentIndex(index);
                }
                fields[0]->setValue(horizontal);
                fields[1]->setValue(0);
                if (accept) dlg->accept();
                else dlg->reject();
            });
            timer->start(5);
        };
        edit(0, 10, true);
        cmd("filter.distort.displace")->trigger();
        QVERIFY(opened);
        QCOMPARE(bounds().x, 23);
        const auto moved = s->render();
        s->undo();
        QVERIFY(w.closeDocumentView(map));
        QCOMPARE(w.currentSession(), s);
        const int before = s->history().index();
        QSettings().setValue(QStringLiteral("filter/displaceX"), 81);
        edit(10, 35, false);
        click(Qt::AltModifier);
        QVERIFY(opened);
        QCOMPARE(s->history().index(), before);
        QCOMPARE(s->render(), initial);
        click(Qt::NoModifier);
        QCOMPARE(s->render(), moved);
        s->undo();
        edit(10, 20, true);
        click(Qt::AltModifier);
        QVERIFY(opened);
        QCOMPARE(bounds().x, 21);
        const auto changed = s->render();
        s->undo();
        click(Qt::NoModifier);
        QCOMPARE(s->render(), changed);
        s->undo();
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        edit(20, 15, true);
        click(Qt::AltModifier);
        QVERIFY(opened);
        const auto& active = *s->doc().activeLayer();
        QVERIFY(active.smart && active.smart->filters.size() == 1);
        const auto& f = active.smart->filters.front();
        QVERIFY(f.displacement && f.displacement->map);
        QCOMPARE(f.displacement->horizontal, 15);
        QCOMPARE(f.displacement->map->planes[0][0], uint8_t(148));
        QCOMPARE(bounds().x, 22);
        edit(15, 5, false);
        click(Qt::AltModifier);
        QVERIFY(opened);
        QCOMPARE(s->doc().activeLayer()->smart->filters.size(), size_t(1));
        QCOMPARE(bounds().x, 22);
    }

    void editLastFilter()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, false)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 30, 40}, {0, 0, 0, 255});
        s->doc().layer(0).pixels.fillRect({30, 0, 30, 40}, {255, 255, 255, 255});
        s->pixelsChanged(QRect(0, 0, 60, 40));
        s->commit(QStringLiteral("Test"));
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        QAction* last = cmd("filter.lastFilter");
        QMenu* menu = nullptr;
        for (auto* object : last->associatedObjects())
            if (auto* m = qobject_cast<QMenu*>(object)) menu = m;
        QVERIFY(menu);
        const auto click = [&](Qt::KeyboardModifiers mods) {
            menu->popup(w.mapToGlobal(QPoint(50, 50)));
            QCoreApplication::processEvents();
            const auto pt = menu->actionGeometry(last).center();
            QCOMPARE(menu->actionAt(pt), last);
            menu->setActiveAction(last);
            const auto name = last->text();
            if (mods.testFlag(Qt::AltModifier)) {
                QTest::keyPress(menu, Qt::Key_Alt);
                QVERIFY(menu->isVisible());
                QCOMPARE(last->text(), last->statusTip().isEmpty() ? name : name + QChar(0x2026));
            }
            QTest::mouseClick(menu, Qt::LeftButton, mods, pt);
            if (mods.testFlag(Qt::AltModifier)) QTest::keyRelease(menu, Qt::Key_Alt);
            QCOMPARE(last->text(), name);
        };
        bool opened = false;
        const auto dialog = [&](double expect, double radius, bool accept) {
            opened = false;
            auto* timer = new QTimer(&w);
            connect(timer, &QTimer::timeout, &w, [&, timer, expect, radius, accept] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!d) return;
                timer->stop();
                timer->deleteLater();
                auto* field = d->findChild<QDoubleSpinBox*>();
                opened = d->windowTitle() == QStringLiteral("Flou gaussien") && field;
                const double initial = field ? field->value() : -1;
                if (field) field->setValue(radius);
                if (accept && opened) d->accept();
                else d->reject();
                if (expect > 0) QCOMPARE(initial, expect);
            });
            timer->start(5);
        };
        dialog(-1, 2.4, true);
        cmd("filter.blur.gaussianBlur")->trigger();
        QVERIFY(opened);
        const auto blurred = s->render();
        const int before = s->history().index();
        // La préférence courante peut différer des valeurs réellement validées.
        QSettings().setValue(QStringLiteral("filter/gaussianRadius"), 14.5);
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        auto sets = ActionsPanel::defaultSets();
        sets[0].actions.push_back(img::Action{.name = "Dernier"});
        panel->setSets(std::move(sets));
        panel->select({0, 0, -1});
        panel->startRecording();
        QVERIFY(panel->recording());
        dialog(2.4, 18, false);
        click(Qt::AltModifier);
        QVERIFY(opened);
        QCOMPARE(last->text(), QStringLiteral("Flou gaussien"));
        QVERIFY(!last->statusTip().isEmpty());
        QCOMPARE(s->history().index(), before);
        QCOMPARE(s->render(), blurred);
        dialog(2.4, 6, true);
        click(Qt::AltModifier);
        QVERIFY(opened);
        QCOMPARE(s->history().index(), before + 1);
        panel->stop();
        const auto& steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(steps.size(), size_t(1));
        QCOMPARE(steps[0].command, std::string("filter.blur.gaussianBlur"));
        QVERIFY(steps[0].hasDialog && !steps[0].values.empty());
        const auto changed = s->render();
        QVERIFY(changed != blurred);
        s->undo();
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        QTest::keyClick(&w, Qt::Key_F, Qt::ControlModifier | Qt::AltModifier);
        QCOMPARE(s->render(), changed);
        s->undo();
        click(Qt::NoModifier);
        QCOMPARE(s->render(), changed);
        s->undo();
        panel->select({0, 0, -1});
        panel->play();
        QCOMPARE(s->render(), changed);
        s->undo();
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        const auto filters = [&] { return s->doc().activeLayer()->smart->filters.size(); };
        QVERIFY(s->doc().activeLayer()->smart);
        QCOMPARE(filters(), size_t(0));
        dialog(6, 9.5, true);
        click(Qt::AltModifier);
        QVERIFY(opened);
        QCOMPARE(filters(), size_t(1));
        const int smartBefore = s->history().index();
        const auto first = s->render();
        dialog(9.5, 2, false);
        click(Qt::AltModifier);
        QVERIFY(opened);
        QCOMPARE(filters(), size_t(1));
        QCOMPARE(s->history().index(), smartBefore);
        QCOMPARE(s->render(), first);
        click(Qt::NoModifier);
        QCOMPARE(filters(), size_t(2));
        const auto& applied = s->doc().activeLayer()->smart->filters;
        QVERIFY(applied[0].values == applied[1].values);
        // Un filtre sans réglage conserve l'application directe.
        cmd("filter.blur.blur")->trigger();
        click(Qt::AltModifier);
        QCOMPARE(filters(), size_t(4));
        QCOMPARE(last->text(), QStringLiteral("Flou"));
        QVERIFY(last->statusTip().isEmpty());
        // Fibres reprend son motif et ses couleurs sans changer les couleurs des outils.
        const auto fibers = [&] {
            auto* timer = new QTimer(&w);
            connect(timer, &QTimer::timeout, &w, [timer] {
                if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    timer->stop();
                    timer->deleteLater();
                    d->accept();
                }
            });
            timer->start(5);
        };
        w.tools().foreground = Qt::green;
        w.tools().background = Qt::black;
        fibers();
        cmd("filter.render.fibers")->trigger();
        QCOMPARE(filters(), size_t(5));
        QCOMPARE(s->doc().activeLayer()->smart->filters.back().command, std::string("filter.render.fibers"));
        const auto fiberValues = s->doc().activeLayer()->smart->filters.back().values;
        const auto pattern = s->render();
        w.tools().foreground = Qt::red;
        w.tools().background = Qt::blue;
        fibers();
        click(Qt::AltModifier);
        QCOMPARE(filters(), size_t(6));
        QVERIFY(s->doc().activeLayer()->smart->filters.back().values == fiberValues);
        QCOMPARE(s->render(), pattern);
        QCOMPARE(w.tools().foreground, QColor(Qt::red));
        QCOMPARE(w.tools().background, QColor(Qt::blue));
    }

    // L'aperçu Multicouche ne montre jamais un mélange de deux réglages, même en cas d'abandon entre les encres.
    void liveInkPreview()
    {
        img::Document doc(64, 40);
        doc.color.format.mode = img::ColorMode::Multichannel;
        doc.addLayer("Dessin");
        for (int k = 0; k < 3; ++k) {
            img::AlphaChannel channel;
            channel.spot = k != 1; // une couche alpha entre les encres
            const auto v = static_cast<uint8_t>(30 + k * 50);
            channel.plane.pixels.fillRect({0, 0, 8, 8}, {v, v, v, 255});
            doc.channels.push_back(std::move(channel));
        }
        doc.setSelection(img::Mask::rect(64, 40, {2, 2, 2, 2}));
        Session s(std::move(doc), QStringLiteral("Nouveau"));
        s.setInkFilter(true);
        QVERIFY(s.allInks());
        const int step = s.history().index();
        const auto levels = [&] {
            const auto& c = s.doc().channels;
            return QList<int>{c[0].plane.value(2, 2), c[1].plane.value(2, 2), c[2].plane.value(2, 2)};
        };
        const auto before = levels();
        const auto gui = std::this_thread::get_id();
        std::atomic<bool> worker{true}, waiting{false};
        std::atomic<int> calls{0};
        LivePreview live(nullptr, &s, nullptr);
        QSignalSpy shown(&live, &LivePreview::shown);
        const auto request = [&](int add, bool pause = false) {
            const Session::Filter filter = [&, add, pause](img::Plane& ink, const img::FilterArea&, const img::Mask& selection) {
                if (std::this_thread::get_id() == gui) {
                    worker = false;
                    return img::Rect{};
                }
                const auto v = static_cast<uint8_t>(ink.pixelAt(2, 2).r + add);
                ink.pixels.fillRect(selection.bounds(), {v, v, v, 255});
                if (++calls == 2 && pause) {
                    waiting = true;
                    for (int i = 0; i < 5000; ++i) {
                        img::cancellationPoint();
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    }
                }
                return selection.bounds();
            };
            return live.request({filter, {}});
        };
        QVERIFY(request(5, true));
        QTRY_VERIFY(waiting.load() || !worker.load());
        QVERIFY(worker.load());
        QCOMPARE(levels(), before);
        live.stop();
        s.hidePreview();
        QCoreApplication::processEvents();
        QCOMPARE(shown.count(), 0);
        QCOMPARE(levels(), before);
        QVERIFY(request(10));
        QTRY_VERIFY(live.complete());
        QCOMPARE(levels(), (QList<int>{40, 80, 140}));
        QVERIFY(request(30));
        QTRY_VERIFY(live.complete());
        QCOMPARE(levels(), (QList<int>{60, 80, 160})); // repart des valeurs d'origine
        QCOMPARE(shown.count(), 2);
        QCOMPARE(calls.load(), 6);
        QCOMPARE(s.doc().channels[2].plane.value(1, 1), 130);
        QCOMPARE(s.documentBeforePreview().channels[0].plane.value(2, 2), 30);
        QCOMPARE(s.history().index(), step);
        live.stop();
        QVERIFY(s.endPreview(true, QStringLiteral("Filtre")));
        QCOMPARE(s.history().index(), step + 1);
        s.undo();
        QCOMPARE(levels(), before);
    }

    void liveInkFilterDialogs()
    {
        MainWindow w;
        w.newDocument(8, 8, true); // carte de déplacement
        Session* s = w.newDocument(60, 40, true)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 30, 40}, {0, 0, 0, 255});
        w.command(QStringLiteral("image.mode.multichannel"))->trigger();
        QVERIFY(s->allInks());
        const QImage before = s->render();
        const int step = s->history().index();
        for (const char* id : {"filter.blur.boxBlur", "filter.blur.gaussianBlur", "filter.blur.motionBlur", "filter.blur.radialBlur", "filter.blur.shapeBlur",
                               "filter.blur.surfaceBlur", "filter.distort.displace", "filter.distort.pinch"}) {
            auto* command = w.command(QLatin1String(id));
            QVERIFY2(command && command->isEnabled(), id);
            bool checked = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { dlg->reject(); });
                if (auto* source = dlg->findChild<QComboBox*>("displaceSource")) source->setCurrentIndex(1);
                LivePreview* live = nullptr;
                QTRY_VERIFY((live = dlg->findChild<LivePreview*>()) && live->started());
                QTRY_VERIFY(live->complete());
                checked = s->previewing();
            });
            command->trigger();
            QVERIFY2(checked, id);
            QVERIFY(!s->previewing());
            QCOMPARE(s->render(), before);
            QCOMPARE(s->history().index(), step);
        }
    }

    void filters()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        // Moitié gauche noire, moitié droite blanche
        d.layer(0).pixels.fillRect({0, 0, 20, 30}, {0, 0, 0, 255});
        d.layer(0).pixels.fillRect({20, 0, 20, 30}, {255, 255, 255, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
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
        QVERIFY(!w.command(QStringLiteral("filter.lastFilter"))->isEnabled());

        // Flou : le bord s'adoucit
        w.command(QStringLiteral("filter.blur.blur"))->trigger();
        QCOMPARE(label(), QStringLiteral("Flou"));
        QVERIFY(d.layer(0).pixels.pixel(19, 5).r > 0 && d.layer(0).pixels.pixel(20, 5).r < 255);
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{0, 0, 0, 255}));
        QVERIFY(w.command(QStringLiteral("filter.lastFilter"))->isEnabled());
        s->undo();

        // Flou gaussien : Annuler rend les pixels ; OK garde le flou
        whenDialog(QStringLiteral("Flou gaussien"), [&](QDialog* box) {
            box->findChild<QDoubleSpinBox*>()->setValue(3);
            QTest::qWait(30);
            QVERIFY(d.layer(0).pixels.pixel(18, 5).r > 0); // aperçu
            box->reject();
        });
        w.command(QStringLiteral("filter.blur.gaussianBlur"))->trigger();
        QCOMPARE(d.layer(0).pixels.pixel(18, 5), (img::Rgba8{0, 0, 0, 255}));
        QCOMPARE(label(), QStringLiteral("Remplir"));
        whenDialog(QStringLiteral("Flou gaussien"), [&](QDialog* box) {
            box->findChild<QDoubleSpinBox*>()->setValue(3);
            box->accept();
        });
        w.command(QStringLiteral("filter.blur.gaussianBlur"))->trigger();
        QCOMPARE(label(), QStringLiteral("Flou gaussien"));
        const uint8_t once = d.layer(0).pixels.pixel(16, 5).r;
        QVERIFY(once > 0);
        // Dernier filtre : le même flou, une seconde fois, sans boîte
        w.command(QStringLiteral("filter.lastFilter"))->trigger();
        QCOMPARE(label(), QStringLiteral("Flou gaussien"));
        QVERIFY(d.layer(0).pixels.pixel(16, 5).r > once);
        s->undo();
        s->undo();

        // Avec une sélection, seule la zone sélectionnée change
        d.setSelection(img::Mask::rect(40, 30, {0, 0, 40, 10}));
        w.command(QStringLiteral("filter.blur.blurMore"))->trigger();
        QVERIFY(d.layer(0).pixels.pixel(19, 5).r > 0);
        QCOMPARE(d.layer(0).pixels.pixel(19, 20), (img::Rgba8{0, 0, 0, 255}));
        // Moyenne : la couleur moyenne de la sélection (moitié noire, moitié blanche : gris)
        w.command(QStringLiteral("filter.blur.average"))->trigger();
        QVERIFY(std::abs(d.layer(0).pixels.pixel(2, 2).r - 128) <= 2 && d.layer(0).pixels.pixel(2, 2) == d.layer(0).pixels.pixel(38, 8));
        QCOMPARE(d.layer(0).pixels.pixel(38, 20), (img::Rgba8{255, 255, 255, 255}));
        QCOMPARE(label(), QStringLiteral("Moyenne"));
        s->undo();
        s->undo();
        d.setSelection(img::Mask());

        // Solarisation : le blanc devient noir ; Tracé des contours : l'aplat noir devient blanc
        w.command(QStringLiteral("filter.stylize.solarize"))->trigger();
        QCOMPARE(d.layer(0).pixels.pixel(30, 5), (img::Rgba8{0, 0, 0, 255}));
        s->undo();
        w.command(QStringLiteral("filter.stylize.findEdges"))->trigger();
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{255, 255, 255, 255}));
        s->undo();
        // Équerrage : même sous un demi-pixel, Maximum et Minimum agissent sur un pixel (#30889).
        for (const bool maximum : {true, false}) {
            whenDialog(maximum ? QStringLiteral("Maximum") : QStringLiteral("Minimum"), [](QDialog* box) {
                box->findChild<QDoubleSpinBox*>()->setValue(0.2);
                box->findChild<QComboBox*>()->setCurrentIndex(0);
                box->accept();
            });
            w.command(maximum ? QStringLiteral("filter.other.maximum") : QStringLiteral("filter.other.minimum"))->trigger();
            const int edge = maximum ? 19 : 21;
            QCOMPARE(d.layer(0).pixels.pixel(edge - 1, 5).r, uint8_t(0));
            QCOMPARE(d.layer(0).pixels.pixel(edge, 5).r, uint8_t(255));
            w.command(QStringLiteral("filter.lastFilter"))->trigger();
            QCOMPARE(d.layer(0).pixels.pixel(maximum ? 18 : 21, 5).r, uint8_t(maximum ? 255 : 0));
            s->undo();
            s->undo();
        }
        // Maximum (rayon 2, Équerrage) : le blanc gagne 2 pixels sur le noir
        whenDialog(QStringLiteral("Maximum"), [&](QDialog* box) {
            box->findChild<QDoubleSpinBox*>()->setValue(2);
            box->findChild<QComboBox*>()->setCurrentIndex(0);
            box->accept();
        });
        w.command(QStringLiteral("filter.other.maximum"))->trigger();
        QCOMPARE(d.layer(0).pixels.pixel(18, 5).r, uint8_t(255));
        QCOMPARE(d.layer(0).pixels.pixel(17, 5).r, uint8_t(0));
        s->undo();
        // Translation de 5 pixels vers la droite, en boucle : la bande de gauche reçoit le blanc de droite
        whenDialog(QStringLiteral("Translation"), [&](QDialog* box) {
            box->findChildren<QSpinBox*>().at(0)->setValue(5);
            box->findChildren<QSpinBox*>().at(1)->setValue(0);
            for (auto* b : box->findChildren<QRadioButton*>())
                if (b->text() == QStringLiteral("Boucler")) b->setChecked(true);
            box->accept();
        });
        w.command(QStringLiteral("filter.other.offset"))->trigger();
        QCOMPARE(d.layer(0).pixels.pixel(2, 5).r, uint8_t(255));
        QCOMPARE(d.layer(0).pixels.pixel(22, 5).r, uint8_t(0));
        QCOMPARE(label(), QStringLiteral("Translation"));
        s->undo();

        // Chaque boîte, réglages par défaut : OK change l'image (bord vertical noir/blanc, carré blanc décentré) et
        // garde un état
        d.layer(0).pixels.fillRect({6, 6, 6, 6}, {255, 255, 255, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Carré"));
        const std::vector<std::pair<const char*, const char*>> boxes = {
            {"filter.blur.motionBlur", "Flou directionnel"}, {"filter.blur.radialBlur", "Flou radial"},
            {"filter.distort.twirl", "Tourbillon"},          {"filter.distort.pinch", "Contraction"},
            {"filter.distort.spherize", "Sphérisation"},     {"filter.distort.ripple", "Ondulation"},
            {"filter.distort.wave", "Onde"},                 {"filter.distort.polarCoordinates", "Coordonnées polaires"},
            {"filter.pixelate.mosaic", "Mosaïque"},          {"filter.stylize.emboss", "Estampage"},
            {"filter.other.highPass", "Passe-haut"},         {"filter.blur.boxBlur", "Flou par moyenne"},
            {"filter.noise.median", "Médiane"},              {"filter.noise.addNoise", "Ajout de bruit"},
            {"filter.stylize.diffuse", "Diffusion"},         {"filter.stylize.traceContour", "Courbes de niveau"},
            {"filter.stylize.wind", "Soufflerie"}, {"filter.stylize.oilPaint", "Peinture à l'huile"}, {"filter.render.lensFlare", "Halo"}, {"filter.blur.shapeBlur", "Flou de forme"}, {"filter.render.lightingEffects", "Eclairage"}, {"filter.blur.lensBlur", "Flou de l'objectif"}, {"filter.blurGallery.fieldBlur", "Galerie d'effets de flou"}, {"filter.blurGallery.irisBlur", "Galerie d'effets de flou"},
            {"filter.blurGallery.tiltShift", "Galerie d'effets de flou"}, {"filter.blurGallery.pathBlur", "Galerie d'effets de flou"},
            {"filter.blurGallery.spinBlur", "Galerie d'effets de flou"},           {"filter.video.deInterlace", "Désentrelacement"},
            {"filter.other.hsbHsl", "Paramètres TSL/TSI"},   {"filter.pixelate.crystallize", "Cristallisation"},
            {"filter.pixelate.pointillize", "Pointillisme"},
            {"filter.pixelate.colorHalftone", "Demi-teintes couleur"}, {"filter.distort.zigZag", "Zigzag"},
            {"filter.render.fibers", "Fibres"}};
        setFilterSeedOverride(1); // un grain au hasard peut ne rien changer à une si petite image
        const auto random = qScopeGuard([] { setFilterSeedOverride(std::nullopt); });
        for (const auto& [id, title] : boxes) {
            whenDialog(QString::fromUtf8(title), [title](QDialog* box) {
                if (qEnvironmentVariableIsSet("IMAGINE_CAPTURES"))
                    box->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/filtre-") + QString::fromUtf8(title) + QStringLiteral(".png"));
                box->accept();
            });
            const img::TileBuffer before = d.layer(0).pixels;
            w.command(QString::fromLatin1(id))->trigger();
            if (const auto seed = lastFilterSeed()) QCOMPARE(*seed, 1u); // la graine imposée vaut pour toute la suite
            QVERIFY2(QString::fromUtf8(title).endsWith(label()), id); // état d'historique : nom du filtre
            bool changed = false;
            for (int y = 0; y < 30 && !changed; ++y)
                for (int x = 0; x < 40 && !changed; ++x) changed = before.pixel(x, y) != d.layer(0).pixels.pixel(x, y);
            QVERIFY2(changed, id);
            s->undo();
        }
        // Affichage › Afficher › Modifier les épingles : décochée, l'épingle de la Galerie d'effets de flou n'est plus
        // dessinée et un clic ne la déplace pas ; le réglage est retenu
        {
            QAction* editPins = w.command(QStringLiteral("view.show.editPins"));
            QVERIFY(editPins->isEnabled() && editPins->isChecked());
            const auto placerShot = [&](bool click) {
                QImage shot;
                whenDialog(QStringLiteral("Galerie d'effets de flou"), [&shot, click](QDialog* box) {
                    auto* placer = box->findChild<QWidget*>(QStringLiteral("canvasDrag"));
                    if (click) QTest::mouseClick(placer, Qt::LeftButton, {}, QPoint(5, 5));
                    shot = placer->grab().toImage();
                    box->reject();
                });
                w.command(QStringLiteral("filter.blurGallery.fieldBlur"))->trigger();
                return shot;
            };
            const QImage shown = placerShot(false);
            editPins->trigger();
            QVERIFY(!QSettings().value(QStringLiteral("view/editPins")).toBool());
            const QImage hidden = placerShot(false);
            QVERIFY(!shown.isNull() && shown != hidden);
            QCOMPARE(placerShot(true), hidden); // le clic ne place pas d'épingle (rien n'est dessiné non plus)
            editPins->trigger();
            QCOMPARE(placerShot(false), shown);
        }
        // Dispersion : une carte rouge pleine (255) décale tout vers la gauche (on lit 10 % × 128 ≈ 13 px à droite) ;
        // un fichier illisible est refusé
        {
            QTemporaryDir dir;
            QImage mapImage(8, 8, QImage::Format_RGB32);
            mapImage.fill(QColor(255, 128, 128));
            const QString mapPath = dir.filePath(QStringLiteral("carte.png"));
            QVERIFY(mapImage.save(mapPath));
            whenDialog(QStringLiteral("Dispersion"), [](QDialog* box) {
                // L'échelle du dernier essai de filtre dynamique peut encore être mémorisée.
                const auto scales = box->findChildren<QDoubleSpinBox*>();
                scales.at(0)->setValue(10);
                scales.at(1)->setValue(0);
                box->accept();
            });
            const img::Rgba8 source = d.layer(0).pixels.pixel(32, 15);
            QVERIFY(w.displaceWith(mapPath));
            QCOMPARE(label(), QStringLiteral("Dispersion"));
            QCOMPARE(d.layer(0).pixels.pixel(19, 15), source);
            s->undo();
            whenDialog(QStringLiteral("Imagine"), [](QDialog* box) { box->accept(); });
            QVERIFY(!w.displaceWith(dir.filePath(QStringLiteral("absent.png"))));
        }
        // Extrusion en pyramides (déterministe) : les faces ombrées changent l'image
        QSettings().setValue(QStringLiteral("filter/extrudePyramids"), 1);
        QSettings().setValue(QStringLiteral("filter/extrudeSize"), 10);
        {
            whenDialog(QStringLiteral("Extrusion"), [](QDialog* box) { box->accept(); });
            const img::TileBuffer before = d.layer(0).pixels;
            w.command(QStringLiteral("filter.stylize.extrude"))->trigger();
            QCOMPARE(label(), QStringLiteral("Extrusion"));
            bool changed = false;
            for (int y = 0; y < 30 && !changed; ++y)
                for (int x = 0; x < 40 && !changed; ++x) changed = before.pixel(x, y) != d.layer(0).pixels.pixel(x, y);
            QVERIFY(changed);
            s->undo();
        }
        // Réduction du bruit : un damier gris fin est lissé
        for (int y = 0; y < 30; ++y)
            for (int x = 0; x < 40; ++x) {
                const uint8_t v = ((x + y) % 2) ? 132 : 124;
                d.layer(0).pixels.fillRect({x, y, 1, 1}, {v, v, v, 255});
            }
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Damier"));
        whenDialog(QStringLiteral("Réduction du bruit"), [](QDialog* box) { box->accept(); });
        w.command(QStringLiteral("filter.noise.reduceNoise"))->trigger();
        QCOMPARE(label(), QStringLiteral("Réduction du bruit"));
        QVERIFY(std::abs(int(d.layer(0).pixels.pixel(20, 15).r) - 128) < 3);
        s->undo();
        s->undo();
        // Cisaillement : un clic à droite du milieu de la courbe courbe l'image
        whenDialog(QStringLiteral("Cisaillement"), [](QDialog* box) {
            auto* curve = box->findChild<QWidget*>(QStringLiteral("curve"));
            QTest::mouseClick(curve, Qt::LeftButton, {}, QPoint(curve->width() * 3 / 4, curve->height() / 2));
            box->accept();
        });
        {
            const img::TileBuffer before = d.layer(0).pixels;
            w.command(QStringLiteral("filter.distort.shear"))->trigger();
            QCOMPARE(label(), QStringLiteral("Cisaillement"));
            QVERIFY(before.pixel(19, 15) != d.layer(0).pixels.pixel(19, 15) || before.pixel(22, 15) != d.layer(0).pixels.pixel(22, 15));
            s->undo();
        }
        // Carrelage : 2 carreaux décalés jusqu'à 50 % laissent des vides de la couleur d'arrière-plan
        whenDialog(QStringLiteral("Carrelage"), [](QDialog* box) {
            box->findChildren<QSpinBox*>().at(0)->setValue(2);
            box->findChildren<QSpinBox*>().at(1)->setValue(50);
            box->accept();
        });
        {
            const img::TileBuffer before = d.layer(0).pixels;
            w.command(QStringLiteral("filter.stylize.tiles"))->trigger();
            QCOMPARE(label(), QStringLiteral("Carrelage"));
            bool changed = false;
            for (int y = 0; y < 30 && !changed; ++y)
                for (int x = 0; x < 40 && !changed; ++x) changed = before.pixel(x, y) != d.layer(0).pixels.pixel(x, y);
            QVERIFY(changed);
            s->undo();
        }
        // Filtres sans réglage : Nuages, Fragmentation (Facettes garde les aplats nets)
        for (const char* id : {"filter.render.clouds", "filter.render.differenceClouds", "filter.pixelate.fragment"}) {
            const img::TileBuffer before = d.layer(0).pixels;
            w.command(QString::fromLatin1(id))->trigger();
            bool changed = false;
            for (int y = 0; y < 30 && !changed; ++y)
                for (int x = 0; x < 40 && !changed; ++x) changed = before.pixel(x, y) != d.layer(0).pixels.pixel(x, y);
            QVERIFY2(changed, id);
            s->undo();
        }
    }

    // Pipettes de Niveaux et de Courbes : elles prélèvent sur l'image, même depuis une boîte modale
    void colorRangePreview()
    {
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(1200, 400, false);
        QTRY_VERIFY(canvas->width() > 200);
        auto* s = canvas->session();
        auto& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 600, 400}, {0, 0, 255, 255});
        d.layer(0).pixels.fillRect({600, 0, 600, 400}, {255, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 1200, 400));
        s->commit(QStringLiteral("Deux couleurs"));
        canvas->fitToWindow();
        const int before = s->history().count();
        const auto at = [&](int x) { return canvas->fromDoc({double(x), 200.}).toPoint(); };
        const auto shown = [&](int x) { return canvas->grab().toImage().pixelColor(at(x)); };
        QCOMPARE(shown(300), QColor(Qt::blue));
        QCOMPARE(shown(900), QColor(Qt::red));
        QTimer::singleShot(50, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            auto* select = dlg->findChild<QComboBox*>("rangeSelect");
            auto* preview = dlg->findChild<QComboBox*>("rangePreviewMode");
            auto* invert = dlg->findChild<QCheckBox*>("rangeInvert");
            auto* pick = dlg->findChild<QWidget*>("canvasPick");
            QVERIFY(select && preview && invert && pick);
            QTRY_VERIFY(pick->isVisible());
            select->setCurrentIndex(0);
            invert->setChecked(false);
            const auto sample = [&](int x, Qt::KeyboardModifiers mods = {}) {
                QTest::mouseClick(pick, Qt::LeftButton, mods, pick->mapFromGlobal(canvas->mapToGlobal(at(x))));
            };
            sample(900); // pipette disponible dès l'ouverture
            preview->setCurrentIndex(1);
            QCOMPARE(shown(300), QColor(Qt::black));
            QCOMPARE(shown(900), QColor(Qt::white));
            preview->setCurrentIndex(2);
            QCOMPARE(shown(300), QColor(Qt::black));
            QCOMPARE(shown(900), QColor(Qt::red));
            preview->setCurrentIndex(3);
            QCOMPARE(shown(300), QColor(Qt::white));
            QCOMPARE(shown(900), QColor(Qt::red));
            preview->setCurrentIndex(4);
            QCOMPARE(shown(300), QColor(128, 0, 127));
            QCOMPARE(shown(900), QColor(Qt::red));
            invert->setChecked(true);
            QCOMPARE(shown(300), QColor(Qt::blue));
            invert->setChecked(false);
            preview->setCurrentIndex(1);
            sample(300, Qt::ShiftModifier);
            QCOMPARE(shown(300), QColor(Qt::white));
            QCOMPARE(shown(900), QColor(Qt::white));
            sample(300); // reprend le bleu du document sous l'aperçu blanc
            QCOMPARE(shown(300), QColor(Qt::white));
            QCOMPARE(shown(900), QColor(Qt::black));
            preview->setCurrentIndex(0);
            QCOMPARE(shown(300), QColor(Qt::blue));
            preview->setCurrentIndex(2);
            QVERIFY(!d.hasSelection());
            QCOMPARE(s->history().count(), before);
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
                dlg->grab().save(dir + QStringLiteral("/plage-couleurs.png"));
                canvas->grab().save(dir + QStringLiteral("/plage-cache-noir.png"));
            }
        });
        w.command(QStringLiteral("select.colorRange"))->trigger();
        QCOMPARE(shown(300), QColor(Qt::blue));
        QCOMPARE(shown(900), QColor(Qt::red));
        QVERIFY(!d.hasSelection());
        QCOMPARE(s->history().count(), before);

        d.setSelection(img::Mask::rect(1200, 400, {100, 80, 340, 230}));
        QTimer::singleShot(40, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            auto* select = dlg->findChild<QComboBox*>("rangeSelect");
            select->setCurrentIndex(select->findText(QStringLiteral("Bleus")));
            dlg->findChild<QCheckBox*>("rangeInvert")->setChecked(false);
            auto* preview = dlg->findChild<QComboBox*>("rangePreviewMode");
            preview->setCurrentIndex(1);
            QCOMPARE(shown(300), QColor(Qt::white));
            QCOMPARE(shown(500), QColor(Qt::black)); // bleu, hors de la sélection
            preview->setCurrentIndex(0);
            dlg->accept();
        });
        w.command(QStringLiteral("select.colorRange"))->trigger();
        QCOMPARE(d.selection().bounds(), (img::Rect{100, 80, 340, 230}));
        QCOMPARE(s->history().count(), before + 1);
    }

    void colorRangeLevels()
    {
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(300, 100, false);
        auto* s = canvas->session();
        auto& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 100, 100}, {50, 50, 50, 255});
        d.layer(0).pixels.fillRect({100, 0, 100, 100}, {95, 95, 95, 255});
        d.layer(0).pixels.fillRect({200, 0, 100, 100}, {180, 180, 180, 255});
        s->pixelsChanged(QRect(0, 0, 300, 100));
        s->commit(QStringLiteral("Trois gris"));
        QTimer::singleShot(40, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            auto* select = dlg->findChild<QComboBox*>("rangeSelect");
            auto* fuzz = dlg->findChild<QSpinBox*>("rangeFuzziness");
            auto* tone = dlg->findChild<QSpinBox*>("rangeToneFuzz");
            auto* shadows = dlg->findChild<QSpinBox*>("rangeShadows");
            auto* highlights = dlg->findChild<QSpinBox*>("rangeHighlights");
            auto* lo = dlg->findChild<QSpinBox*>("rangeMidLow");
            auto* hi = dlg->findChild<QSpinBox*>("rangeMidHigh");
            auto* radius = dlg->findChild<QSpinBox*>("rangeRadius");
            auto* local = dlg->findChild<QCheckBox*>("rangeLocalized");
            QVERIFY(select && tone && shadows && highlights && lo && hi && fuzz && local && radius);
            dlg->findChild<QCheckBox*>("rangeInvert")->setChecked(false);
            select->setCurrentIndex(0);
            local->setChecked(true);
            QVERIFY(radius->isVisible());
            local->setChecked(false);
            QVERIFY(!radius->isVisible());
            fuzz->setValue(171);
            select->setCurrentIndex(select->findText(QStringLiteral("Tons foncés")));
            QVERIFY(shadows->isVisible() && tone->isVisible() && !fuzz->isVisible() && !highlights->isVisible());
            QCOMPARE(tone->maximum(), 100);
            QCOMPARE(tone->suffix(), QStringLiteral(" %"));
            tone->setValue(0);
            shadows->setValue(61);
            select->setCurrentIndex(select->findText(QStringLiteral("Tons clairs")));
            QVERIFY(highlights->isVisible() && !shadows->isVisible() && !lo->isVisible());
            QCOMPARE(tone->value(), 0);
            select->setCurrentIndex(select->findText(QStringLiteral("Tons chair")));
            QVERIFY(fuzz->isVisible() && fuzz->isEnabled() && !tone->isVisible());
            QCOMPARE(fuzz->value(), 171);
            select->setCurrentIndex(select->findText(QStringLiteral("Tons moyens")));
            QVERIFY(lo->isVisible() && hi->isVisible() && !highlights->isVisible());
            lo->setValue(100);
            hi->setValue(90);
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
                dlg->grab().save(dir + QStringLiteral("/plage-tons-moyens.png"));
            dlg->accept();
        });
        w.command(QStringLiteral("select.colorRange"))->trigger();
        QCOMPARE(d.selection().bounds(), (img::Rect{100, 0, 100, 100}));
        QCOMPARE(d.selection().at(150, 50), 255);
        QTimer::singleShot(40, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { dlg->reject(); });
            QCOMPARE(dlg->findChild<QSpinBox*>("rangeMidHigh")->value(), 90);
            QCOMPARE(dlg->findChild<QSpinBox*>("rangeShadows")->value(), 61);
            QCOMPARE(dlg->findChild<QSpinBox*>("rangeToneFuzz")->value(), 0);
            QCOMPARE(dlg->findChild<QSpinBox*>("rangeFuzziness")->value(), 171);
        });
        w.command(QStringLiteral("select.colorRange"))->trigger();
    }

    void colorRangeGamut()
    {
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(200, 100, false);
        auto* s = canvas->session();
        auto& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 100, 100}, {0, 255, 0, 255});
        d.layer(0).pixels.fillRect({100, 0, 100, 100}, {128, 128, 128, 255});
        s->pixelsChanged(QRect(0, 0, 200, 100));
        s->commit(QStringLiteral("Vert et gris"));
        const auto run = [&](img::ProofKind proof, bool green) {
            img::ViewColor v;
            v.setup.kind = proof;
            canvas->setViewColor(v);
            QTimer::singleShot(40, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                auto* select = dlg->findChild<QComboBox*>("rangeSelect");
                const int idx = select->findText(QStringLiteral("Couleurs non imprimables"));
                QVERIFY(idx >= 0 && select->model()->flags(select->model()->index(idx, 0)).testFlag(Qt::ItemIsEnabled));
                select->setCurrentIndex(idx);
                QVERIFY(!dlg->findChild<QSpinBox*>("rangeFuzziness")->isEnabled());
                QVERIFY(!dlg->findChild<QToolButton*>("rangePick0")->isEnabled());
                dlg->findChild<QCheckBox*>("rangeInvert")->setChecked(false);
                auto* preview = dlg->findChild<QComboBox*>("rangePreviewMode");
                preview->setCurrentIndex(1);
                const QImage view = canvas->grab().toImage();
                QCOMPARE(view.pixelColor(canvas->fromDoc({50., 50.}).toPoint()), green ? QColor(Qt::white) : QColor(Qt::black));
                QCOMPARE(view.pixelColor(canvas->fromDoc({150., 50.}).toPoint()), QColor(Qt::black));
                preview->setCurrentIndex(0);
                if (green) dlg->accept();
            });
            w.command(QStringLiteral("select.colorRange"))->trigger();
        };
        run(img::ProofKind::InternetSrgb, false);
        QVERIFY(!d.hasSelection());
        run(img::ProofKind::WorkingCmyk, true);
        QCOMPARE(d.selection().bounds(), (img::Rect{0, 0, 100, 100}));
        QVERIFY(!canvas->viewColor().gamutWarning);
    }

    void colorRangeDepth()
    {
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(220, 40, false);
        auto* s = canvas->session();
        auto& d = s->doc();
        d.color.format = {img::ColorMode::Rgb, img::SampleType::U16};
        std::vector<float> pixels;
        for (int y = 0; y < 40; ++y)
            for (int x = 0; x < 220; ++x) {
                const float v = x < 110 ? 0.5002f : 0.5038f;
                pixels.insert(pixels.end(), {v, v, v, 1});
            }
        img::writeNative(d.layer(0).pixels, d.color, d.bounds(), pixels.data());
        s->pixelsChanged(QRect(0, 0, 220, 40));
        s->commit(QStringLiteral("Gris 16 bits"));
        QTimer::singleShot(40, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            dlg->findChild<QComboBox*>("rangeSelect")->setCurrentIndex(0);
            dlg->findChild<QSpinBox*>("rangeFuzziness")->setValue(0);
            dlg->findChild<QCheckBox*>("rangeLocalized")->setChecked(false);
            dlg->findChild<QCheckBox*>("rangeInvert")->setChecked(false);
            for (auto* b : dlg->findChildren<QRadioButton*>())
                if (b->text() == QStringLiteral("Sélection")) b->setChecked(true);
            auto* preview = dlg->findChild<QLabel*>("rangePreview");
            QTest::mouseClick(preview, Qt::LeftButton, {}, preview->rect().center() + QPoint(50, 0));
            const auto mask = preview->pixmap().toImage();
            QCOMPARE(mask.pixelColor(50, 20), QColor(Qt::black));
            QCOMPARE(mask.pixelColor(160, 20), QColor(Qt::white));
            dlg->accept();
        });
        w.command(QStringLiteral("select.colorRange"))->trigger();
        QCOMPARE(d.selection().bounds(), (img::Rect{110, 0, 110, 40}));
    }

    void colorRangeSamples()
    {
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(220, 100, false);
        auto* s = canvas->session();
        auto& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 110, 100}, {0, 0, 255, 255});
        d.layer(0).pixels.fillRect({110, 0, 110, 100}, {255, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 220, 100));
        s->commit(QStringLiteral("Deux couleurs"));
        w.tools().foreground = Qt::blue;
        QTimer::singleShot(40, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            auto* select = dlg->findChild<QComboBox*>("rangeSelect");
            auto* preview = dlg->findChild<QLabel*>("rangePreview");
            auto* count = dlg->findChild<QLabel*>("rangeSampleCount");
            auto* clear = dlg->findChild<QPushButton*>("rangeClear");
            auto* pick = dlg->findChild<QWidget*>("canvasPick");
            QVERIFY(select && preview && count && clear && pick);
            select->setCurrentIndex(0);
            dlg->findChild<QSpinBox*>("rangeFuzziness")->setValue(40);
            dlg->findChild<QCheckBox*>("rangeLocalized")->setChecked(false);
            dlg->findChild<QCheckBox*>("rangeInvert")->setChecked(false);
            for (auto* b : dlg->findChildren<QRadioButton*>())
                if (b->text() == QStringLiteral("Sélection")) b->setChecked(true);
            const auto pixel = [&](int x) { return preview->pixmap().toImage().pixelColor(x, 50); };
            const auto take = [&](int x, Qt::KeyboardModifiers mods) {
                QTest::mouseClick(preview, Qt::LeftButton, mods, preview->rect().center() + QPoint(x - 110, 0));
            };
            QCOMPARE(pixel(50), QColor(Qt::white));
            QVERIFY(!clear->isEnabled());
            // Maj au premier clic ajoute le rouge seul, sans le bleu du premier plan.
            const auto plain = pick->cursor().pixmap().toImage();
            QTest::keyPress(select, Qt::Key_Shift);
            const auto plus = pick->cursor().pixmap().toImage();
            QVERIFY(plain != plus);
            QTest::keyRelease(select, Qt::Key_Shift);
            QCOMPARE(pick->cursor().pixmap().toImage(), plain);
            take(160, Qt::ShiftModifier);
            QCOMPARE(count->text(), QStringLiteral("1 échantillon"));
            QCOMPARE(pixel(50), QColor(Qt::black));
            QCOMPARE(pixel(160), QColor(Qt::white));
            QTest::keyPress(select, Qt::Key_Control);
            QCOMPARE(pixel(50), QColor(Qt::blue));
            QCOMPARE(pixel(160), QColor(Qt::red));
            QTest::keyRelease(select, Qt::Key_Control);
            QCOMPARE(pixel(50), QColor(Qt::black));
            take(50, Qt::ShiftModifier | Qt::AltModifier);
            QCOMPARE(count->text(), QStringLiteral("2 échantillons"));
            QCOMPARE(pixel(50), QColor(Qt::white));
            take(50, Qt::AltModifier);
            QVERIFY(count->text().contains(QStringLiteral("1 soustrait")));
            QVERIFY(pixel(50).red() < 255);
            dlg->findChild<QSpinBox*>("rangeFuzziness")->setValue(0);
            QCOMPARE(pixel(50), QColor(Qt::white)); // la soustraction dépend de la tolérance
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
                dlg->grab().save(dir + QStringLiteral("/plage-echantillons.png"));
            clear->click();
            QVERIFY(!clear->isEnabled());
            QCOMPARE(pixel(50), QColor(Qt::white));
            QCOMPARE(pixel(160), QColor(Qt::black));
            take(160, {});
            dlg->accept();
        });
        w.command(QStringLiteral("select.colorRange"))->trigger();
        QCOMPARE(d.selection().bounds(), (img::Rect{110, 0, 110, 100}));
    }

    void colorRangePresets()
    {
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([previous] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath(QStringLiteral("sélection.json"));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(220, 100, false);
        canvas->session()->doc().layer(0).pixels.fillRect({0, 0, 110, 100}, {0, 0, 255, 255});
        const auto choose = [&](QDialog* dlg, const char* button) {
            auto* action = dlg->findChild<QPushButton*>(button);
            QVERIFY(action && action->isEnabled());
            QTimer::singleShot(20, dlg, [&] {
                auto* file = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                QVERIFY(file);
                QTimer::singleShot(3000, file, &QDialog::reject);
                auto* field = file->findChild<QLineEdit*>("fileNameEdit");
                QVERIFY(field);
                field->setText(path);
                QMetaObject::invokeMethod(file, "accept", Qt::QueuedConnection);
            });
            action->click();
        };
        QTimer::singleShot(40, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            dlg->findChild<QComboBox*>("rangeSelect")->setCurrentIndex(0);
            dlg->findChild<QCheckBox*>("rangeLocalized")->setChecked(true);
            dlg->findChild<QCheckBox*>("rangeInvert")->setChecked(true);
            dlg->findChild<QSpinBox*>("rangeRadius")->setValue(17);
            dlg->findChild<QSpinBox*>("rangeFuzziness")->setValue(63);
            dlg->findChild<QSpinBox*>("rangeHighlights")->setValue(211);
            auto* preview = dlg->findChild<QLabel*>("rangePreview");
            const auto sample = [&](int x, Qt::KeyboardModifiers mods) {
                QTest::mouseClick(preview, Qt::LeftButton, mods, preview->rect().center() + QPoint(x, 0));
            };
            sample(-40, {});
            sample(40, Qt::ShiftModifier);
            sample(-40, Qt::AltModifier);
            choose(dlg, "rangeSave");
            QVERIFY(QFileInfo::exists(path));
            dlg->accept();
        });
        const auto first = askColorRange(&w, canvas, Qt::green);
        QVERIFY(first && first->at.size() == 2);
        auto* other = w.newDocument(440, 200, false);
        const auto before = other->session()->history().index();
        QTimer::singleShot(40, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            auto* fuzz = dlg->findChild<QSpinBox*>("rangeFuzziness");
            fuzz->setValue(2);
            dlg->findChild<QSpinBox*>("rangeHighlights")->setValue(1);
            dlg->findChild<QComboBox*>("rangeSelect")->setCurrentIndex(2);
            choose(dlg, "rangeLoad");
            QCOMPARE(fuzz->value(), 63);
            QCOMPARE(dlg->findChild<QSpinBox*>("rangeHighlights")->value(), 211);
            QVERIFY(dlg->findChild<QLabel*>("rangeSampleCount")->text().contains(QStringLiteral("1 soustrait")));
            // Une erreur dans le dernier prélèvement ne doit rien appliquer.
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            auto data = QJsonDocument::fromJson(file.readAll()).object();
            file.close();
            auto samples = data["samples"].toArray();
            samples.append(QJsonObject{{"x", -1}});
            data["samples"] = samples;
            data["fuzziness"] = 121;
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(QJsonDocument(data).toJson());
            file.close();
            choose(dlg, "rangeLoad");
            QVERIFY(!dlg->findChild<QLabel*>("rangeError")->isHidden());
            QCOMPARE(fuzz->value(), 63);
            dlg->accept();
        });
        const auto restored = askColorRange(&w, other, Qt::red);
        QVERIFY(restored && restored->invert && restored->localized && restored->at.size() == 2);
        QCOMPARE(*restored->localized, 2 * *first->localized);
        QCOMPARE(restored->range.lo, first->range.lo);
        QCOMPARE(restored->range.hi, first->range.hi);
        for (int i = 0; i < 2; ++i)
            for (int axis = 0; axis < 2; ++axis)
                QCOMPARE(restored->at[i][axis], 2 * first->at[i][axis] + 1);
        QCOMPARE(other->session()->history().index(), before);
        // Rétablir les réglages usuels pour les autres scénarios.
        QTimer::singleShot(0, &w, [] {
            auto* dlg = QApplication::activeModalWidget();
            dlg->findChild<QCheckBox*>("rangeLocalized")->setChecked(false);
            dlg->findChild<QCheckBox*>("rangeInvert")->setChecked(false);
            dlg->findChild<QSpinBox*>("rangeFuzziness")->setValue(40);
            dlg->findChild<QSpinBox*>("rangeRadius")->setValue(100);
            dlg->findChild<QSpinBox*>("rangeHighlights")->setValue(190);
            static_cast<QDialog*>(dlg)->accept();
        });
        askColorRange(&w, other, Qt::red);
    }

    void hueRangeEditor()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(90, 40, false);
        QTRY_VERIFY(canvas->width() > 100);
        auto* s = canvas->session();
        auto& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 45, 40}, {255, 0, 0, 255});
        d.layer(0).pixels.fillRect({45, 0, 45, 40}, {255, 255, 0, 255});
        s->pixelsChanged(QRect(0, 0, 90, 40));
        s->commit(QStringLiteral("Rouge et jaune"));
        const int before = s->history().index();
        std::vector<std::string> values, details;
        QTimer::singleShot(20, &w, [&] {
            auto* dlg = qobject_cast<AdjustDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { imagepick::stop(); if (dlg->isVisible()) dlg->reject(); });
            auto* preset = dlg->findChild<QComboBox*>("huePreset");
            auto* range = dlg->findChild<QComboBox*>("range");
            auto* bars = dlg->findChild<QWidget*>("hueBars");
            auto* sample = dlg->findChild<QToolButton*>("huePick0");
            auto* add = dlg->findChild<QToolButton*>("huePick1");
            auto* remove = dlg->findChild<QToolButton*>("huePick2");
            QVERIFY(preset && range && bars && sample && add && remove);
            preset->setCurrentIndex(4);
            QVERIFY(dlg->adjustment()->colorize && !range->isEnabled() && !sample->isEnabled());
            preset->setCurrentIndex(2);
            QCOMPARE(dlg->adjustment()->saturation, 25.f);
            preset->setCurrentIndex(0);
            QVERIFY(sample->isEnabled() && !add->isEnabled());
            const auto pick = [&](QToolButton* tool, int x, Qt::KeyboardModifiers mods = {}) {
                tool->click();
                QVERIFY(imagepick::active());
                imagepick::clickAt(canvas->mapToGlobal(canvas->fromDoc({double(x), 19.}).toPoint()), mods);
                imagepick::stop();
            };
            pick(sample, 10);
            QCOMPARE(range->currentIndex(), 1);
            QVERIFY(add->isEnabled());
            const auto band = [&] { return dlg->adjustment()->ranges[0]; };
            auto fields = dlg->findChildren<QDoubleSpinBox*>();
            fields[1]->setValue(-100);
            QCOMPARE(preset->currentIndex(), 1);
            pick(add, 75);
            QCOMPARE(band().weight(60), 1.f);
            QTRY_VERIFY(std::abs(d.layer(0).pixels.pixel(75, 19).b - 128) <= 1);
            pick(remove, 75); // le jaune original, même si l'aperçu le montre en gris
            QCOMPARE(band().weight(60), 0.f);
            pick(sample, 75, Qt::ShiftModifier);
            QCOMPARE(band().weight(60), 1.f);
            pick(sample, 75, Qt::AltModifier);
            QCOMPARE(band().weight(60), 0.f);
            QCOMPARE(band().weight(0), 1.f);
            const auto drag = [&](int start, int end) {
                const auto at = [&](int angle) { return QPoint(qRound((angle + 180.) * bars->width() / 360), 24); };
                QTest::mousePress(bars, Qt::LeftButton, {}, at(start));
                QTest::mouseMove(bars, at(end));
                QTest::mouseRelease(bars, Qt::LeftButton, {}, at(end));
            };
            drag(-45, -70);
            QVERIFY(std::abs(band().bounds[0] + 70) < 3);
            drag(0, 8);
            QVERIFY(std::abs(band().bounds[0] + 62) < 3);
            QTest::keyClick(bars, Qt::Key_Left);
            range->setCurrentIndex(5);
            fields[0]->setValue(17);
            range->setCurrentIndex(1);
            QCOMPARE(fields[1]->value(), -100.);
            const auto saved = img::encodeAdjustment(*dlg->adjustment());
            ActionsPanel::captureDialog(dlg, values, details);
            preset->setCurrentIndex(0);
            ActionsPanel::applyDialog(dlg, values);
            QCOMPARE(img::encodeAdjustment(*dlg->adjustment()), saved);
            if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
                dlg->grab().save(dir + QStringLiteral("/teinte-plages.png"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.hueSaturation"))->trigger();
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(d.layer(0).pixels.pixel(10, 19), (img::Rgba8{128, 128, 128, 255}));
        s->undo();
        QCOMPARE(d.layer(0).pixels.pixel(10, 19), (img::Rgba8{255, 0, 0, 255}));
    }

    void pointPickers()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 20, 30}, {60, 80, 100, 255});
        d.layer(0).pixels.fillRect({20, 0, 20, 30}, {200, 150, 120, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        // Le point de l'écran au milieu du pixel (x, y) (vers le bas : à 100 %, un arrondi passerait au pixel suivant)
        const auto screenAt = [&](int x, int y) {
            const QPointF c = canvas->fromDoc({x + 0.5, y + 0.5});
            return canvas->mapToGlobal(QPoint(static_cast<int>(std::floor(c.x())), static_cast<int>(std::floor(c.y()))));
        };
        // Niveaux (boîte modale) : point noir sur la moitié gauche, puis point blanc sur la droite
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto closeAnyway = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            auto* black = dlg->findChild<QToolButton*>(QStringLiteral("pickBlack"));
            QVERIFY(black);
            black->click();
            QVERIFY(imagepick::active() && black->isChecked());
            imagepick::clickAt(screenAt(5, 5));
            QTRY_COMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{0, 0, 0, 255})); // aperçu en direct
            imagepick::clickAt(screenAt(6, 5)); // la pipette reste armée : même couleur, même résultat
            QTest::qWait(10);
            QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{0, 0, 0, 255}));
            dlg->findChild<QToolButton*>(QStringLiteral("pickWhite"))->click();
            QVERIFY(!black->isChecked());
            imagepick::clickAt(screenAt(30, 5)); // prélevé avant l'aperçu
            QTRY_COMPARE(d.layer(0).pixels.pixel(30, 5), (img::Rgba8{255, 255, 255, 255}));
            imagepick::stop();
            QVERIFY(!dlg->findChild<QToolButton*>(QStringLiteral("pickWhite"))->isChecked());
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.levels"))->trigger();
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{0, 0, 0, 255}));
        QCOMPARE(d.layer(0).pixels.pixel(30, 5), (img::Rgba8{255, 255, 255, 255}));
        s->undo();
        // Calque de réglage Courbes, dans Propriétés : point gris sur la droite ; il prélève sous le calque
        QTimer::singleShot(0, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
        });
        w.command(QStringLiteral("layer.newAdjustmentLayer.curves"))->trigger();
        AdjustDialog* editor = w.propertiesPanel()->adjustmentEditor();
        QVERIFY(editor);
        QTest::qWait(50); // le panneau Propriétés s'ouvre : la vue se redimensionne
        editor->findChild<QToolButton*>(QStringLiteral("pickGray"))->click();
        // Un vrai clic : la fenêtre surgissante posée sur la vue le reçoit
        QWidget* overlay = QApplication::activePopupWidget();
        QVERIFY(overlay);
        QTRY_VERIFY(overlay->isVisible());
        QTest::mouseClick(overlay, Qt::LeftButton, {}, overlay->mapFromGlobal(screenAt(30, 5)));
        QVERIFY(imagepick::active());
        QTest::qWait(10);
        std::vector<uint8_t> px(4);
        d.composite({30, 5, 1, 1}, px.data(), 4);
        QVERIFY(std::abs(px[0] - px[1]) <= 3 && std::abs(px[1] - px[2]) <= 3); // la dominante est partie
        imagepick::clickAt(screenAt(30, 5)); // prélevé sous le calque : le résultat ne bouge pas
        QTest::qWait(10);
        std::vector<uint8_t> again(4);
        d.composite({30, 5, 1, 1}, again.data(), 4);
        QCOMPARE(again, px);
        imagepick::stop();
        QTRY_COMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Modifier le calque Courbes"));
        s->undo();
        s->undo();
        QCOMPARE(d.layerCount(), 1);
        // Plage de couleurs : la pipette prend aussi sur l'image (la moitié droite)
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto closeAnyway = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            // La boîte garde le dernier choix : on revient aux couleurs échantillonnées
            auto* select = dlg->findChild<QComboBox*>(QStringLiteral("rangeSelect"));
            select->setCurrentIndex(select->findText(QStringLiteral("Couleurs échantillonnées")));
            dlg->findChild<QSpinBox*>("rangeFuzziness")->setValue(40);
            dlg->findChild<QCheckBox*>("rangeInvert")->setChecked(false);
            dlg->findChild<QCheckBox*>("rangeLocalized")->setChecked(false);
            auto* pick = dlg->findChild<QWidget*>(QStringLiteral("canvasPick"));
            QVERIFY(pick);
            QTRY_VERIFY(pick->isVisible());
            QTest::mouseClick(pick, Qt::LeftButton, {}, pick->mapFromGlobal(screenAt(30, 5)));
            dlg->accept();
        });
        w.command(QStringLiteral("select.colorRange"))->trigger();
        QVERIFY(!imagepick::active());
        QCOMPARE(int(d.selection().at(30, 20)), 255);
        QCOMPARE(int(d.selection().at(5, 20)), 0);
        s->deselect();
        // Remplacement de couleur : la pipette prend la gauche sur l'image, Maj + clic ajoute la droite ; les deux
        // moitiés tournent de 180°. Groupes localisés : seule la couleur du clic change
        const img::TileBuffer before = d.layer(0).pixels;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto closeAnyway = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            auto* overlay = dlg->findChild<QWidget*>("canvasPick");
            auto* preview = dlg->findChild<QWidget*>("replacePreview");
            auto* single = dlg->findChild<QToolButton*>("replacePick0");
            auto* plus = dlg->findChild<QToolButton*>("replacePick1");
            auto* minus = dlg->findChild<QToolButton*>("replacePick2");
            auto* color = static_cast<ColorSwatch*>(dlg->findChild<QPushButton*>("color"));
            QVERIFY(overlay && preview && single && plus && minus && color);
            QTRY_VERIFY(overlay->isVisible());
            const auto sample = [&](int x, Qt::KeyboardModifiers mods = {}) {
                QTest::mouseClick(overlay, Qt::LeftButton, mods, overlay->mapFromGlobal(screenAt(x, 5)));
            };
            // Aucun clic préalable sur un bouton. Ctrl révèle l’image sous le masque.
            sample(5);
            QCOMPARE(color->color(), QColor(60, 80, 100));
            const auto shown = [&] { return preview->grab().toImage().pixelColor(40, 100); };
            QCOMPARE(shown(), QColor(Qt::white));
            QTest::keyPress(dlg, Qt::Key_Control);
            QCOMPARE(shown(), color->color());
            QTest::keyRelease(dlg, Qt::Key_Control);
            QCOMPARE(shown(), QColor(Qt::white));
            const auto cursor = [&] { return overlay->cursor().pixmap().toImage(); };
            const auto normal = cursor();
            QTest::keyPress(dlg, Qt::Key_Shift);
            const auto add = cursor();
            QVERIFY(add != normal);
            QCOMPARE(add, preview->cursor().pixmap().toImage());
            sample(30, Qt::ShiftModifier);
            QTest::keyRelease(dlg, Qt::Key_Shift);
            QCOMPARE(cursor(), normal);
            QVERIFY(single->isChecked());
            // Deux prélèvements : le milieu de leur plage Lab ; seule la pipette simple change le premier plan (#26050, #26056)
            QVERIFY(color->color() != QColor(200, 150, 120) && color->color() != QColor(60, 80, 100));
            QVERIFY(color->color().red() > 100 && color->color().red() < 160);
            QCOMPARE(w.tools().foreground, QColor(60, 80, 100));
            const QList<QDoubleSpinBox*> spins = dlg->findChildren<QDoubleSpinBox*>();
            for (QDoubleSpinBox* b : spins)
                if (b->minimum() == -180) b->setValue(180);
            QTRY_VERIFY(d.layer(0).pixels.pixel(5, 5) != before.pixel(5, 5) && d.layer(0).pixels.pixel(30, 5) != before.pixel(30, 5));
            // Avec une tolérance de 40, Alt réduit progressivement la couverture à droite.
            const auto fullRight = d.layer(0).pixels.pixel(30, 5);
            const auto fullLeft = d.layer(0).pixels.pixel(5, 5);
            plus->click();
            QCOMPARE(cursor(), add);
            QTest::keyPress(dlg, Qt::Key_Alt);
            const auto subtract = cursor();
            QVERIFY(subtract != normal && subtract != add);
            sample(30, Qt::AltModifier);
            QTest::keyRelease(dlg, Qt::Key_Alt);
            QCOMPARE(cursor(), add);
            QTRY_VERIFY(d.layer(0).pixels.pixel(30, 5) != fullRight);
            QCOMPARE(d.layer(0).pixels.pixel(5, 5), fullLeft);
            const int coverage = preview->grab().toImage().pixelColor(150, 100).red();
            QVERIFY(coverage > 0 && coverage < 255);
            QCOMPARE(shown(), QColor(Qt::white));
            minus->click();
            QCOMPARE(cursor(), subtract);
            sample(30);
            QVERIFY(preview->grab().toImage().pixelColor(150, 100).red() < coverage);
            // Localisé : un clic à gauche seulement, toute la couleur de gauche tourne et la droite reste
            single->click();
            sample(2);
            dlg->findChild<QCheckBox*>(QStringLiteral("replaceLocalized"))->setChecked(true);
            QTRY_VERIFY(d.layer(0).pixels.pixel(30, 5) == before.pixel(30, 5) &&
                        d.layer(0).pixels.pixel(15, 5) != before.pixel(15, 5));
            QVERIFY(d.layer(0).pixels.pixel(2, 5) != before.pixel(2, 5));
            // Résultat : le sélecteur règle les curseurs pour mener la couleur choisie sur la sienne
            auto* result = static_cast<ColorSwatch*>(dlg->findChild<QPushButton*>(QStringLiteral("replaceResult")));
            result->setColor(QColor(60, 100, 80));
            QCOMPARE(color->color(), QColor(60, 80, 100));
            for (QDoubleSpinBox* b : spins)
                if (b->minimum() == 0 && b->maximum() == 200) b->setValue(77);
            dlg->accept();
        });
        const auto forget = qScopeGuard([] {
            QSettings().remove(QStringLiteral("adjust/replaceFuzziness"));
            QSettings().remove(QStringLiteral("adjust/replaceLocalized"));
        });
        w.command(QStringLiteral("image.adjustments.replaceColor"))->trigger();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Remplacement de couleur"));
        const img::Rgba8 got = d.layer(0).pixels.pixel(2, 5);
        QVERIFY2(std::abs(got.r - 60) <= 3 && std::abs(got.g - 100) <= 3 && std::abs(got.b - 80) <= 3, qPrintable(QStringLiteral("%1 %2 %3").arg(got.r).arg(got.g).arg(got.b)));
        QCOMPARE(d.layer(0).pixels.pixel(30, 5), before.pixel(30, 5));
        // Rouverte : Tolérance et Couleurs localisées reviennent, les trois curseurs non ; Réinitialiser (#26053)
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto closeAnyway = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            auto* localized = dlg->findChild<QCheckBox*>(QStringLiteral("replaceLocalized"));
            QDoubleSpinBox *fuzz = nullptr, *hue = nullptr;
            for (QDoubleSpinBox* b : dlg->findChildren<QDoubleSpinBox*>())
                (b->minimum() == -180 ? hue : b->maximum() == 200 ? fuzz : hue) = b->minimum() == -100 ? hue : b;
            QVERIFY(localized && fuzz && hue);
            QCOMPARE(fuzz->value(), 77.);
            QCOMPARE(hue->value(), 0.);
            QVERIFY(localized->isChecked());
            fuzz->setValue(120);
            hue->setValue(15);
            auto* cancel = dlg->findChild<QPushButton*>(QStringLiteral("adjustCancel"));
            QVERIFY(cancel);
            QTest::mouseClick(cancel, Qt::LeftButton, Qt::AltModifier);
            QVERIFY(dlg->isVisible());
            QCOMPARE(fuzz->value(), 77.);
            QCOMPARE(hue->value(), 0.);
            QVERIFY(!localized->isChecked());
        });
        w.command(QStringLiteral("image.adjustments.replaceColor"))->trigger();
        QCOMPARE(QSettings().value(QStringLiteral("adjust/replaceLocalized")).toBool(), true); // annulée, elle ne garde rien
    }

    // L'aperçu de Remplacement de couleur montre le document entier : un petit calque à sa place, la sélection du document,
    // et ce qui est au-dessus pour Image ; un clic y prend le pixel montré (PhotoCraft #6281)
    void replaceColorPreviewOfTheDocument()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(400, 200, true)->session();
        img::Document& d = s->doc();
        s->addLayer();
        const int patch = d.active();
        d.layer(patch).pixels.fillRect({200, 0, 100, 200}, {200, 30, 30, 255});
        s->addLayer();
        d.layer(d.active()).pixels.fillRect({0, 0, 100, 200}, {30, 30, 200, 255});
        s->setActiveLayer(patch);
        s->notifyPixels(QRect(0, 0, 400, 200));
        s->combineSelection(img::Mask::rect(400, 200, {0, 0, 400, 100}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        w.tools().foreground = QColor(200, 30, 30);
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            auto* preview = dlg->findChild<QWidget*>(QStringLiteral("replacePreview"));
            auto* color = static_cast<ColorSwatch*>(dlg->findChild<QPushButton*>(QStringLiteral("color")));
            QVERIFY(preview && color);
            // L'aperçu fait 200 × 100 au milieu d'un carré de 200 : un point de l'aperçu pour deux du document
            const auto shown = [&](int x, int y) { return preview->grab().toImage().pixelColor(x / 2, 50 + y / 2); };
            QCOMPARE(shown(250, 50), QColor(Qt::white));
            QCOMPARE(shown(350, 50), QColor(Qt::black)); // hors du calque
            QCOMPARE(shown(50, 50), QColor(Qt::black));
            QCOMPARE(shown(250, 150), QColor(Qt::black)); // hors de la sélection
            QTest::keyPress(dlg, Qt::Key_Control);
            QCOMPARE(shown(250, 150), QColor(200, 30, 30));
            QCOMPARE(shown(50, 50), QColor(30, 30, 200)); // le calque du dessus
            QTest::keyRelease(dlg, Qt::Key_Control);
            color->setColor(QColor(1, 2, 3));
            QTest::mouseClick(preview, Qt::LeftButton, {}, QPoint(125, 75));
            QCOMPARE(color->color(), QColor(200, 30, 30));
        });
        w.command(QStringLiteral("image.adjustments.replaceColor"))->trigger();
        w.tools().foreground = Qt::black;
    }

    void autoImageDefaults()
    {
        QSettings settings;
        settings.beginGroup(QStringLiteral("adjust"));
        const auto clear = [&] {
            for (const char* k : {"autoAlgorithm", "autoSnapNeutral", "autoShadowClip", "autoHighlightClip", "autoShadow", "autoMidtone", "autoHighlight"})
                settings.remove(QLatin1String(k));
        };
        clear();
        const auto cleanup = qScopeGuard([&] { clear(); });
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(200, 30, false)->session();
        const auto band = [&](int x, int w, img::Rgba8 color) { s->doc().layer(0).pixels.fillRect({x, 0, w, 30}, color); };
        band(0, 2, {0, 0, 0, 255});
        band(2, 44, {42, 60, 75, 255});
        band(46, 108, {90, 130, 180, 255});
        band(154, 42, {166, 192, 230, 255});
        band(196, 4, {255, 255, 255, 255});
        s->pixelsChanged(QRect(0, 0, 200, 30));
        s->commit(QStringLiteral("Test"));
        const auto original = s->render();
        const auto apply = [&](const char* id) {
            w.command(QLatin1String(id))->trigger();
            const auto result = s->render();
            s->undo();
            return result;
        };
        const auto factory = apply("image.autoColor");
        QVERIFY(factory != original);
        QCOMPARE(s->render(), original);
        // Une autre méthode est enregistrée pour le bouton Auto. Chaque commande conserve la sienne.
        settings.setValue(QStringLiteral("autoAlgorithm"), int(img::AutoLevels::Contrast));
        settings.setValue(QStringLiteral("autoShadow"), QStringLiteral("#0c1722"));
        settings.setValue(QStringLiteral("autoHighlight"), QStringLiteral("#dee9f4"));
        settings.setValue(QStringLiteral("autoMidtone"), QStringLiteral("#bf8060"));
        settings.setValue(QStringLiteral("autoShadowClip"), 1.5);
        settings.setValue(QStringLiteral("autoHighlightClip"), 2.5);
        settings.setValue(QStringLiteral("autoSnapNeutral"), false);
        const auto tone = apply("image.autoTone");
        const auto contrast = apply("image.autoContrast");
        QCOMPARE(tone.pixelColor(10, 10), QColor(12, 23, 34));
        QCOMPARE(tone.pixelColor(160, 10), QColor(222, 233, 244));
        QCOMPARE(contrast.pixelColor(10, 10).red(), 12);
        QVERIFY(contrast.pixelColor(10, 10).green() > 23);
        QCOMPARE(contrast.pixelColor(160, 10).blue(), 244);
        QVERIFY(contrast != tone);
        QCOMPARE(apply("image.autoColor"), tone);
        settings.setValue(QStringLiteral("autoAlgorithm"), int(img::AutoLevels::Color));
        settings.setValue(QStringLiteral("autoSnapNeutral"), true);
        QCOMPARE(apply("image.autoTone"), tone);
        QCOMPARE(apply("image.autoContrast"), contrast);
        const auto color = apply("image.autoColor");
        QVERIFY(color.pixelColor(100, 10) != tone.pixelColor(100, 10));
        settings.setValue(QStringLiteral("autoMidtone"), QStringLiteral("#808080"));
        QVERIFY(color != apply("image.autoColor"));
        // Un écrêtage de 1,5 % doit préserver les hautes lumières qui occupent 2 % de la mire.
        settings.setValue(QStringLiteral("autoHighlightClip"), 1.5);
        const auto less = apply("image.autoTone");
        QCOMPARE(less.pixelColor(10, 10), tone.pixelColor(10, 10));
        QVERIFY(less.pixelColor(160, 10).red() < 222);
        QCOMPARE(s->render(), original);
        clear();
        QCOMPARE(apply("image.autoColor"), factory);
    }

    // Niveaux et Courbes › Auto et Options… (options de correction automatique des couleurs)
    void autoOptions()
    {
        for (const char* k : {"autoAlgorithm", "autoSnapNeutral", "autoShadowClip", "autoHighlightClip", "autoShadow", "autoMidtone", "autoHighlight"})
            QSettings().remove(QStringLiteral("adjust/") + QLatin1String(k));
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 20, 30}, {60, 80, 100, 255});
        d.layer(0).pixels.fillRect({20, 0, 20, 30}, {200, 150, 120, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        const auto left = [&] { return d.layer(0).pixels.pixel(5, 5); };
        const auto right = [&] { return d.layer(0).pixels.pixel(30, 5); };
        // Sans choix enregistré, Auto prend la luminosité et le contraste : la même courbe pour les trois couches
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { dlg->reject(); });
            QTimer::singleShot(0, [&] {
                auto* options = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(options && options->objectName() == QStringLiteral("autoOptions"));
                const auto closeOptions = qScopeGuard([options] { options->reject(); });
                QVERIFY(options->findChild<QRadioButton*>(QStringLiteral("autoAlgorithm3"))->isChecked());
            });
            QTest::mouseClick(dlg->findChild<QPushButton*>(QStringLiteral("levelsAuto")), Qt::LeftButton, Qt::AltModifier);
            QTest::mouseClick(dlg->findChild<QPushButton*>(QStringLiteral("levelsAuto")), Qt::LeftButton); // relâche aussi Alt
            QTRY_VERIFY(left() != (img::Rgba8{60, 80, 100, 255}));
            QVERIFY(left().r < left().g && left().g < left().b);
        });
        w.command(QStringLiteral("image.adjustments.levels"))->trigger();
        QCOMPARE(left(), (img::Rgba8{60, 80, 100, 255}));
        // Contraste par couche : chaque couche s'étire, la gauche devient noire et la droite blanche
        QSettings().setValue(QStringLiteral("adjust/autoAlgorithm"), int(img::AutoLevels::Tone));
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto closeAnyway = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            dlg->findChild<QPushButton*>(QStringLiteral("levelsAuto"))->click();
            QTRY_COMPARE(left(), (img::Rgba8{0, 0, 0, 255}));
            QCOMPARE(right(), (img::Rgba8{255, 255, 255, 255}));
            // Options… : contraste monochrome en direct ; Annuler revient au résultat d'avant
            QTimer::singleShot(0, [&] {
                auto* options = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(options && options->objectName() == QStringLiteral("autoOptions"));
                const auto closeOptions = qScopeGuard([options] {
                    if (options->isVisible()) options->reject();
                });
                QVERIFY(options->findChild<QRadioButton*>(QStringLiteral("autoAlgorithm3"))->isEnabled());
                QVERIFY(options->findChild<QRadioButton*>(QStringLiteral("autoAlgorithm1"))->isChecked());
                if (qEnvironmentVariableIsSet("IMAGINE_CAPTURES"))
                    options->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/options-auto.png"));
                options->findChild<QRadioButton*>(QStringLiteral("autoAlgorithm0"))->click();
                QTRY_VERIFY(left().g > 20);
                options->reject();
            });
            QTest::mouseClick(dlg->findChild<QPushButton*>(QStringLiteral("levelsAuto")), Qt::LeftButton, Qt::AltModifier);
            QTRY_COMPARE(left(), (img::Rgba8{0, 0, 0, 255}));
            // Options… : cible des ombres gris 40, enregistrée par défaut
            QTimer::singleShot(0, [&] {
                auto* options = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(options);
                const auto closeOptions = qScopeGuard([options] {
                    if (options->isVisible()) options->reject();
                });
                static_cast<ColorSwatch*>(options->findChild<QPushButton*>(QStringLiteral("autoShadow")))->setColor(QColor(40, 40, 40));
                QTRY_COMPARE(left(), (img::Rgba8{40, 40, 40, 255}));
                options->findChild<QCheckBox*>(QStringLiteral("autoSave"))->setChecked(true);
                options->accept();
            });
            dlg->findChild<QPushButton*>(QStringLiteral("levelsAutoOptions"))->click();
            // Alt+P bascule l'aperçu, même depuis un champ (PhotoCraft #25745)
            auto* preview = dlg->findChild<QCheckBox*>(QStringLiteral("preview"));
            auto* field = dlg->findChild<QSpinBox*>();
            QVERIFY(preview && preview->isChecked() && field);
            dlg->activateWindow();
            QTRY_COMPARE(QApplication::activeWindow(), dlg);
            field->setFocus();
            QTest::keyClick(field, Qt::Key_P, Qt::AltModifier);
            QVERIFY(!preview->isChecked());
            QTest::keyClick(field, Qt::Key_P, Qt::AltModifier);
            QVERIFY(preview->isChecked());
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.levels"))->trigger();
        QCOMPARE(left(), (img::Rgba8{40, 40, 40, 255}));
        s->undo();
        // Courbes › Auto : les options enregistrées valent aussi ici
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto closeAnyway = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            QTimer::singleShot(0, dlg, [&] {
                auto* options = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(options && options->objectName() == QStringLiteral("autoOptions"));
                options->reject();
            });
            QTest::mouseClick(dlg->findChild<QPushButton*>(QStringLiteral("curvesAuto")), Qt::LeftButton, Qt::AltModifier);
            QTest::mouseClick(dlg->findChild<QPushButton*>(QStringLiteral("curvesAuto")), Qt::LeftButton);
            QTRY_COMPARE(left(), (img::Rgba8{40, 40, 40, 255}));
            QCOMPARE(right(), (img::Rgba8{255, 255, 255, 255}));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.curves"))->trigger();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Courbes"));
        s->undo();
        // Rechercher les couleurs claires et foncées : le choix enregistré avant cet algorithme portait le numéro de Couleur automatique
        QSettings().setValue(QStringLiteral("adjust/autoAlgorithm"), int(img::AutoLevels::Color));
        for (const bool whole : {true, false}) {
            if (!whole) s->selectChannel(0, false);
            QTimer::singleShot(0, [&, whole] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto closeAnyway = qScopeGuard([dlg] { dlg->reject(); });
                QTimer::singleShot(0, dlg, [&, whole] {
                    auto* options = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    QVERIFY(options && options->objectName() == QStringLiteral("autoOptions"));
                    const auto* choice = options->findChild<QRadioButton*>(QStringLiteral("autoAlgorithm2"));
                    QCOMPARE(choice->isChecked(), whole); // une seule couche n'a pas de couleurs à comparer
                    QCOMPARE(choice->isEnabled(), whole);
                    options->reject();
                });
                QTest::mouseClick(dlg->findChild<QPushButton*>(QStringLiteral("levelsAuto")), Qt::LeftButton, Qt::AltModifier);
            });
            w.command(QStringLiteral("image.adjustments.levels"))->trigger();
        }
        s->selectChannel(-1, false);
        QSettings().setValue(QStringLiteral("adjust/autoAlgorithm"), int(img::AutoLevels::Tone));
        w.command(QStringLiteral("image.autoTone"))->trigger();
        QCOMPARE(left(), (img::Rgba8{40, 40, 40, 255}));
        QCOMPARE(right(), (img::Rgba8{255, 255, 255, 255}));
        for (const char* k : {"autoAlgorithm", "autoSnapNeutral", "autoShadowClip", "autoHighlightClip", "autoShadow", "autoMidtone", "autoHighlight"})
            QSettings().remove(QStringLiteral("adjust/") + QLatin1String(k));
    }

    // Courbes au crayon : un trait horizontal en haut met tout au blanc ; Lisser ; retour aux points
    void curvePresetFiles()
    {
        using Space = img::Adjustment::ToneSpace;
        const auto decode = [](const QByteArray& values) {
            return curvepresets::decode("{\"photoCraftCurvePreset\":1,\"curves\":{" + values + "}}", QStringLiteral("Essai"));
        };
        QVERIFY(!decode(""));
        QVERIFY(!decode("\"points\":[[0,0],[1,300]]"));
        QVERIFY(!decode("\"red\":[[0,0],[1,1]],\"cyan\":[[0,0],[1,1]]"));
        QVERIFY(!decode("\"pencil\":true,\"points\":[0,128,255]"));
        QVERIFY(!decode("\"points\":[[20,0],[20.1,150]]"));
        QVERIFY(!curvepresets::decode(QByteArray((1 << 20) + 1, ' '), "Essai"));
        const auto sorted = decode("\"red\":[[255,255],[43,22.12],[0,0],[43,37.25]]");
        QVERIFY(sorted);
        const auto& points = sorted->adjustment.curveChannels[0];
        QCOMPARE(points.size(), size_t(3));
        QVERIFY(std::abs(points[1].second * 255 - 37.25) < .001);
        QVERIFY(curvepresets::adapt(sorted->adjustment, Space::Rgb, 2));
        QVERIFY(!curvepresets::adapt(sorted->adjustment, Space::Rgb, 1));
        QVERIFY(!curvepresets::adapt(sorted->adjustment, Space::Lab, 14));
        const auto plain = decode("\"points\":[[0,0],[90,155],[255,255]]");
        QVERIFY(plain && curvepresets::adapt(plain->adjustment, Space::Rgb, 1));
        QVERIFY(!curvepresets::adapt(plain->adjustment, Space::Rgb, 2));
        for (const auto space : {Space::Rgb, Space::Cmyk, Space::Lab}) {
            for (const bool pencil : {false, true}) {
                img::Adjustment a{.kind = img::Adjustment::Kind::Curves, .toneSpace = space};
                a.curveChannels[0] = {{0.f, 0.f}, {.4f, .6f}, {1.f, 1.f}};
                if (space == Space::Cmyk) a.curveBlack = {{0.f, 1.f}, {1.f, 0.f}};
                if (pencil) img::setCurvesPencil(a, true);
                const auto bytes = curvepresets::encode({QStringLiteral("Été"), a});
                const auto other = curvepresets::decode(bytes, {});
                QVERIFY(other);
                QCOMPARE(other->name, QStringLiteral("Été"));
                QCOMPARE(other->adjustment.toneSpace, space);
                QCOMPARE(other->adjustment.curvePencil, pencil);
                QCOMPARE(curvepresets::encode(*other), bytes);
            }
        }
        // Un dossier facultatif permet aussi de vérifier les fichiers produits par PhotoCraft.
        if (const auto folder = qEnvironmentVariable("IMAGINE_PCRV_CORPUS"); !folder.isEmpty()) {
            QDir source(folder);
            const auto paths = source.entryList({QStringLiteral("*.pcrv")}, QDir::Files, QDir::Name);
            QVERIFY(!paths.isEmpty());
            const auto out = qEnvironmentVariable("IMAGINE_CAPTURES");
            for (const auto& path : paths) {
                QFile f(source.filePath(path));
                QVERIFY(f.open(QIODevice::ReadOnly));
                const auto preset = curvepresets::decode(f.readAll(), path);
                QVERIFY2(preset, qPrintable(path));
                const auto bytes = curvepresets::encode(*preset);
                QVERIFY(!bytes.isEmpty());
                if (out.isEmpty()) continue;
                QFile dest(QDir(out).filePath(path));
                QVERIFY(dest.open(QIODevice::WriteOnly | QIODevice::NewOnly));
                QCOMPARE(dest.write(bytes), bytes.size());
            }
        }
    }

    void adjustmentPresetFiles()
    {
        const bool previousDialogs = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restoreDialogs = qScopeGuard([&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previousDialogs); });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        MainWindow w;
        w.resize(1350, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* session = w.newDocument(80, 60, false)->session();
        session->doc().layer(0).pixels.fillRect({0, 0, 80, 60}, {145, 68, 109, 255});
        session->pixelsChanged(QRect(0, 0, 80, 60));
        session->commit(QStringLiteral("Remplir"));
        const auto initial = session->render();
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
        using Kind = img::Adjustment::Kind;
        struct Case {
            Kind kind;
            const char *key, *prefix, *ext, *command;
            int fields, count;
        };
        for (const auto& test : {
                 Case{Kind::ChannelMixer, "channelMixer/rgb", "mixerPreset", ".cha", "channelMixer", 4, 8},
                 Case{Kind::HueSaturation, "hueSaturation/presets", "huePreset", ".ahu", "hueSaturation", 3, 13},
                 Case{Kind::BlackWhite, "blackWhite/presets", "bwPreset", ".blw", "blackWhite", 8, 14},
                 Case{Kind::Exposure, "exposure/presets", "exposurePreset", ".eap", "exposure", 3, 6},
                 Case{Kind::SelectiveColor, "selectiveColor/presets", "selectivePreset", ".asv", "selectiveColor", 4, 2}}) {
            const bool mixer = test.kind == Kind::ChannelMixer, selective = test.kind == Kind::SelectiveColor;
            const bool hue = test.kind == Kind::HueSaturation, bw = test.kind == Kind::BlackWhite;
            const auto key = QString::fromLatin1(test.key);
            const auto prefix = QString::fromLatin1(test.prefix);
            const auto ext = QString::fromLatin1(test.ext);
            const auto path = dir.filePath(QStringLiteral("Essai") + ext);
            const auto copy = dir.filePath(QStringLiteral("Copie") + ext);
            QSettings settings;
            const auto previous = settings.value(key);
            settings.remove(key);
            const auto cleanup = qScopeGuard([&] {
                if (previous.isValid()) settings.setValue(key, previous);
                else settings.remove(key);
            });
            const auto data = [&]() -> std::vector<uint8_t> {
                img::Adjustment a{.kind = test.kind};
                if (mixer) {
                    a.mixer = {{{.90f, -.17f, .21f, -.13f}, {.28f, .40f, .65f, -.01f}, {.88f, -.02f, 1.11f, .02f}}};
                    return img::writeCha(a);
                }
                if (selective) {
                    a.relative = false;
                    a.selective[0] = {-18, 8, 39, 12};
                    a.selective[7] = {23, -10, -71, 5};
                    a.selective[8] = {1, 21, -22, 89};
                    return img::writeAsv(a);
                }
                if (hue) {
                    a.hue = -43;
                    a.saturation = 12;
                    a.lightness = 5;
                    a.hueHidden = {215, 33, -7};
                    a.ranges[0].bounds = {-49, -12, 14, 42};
                    a.ranges[0].hue = -120;
                    a.ranges[5].saturation = 14;
                    return img::writeAhu(a);
                }
                if (bw) {
                    a.bwWeights = {-23, 167, 42, 19, 10, 102};
                    a.bwTint = true;
                    a.tintColor = {.25f, .75f, .5f};
                    return img::writeBlw(a);
                }
                return img::writeEap({.kind = Kind::Exposure, .exposure = -1.501f, .offset = .12503f, .gamma = 2.504f});
            };
            const auto raw = data();
            QVERIFY(!raw.empty());
            const QByteArray bytes(reinterpret_cast<const char*>(raw.data()), qsizetype(raw.size()));
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write(bytes), bytes.size());
            file.close();
            auto* command = w.command(QStringLiteral("image.adjustments.") + QString::fromLatin1(test.command));
            QTimer::singleShot(0, &w, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                const auto close = qScopeGuard([&] { dialog->reject(); });
                auto* names = dialog->findChild<QComboBox*>(prefix);
                auto* remove = dialog->findChild<QAction*>(prefix + QStringLiteral("Delete"));
                auto* load = dialog->findChild<QAction*>(prefix + QStringLiteral("Load"));
                auto* save = dialog->findChild<QAction*>(prefix + QStringLiteral("Save"));
                const auto fields = dialog->findChildren<QDoubleSpinBox*>();
                QVERIFY(names && remove && load && save && !remove->isEnabled());
                QCOMPARE(fields.size(), test.fields);
                QCOMPARE(names->count(), test.count);
                QCOMPARE(names->currentIndex(), 0);
                if (hue) {
                    names->setCurrentIndex(6);
                    QVERIFY(dialog->findChild<QCheckBox*>("colorize")->isChecked());
                    QCOMPARE(fields[0]->value(), 215.);
                    QCOMPARE(fields[1]->value(), 25.);
                } else if (bw) {
                    names->setCurrentIndex(6);
                    QCOMPARE(fields[0]->value(), -40.);
                    QCOMPARE(fields[1]->value(), 235.);
                    QCOMPARE(fields[5]->value(), -107.);
                    QVERIFY(!fields[6]->isEnabled());
                } else if (!selective) {
                    names->setCurrentIndex(1);
                    QCOMPARE(fields[0]->value(), mixer ? -70. : -1.);
                }
                if (mixer) {
                    QVERIFY(dialog->findChild<QCheckBox*>("monochrome")->isChecked());
                    QCOMPARE(fields[1]->value(), 200.);
                    QCOMPARE(fields[2]->value(), -30.);
                }
                fields[0]->setValue(3);
                QCOMPARE(names->currentText(), QStringLiteral("Personnalisé"));
                choose(path);
                load->trigger();
                QCOMPARE(names->currentText(), QStringLiteral("Essai"));
                if (mixer) {
                    QVERIFY(!dialog->findChild<QCheckBox*>("monochrome")->isChecked());
                    QCOMPARE(fields[0]->value(), 90.);
                    dialog->findChild<QComboBox*>("output")->setCurrentIndex(2);
                    QCOMPARE(fields[2]->value(), 111.);
                    QCOMPARE(fields[3]->value(), 2.);
                    QCOMPARE(names->currentText(), QStringLiteral("Essai"));
                } else if (hue) {
                    QVERIFY(!dialog->findChild<QCheckBox*>("colorize")->isChecked());
                    QCOMPARE(fields[0]->value(), -43.);
                    auto* range = dialog->findChild<QComboBox*>("range");
                    range->setCurrentIndex(6);
                    QCOMPARE(fields[1]->value(), 14.);
                    range->setCurrentIndex(1);
                    QCOMPARE(fields[0]->value(), -120.);
                    QCOMPARE(names->currentText(), QStringLiteral("Essai"));
                } else if (bw) {
                    QVERIFY(dialog->findChild<QCheckBox*>("tint")->isChecked());
                    QCOMPARE(fields[0]->value(), -23.);
                    QCOMPARE(fields[5]->value(), 102.);
                    QVERIFY(fields[6]->isEnabled());
                    QCOMPARE(fields[6]->value(), 150.);
                    QCOMPARE(fields[7]->value(), 67.);
                } else if (selective) {
                    QVERIFY(dialog->findChild<QRadioButton*>("absolute")->isChecked());
                    QCOMPARE(fields[0]->value(), -18.);
                    dialog->findChild<QComboBox*>("colors")->setCurrentIndex(8);
                    QCOMPARE(fields[2]->value(), -22.);
                    QCOMPARE(fields[3]->value(), 89.);
                    QCOMPARE(names->currentText(), QStringLiteral("Essai"));
                } else {
                    QCOMPARE(fields[0]->value(), -1.5);
                    QCOMPARE(fields[1]->value(), .125);
                    QCOMPARE(fields[2]->value(), 2.5);
                }
                if (qEnvironmentVariableIsSet("IMAGINE_CAPTURES"))
                    dialog->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QLatin1Char('/') + prefix + QStringLiteral(".png"));
                choose(copy);
                save->trigger();
                QCOMPARE(names->currentText(), QStringLiteral("Copie"));
                QVERIFY(remove->isEnabled());
                remove->trigger();
                QCOMPARE(names->currentText(), QStringLiteral("Personnalisé"));
                QVERIFY(!remove->isEnabled());
                if (bw) {
                    names->setCurrentIndex(0);
                    QCOMPARE(fields[0]->value(), 40.);
                    QVERIFY(!fields[6]->isEnabled());
                    dialog->findChild<QPushButton*>("bwAuto")->click();
                    QCOMPARE(names->currentText(), QStringLiteral("Personnalisé"));
                }
            });
            command->trigger();
            QCOMPARE(session->render(), initial);
            QFile result(copy);
            QVERIFY(result.open(QIODevice::ReadOnly));
            QCOMPARE(result.readAll(), bytes);
            QCOMPARE(settings.value(key).toList().size(), 1);
            auto* panel = w.findChild<ActionsPanel*>();
            QVERIFY(panel);
            auto sets = ActionsPanel::defaultSets();
            sets[0].actions.push_back(img::Action{.name = "Essai"});
            panel->setSets(std::move(sets));
            panel->select({0, 0, -1});
            panel->startRecording();
            QTimer::singleShot(0, &w, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
                auto* names = dialog->findChild<QComboBox*>(prefix);
                QCOMPARE(names->count(), test.count + 1);
                names->setCurrentIndex(names->findText(QStringLiteral("Essai")));
                dialog->accept();
            });
            command->trigger();
            panel->stop();
            const auto adjusted = session->render();
            QVERIFY(adjusted != initial);
            session->undo();
            settings.remove(key);
            QCOMPARE(session->render(), initial);
            panel->select({0, 0, -1});
            panel->play();
            QCOMPARE(session->render(), adjusted);
            session->undo();
            QCOMPARE(session->render(), initial);
        }
    }

    void levelsPresetMenu()
    {
        const bool previousDialogs = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restoreDialogs = qScopeGuard([&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previousDialogs); });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto key = QStringLiteral("levels/presets");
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
        const auto initial = session->render();
        img::LevelRecords levels{};
        levels[0].gamma = 1.56f;
        levels[1].inBlack = 45 / 255.f;
        levels[2].outWhite = 121 / 255.f;
        levels[3].gamma = .62f;
        const auto raw = img::writeAlv(levels);
        const QByteArray bytes(reinterpret_cast<const char*>(raw.data()), qsizetype(raw.size()));
        const auto path = dir.filePath(QStringLiteral("Lumière.alv"));
        const auto copy = dir.filePath(QStringLiteral("Copie.alv"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(bytes), bytes.size());
        file.close();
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
        auto* command = w.command(QStringLiteral("image.adjustments.levels"));
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { dialog->reject(); });
            auto* names = dialog->findChild<QComboBox*>("levelsPreset");
            auto* remove = dialog->findChild<QAction*>("levelsPresetDelete");
            auto* load = dialog->findChild<QAction*>("levelsPresetLoad");
            auto* save = dialog->findChild<QAction*>("levelsPresetSave");
            auto* channel = dialog->findChild<QComboBox*>("channel");
            auto* gamma = dialog->findChild<QDoubleSpinBox*>();
            QVERIFY(names && remove && load && save && !remove->isEnabled() && gamma && channel);
            QCOMPARE(names->count(), 10);
            QCOMPARE(names->currentIndex(), 0);
            names->setCurrentIndex(5);
            QCOMPARE(gamma->value(), 1.6);
            gamma->setValue(1.7);
            QCOMPARE(names->currentText(), QStringLiteral("Personnalisé"));
            choose(path);
            load->trigger();
            QCOMPARE(names->currentText(), QStringLiteral("Lumière"));
            QCOMPARE(gamma->value(), 1.56);
            channel->setCurrentIndex(3);
            QCOMPARE(gamma->value(), .62);
            QCOMPARE(names->currentText(), QStringLiteral("Lumière"));
            if (qEnvironmentVariableIsSet("IMAGINE_CAPTURES"))
                dialog->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/niveaux.png"));
            choose(copy);
            save->trigger();
            QCOMPARE(names->currentText(), QStringLiteral("Copie"));
            QVERIFY(remove->isEnabled());
            remove->trigger();
            QCOMPARE(names->currentText(), QStringLiteral("Personnalisé"));
            QVERIFY(QFileInfo::exists(copy));
            QVERIFY(!remove->isEnabled());
        });
        command->trigger();
        QCOMPARE(session->render(), initial);
        QFile result(copy);
        QVERIFY(result.open(QIODevice::ReadOnly));
        QCOMPARE(result.readAll(), bytes);
        QCOMPARE(settings.value(key).toList().size(), 1);
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        auto sets = ActionsPanel::defaultSets();
        sets[0].actions.push_back(img::Action{.name = "Niveaux"});
        panel->setSets(std::move(sets));
        panel->select({0, 0, -1});
        panel->startRecording();
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            auto* names = dialog->findChild<QComboBox*>("levelsPreset");
            QCOMPARE(names->count(), 11);
            names->setCurrentIndex(names->findText(QStringLiteral("Lumière")));
            QCOMPARE(dialog->findChild<QDoubleSpinBox*>()->value(), 1.56);
            dialog->accept();
        });
        command->trigger();
        panel->stop();
        const auto adjusted = session->render();
        QVERIFY(adjusted != initial);
        const auto color = adjusted.pixelColor(10, 10);
        QVERIFY(color.red() != color.green() && color.blue() != color.red());
        session->undo();
        settings.remove(key);
        QCOMPARE(session->render(), initial);
        panel->select({0, 0, -1});
        panel->play();
        QCOMPARE(session->render(), adjusted);
        session->undo();
        QCOMPARE(session->render(), initial);
    }
};

static const UiTestsIn<UiTest09> registered;

#include "test_09.moc"

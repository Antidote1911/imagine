#include "common.h"

class UiTest07 : public UiTests {
    Q_OBJECT
private slots:
    // Ctrl + glisser sur une tangente que la Plume montre (Sélection directe le temps du geste) : le tracé continue (PhotoCraft #24011)
    void penCtrlDragsShownHandle_data()
    {
        QTest::addColumn<QPoint>("from");
        QTest::addColumn<int>("knot");
        QTest::addColumn<bool>("out");
        QTest::newRow("sortie du dernier point") << QPoint(180, 140) << 1 << true;
        QTest::newRow("entrée du dernier point") << QPoint(140, 60) << 1 << false;
        QTest::newRow("sortie du point d'avant") << QPoint(80, 60) << 0 << true;
    }
    void penCtrlDragsShownHandle()
    {
        QFETCH(QPoint, from);
        QFETCH(int, knot);
        QFETCH(bool, out);
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(320, 220, true);
        Session* s = c->session();
        c->zoomActual();
        c->centerOn({160, 110});
        w.setTool(Tool::Pen);
        w.tools().penShape = false;
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint a, QPoint b, Qt::KeyboardModifiers m = {}) {
            if (m & Qt::ControlModifier) QTest::keyPress(c, Qt::Key_Control);
            QTest::mousePress(c, Qt::LeftButton, m, a);
            QMouseEvent e(QEvent::MouseMove, b, c->mapToGlobal(b), Qt::NoButton, Qt::LeftButton, m);
            QApplication::sendEvent(c, &e);
            QTest::mouseRelease(c, Qt::LeftButton, m, b);
            if (m & Qt::ControlModifier) QTest::keyRelease(c, Qt::Key_Control);
            QTest::qWait(QApplication::doubleClickInterval() + 20);
        };
        drag(at(60, 100), at(80, 60));
        drag(at(160, 100), at(180, 140));
        const QPoint to = from + QPoint(0, 12);
        drag(at(from.x(), from.y()), at(to.x(), to.y()), Qt::ControlModifier);
        drag(at(260, 180), at(260, 180));
        const img::Path& path = s->paths().front().path;
        QCOMPARE(path.subpaths.size(), size_t(1));
        const auto& knots = path.subpaths.front().knots;
        QCOMPARE(knots.size(), size_t(3));
        const img::Knot& k = knots[static_cast<size_t>(knot)];
        const img::PathPoint moved = out ? k.out : k.in;
        QCOMPARE(QPointF(moved.x, moved.y), QPointF(to));
        QCOMPARE(QPointF(knots[2].anchor.x, knots[2].anchor.y), QPointF(260, 180));
    }

    // Correcteurs : la réparation se calcule à part. Le trait suivant n'attend pas, et annuler, enregistrer ou fermer pendant le
    // calcul trouve tous les traits dans l'historique, avec les pixels d'un calcul sur place
    // Échap pendant un trait que PhotoCraft ne garde pas (stylet, aérographe, et les outils autres que le Pinceau, le Crayon, la
    // Gomme, le Tampon de duplication, la Goutte d'eau et la Forme d'historique artistique) : le document redevient celui d'avant l'appui, sans étape, et le relâchement ne fait rien
    void escapeDropsStroke_data()
    {
        QTest::addColumn<Tool>("tool");
        QTest::addColumn<QString>("how");
        const auto row = [](const char* name, Tool tool, const char* how = "") { QTest::newRow(name) << tool << QString::fromUtf8(how); };
        row("Pinceau au stylet", Tool::Brush, "stylet");
        row("Crayon au stylet", Tool::Pencil, "stylet");
        row("Pinceau, aérographe", Tool::Brush, "aérographe");
        row("Pinceau lissé au stylet", Tool::Brush, "stylet lissé");
        row("Pinceau sur un texte : son calque neuf", Tool::Brush, "stylet texte");
        row("Pinceau au stylet, couche alpha", Tool::Brush, "stylet alpha");
        row("Pinceau au stylet, masque", Tool::Brush, "stylet masque");
        row("Pinceau au stylet, 16 bits", Tool::Brush, "stylet 16");
        row("Gomme au stylet", Tool::Eraser, "stylet");
        row("Gomme, aérographe", Tool::Eraser, "aérographe");
        row("Tampon de duplication au stylet", Tool::CloneStamp, "stylet");
        row("Tampon de motif", Tool::PatternStamp);
        row("Pinceau mélangeur", Tool::MixerBrush);
        row("Pinceau mélangeur lissé", Tool::MixerBrush, "lissé");
        row("Remplacement de couleur au stylet", Tool::ColorReplacement, "stylet");
        row("Densité − au stylet", Tool::Dodge, "stylet"); // à la souris, le trait reste (PhotoCraft #33505)
        row("Densité +", Tool::Burn);
        row("Goutte d'eau au stylet", Tool::Blur, "stylet");
        row("Doigt", Tool::Smudge);
        row("Correcteur au stylet", Tool::Healing, "stylet"); // à la souris, le trait reste (PhotoCraft #33996)
        row("Correcteur localisé", Tool::SpotHealing);
        row("Retirer", Tool::Remove);
        row("Pinceau de réglage", Tool::AdjustmentBrush);
    }
    void escapeDropsStroke()
    {
        QFETCH(Tool, tool);
        QFETCH(QString, how);
        const auto is = [&](const char* word) { return how.contains(QString::fromUtf8(word)); };
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        img::Document doc(200, 120);
        doc.addLayer("Photo");
        for (int y = 0; y < 120; ++y)
            for (int x = 0; x < 200; ++x) doc.layer(0).pixels.fillRect({x, y, 1, 1}, {static_cast<uint8_t>(60 + (x * 37 + y * 11) % 130), static_cast<uint8_t>(90 + (x * 5 + y * 53) % 90), 40, 255});
        if (is("16")) QVERIFY(img::convertDepth(doc, img::SampleType::U16, false, "Arrière-plan", "Calque"));
        doc.layer(0).background = is("fond");
        CanvasWidget* canvas = w.addDocument(std::move(doc), {});
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        QVERIFY(s->fill(img::Rgba8{200, 120, 60, 128}, {}, QStringLiteral("Remplir")));
        img::Document& d = s->doc();
        if (is("texte")) {
            d.layer(0).text = std::make_shared<img::TextContent>();
            w.tools().createNewLayerWhenBrushing = true;
        }
        if (is("alpha")) {
            d.channels.push_back({});
            d.channels.back().plane = img::LayerMask(0);
            s->selectChannel(img::alphaBase(d), false);
        }
        if (is("masque")) {
            d.layer(0).mask = img::LayerMask(255);
            s->setEditingMask(true);
        }
        w.setTool(tool);
        w.tools().foreground = Qt::red;
        w.tools().background = Qt::green;
        if (is("masque") || is("alpha")) w.tools().foreground = is("alpha") ? Qt::white : Qt::black;
        img::BrushSettings& b = tool == Tool::AdjustmentBrush ? w.tools().adjustmentBrush.brush : w.tools().activeBrush();
        b.size = 24;
        b.smoothing.enabled = is("lissé");
        b.smoothing.amount = is("lissé") ? 0.8f : 0;
        b.buildUp = is("aérographe");
        CloneSlot& slot = w.tools().clone.slot();
        slot.owner = s;
        slot.source = QPointF(150, 90);
        slot.offset.reset();
        w.tools().heal.offset.reset();
        w.tools().heal.usePattern = false;
        const auto load = w.tools().mixerState.reservoir;
        canvas->setFocus();

        const bool pen = is("stylet");
        const auto send = [&](QEvent::Type type, double x) {
            const QPoint at = canvas->fromDoc({x, 40}).toPoint();
            const bool up = type == QEvent::TabletRelease;
            if (pen) {
                QTabletEvent event(type, QPointingDevice::primaryPointingDevice(), at, canvas->mapToGlobal(QPointF(at)), up ? 0 : 0.8, 0, 0, 0, 0, 0, {},
                                   type == QEvent::TabletMove ? Qt::NoButton : Qt::LeftButton, up ? Qt::NoButton : Qt::LeftButton);
                QApplication::sendEvent(canvas, &event);
            } else if (type == QEvent::TabletPress) QTest::mousePress(canvas, Qt::LeftButton, {}, at);
            else if (up) QTest::mouseRelease(canvas, Qt::LeftButton, {}, at);
            else QTest::mouseMove(canvas, at);
        };
        const auto shown = [&] {
            std::vector<uint8_t> px(200 * 120 * 4);
            d.composite(d.bounds(), px.data(), 200 * 4);
            return px;
        };
        const img::Document before = d;
        const std::vector<uint8_t> picture = shown();
        const int step = s->history().index(), states = s->history().count(), active = d.active();
        const bool modified = s->isModified();
        const auto intact = [&] {
            const std::optional<img::Rect> area = img::paintedArea(before, d);
            return area && area->empty() && d.active() == active && d.layer(0).background == before.layer(0).background && d.layer(0).name == before.layer(0).name &&
                   shown() == picture && s->history().index() == step && s->history().count() == states && s->isModified() == modified;
        };
        QVERIFY(intact());
        const auto draw = [&] {
            send(QEvent::TabletPress, 30);
            QVERIFY(canvas->isStroking());
            for (const double x : {50, 80, 110}) send(QEvent::TabletMove, x);
            QVERIFY(canvas->isStroking());
        };
        draw();
        if (tool != Tool::Remove) QTRY_VERIFY(!intact()); // le trait est bien dans le document (l'aperçu du Correcteur a un minuteur)
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isStroking());
        QVERIFY(intact());
        QVERIFY(!slot.offset && !w.tools().heal.offset && w.tools().mixerState.reservoir == load);
        QCOMPARE(canvas->removeWaiting(), 0);
        send(QEvent::TabletMove, 150);
        send(QEvent::TabletRelease, 150);
        QTest::qWait(60); // aérographe, lissage, aperçu : plus rien n'avance
        QVERIFY(intact());
        // Le trait suivant se peint et fait son étape
        draw();
        send(QEvent::TabletRelease, 110);
        s->finishLate();
        QCOMPARE(s->history().index(), step + 1);
        QVERIFY(shown() != picture || tool == Tool::HistoryBrush || is("alpha")); // une couche alpha ne change pas l'image
        s->undo();
        QVERIFY(shown() == picture);
    }

    // Le trait d'un Correcteur abandonné par-dessus un autre qui se répare encore : celui-là prend sa place, le second ne laisse rien
    void escapeKeepsPendingHealing()
    {
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        img::Document doc(1600, 1000);
        doc.addLayer("Photo");
        for (int y = 0; y < 1000; y += 8)
            for (int x = 0; x < 1600; x += 8) doc.layer(0).pixels.fillRect({x, y, 8, 8}, {static_cast<uint8_t>(60 + (x * 37 + y * 11) % 130), static_cast<uint8_t>(90 + (x * 5 + y * 53) % 90), 40, 255});
        CanvasWidget* canvas = w.addDocument(std::move(doc), {});
        QTRY_VERIFY(canvas->width() > 100);
        canvas->fitToWindow();
        Session* s = canvas->session();
        w.setTool(Tool::SpotHealing);
        w.tools().spotHeal.brush = {.size = 90, .hardness = 0.5f};
        w.tools().spotHeal.brush.smoothing.enabled = false;
        w.tools().spotHeal.allLayers = false;
        canvas->setFocus();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto stroke = [&](double y) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(400, y));
            for (int x = 500; x <= 1200; x += 100) QTest::mouseMove(canvas, at(x, y));
        };
        stroke(200);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(1200, 200));
        stroke(260);
        QVERIFY(canvas->isStroking());
        QTest::keyClick(canvas, Qt::Key_Escape);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(1200, 260));
        s->finishLate();
        QCOMPARE(s->history().index(), 1); // le premier trait seul
        const img::Document kept = s->doc();
        s->undo();
        s->redo();
        const std::optional<img::Rect> area = img::paintedArea(kept, s->doc());
        QVERIFY(area && area->empty()); // le document est bien cet état, sans rien du second
        const img::Rect touched = [&] {
            s->undo();
            return img::paintedArea(kept, s->doc()).value_or(img::Rect{});
        }();
        QVERIFY(!touched.empty());
    }

    void healingRunsApart_data()
    {
        QTest::addColumn<bool>("spot");
        QTest::newRow("Correcteur") << false;
        QTest::newRow("Correcteur localisé") << true;
    }
    void healingRunsApart()
    {
        QFETCH(bool, spot);
        const Tool tool = spot ? Tool::SpotHealing : Tool::Healing;
        const auto picture = [] {
            img::Document doc(1600, 1000);
            doc.addLayer("Photo");
            std::vector<uint8_t> row(1600 * 4);
            for (int y = 0; y < 1000; ++y) {
                for (int x = 0; x < 1600; ++x) {
                    const uint32_t n = (static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u) * 1274126177u >> 27;
                    uint8_t* p = &row[static_cast<size_t>(x) * 4];
                    p[0] = static_cast<uint8_t>(90 + x / 16 + int(n)), p[1] = static_cast<uint8_t>(120 + y / 12 + int(n) / 2), p[2] = static_cast<uint8_t>(60 + (x + y) / 30), p[3] = 255;
                }
                doc.layer(0).pixels.writeRect({0, y, 1600, 1}, row.data(), 1600 * 4);
            }
            return doc;
        };
        const auto pixels = [](const img::Document& d) {
            std::vector<uint8_t> px(1600 * 1000 * 4);
            d.layer(0).pixels.readRect({0, 0, 1600, 1000}, px.data(), 1600 * 4);
            return px;
        };
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("soin.imagine"));
        // waits : chaque trait est attendu avant le suivant, donc calculé sur le résultat du précédent
        const auto play = [&](bool waits, const std::function<void(MainWindow&, CanvasWidget*, Session*, const std::vector<int>&)>& check) {
            MainWindow w;
            w.resize(1240, 800);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            CanvasWidget* canvas = w.addDocument(picture(), path);
            Session* s = canvas->session();
            QTRY_VERIFY(canvas->width() > 100);
            canvas->fitToWindow();
            w.setTool(tool);
            img::BrushSettings b;
            b.size = 90;
            b.hardness = 0.5f;
            b.pressureSize = false;
            b.smoothing.enabled = false;
            w.tools().spotHeal.brush = w.tools().heal.brush = b;
            w.tools().spotHeal.allLayers = false;
            w.tools().heal.usePattern = false;
            w.tools().heal.sample = CloneSample::Current;
            CloneSlot& slot = w.tools().clone.slot();
            slot.owner = s;
            slot.source = QPointF(300, 700);
            w.tools().heal.aligned = true;
            w.tools().heal.offset.reset();
            const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
            std::vector<int> steps;
            for (const double y : {200.0, 260.0, 320.0}) { // chaque trait recouvre une part du précédent
                QTest::mousePress(canvas, Qt::LeftButton, {}, at(400, y));
                for (int x = 500; x <= 1200; x += 100) QTest::mouseMove(canvas, at(x, y));
                QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(1200, y));
                steps.push_back(s->history().index());
                if (waits) s->finishLate();
            }
            check(w, canvas, s, steps);
            s->finishLate();
        };
        std::vector<uint8_t> expected, first;
        play(true, [&](MainWindow&, CanvasWidget*, Session* s, const std::vector<int>&) {
            QCOMPARE(s->history().index(), 3);
            expected = pixels(s->doc());
            s->undo();
            s->undo();
            first = pixels(s->doc());
        });
        QVERIFY(!expected.empty() && first != expected);
        // Sans attendre : le même résultat, trois états
        play(false, [&](MainWindow&, CanvasWidget*, Session* s, const std::vector<int>& steps) {
            QCOMPARE(steps, (std::vector<int>{0, 0, 0})); // aucun des appuis n'a attendu
            QVERIFY(s->healing());
            QTRY_VERIFY_WITH_TIMEOUT(!s->healing(), 60000);
            QCOMPARE(s->history().index(), 3);
            QVERIFY(pixels(s->doc()) == expected);
        });
        // Annuler pendant le calcul : le dernier trait seul est annulé, et Rétablir le rend
        play(false, [&](MainWindow&, CanvasWidget* canvas, Session* s, const std::vector<int>&) {
            QVERIFY(s->healing());
            QTest::keyClick(canvas, Qt::Key_Z, Qt::ControlModifier);
            QVERIFY(!s->healing());
            QCOMPARE(s->history().index(), 2);
            s->undo();
            QVERIFY(pixels(s->doc()) == first);
            s->redo();
            s->redo();
            QVERIFY(pixels(s->doc()) == expected);
        });
        // Un état demandé au milieu d'un trait : ce trait continue sur le résultat des précédents
        play(false, [&](MainWindow&, CanvasWidget* canvas, Session* s, const std::vector<int>&) {
            const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(400, 450));
            QTest::mouseMove(canvas, at(700, 450));
            QVERIFY(s->healing());
            s->finishLate();
            QCOMPARE(s->history().index(), 3);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(700, 450));
            s->finishLate();
            QCOMPARE(s->history().index(), 4);
            const std::vector<uint8_t> px = pixels(s->doc());
            QVERIFY(std::equal(px.begin(), px.begin() + 1600 * 4 * 380, expected.begin())); // les trois premiers, intacts
            QVERIFY(px != expected);
        });
        // Un autre outil les attend : son trait se pose sur leur résultat
        play(false, [&](MainWindow& w, CanvasWidget* canvas, Session* s, const std::vector<int>&) {
            QVERIFY(s->healing());
            w.setTool(Tool::Brush);
            QTest::mousePress(canvas, Qt::LeftButton, {}, canvas->fromDoc({800, 900}).toPoint());
            QVERIFY(!s->healing());
            QCOMPARE(s->history().index(), 3);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->fromDoc({800, 900}).toPoint());
            QCOMPARE(s->history().index(), 4);
        });
        // Enregistrer pendant le calcul : le fichier a les trois traits
        play(false, [&](MainWindow& w, CanvasWidget*, Session* s, const std::vector<int>&) {
            QVERIFY(s->healing());
            w.command(QStringLiteral("file.save"))->trigger();
            QVERIFY(!s->healing());
            QCOMPARE(s->history().index(), 3);
            QTRY_VERIFY_WITH_TIMEOUT(!s->isModified(), 30000);
        });
        img::Document saved;
        std::string error;
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray bytes = f.readAll();
        QVERIFY(img::decodeDocument(reinterpret_cast<const uint8_t*>(bytes.constData()), size_t(bytes.size()), saved, error));
        QVERIFY(pixels(saved) == expected);
        // Fermer pendant le calcul : le document est modifié, et la fermeture le demande
        play(false, [&](MainWindow& w, CanvasWidget*, Session* s, const std::vector<int>&) {
            QVERIFY(s->healing());
            bool asked = false;
            QTimer::singleShot(0, &w, [&] {
                asked = QApplication::activeModalWidget() != nullptr;
                if (auto* box = qobject_cast<QDialog*>(QApplication::activeModalWidget())) box->reject();
            });
            w.command(QStringLiteral("file.close"))->trigger();
            QVERIFY(asked);
            QCOMPARE(s->history().index(), 3);
        });
    }

    // Pendant le tracé, Ctrl + Maj + glisser ne déplace que le point pressé, pas le bout que la Plume montre choisi (PhotoCraft #24011)
    void penShiftMovesPressedAnchorOnly()
    {
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(320, 220, true);
        Session* s = c->session();
        c->zoomActual();
        c->centerOn({160, 110});
        w.setTool(Tool::Pen);
        w.tools().penShape = false;
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint a, QPoint b, Qt::KeyboardModifiers m = {}) {
            if (m & Qt::ControlModifier) QTest::keyPress(c, Qt::Key_Control);
            QTest::mousePress(c, Qt::LeftButton, m, a);
            QMouseEvent e(QEvent::MouseMove, b, c->mapToGlobal(b), Qt::NoButton, Qt::LeftButton, m);
            QApplication::sendEvent(c, &e);
            QTest::mouseRelease(c, Qt::LeftButton, m, b);
            if (m & Qt::ControlModifier) QTest::keyRelease(c, Qt::Key_Control);
            QTest::qWait(QApplication::doubleClickInterval() + 20);
        };
        const auto anchor = [&](size_t k) {
            const img::PathPoint& p = s->paths().front().path.subpaths.front().knots[k].anchor;
            return QPointF(p.x, p.y);
        };
        drag(at(60, 100), at(60, 100));
        drag(at(120, 60), at(120, 60));
        drag(at(180, 120), at(180, 120));
        drag(at(60, 100), at(60, 140), Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(anchor(0), QPointF(60, 140));
        QCOMPARE(anchor(2), QPointF(180, 120));
        // Le suivant s'ajoute à celui qu'on vient de prendre
        drag(at(120, 60), at(120, 90), Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(anchor(0), QPointF(60, 170));
        QCOMPARE(anchor(1), QPointF(120, 90));
        QCOMPARE(anchor(2), QPointF(180, 120));
        // Un nouveau point oublie les points pris
        drag(at(260, 180), at(260, 180));
        drag(at(120, 90), at(120, 70), Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(anchor(0), QPointF(60, 170));
        QCOMPARE(anchor(1), QPointF(120, 70));
        QCOMPARE(anchor(3), QPointF(260, 180));
    }

    // Édition › Couper avec des points ou des composants de tracé choisis : eux, pas les pixels du calque (PhotoCraft #33233)
    void cutPathAnchors()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, false);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({100, 60, 100, 80}, {220, 30, 30, 255});
        s->commit(QStringLiteral("Rouge"));
        const auto click = [&](double x, double y, Qt::KeyboardModifiers mods = {}) { QTest::mouseClick(canvas, Qt::LeftButton, mods, canvas->fromDoc({x, y}).toPoint()); };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const auto square = [](double x, double y, double size) {
            return img::Subpath{.closed = true, .knots = {img::Knot::corner(x, y), img::Knot::corner(x + size, y), img::Knot::corner(x + size, y + size), img::Knot::corner(x, y + size)}};
        };
        const auto subs = [&]() -> const std::vector<img::Subpath>& { return s->paths()[0].path.subpaths; };
        auto* cut = w.command(QStringLiteral("edit.cut"));
        s->newPath(QStringLiteral("T"));
        s->pathAt(0)->subpaths = {square(50, 150, 100), {.closed = false, .knots = {img::Knot::corner(200, 150), img::Knot::corner(350, 150)}}};
        s->pathEdited(QStringLiteral("essai"));
        w.setTool(Tool::DirectSelection);
        const img::Path before = s->paths()[0].path;
        const auto image = s->render();
        const int step = s->history().index();
        click(150, 150);
        QVERIFY(cut->isEnabled());
        cut->trigger();
        QCOMPARE(label(), QStringLiteral("Couper le tracé"));
        QCOMPARE(s->history().index(), step + 1);
        QVERIFY(subs().size() == 2 && !subs()[0].closed && subs()[0].knots.size() == 3 && subs()[0].knots[0].anchor.y == 250 && subs()[1] == before.subpaths[1]);
        QCOMPARE(s->render(), image);
        // Ce qui reste du sous-tracé coupé est choisi : une seconde coupe l'enlève
        QCOMPARE(canvas->pathSelection().size(), size_t(3));
        cut->trigger();
        QVERIFY(subs().size() == 1 && subs()[0] == before.subpaths[1]);
        s->undo();
        s->undo();
        QVERIFY(s->paths()[0].path == before);
        // Le composant touché est dans le presse-papiers, en entier
        click(150, 150);
        cut->trigger();
        click(20, 280);
        w.command(QStringLiteral("edit.paste"))->trigger();
        QVERIFY(subs().size() == 3 && subs().back().closed && subs().back().knots.size() == 4);
        s->undo();
        s->undo();
        // Un segment : refusé, avec la raison
        QSignalSpy told(canvas, &CanvasWidget::message);
        click(100, 150);
        const int still = s->history().index();
        cut->trigger();
        QVERIFY(s->paths()[0].path == before && s->history().index() == still && told.count() == 1);
        // Un tracé enregistré reste dans la liste, vide ; celui de travail s'en va
        w.setTool(Tool::PathSelection);
        canvas->selectComponents(0, 2);
        cut->trigger();
        QVERIFY(s->paths().size() == 1 && subs().empty());
        s->undo();
        s->doc().paths[0].work = true;
        s->setActivePath(0);
        canvas->selectComponents(0, 2);
        cut->trigger();
        QVERIFY(s->paths().empty());
        QCOMPARE(label(), QStringLiteral("Couper le tracé"));
        s->undo();
        // Aucun point choisi : les pixels, comme avant
        canvas->selectComponents(0, 0);
        s->setActivePath(-1);
        s->selectMask(img::Mask::rect(400, 300, {100, 60, 50, 80}), QStringLiteral("Rectangle"));
        cut->trigger();
        QCOMPARE(label(), QStringLiteral("Couper"));
        s->undo();
        s->deselect();
        // Une forme dynamique demande d'abord, et garde son dernier composant ; verrouillée, elle ne change pas
        QSettings().remove(QStringLiteral("dialogs/liveShapeToPathSkip"));
        img::VectorMask live;
        img::setLiveShape(live, img::liveRect(50, 150, 100, 100, {}));
        s->newShapeLayer(live.path, {0, 0, 255, 255}, QStringLiteral("Forme"));
        img::setLiveShape(*s->doc().activeLayer()->vmask, img::liveRect(50, 150, 100, 100, {}));
        const auto shape = [&]() -> const img::VectorMask& { return *s->doc().activeLayer()->vmask; };
        w.setTool(Tool::DirectSelection);
        int asked = 0;
        const auto cutAnswering = [&](QMessageBox::StandardButton answer) {
            QTimer::singleShot(0, &w, [&asked, answer] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) ++asked, box->button(answer)->click();
            });
            cut->trigger();
            QApplication::processEvents();
        };
        click(150, 150);
        cutAnswering(QMessageBox::No);
        QVERIFY(asked == 1 && shape().live && shape().path.subpaths[0].knots.size() == 4);
        cutAnswering(QMessageBox::Yes);
        QVERIFY(asked == 2 && !shape().live && shape().path.subpaths[0].knots.size() == 3 && !shape().path.subpaths[0].closed);
        cutAnswering(QMessageBox::Yes);
        QVERIFY(asked == 2 && shape().path.subpaths[0].knots.size() == 3);
        s->undo();
        s->setLayerLocks(s->doc().active(), img::LockAll);
        canvas->selectComponents(0, 1);
        cutAnswering(QMessageBox::Yes);
        QVERIFY(asked == 2 && shape().path.subpaths[0].knots.size() == 4);
        s->setUnsaved(false);
    }

    // Ajout de point d'ancrage sur la forme du calque actif : un premier Échap retire les points choisis, un second cache le
    // tracé jusqu'à un autre outil ou calque, ou un de ses points pris avec Ctrl (PhotoCraft #33102)
    void addAnchorEscapeShape()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, false);
        QTRY_VERIFY(canvas->width() > 50);
        w.command(QStringLiteral("window.panel.contextualTaskBar"))->setChecked(false);
        Session* s = canvas->session();
        img::Path square;
        square.subpaths.push_back({true, {img::Knot::corner(150, 50), img::Knot::corner(350, 50), img::Knot::corner(350, 200), img::Knot::corner(150, 200)}});
        s->newShapeLayer(square, {0, 0, 255, 255}, QStringLiteral("Forme"));
        const int layer = s->doc().active();
        w.setTool(Tool::AddAnchorPoint);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto click = [&](double x, double y, Qt::KeyboardModifiers mods = {}) {
            QTest::mouseClick(canvas, Qt::LeftButton, mods, at(x, y));
            if (mods & Qt::ControlModifier) QTest::keyRelease(canvas, Qt::Key_Control);
        };
        const auto shown = [&] { // un ancrage dessiné au coin : du blanc dans le bleu
            QTest::mouseMove(canvas, at(20, 280));
            const QImage view = canvas->grab().toImage();
            const QPointF p = canvas->viewRotation().map(canvas->fromDoc({350, 200})) * view.devicePixelRatio();
            return view.pixelColor(p.toPoint() - QPoint(1, 1)) == QColor(Qt::white);
        };
        const auto escape = [&] { QTest::keyClick(canvas, Qt::Key_Escape); };
        const auto knots = [&] { return s->doc().layer(layer).vmask->path.subpaths[0].knots.size(); };
        QVERIFY(shown());
        int step = s->history().index();
        escape();
        QVERIFY(!shown() && s->history().index() == step);
        click(250, 50);
        QVERIFY(knots() == 4 && s->history().index() == step);
        s->setActiveLayer(0);
        s->setActiveLayer(layer);
        QVERIFY(shown());
        click(300, 50);
        step = s->history().index();
        QVERIFY(knots() == 5 && canvas->pathSelection().size() == 1);
        escape();
        QVERIFY(canvas->pathSelection().empty() && shown());
        escape();
        QVERIFY(!shown());
        click(20, 280, Qt::ControlModifier); // rien n'est pris : il reste caché
        QVERIFY(!shown());
        click(250, 50);
        QCOMPARE(knots(), size_t(5));
        click(350, 200, Qt::ControlModifier);
        QVERIFY(canvas->pathSelection().size() == 1);
        escape();
        QVERIFY(canvas->pathSelection().empty() && shown());
        escape();
        QVERIFY(!shown());
        // Un outil pris un instant, sa lettre tenue, rend le tracé caché
        canvas->setFocus();
        QTRY_VERIFY(canvas->hasFocus());
        QTest::keyPress(canvas, Qt::Key_R);
        QCOMPARE(w.tools().tool, Tool::RotateView);
        QTest::qWait(Preferences::load().springTimingMs + 60);
        QTest::keyRelease(canvas, Qt::Key_R);
        QCOMPARE(w.tools().tool, Tool::AddAnchorPoint);
        QVERIFY(!shown());
        w.setTool(Tool::DirectSelection);
        w.setTool(Tool::AddAnchorPoint);
        QVERIFY(shown());
        // Une sélection et le plein écran prennent Échap d'abord
        s->selectMask(img::Mask::rect(400, 300, {10, 10, 20, 20}), QStringLiteral("Rectangle"));
        escape();
        QVERIFY(!s->doc().hasSelection() && shown());
        s->setUnsaved(false);
    }

    // Enregistrer pendant un tracé à la Plume de courbure écrit ce qui est dessiné, et le dessin continue (PhotoCraft #33131)
    void curvatureDrawingIsSaved()
    {
        QTemporaryDir dir;
        for (const bool shapes : {false, true}) {
            MainWindow w;
            w.resize(1430, 900);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            auto* c = w.newDocument(320, 220, true);
            auto* s = c->session();
            c->zoomActual();
            c->centerOn({160, 110});
            w.setTool(Tool::CurvaturePen);
            w.tools().penShape = shapes;
            const auto click = [&](double x, double y) { QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({x, y}).toPoint()); };
            click(20, 150);
            click(100, 40);
            click(180, 150);
            s->markSaved(dir.filePath(QStringLiteral("trace%1.imagine").arg(shapes)));
            s->setUnsaved(true);
            w.command(QStringLiteral("file.save"))->trigger();
            QVERIFY(!s->isModified());
            const auto knots = [shapes](const img::Document& d) {
                const img::Path& p = shapes ? d.activeLayer()->vmask->path : d.paths.at(0).path;
                return p.subpaths.at(0).knots.size();
            };
            img::Document read;
            QString why;
            QVERIFY2(Session::readNative(s->path(), read, why), qPrintable(why));
            QCOMPARE(knots(read), size_t(3));
            const int layers = s->doc().layerCount();
            click(260, 60);
            QCOMPARE(knots(s->doc()), size_t(4));
            QCOMPARE(s->doc().layerCount(), layers);
            s->setUnsaved(false);
        }
    }

    // Plume de courbure : un clic choisit le bout d'un tracé ouvert, le suivant le continue ; les points repris gardent leurs
    // tangentes (PhotoCraft #10726, the_curvature_pen_carries_on_an_open_path)
    void curvaturePenResumesOpenPath()
    {
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(320, 220, true);
        Session* s = c->session();
        c->zoomActual();
        c->centerOn({160, 110});
        w.tools().penShape = false;
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        const auto click = [&](double x, double y) {
            QTest::mouseClick(c, Qt::LeftButton, {}, at(x, y));
            QTest::qWait(QApplication::doubleClickInterval() + 20);
        };
        const auto path = [&]() -> const img::Path& { return s->paths().front().path; };
        using P = img::PathPoint;
        for (const bool fromStart : {false, true}) {
            w.setTool(Tool::Pen);
            const std::vector<P> old = fromStart ? std::vector<P>{{80, 80}, {80, 20}, {20, 20}} : std::vector<P>{{20, 20}, {80, 20}, {80, 80}};
            for (const P& p : old) click(p.x, p.y);
            QTest::keyClick(c, Qt::Key_Escape);
            QCOMPARE(path().subpaths.size(), size_t(1));
            w.setTool(Tool::CurvaturePen);
            const int step = s->history().index();
            click(80, 80);
            QCOMPARE(s->history().index(), step); // choisi, rien de plus
            QVERIFY(path().subpaths[0].knots.size() == 3 && !path().subpaths[0].closed);
            click(140, 120);
            click(200, 80);
            QCOMPARE(path().subpaths.size(), size_t(1));
            const auto knots = path().subpaths[0].knots;
            const std::vector<P> want{{20, 20}, {80, 20}, {80, 80}, {140, 120}, {200, 80}};
            QCOMPARE(knots.size(), want.size());
            for (size_t i = 0; i < want.size(); ++i) QCOMPARE(knots[i].anchor, want[i]);
            for (size_t i = 0; i < 2; ++i) QVERIFY(knots[i] == img::Knot::corner(want[i].x, want[i].y));
            QVERIFY(knots[2].in == knots[2].anchor);
            QVERIFY(knots[3].smooth && knots[3].in != knots[3].anchor && knots[3].out != knots[3].anchor);
            // Un ancien sommet ne se saisit plus : l'appui en ajoute un
            click(80, 20);
            QCOMPARE(path().subpaths[0].knots.size(), size_t(6));
            // Terminé : le point laissé choisi ne reprend pas le tracé
            QTest::keyClick(c, Qt::Key_Escape);
            click(260, 180);
            QCOMPARE(path().subpaths.size(), size_t(2));
            QTest::keyClick(c, Qt::Key_Escape);
            s->jumpTo(0);
            QVERIFY(s->paths().empty());
        }
    }

    // Le Lasso polygonal se ferme à 3 px de son premier point sur chaque axe, à tout zoom ; la Plume de courbure demande
    // trois points (PhotoCraft #20370)
    void closingDistances()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        QTRY_VERIFY(c->width() > 500);
        if (QAction* a = w.command(QStringLiteral("view.snap")); a && a->isChecked()) a->trigger();
        Session* s = c->session();
        const auto click = [&](QPoint p) {
            QTest::mouseClick(c, Qt::LeftButton, {}, p);
            QTest::qWait(QApplication::doubleClickInterval() + 20); // deux clics ne font jamais un double-clic
        };
        for (const double zoom : {1., 2.}) {
            w.setTool(Tool::PolygonLasso);
            s->deselect();
            c->zoomTo(zoom, QRectF(c->rect()).center());
            const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
            const QPoint start = at(180, 120);
            click(start);
            click(at(240, 120));
            click(at(240, 180));
            click(start + QPoint(-4, 0));
            QVERIFY(s->doc().selection().empty()); // un sommet de plus
            click(start + QPoint(-3, 3));
            QVERIFY(!s->doc().selection().empty());
        }
        s->deselect();
        w.setTool(Tool::CurvaturePen);
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        click(at(180, 120));
        click(at(240, 120));
        const auto closed = [&] {
            const img::Path* p = s->pathAt(s->activePath());
            return p && !p->subpaths.empty() && p->subpaths.back().closed;
        };
        QVERIFY(!closed());
        click(at(180, 120));
        QVERIFY(closed()); // un tracé neuf se ferme dès deux points ; repris, il en demande trois
    }

    // Lasso polygonal (PhotoCraft #18111, #18113, #18114, #18115, #20371) : le sommet se pose au relâchement, Alt + glisser
    // trace à main levée, Maj aligne ; deux points ne font qu'une ligne, un seul ne touche pas à la sélection. Lasso : Alt
    // passe aux segments droits, et ferme quand on le relâche
    void lassoFreehandAndStraight()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        QTRY_VERIFY(c->width() > 500);
        if (QAction* a = w.command(QStringLiteral("view.snap")); a && a->isChecked()) a->trigger();
        c->zoomTo(1., QRectF(c->rect()).center());
        c->setFocus();
        Session* s = c->session();
        QSignalSpy lines(c, &CanvasWidget::lineFoundNothing);
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        const auto press = [&](double x, double y, Qt::KeyboardModifiers m = {}) { QTest::mousePress(c, Qt::LeftButton, m, at(x, y)); };
        const auto move = [&](double x, double y, Qt::KeyboardModifiers m = {}) {
            QMouseEvent e(QEvent::MouseMove, at(x, y), c->mapToGlobal(at(x, y)), Qt::NoButton, Qt::LeftButton, m);
            QApplication::sendEvent(c, &e);
        };
        const auto release = [&](double x, double y, Qt::KeyboardModifiers m = {}) {
            QTest::mouseRelease(c, Qt::LeftButton, m, at(x, y));
            QTest::qWait(QApplication::doubleClickInterval() + 20);
        };
        const auto click = [&](double x, double y, Qt::KeyboardModifiers m = {}) { press(x, y, m), release(x, y, m); };
        const auto picked = [&](int x, int y) { return s->doc().selection().at(x, y) > 127; };
        w.setTool(Tool::PolygonLasso);
        // Appui à (150, 60), relâché à (200, 60) : le sommet est à l'arrivée
        click(100, 60);
        press(150, 60), move(180, 60), release(200, 60);
        // Alt + glisser : un creux à main levée jusqu'en (200, 160), avec le curseur du Lasso
        QTest::keyPress(c, Qt::Key_Alt);
        press(200, 80, Qt::AltModifier);
        move(150, 110, Qt::AltModifier);
        const QCursor freehand = c->cursor();
        move(200, 140, Qt::AltModifier);
        release(200, 160, Qt::AltModifier);
        QTest::keyRelease(c, Qt::Key_Alt);
        QVERIFY(freehand != c->cursor());
        // Maj : l'horizontale
        click(100, 170, Qt::ShiftModifier);
        QVERIFY(s->doc().selection().empty());
        QTest::keyClick(c, Qt::Key_Return);
        QVERIFY(picked(110, 70) && picked(190, 70) && !picked(190, 110) && picked(120, 110) && picked(110, 135));
        QVERIFY(!picked(110, 165));
        // Un seul point : la sélection reste, sans étape
        const int before = s->history().index();
        click(300, 60);
        QTest::keyClick(c, Qt::Key_Return);
        QVERIFY(picked(110, 70));
        QCOMPARE(s->history().index(), before);
        // Maj dès le premier appui : ajouter, sans aligner tant que la touche reste tenue
        QTest::keyPress(c, Qt::Key_Shift);
        click(300, 60, Qt::ShiftModifier);
        click(360, 75, Qt::ShiftModifier);
        QTest::keyRelease(c, Qt::Key_Shift);
        click(330, 120);
        click(300, 60);
        QVERIFY(picked(110, 70) && picked(330, 80) && !picked(350, 66));
        // Deux points : une ligne, qui désélectionne et le dit
        click(20, 200);
        click(60, 220);
        QTest::keyClick(c, Qt::Key_Return);
        QVERIFY(s->doc().selection().empty());
        QCOMPARE(lines.size(), 1);

        // Lasso : Alt pressé en cours de tracé, un segment droit par clic, puis Alt relâché ferme
        w.setTool(Tool::Lasso);
        press(100, 60), move(140, 60), move(200, 60);
        QTest::keyPress(c, Qt::Key_Alt);
        release(200, 60, Qt::AltModifier);
        click(200, 160, Qt::AltModifier);
        QVERIFY(s->doc().selection().empty());
        QTest::keyRelease(c, Qt::Key_Alt);
        QVERIFY(picked(190, 70) && picked(190, 140) && !picked(110, 140));
        // Alt tenu dès l'appui soustrait, et le relâchement ferme
        QTest::keyPress(c, Qt::Key_Alt);
        press(180, 50, Qt::AltModifier);
        for (const auto& [x, y] : {std::pair(220, 50), std::pair(220, 100), std::pair(180, 100)}) move(x, y, Qt::AltModifier);
        release(180, 100, Qt::AltModifier);
        QTest::keyRelease(c, Qt::Key_Alt);
        QVERIFY(!picked(190, 70) && picked(190, 140) && picked(150, 70));
    }

    // Magnétisme aux tranches : Déplacement, Rectangle de sélection, Rectangle et Recadrage ; tranches utilisateur et
    // d'après un calque, sauf celle du calque déplacé (PhotoCraft #27954, #27955)
    void snapToSliceEdges()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        QTRY_VERIFY(c->width() > 500);
        c->zoomTo(1., QRectF(c->rect()).center());
        Session* s = c->session();
        img::Document& d = s->doc();
        // Seules les tranches attirent
        for (const char* id : {"view.snapTo.guides", "view.snapTo.grid", "view.snapTo.layers", "view.snapTo.documentBounds"}) {
            QAction* a = w.command(QLatin1String(id));
            if (a->isChecked()) a->trigger();
        }
        if (QAction* a = w.command(QStringLiteral("view.snapTo.slices")); !a->isChecked()) a->trigger();
        s->addLayer();
        const int followed = d.active();
        d.layer(followed).pixels.fillRect({200, 150, 60, 40}, {0, 0, 255, 255});
        s->commit(QStringLiteral("Pinceau"));
        QVERIFY(s->layerBasedSlice());
        s->addLayer();
        const int moving = d.active();
        d.layer(moving).pixels.fillRect({20, 20, 30, 30}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Pinceau"));
        QVERIFY(s->addSlice({100, 80, 50, 40}, QStringLiteral("Tranche")));
        QAction* show = w.command(QStringLiteral("view.show.slices"));
        if (!show->isChecked()) show->trigger();
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        const auto snapped = [&](double x) { return c->snapPoint({x, 40}).x(); };
        for (const Tool t : {Tool::RectMarquee, Tool::Rectangle, Tool::Crop, Tool::Move, Tool::EllipseMarquee, Tool::EllipseShape, Tool::Line, Tool::Slice}) {
            w.setTool(t);
            QCOMPARE(snapped(104), 100.0); // tranche utilisateur
            QCOMPARE(snapped(256), 260.0); // d'après un calque
            QCOMPARE(snapped(396), 400.0); // bord du canevas
            QCOMPARE(snapped(330), 330.0);
        }
        for (const Tool t : {Tool::Triangle, Tool::Polygon, Tool::Brush}) {
            w.setTool(t);
            QCOMPARE(snapped(104), 104.0);
        }
        // La Sélection de tranche ne s'aimante à aucune tranche ; l'outil Tranche si (PhotoCraft #26602)
        w.setTool(Tool::SliceSelect);
        QCOMPARE(snapped(104), 104.0);
        // Tranches masquées : plus de cible
        w.setTool(Tool::RectMarquee);
        QCOMPARE(snapped(104), 100.0);
        show->trigger();
        QCOMPARE(snapped(104), 104.0);
        show->trigger();
        const auto drag = [&](QPoint a, QPoint b) {
            QTest::mousePress(c, Qt::LeftButton, {}, a);
            for (int i = 1; i <= 4; ++i) {
                const QPointF p = QPointF(a) + QPointF(b - a) * i / 4;
                QMouseEvent move(QEvent::MouseMove, p, c->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(c, &move);
            }
            QTest::mouseRelease(c, Qt::LeftButton, {}, b);
        };
        // Rectangle de sélection
        drag(at(103, 83), at(257, 187));
        QCOMPARE(d.selection().bounds(), (img::Rect{100, 80, 160, 110}));
        s->deselect();
        // Rectangle : la forme
        w.setTool(Tool::Rectangle);
        drag(at(103, 83), at(257, 187));
        QVERIFY(d.activeLayer()->shape);
        const auto b = *d.activeLayer()->vmask->path.controlBounds();
        QVERIFY(std::abs(b[0] - 100) < 0.01 && std::abs(b[1] - 80) < 0.01 && std::abs(b[2] - 260) < 0.01 && std::abs(b[3] - 190) < 0.01);
        s->undo();
        // Déplacement : la tranche d'un autre calque attire, celle du calque déplacé non
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = false;
        s->setActiveLayer(moving);
        drag(at(35, 35), at(35 + 145, 35 + 200)); // droite de 50 à 195, à 5 px de la tranche
        QCOMPARE(img::contentBounds(d.layer(moving)).x, 170);
        s->undo();
        s->setActiveLayer(followed);
        drag(at(230, 170), at(233, 200));
        QCOMPARE(img::contentBounds(d.layer(followed)).x, 203);
    }

    void sliceTools()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        w.command(QStringLiteral("view.snap"))->trigger(); // tracés au pixel près, sans magnétisme
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(a.x(), a.y()));
            for (int i = 1; i <= 6; ++i) {
                const QPointF p = a + (b - a) * i / 6;
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(b.x(), b.y()));
        };
        // Outil Tranche : une tranche utilisateur, et quatre tranches automatiques autour
        w.setTool(Tool::Slice);
        drag({50, 50}, {100, 120});
        QCOMPARE(d.slices.size(), size_t(1));
        QCOMPARE(d.slices[0].rect, (img::Rect{50, 50, 50, 70}));
        QCOMPARE(s->resolvedSlices().size(), size_t(5));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Nouvelle tranche"));
        // Maj : un carré ; style Taille fixe : un clic suffit
        drag({120, 10}, {150, 30}, Qt::ShiftModifier);
        QCOMPARE(d.slices.back().rect, (img::Rect{120, 10, 30, 30}));
        w.tools().slice.style = {RectStyle::FixedSize, 1, 1, 20, 10};
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(10, 150));
        QCOMPARE(d.slices.back().rect, (img::Rect{10, 150, 20, 10}));
        w.tools().slice.style = {};
        QCOMPARE(d.slices.size(), size_t(3));
        // Sélection de tranche : un clic choisit, un glisser déplace, Suppr supprime
        w.setTool(Tool::SliceSelect);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(60, 60));
        QCOMPARE(s->selectedSlices(), std::vector<uint32_t>{1});
        drag({60, 60}, {70, 65});
        QCOMPARE(d.slices[0].rect, (img::Rect{60, 55, 50, 70}));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Déplacer la tranche"));
        // Poignée du coin bas droit : redimensionner
        drag({110, 125}, {130, 140});
        QCOMPARE(d.slices[0].rect, (img::Rect{60, 55, 70, 85}));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Redimensionner les tranches"));
        // Flèches : 1 px
        QTest::keyClick(canvas, Qt::Key_Left);
        QCOMPARE(d.slices[0].rect.x, 59);
        // Maj + clic : deux tranches choisies, alignement des bords supérieurs
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(130, 20));
        QCOMPARE(s->selectedSlices().size(), size_t(2));
        QToolButton* alignTop = nullptr;
        for (QToolButton* b : w.findChildren<QToolButton*>(QStringLiteral("sliceAlign0")))
            if (b->isVisible()) alignTop = b;
        QVERIFY(alignTop && alignTop->isEnabled());
        alignTop->click();
        QCOMPARE(d.slices[0].rect.y, 10);
        // Tranche automatique : un clic la choisit ; Promouvoir en fait une tranche utilisateur
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(190, 190));
        QVERIFY(s->selectedAutoSlice());
        QPushButton* promote = nullptr;
        for (QPushButton* b : w.findChildren<QPushButton*>(QStringLiteral("slicePromote")))
            if (b->isVisible()) promote = b;
        QVERIFY(promote && promote->isEnabled());
        promote->click();
        QCOMPARE(d.slices.size(), size_t(4));
        QCOMPARE(s->selectedSlices().size(), size_t(1));
        // Double-clic sur une tranche automatique (PhotoCraft #29408) : promue si ses options changent, avec elles, en une étape
        {
            const auto options = [&](const QString& name, bool accept) {
                QTimer::singleShot(0, &w, [=] {
                    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    QVERIFY(dialog);
                    if (!name.isEmpty()) dialog->findChild<QLineEdit*>(QStringLiteral("sliceName"))->setText(name);
                    accept ? dialog->accept() : dialog->reject();
                });
                QTest::mouseDClick(canvas, Qt::LeftButton, {}, at(5, 5));
            };
            const std::vector<uint32_t> chosen = s->selectedSlices();
            const int step = s->history().index();
            const size_t count = d.slices.size();
            options({}, true);
            options(QStringLiteral("coin"), false);
            QVERIFY(s->history().index() == step && d.slices.size() == count && s->selectedAutoSlice());
            const QRect automatic = *s->selectedAutoSlice();
            options(QStringLiteral("coin"), true);
            QCOMPARE(s->history().index(), step + 1);
            QCOMPARE(s->history().label(step + 1), QStringLiteral("Modifier les options de tranche")); // PhotoCraft #29410
            QVERIFY(d.slices.size() == count + 1 && d.slices.back().name == "coin" && d.slices.back().origin == img::Slice::Origin::User);
            QCOMPARE(d.slices.back().rect, (img::Rect{automatic.x(), automatic.y(), automatic.width(), automatic.height()}));
            QCOMPARE(s->selectedSlices(), std::vector<uint32_t>{d.slices.back().id});
            s->undo();
            QCOMPARE(d.slices.size(), count);
            s->selectSlices(chosen);
        }
        // Diviser la tranche : deux rangées égales
        const uint32_t promoted = s->selectedSlices()[0];
        const img::Rect pr = s->slice(promoted)->rect;
        QVERIFY(s->divideSlice(promoted, {}, img::evenCuts(pr.h, 2)));
        QCOMPARE(d.slices.size(), size_t(5));
        // Options de tranche
        img::Slice o = *s->slice(1);
        o.name = "bouton";
        o.url = "https://exemple.fr";
        QVERIFY(s->setSliceOptions(1, o));
        QCOMPARE(s->slice(1)->name, std::string("bouton"));
        // Suppr
        s->selectSlices({1});
        QTest::keyClick(canvas, Qt::Key_Delete);
        QCOMPARE(d.slices.size(), size_t(4));
        // Verrouiller les tranches : plus de nouvelle tranche
        w.command(QStringLiteral("view.lockSlices"))->trigger();
        QVERIFY(s->slicesLocked());
        w.setTool(Tool::Slice);
        drag({5, 5}, {20, 20});
        QCOMPARE(d.slices.size(), size_t(4));
        w.command(QStringLiteral("view.lockSlices"))->trigger();
        // Calque › Nouvelle tranche d'après un calque : elle suit le contenu du calque
        s->addLayer();
        {
            std::vector<uint8_t> px(10 * 10 * 4, 255);
            d.activeLayer()->pixels.writeRect({30, 40, 10, 10}, px.data(), 40);
            s->commit(QStringLiteral("Peinture"));
        }
        QVERIFY(w.command(QStringLiteral("layer.newLayerBasedSlice"))->isEnabled());
        // Affichage › Afficher › Tranches décoché seul : la nouvelle tranche les remontre (PhotoCraft #30830)
        w.command(QStringLiteral("view.show.slices"))->setChecked(false);
        w.command(QStringLiteral("layer.newLayerBasedSlice"))->trigger();
        QVERIFY(w.command(QStringLiteral("view.show.slices"))->isChecked() && w.command(QStringLiteral("view.extras"))->isChecked());
        QCOMPARE(d.slices.back().origin, img::Slice::Origin::Layer);
        QCOMPARE(d.slices.back().rect, (img::Rect{30, 40, 10, 10}));
        d.moveLayerBy(d.active(), 5, 0);
        s->commit(QStringLiteral("Déplacement"));
        QCOMPARE(d.slices.back().rect.x, 35);
        QVERIFY(!w.command(QStringLiteral("layer.newLayerBasedSlice"))->isEnabled()); // une seule par calque
        // Plusieurs calques sélectionnés : une tranche chacun, en une étape, celle du calque actif d'abord (PhotoCraft #30563)
        {
            const size_t count = d.slices.size();
            const auto painted = [&](int x) {
                s->addLayer();
                std::vector<uint8_t> px(8 * 8 * 4, 255);
                d.activeLayer()->pixels.writeRect({x, 10, 8, 8}, px.data(), 32);
                s->commit(QStringLiteral("Peinture"));
                return d.active();
            };
            const int left = painted(4), right = painted(20);
            s->toggleLayerSelected(left);
            s->setActiveLayer(right);
            if (!d.isSelected(left)) s->toggleLayerSelected(left);
            const int top = d.active();
            QCOMPARE(d.selectedLayers(), (std::vector<int>{left, right}));
            const int step = s->history().index();
            w.command(QStringLiteral("layer.newLayerBasedSlice"))->trigger();
            QCOMPARE(d.slices.size(), count + 2);
            QCOMPARE(d.slices[count].layerUid, d.layer(top).uid);
            QCOMPARE(d.slices[count + 1].layerUid, d.layer(top == left ? right : left).uid);
            QCOMPARE(s->history().index(), step + 1);
            QCOMPARE(QString::fromStdString(s->history().label(step + 1)), QStringLiteral("Nouvelles tranches d'après des calques"));
            s->undo();
            QCOMPARE(d.slices.size(), count);
            // Un calque qui en a déjà une parmi les autres : le calque actif seul
            s->setActiveLayer(0);
            s->setActiveLayer(left);
            QVERIFY(s->layerBasedSlice() != 0);
            s->setActiveLayer(right);
            s->toggleLayerSelected(left);
            if (d.active() != right) s->toggleLayerSelected(right), s->toggleLayerSelected(right);
            QCOMPARE(d.active(), right);
            QVERIFY(s->layerBasedSlice() != 0);
            QCOMPARE(d.slices.size(), count + 2);
            QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Nouvelle tranche d'après un calque"));
            s->undo();
            s->undo();
            QCOMPARE(d.slices.size(), count);
        }
        // Effacer les tranches, et l'annulation les rend
        w.command(QStringLiteral("view.clearSlices"))->trigger();
        QVERIFY(d.slices.empty());
        s->undo();
        QCOMPARE(d.slices.size(), size_t(5));
        // Rectangle de sélection, style Proportions fixes 2 : 1 et Taille fixe
        w.setTool(Tool::RectMarquee);
        w.tools().selectionSettings().style = {RectStyle::FixedRatio, 2, 1, 64, 64};
        drag({10, 10}, {50, 30});
        QCOMPARE(d.selection().bounds(), (img::Rect{10, 10, 40, 20}));
        drag({10, 10}, {50, 15}); // le plus grand cadre qui tient dans le tracé (PhotoCraft #18142)
        QCOMPARE(d.selection().bounds(), (img::Rect{10, 10, 10, 5}));
        // Taille fixe choisie dans la barre d'options : 64 × 64 px par défaut
        QComboBox* style = nullptr;
        for (QComboBox* c : w.findChildren<QComboBox*>(QStringLiteral("marqueeStyle")))
            if (c->isVisible()) style = c;
        QVERIFY(style && style->isEnabled());
        style->setCurrentIndex(RectStyle::FixedSize);
        QCOMPARE(w.tools().selectionSettings().style.kind, int(RectStyle::FixedSize));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(100, 100));
        QCOMPARE(d.selection().bounds(), (img::Rect{100, 100, 64, 64}));
        w.tools().selectionSettings().style = {};
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            w.setTool(Tool::SliceSelect);
            s->selectSlices({d.slices[0].id});
            QApplication::processEvents();
            w.grab().save(dir + QStringLiteral("/tranches.png"));
        }
    }

    void objectFinderPreview()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 200);
        auto* s = canvas->session();
        auto& d = s->doc();
        std::vector<uint8_t> px(200 * 200 * 4, 255);
        for (int y = 0; y < 200; ++y)
            for (int x = 0; x < 200; ++x) {
                auto* q = &px[static_cast<size_t>(y * 200 + x) * 4];
                if ((x - 50) * (x - 50) + (y - 50) * (y - 50) < 625) q[1] = q[2] = 0;
                if ((x - 150) * (x - 150) + (y - 145) * (y - 145) < 484) q[0] = q[1] = 0;
            }
        d.layer(0).pixels.writeRect({0, 0, 200, 200}, px.data(), 800);
        s->pixelsChanged(s->docRect());
        const int before = s->history().index();
        w.setTool(Tool::ObjectSelection);
        auto* refresh = w.findChild<QToolButton*>(QStringLiteral("objectRefresh"));
        auto* show = w.findChild<QToolButton*>(QStringLiteral("objectShowAll"));
        auto* finder = w.findChild<QCheckBox*>(QStringLiteral("objectFinder"));
        auto* color = w.findChild<QComboBox*>(QStringLiteral("objectOverlayColor"));
        auto* opacity = w.findChild<QSpinBox*>(QStringLiteral("objectOverlayOpacity"));
        auto* outline = w.findChild<QSpinBox*>(QStringLiteral("objectOverlayOutline"));
        auto* manual = w.findChild<QRadioButton*>(QStringLiteral("objectRefreshMode1"));
        auto* never = w.findChild<QRadioButton*>(QStringLiteral("objectOverlayShow2"));
        auto* always = w.findChild<QRadioButton*>(QStringLiteral("objectOverlayShow1"));
        QVERIFY(refresh && refresh->isEnabled() && show && show->isCheckable() && !show->isChecked());
        QVERIFY(finder && finder->isChecked() && manual && never && always && color && opacity && outline);
        QVERIFY(color->count() == 13 && !color->itemIcon(6).isNull() && color->currentIndex() == 6);
        QVERIFY(opacity->value() == 32 && outline->value() == 0 && outline->maximum() == 50);
        const auto enter = [&](QPoint p) {
            QEnterEvent event(p, p, canvas->mapToGlobal(QPointF(p)));
            QApplication::sendEvent(canvas, &event);
        };
        const auto leave = [&] {
            QEvent event(QEvent::Leave);
            QApplication::sendEvent(canvas, &event);
        };
        const auto overlay = [&](QPoint p) {
            QImage image(canvas->size(), QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QPainter painter(&image);
            canvas->paintOverlay(painter, canvas->rect());
            painter.end();
            return image.pixelColor(p);
        };
        const QPoint red = canvas->fromDoc({50, 50}).toPoint(), blue = canvas->fromDoc({150, 145}).toPoint();
        enter(red);
        QCOMPARE(overlay(red).alpha(), 0);
        QTRY_COMPARE(overlay(red).alpha(), 82);
        QCOMPARE(overlay(blue).alpha(), 0);
        color->setCurrentIndex(1);
        opacity->setValue(100);
        QCOMPARE(overlay(red), QColor(0x85, 0xdc, 0x6a));
        never->click();
        QCOMPARE(overlay(red).alpha(), 0);
        always->click();
        opacity->setValue(0);
        outline->setValue(6);
        QCOMPARE(overlay(red).alpha(), 0);
        QVERIFY(overlay(canvas->fromDoc({75, 50}).toPoint()).alpha() > 0);
        opacity->setValue(100);
        leave();
        QCOMPARE(overlay(red).alpha(), 0);
        show->click();
        QTRY_COMPARE(overlay(blue).alpha(), 255);
        QCOMPARE(overlay(red).alpha(), 255);
        QCOMPARE(overlay(canvas->fromDoc({100, 100}).toPoint()).alpha(), 0);
        QTest::keyPress(canvas, Qt::Key_N);
        QVERIFY(show->isChecked());
        QTest::keyRelease(canvas, Qt::Key_N);
        QVERIFY(!show->isChecked());
        QCOMPARE(overlay(blue).alpha(), 0);
        QTest::keyPress(canvas, Qt::Key_N);
        QVERIFY(show->isChecked());
        QTest::keyRelease(canvas, Qt::Key_N);
        QVERIFY(!show->isChecked());
        QVERIFY(!d.hasSelection() && before == s->history().index());
        manual->click();
        s->pixelsChanged(s->docRect());
        enter(red);
        QTest::qWait(220);
        QCOMPARE(overlay(red).alpha(), 0);
        refresh->click();
        QTRY_COMPARE(overlay(red).alpha(), 255);
        finder->click();
        QCOMPARE(overlay(red).alpha(), 0);
        finder->click();
        QCOMPARE(overlay(red).alpha(), 255);
        QTest::mousePress(canvas, Qt::LeftButton, {}, red);
        QCOMPARE(overlay(red).alpha(), 0);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, red);
        QVERIFY(d.hasSelection() && d.selection().at(50, 50) == 255 && !d.selection().at(150, 145));
        QCOMPARE(overlay(red).alpha(), 255);
        s->deselect();
        show->click();
        w.setTool(Tool::Move);
        QVERIFY(!w.tools().object.showAll);
        w.setTool(Tool::ObjectSelection);
        enter(red);
        QCOMPARE(overlay(red).alpha(), 255);
        // Changer de source périme l'analyse, y compris si un travail de fond se termine ensuite.
        auto* composite = w.findChild<QCheckBox*>(QStringLiteral("objectAllLayers"));
        QVERIFY(composite);
        composite->click();
        QTest::qWait(180);
        QCOMPARE(overlay(red).alpha(), 0);
        refresh->click();
        QTRY_COMPARE(overlay(red).alpha(), 255);
        composite->click();
        s->addLayer();
        refresh->click();
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("Échantillonner tous les calques")));
        leave();
        QVERIFY(w.statusBar()->currentMessage().isEmpty());
        enter(red);
        composite->click();
        refresh->click();
        QTRY_COMPARE(overlay(red).alpha(), 255);
        // Le pinceau cherche sur l'image fusionnée avec son propre aperçu, même si celui de l'outil est masqué.
        never->click();
        w.setTool(Tool::AdjustmentBrush);
        auto* choose = w.findChild<QToolButton*>(QStringLiteral("adjustmentBrushChooseObject"));
        QVERIFY(choose);
        choose->click();
        enter(red);
        QTRY_COMPARE(overlay(red).alpha(), 82);
        QTest::keyPress(canvas, Qt::Key_Alt);
        QCOMPARE(overlay(red).alpha(), 0);
        QTest::keyRelease(canvas, Qt::Key_Alt);
        QTRY_COMPARE(overlay(red).alpha(), 82);
        w.setTool(Tool::ObjectSelection);
        always->click();
        refresh->click();
        QTRY_COMPARE(overlay(red).alpha(), 255);
        std::fill(px.begin(), px.end(), uint8_t(255));
        d.layer(0).pixels.writeRect({0, 0, 200, 200}, px.data(), 800);
        s->pixelsChanged(s->docRect());
        QCOMPARE(overlay(red).alpha(), 0);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, red);
        QVERIFY(!d.hasSelection());
    }

    void objectSelectionTool()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        // Un disque bleu de rayon 30, centré en (100, 100), sur l'arrière-plan blanc
        {
            std::vector<uint8_t> px(200 * 200 * 4);
            for (int y = 0; y < 200; ++y)
                for (int x = 0; x < 200; ++x) {
                    const bool in = (x - 100) * (x - 100) + (y - 100) * (y - 100) < 900;
                    uint8_t* q = &px[static_cast<size_t>(y * 200 + x) * 4];
                    q[0] = in ? 20 : 255;
                    q[1] = in ? 40 : 255;
                    q[2] = in ? 200 : 255;
                    q[3] = 255;
                }
            d.layer(0).pixels.writeRect({0, 0, 200, 200}, px.data(), 800);
            s->pixelsChanged(s->docRect());
        }
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(a.x(), a.y()));
            for (int i = 1; i <= 6; ++i) {
                const QPointF p = a + (b - a) * i / 6;
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(b.x(), b.y()));
        };
        const auto covered = [&] {
            double a = 0;
            for (int y = 0; y < 200; ++y)
                for (int x = 0; x < 200; ++x) a += d.selection().at(x, y) / 255.0;
            return a;
        };
        const double disc = std::numbers::pi * 900;
        // W : Sélection d'objet (premier outil du groupe)
        QTest::keyClick(&w, Qt::Key_W);
        QCOMPARE(w.tools().tool, Tool::ObjectSelection);
        // Rectangle autour du disque : le disque seul
        drag({55, 55}, {145, 145});
        QVERIFY(d.hasSelection());
        QVERIFY2(std::abs(covered() - disc) < disc * 0.06, qPrintable(QString::number(covered())));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Sélection d'objet"));
        // Alt sans « Soustraction d'objet » : la forme tracée est retirée
        w.tools().object.subtract = false;
        drag({100, 40}, {170, 170}, Qt::AltModifier);
        QVERIFY(d.selection().at(80, 100) == 255 && d.selection().at(120, 100) == 0);
        s->deselect();
        // Clic : l'objet sous le pointeur
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(100, 100));
        QVERIFY(std::abs(covered() - disc) < disc * 0.06);
        // « Contour net » décoché : un bord plus doux et un peu plus étendu
        const int sharp = d.selection().bounds().w;
        auto* hard = w.findChild<QCheckBox*>(QStringLiteral("objectHardEdge"));
        QVERIFY(hard && hard->isEnabled() && hard->isChecked());
        hard->click();
        s->deselect();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(100, 100));
        QVERIFY(d.selection().bounds().w > sharp && d.selection().at(100, 100) == 255);
        hard->click();
        // Mode Lasso
        s->deselect();
        w.tools().object.lasso = true;
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(60, 60));
        for (const QPointF q : {QPointF(140, 60), QPointF(140, 140), QPointF(60, 140), QPointF(60, 62)}) {
            QMouseEvent move(QEvent::MouseMove, QPointF(at(q.x(), q.y())), canvas->mapToGlobal(QPointF(at(q.x(), q.y()))), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(canvas, &move);
        }
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(60, 62));
        QVERIFY2(std::abs(covered() - disc) < disc * 0.06, qPrintable(QString::number(covered())));
        // Un clic sur le fond : rien
        s->deselect();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(10, 10));
        QVERIFY(!d.hasSelection());
        // Sélection › Sujet, et le bouton « Sélectionner le sujet » de la barre d'options
        w.command(QStringLiteral("select.subject"))->trigger();
        QVERIFY2(std::abs(covered() - disc) < disc * 0.1, qPrintable(QString::number(covered())));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Sujet"));
        s->deselect();
        QPushButton* subject = nullptr;
        for (QPushButton* b : w.findChildren<QPushButton*>(QStringLiteral("selectSubject")))
            if (b->isVisible()) subject = b;
        QVERIFY(subject && subject->isEnabled());
        subject->click();
        QVERIFY(d.hasSelection());
    }

    void maskAllObjects()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        // Un disque bleu de rayon 30 sur l'arrière-plan blanc
        {
            std::vector<uint8_t> px(200 * 200 * 4);
            for (int y = 0; y < 200; ++y)
                for (int x = 0; x < 200; ++x) {
                    const bool in = (x - 100) * (x - 100) + (y - 100) * (y - 100) < 900;
                    uint8_t* q = &px[static_cast<size_t>(y * 200 + x) * 4];
                    q[0] = in ? 20 : 255;
                    q[1] = in ? 40 : 255;
                    q[2] = in ? 200 : 255;
                    q[3] = 255;
                }
            d.layer(0).pixels.writeRect({0, 0, 200, 200}, px.data(), 800);
            s->notifyPixels(QRect(0, 0, 200, 200));
            s->commit(QStringLiteral("Remplir"));
        }
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        QCoreApplication::processEvents();
        // Masquer tous les objets : l'arrière-plan devient un calque, masqué hors du disque ; la sélection ne change pas
        QVERIFY(cmd("layer.maskAllObjects")->isEnabled());
        cmd("layer.maskAllObjects")->trigger();
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Masquer tous les objets"));
        const img::Layer& l = *d.activeLayer();
        QVERIFY(!l.background && l.mask && s->editingMask() && !d.hasSelection());
        QCOMPARE(l.mask->value(100, 100), uint8_t(255));
        QCOMPARE(l.mask->value(10, 10), uint8_t(0));
        int shown = 0;
        for (int y = 0; y < 200; ++y)
            for (int x = 0; x < 200; ++x) shown += l.mask->value(x, y) > 127;
        QVERIFY2(std::abs(shown - 2827) < 2827 / 10, qPrintable(QString::number(shown)));
        s->undo();
        QVERIFY(d.activeLayer()->background && !d.activeLayer()->mask);
        // Tout verrouillé : grisé
        s->editLayers([](img::Document& doc) { return doc.addLayer("Vide") >= 0; }, QStringLiteral("Nouveau calque"));
        s->setSelectedLock(img::LockAll, true);
        QCoreApplication::processEvents();
        QVERIFY(!cmd("layer.maskAllObjects")->isEnabled());

        // Options de contenu de calque… : seulement sur un calque de réglage ou de remplissage, sa boîte
        QVERIFY(!cmd("layer.layerContentOptions")->isEnabled());
        img::Adjustment adj;
        adj.kind = img::Adjustment::Kind::BrightnessContrast;
        s->newAdjustmentLayer(adj, QStringLiteral("Luminosité/Contraste 1"), QStringLiteral("Luminosité/Contraste"));
        QCoreApplication::processEvents();
        QVERIFY(cmd("layer.layerContentOptions")->isEnabled());
        // Calque de réglage : ses réglages dans le panneau Propriétés, rouvert au premier plan (Photoshop)
        ads::CDockWidget* properties = nullptr;
        for (auto* dock : w.findChildren<ads::CDockWidget*>())
            if (dock->objectName() == QLatin1String("properties")) properties = dock;
        QVERIFY(properties);
        properties->toggleView(false);
        QVERIFY(properties->isClosed());
        cmd("layer.layerContentOptions")->trigger();
        QVERIFY(!properties->isClosed());
        // Calque de remplissage : sa boîte
        {
            img::FillContent f;
            f.kind = img::FillContent::Kind::Solid;
            s->newFillLayer(f, QStringLiteral("Couleur 1"), QStringLiteral("Couleur"));
        }
        bool opened = false;
        QTimer::singleShot(0, &w, [&opened] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                opened = true;
                dlg->reject();
            }
        });
        cmd("layer.layerContentOptions")->trigger();
        QVERIFY(opened);
        // Verrouillé en entier : grisé (PhotoCraft #27154)
        s->setSelectedLock(img::LockAll, true);
        QCoreApplication::processEvents();
        QVERIFY(!cmd("layer.layerContentOptions")->isEnabled());
        s->setSelectedLock(img::LockAll, false);
        QCoreApplication::processEvents();
        QVERIFY(cmd("layer.layerContentOptions")->isEnabled());
    }

    // Un clic sur un autre calque rend la cible à l'image ; le calque déjà actif ne quitte qu'une couche alpha (PhotoCraft #29031).
    // Édition › Effacer supprime le tracé de travail choisi, pas les pixels, sans sélection (PhotoCraft #29600)
    void layerClickTargetsComposite()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        QVERIFY(s->newChannel(QStringLiteral("Alpha 1")));
        s->addLayer();
        s->fill(img::Rgba8{255, 0, 0, 255}, {}, QStringLiteral("rouge"));
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        const auto click = [&](int row) {
            QApplication::processEvents(); // la liste est reconstruite après coup
            const QRect r = list->visualItemRect(list->item(row));
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, {r.right() - 40, r.center().y()});
            QApplication::processEvents();
        };
        QTRY_COMPARE(list->count(), 2);
        const int alpha = img::alphaBase(s->doc());
        s->selectChannel(1, false);
        click(0); // le calque actif
        QCOMPARE(int(s->colorTarget()), 2);
        click(1); // l'arrière-plan
        QCOMPARE(s->doc().active(), 0);
        QVERIFY(s->allColorsTargeted());
        s->selectChannel(alpha, false);
        QCOMPARE(s->alphaTarget(), 0);
        click(1);
        QVERIFY(s->alphaTarget() < 0 && s->allColorsTargeted() && s->doc().active() == 0);

        s->setActiveLayer(1);
        const QImage before = s->render();
        const int work = s->drawingPath();
        s->pathAt(work)->subpaths = {img::Subpath{.knots = {img::Knot::corner(10, 10), img::Knot::corner(40, 30)}}};
        s->pathEdited(QStringLiteral("essai"));
        s->setActivePath(work);
        QCOMPARE(s->chosenPath(), work);
        QApplication::processEvents();
        QAction* clear = w.command(QStringLiteral("edit.clear"));
        QVERIFY(clear->isEnabled());
        clear->trigger();
        QVERIFY(s->paths().empty());
        QCOMPARE(s->render(), before);
        s->undo();
        QCOMPARE(s->paths().size(), size_t(1));
        // Avec une sélection, les pixels
        s->setActivePath(work);
        s->combineSelection(img::Mask::rect(60, 40, {0, 0, 5, 5}), img::Mask::Op::Replace, QStringLiteral("sel"));
        QApplication::processEvents();
        clear->trigger();
        QCOMPARE(s->paths().size(), size_t(1));
        QCOMPARE(s->doc().layer(1).pixels.pixel(2, 2).a, 0);
        s->markSaved(QString());
    }

    void windowsUpdates()
    {
        // Mise à jour de la version Windows (logique commune, testée partout) : versions, lecture de la release,
        // remplacement des fichiers avec retour en arrière
        QVERIFY(updater::isNewer(QStringLiteral("v0.5.10"), QStringLiteral("0.5.9")));
        QVERIFY(!updater::isNewer(QStringLiteral("v0.5.9"), QStringLiteral("0.5.9")));
        QVERIFY(!updater::isNewer(QStringLiteral("0.4"), QStringLiteral("0.5.9")));
        QVERIFY(!updater::isNewer(QStringLiteral("nightly"), QStringLiteral("0.5.9")));
        QString error;
        const auto r = updater::parseRelease(QByteArray(
            "{\"tag_name\":\"v1.2.3\",\"html_url\":\"https://example.org/r\",\"body\":\"notes\",\"assets\":["
            "{\"name\":\"Imagine-1.2.3-linux-x86_64.AppImage\",\"browser_download_url\":\"https://example.org/a\",\"size\":1,\"digest\":\"sha256:00\"},"
            "{\"name\":\"Imagine-1.2.3-windows-x64.zip\",\"browser_download_url\":\"https://example.org/w\",\"size\":42,\"digest\":\"sha256:ABCD\"},"
            "{\"name\":\"Imagine-1.2.3-windows-x64-setup.exe\",\"browser_download_url\":\"https://example.org/s\",\"size\":7},"
            "{\"name\":\"beauty-retouch.wasm\",\"browser_download_url\":\"https://example.org/p\",\"size\":3}]}"),
                                             &error);
        QVERIFY(r);
        QCOMPARE(r->version, QStringLiteral("1.2.3"));
        QCOMPARE(r->zip.url, QStringLiteral("https://example.org/w"));
        QCOMPARE(r->zip.size, 42);
        QCOMPARE(r->zip.sha256, QStringLiteral("abcd"));
        QCOMPARE(r->setup.url, QStringLiteral("https://example.org/s"));
        QVERIFY(r->setup.sha256.isEmpty());
        QCOMPARE(r->pageUrl, QStringLiteral("https://example.org/r"));
        QCOMPARE(r->notes, QStringLiteral("notes"));
        QVERIFY(!updater::installedBySetup());
        QVERIFY(!updater::parseRelease("{}", &error) && !error.isEmpty());
        // Sans empreinte SHA-256, le téléchargement est refusé avant tout accès au réseau
        QVERIFY(!updater::download(*r, r->setup, nullptr, &error) && error.contains(QStringLiteral("empreinte")));

        QTemporaryDir from, to;
        QVERIFY(from.isValid() && to.isValid());
        const auto write = [](const QString& path, const QByteArray& data) {
            QDir().mkpath(QFileInfo(path).absolutePath());
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
        };
        const auto read = [](const QString& path) {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<absent>");
        };
        const QDir src(from.path()), dst(to.path());
        QVERIFY(write(src.filePath("imagine.exe"), "new") && write(src.filePath("tls/p.dll"), "new p") &&
                write(dst.filePath("imagine.exe"), "old") && write(dst.filePath("keep.txt"), "keep"));
        QVERIFY(updater::replaceInstallation(from.path(), to.path(), &error));
        QCOMPARE(read(dst.filePath("imagine.exe")), QByteArray("new"));
        QCOMPARE(read(dst.filePath("tls/p.dll")), QByteArray("new p"));
        QCOMPARE(read(dst.filePath("keep.txt")), QByteArray("keep"));
        QCOMPARE(read(dst.filePath(QStringLiteral("imagine.exe") + updater::OldSuffix)), QByteArray("old"));
        updater::removeReplacedFiles(to.path());
        QVERIFY(!QFileInfo::exists(dst.filePath(QStringLiteral("imagine.exe") + updater::OldSuffix)));
        // Échec en cours de route (un fichier occupe la place d'un dossier) : tout est remis comme avant
        QVERIFY(write(src.filePath("imagine.exe"), "newer") && write(src.filePath("keep.txt/inside"), "x"));
        QVERIFY(!updater::replaceInstallation(from.path(), to.path(), &error) && !error.isEmpty());
        QCOMPARE(read(dst.filePath("imagine.exe")), QByteArray("new"));
        QCOMPARE(read(dst.filePath("keep.txt")), QByteArray("keep"));
        QVERIFY(!QFileInfo::exists(dst.filePath(QStringLiteral("imagine.exe") + updater::OldSuffix)));
    }

    void tooltipColors()
    {
        // Bulles d'aide : texte clair sur fond sombre, même quand le thème du bureau (GTK) impose les siennes
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QToolTip::showText(w.mapToGlobal(QPoint(100, 100)), QStringLiteral("Essai de bulle"), &w);
        QWidget* tip = nullptr;
        QTRY_VERIFY((tip = QApplication::topLevelAt(w.mapToGlobal(QPoint(100, 100)) + QPoint(10, 10)), true));
        for (QWidget* t : QApplication::topLevelWidgets())
            if (t->inherits("QTipLabel") && t->isVisible()) tip = t;
        QVERIFY(tip && tip->inherits("QTipLabel"));
        const QImage im = tip->grab().toImage();
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) im.save(shots + QStringLiteral("/bulle.png"));
        // Le fond est sombre ; le pixel le plus clair (le texte) est clair
        QVERIFY(qGray(im.pixel(im.width() / 2, im.height() - 3)) < 80);
        int light = 0;
        for (int y = 0; y < im.height(); ++y)
            for (int x = 0; x < im.width(); ++x) light = std::max(light, qGray(im.pixel(x, y)));
        QVERIFY(light > 170);
        QToolTip::hideText();
    }

    void propertiesTypeControls()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(900, 600, true);
        auto* s = canvas->session();
        auto* p = w.propertiesPanel();
        p->setFixedSize(315, 390);
        auto* scroll = p->findChild<QScrollArea*>();
        QVERIFY(scroll);
        img::TextContent t;
        t.text = "Imagine";
        t.size = 32;
        t.m = {1, 0, 0, 1, 160, 260};
        s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        QCoreApplication::processEvents();
        auto* character = p->findChild<CharacterPanel*>();
        auto* paragraph = p->findChild<ParagraphPanel*>();
        QVERIFY(character && paragraph);
        QCOMPARE(character->sizeBox()->currentText(), QStringLiteral("32 pt"));
        QTRY_COMPARE(scroll->horizontalScrollBar()->maximum(), 0);
        QVERIFY(!paragraph->alignButton(3)->isEnabled());
        auto* toggle = [&]() -> QToolButton* {
            for (auto* b : p->findChildren<QToolButton*>(QStringLiteral("propertiesSection")))
                if (b->text() == QStringLiteral("Caractère")) return b;
            return nullptr;
        }();
        QVERIFY(toggle);
        const int expanded = scroll->verticalScrollBar()->maximum();
        toggle->click();
        QTRY_VERIFY(!character->isVisibleTo(p) && scroll->verticalScrollBar()->maximum() < expanded);
        toggle->click();
        QTRY_VERIFY(character->isVisibleTo(p));
        character->sizeBox()->setEditText(QStringLiteral("48 pt"));
        emit character->sizeBox()->lineEdit()->editingFinished();
        QCOMPARE(s->doc().activeLayer()->text->size, 48.f);
        QCOMPARE(w.characterPanel()->sizeBox()->currentText(), QStringLiteral("48 pt"));
        character->styleButton(0)->click();
        QVERIFY(s->doc().activeLayer()->text->styles & img::CharStyle::FauxBold);
        paragraph->alignButton(1)->click();
        QCOMPARE(s->doc().activeLayer()->text->align, img::TextContent::Align::Center);
        paragraph->field(3)->setValue(12);
        QCOMPARE(s->doc().activeLayer()->text->spaceBefore, 12.f);
        character->antialiasBox()->setCurrentIndex(0);
        emit character->antialiasBox()->activated(0);
        QCOMPARE(int(s->doc().activeLayer()->text->antialias), 0);
        auto* vertical = p->findChild<QToolButton*>(QStringLiteral("type.orientation.vertical"));
        QVERIFY(vertical && vertical->isEnabled());
        vertical->click();
        QVERIFY(s->doc().activeLayer()->text->vertical);
        s->undo();
        QVERIFY(!s->doc().activeLayer()->text->vertical);
        w.command(QStringLiteral("type.convertToParagraphText"))->trigger();
        QVERIFY(s->doc().activeLayer()->text->box);
        QTRY_VERIFY(p->findChild<ParagraphPanel*>()->alignButton(3)->isEnabled());
        // La barre d'options suit le brouillon du masque, Propriétés le calque de texte resté actif.
        w.setTool(Tool::HorizontalTypeMask);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({60, 75}).toPoint());
        QVERIFY(canvas->isEditingText());
        QTest::keyClicks(canvas, QStringLiteral("Masque"));
        const float draftSize = w.tools().text.size;
        auto* layerCharacter = p->findChild<CharacterPanel*>();
        QVERIFY(layerCharacter);
        QCOMPARE(layerCharacter->sizeBox()->currentText(), QStringLiteral("48 pt"));
        layerCharacter->sizeBox()->setEditText(QStringLiteral("36 pt"));
        emit layerCharacter->sizeBox()->lineEdit()->editingFinished();
        QCOMPARE(s->doc().activeLayer()->text->size, 36.f);
        QCOMPARE(w.tools().text.size, draftSize);
        canvas->cancelText();
        w.setTool(Tool::Move);
        QCOMPARE(p->findChild<CharacterPanel*>()->sizeBox()->currentText(), QStringLiteral("36 pt"));
        s->addLayer();
        QVERIFY(!p->findChild<CharacterPanel*>() && !p->findChild<ParagraphPanel*>());
    }

    // Plusieurs calques de texte : ce que montrent et changent les options (PhotoCraft #25366, #26425)
    void textMixedOptions()
    {
        using S = img::CharStyle;
        ToolState tools;
        img::TextContent low, top;
        low.text = "Bas";
        low.styles = S::AllCaps;
        low.align = img::TextContent::Align::Right;
        top.text = "Haut";
        top.styles = S::FauxBold;
        tools.showText(top, 0, top.text.size(), 1, {&low}, &low);
        QVERIFY(tools.text.styles & S::AllCaps);
        QVERIFY(tools.text.styles & S::FauxBold);
        QCOMPARE(tools.text.align, img::TextContent::Align::Right);
        // Boîte de transformation étirée : le corps une fois appliquée (#26497)
        tools.textBox = std::array<double, 4>{2, 0, 0, 2};
        const float size = top.size;
        tools.showText(top, 0, top.text.size(), 1, {&low}, &low);
        QCOMPARE(tools.text.size, size * 2);
        tools.textBox.reset();

        // Le nom suit le texte, sauf un nom tapé, même égal au texte ; la copie le suit aussi
        MainWindow w;
        auto* s = w.newDocument(400, 300, true)->session();
        img::TextContent t;
        t.text = "Titre";
        t.m = {1, 0, 0, 1, 60, 160};
        s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        const int i = s->doc().active();
        const auto retype = [&](const char* text) {
            img::TextContent n = *s->doc().activeLayer()->text;
            n.text = text;
            s->setLayerText(s->doc().active(), n);
            s->commitText(QStringLiteral("Texte"));
            return QString::fromStdString(s->doc().activeLayer()->name);
        };
        QCOMPARE(retype("Autre"), QStringLiteral("Autre"));
        s->duplicateLayer();
        QCOMPARE(QString::fromStdString(s->doc().activeLayer()->name), QStringLiteral("Autre copie"));
        QCOMPARE(retype("Copie neuve"), QStringLiteral("Copie neuve"));
        s->setActiveLayer(i);
        s->renameLayer(i, QStringLiteral("Autre"));
        s->renameLayer(i, QStringLiteral("Nom"));
        QCOMPARE(retype("Encore"), QStringLiteral("Nom"));
    }

    void textSizeKeepsProperties()
    {
        QSettings().remove(QStringLiteral("taskBar"));
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(1800, 900, true);
        auto* s = canvas->session();
        w.setTool(Tool::Type);
        w.tools().text.size = 32;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({180, 420}).toPoint());
        QTest::keyClicks(canvas, QStringLiteral("Lorem Ipsum"));
        QTest::keyClick(canvas, Qt::Key_A, Qt::ControlModifier);
        QTRY_VERIFY(w.typeTaskBar() && w.typeTaskBar()->isVisible());
        auto* task = w.typeTaskBar()->findChild<QDoubleSpinBox*>(QStringLiteral("typeTaskBarSize"));
        QComboBox* top = nullptr;
        for (auto* box : w.findChildren<QComboBox*>(QStringLiteral("textSize")))
            if (box->isVisible()) top = box;
        QVERIFY(task && top);
        auto* panel = w.propertiesPanel();
        auto* scroll = panel->findChild<QScrollArea*>();
        QVERIFY(scroll);
        // Les actions rapides se répartissent sur une ou deux colonnes selon la place disponible.
        auto* convert = panel->findChild<QPushButton*>(QStringLiteral("type.convertToShape"));
        auto* warp = panel->findChild<QPushButton*>(QStringLiteral("type.warpText"));
        QVERIFY(!panel->findChild<QPushButton*>(QStringLiteral("type.convertToParagraphText"))); // pas pendant la saisie (PhotoCraft #18339)
        QVERIFY(convert && warp);
        panel->setFixedWidth(720);
        QTRY_VERIFY(convert->x() < warp->x());
        panel->setFixedWidth(315);
        QTRY_VERIFY(convert->y() < warp->y());
        QTRY_COMPARE(scroll->horizontalScrollBar()->maximum(), 0);
        scroll->setFixedHeight(120);
        QTRY_VERIFY(scroll->verticalScrollBar()->maximum() > 0);
        const auto drag = [&](QWidget* field, int dx) {
            QVERIFY(field);
            canvas->setFocus();
            QCoreApplication::processEvents();
            const QPointer<QDoubleSpinBox> width = panel->field(QStringLiteral("width"));
            QVERIFY(width);
            const double initial = width->value();
            auto* distribute = panel->findChild<QToolButton*>(QStringLiteral("layer.distribute.topEdges"));
            QVERIFY(distribute && !distribute->icon().isNull());
            const int horizontal = scroll->horizontalScrollBar()->maximum();
            auto* bar = scroll->verticalScrollBar();
            bar->setValue(bar->maximum());
            const int position = bar->value();
            const QPoint from(8, field->height() / 2);
            const QPoint global = field->mapToGlobal(from);
            QTest::mousePress(field, Qt::LeftButton, {}, from);
            const auto release = qScopeGuard([&] { QTest::mouseRelease(field, Qt::LeftButton, {}, from + QPoint(dx, 0)); });
            for (int step = 1; step <= 3; ++step) {
                const QPoint to = global + QPoint(step * dx / 3, 0);
                QMouseEvent move(QEvent::MouseMove, field->mapFromGlobal(to), to, Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(field, &move);
                QCoreApplication::processEvents();
                QVERIFY(width && panel->field(QStringLiteral("width")) == width);
                QCOMPARE(bar->value(), position);
                QCOMPARE(scroll->horizontalScrollBar()->maximum(), horizontal);
                QVERIFY(!distribute->icon().isNull());
                QCOMPARE(top->currentText(), w.tools().textUnits.format(task->value()));
                QCOMPARE(width->value(), double(img::contentBounds(*s->doc().activeLayer()).w));
                QVERIFY(width->value() != initial);
                QVERIFY(canvas->isEditingText());
            }
        };
        // Barre d'options : l'icône règle la valeur, glisser sur le champ y choisit du texte (PhotoCraft #16814)
        QLayout* row = top->parentWidget()->layout();
        drag(row->itemAt(row->indexOf(top) - 1)->widget(), 30);
        task->setValue(203.82);
        QCOMPARE(top->currentText(), w.tools().textUnits.format(203.82));
        QVERIFY(top->lineEdit()->width() >= top->fontMetrics().horizontalAdvance(top->currentText()) + 4);
        QVERIFY(task->width() >= task->sizeHint().width());
        drag(task->findChild<QLineEdit*>(), -30);
        auto* character = panel->findChild<CharacterPanel*>();
        QVERIFY(character && character->sizeBox()->currentText() == top->currentText());
        drag(character->sizeBox()->lineEdit(), 10);
        QCOMPARE(character->sizeBox()->currentText(), top->currentText());
        QTest::keyClick(canvas, Qt::Key_Home);
        QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
        character->styleButton(0)->click();
        QVERIFY(s->doc().activeLayer()->text->styleAt(0).styles & img::CharStyle::FauxBold);
        QVERIFY(!(s->doc().activeLayer()->text->styleAt(1).styles & img::CharStyle::FauxBold));
        canvas->cancelText();
    }

    void typeTaskBar()
    {
        QSettings().remove(QStringLiteral("taskBar"));
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto click = [&](double x, double y) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(x, y));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(x, y));
        };
        QAction* toggle = w.command(QStringLiteral("window.panel.contextualTaskBar"));
        QVERIFY(toggle && toggle->isEnabled() && toggle->isCheckable() && toggle->isChecked());
        w.setTool(Tool::Type);
        w.tools().text.size = 40;
        QVERIFY(!w.typeTaskBar() || !w.typeTaskBar()->isVisible()); // pas de saisie : pas de barre
        // Saisie : la barre flotte sous le texte, alignée sur son bord gauche, dans la vue
        click(60, 80);
        QTest::keyClicks(canvas, QStringLiteral("Lorem"));
        TypeTaskBar* bar = w.typeTaskBar();
        QVERIFY(bar && bar->isVisible() && bar->parentWidget() == canvas);
        const QRectF text = canvas->textEditRect();
        QVERIFY(!text.isEmpty());
        QVERIFY(bar->geometry().top() >= text.bottom() + 8);
        QVERIFY(std::abs(bar->x() - text.left()) <= 1);
        QVERIFY(canvas->rect().contains(bar->geometry()));
        // Les réglages : corps, alignement (au texte saisi et à la barre d'options)
        auto* size = bar->findChild<QDoubleSpinBox*>(QStringLiteral("typeTaskBarSize"));
        QVERIFY(size && size->value() == 40 && size->suffix() == QStringLiteral(" pt"));
        size->setValue(60);
        QCOMPARE(w.tools().text.size, 60.f);
        QCOMPARE(s->doc().activeLayer()->text->size, 60.f);
        bool sized = false;
        for (QComboBox* c : w.findChildren<QComboBox*>(QStringLiteral("textSize"))) sized = sized || c->currentText() == QStringLiteral("60 pt");
        QVERIFY(sized);
        // Hors de 0,01 à 1 296 pt : la borne la plus proche est posée et l'alerte le dit une fois (PhotoCraft #25606)
        for (const auto& [typed, kept] : {std::pair<const char*, float>{"0", 0.01f}, {"5000", 1296.f}, {"60", 60.f}}) {
            int alerts = 0;
            QTimer timer;
            connect(&timer, &QTimer::timeout, this, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                ++alerts;
                QCOMPARE(box->objectName(), QStringLiteral("typeSizeWarning"));
                QVERIFY(box->text().contains(QStringLiteral("La valeur la plus proche a été insérée")));
                box->accept();
            });
            timer.start(20);
            size->setFocus();
            size->selectAll();
            QTest::keyClicks(size, QLatin1String(typed));
            QTest::keyClick(size, Qt::Key_Return);
            QCOMPARE(s->doc().activeLayer()->text->size, kept);
            QTest::qWait(60);
            QCOMPARE(alerts, kept == 60 ? 0 : 1);
        }
        QCOMPARE(QString::fromStdString(s->doc().activeLayer()->text->text), QStringLiteral("Lorem")); // Entrée n'écrit pas dans le texte
        {
            // Le corps de la barre d'options s'arrondit au centième avant le contrôle des bornes (PhotoCraft #28398)
            QComboBox box;
            box.setEditable(true);
            const auto read = [&](double v, int kind) {
                box.setEditText(QLocale().toString(v, 'f', 3));
                return TypeFields::Units{kind, 72}.readSize(&box, true);
            };
            QCOMPARE(read(12.345, 0).points.value(), 12.35);
            QVERIFY(read(0.006, 0).points == 0.01 && read(0.006, 0).warning.isEmpty() && !read(0, 0).warning.isEmpty());
            QCOMPARE(read(12.345, 1).points.value(), 12.345);
            // Points traditionnels, 72,27 par pouce : tapés, listés ronds et bornés dans leur propre taille (PhotoCraft #26009)
            const TypeFields::Units traditional{0, 72, 72.27};
            box.setEditText(QStringLiteral("12"));
            QVERIFY(std::abs(traditional.readSize(&box).points.value() - 12 * 72 / 72.27) < 1e-9);
            box.setEditText(QStringLiteral("1 in"));
            QVERIFY(std::abs(traditional.readSize(&box).points.value() - 72) < 1e-9);
            box.setEditText(QStringLiteral("12"));
            QCOMPARE(traditional.format(traditional.readSize(&box, true).points.value()), TypeFields::Units{}.format(12));
            QVERIFY(std::abs(traditional.readSize(&box, true).points.value() - 12 * 72 / 72.27) < 1e-9);
            box.setEditText(TypeFields::Units{}.format(1300.86));
            QVERIFY(traditional.readSize(&box).points == 1296 && traditional.readSize(&box).warning.isEmpty());
            QCOMPARE(traditional.format(12 * 72 / 72.27), TypeFields::Units{}.format(12));
        }
        canvas->setFocus();
        bar->findChild<QToolButton*>(QStringLiteral("typeTaskBarAlign1"))->click();
        QCOMPARE(s->doc().activeLayer()->text->align, img::TextContent::Align::Center);
        QVERIFY(bar->findChild<QToolButton*>(QStringLiteral("typeTaskBarAlign1"))->isChecked());
        auto* family = bar->findChild<QFontComboBox*>(QStringLiteral("typeTaskBarFamily"));
        QVERIFY(family);
        for (const QString& f : QFontDatabase::families())
            if (f != family->currentFont().family() && !QFontDatabase::isPrivateFamily(f)) {
                family->setCurrentFont(QFont(f));
                family->activated(family->currentIndex());
                QCOMPARE(QString::fromStdString(s->doc().activeLayer()->text->family), family->currentFont().family());
                break;
            }
        // La barre suit le texte qui s'allonge
        bar->findChild<QToolButton*>(QStringLiteral("typeTaskBarAlign2"))->click(); // à droite : le texte s'allonge vers la gauche
        const int before = bar->x();
        QTest::keyClicks(canvas, QStringLiteral(" ipsum"));
        QTRY_VERIFY(bar->x() < before);
        QVERIFY(std::abs(bar->x() - canvas->textEditRect().left()) <= 1);
        // Menu ⋯ : Masquer la barre décoche Fenêtre › Barre des tâches contextuelle ; la recocher la remontre
        auto* menu = bar->findChild<QMenu*>(QStringLiteral("typeTaskBarMenu"));
        QVERIFY(menu);
        QStringList rows;
        for (const QAction* a : menu->actions()) rows << (a->isSeparator() ? QStringLiteral("-") : a->text());
        QCOMPARE(rows, (QStringList{QStringLiteral("Plus de propriétés"), QStringLiteral("-"), QStringLiteral("Masquer la barre"),
                                    QStringLiteral("Réinitialiser la position de la barre"), QStringLiteral("Épingler la position de la barre")}));
        // Plus de propriétés montre le panneau, et ne le ferme jamais (PhotoCraft #25606)
        QAction* properties = w.command(QStringLiteral("window.panel.properties"));
        QVERIFY(properties);
        if (properties->isChecked()) properties->trigger();
        QVERIFY(!properties->isChecked());
        for (int i = 0; i < 2; ++i) {
            menu->actions()[0]->trigger();
            QVERIFY(properties->isChecked() && canvas->isEditingText());
        }
        menu->actions()[2]->trigger();
        QVERIFY(!toggle->isChecked() && !bar->isVisible());
        toggle->setChecked(true);
        QVERIFY(bar->isVisible());
        // Déplacée par la poignée : elle garde son décalage et suit le texte pendant la saisie, replacée pour un autre texte
        bar->dragTo(QPoint(20, 20));
        QTest::keyClicks(canvas, QStringLiteral(" sit"));
        QVERIFY(bar->moved());
        QCOMPARE(bar->pos().y(), 20);
        canvas->commitText();
        QVERIFY(bar->isVisible() && bar->moved()); // le calque reste choisi : la même barre, au même endroit
        click(60, 170);
        QVERIFY(canvas->isEditingText() && bar->isVisible());
        QVERIFY(!bar->moved() && bar->pos() != QPoint(20, 20));
        // En bas de la vue : la barre passe au-dessus du texte
        QVERIFY(bar->geometry().bottom() <= canvas->textEditRect().top() || bar->geometry().top() >= canvas->textEditRect().bottom());
        // Épinglée : la position reste d'un texte à l'autre
        menu->actions()[4]->trigger();
        QVERIFY(bar->pinned());
        bar->dragTo(QPoint(30, 25));
        canvas->cancelText();
        click(200, 60);
        QVERIFY(canvas->isEditingText() && bar->isVisible() && bar->pos() == QPoint(30, 25));
        // Réinitialiser la position : de nouveau sous le texte, plus épinglée
        menu->actions()[3]->trigger();
        QVERIFY(!bar->pinned() && !bar->moved());
        QTRY_VERIFY(bar->pos() != QPoint(30, 25));
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
            QTest::keyClicks(canvas, QStringLiteral("Lorem ipsum"));
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/barre-texte.png"));
        }
        if (canvas->isEditingText()) canvas->cancelText();
        QSettings().remove(QStringLiteral("taskBar"));
        s->markSaved({});
    }

    // Barre du texte d'un calque choisi seul, sans saisie, et Plus d'options de texte (PhotoCraft)
    void typeLayerTaskBar()
    {
        QSettings().remove(QStringLiteral("taskBar"));
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::TextContent t;
        t.text = "Lorem";
        t.size = 32;
        t.m = {1, 0, 0, 1, 100, 100};
        const int at = s->newTextLayer(t);
        s->commit(QStringLiteral("Texte"));
        w.setTool(Tool::Move);
        const auto shown = [&] { return w.taskBarKind() == QStringLiteral("type") && w.typeTaskBar() && w.typeTaskBar()->isVisible(); };
        // Le calque choisi seul, sans saisie : sous lui, alignée sur son bord gauche
        QTRY_VERIFY(shown());
        TypeTaskBar* bar = w.typeTaskBar();
        const QRectF frame = canvas->textLayerRect(at);
        QVERIFY(bar->y() >= frame.bottom() + 8 && bar->y() < frame.bottom() + 40 && std::abs(bar->x() - frame.left()) <= 1);
        const QPoint place = bar->pos();
        // En saisie : la même barre, à la même place
        w.setTool(Tool::Type);
        const QPoint inside = canvas->fromDoc({120, 92}).toPoint();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, inside);
        QVERIFY(canvas->isEditingText() && shown() && w.typeTaskBar() == bar && bar->pos() == place);
        QVERIFY(canvas->textEditRect().toAlignedRect() == frame.toAlignedRect());
        canvas->commitText();
        w.setTool(Tool::Move);
        QVERIFY(shown());
        // Avec un outil de masque de texte sans saisie aussi : ses réglages, comme la barre d'options, sont ceux du calque
        for (const Tool t : {Tool::HorizontalTypeMask, Tool::VerticalTypeMask}) {
            w.setTool(t);
            QTRY_VERIFY(shown());
            auto* corps = w.typeTaskBar()->findChild<QDoubleSpinBox*>(QStringLiteral("typeTaskBarSize"));
            const double old = s->doc().layer(at).text->size;
            QCOMPARE(corps->value(), old);
            corps->setValue(old + 4);
            QCOMPARE(s->doc().layer(at).text->size, float(old + 4));
            QVERIFY(w.typeTaskBar()->findChild<QToolButton*>(QStringLiteral("typeTaskBarColor"))->isEnabled());
            corps->setValue(old);
        }
        // Une sélection ne la remplace pas ; Recadrage, deux calques choisis ou la bascule décochée, si
        s->selectMask(img::Mask::rect(400, 300, {10, 10, 50, 50}), QStringLiteral("Rectangle"));
        QTRY_VERIFY(shown());
        s->deselect();
        w.setTool(Tool::Crop);
        QVERIFY(!shown());
        w.setTool(Tool::Move);
        QTRY_VERIFY(shown());
        s->setLayerSelection({0, at}, at);
        QTRY_VERIFY(!shown());
        s->setLayerSelection({at}, at);
        QTRY_VERIFY(shown());
        bar = w.typeTaskBar();
        // Le corps, puis Plus d'options de texte : chacun un état d'historique
        const auto text = [&] { return *s->doc().layer(at).text; };
        const auto states = [&] { return s->history().count(); };
        auto before = states();
        bar->findChild<QDoubleSpinBox*>(QStringLiteral("typeTaskBarSize"))->setValue(40);
        QCOMPARE(text().size, 40.f);
        QCOMPARE(states(), before + 1);
        auto* options = bar->findChild<QToolButton*>(QStringLiteral("typeTaskBarOptions"));
        QVERIFY(options && options->menu() && !bar->findChild<QToolButton*>(QStringLiteral("typeTaskBarWarp")));
        for (const auto& [name, bit] : {std::pair{"typeTaskBarBold", img::CharStyle::FauxBold}, {"typeTaskBarItalic", img::CharStyle::FauxItalic},
                                        {"typeTaskBarUnderline", img::CharStyle::Underline}}) {
            auto* b = options->menu()->findChild<QToolButton*>(QLatin1String(name));
            QVERIFY(b && !b->isChecked());
            before = states();
            b->click();
            QVERIFY((text().styles & bit) && b->isChecked());
            QCOMPARE(states(), before + 1);
        }
        auto* leading = options->menu()->findChild<QDoubleSpinBox*>(QStringLiteral("typeTaskBarLeading"));
        auto* tracking = options->menu()->findChild<QDoubleSpinBox*>(QStringLiteral("typeTaskBarTracking"));
        QVERIFY(leading && tracking);
        QCOMPARE(leading->text(), QStringLiteral("(Auto)"));
        const auto type = [&](QDoubleSpinBox* box, const char* value) {
            int alerts = 0;
            QTimer timer;
            connect(&timer, &QTimer::timeout, this, [&] {
                if (auto* alert = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    ++alerts;
                    alert->accept();
                }
            });
            timer.start(20);
            options->menu()->popup(bar->mapToGlobal(QPoint(0, bar->height())));
            box->setFocus();
            box->selectAll();
            QTest::keyClicks(box, QLatin1String(value));
            QTest::keyClick(box, Qt::Key_Return);
            QTest::qWait(60);
            options->menu()->close();
            return alerts;
        };
        QCOMPARE(type(leading, "48"), 0);
        QCOMPARE(text().leading, 48.f);
        QCOMPARE(type(leading, "0"), 1);
        QCOMPARE(text().leading, 0.01f);
        QCOMPARE(type(leading, "a"), 0);
        QCOMPARE(text().leading, 0.f);
        QCOMPARE(leading->text(), QStringLiteral("(Auto)"));
        QCOMPARE(type(tracking, "200"), 0);
        QCOMPARE(text().tracking, 200);
        QCOMPARE(type(tracking, "20000"), 1);
        QCOMPARE(text().tracking, 10000);
        QCOMPARE(QString::fromStdString(text().text), QStringLiteral("Lorem"));
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
            options->menu()->popup(bar->mapToGlobal(QPoint(0, bar->height())));
            QTest::qWait(100);
            options->menu()->grab().save(shots + QStringLiteral("/options-texte.png"));
            options->menu()->close();
            bar->grab().save(shots + QStringLiteral("/barre-calque-texte.png"));
        }
        w.command(QStringLiteral("window.panel.contextualTaskBar"))->setChecked(false);
        QVERIFY(!bar->isVisible());
        QSettings().remove(QStringLiteral("taskBar"));
        s->markSaved({});
    }

    // Barres des tâches contextuelles de la sélection, du calque d'image et de la transformation manuelle (PhotoCraft)
    void panelMenu()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        auto* layers = w.findChild<ads::CDockWidget*>(QStringLiteral("layers"));
        QVERIFY(layers);
        // Seul le panneau affiché d'une zone est un enfant de la fenêtre : les autres se trouvent par la zone
        ads::CDockWidget* channels = nullptr;
        for (ads::CDockWidget* d : layers->dockAreaWidget()->dockWidgets())
            if (d->objectName() == QLatin1String("channels")) channels = d;
        QVERIFY(channels);
        layers->setAsCurrentTab();
        ads::CDockAreaWidget* area = layers->dockAreaWidget();
        auto* button = area->titleBar()->findChild<QToolButton*>(QStringLiteral("panelMenuButton"));
        QVERIFY(button);
        QVERIFY(button->isVisible());
        QMenu* menu = button->menu();
        const auto open = [](QMenu* m) {
            emit m->aboutToShow();
            QStringList labels;
            for (QAction* a : m->actions()) labels << (a->isSeparator() ? QString() : a->text());
            return labels;
        };
        const auto find = [](QMenu* m, const QString& label) -> QAction* {
            for (QAction* a : m->actions())
                if (a->text() == label) return a;
            return nullptr;
        };
        // Ordre de PhotoCraft : Groupe d'onglets, les lignes du panneau Calques, puis celles du dock
        const QStringList all = open(menu);
        QCOMPARE(all.mid(0, 7), (QStringList{QStringLiteral("Groupe d'onglets"), QString(), QStringLiteral("Calque d'après l'arrière-plan…"),
                                              QString(), QStringLiteral("Calque…"), QStringLiteral("Groupe…"), QStringLiteral("Dupliquer le calque…")}));
        QCOMPARE(all.mid(all.indexOf(QStringLiteral("Options de filtrage")) - 1), (QStringList{QString(), QStringLiteral("Options de filtrage"),
                                              QStringLiteral("Options de panneau…"), QString(), QStringLiteral("Réduire tous les groupes"), QString(),
                                              QStringLiteral("Découper les vignettes aux limites du calque"), QString(), QStringLiteral("Faire flotter"),
                                          QStringLiteral("Déplacer le panneau vers"), QStringLiteral("Fermer"),
                                          QStringLiteral("Fermer le groupe d'onglets"), QStringLiteral("Réduire"),
                                          QStringLiteral("Monter le groupe"), QStringLiteral("Descendre le groupe"),
                                          QStringLiteral("Faire flotter le groupe d'onglets")}));
        // Options de filtrage › Afficher les filtres : la ligne du filtre des calques
        auto* filterRow = w.findChild<QWidget*>(QStringLiteral("layerFilterRow"));
        QVERIFY(filterRow && filterRow->isVisible());
        QAction* showFilters = find(menu, QStringLiteral("Options de filtrage"))->menu()->actions().first();
        QVERIFY(showFilters->isChecked());
        showFilters->trigger();
        QVERIFY(!filterRow->isVisible());
        open(menu);
        showFilters = find(menu, QStringLiteral("Options de filtrage"))->menu()->actions().first();
        QVERIFY(!showFilters->isChecked());
        showFilters->trigger();
        QVERIFY(filterRow->isVisible());
        // Les onglets du groupe dans leur ordre, l'actif coché ; en choisir un l'affiche
        QMenu* group = menu->actions().first()->menu();
        QVERIFY(group);
        QStringList tabs;
        for (ads::CDockWidget* d : area->openedDockWidgets()) tabs << d->windowTitle();
        QCOMPARE(open(group), tabs);
        QVERIFY(find(group, layers->windowTitle())->isChecked());
        QVERIFY(!find(group, channels->windowTitle())->isChecked());
        find(group, channels->windowTitle())->trigger();
        QCOMPARE(area->currentDockWidget(), channels);
        // Couches, Tracés et Historique reprennent les lignes de leur menu du clic droit
        const QStringList channelRows = open(menu);
        QVERIFY(channelRows.indexOf(QStringLiteral("Nouvelle couche…")) > 1);
        QVERIFY(channelRows.indexOf(QStringLiteral("Nouvelle couche…")) < channelRows.indexOf(QStringLiteral("Faire flotter")));
        // Caractère et Outils prédéfinis reprennent leur menu ; Tracés n'a pas de lignes (PhotoCraft)
        for (const char* id : {"character", "toolPresets", "brushSettings", "histogram", "info", "swatches", "characterStyles", "paragraphStyles"}) {
            QMenu rows;
            w.panelMenuRows(QLatin1String(id), rows);
            QVERIFY2(!rows.isEmpty(), id);
        }
        // Seules les commandes de fermeture suivent Réinitialiser dans le menu du panneau Caractère.
        w.command(QStringLiteral("window.panel.character"))->trigger();
        QWidget* ancestor = w.characterPanel();
        while (ancestor && !qobject_cast<ads::CDockWidget*>(ancestor)) ancestor = ancestor->parentWidget();
        auto* character = qobject_cast<ads::CDockWidget*>(ancestor);
        QVERIFY(character && character->dockAreaWidget());
        auto* flyout = character->dockAreaWidget()->titleBar()->findChild<QToolButton*>(QStringLiteral("panelMenuButton"));
        QVERIFY(flyout && flyout->menu());
        const QStringList characterRows = open(flyout->menu());
        QCOMPARE(characterRows.first(), QStringLiteral("Groupe d'onglets"));
        QCOMPARE(characterRows.last(4), (QStringList{QStringLiteral("Réinitialiser les caractères"), QString(), QStringLiteral("Fermer"),
                                                     QStringLiteral("Fermer le groupe d'onglets")}));
        find(flyout->menu(), QStringLiteral("Fermer"))->trigger();
        QVERIFY(!w.characterPanel()->isVisible());
        QMenu pathRows;
        w.panelMenuRows(QStringLiteral("paths"), pathRows);
        QVERIFY(pathRows.isEmpty());
        // Propriétés : rien sans masque pour cible ; avec lui, Options du masque puis ses trois chargements
        {
            Session* s = canvas->session();
            QMenu none;
            w.panelMenuRows(QStringLiteral("properties"), none);
            QVERIFY(none.isEmpty());
            s->doc().layer(0).background = false;
            QVERIFY(s->addMask(Session::MaskKind::RevealAll));
            s->setEditingMask(true);
            QMenu rows;
            w.panelMenuRows(QStringLiteral("properties"), rows);
            QStringList labels;
            for (QAction* a : rows.actions()) labels << (a->isSeparator() ? QString() : a->text());
            QCOMPARE(labels, (QStringList{QStringLiteral("Options du masque de fusion…"), QString(), QStringLiteral("Ajouter le masque à la sélection"),
                                          QStringLiteral("Soustraire le masque de la sélection"), QStringLiteral("Intersection du masque avec la sélection")}));
            rows.actions()[2]->trigger();
            QVERIFY(s->doc().hasSelection());
            s->setEditingMask(false);
        }
        // Le panneau Couleur ajoute ses lignes entre le groupe d'onglets et celles du dock
        auto* color = w.findChild<ads::CDockWidget*>(QStringLiteral("color"));
        color->setAsCurrentTab();
        QMenu* colorMenu = color->dockAreaWidget()->titleBar()->findChild<QToolButton*>(QStringLiteral("panelMenuButton"))->menu();
        const QStringList colorRows = open(colorMenu);
        QVERIFY(colorRows.contains(QStringLiteral("Rampe en couleurs Web")));
        QVERIFY(colorRows.indexOf(QStringLiteral("Rampe en couleurs Web")) < colorRows.indexOf(QStringLiteral("Faire flotter")));
        // Monter le groupe : la zone passe avant sa voisine dans la colonne
        auto* split = qobject_cast<QSplitter*>(area->parentWidget());
        QVERIFY(split && split->orientation() == Qt::Vertical);
        const int at = split->indexOf(area);
        QVERIFY(at > 0);
        open(menu);
        find(menu, QStringLiteral("Monter le groupe"))->trigger();
        QCOMPARE(split->indexOf(area), at - 1);
        open(menu);
        find(menu, QStringLiteral("Descendre le groupe"))->trigger();
        QCOMPARE(split->indexOf(area), at);
        // Fermer : le panneau affiché seulement
        open(menu);
        find(menu, QStringLiteral("Fermer"))->trigger();
        QTRY_VERIFY(channels->isClosed());
        QVERIFY(!layers->isClosed());
        channels->toggleView(true);
        // Faire flotter le groupe d'onglets : le groupe entier dans sa fenêtre ; Ancrer le panneau le remet dans un groupe ancré
        open(menu);
        find(menu, QStringLiteral("Faire flotter le groupe d'onglets"))->trigger();
        QTRY_VERIFY(layers->isInFloatingContainer());
        QCOMPARE(layers->dockAreaWidget(), channels->dockAreaWidget());
        ads::CDockAreaWidget* floated = layers->dockAreaWidget();
        QMenu* floatMenu = floated->titleBar()->findChild<QToolButton*>(QStringLiteral("panelMenuButton"))->menu();
        floated->setCurrentDockWidget(layers);
        const QStringList floatRows = open(floatMenu);
        QVERIFY(floatRows.contains(QStringLiteral("Ancrer le panneau")));
        QVERIFY(!floatRows.contains(QStringLiteral("Monter le groupe")));
        find(floatMenu, QStringLiteral("Ancrer le panneau"))->trigger();
        QTRY_VERIFY(!layers->isInFloatingContainer());
    }

    // Formes dynamiques : le Rectangle en donne une, le panneau Propriétés montre L, H et les rayons, la barre des
    // tâches du calque de forme modifie fond, contour et rayons ; une retouche du tracé en fait un tracé normal
    // Les deux boutons de Propriétés visent le trait affiché même avec plusieurs calques sélectionnés (#24703).
    void liveLineButtons()
    {
        MainWindow w;
        w.resize(1440, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(500, 300, false);
        QTRY_VERIFY(canvas->width() > 100);
        auto* s = canvas->session();
        auto& d = s->doc();
        const int dots = d.active();
        d.activeLayer()->pixels.fillRect({20, 20, 10, 15}, {255, 0, 0, 255});
        const auto draw = [&](Tool tool, QPointF a, QPointF b) {
            w.setTool(tool);
            w.tools().shape.mode = ToolState::ShapeMode::Shape;
            w.tools().shape.weight = 4;
            QTest::mousePress(canvas, Qt::LeftButton, {}, canvas->fromDoc(a).toPoint());
            QTest::mouseMove(canvas, canvas->fromDoc(b).toPoint());
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->fromDoc(b).toPoint());
        };
        draw(Tool::Rectangle, {40, 50}, {120, 110});
        const int rect = d.active();
        draw(Tool::Line, {160, 130}, {300, 210});
        const int line = d.active();
        QVERIFY(line != rect && d.layer(line).vmask && d.layer(rect).vmask);
        const auto live = [&] { return img::liveShape(*d.layer(line).vmask); };
        QVERIFY(live() && live()->kind == img::LiveShape::Kind::Line);
        const img::LiveShape first = *live();
        const auto box = img::layerFrame(d.layer(line));
        const auto original = d.layer(rect).vmask->path;
        d.setLayerSelected(rect, true);
        s->commit(QStringLiteral("Deux formes"));
        auto* props = w.findChild<PropertiesPanel*>();
        QVERIFY(props);
        const auto button = [&](bool horizontal) {
            props->refresh();
            return props->findChild<QToolButton*>(horizontal ? QStringLiteral("edit.transform.flipHorizontal")
                                                              : QStringLiteral("edit.transform.flipVertical"));
        };
        for (const bool horizontal : {true, false}) {
            const int index = s->history().index();
            auto* flip = button(horizontal);
            QVERIFY(flip && flip->isEnabled());
            flip->click();
            QCOMPARE(s->history().index(), index + 1);
            QVERIFY(d.layer(rect).vmask->path == original);
            QCOMPARE(d.active(), line);
            QVERIFY(d.isSelected(rect) && d.isSelected(line));
            QVERIFY(live());
            const auto mirror = [&](img::P2 p) {
                if (horizontal) p[0] = box.x + box.right() - p[0];
                else p[1] = box.y + box.bottom() - p[1];
                return p;
            };
            QCOMPARE(live()->from, mirror(first.from));
            QCOMPARE(live()->to, mirror(first.to));
            s->undo();
            QVERIFY(live() && *live() == first);
        }
        // Un calque lié suit le trait autour du centre du trait, même hors de son cadre.
        d.setLayerSelected(rect, true);
        d.setLayerSelected(dots, true);
        s->toggleLinkLayers();
        d.setLayerSelected(rect, false);
        d.setLayerSelected(dots, false);
        QVERIFY(d.layer(line).link && d.layer(rect).link == d.layer(line).link && d.layer(dots).link == d.layer(line).link);
        const int before = s->history().index();
        auto* flip = button(true);
        QVERIFY(flip && flip->isEnabled());
        flip->click();
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(img::layerFrame(d.layer(rect)), (img::Rect{box.x + box.right() - 120, 50, 80, 60}));
        QCOMPARE(img::contentBounds(d.layer(dots)), (img::Rect{box.x + box.right() - 30, 20, 10, 15}));
        QVERIFY(!d.isSelected(rect) && !d.isSelected(dots));
        s->undo();
        QVERIFY(d.layer(rect).vmask->path == original);
        QCOMPARE(img::contentBounds(d.layer(dots)), (img::Rect{20, 20, 10, 15}));
        s->setLayerLocks(dots, img::LockPosition);
        flip = button(true);
        QVERIFY(flip && !flip->isEnabled());
        QVERIFY(live() && *live() == first);
    }

    void editLineAngle()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(240, 200, false)->session();
        const auto first = img::liveLine({40, 70}, {160, 130}, 6, false, true, 12, 16, -25);
        img::ShapeStroke stroke;
        stroke.dashes = {3.5, 1.75, 0, 2};
        stroke.dashOffset = -1.25;
        const int index = s->newShapeLayer(img::livePath(first), {0, 0, 200, 255}, QStringLiteral("Trait"), stroke, {}, true, first);
        auto* props = w.findChild<PropertiesPanel*>();
        QVERIFY(props);
        const auto field = [&] {
            props->refresh();
            return props->findChild<QDoubleSpinBox*>(QStringLiteral("transformAngle"));
        };
        const auto live = [&] { return img::liveShape(*s->doc().layer(index).vmask); };
        const int before = s->history().index();
        auto* angle = field();
        QVERIFY(angle && angle->isEnabled() && !angle->isReadOnly());
        QCOMPARE(angle->value(), 26.57);
        emit angle->editingFinished();
        QCOMPARE(s->history().index(), before);
        QVERIFY(live() && *live() == first);
        angle->setValue(-90);
        emit angle->editingFinished();
        QCOMPARE(s->history().index(), before + 1);
        QVERIFY(live() && img::lineAngle(*live()) == -90);
        const double half = std::hypot(60., 30.);
        img::LiveShape expected = first;
        expected.from = {100, 100 + half};
        expected.to = {100, 100 - half};
        QVERIFY(*live() == expected);
        QVERIFY(s->doc().layer(index).stroke == stroke);
        s->undo();
        QVERIFY(live() && *live() == first);
        s->redo();
        QVERIFY(live() && *live() == expected);
        angle = field();
        QVERIFY(angle);
        QCOMPARE(angle->value(), -90.);
        angle->setValue(37.25);
        emit angle->editingFinished();
        QVERIFY(live() && std::abs(img::lineAngle(*live()) - 37.25) < 1e-9);
        QVERIFY(std::abs(img::lineFrameSize(*live())->first - 2 * half) < 1e-9);
        s->setLayerLocks(index, img::LockPosition);
        angle = field();
        QVERIFY(angle && !angle->isEnabled());
        angle->setValue(0);
        emit angle->editingFinished();
        QVERIFY(live() && std::abs(img::lineAngle(*live()) - 37.25) < 1e-9);
    }

    void liveShapes()
    {
        QSettings().remove(QStringLiteral("taskBar"));
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(a.x(), a.y()));
            for (int i = 1; i <= 6; ++i) {
                const QPointF p = a + (b - a) * i / 6;
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(b.x(), b.y()));
        };
        w.setTool(Tool::Rectangle);
        drag({40, 40}, {140, 100});
        const int index = s->doc().active();
        QVERIFY(s->doc().layer(index).shape);
        const img::LiveShape* live = img::liveShape(*s->doc().layer(index).vmask);
        QVERIFY(live && live->kind == img::LiveShape::Kind::Rect);
        const double w0 = live->rect[2], h0 = live->rect[3];
        QVERIFY(w0 > 90 && h0 > 50);
        // Barre des tâches du rectangle : sous la forme, alignée sur son bord gauche
        w.setTool(Tool::Move);
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("shape"));
        QCOMPARE(w.taskBar()->x(), qRound(canvas->fromDoc({live->rect[0], 0}).x()));
        QVERIFY(w.taskBar()->y() >= canvas->fromDoc({0, live->rect[1] + h0}).y());
        // Rayon de tous les angles, puis d'un angle : un état « Modifier la forme » chacun
        w.taskBar()->findChild<QDoubleSpinBox*>(QStringLiteral("shapeTaskBarRadius"))->setValue(12);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Modifier la forme"));
        live = img::liveShape(*s->doc().layer(index).vmask);
        QVERIFY(live && live->radii == (std::array<double, 4>{12, 12, 12, 12}));
        QTRY_VERIFY(w.taskBar()->findChild<QDoubleSpinBox*>(QStringLiteral("shapeTaskBarRadiusBottomLeft")));
        w.taskBar()->findChild<QDoubleSpinBox*>(QStringLiteral("shapeTaskBarRadiusBottomLeft"))->setValue(4);
        live = img::liveShape(*s->doc().layer(index).vmask);
        QVERIFY(live && live->radii == (std::array<double, 4>{12, 12, 12, 4}));
        // Contour : épaisseur et type
        QTRY_VERIFY(w.taskBar()->findChild<QDoubleSpinBox*>(QStringLiteral("shapeTaskBarStrokeWidth")));
        w.taskBar()->findChild<QDoubleSpinBox*>(QStringLiteral("shapeTaskBarStrokeWidth"))->setValue(3);
        QVERIFY(s->doc().layer(index).stroke && s->doc().layer(index).stroke->width == 3.f);
        QTRY_VERIFY(w.taskBar()->findChild<QComboBox*>(QStringLiteral("shapeTaskBarStrokeType")));
        emit w.taskBar()->findChild<QComboBox*>(QStringLiteral("shapeTaskBarStrokeType"))->activated(1);
        QVERIFY(!s->doc().layer(index).stroke->dashes.empty());
        // Panneau Propriétés : section Forme ; L change la largeur, coin haut gauche et rayons gardés
        PropertiesPanel* props = w.propertiesPanel();
        props->refresh();
        auto* width = props->findChild<QDoubleSpinBox*>(QStringLiteral("liveShapeWidth"));
        QVERIFY(width && width->value() == w0);
        QVERIFY(props->findChild<QDoubleSpinBox*>(QStringLiteral("liveShapeRadiusBottomLeft"))->value() == 4);
        const double x0 = live->rect[0];
        width->setValue(150);
        live = img::liveShape(*s->doc().layer(index).vmask);
        QVERIFY(live && live->rect[2] == 150 && live->rect[0] == x0 && live->radii[3] == 4);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Modifier la forme"));
        w.command(QStringLiteral("edit.undo"))->trigger();
        live = img::liveShape(*s->doc().layer(index).vmask);
        QVERIFY(live && live->rect[2] == w0);
        // Une taille au centième se saisit et se relit telle quelle, comme dans la section Transformer
        props->refresh();
        for (const auto& [name, side] : {std::pair("liveShapeWidth", 2), std::pair("liveShapeHeight", 3)}) {
            auto* field = props->findChild<QDoubleSpinBox*>(QLatin1String(name));
            QVERIFY(field);
            field->setValue(40.25);
            live = img::liveShape(*s->doc().layer(index).vmask);
            QVERIFY(live && live->rect[size_t(side)] == 40.25);
            QTRY_VERIFY(props->findChild<QDoubleSpinBox*>(QLatin1String(name)) && props->findChild<QDoubleSpinBox*>(QLatin1String(name))->value() == 40.25);
            w.command(QStringLiteral("edit.undo"))->trigger();
            props->refresh();
        }
        live = img::liveShape(*s->doc().layer(index).vmask);
        QVERIFY(live && live->rect[2] == w0 && live->rect[3] == h0);
        // Sélection de tracé : le rectangle déplacé reste dynamique
        live = img::liveShape(*s->doc().layer(index).vmask);
        const double cx = live->rect[0] + live->rect[2] / 2, cy = live->rect[1] + live->rect[3] / 2, left = live->rect[0];
        s->setActivePath(Session::kLayerPath);
        w.setTool(Tool::PathSelection);
        drag({cx, cy}, {cx + 10, cy});
        live = img::liveShape(*s->doc().layer(index).vmask);
        QVERIFY(live && std::abs(live->rect[0] - (left + 10)) < 0.5);
        const auto box = live->rect;
        const int steps = s->history().index();
        QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
        QTest::keyClick(canvas, Qt::Key_Down);
        live = img::liveShape(*s->doc().layer(index).vmask);
        QVERIFY(live && live->rect[0] == box[0] + 10 && live->rect[1] == box[1] + 1);
        QCOMPARE(s->history().index(), steps + 1);
        s->undo();
        live = img::liveShape(*s->doc().layer(index).vmask);
        QVERIFY(live && live->rect == box);
        // Supprimer le point d'ancrage : la question ; Non ne change rien, Oui fait un tracé normal
        const auto answer = [&](QMessageBox::StandardButton button) {
            QTimer::singleShot(0, [button] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box && box->objectName() == QStringLiteral("liveShapePrompt"));
                box->button(button)->click();
            });
        };
        w.setTool(Tool::DeleteAnchorPoint);
        const img::Path before = s->doc().layer(index).vmask->path;
        const img::PathPoint corner = before.subpaths[0].knots[0].anchor;
        answer(QMessageBox::No);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(corner.x, corner.y));
        QVERIFY(s->doc().layer(index).vmask->path == before && img::liveShape(*s->doc().layer(index).vmask));
        answer(QMessageBox::Yes);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(corner.x, corner.y));
        QVERIFY(s->doc().layer(index).vmask->path.subpaths[0].knots.size() == before.subpaths[0].knots.size() - 1);
        QVERIFY(!img::liveShape(*s->doc().layer(index).vmask));
        // Un tracé quelconque garde la barre, sans Rayon des angles (PhotoCraft #29033)
        QTRY_VERIFY(w.taskBarKind() == QStringLiteral("shape") && w.taskBar()->findChild<QToolButton*>(QStringLiteral("shapeTaskBarCorners"))->isHidden());
        w.command(QStringLiteral("edit.undo"))->trigger();
        QVERIFY(img::liveShape(*s->doc().layer(index).vmask)); // l'annulation rend la forme dynamique
        w.setTool(Tool::Move);
        // Dupliquer le calque, sans boîte de dialogue
        const int count = s->doc().layerCount();
        QTRY_VERIFY(w.taskBar()->findChild<QToolButton*>(QStringLiteral("shapeTaskBarDuplicate")));
        w.taskBar()->findChild<QToolButton*>(QStringLiteral("shapeTaskBarDuplicate"))->click();
        QCOMPARE(s->doc().layerCount(), count + 1);
        QVERIFY(img::liveShape(*s->doc().activeLayer()->vmask));
        // Calque verrouillé : plus de barre ; masqué, elle reste (PhotoCraft #29097)
        s->setLayerLocks(s->doc().active(), img::LockAll);
        QTRY_VERIFY(w.taskBarKind() != QStringLiteral("shape"));
        s->setLayerLocks(s->doc().active(), 0);
        s->setLayerVisible(s->doc().active(), !s->doc().activeLayer()->visible);
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("shape"));
        s->setLayerVisible(s->doc().active(), !s->doc().activeLayer()->visible);
        // Ellipse : la barre, sans Rayon des angles (PhotoCraft #29033)
        w.setTool(Tool::EllipseShape);
        drag({150, 120}, {250, 180});
        const img::LiveShape* ellipse = img::liveShape(*s->doc().activeLayer()->vmask);
        QVERIFY(ellipse && ellipse->kind == img::LiveShape::Kind::Ellipse);
        const auto barAfter = [&](bool corners) {
            const auto button = [&] { return w.taskBar() ? w.taskBar()->findChild<QToolButton*>(QStringLiteral("shapeTaskBarCorners")) : nullptr; };
            return QTest::qWaitFor([&] { return w.taskBarKind() == QStringLiteral("shape") && w.taskBar()->isVisible() && button() && button()->isHidden() != corners; });
        };
        QVERIFY(barAfter(false));
        {
            // Un tracé quelconque aussi ; un seul rayon pour un triangle et un polygone, en un état
            img::Path plain;
            plain.subpaths.push_back({true, {img::Knot::corner(60, 60), img::Knot::corner(140, 60), img::Knot::corner(100, 120)}});
            const int kept = s->history().index();
            s->newShapeLayer(plain, {0, 255, 0, 255}, QStringLiteral("Forme"));
            w.setTool(Tool::Move);
            QVERIFY(!img::liveShape(*s->doc().activeLayer()->vmask) && barAfter(false));
            for (const Tool tool : {Tool::Triangle, Tool::Polygon}) {
                s->setActiveLayer(0);
                w.setTool(tool);
                drag({60, 60}, {180, 140});
                w.setTool(Tool::Move);
                QVERIFY(barAfter(true));
                QVERIFY(!w.taskBar()->findChild<QDoubleSpinBox*>(QStringLiteral("shapeTaskBarRadiusTopLeft")));
                const int before = s->history().index();
                w.taskBar()->findChild<QDoubleSpinBox*>(QStringLiteral("shapeTaskBarRadius"))->setValue(12);
                const img::LiveShape* round = img::liveShape(*s->doc().activeLayer()->vmask);
                QVERIFY(round && round->cornerRadius == 12);
                QCOMPARE(s->history().index(), before + 1);
            }
            while (s->history().index() > kept) s->undo();
        }
        // Triangle, Polygone, Étoile, Trait : formes dynamiques aussi
        const auto kindAfter = [&](Tool tool, QPointF a, QPointF b) {
            s->setActiveLayer(0); // hors des poignées de la forme précédente
            w.setTool(tool);
            drag(a, b);
            const img::LiveShape* l = img::liveShape(*s->doc().activeLayer()->vmask);
            return l ? std::optional(l->kind) : std::nullopt;
        };
        QCOMPARE(kindAfter(Tool::Triangle, {20, 20}, {80, 70}), std::optional(img::LiveShape::Kind::Triangle));
        QCOMPARE(kindAfter(Tool::Star, {20, 20}, {80, 70}), std::optional(img::LiveShape::Kind::Polygon));
        QCOMPARE(kindAfter(Tool::Line, {20, 150}, {200, 150}), std::optional(img::LiveShape::Kind::Line));
        QCOMPARE(kindAfter(Tool::Polygon, {200, 20}, {280, 90}), std::optional(img::LiveShape::Kind::Polygon));
        // Côtés du polygone dans le panneau Propriétés : son propre libellé d'historique
        props->refresh();
        auto* sides = props->findChild<QSpinBox*>(QStringLiteral("liveShapeSides"));
        QVERIFY(sides);
        sides->setValue(7);
        QCOMPARE(img::liveShape(*s->doc().activeLayer()->vmask)->sides, 7);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Modifier les côtés du polygone"));
        // Trait : Transformer montre sa longueur et son épaisseur ; L le met à la longueur voulue, angle gardé
        w.setTool(Tool::Line);
        w.tools().shape.weight = 6;
        drag({20, 30}, {140, 120});
        const int lineIndex = s->doc().active();
        const img::LiveShape* lv = img::liveShape(*s->doc().activeLayer()->vmask);
        QVERIFY(lv && lv->kind == img::LiveShape::Kind::Line);
        const double angle = img::lineAngle(*lv);
        props->refresh();
        auto* lw = props->findChild<QDoubleSpinBox*>(QStringLiteral("width"));
        auto* lh = props->findChild<QDoubleSpinBox*>(QStringLiteral("height"));
        QVERIFY(lw && lh && lw->decimals() == 2 && std::abs(lw->value() - img::lineFrameSize(*lv)->first) < 0.01 && lh->value() == 6);
        QVERIFY(props->findChild<QDoubleSpinBox*>(QStringLiteral("transformAngle")));
        lw->setValue(100);
        emit lw->editingFinished();
        lv = img::liveShape(*s->doc().layer(lineIndex).vmask);
        QVERIFY(lv && std::abs(img::lineFrameSize(*lv)->first - 100) < 1e-6 && std::abs(img::lineAngle(*lv) - angle) < 1e-6);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Mettre à l'échelle les tracés"));
        // Les pointes et les réglages par défaut de l'outil sont indépendants tant que la case reste décochée.
        auto* tip = props->findChild<QCheckBox*>(QStringLiteral("liveShapeArrowEnd"));
        QVERIFY(tip && !tip->isChecked());
        tip->click();
        QVERIFY(img::liveShape(*s->doc().layer(lineIndex).vmask)->arrowEnd);
        QVERIFY(!w.tools().shape.arrowEnd);
        props->findChild<QCheckBox*>(QStringLiteral("liveShapeArrowDefault"))->click();
        QVERIFY(w.tools().shape.arrowEnd);
        props->field(QStringLiteral("liveShapeArrowWidth"))->setValue(12);
        props->field(QStringLiteral("liveShapeArrowLength"))->setValue(16);
        props->field(QStringLiteral("liveShapeArrowConcavity"))->setValue(-25);
        lv = img::liveShape(*s->doc().layer(lineIndex).vmask);
        QVERIFY(lv && lv->arrowWidth == 12 && lv->arrowLength == 16 && lv->arrowConcavity == -25);
        QCOMPARE(w.tools().shape.arrowConcavity, -25.);
        s->undo();
        QVERIFY(img::liveShape(*s->doc().layer(lineIndex).vmask)->arrowConcavity != -25);
        // Symétrie axe horizontal : le trait reste dynamique
        w.command(QStringLiteral("edit.transform.flipHorizontal"))->trigger();
        QVERIFY(img::liveShape(*s->doc().layer(lineIndex).vmask));
    }

    // Mode Masque avec l'outil Déplacement et les commandes de transformation : le cadre de ce que le masque
    // sélectionne est montré à côté de celui du calque (PhotoCraft 8d6ded454f)
    void quickMaskMoveControls()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::Move);
        w.tools().move.transformControls = true;
        QVERIFY(!canvas->quickMaskControlsRect());
        s->combineSelection(img::Mask::rect(300, 200, {40, 30, 100, 50}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        s->toggleQuickMask();
        QVERIFY(s->inQuickMask());
        const auto r = canvas->quickMaskControlsRect();
        QVERIFY(r);
        QCOMPARE(r->topLeft(), canvas->fromDoc({40, 30}));
        QCOMPARE(r->bottomRight(), canvas->fromDoc({140, 80}));
        s->toggleQuickMask();
        QVERIFY(!canvas->quickMaskControlsRect());
    }

    // Supprimer l'arrière-plan : un masque d'après le sujet, en une étape, les pixels et les verrous gardés (PhotoCraft #23448)
    void removeBackground()
    {
        QSettings().remove(QStringLiteral("taskBar"));
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 150, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        QAction* command = w.command(QStringLiteral("layer.removeBackground"));
        QVERIFY(command && command->isEnabled());
        const auto barButton = [&] { return w.taskBar()->findChild<QToolButton*>(QStringLiteral("imageTaskBarRemoveBackground")); };
        const auto offered = [&] { // Actions rapides de Propriétés
            return w.propertiesPanel()->findChild<QPushButton*>(QStringLiteral("layer.removeBackground")) != nullptr;
        };
        // Uni : aucun sujet, rien ne change
        int step = s->history().index();
        command->trigger();
        QVERIFY(s->history().index() == step && !d.activeLayer()->mask && d.activeLayer()->background);
        // L'arrière-plan devient un calque ordinaire ; la sélection s'en va et le masque devient la cible
        d.activeLayer()->pixels.fillRect({50, 40, 80, 70}, {220, 30, 20, 255});
        s->commit(QStringLiteral("Pinceau"));
        s->combineSelection(img::Mask::rect(200, 150, {5, 5, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        step = s->history().index();
        command->trigger();
        const auto masked = [&](int x, int y) { return d.activeLayer()->mask ? int(d.activeLayer()->mask->value(x, y)) : -1; };
        QCOMPARE(s->history().index(), step + 1);
        QVERIFY(!d.activeLayer()->background && !d.hasSelection() && s->editingMask());
        QVERIFY(masked(90, 75) > 200 && masked(10, 10) < 50 && masked(190, 140) < 50);
        QCOMPARE(d.activeLayer()->pixelAt(10, 10).a, 255);
        s->undo();
        QVERIFY(!d.activeLayer()->mask && d.activeLayer()->background && d.hasSelection());
        s->deselect();

        // Un objet uni sur un calque transparent : son bord exact ; un verrou, le sien ou celui du groupe, n'y change rien
        s->addLayer();
        d.activeLayer()->pixels.fillRect({50, 40, 80, 70}, {220, 30, 20, 255});
        s->commit(QStringLiteral("Pinceau"));
        const auto masksAndKeeps = [&](const char* name) {
            const uint8_t locks = d.activeLayer()->locks;
            const int before = s->history().index();
            QVERIFY2(command->isEnabled(), name);
            QTRY_VERIFY2(barButton() && barButton()->isEnabled(), name);
            barButton()->click();
            QVERIFY2(s->history().index() == before + 1, name);
            QVERIFY2(masked(50, 40) == 255 && masked(129, 109) == 255 && masked(49, 40) == 0 && masked(130, 109) == 0, name);
            QCOMPARE(d.activeLayer()->locks, locks);
            QCOMPARE(d.activeLayer()->pixelAt(90, 75).a, 255);
            s->undo();
            QVERIFY2(!d.activeLayer()->mask, name);
        };
        masksAndKeeps("libre");
        QVERIFY(offered());
        s->setSelectedLocks(img::LockAll | img::LockPixels, img::LockPixels);
        masksAndKeeps("pixels");
        QVERIFY(offered());
        s->setSelectedLocks(img::LockAll | img::LockPixels, img::LockAll);
        masksAndKeeps("tout");
        QTRY_VERIFY(!offered());
        s->setSelectedLocks(img::LockAll | img::LockPixels, 0);
        QTRY_VERIFY(offered());
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        s->setSelectedLocks(img::LockAll | img::LockPixels, img::LockAll);
        masksAndKeeps("objet dynamique");
        s->setSelectedLocks(img::LockAll | img::LockPixels, 0);
        const int object = d.active();
        QVERIFY(s->groupSelected(QStringLiteral("Groupe 1")));
        QVERIFY(!command->isEnabled()); // un groupe
        s->setSelectedLocks(img::LockAll | img::LockPixels, img::LockAll);
        s->setActiveLayer(object);
        QVERIFY(d.activeLayer()->allLocks() & img::LockAll);
        masksAndKeeps("groupe");
        s->setUnsaved(false);
    }

    void contextTaskBars()
    {
        QSettings().remove(QStringLiteral("taskBar"));
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto button = [&](const QString& tip) -> QToolButton* {
            for (QToolButton* b : w.taskBar()->findChildren<QToolButton*>())
                if (b->toolTip() == tip || b->text() == tip) return b;
            return nullptr;
        };
        // Arrière-plan seul : la barre d'image, centrée sous l'image ; Transformation manuelle grisée sur l'arrière-plan
        QCOMPARE(w.taskBarKind(), QStringLiteral("image"));
        const QRectF image(canvas->fromDoc({0, 0}), canvas->fromDoc({300, 200}));
        QVERIFY(std::abs(w.taskBar()->geometry().center().x() - image.center().x()) <= 2);
        QVERIFY(w.taskBar()->geometry().top() >= image.bottom() + 8);
        QVERIFY(button(QStringLiteral("Supprimer l'arrière-plan")) && button(QStringLiteral("Supprimer l'arrière-plan"))->isEnabled());
        QVERIFY(button(QStringLiteral("Sélectionner le sujet")));
        QVERIFY(!button(QStringLiteral("Transformation manuelle"))->isEnabled());
        auto* more = w.taskBar()->findChild<QMenu*>(QStringLiteral("imageTaskBarMenu"));
        // Plus de propriétés en premier, au-dessus d'un séparateur et des lignes de la barre (PhotoCraft #16947)
        QVERIFY(more && more->actions().size() == 5);
        QCOMPARE(more->actions()[0]->text(), QStringLiteral("Plus de propriétés"));
        QVERIFY(more->actions()[1]->isSeparator());
        // Masquer, Réinitialiser, Épingler, le même ordre dans toutes les barres
        const auto barRows = [](const QMenu* menu, int first) {
            const QList<QAction*> a = menu->actions();
            return a.size() >= first + 3 && a[first]->text() == QStringLiteral("Masquer la barre") &&
                   a[first + 1]->text() == QStringLiteral("Réinitialiser la position de la barre") &&
                   a[first + 2]->text() == QStringLiteral("Épingler la position de la barre");
        };
        QVERIFY(barRows(more, 2));
        for (QAction* a : more->actions()) QVERIFY(a->text() != QStringLiteral("Propriétés"));
        // Calque vide : « Ajouter depuis l'appareil »
        QTimer::singleShot(0, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
        });
        w.command(QStringLiteral("layer.new.layer"))->trigger();
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("emptyImage"));
        QVERIFY(button(QStringLiteral("Ajouter depuis l'appareil")));
        // De retour sur l'arrière-plan
        w.command(QStringLiteral("edit.undo"))->trigger();
        QCOMPARE(w.taskBarKind(), QStringLiteral("image"));
        s->combineSelection(img::Mask::rect(300, 200, {40, 40, 120, 80}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        // Sélection : centrée sous son bord bas (PhotoCraft #28378)
        QCOMPARE(w.taskBarKind(), QStringLiteral("selection"));
        QVERIFY(std::abs(w.taskBar()->geometry().center().x() - canvas->fromDoc({100, 0}).x()) <= 2);
        QVERIFY(w.taskBar()->y() >= canvas->fromDoc({0, 120}).y() + 8);
        QToolButton* modify = button(QStringLiteral("Modifier la sélection"));
        QVERIFY(modify && modify->menu() && modify->menu()->actions().size() == 7);
        QCOMPARE(modify->menu()->actions()[0], w.command(QStringLiteral("select.transformSelection")));
        // Nouveau calque de réglage montre le panneau Réglages (PhotoCraft #29039)
        QToolButton* adjust = button(QStringLiteral("Nouveau calque de réglage"));
        QVERIFY(adjust && !adjust->menu());
        w.showPanel(QStringLiteral("layers"));
        adjust->click();
        QVERIFY(w.findChild<ads::CDockManager*>()->findDockWidget(QStringLiteral("adjustments"))->isCurrentTab());
        QVERIFY(button(QStringLiteral("Créer un masque à partir de la sélection")));
        // Remplir : son menu remplit aussitôt, ou ouvre la boîte en Normal à 100 % (PhotoCraft #29038)
        {
            QToolButton* fill = button(QStringLiteral("Remplir la sélection"));
            QVERIFY(fill && fill->isEnabled() && fill->menu()->actions().size() == 8);
            fill->menu()->actions()[5]->trigger(); // Noir
            const auto pixel = [&] { return s->doc().layer(s->doc().active()).pixels.pixel(100, 80); };
            QTRY_COMPARE(pixel(), (img::Rgba8{0, 0, 0, 255}));
            QString shown;
            QTimer::singleShot(50, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                shown = dlg->findChildren<QComboBox*>().first()->currentText() + dlg->findChild<QComboBox*>(QStringLiteral("fillMode"))->currentText();
                dlg->reject();
            });
            button(QStringLiteral("Remplir la sélection"))->menu()->actions()[2]->trigger();
            QTRY_COMPARE(shown, QStringLiteral("MotifNormal"));
            s->undo();
        }
        // Inverser : la sélection couvre l'image, la barre se centre sous elle
        button(QStringLiteral("Inverser la sélection"))->click();
        QTRY_VERIFY(std::abs(w.taskBar()->geometry().center().x() - image.center().x()) <= 2);
        // Désélectionner : de nouveau la barre d'image
        button(QStringLiteral("Désélectionner"))->click();
        QVERIFY(!s->doc().hasSelection());
        QCOMPARE(w.taskBarKind(), QStringLiteral("image"));
        // Transformation manuelle : la barre est centrée sous la boîte (PhotoCraft #28378) ; pas de menu ⋯
        s->combineSelection(img::Mask::rect(300, 200, {60, 50, 100, 60}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        QVERIFY(canvas->beginTransform());
        QCOMPARE(w.taskBarKind(), QStringLiteral("transform"));
        QVERIFY(!w.taskBar()->findChild<QMenu*>());
        QVERIFY(std::abs(w.taskBar()->geometry().center().x() - canvas->fromDoc({110, 0}).x()) <= 2);
        button(QStringLiteral("Rotation de 90° horaire"))->click();
        QVERIFY(std::abs(std::abs(w.tools().transform.angle) - 90) < 1e-6);
        QVERIFY(canvas->isTransforming()); // la boîte reste ouverte
        // Tournée d'un quart de tour, la symétrie suit l'écran (#19621)
        button(QStringLiteral("Symétrie axe horizontal"))->click();
        QCOMPARE(w.tools().transform.scaleY, -1.0);
        QCOMPARE(w.tools().transform.scaleX, 1.0);
        w.taskBar()->findChild<QToolButton*>(QStringLiteral("transformTaskBarCancel"))->click();
        QVERIFY(!canvas->isTransforming());
        QVERIFY(canvas->beginTransform());
        w.taskBar()->findChild<QToolButton*>(QStringLiteral("transformTaskBarDone"))->click();
        QVERIFY(!canvas->isTransforming());
        // Échelle basée sur le contenu : la même barre, rotations et symétries grisées (PhotoCraft #30936)
        QVERIFY(canvas->beginContentAwareScale());
        QCOMPARE(w.taskBarKind(), QStringLiteral("transform"));
        for (const char* name : {"Rotation de 90° antihoraire", "Rotation de 90° horaire", "Symétrie axe horizontal", "Symétrie axe vertical"})
            QVERIFY(!button(QString::fromUtf8(name))->isEnabled());
        w.taskBar()->findChild<QToolButton*>(QStringLiteral("transformTaskBarCancel"))->click();
        QVERIFY(!canvas->isTransforming());
        QVERIFY(canvas->beginTransform());
        QVERIFY(button(QStringLiteral("Rotation de 90° horaire"))->isEnabled());
        canvas->cancelTransform();
        // Le menu ⋯ de la sélection : Masquer la barre décoche Fenêtre › Barre des tâches contextuelle
        QCOMPARE(w.taskBarKind(), QStringLiteral("selection"));
        auto* menu = w.taskBar()->findChild<QMenu*>(QStringLiteral("selectionTaskBarMenu"));
        QVERIFY(barRows(menu, 0));
        menu->actions()[0]->trigger();
        QVERIFY(!w.command(QStringLiteral("window.panel.contextualTaskBar"))->isChecked());
        QVERIFY(w.taskBarKind().isEmpty());
        w.command(QStringLiteral("window.panel.contextualTaskBar"))->setChecked(true);
        // Déplacée, la barre suit la sélection ; une autre sélection la remet à sa place
        w.taskBar()->dragTo(QPoint(30, 30));
        QVERIFY(w.taskBar()->moved());
        s->combineSelection(img::Mask::rect(300, 200, {10, 10, 50, 50}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        QVERIFY(!w.taskBar()->moved());
        QVERIFY(std::abs(w.taskBar()->geometry().center().x() - canvas->fromDoc({35, 0}).x()) <= 2 || w.taskBar()->x() <= 8);
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) w.grab().save(shots + QStringLiteral("/barre-selection.png"));
        // Masque de fusion ciblé, sans sélection : la barre du masque, centrée sous l'image
        w.command(QStringLiteral("select.deselect"))->trigger();
        QTimer::singleShot(0, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
        });
        w.command(QStringLiteral("layer.new.layer"))->trigger();
        w.command(QStringLiteral("layer.layerMask.revealAll"))->trigger();
        QVERIFY(s->editingMask());
        QCOMPARE(w.taskBarKind(), QStringLiteral("mask"));
        QVERIFY(std::abs(w.taskBar()->geometry().center().x() - image.center().x()) <= 2);
        auto* toggle = w.taskBar()->findChild<QToolButton*>(QStringLiteral("maskTaskBarToggle"));
        QCOMPARE(toggle->toolTip(), QStringLiteral("Désactiver le masque"));
        const QImage maskOn = toggle->icon().pixmap(24).toImage();
        toggle->click();
        QVERIFY(!s->doc().activeLayer()->mask->enabled);
        QCOMPARE(toggle->toolTip(), QStringLiteral("Activer le masque"));
        QVERIFY(toggle->icon().pixmap(24).toImage() != maskOn); // le masque barré devient un masque (PhotoCraft #29092)
        toggle->click();
        QCOMPARE(toggle->icon().pixmap(24).toImage(), maskOn);
        // Soustraire du masque : le Pinceau, noir sur blanc ; Ajouter : blanc sur noir
        w.taskBar()->findChild<QToolButton*>(QStringLiteral("maskTaskBarSubtract"))->click();
        QCOMPARE(w.tools().tool, Tool::Brush);
        QVERIFY(w.tools().foreground == QColor(Qt::black) && w.tools().background == QColor(Qt::white));
        w.taskBar()->findChild<QToolButton*>(QStringLiteral("maskTaskBarAdd"))->click();
        QVERIFY(w.tools().foreground == QColor(Qt::white) && w.tools().background == QColor(Qt::black));
        // Affichage du masque : Noir et blanc, puis Sur les calques
        QMenu* views = w.taskBar()->findChild<QToolButton*>(QStringLiteral("maskTaskBarView"))->menu();
        QCOMPARE(views->actions().size(), 3);
        views->actions()[1]->trigger();
        QCOMPARE(s->maskView(), 1);
        views->actions()[0]->trigger();
        QCOMPARE(s->maskView(), 0);
        // Propriétés du masque : Densité et Contour progressif
        QMenu* props = w.taskBar()->findChild<QToolButton*>(QStringLiteral("maskTaskBarProperties"))->menu();
        emit props->aboutToShow();
        auto* density = props->findChild<QDoubleSpinBox*>(QStringLiteral("maskTaskBarDensityField"));
        QVERIFY(density && density->value() == 100);
        density->setValue(50);
        QCOMPARE(s->doc().activeLayer()->mask->density, 0.5f);
        // ⋯ : Réinitialiser, Inverser, Charger comme sélection, Plus de propriétés, puis les lignes de la barre (PhotoCraft #23457)
        auto* more2 = w.taskBar()->findChild<QMenu*>(QStringLiteral("maskTaskBarMenu"));
        QCOMPARE(more2->actions().size(), 8);
        QVERIFY(more2->actions()[4]->isSeparator() && barRows(more2, 5));
        QCOMPARE(more2->actions()[0]->text(), QStringLiteral("Réinitialiser le masque de fusion"));
        more2->actions()[2]->trigger(); // Charger comme sélection : un masque blanc sélectionne tout
        QVERIFY(s->doc().hasSelection());
        QCOMPARE(w.taskBarKind(), QStringLiteral("selection"));
        // Le masque ciblé d'un groupe aussi (PhotoCraft #28518)
        w.command(QStringLiteral("select.deselect"))->trigger();
        {
            const int at = s->history().index();
            s->setEditingMask(false);
            QVERIFY(s->groupSelected(QStringLiteral("Groupe")));
            QVERIFY(s->doc().activeLayer()->group && s->addMask(Session::MaskKind::RevealAll));
            QVERIFY(s->editingMask());
            w.updateTaskBar();
            QCOMPARE(w.taskBarKind(), QStringLiteral("mask"));
            s->setEditingMask(false);
            w.updateTaskBar();
            QVERIFY(w.taskBarKind() != QStringLiteral("mask"));
            s->jumpTo(at);
        }
        // Cadre rectangulaire au niveau supérieur, choisi seul, sans sélection : la barre du cadre, sous lui
        const int f = s->makeFrame(img::rectShape(30, 30, 100, 60), std::nullopt, QStringLiteral("Cadre 1"), -1);
        s->setActiveLayer(f);
        w.updateTaskBar();
        QCOMPARE(w.taskBarKind(), QStringLiteral("frame"));
        QVERIFY(w.taskBar()->y() >= canvas->fromDoc({0, 90}).y() + 8);
        QCOMPARE(w.taskBar()->findChild<QToolButton*>(QStringLiteral("frameTaskBarPlace"))->text(), QStringLiteral("Importer une image…"));
        QVERIFY(!w.taskBar()->findChild<QToolButton*>(QStringLiteral("frameTaskBarFit"))); // pas d'image : pas d'ajustement
        auto* frameMenu = w.taskBar()->findChild<QMenu*>(QStringLiteral("frameTaskBarMenu"));
        QCOMPARE(frameMenu->actions()[0]->text(), QStringLiteral("Plus de propriétés")); // en tête du menu ⋯ (#19679)
        QVERIFY(barRows(frameMenu, 2));
        // Le contour du cadre choisi : un état « Définir le contour du cadre »
        auto* width = w.taskBar()->findChild<QDoubleSpinBox*>(QStringLiteral("frameTaskBarStrokeWidth"));
        width->setValue(4);
        QVERIFY(s->doc().layer(f).stroke && s->doc().layer(f).stroke->width == 4.f);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Définir le contour du cadre"));
        w.taskBar()->findChild<QComboBox*>(QStringLiteral("frameTaskBarStrokeAlign"))->activated(2);
        QCOMPARE(s->doc().layer(f).stroke->align, img::StrokeAlign::Outside);
        QCOMPARE(w.taskBar()->findChild<QComboBox*>(QStringLiteral("frameTaskBarStrokeAlign"))->currentIndex(), 2);
        // Avec une sélection, la barre de la sélection
        s->combineSelection(img::Mask::rect(300, 200, {10, 10, 50, 50}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        QCOMPARE(w.taskBarKind(), QStringLiteral("selection"));
        // Recadrage : la barre sous le cadre, la liste des paramètres prédéfinis de la barre d'options, Redresser
        w.command(QStringLiteral("select.deselect"))->trigger();
        w.setTool(Tool::Crop);
        QCOMPARE(w.taskBarKind(), QStringLiteral("crop"));
        auto* presets = w.taskBar()->findChild<QComboBox*>(QStringLiteral("cropTaskBarPreset"));
        auto* optionPresets = w.findChild<QComboBox*>(QStringLiteral("cropPreset"));
        QVERIFY(presets && optionPresets && presets->model() == optionPresets->model());
        auto* straighten = w.taskBar()->findChild<QToolButton*>(QStringLiteral("cropTaskBarStraighten"));
        straighten->click();
        QVERIFY(w.findChild<QToolButton*>(QStringLiteral("cropStraighten"))->isChecked());
        straighten->click();
        QVERIFY(!w.findChild<QToolButton*>(QStringLiteral("cropStraighten"))->isChecked());
        // Annuler et Terminé seulement pendant un recadrage en attente
        auto* cancel = w.taskBar()->findChild<QToolButton*>(QStringLiteral("cropTaskBarCancel"));
        QVERIFY(cancel && cancel->isHidden());
        const QPoint from = canvas->fromDoc({60, 40}).toPoint(), to = canvas->fromDoc({200, 150}).toPoint();
        QTest::mousePress(canvas, Qt::LeftButton, {}, from);
        QTest::mouseMove(canvas, (from + to) / 2);
        QTest::mouseMove(canvas, to);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        QVERIFY(canvas->cropPending());
        QVERIFY(!cancel->isHidden());
        QVERIFY(w.taskBar()->geometry().top() >= canvas->fromDoc({0, 150}).y() + 8);
        cancel->click();
        QVERIFY(!canvas->cropPending());
        QVERIFY(cancel->isHidden());
        w.setTool(Tool::Brush);
        QSettings().remove(QStringLiteral("taskBar"));
        s->markSaved({});
    }

    // Clavier pendant la saisie ; valeurs des tests de PhotoCraft
    void typeKeys()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(640, 360, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        w.setTool(Tool::Type);
        w.tools().text.size = 48;
        const auto edit = [&](const QString& text, bool box = false) {
            if (canvas->isEditingText()) canvas->commitText();
            img::TextContent t = w.tools().text;
            t.text = text.toStdString();
            t.m = {1, 0, 0, 1, 50, 60};
            t.box = box;
            t.boxW = 145;
            t.boxH = 270;
            if (box) t.size = 36;
            const int at = s->newTextLayer(t);
            s->commitText(QStringLiteral("t"));
            return canvas->editTextLayer(at);
        };
        const auto key = [&](int from, int k, Qt::KeyboardModifiers m) {
            canvas->setTextCaret(from);
            QTest::keyClick(canvas, static_cast<Qt::Key>(k), m);
            return canvas->textCaret();
        };
        const auto ctrl = Qt::ControlModifier;
        // Ctrl + Droite : le début du mot suivant (3 cas) ; Ctrl + Gauche inchangé
        QVERIFY(edit(QStringLiteral("ONE TWO THREE\nFOUR FIVE SIX")));
        QCOMPARE(key(5, Qt::Key_Right, ctrl), 8);
        QCOMPARE(key(8, Qt::Key_Right, ctrl), 14); // règle de Qt : le premier mot du paragraphe suivant (PhotoCraft : 13)
        QCOMPARE(key(5, Qt::Key_Right, ctrl | Qt::ShiftModifier), 8);
        QCOMPARE(key(5, Qt::Key_Left, ctrl), 4);
        QCOMPARE(key(4, Qt::Key_Left, ctrl), 0);
        // Ctrl + Haut, Ctrl + Bas : début du paragraphe, du suivant (3c6a46b660)
        QCOMPARE(key(5, Qt::Key_Up, ctrl), 0);
        QCOMPARE(key(5, Qt::Key_Down, ctrl), 14);
        QCOMPARE(key(22, Qt::Key_Up, ctrl), 14);
        QCOMPARE(key(14, Qt::Key_Up, ctrl), key(14, Qt::Key_Up, {}));
        QCOMPARE(key(22, Qt::Key_Down, ctrl), key(22, Qt::Key_Down, {}));
        QVERIFY(edit(QStringLiteral("ONE TWO THREE FOUR FIVE SIX\nNEXT"), true)); // paragraphe de plusieurs lignes : la ligne suivante
        const int line = key(1, Qt::Key_Down, {});
        QVERIFY(line > 1 && line < 28);
        QCOMPARE(key(1, Qt::Key_Down, ctrl), line);
        // Les voyelles et les tons thaïs restent dans leur mot (454a2c2327)
        QVERIFY(edit(QStringLiteral("กี่ปี น้ำ")));
        QCOMPARE(key(5, Qt::Key_Left, ctrl), 0);
        QCOMPARE(key(9, Qt::Key_Left, ctrl), 6);
        // Un emoji composé se parcourt et s'efface d'un coup
        const QString family = QString::fromUtf8("\U0001F468\u200D\U0001F469\u200D\U0001F467");
        QVERIFY(edit(QStringLiteral("a") + family + QStringLiteral("b")));
        const int end = 1 + static_cast<int>(family.size());
        QCOMPARE(key(1, Qt::Key_Right, {}), end);
        QCOMPARE(key(end, Qt::Key_Left, {}), 1);
        canvas->setTextCaret(end);
        QTest::keyClick(canvas, Qt::Key_Backspace);
        QCOMPARE(canvas->editedText(), QStringLiteral("ab"));
        // Annuler et Rétablir pendant la saisie, réglages compris (9e14939e10) ; la saisie reste ouverte
        QTest::keyClick(canvas, Qt::Key_Z, ctrl);
        QCOMPARE(canvas->editedText(), QStringLiteral("a") + family + QStringLiteral("b"));
        QVERIFY(w.command(QStringLiteral("edit.redo"))->isEnabled());
        QTest::keyClick(canvas, Qt::Key_Z, ctrl | Qt::ShiftModifier);
        QCOMPARE(canvas->editedText(), QStringLiteral("ab"));
        QVERIFY(canvas->isEditingText() && !w.command(QStringLiteral("edit.redo"))->isEnabled());
        // Corps au clavier : 1 point, 5 avec Alt, arrêt à 1 et 1 296 (b0bcc8e683)
        const auto size = [&] { return d.activeLayer()->text->size; };
        const auto step = [&](float from, Qt::Key k, bool alt) {
            QTest::keyClick(canvas, Qt::Key_A, ctrl); // au point d'insertion, le corps irait aux caractères tapés ensuite
            w.tools().text.size = from;
            canvas->applyTextOptions();
            QTest::keyClick(canvas, k, ctrl | Qt::ShiftModifier | (alt ? Qt::AltModifier : Qt::NoModifier));
            return size();
        };
        QCOMPARE(step(12, Qt::Key_Period, false), 13.f);
        QTest::keyClick(canvas, Qt::Key_Z, ctrl);
        QCOMPARE(size(), 12.f);
        QCOMPARE(w.tools().text.size, 12.f);
        QCOMPARE(step(13, Qt::Key_Comma, true), 8.f);
        QCOMPARE(step(3, Qt::Key_Comma, true), 3.f);
        QCOMPARE(step(1.5f, Qt::Key_Comma, false), 1.f);
        QCOMPARE(step(1296, Qt::Key_Period, false), 1296.f);
        QCOMPARE(step(0.5f, Qt::Key_Comma, false), 0.1f);
        // Un calque agrandi deux fois montre 24 pt pour 12, et passe à 25 (12,5)
        canvas->commitText();
        img::TextContent big = *d.activeLayer()->text;
        big.size = 12;
        big.m = {2, 0, 0, 2, 50, 60};
        s->setLayerText(d.active(), big);
        s->commitText(QStringLiteral("t"));
        QCOMPARE(w.tools().text.size, 24.f);
        QVERIFY(canvas->editTextLayer(d.active()));
        QTest::keyClick(canvas, Qt::Key_Period, ctrl | Qt::ShiftModifier);
        QCOMPARE(size(), 12.5f);
        // Maj + Entrée : retour forcé ; Ctrl + . : annuler la saisie
        QTest::keyClick(canvas, Qt::Key_Return, Qt::ShiftModifier);
        QCOMPARE(canvas->editedText(), QString(QChar(QChar::LineSeparator)));
        QTest::keyClick(canvas, Qt::Key_Period, ctrl);
        QVERIFY(!canvas->isEditingText());
        QCOMPARE(d.activeLayer()->text->text, std::string("ab"));
        QCOMPARE(size(), 12.f);
    }

    // Panneau Caractère à l'échelle du calque, conversion avec du texte caché, bouton d'orientation
    void characterPresetsAndMixedLayers()
    {
        MainWindow w;
        w.show();
        CanvasWidget* canvas = w.newDocument(480, 240, true);
        Session* s = canvas->session();
        CharacterPanel* panel = w.characterPanel();
        QComboBox* size = panel->sizeBox();
        QComboBox* kern = panel->kerningBox();
        QComboBox* tracking = panel->trackingBox();
        const auto enabled = [](QComboBox* c, int i) { return c->model()->index(i, 0).flags().testFlag(Qt::ItemIsEnabled); };
        QCOMPARE(size->itemText(0), QStringLiteral("Autre"));
        QVERIFY(!enabled(size, 0) && !enabled(size, 1));
        QCOMPARE(size->itemText(2), QStringLiteral("6 pt"));
        for (int i = 2; i < size->count(); ++i) QVERIFY(enabled(size, i));
        QStringList items;
        for (int i = 0; i < kern->count(); ++i) items << kern->itemText(i);
        QCOMPARE(items.join(QLatin1Char('|')), QStringLiteral("Métrique|Optique||-100|-75|-50|-25|-10|-5||0||5|10|25|50|75|100|200"));
        const auto numbersEnabled = [&](bool on) {
            for (int i = 0; i < kern->count(); ++i)
                if (!items[i].isEmpty()) QCOMPARE(enabled(kern, i), i < 2 || on);
            for (int i = 0; i < tracking->count(); ++i) QVERIFY(enabled(tracking, i));
        };
        numbersEnabled(true); // réglages du prochain texte
        img::TextContent t;
        t.family = "DejaVu Sans";
        t.style = "Book";
        t.size = 24;
        t.text = "Ab";
        t.m = {1, 0, 0, 1, 30, 60};
        const int first = s->newTextLayer(t);
        s->commitText(QStringLiteral("Ab"));
        QApplication::processEvents();
        numbersEnabled(false);
        w.setTool(Tool::Type);
        QVERIFY(canvas->editTextLayer(first));
        canvas->setTextCaret(1);
        numbersEnabled(true);
        const int zero = kern->findText(QStringLiteral("0"));
        kern->setCurrentIndex(zero);
        emit kern->activated(zero);
        QCOMPARE(kern->currentText(), QStringLiteral("0"));
        canvas->commitText();
        QApplication::processEvents();
        numbersEnabled(false);

        auto* family = panel->findChild<QFontComboBox*>();
        QVERIFY(family);
        t.size = 32;
        t.text = "Cd";
        t.m[5] = 140;
        const int second = s->newTextLayer(t);
        s->commitText(QStringLiteral("Cd"));
        s->toggleLayerSelected(first);
        QCOMPARE(family->currentText(), QStringLiteral("DejaVu Sans")); // seule la taille diffère
        QVERIFY(size->currentText().isEmpty());
        QCOMPARE(panel->leadingBox()->currentText(), QStringLiteral("(Auto)"));
        t.style = "Bold";
        s->setLayerText(second, t);
        s->commitText(QStringLiteral("Gras"));
        QTRY_VERIFY(family->currentText().isEmpty());
        tracking->setEditText(QStringLiteral("25"));
        emit tracking->lineEdit()->editingFinished();
        QCOMPARE(s->doc().layer(first).text->style, std::string("Book"));
        QCOMPARE(s->doc().layer(second).text->style, std::string("Bold"));
        for (int i : {first, second}) QCOMPARE(s->doc().layer(i).text->tracking, 25);
        s->setActiveLayer(second);
        t.restyle(0, 1, [](img::CharStyle& st) { st.style = "Book"; });
        s->setLayerText(second, t);
        s->commitText(QStringLiteral("Styles"));
        QTRY_COMPARE(family->currentText(), QStringLiteral("DejaVu Sans")); // plusieurs styles dans un même calque
    }

    void typeUnitPreferences()
    {
        const auto initial = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(initial); });
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        auto* canvas = w.newDocument(630, 400, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        s->doc().resolution = 144;
        w.setTool(Tool::Type);
        img::TextContent t;
        t.text = "A";
        t.box = true;
        t.boxW = 400;
        t.boxH = 180;
        t.m = {1, 0, 0, 1, 20, 90};
        t.size = 72; // en pixels du document, comme le calque les garde
        t.leading = 90;
        t.baselineShift = 4.5f;
        t.indentLeft = 36;
        t.indentRight = 5.246f;
        s->newTextLayer(t);
        s->commitText(QStringLiteral("A"));
        auto* panel = w.characterPanel();
        auto* para = w.paragraphPanel();
        auto* size = panel->sizeBox();
        auto* leading = panel->leadingBox();
        auto* shift = panel->baselineShift();
        QComboBox* bar = nullptr;
        for (auto* box : w.findChildren<QComboBox*>("textSize"))
            if (box->isVisible()) bar = box;
        QVERIFY(bar && para);
        const auto setUnit = [&](int value) {
            QTimer::singleShot(40, &w, [value] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
                auto* unit = d->findChild<QComboBox*>("typeUnit");
                QVERIFY(unit && unit->isVisible());
                QCOMPARE(unit->count(), 3);
                QCOMPARE(unit->itemData(0).toInt(), 1); // Pixels, Points, Millimètres (PhotoCraft #26004)
                QCOMPARE(unit->itemData(1).toInt(), 0);
                unit->setCurrentIndex(unit->findData(value));
                d->accept();
            });
            w.command(QStringLiteral("edit.preferences.unitsAndRulers"))->trigger();
        };
        const auto enter = [](QComboBox* box, const QString& value) {
            box->setEditText(value);
            emit box->lineEdit()->editingFinished();
        };
        const auto text = [&]() -> const img::TextContent& { return *s->doc().activeLayer()->text; };
        const int before = s->history().count();
        setUnit(1);
        QCOMPARE(Preferences::load().typeUnit, 1);
        QCOMPARE(s->history().count(), before);
        QCOMPARE(size->currentText(), QStringLiteral("72 px"));
        QCOMPARE(bar->currentText(), size->currentText());
        QCOMPARE(leading->currentText(), QStringLiteral("90 px"));
        QCOMPARE(shift->value(), 4.5);
        QCOMPARE(para->field(0)->value(), 36.);
        QCOMPARE(para->field(0)->suffix(), QStringLiteral(" px"));
        enter(bar, "48");
        QCOMPARE(text().size, 48.f);
        enter(size, "16 pt");
        QCOMPARE(text().size, 32.f);
        QCOMPARE(bar->currentText(), QStringLiteral("32 px"));
        enter(leading, "40");
        QCOMPARE(text().leading, 40.f);
        shift->setValue(-10);
        QCOMPARE(text().baselineShift, -10.f);
        para->field(0)->setValue(12);
        QCOMPARE(text().indentLeft, 12.f);
        QCOMPARE(text().indentRight, t.indentRight);
        s->doc().resolution = 216;
        emit s->layersChanged();
        QCOMPARE(bar->currentText(), QStringLiteral("32 px")); // les pixels ne dépendent pas de la résolution
        QCOMPARE(shift->value(), -10.);
        QCOMPARE(para->field(0)->value(), 12.);
        const auto snapshot = text();
        setUnit(2);
        QCOMPARE(text(), snapshot);
        QCOMPARE(shift->suffix(), QStringLiteral(" mm"));
        QCOMPARE(para->field(0)->suffix(), QStringLiteral(" mm"));
        enter(size, QLocale().toString(25.4, 'f', 1));
        QCOMPARE(text().size, 216.f);
        const int row = bar->findData(12);
        QVERIFY(row >= 0);
        bar->setCurrentIndex(row);
        emit bar->activated(row);
        QCOMPARE(text().size, 36.f); // les choix arrondis en mm gardent le corps exact en points
        QCOMPARE(text().indentRight, t.indentRight);
        QAction dynamic;
        TypeTaskBar task(&w.tools(), &dynamic, &w);
        task.refresh();
        auto* taskSize = task.findChild<QDoubleSpinBox*>("typeTaskBarSize");
        QVERIFY(taskSize && taskSize->suffix() == QStringLiteral(" mm"));
        taskSize->setValue(12.7);
        QCOMPARE(w.tools().text.size, 36.f);
        setUnit(0);
        QCOMPARE(size->currentText(), QStringLiteral("12 pt"));
    }

    void typeSizeEntry()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        Session* s = w.newDocument(320, 160, true)->session();
        w.setTool(Tool::Type);
        img::TextContent t;
        t.text = "A";
        t.size = 30;
        t.m = {1, 0, 0, 1, 20, 90};
        s->newTextLayer(t);
        s->commitText(QStringLiteral("A"));
        QComboBox* panel = w.characterPanel()->sizeBox();
        QComboBox* bar = nullptr;
        for (QComboBox* box : w.findChildren<QComboBox*>(QStringLiteral("textSize")))
            if (box->isVisible()) bar = box;
        QVERIFY(bar);
        const auto size = [&] { return s->doc().activeLayer()->text->size; };
        QStringList warnings;
        QTimer timer;
        connect(&timer, &QTimer::timeout, &timer, [&] {
            auto* dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!dialog) return;
            warnings << dialog->text();
            dialog->accept();
        });
        timer.start(5);
        const auto enter = [&](QComboBox* box, const QString& value) {
            warnings.clear();
            box->setEditText(value);
            emit box->lineEdit()->editingFinished();
            emit box->lineEdit()->editingFinished(); // perdre le focus après Entrée ne répète pas l'alerte
        };
        const int before = s->history().index();
        for (const QString& bad : {QStringLiteral("abc"), QStringLiteral("0.004"), QStringLiteral("12.345")}) {
            enter(panel, bad);
            QCOMPARE(size(), 30.f);
            QCOMPARE(s->history().index(), before);
            QCOMPARE(panel->currentText(), QStringLiteral("30 pt"));
            QCOMPARE(warnings.size(), 1);
            QVERIFY(warnings.first().contains(QStringLiteral("0,01 pt")) && warnings.first().contains(QStringLiteral("rétablie")));
        }
        enter(panel, QStringLiteral("12,5"));
        QCOMPARE(size(), 12.5f);
        QVERIFY(warnings.isEmpty());
        enter(panel, QStringLiteral("1in"));
        QCOMPARE(size(), 72.f);
        enter(panel, QStringLiteral("1 cm"));
        QVERIFY(std::abs(size() - 72 / 2.54) < 0.01);
        s->doc().resolution = 144;
        emit s->layersChanged();
        enter(panel, QStringLiteral("20px"));
        QCOMPARE(size(), 20.f); // le calque garde des pixels
        QVERIFY(warnings.isEmpty());
        for (QComboBox* box : {bar, panel}) {
            const int index = s->history().index();
            enter(box, QStringLiteral("2000"));
            QCOMPARE(size(), 2592.f);
            QCOMPARE(warnings.size(), 1);
            QVERIFY(warnings.first().contains(QStringLiteral("1296 pt")) && warnings.first().contains(QStringLiteral("plus proche")));
            QCOMPARE(s->history().index(), index + 1);
            enter(box, QStringLiteral("0"));
            QCOMPARE(size(), 0.02f);
            QCOMPARE(warnings.size(), 1);
            QCOMPARE(s->history().index(), index + 2);
        }
        const auto restore = qScopeGuard([locale = QLocale()] { QLocale::setDefault(locale); });
        QLocale::setDefault(QLocale::c());
        enter(panel, QStringLiteral("12.5 pt"));
        QCOMPARE(size(), 25.f);
        QVERIFY(warnings.isEmpty());
    }

    void typeFamilyPreview()
    {
        const int font = QFontDatabase::addApplicationFont(QStringLiteral(IMAGINE_TEST_FIXTURES "/opentype.ttf"));
        QVERIFY(font >= 0);
        const auto remove = qScopeGuard([font] { QFontDatabase::removeApplicationFont(font); });
        const QString other = QStringLiteral("Imagine Language Test");
        QSettings().remove(QStringLiteral("taskBar"));
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(360, 240, true);
        w.setTool(Tool::Type);
        Session* s = canvas->session();
        img::TextContent t;
        t.family = defaultFontFamily().toStdString();
        t.text = "AB AB";
        t.size = 46;
        t.m = {1, 0, 0, 1, 30, 95};
        const int index = s->newTextLayer(t);
        s->commitText(QStringLiteral("AB AB"));
        const auto initial = s->doc().layer(index).text;
        const int history = s->history().index();
        const auto pixels = [canvas] {
            QByteArray result;
            for (const auto& q : canvas->frame(canvas->rect()).tiles)
                result.append(reinterpret_cast<const char*>(q.tile->px.data()), img::kTile * img::kTile * 4);
            return result;
        };
        QTRY_VERIFY(!pixels().isEmpty());
        const auto before = pixels();
        QFontComboBox* options = nullptr;
        for (auto* box : w.findChildren<QFontComboBox*>(QStringLiteral("textFamily")))
            if (box->isVisible()) options = box;
        QVERIFY(options);
        // Une vraie ligne de la liste, même quand la plate-forme de test ne déplace pas le pointeur du système.
        const auto hover = [&](QFontComboBox* box, const QString& family) {
            if (!box->view()->isVisible()) box->showPopup();
            auto* view = box->view();
            const auto row = box->model()->index(box->findText(family), 0);
            view->scrollTo(row, QAbstractItemView::PositionAtCenter);
            const QPoint point = view->visualRect(row).center();
            QWidget* viewport = view->viewport();
            QMouseEvent move(QEvent::MouseMove, point, viewport->mapToGlobal(point), Qt::NoButton, Qt::NoButton, {});
            QApplication::sendEvent(viewport, &move);
            return point;
        };
        hover(options, other);
        QTRY_VERIFY(pixels() != before);
        const auto whole = pixels();
        QCOMPARE(s->doc().layer(index).text, initial);
        QTest::keyClick(options->view(), Qt::Key_Escape);
        QTRY_VERIFY(pixels() == before);
        QVERIFY(canvas->editTextLayer(index));
        canvas->setTextSelection(5, 3);
        QTRY_VERIFY(w.typeTaskBar() && w.typeTaskBar()->isVisible());
        auto* task = w.typeTaskBar()->findChild<QFontComboBox*>(QStringLiteral("typeTaskBarFamily"));
        QVERIFY(task);
        if (!w.characterPanel()->isVisible()) w.command(QStringLiteral("window.panel.character"))->trigger();
        auto* panel = w.characterPanel()->findChild<QFontComboBox*>();
        QVERIFY(panel);
        for (auto* box : {options, panel, task}) {
            hover(box, other);
            QTRY_VERIFY(pixels() != before && pixels() != whole);
            QVERIFY(canvas->isEditingText());
            QCOMPARE(s->doc().layer(index).text, initial);
            QCOMPARE(s->history().index(), history);
            QCOMPARE(w.tools().text.family, initial->family);
            QEvent leave(QEvent::Leave);
            QApplication::sendEvent(box->view()->viewport(), &leave);
            QTRY_VERIFY(pixels() == before);
            box->hidePopup();
        }
        // Un rendu terminé après la fermeture ne doit pas revenir. Au point d'insertion seul, aucun aperçu.
        hover(task, other);
        task->hidePopup();
        canvas->setTextCaret(2);
        hover(task, other);
        QTest::qWait(70);
        QVERIFY(pixels() == before);
        task->hidePopup();
        canvas->setTextSelection(3, 5);
        hover(task, other);
        hover(task, QString::fromStdString(initial->family));
        const QPoint point = hover(task, other);
        QTRY_VERIFY(pixels() != before);
        const auto preview = pixels();
        QTest::mouseClick(task->view()->viewport(), Qt::LeftButton, {}, point);
        QTRY_VERIFY(s->doc().layer(index).text->styleAt(3).family == other.toStdString());
        QCOMPARE(s->doc().layer(index).text->styleAt(0).family, initial->family);
        QVERIFY(canvas->isEditingText() && pixels() == preview);
        canvas->textUndo();
        QVERIFY(canvas->isEditingText() && pixels() == before);
        canvas->cancelText();
        QCOMPARE(s->history().index(), history);
    }

    void typeFamilyEscape()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(360, 240, true);
        w.setTool(Tool::Type);
        QFontComboBox* family = nullptr;
        for (auto* box : w.findChildren<QFontComboBox*>(QStringLiteral("textFamily")))
            if (box->isVisible()) family = box;
        QVERIFY(family);
        const QString name = family->currentText();
        const auto initial = w.tools().text.family;
        for (bool popup : {false, true}) {
            family->setFocus();
            family->lineEdit()->selectAll();
            QTest::keyClicks(family, QStringLiteral("qqqq"));
            QVERIFY(family->currentText() != name);
            if (popup) family->showPopup();
            QTest::keyClick(popup ? static_cast<QWidget*>(family->view()) : family, Qt::Key_Escape);
            QTRY_VERIFY(!family->hasFocus() && !family->view()->isVisible());
            QCOMPARE(family->currentText(), name);
            QCOMPARE(w.tools().text.family, initial);
            QTest::keyClick(&w, Qt::Key_Q);
            QVERIFY(canvas->session()->inQuickMask());
            QTest::keyClick(&w, Qt::Key_Q);
            QVERIFY(!canvas->session()->inQuickMask());
        }
        family->setFocus();
        QTest::keyClick(family, Qt::Key_Tab);
        QTRY_VERIFY(QApplication::focusWidget() && QApplication::focusWidget()->objectName() == QStringLiteral("textStyle"));
    }

    void togglePointParagraph()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(640, 360, true);
        Session* s = canvas->session();
        const img::Document& doc = s->doc();
        w.setTool(Tool::Type);
        QAction* toggle = w.command(QStringLiteral("type.togglePointParagraph"));
        QVERIFY(toggle && w.actions().contains(toggle) && !toggle->isEnabled());
        QVERIFY(toggle->shortcut().isEmpty());
        toggle->setShortcut(QKeySequence(QStringLiteral("Alt+Shift+F8")));
        const auto press = [canvas] { QTest::keyClick(canvas, Qt::Key_F8, Qt::AltModifier | Qt::ShiftModifier); };
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({60, 120}).toPoint());
        QTest::keyClicks(canvas, QStringLiteral("Bonjour"));
        QVERIFY(canvas->isEditingText());
        QTRY_VERIFY(toggle->isEnabled());
        press();
        QTRY_VERIFY(!canvas->isEditingText());
        QVERIFY(doc.activeLayer()->text && doc.activeLayer()->text->box);
        QCOMPARE(doc.activeLayer()->text->text, std::string("Bonjour"));
        const int before = s->history().index();
        press();
        QTRY_VERIFY(!doc.activeLayer()->text->box);
        QCOMPARE(s->history().index(), before + 1);
        press();
        QTRY_VERIFY(doc.activeLayer()->text->box);
        QCOMPARE(s->history().index(), before + 2);
        s->undo();
        QVERIFY(!doc.activeLayer()->text->box);
        const uint64_t below = doc.activeLayer()->uid;
        // La validation du nouveau calque laissé vide le supprime, sans convertir le calque précédent.
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, canvas->fromDoc({320, 260}).toPoint());
        QVERIFY(canvas->isEditingText() && doc.activeLayer()->uid != below);
        canvas->setTextSelection(0, canvas->editedText().size());
        QTest::keyClick(canvas, Qt::Key_Backspace);
        QVERIFY(canvas->editedText().isEmpty());
        press();
        QTRY_VERIFY(!canvas->isEditingText());
        QCOMPARE(doc.activeLayer()->uid, below);
        QVERIFY(!doc.activeLayer()->text->box);
        QCOMPARE(s->history().index(), before + 1);
    }

    void typePanelRules()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 200, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        w.setTool(Tool::Type);
        const auto orientation = [&]() -> QToolButton* {
            for (QToolButton* b : w.findChildren<QToolButton*>(QStringLiteral("textOrientation")))
                if (b->isVisible()) return b;
            return nullptr;
        };
        QApplication::processEvents();
        QVERIFY(orientation() && !orientation()->isEnabled()); // sans calque de texte (5a2da554dc)
        QVERIFY(w.command(QStringLiteral("type.resolveMissingFonts"))->isEnabled());
        img::TextContent t;
        t.family = w.tools().text.family;
        t.text = "un deux trois quatre cinq";
        t.size = 24;
        t.leading = 30;
        t.box = true;
        t.boxW = 80;
        t.boxH = 40;
        t.m = {2, 0, 0, 2, 20, 20};
        s->newTextLayer(t);
        s->commitText(QStringLiteral("t"));
        QApplication::processEvents();
        QVERIFY(orientation()->isEnabled());
        // Le calque agrandi deux fois montre 48 et 60 pt (f86871389f)
        CharacterPanel* panel = w.characterPanel();
        panel->refresh();
        QCOMPARE(w.tools().text.size, 48.f);
        QCOMPARE(w.tools().text.leading, 60.f);
        const auto scales = panel->findChildren<QDoubleSpinBox*>();
        QDoubleSpinBox *h = nullptr, *v = nullptr;
        for (QDoubleSpinBox* b : scales) {
            if (b->objectName() == QLatin1String("textHScale")) h = b;
            if (b->objectName() == QLatin1String("textVScale")) v = b;
        }
        QVERIFY(h && v);
        // Échelles : 0 % verticale ignorée, sans état ; horizontale gardée ; 0,5 % devient 1 % (54197b45c4)
        const int states = s->history().count();
        v->setValue(0);
        QCOMPARE(s->history().count(), states);
        QCOMPARE(v->value(), 100.0);
        h->setValue(0.5);
        QCOMPARE(d.activeLayer()->text->hscale, 1.f);
        h->setValue(0);
        QCOMPARE(d.activeLayer()->text->hscale, 0.f);
        QCOMPARE(d.activeLayer()->text->size, 24.f); // le reste du calque n'a pas bougé
        QCOMPARE(d.activeLayer()->text->leading, 30.f);
        h->setValue(100);
        // Menu du panneau : l'ordre de PhotoCraft (6db5cb8ad9) ; Réinitialiser prend le corps de l'option de l'outil, divisé par
        // l'échelle du calque (04fecf9c80)
        {
            QMenu menu;
            panel->fillMenu(menu);
            QStringList labels;
            for (QAction* a : menu.actions())
                if (!a->isSeparator()) labels << a->text();
            QCOMPARE(labels.size(), 18);
            QCOMPARE(labels.first(), QStringLiteral("Changer l'orientation du texte"));
            QCOMPARE(labels[4], QStringLiteral("OpenType"));
            QCOMPARE(labels[5], QStringLiteral("Faux gras"));
            QCOMPARE(labels.last(), QStringLiteral("Réinitialiser les caractères"));
            const auto act = [&](const QString& label) {
                for (QAction* a : menu.actions())
                    if (a->text() == label) return a;
                return static_cast<QAction*>(nullptr);
            };
            for (const QString& name : {QStringLiteral("Alignement des caractères"), QStringLiteral("Fonctionnalités du Moyen-Orient")}) {
                QAction* row = act(name);
                QVERIFY(row && row->menu() && !row->isEnabled());
            }
            const auto openType = act(QStringLiteral("OpenType"))->menu()->actions();
            QCOMPARE(openType.size(), 11);
            QCOMPARE(openType[8]->text(), QStringLiteral("Métrique proportionnelle"));
            QCOMPARE(openType[9]->text(), QStringLiteral("Kana"));
            QCOMPARE(openType[10]->text(), QStringLiteral("Italiques romains"));
            for (int i = 8; i < 11; ++i) {
                QVERIFY(!openType[i]->isEnabled());
                QCOMPARE(openType[i]->isChecked(), i == 8);
            }
            QVERIFY(!act(QStringLiteral("Sans coupure"))->isEnabled() && act(QStringLiteral("Largeurs fractionnaires"))->isChecked());
            act(QStringLiteral("Faux gras"))->trigger();
            QVERIFY(d.activeLayer()->text->has(img::TextContent::FauxBold));
            act(labels.last())->trigger();
            QVERIFY(!d.activeLayer()->text->has(img::TextContent::FauxBold));
            QCOMPARE(d.activeLayer()->text->size, static_cast<float>(w.tools().textDefault.size / d.activeLayer()->text->shownScale()));
            QCOMPARE(d.activeLayer()->text->leading, 0.f);
            QVERIFY(!menu.findChild<QAction*>(QStringLiteral("rotateRoman"))->isEnabled()); // texte horizontal
        }
        // Texte vertical : Alignement vertical standard des caractères romains couche le romain (PhotoCraft #16375)
        {
            const int before = s->history().index();
            w.command(QStringLiteral("type.orientation.vertical"))->trigger();
            QVERIFY(d.activeLayer()->text->vertical);
            QApplication::processEvents();
            QMenu menu;
            panel->fillMenu(menu);
            QAction* roman = menu.findChild<QAction*>(QStringLiteral("rotateRoman"));
            QVERIFY(roman && roman->isEnabled() && roman->isChecked()); // debout (PhotoCraft #26783)
            roman->trigger();
            QVERIFY(d.activeLayer()->text->hasFeature(img::CharStyle::RotateRoman));
            while (s->history().index() > before) s->undo();
            QVERIFY(!d.activeLayer()->text->vertical && !d.activeLayer()->text->hasFeature(img::CharStyle::RotateRoman));
        }
        // Conversion en texte de point : question, Annuler ne change rien, OK supprime le texte caché (bb45944645)
        const auto answer = [&](QMessageBox::StandardButton b) {
            QTimer::singleShot(0, [b] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box && box->objectName() == QStringLiteral("pointTextOverflowBox"));
                box->button(b)->click();
            });
            w.command(QStringLiteral("type.togglePointParagraph"))->trigger();
        };
        answer(QMessageBox::Cancel);
        QVERIFY(d.activeLayer()->text->box);
        answer(QMessageBox::Ok);
        QVERIFY(!d.activeLayer()->text->box);
        QVERIFY(d.activeLayer()->text->text.find("cinq") == std::string::npos && d.activeLayer()->text->text.starts_with("un"));
    }

    // Alt + Retour arrière et Alt + Suppr : un mot (PhotoCraft #28594) ; Ctrl + Maj + L, C, R, J et F : l'alignement (#28586)
    void typeWordAndAlignKeys()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(640, 360, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::Type);
        img::TextContent t = ToolState::startText();
        t.m = {1, 0, 0, 1, 40, 100};
        t.size = 24;
        const struct { int start; Qt::Key key; int presses; const char* expected; } cases[] = {
            {4, Qt::Key_Delete, 1, "ONE |THREE\nFOUR FIVE SIX"},      {5, Qt::Key_Backspace, 1, "ONE |WO THREE\nFOUR FIVE SIX"},
            {5, Qt::Key_Delete, 1, "ONE T|THREE\nFOUR FIVE SIX"},     {5, Qt::Key_Delete, 2, "ONE T|\nFOUR FIVE SIX"},
            {7, Qt::Key_Backspace, 1, "ONE | THREE\nFOUR FIVE SIX"},  {7, Qt::Key_Delete, 1, "ONE TWO|THREE\nFOUR FIVE SIX"},
            {7, Qt::Key_Backspace, 2, "| THREE\nFOUR FIVE SIX"},      {8, Qt::Key_Backspace, 1, "ONE |THREE\nFOUR FIVE SIX"},
            {9, Qt::Key_Delete, 1, "ONE TWO T|\nFOUR FIVE SIX"},      {13, Qt::Key_Delete, 1, "ONE TWO THREE|FOUR FIVE SIX"},
            {14, Qt::Key_Backspace, 1, "ONE TWO THREE|FOUR FIVE SIX"}, {0, Qt::Key_Backspace, 1, "|ONE TWO THREE\nFOUR FIVE SIX"}};
        for (const auto& c : cases) {
            t.text = "ONE TWO THREE\nFOUR FIVE SIX";
            const int layer = s->newTextLayer(t);
            s->commitText(QStringLiteral("t"));
            QVERIFY(canvas->editTextLayer(layer));
            canvas->setTextCaret(c.start);
            for (int i = 0; i < c.presses; ++i) QTest::keyClick(canvas, c.key, Qt::AltModifier);
            QVERIFY(canvas->isEditingText());
            QTest::keyClicks(canvas, QStringLiteral("|"));
            QCOMPARE(canvas->editedText(), QString::fromUtf8(c.expected));
            canvas->commitText();
        }
        // Du texte choisi : ces touches n'y font rien
        t.text = "One Two\nFour\n";
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("t"));
        QVERIFY(canvas->editTextLayer(layer));
        canvas->setTextCaret(0);
        for (int i = 0; i < 3; ++i) QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
        QTest::keyClick(canvas, Qt::Key_Backspace, Qt::AltModifier);
        QCOMPARE(canvas->editedText(), QStringLiteral("One Two\nFour\n"));

        using P = img::ParaStyle;
        const int layers = s->doc().layerCount(), steps = s->history().index();
        const struct { Qt::Key key; int caret; P::Align align; P::Justify justify; } aligns[] = {
            {Qt::Key_C, 2, P::Align::Center, P::Justify::None},   {Qt::Key_R, 10, P::Align::Right, P::Justify::None},
            {Qt::Key_J, 0, P::Align::Left, P::Justify::LastLeft}, {Qt::Key_F, 9, P::Align::Left, P::Justify::All},
            {Qt::Key_L, 13, P::Align::Left, P::Justify::None}};
        for (const auto& a : aligns) {
            canvas->setTextCaret(a.caret);
            for (int press = 0; press < 2; ++press) { // une seconde fois ne change plus rien
                QTest::keyClick(canvas, a.key, Qt::ControlModifier | Qt::ShiftModifier);
                QVERIFY(canvas->isEditingText() && !QApplication::activeModalWidget());
                const std::vector<P> all = s->doc().activeLayer()->text->paraStyles();
                QVERIFY(all.size() == 3 && std::ranges::all_of(all, [&](const P& p) { return p.align == a.align && p.justify == a.justify; }));
            }
        }
        QVERIFY(s->doc().layerCount() == layers && s->history().index() == steps);
        canvas->commitText();
        // Le style choisi au point d'insertion survit à la touche
        QVERIFY(canvas->editTextLayer(layer));
        canvas->setTextCaret(3);
        QTest::keyClick(canvas, Qt::Key_U, Qt::ControlModifier | Qt::ShiftModifier);
        QTest::keyClick(canvas, Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
        QTest::keyClicks(canvas, QStringLiteral("x"));
        QVERIFY(s->doc().activeLayer()->text->styleAt(3).styles & img::CharStyle::Underline);
        canvas->commitText();
    }

    // Boîte de transformation et rotations d'un calque de texte (PhotoCraft f0dc5d1977, f6321efd8d, 1215a9559d)
    // Réglages d'une sélection, du point d'insertion et de tout le texte ; barre et panneau ; presse-papiers avec styles
    void typeRangeEditing()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(640, 360, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        w.setTool(Tool::Type);
        const auto text = [&]() -> const img::TextContent& { return *d.activeLayer()->text; };
        const auto add = [&](const QString& str, float size) {
            img::TextContent t = ToolState::startText();
            t.text = str.toStdString();
            t.size = size;
            t.m = {1, 0, 0, 1, 40, 100};
            const int at = s->newTextLayer(t);
            s->commitText(QStringLiteral("t"));
            return at;
        };
        const auto select = [&](int from, int to) { // au clavier
            canvas->setTextCaret(from);
            for (int i = from; i < to; ++i) QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
        };
        const auto key = [&](Qt::Key k, Qt::KeyboardModifiers m) { QTest::keyClick(canvas, k, m); };
        const auto ctrl = Qt::ControlModifier, shift = Qt::ShiftModifier, alt = Qt::AltModifier;
        CharacterPanel* panel = w.characterPanel();
        auto* sizeBox = w.findChild<OptionsBar*>()->findChildren<QComboBox*>(QStringLiteral("textSize")).first();
        const auto enter = [](QComboBox* box, const QString& v) {
            box->setEditText(v);
            QMetaObject::invokeMethod(box->lineEdit(), "editingFinished");
        };

        // Corps d'une sélection : elle seule ; le point d'insertion montre le caractère d'avant, des corps différents un champ vide
        const int first = add(QStringLiteral("ABCDEF"), 40);
        QVERIFY(canvas->editTextLayer(first));
        select(1, 3);
        enter(panel->sizeBox(), QStringLiteral("20"));
        QCOMPARE(text().charRuns().size(), size_t(3));
        QCOMPARE(text().styleAt(0).size, 40.f);
        QCOMPARE(text().styleAt(2).size, 20.f);
        QCOMPARE(text().styleAt(3).size, 40.f);
        QCOMPARE(sizeBox->currentText(), QStringLiteral("20 pt"));
        canvas->setTextCaret(1);
        QCOMPARE(sizeBox->currentText(), QStringLiteral("40 pt"));
        select(0, 4);
        QVERIFY(sizeBox->currentText().isEmpty() && panel->sizeBox()->currentText().isEmpty());
        enter(panel->trackingBox(), QStringLiteral("50")); // un autre réglage laisse les corps
        QCOMPARE(text().styleAt(2).size, 20.f);
        QCOMPARE(text().styleAt(2).tracking, 50);
        QCOMPARE(text().styleAt(4).tracking, 0);
        enter(sizeBox, QStringLiteral("40")); // la valeur du premier caractère, choisie pour tous
        QCOMPARE(text().styleAt(2).size, 40.f);
        key(Qt::Key_Z, ctrl);
        QCOMPARE(text().styleAt(2).size, 20.f);
        // La couleur choisie ou de premier plan : aux caractères sélectionnés
        select(4, 5);
        w.tools().foreground = QColor(255, 0, 0);
        emit canvas->toolColorsChanged();
        QCOMPARE(text().styleAt(4).color[0], 1.f);
        QCOMPARE(text().styleAt(5).color[0], 0.f);
        select(0, 6);
        QCOMPARE(w.tools().textColor(), QColor(Qt::white)); // couleurs différentes : le sélecteur part du blanc
        // Faux gras : posé, sauf si toute la sélection l'a
        select(0, 2);
        key(Qt::Key_B, ctrl | shift);
        select(1, 4);
        key(Qt::Key_B, ctrl | shift);
        QVERIFY(text().styleAt(3).has(img::CharStyle::FauxBold) && !text().styleAt(4).has(img::CharStyle::FauxBold));
        key(Qt::Key_B, ctrl | shift);
        // Une police qui a un vrai gras l'a pris dès la première touche (PhotoCraft #28584)
        QVERIFY((text().styleAt(0).has(img::CharStyle::FauxBold) || text().styleAt(0).style == "Bold") && !text().styleAt(1).has(img::CharStyle::FauxBold));
        // Approche (20, 100 avec Ctrl), interlignage et décalage d'une sélection d'une seule valeur : 1 point, 5 avec Ctrl
        select(4, 6);
        key(Qt::Key_Right, alt);
        key(Qt::Key_Right, alt | ctrl);
        QCOMPARE(text().styleAt(5).tracking, 120);
        key(Qt::Key_Up, alt | shift);
        key(Qt::Key_Up, alt | shift | ctrl);
        QCOMPARE(text().styleAt(5).baselineShift, 6.f);
        key(Qt::Key_Down, alt);
        QCOMPARE(text().styleAt(5).leading, 49.f); // l'interlignage automatique de 40 points est 48
        QCOMPARE(text().styleAt(0).leading, 0.f);
        key(Qt::Key_Escape, {}); // Échap valide
        QVERIFY(!canvas->isEditingText());
        QCOMPARE(text().styleAt(5).tracking, 120);

        // Au point d'insertion : le corps et la police vont aux seuls caractères tapés ensuite
        const int second = add(QStringLiteral("AVAV"), 30);
        QVERIFY(canvas->editTextLayer(second));
        canvas->setTextCaret(2);
        key(Qt::Key_Greater, ctrl | shift);
        key(Qt::Key_Greater, ctrl | shift);
        QVERIFY(text().runs.empty());
        QCOMPARE(w.tools().text.size, 32.f);
        QTest::keyClicks(canvas, QStringLiteral("xy"));
        QCOMPARE(text().text, std::string("AVxyAV"));
        QCOMPARE(text().styleAt(1).size, 30.f);
        QCOMPARE(text().styleAt(2).size, 32.f);
        QCOMPARE(text().styleAt(3).size, 32.f);
        QCOMPARE(text().styleAt(4).size, 30.f);
        canvas->setTextCaret(2);
        key(Qt::Key_Greater, ctrl | shift);
        canvas->setTextCaret(1); // ailleurs, il est oublié
        QTest::keyClicks(canvas, QStringLiteral("z"));
        QCOMPARE(text().styleAt(1).size, 30.f);
        key(Qt::Key_Backspace, {});
        // Les touches de style y vont aussi aux seuls caractères tapés ensuite (PhotoCraft #28585)
        {
            using S = img::CharStyle;
            const std::pair<QList<Qt::Key>, uint8_t> cases[] = {{{Qt::Key_B}, S::FauxBold}, {{Qt::Key_I}, S::FauxItalic}, {{Qt::Key_U}, S::Underline},
                                                            {{Qt::Key_K}, S::AllCaps}, {{Qt::Key_Slash}, S::Strikethrough},
                                                            {{Qt::Key_B, Qt::Key_U}, uint8_t(S::FauxBold | S::Underline)}, {{Qt::Key_B, Qt::Key_B}, uint8_t(0)}};
            const img::TextContent before = text();
            for (const auto& [keys, styles] : cases) {
                canvas->setTextCaret(1);
                for (const Qt::Key k : keys) key(k, ctrl | shift);
                QVERIFY(text() == before);
                QCOMPARE(w.tools().text.styles, styles);
                QTest::keyClicks(canvas, QStringLiteral("zz"));
                QCOMPARE(text().styleAt(0).styles, uint8_t(0));
                QCOMPARE(text().styleAt(1).styles, styles);
                QCOMPARE(text().styleAt(2).styles, styles);
                QCOMPARE(text().styleAt(3).styles, uint8_t(0));
                key(Qt::Key_Backspace, {});
                key(Qt::Key_Backspace, {});
                QVERIFY(text() == before);
            }
        }
        // Crénage de la paire, à partir de celui de la police (Inter resserre AV)
        canvas->setTextCaret(1);
        const int metric = pairKerning(*layoutText(text()), canvas->editedText(), 0);
        QVERIFY(metric < -10);
        key(Qt::Key_Right, alt);
        QCOMPARE(text().styleAt(0).kern, metric + 20);
        QCOMPARE(text().styleAt(1).kern, 0);
        QCOMPARE(panel->kerningBox()->currentText(), QString::number(metric + 20));
        canvas->setTextCaret(0); // bord du texte : rien
        key(Qt::Key_Right, alt);
        QCOMPARE(text().styleAt(0).kern, metric + 20);
        canvas->commitText();

        // Copier garde les styles ; du texte venu d'ailleurs prend celui du point d'insertion
        QVERIFY(canvas->editTextLayer(first));
        select(1, 4);
        key(Qt::Key_C, ctrl);
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("BCD"));
        canvas->commitText();
        QVERIFY(canvas->editTextLayer(second));
        key(Qt::Key_End, {});
        key(Qt::Key_V, ctrl);
        QCOMPARE(text().text, std::string("AVxyAVBCD"));
        QCOMPARE(text().styleAt(6).size, 20.f);
        QCOMPARE(text().styleAt(8).size, 40.f);
        QCOMPARE(text().styleAt(6).tracking, 50);
        QApplication::clipboard()->setText(QStringLiteral("BCD"));
        canvas->setTextCaret(1);
        key(Qt::Key_V, ctrl);
        QCOMPARE(text().styleAt(2).size, 30.f);
        canvas->cancelText();

        // Hors de la saisie : un réglage va à tous les calques de texte choisis, et laisse les autres
        s->setActiveLayer(first);
        s->toggleLayerSelected(second);
        panel->verticalScale()->setValue(80);
        for (int i : {first, second}) {
            QCOMPARE(d.layer(i).text->styleAt(0).vscale, 80.f);
            QCOMPARE(d.layer(i).text->styleAt(4).vscale, 80.f);
        }
        QCOMPARE(d.layer(first).text->styleAt(2).size, 20.f);
        QCOMPARE(d.layer(second).text->styleAt(2).size, 32.f);

        // Remplacer garde les styles, et traite un retour forcé comme un caractère (U+2028)
        const int third = add(QStringLiteral("un chat\u2028le chat"), 20);
        img::TextContent t = *d.layer(third).text;
        const size_t cat = t.text.rfind("chat");
        t.restyle(cat, cat + 4, [](img::CharStyle& c) { c.size = 33; });
        s->setLayerText(third, t);
        QSettings().remove(QStringLiteral("findReplace"));
        FindReplaceDialog dlg(nullptr, s);
        dlg.findChild<QLineEdit*>(QStringLiteral("findWhat"))->setText(QStringLiteral("chat"));
        dlg.findChild<QLineEdit*>(QStringLiteral("changeTo"))->setText(QStringLiteral("lynx gris"));
        QCOMPARE(dlg.replaceAll(), 2);
        QCOMPARE(d.layer(third).text->text, std::string("un lynx gris\u2028le lynx gris"));
        QCOMPARE(d.layer(third).text->styleAt(d.layer(third).text->text.rfind("gris")).size, 33.f);
        QCOMPARE(d.layer(third).text->styleAt(4).size, 20.f);
        s->markSaved({});
    }

    // Corps automatique d'un nouveau texte, Échap, menu pendant la saisie (valeurs de PhotoCraft)
    void typeNewTextRules()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(640, 360, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        w.setTool(Tool::Type);
        for (const auto& [zoom, size] : {std::pair{1.0, 50.f}, {0.5, 100.f}, {2.0, 25.f}, {3.0, 17.f}, {2.0 / 3, 75.f}, {0.3, 167.f}, {32.0, 2.f}, {0.25, 200.f}}) {
            canvas->zoomTo(zoom / canvas->devicePixelRatioF(), QPointF(canvas->rect().center()));
            QCOMPARE(canvas->newTextSize(), size);
            QCOMPARE(w.tools().text.size, size);
        }
        canvas->zoomTo(2, QPointF(canvas->rect().center()));
        w.setTool(Tool::VerticalType); // les autres outils Texte gardent leur corps
        QCOMPARE(w.tools().text.size, 50.f);
        w.setTool(Tool::Type);
        const auto click = [&](QPointF p) { QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc(p).toPoint()); };
        click({300, 180});
        QVERIFY(canvas->isEditingText());
        QCOMPARE(d.activeLayer()->text->size, 25.f);
        // Texte de substitution, sélectionné : la frappe le remplace
        QCOMPARE(canvas->editedText(), QStringLiteral("Lorem Ipsum"));
        QCOMPARE(canvas->textSelection(), std::pair(0, 11));
        QTest::keyClicks(canvas, QStringLiteral("Un mot"));
        QCOMPARE(canvas->editedText(), QStringLiteral("Un mot"));

        // Menu : Couper, Copier et Effacer sans sélection sont grisés
        const auto items = w.canvasContextItems({300, 180});
        QStringList labels;
        for (const auto& it : items)
            if (!it.label.isEmpty() || !it.id.isEmpty()) labels << it.label;
        QCOMPARE(labels.size(), 21);
        QCOMPARE(labels.first(), QStringLiteral("Tout sélectionner"));
        QCOMPARE(labels.mid(1, 7), (QStringList{QStringLiteral("Couper"), QStringLiteral("Copier"), QStringLiteral("Coller"), QStringLiteral("Coller sans mise en forme"),
                                                QStringLiteral("Coller les attributs de texte"), QStringLiteral("Effacer"), QStringLiteral("Afficher les variantes pour la sélection")}));
        QCOMPARE(labels[17], QStringLiteral("Faux gras"));
        const auto item = [&](const QString& label) {
            for (const auto& it : w.canvasContextItems({300, 180}))
                if (it.label == label) return it;
            return MainWindow::ContextItem{};
        };
        QVERIFY(!item(QStringLiteral("Copier")).enabled && !item(QStringLiteral("Effacer")).enabled);
        item(QStringLiteral("Tout sélectionner")).run();
        QCOMPARE(canvas->textSelection(), std::pair(0, 6));
        item(QStringLiteral("Faux gras")).run();
        QVERIFY(d.activeLayer()->text->has(img::CharStyle::FauxBold) && item(QStringLiteral("Faux gras")).checked == 1);
        item(QStringLiteral("Faux gras")).run();
        QVERIFY(item(QStringLiteral("Copier")).enabled);
        item(labels[19]).run(); // Convertir en texte de paragraphe valide d'abord
        QVERIFY(!canvas->isEditingText() && d.activeLayer()->text->box);

        // Échap : valide ; avec la préférence ôtée, annule
        QVERIFY(canvas->editTextLayer(d.active()));
        QTest::keyClicks(canvas, QStringLiteral("Deux"));
        QTest::keyClick(canvas, Qt::Key_Escape);
        QCOMPARE(d.activeLayer()->text->text, std::string("Deux"));
        w.tools().textPrefs.escCommits = false;
        QVERIFY(canvas->editTextLayer(d.active()));
        QTest::keyClicks(canvas, QStringLiteral("Trois"));
        QTest::keyClick(canvas, Qt::Key_Escape);
        QCOMPARE(d.activeLayer()->text->text, std::string("Deux"));
        w.tools().textPrefs.escCommits = true;

        // Un corps choisi l'emporte sur le zoom dans ce document ; une approche n'est pas un choix de corps
        s->setActiveLayer(0);
        w.tools().text.tracking = 30;
        emit w.findChild<OptionsBar*>()->textOptionsChanged();
        QCOMPARE(canvas->newTextSize(), 25.f);
        w.tools().setTextSize(33);
        emit w.findChild<OptionsBar*>()->textOptionsChanged();
        canvas->zoomTo(1, QPointF(canvas->rect().center()));
        QCOMPARE(canvas->newTextSize(), 33.f);
        QCOMPARE(w.tools().text.tracking, 30);
        CanvasWidget* other = w.newDocument(300, 200, true);
        QCOMPARE(other->newTextSize(), static_cast<float>(std::round(50 / other->zoom() / other->devicePixelRatioF())));
        other->session()->markSaved({});
        s->markSaved({});
    }

    // Ctrl avec un outil Texte (Déplacement momentané, cadre du texte en cours) ; Alt + glisser : la boîte de taille
    void typeMoveWhileTyping()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(640, 360, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        ViewExtras extras = canvas->extras();
        extras.snap = false;
        canvas->setExtras(extras);
        canvas->zoomTo(1, QPointF(canvas->rect().center()));
        w.setTool(Tool::Type);
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, canvas->fromDoc(a).toPoint());
            for (int i = 1; i <= 4; ++i) {
                const QPointF p = canvas->fromDoc(a + (b - a) * i / 4.0);
                QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, canvas->fromDoc(b).toPoint());
        };
        img::TextContent t = ToolState::startText();
        t.text = "HHHH";
        t.box = true;
        t.boxW = 160;
        t.boxH = 60;
        t.m = {1, 0, 0, 1, 100, 100};
        const int at = s->newTextLayer(t);
        s->commitText(QStringLiteral("t"));
        const auto m = [&] { return d.activeLayer()->text->m; };
        const auto ctrl = Qt::ControlModifier;
        // Hors de la saisie : le calque sous le pointeur se déplace, l'outil reste ; flèches de 1 et 10, Alt duplique
        s->setActiveLayer(0);
        drag({107, 135}, {117, 140}, ctrl);
        QVERIFY(!canvas->isEditingText() && w.tools().tool == Tool::Type);
        QCOMPARE(d.active(), at);
        QCOMPARE(m(), (std::array<double, 6>{1, 0, 0, 1, 110, 105}));
        QTest::keyClick(canvas, Qt::Key_Left, ctrl);
        QTest::keyClick(canvas, Qt::Key_Up, ctrl | Qt::ShiftModifier);
        QCOMPARE(m()[4], 109.0);
        QCOMPARE(m()[5], 95.0);
        const int layers = d.layerCount();
        QTest::keyClick(canvas, Qt::Key_Right, ctrl | Qt::AltModifier);
        QCOMPARE(d.layerCount(), layers + 1);
        QCOMPARE(m()[4], 110.0);
        s->undo();
        // Pendant la saisie : un appui à 20 points du cadre le déplace en pixels entiers, un clic ne fait rien, la saisie reste
        QVERIFY(canvas->editTextLayer(at));
        const std::array<double, 6> start = m();
        const QPointF outside(start[4] - 20, start[5] + 30);
        drag(outside, outside, {});
        QVERIFY(canvas->isEditingText() && m() == start);
        drag(outside, outside + QPointF(40, 12), {});
        QVERIFY(canvas->isEditingText());
        QCOMPARE(m()[4], start[4] + 40);
        QCOMPARE(m()[5], start[5] + 12);
        QTest::keyClick(canvas, Qt::Key_Z, ctrl); // un seul pas
        QVERIFY(canvas->isEditingText() && m() == start);
        // Ctrl : la poignée du coin bas droit double la taille ; Maj garde les proportions ; autour, la rotation
        const QPointF corner(start[4] + 160, start[5] + 60);
        drag(corner, corner + QPointF(160, 60), ctrl);
        QVERIFY(std::abs(m()[0] - 2) < 0.02 && std::abs(m()[3] - 2) < 0.04 && std::abs(m()[4] - start[4]) < 0.01);
        QTest::keyClick(canvas, Qt::Key_Z, ctrl);
        drag(corner, corner + QPointF(160, 0), ctrl | Qt::ShiftModifier);
        QVERIFY(std::abs(m()[0] - m()[3]) < 1e-9 && m()[0] > 1.9);
        QTest::keyClick(canvas, Qt::Key_Z, ctrl);
        const QPointF centre(start[4] + 80, start[5] + 30);
        drag(centre + QPointF(95, 0), centre + QPointF(0, 95), ctrl | Qt::ShiftModifier); // un quart de tour horaire
        QVERIFY(std::abs(m()[0]) < 1e-9 && std::abs(m()[1] - 1) < 1e-9);
        QTest::keyClick(canvas, Qt::Key_Z, ctrl);
        // Loin du texte : le clic valide
        drag({500, 300}, {500, 300}, {});
        QVERIFY(!canvas->isEditingText());

        // Alt + glisser : la boîte reçoit la taille tracée ; Annuler ne crée rien
        const auto answer = [&](bool ok, QSizeF expect) {
            QTimer::singleShot(0, [=] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg && dlg->objectName() == QStringLiteral("paragraphSizeDialog"));
                const auto fields = dlg->findChildren<QDoubleSpinBox*>();
                const QSizeF shown(fields[0]->value(), fields[1]->value());
                fields[0]->setValue(200);
                ok ? dlg->accept() : dlg->reject();
                QCOMPARE(shown, expect);
            });
        };
        const int before = d.layerCount();
        // depuis l'appui comme centre ; Maj + Alt : un carré du plus petit côté (PhotoCraft #29444)
        answer(false, {200, 100});
        drag({300, 200}, {400, 250}, Qt::AltModifier);
        QVERIFY(!canvas->isEditingText() && d.layerCount() == before);
        answer(false, {100, 100});
        drag({300, 200}, {400, 250}, Qt::AltModifier | Qt::ShiftModifier);
        answer(false, {100, 50}); // vers le haut à gauche : depuis le coin
        drag({400, 250}, {300, 200}, Qt::AltModifier);
        answer(true, {200, 100});
        drag({300, 200}, {400, 250}, Qt::AltModifier);
        QVERIFY(canvas->isEditingText());
        QCOMPARE(d.activeLayer()->text->boxW, 200.0);
        QCOMPARE(d.activeLayer()->text->boxH, 100.0);
        QCOMPARE(m()[4], 200.0); // le coin supérieur gauche du cadre tracé
        QCOMPARE(m()[5], 150.0);
        canvas->cancelText();
        // Masque vertical sans sélection : le double, centré sur le départ
        w.setTool(Tool::VerticalTypeMask);
        answer(false, {200, 100});
        drag({300, 200}, {400, 250}, Qt::AltModifier);
        s->markSaved({});
    }

    void typeEditCommands_data()
    {
        QTest::addColumn<int>("part");
        QTest::newRow("cadre") << 0;
        QTest::newRow("attributs") << 1;
        QTest::newRow("masque") << 2;
        QTest::newRow("menu") << 3;
    }

    // Alt + glisser avec tous les outils Texte (PhotoCraft #29448), Coller les attributs et le presse-papiers (#28245),
    // orientation d'un masque de texte (#34015) et du texte en cours (#32317)
    void typeEditCommands()
    {
        QFETCH(int, part);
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
        const auto end = qScopeGuard([&] {
            s->setUnsaved(false);
            s->markSaved(QStringLiteral("/tmp/saisie.imagine"));
        });
        if (part == 0) {
            int asked = 0;
            QSizeF shown;
            const auto drag = [&](QPointF a, QPointF b) {
                QTimer::singleShot(0, &w, [&] {
                    auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    if (!dlg || dlg->objectName() != QStringLiteral("paragraphSizeDialog")) return;
                    ++asked;
                    const auto fields = dlg->findChildren<QDoubleSpinBox*>();
                    shown = {fields[0]->value(), fields[1]->value()};
                    dlg->accept();
                });
                QTest::mousePress(c, Qt::LeftButton, Qt::AltModifier, c->fromDoc(a).toPoint());
                QTest::mouseMove(c, c->fromDoc((a + b) / 2).toPoint());
                QTest::mouseMove(c, c->fromDoc(b).toPoint());
                QTest::mouseRelease(c, Qt::LeftButton, Qt::AltModifier, c->fromDoc(b).toPoint());
                QTest::keyRelease(c, Qt::Key_Alt);
                QApplication::processEvents();
            };
            for (const Tool tool : {Tool::VerticalType, Tool::HorizontalTypeMask}) {
                asked = 0;
                w.setTool(tool);
                drag({200, 100}, {300, 150});
                QCOMPARE(asked, 1);
                QCOMPARE(shown, QSizeF(100, 50));
                QVERIFY(c->isEditingText());
                QCOMPARE(c->editedContent()->m[4], 200.);
                QCOMPARE(c->editedContent()->boxH, 50.);
                c->cancelText();
                drag({300, 150}, {200, 100});
                QCOMPARE(asked, 1); // vers le haut à gauche : le cadre tel quel
                QVERIFY(c->isEditingText());
                c->cancelText();
            }
            return;
        }
        const int layer = text("Bonjour", 100);
        if (part == 1) {
            QVERIFY(c->editTextLayer(layer));
            c->setTextCaret(2);
            QApplication::clipboard()->clear();
            QVERIFY(!c->canPasteTextAttributes());
            QApplication::clipboard()->setText(QStringLiteral("ailleurs"));
            QVERIFY(c->canPasteTextAttributes());
            c->selectAllText();
            const img::TextContent before = *c->editedContent();
            c->pasteTextAttributes();
            QVERIFY(*c->editedContent() == before && !c->canRedoText());
            QCOMPARE(c->editedText(), QStringLiteral("Bonjour"));
            c->copyText(false);
            c->setTextCaret(2);
            c->pasteTextAttributes();
            QVERIFY(*c->editedContent() == before);
            c->cancelText();
            return;
        }
        QToolButton* button = nullptr;
        const auto shownButton = [&] {
            for (QToolButton* b : w.findChildren<QToolButton*>(QStringLiteral("textOrientation")))
                if (b->isVisible()) button = b;
        };
        if (part == 2) {
            s->setActiveLayer(layer);
            w.setTool(Tool::HorizontalTypeMask);
            QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({300, 250}).toPoint());
            QVERIFY(c->isTypingMask());
            QTest::keyClicks(c, QStringLiteral("ab"));
            QApplication::processEvents();
            shownButton();
            QVERIFY(button && button->isEnabled());
            const auto icon = [&] { return button->icon().pixmap(18, 18).toImage(); };
            const QImage flat = icon();
            button->click();
            QVERIFY(c->isTypingMask() && c->editedContent()->vertical);
            QVERIFY(!s->doc().layer(layer).text->vertical);
            QVERIFY(icon() != flat);
            button->click();
            QVERIFY(c->isTypingMask() && !c->editedContent()->vertical);
            QCOMPARE(icon(), flat);
            c->cancelText();
            return;
        }
        // Texte › Orientation pendant la saisie : elle continue, en une seule étape
        QVERIFY(c->editTextLayer(layer));
        const int before = s->history().index();
        w.command(QStringLiteral("type.orientation.vertical"))->trigger();
        QVERIFY(c->isEditingText() && c->editedContent()->vertical);
        QVERIFY(w.command(QStringLiteral("type.orientation.vertical"))->isChecked());
        c->setTextCaret(7);
        QTest::keyClicks(c, QStringLiteral("!"));
        c->commitText();
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(s->history().label(before + 1), std::string("Modifier le calque de texte"));
    }

    // Variantes de glyphes (337e81de6d) : préférence éteinte au départ ; une seconde après le glisser d'un caractère
    void typeGlyphAlternates()
    {
        const img::TextContent start = ToolState::startText();
        const auto glyphs = glyphAlternates(start, QStringLiteral("a"));
        QVERIFY(!glyphs.empty());
        QSet<quint32> ids;
        for (const GlyphForm& g : glyphs) ids.insert(g.glyph.glyphIndexes().first());
        QCOMPARE(ids.size(), qsizetype(glyphs.size())); // sans doublon
        QVERIFY(glyphAlternates(start, QStringLiteral(" ")).empty());

        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(640, 360, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::Type);
        img::TextContent t = start;
        t.text = "aaa";
        t.size = 100;
        t.m = {1, 0, 0, 1, 100, 200};
        const int at = s->newTextLayer(t);
        s->commitText(QStringLiteral("t"));
        QVERIFY(canvas->editTextLayer(at));
        const std::vector<double> carets = layoutText(t)->lines[0].carets;
        const auto drag = [&](int from, int to) {
            const auto p = [&](int i) { return canvas->fromDoc({100 + carets[static_cast<size_t>(i)], 180}).toPoint(); };
            QTest::mousePress(canvas, Qt::LeftButton, {}, p(from));
            QMouseEvent move(QEvent::MouseMove, QPointF(p(to)), canvas->mapToGlobal(QPointF(p(to))), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(canvas, &move);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, p(to));
        };
        const auto flyout = [&] { return canvas->findChild<GlyphAlternatesFlyout*>(); };
        drag(1, 2);
        QCOMPARE(std::abs(canvas->textSelection().first - canvas->textSelection().second), 1);
        QTest::qWait(1200);
        QVERIFY(!flyout()); // préférence éteinte
        w.tools().textPrefs.alternates = true;
        drag(0, 2); // deux caractères : rien
        QTest::qWait(1200);
        QVERIFY(!flyout());
        drag(1, 2);
        QVERIFY(!flyout());
        QTRY_VERIFY_WITH_TIMEOUT(flyout(), 3000);
        QCOMPARE(flyout()->count(), static_cast<int>(glyphs.size()));
        // Celui de la souris ne fait que montrer
        const auto click = [&](int i) { QTest::mouseClick(flyout(), Qt::LeftButton, {}, flyout()->cell(i).center()); };
        click(0);
        QTest::qWait(50);
        QVERIFY(flyout() && !s->doc().layer(at).text->styleAt(1).alternate);
        QTest::keyClicks(canvas, QStringLiteral("b")); // le clavier reste au texte ; le volet se ferme
        QCOMPARE(canvas->editedText(), QStringLiteral("aba"));
        QVERIFY(!flyout());
        // À la demande : le dernier caractère non blanc de la sélection, et un clic pose sa variante sans finir la saisie
        QTest::keyClicks(canvas, QStringLiteral(" "));
        QCOMPARE(canvas->editedText(), QStringLiteral("ab a"));
        canvas->setTextSelection(0, 3);
        QCOMPARE(canvas->selectedGlyph().first, QStringLiteral("b"));
        canvas->setTextSelection(2, 4);
        QVERIFY(canvas->selectionInOneLine());
        canvas->showAlternatesForSelection();
        QVERIFY(flyout() && flyout()->count() == static_cast<int>(glyphs.size()));
        click(1);
        QTRY_VERIFY(!flyout());
        QVERIFY(canvas->isEditingText() && canvas->textSelection() == std::pair(2, 4));
        QCOMPARE(s->doc().layer(at).text->styleAt(3).alternate, std::optional(glyphs[1].alternate));
        QVERIFY(!s->doc().layer(at).text->styleAt(2).alternate);
        canvas->textUndo();
        QVERIFY(!s->doc().layer(at).text->styleAt(3).alternate);
        // Sur deux lignes, ou sans variante : rien ne s'ouvre
        canvas->setTextSelection(2, 3);
        QSignalSpy said(canvas, &CanvasWidget::message);
        canvas->showAlternatesForSelection();
        QVERIFY(!flyout() && said.count() == 1);
        canvas->setTextSelection(1, 1);
        canvas->pasteText(QStringLiteral("\n"));
        canvas->setTextSelection(0, 3);
        QVERIFY(!canvas->selectionInOneLine());
        canvas->showAlternatesForSelection();
        QVERIFY(!flyout());
        canvas->cancelText();
        s->markSaved({});
    }

    void typeTransformFrame()
    {
        MainWindow w;
        w.show();
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        img::TextContent t;
        t.family = "DejaVu Sans";
        t.text = "Hello";
        t.m = {1, 0, 0, 1, 60, 100};
        const auto box = [&] {
            if (!canvas->beginTransform(CanvasWidget::TransformMode::Free)) return QRectF();
            const QRectF r = w.tools().transform.box;
            canvas->cancelTransform();
            return r;
        };
        // Texte de point : la boîte part de l'origine, plus haute que l'encre ; chaque commande répétée revient en place
        for (int size = 30; size < 40; ++size) {
            t.size = static_cast<float>(size);
            s->newTextLayer(t);
            s->commitText(QStringLiteral("t"));
            const QRectF frame = box();
            const img::Rect ink = img::contentBounds(*d.activeLayer());
            QCOMPARE(frame.left(), 60.0);
            QVERIFY(frame.height() > ink.h + 4 && frame.contains(QRectF(ink.x, ink.y, ink.w, ink.h)));
            for (const auto& [turn, times] : {std::pair(img::Turn::FlipHorizontal, 2), std::pair(img::Turn::FlipVertical, 2), std::pair(img::Turn::Rotate180, 2),
                                              std::pair(img::Turn::Rotate90Cw, 4), std::pair(img::Turn::Rotate90Ccw, 4)}) {
                for (int k = 0; k < times; ++k) s->turnLayer(turn);
                for (size_t k = 0; k < 6; ++k) QVERIFY(std::abs(d.activeLayer()->text->m[k] - t.m[k]) < 1e-9);
                QCOMPARE(box(), frame);
            }
        }
        // Texte de paragraphe : son cadre ; avec deux lignes, un texte de point garde le cadre de son encre
        t.box = true;
        t.boxW = 150;
        t.boxH = 80;
        s->newTextLayer(t);
        s->commitText(QStringLiteral("t"));
        QCOMPARE(box(), QRectF(60, 100, 150, 80));
        s->turnLayer(img::Turn::Rotate180);
        QCOMPARE(box(), QRectF(60, 100, 150, 80));
        t.box = false;
        t.text = "Hello\nworld";
        s->newTextLayer(t);
        s->commitText(QStringLiteral("t"));
        const img::Rect ink = img::contentBounds(*d.activeLayer());
        QCOMPARE(box(), QRectF(ink.x, ink.y, ink.w, ink.h));
    }

    // Le nom provisoire, le cadre des Options de transf. et Propriétés pendant la transformation d'un texte (PhotoCraft)
    void typeLayerFrameAndName()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(600, 400, true);
        Session* s = canvas->session();
        img::TextContent t;
        t.family = "DejaVu Sans";
        t.text = "";
        const int at = s->newTextLayer(t, true);
        const std::string first = s->doc().layer(at).name;
        for (const std::string& typed : {first, first + "!"}) { // taper « Calque 1 » ne rend pas le nom automatique
            t.text = typed;
            s->setLayerText(at, t);
            QCOMPARE(s->doc().layer(at).name, first);
        }
        s->nameText(at, QString::fromStdString(first));
        QCOMPARE(s->doc().layer(at).name, first + "!");
        s->commitText(QStringLiteral("t"));

        t.text = "gjpqy";
        t.size = 60;
        t.box = true;
        t.boxW = 400;
        t.boxH = 60;
        t.m = {1, 0, 0, 1, 100, 100};
        const int box = s->newTextLayer(t);
        s->commitText(QStringLiteral("t"));
        const auto shown = canvas->moveControlsRect();
        QVERIFY(shown);
        QCOMPARE(canvas->toDoc(shown->topLeft()).toPoint(), QPoint(100, 100));
        QCOMPARE(canvas->toDoc(shown->bottomRight()).toPoint(), QPoint(500, 160));
        auto* panel = w.findChild<PropertiesPanel*>();
        QTRY_VERIFY(panel->field(QStringLiteral("width")) && panel->field(QStringLiteral("width"))->isEnabled());
        const double idle = panel->field(QStringLiteral("width"))->value();
        QVERIFY(canvas->beginTransform());
        QVERIFY(!panel->field(QStringLiteral("width"))->isEnabled()); // lu seulement dès l'ouverture du cadre (PhotoCraft #17887)
        QCOMPARE(panel->field(QStringLiteral("width"))->value(), idle);
        QTest::keyClick(canvas, Qt::Key_Right);
        QVERIFY(!panel->field(QStringLiteral("width"))->isEnabled());
        QCOMPARE(panel->field(QStringLiteral("width"))->value(), 400.0);
        QCOMPARE(panel->field(QStringLiteral("x"))->value(), 101.0);
        canvas->cancelTransform();
        QVERIFY(panel->field(QStringLiteral("width"))->isEnabled());
        QCOMPARE(panel->field(QStringLiteral("width"))->value(), idle);
        // Un paragraphe vidé garde son cadre, mais il n'y a rien à déplacer
        t.text.clear();
        s->setLayerText(box, t);
        QVERIFY(!canvas->moveControlsRect());
    }

    // Souris des outils Texte ; valeurs des tests de PhotoCraft
    void typePointer()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        w.setTool(Tool::Type);
        const auto send = [&](QEvent::Type type, double x, double y, Qt::KeyboardModifiers m) {
            const QPointF p = canvas->fromDoc({x, y});
            QMouseEvent e(type, p, canvas->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, m);
            QApplication::sendEvent(canvas, &e);
        };
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers m = {}, Qt::KeyboardModifiers moving = {}) {
            send(QEvent::MouseButtonPress, a.x(), a.y(), m);
            if (a != b) send(QEvent::MouseMove, b.x(), b.y(), m | moving);
            send(QEvent::MouseButtonRelease, b.x(), b.y(), m);
        };
        const auto add = [&](const char* text, double size, double x, double y) {
            img::TextContent t;
            t.family = w.tools().text.family;
            t.text = text;
            t.size = static_cast<float>(size);
            t.m = {1, 0, 0, 1, x, y};
            const int at = s->newTextLayer(t);
            s->commitText(QStringLiteral("t"));
            return at;
        };
        // Le texte sous le pointeur l'emporte sur un calque du dessus seulement proche (8635208500)
        const int low = add("HHHH", 40, 40, 100);
        const double top = 100 - img::contentBounds(d.layer(low)).h; // haut des capitales
        const int high = add("HHHH", 20, 40, top - 2); // ses limites passent sous le haut du texte du dessous
        QCOMPARE(canvas->textLayerUnder({60, 95}), low);
        QCOMPARE(canvas->textLayerUnder({60, top - 8}), high);
        QCOMPARE(canvas->textLayerUnder({36, 95}), low); // à 4 points : encore lui
        QCOMPARE(canvas->textLayerUnder({300, 250}), -1);
        // Maj + clic sur un texte : un nouveau texte par-dessus ; hors du texte en cours : le valide et en commence un
        const int count = d.layerCount();
        drag({60, 95}, {60, 95}, Qt::ShiftModifier);
        QVERIFY(canvas->isEditingText() && d.layerCount() == count + 1 && canvas->editedText() == QStringLiteral("Lorem Ipsum"));
        QTest::keyClicks(canvas, QStringLiteral("a"));
        drag({200.4, 200.6}, {200.4, 200.6}, Qt::ShiftModifier);
        QCOMPARE(d.layerCount(), count + 2);
        QVERIFY(canvas->isEditingText());
        QCOMPARE(d.activeLayer()->text->m[4], 200.0); // au pixel
        QCOMPARE(d.activeLayer()->text->m[5], 201.0);
        QTest::keyClicks(canvas, QStringLiteral("b"));
        drag({300, 250}, {340, 280}, Qt::ShiftModifier); // un glisser ne fait que valider (bd269fa903)
        QVERIFY(!canvas->isEditingText());
        QCOMPARE(d.layerCount(), count + 2);
        // Cadre : arrondi au pixel, au moins 4 points d'écran dans les deux sens
        w.tools().text.size = 12;
        ViewExtras extras = canvas->extras();
        extras.snapLayers = false;
        canvas->setExtras(extras);
        drag({220.3, 20.3}, {320.6, 60.1});
        QVERIFY(d.activeLayer()->text->box);
        const auto box = [&] {
            const img::TextContent& t = *d.activeLayer()->text;
            return QRectF(t.m[4], t.m[5], t.boxW, t.boxH);
        };
        QCOMPARE(box(), QRectF(220, 20, 100, 40));
        canvas->cancelText();
        // Coin mobile aimanté aux repères, sans arrondi (a289ba2f58) ; Ctrl suspend
        d.guides = {{true, 150.25, {}}, {false, 244.75, {}}};
        drag({22.625, 130.625}, {150.25 - 2 / canvas->zoom(), 244.75 - 2 / canvas->zoom()});
        QCOMPARE(box(), QRectF(22.625, 130.625, 127.625, 114.125));
        canvas->cancelText();
        drag({22.625, 130.625}, {148.5, 243.5}, {}, Qt::ControlModifier); // à l'appui, Ctrl serait l'outil Déplacement
        QCOMPARE(box(), QRectF(23, 131, 126, 113));
        canvas->cancelText();
        d.guides.clear();
        // Masque de texte : Maj à l'appui ajoute, Alt au départ d'un cadre soustrait, sinon remplace (aec6a20478)
        w.setTool(Tool::HorizontalTypeMask);
        w.tools().text.size = 40;
        const auto selected = [&](int x, int y) { return d.selection().at(x, y) > 0; };
        const auto mask = [&](QPointF a, QPointF b, Qt::KeyboardModifiers m) {
            s->selectMask(img::Mask::rect(400, 300, {300, 200, 60, 60}), QStringLiteral("s"));
            drag(a, b, m);
            QTest::keyClicks(canvas, QStringLiteral("HHH"));
            canvas->commitText();
        };
        mask({40, 200}, {40, 200}, Qt::ShiftModifier);
        QVERIFY(selected(350, 250) && d.selection().bounds().x < 60);
        mask({40, 200}, {40, 200}, {});
        QVERIFY(!selected(350, 250) && d.selection().bounds().x < 60);
        bool sized = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            sized = dlg->objectName() == QStringLiteral("paragraphSizeDialog");
            dlg->accept();
        });
        mask({290, 190}, {390, 280}, Qt::AltModifier);
        QVERIFY(sized);
        QVERIFY(selected(350, 255) && !selected(50, 190));
        mask({40, 200}, {40, 200}, Qt::AltModifier);
        QVERIFY(!selected(350, 250));
    }

    // Le masque de texte se mêle au damier à la taille de l’écran (PhotoCraft #12083).
    void typeMaskBackdrop()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(240, 160, false);
        QTRY_VERIFY(canvas->width() > 480);
        Session* s = canvas->session();
        const auto initial = Checkerboard::current;
        const auto restore = qScopeGuard([&] { Checkerboard::current = initial; });
        Checkerboard::current = {8, Qt::white, Qt::black};
        canvas->zoomActual();
        canvas->centerOn({120, 80});
        s->doc().layer(0).pixels.fillRect({32, 8, 24, 24}, {220, 30, 30, 255});
        s->doc().layer(0).pixels.fillRect({64, 8, 24, 24}, {0, 0, 128, 128});
        emit s->pixelsChanged(s->docRect());
        s->commit(QStringLiteral("Peinture"));
        w.setTool(Tool::HorizontalTypeMask);
        w.tools().text.size = 42;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({72, 120}).toPoint());
        QVERIFY(canvas->isEditingText());
        QTest::keyClicks(canvas, QStringLiteral("MM"));
        const auto sample = [&](const QImage& view, int x, int y) {
            const QPoint p = canvas->fromDoc({0, 0}).toPoint() + QPoint(x, y);
            return view.pixelColor(p * view.devicePixelRatio());
        };
        const auto near = [](QColor got, QColor wanted) {
            return std::abs(got.red() - wanted.red()) <= 2 && std::abs(got.green() - wanted.green()) <= 2 && std::abs(got.blue() - wanted.blue()) <= 2;
        };
        const QImage view = canvasView(canvas);
        QVERIFY(near(sample(view, 4, 20), {255, 187, 187}));
        QVERIFY(near(sample(view, 12, 20), {188, 0, 0}));
        QVERIFY(near(sample(view, 44, 20), {238, 19, 19}));
        // Le bleu à moitié transparent se mêle lui aussi au damier en lumière linéaire (PhotoCraft #25999)
        QVERIFY(near(sample(view, 68, 20), {224, 137, 188}));
        QVERIFY(near(sample(view, 76, 20), {188, 0, 137}));
        canvas->zoomTo(2, canvas->fromDoc({120, 80}));
        const QImage enlarged = canvasView(canvas);
        QVERIFY(near(sample(enlarged, 4, 20), {255, 187, 187}));
        QVERIFY(near(sample(enlarged, 12, 20), {188, 0, 0}));
        QVERIFY(near(sample(enlarged, 88, 40), {238, 19, 19}));

        // Une opacité personnalisée se compose directement sur le canevas, même sur le damier.
        w.tools().quickMaskOptions.opacity = .7f;
        w.tools().quickMaskOptions.selectedAreas = true;
        const QImage custom = canvasView(canvas);
        QVERIFY(near(sample(custom, 4, 20), {255, 77, 77}));
        w.tools().quickMaskOptions.color = {0, 1, 0};
        const QImage green = canvasView(canvas);
        QVERIFY(near(sample(green, 12, 20), {0, 179, 0}));
        QTest::keyClick(canvas, Qt::Key_Return, Qt::ControlModifier);
        QCOMPARE(s->doc().layerCount(), 1);
        QVERIFY(s->doc().hasSelection());
        QCOMPARE(s->doc().selection().at(4, 20), uint8_t(0));
        QCOMPARE(s->doc().layer(0).pixelAt(4, 20).a, uint8_t(0));
        s->markSaved({});
    }

    void typeTools()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto click = [&](double x, double y) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(x, y));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(x, y));
        };
        const auto label = [&] { return s->history().label(s->history().index()); };
        // Bouton ✓ de la page affichée (chaque outil Texte a sa page)
        const auto commitButton = [&]() -> QToolButton* {
            for (QToolButton* b : w.findChildren<QToolButton*>(QStringLiteral("textCommit")))
                if (b->parentWidget()->isVisible()) return b;
            return nullptr;
        };
        // T : Texte horizontal ; Maj + T : vertical, puis les masques de texte
        QTest::keyClick(&w, Qt::Key_T);
        QCOMPARE(w.tools().tool, Tool::Type);
        QTest::keyClick(&w, Qt::Key_T, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::VerticalType);
        w.tools().foreground = Qt::red;
        w.setTool(Tool::Type); // la couleur du texte suit celle de premier plan
        w.tools().text.size = 40;
        // Un clic pose un texte de point : un calque de texte, la saisie commence
        const int layers = d.layerCount();
        click(40, 100);
        QVERIFY(canvas->isEditingText());
        QCOMPARE(d.layerCount(), layers + 1);
        QVERIFY(commitButton() && commitButton()->isVisible());
        QTest::keyClicks(canvas, QStringLiteral("Bonjour"));
        QCOMPARE(canvas->editedText(), QStringLiteral("Bonjour"));
        // Texte › Coller le texte Lorem Ipsum : au curseur, pendant la saisie seulement ; Annuler le retire
        QVERIFY(w.command(QStringLiteral("type.pasteLoremIpsum"))->isEnabled());
        QTest::keyClick(canvas, Qt::Key_Space);
        w.command(QStringLiteral("type.pasteLoremIpsum"))->trigger();
        QVERIFY(canvas->isEditingText());
        QVERIFY(canvas->editedText().startsWith(QStringLiteral("Bonjour Lorem ipsum dolor sit amet")));
        QVERIFY(canvas->editedText().endsWith(QStringLiteral("dum verba suo ordine manent.")));
        for (int k = 0; k < 1000 && canvas->editedText() != QStringLiteral("Bonjour"); ++k) QTest::keyClick(canvas, Qt::Key_Backspace);
        QCOMPARE(canvas->editedText(), QStringLiteral("Bonjour"));
        // Coller sans mise en forme : le texte brut au curseur, la saisie reste ouverte (PhotoCraft)
        QApplication::clipboard()->setText(QStringLiteral("X"));
        QApplication::processEvents();
        QTRY_VERIFY(w.command(QStringLiteral("edit.pasteSpecial.pasteWithoutFormatting"))->isEnabled());
        w.command(QStringLiteral("edit.pasteSpecial.pasteWithoutFormatting"))->trigger();
        QVERIFY(canvas->isEditingText());
        QCOMPARE(canvas->editedText(), QStringLiteral("BonjourX"));
        auto* undoText = w.command(QStringLiteral("edit.undo"));
        QCOMPARE(undoText->text(), QStringLiteral("Annuler le collage de texte sans mise en forme"));
        QTest::keyClick(canvas, Qt::Key_Backspace);
        QCOMPARE(undoText->text(), QStringLiteral("Annuler"));
        // Coller suit le texte du presse-papiers, même copié après des pixels ; les autres collages attendent (#18977)
        {
            const int count = d.layerCount();
            QApplication::clipboard()->setImage(QImage(4, 4, QImage::Format_RGB32));
            QApplication::processEvents();
            QTRY_VERIFY(!w.command(QStringLiteral("edit.paste"))->isEnabled());
            QApplication::clipboard()->setText(QStringLiteral("Y"));
            QApplication::processEvents();
            QTRY_VERIFY(w.command(QStringLiteral("edit.paste"))->isEnabled());
            QVERIFY(!w.command(QStringLiteral("edit.pasteSpecial.pasteInPlace"))->isEnabled());
            w.command(QStringLiteral("edit.paste"))->trigger();
            QVERIFY(canvas->isEditingText());
            QCOMPARE(canvas->editedText(), QStringLiteral("BonjourY"));
            QCOMPARE(undoText->text(), QStringLiteral("Annuler le collage de texte"));
            QCOMPARE(d.layerCount(), count);
            QTest::keyClick(canvas, Qt::Key_Backspace);
        }
        // Coller les attributs de texte : le style copié va à la sélection, le texte reste (PhotoCraft #19578)
        canvas->selectAllText();
        {
            img::TextContent copied = canvas->selectedText();
            QVERIFY(canvas->canPasteTextAttributes()); // « Y » est encore dans le presse-papiers, sans style (#28245)
            canvas->pasteTextAttributes();
            QVERIFY(canvas->selectedText() == copied);
            QCOMPARE(undoText->text(), QStringLiteral("Annuler"));
            const float size = copied.styleAt(0).size;
            copied.restyle([](img::CharStyle& st) { st.size = 77; });
            const std::vector<uint8_t> blob = img::encodeText(copied);
            auto* data = new QMimeData;
            data->setText(QStringLiteral("Bonjour"));
            data->setData(QStringLiteral("application/x-imagine-text"), QByteArray(reinterpret_cast<const char*>(blob.data()), static_cast<qsizetype>(blob.size())));
            QApplication::clipboard()->setMimeData(data);
            QVERIFY(canvas->canPasteTextAttributes());
            canvas->pasteTextAttributes();
            QCOMPARE(canvas->editedText(), QStringLiteral("Bonjour"));
            QCOMPARE(canvas->selectedText().styleAt(0).size, 77.0f);
            QCOMPARE(undoText->text(), QStringLiteral("Annuler le collage de la mise en forme"));
            canvas->textUndo();
            QCOMPARE(undoText->text(), QStringLiteral("Annuler"));
            QCOMPARE(canvas->selectedText().styleAt(0).size, size);
        }
        canvas->setTextCaret(7);
        // Touche morte : la méthode de saisie envoie « é »
        QInputMethodEvent ime(QString(), {});
        ime.setCommitString(QStringLiteral("é"));
        QApplication::sendEvent(canvas, &ime);
        QTest::keyClick(canvas, Qt::Key_Backspace);
        QCOMPARE(canvas->editedText(), QStringLiteral("Bonjour"));
        const img::Layer* text = d.activeLayer();
        QVERIFY(text->text && text->text->text == "Bonjour" && text->hasPixels());
        QCOMPARE(QString::fromStdString(text->name), QStringLiteral("Calque 1")); // jusqu'à la validation (PhotoCraft 634163dd5d)
        // Les pixels sont rouges, au-dessus de la ligne de base
        const img::Rect ink = img::contentBounds(*text);
        QVERIFY(ink.x >= 38 && ink.y + ink.h <= 112 && ink.y < 90 && ink.w > 60);
        // Ctrl + Entrée valide : « Calque de texte »
        QTest::keyClick(canvas, Qt::Key_Return, Qt::ControlModifier);
        QVERIFY(!canvas->isEditingText());
        QCOMPARE(label(), QStringLiteral("Calque de texte"));
        QCOMPARE(QString::fromStdString(d.activeLayer()->name), QStringLiteral("Bonjour"));
        QVERIFY(commitButton() && !commitButton()->isVisible());
        // Un clic sur le texte le reprend ; Ctrl + . annule la modification
        click(60, 90);
        QVERIFY(canvas->isEditingText());
        QTest::keyClick(canvas, Qt::Key_End);
        QTest::keyClicks(canvas, QStringLiteral(" !"));
        QCOMPARE(d.activeLayer()->text->text, std::string("Bonjour !"));
        QTest::keyClick(canvas, Qt::Key_Period, Qt::ControlModifier);
        QVERIFY(!canvas->isEditingText());
        QCOMPARE(d.activeLayer()->text->text, std::string("Bonjour"));
        // Reprise, Ctrl + A puis frappe : remplace tout ; Entrée : nouvelle ligne ; le bouton ✓ valide
        click(60, 90);
        QTest::keyClick(canvas, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClicks(canvas, QStringLiteral("Un"));
        QTest::keyClick(canvas, Qt::Key_Return);
        QTest::keyClicks(canvas, QStringLiteral("Deux"));
        commitButton()->click();
        QCOMPARE(d.activeLayer()->text->text, std::string("Un\nDeux"));
        QCOMPARE(label(), QStringLiteral("Modifier le calque de texte"));
        QCOMPARE(QString::fromStdString(d.activeLayer()->name), QStringLiteral("Un Deux"));
        QVERIFY(img::contentBounds(*d.activeLayer()).h > 50); // deux lignes
        // Taille dans la barre d'options : appliquée au calque de texte actif
        QComboBox* size = nullptr;
        for (QComboBox* c : w.findChildren<QComboBox*>(QStringLiteral("textSize")))
            if (c->isVisible()) size = c;
        QVERIFY(size);
        size->setEditText(QStringLiteral("20 pt"));
        emit size->lineEdit()->editingFinished();
        QCOMPARE(d.activeLayer()->text->size, 20.f);
        // Menu Texte : lissage, texte de paragraphe et retour, tracé de travail
        w.command(QStringLiteral("type.antiAlias.none"))->trigger();
        QVERIFY(d.activeLayer()->text->antialias == img::TextContent::AntiAlias::None);
        QVERIFY(w.command(QStringLiteral("type.antiAlias.none"))->isChecked());
        w.command(QStringLiteral("type.convertToParagraphText"))->trigger();
        QVERIFY(d.activeLayer()->text->box);
        w.command(QStringLiteral("type.convertToPointText"))->trigger();
        QVERIFY(!d.activeLayer()->text->box);
        QCOMPARE(d.activeLayer()->text->text, std::string("Un\nDeux"));
        // Une seule entrée du menu Texte, dont le libellé suit le calque actif (PhotoCraft #18338)
        QAction* convert = w.command(QStringLiteral("type.convertTextShape"));
        QTRY_COMPARE(convert->text(), QStringLiteral("Convertir en texte de paragraphe"));
        convert->trigger();
        QVERIFY(d.activeLayer()->text->box);
        QTRY_COMPARE(convert->text(), QStringLiteral("Convertir en texte de point"));
        convert->trigger();
        QVERIFY(!d.activeLayer()->text->box);
        w.command(QStringLiteral("type.createWorkPath"))->trigger();
        QVERIFY(s->pathAt(s->activePath()) && s->pathAt(s->activePath())->subpaths.size() >= 6);
        // La taille de l'image redessine le texte, qui reste modifiable
        const int h1 = img::contentBounds(*d.activeLayer()).h;
        s->resizeImage(600, 400, img::Resample::Bilinear);
        QVERIFY(d.activeLayer()->text && std::abs(d.activeLayer()->text->m[0] - 2) < 1e-9);
        const int h2 = img::contentBounds(*d.activeLayer()).h;
        QVERIFY2(h2 > h1 * 1.8 && h2 < h1 * 2.2, qPrintable(QStringLiteral("%1 %2").arg(h1).arg(h2)));
        s->undo();
        // Un glisser pose un cadre de texte : les lignes reviennent à la ligne dans le cadre
        click(5, 5); // un clic ailleurs : pas de texte, pas de calque
        QVERIFY(canvas->isEditingText());
        QTest::keyClick(canvas, Qt::Key_Period, Qt::ControlModifier);
        const int count = d.layerCount();
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(10, 120));
        for (int i = 1; i <= 4; ++i) {
            const QPoint p = at(10 + 25 * i, 120 + 15 * i);
            QMouseEvent move(QEvent::MouseMove, QPointF(p), canvas->mapToGlobal(QPointF(p)), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(canvas, &move);
        }
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(110, 180));
        QVERIFY(canvas->isEditingText());
        QTest::keyClicks(canvas, QStringLiteral("un deux trois quatre"));
        QTest::keyClick(canvas, Qt::Key_Left, Qt::ShiftModifier);
        QTest::keyClick(canvas, Qt::Key_Left, Qt::ShiftModifier);
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/texte.png"));
        }
        QTest::keyClick(canvas, Qt::Key_Return, Qt::ControlModifier);
        QCOMPARE(d.layerCount(), count + 1);
        QVERIFY(d.activeLayer()->text->box && std::abs(d.activeLayer()->text->boxW - 100) < 1);
        const img::Rect para = img::contentBounds(*d.activeLayer());
        QVERIFY(para.x >= 8 && para.x + para.w <= 115 && para.h > 30); // plusieurs lignes dans le cadre
        {
            // Peindre sur un texte ou un objet dynamique : OK, En savoir plus ou Annuler ; En savoir plus ouvre la documentation
            // et laisse le document tel quel (PhotoCraft #28508)
            HelpPages pages;
            QDesktopServices::setUrlHandler(QStringLiteral("https"), &pages, "open");
            const int index = s->history().index();
            const auto ask = [&](bool more) {
                bool asked = false;
                QTimer::singleShot(0, &w, [&] {
                    auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                    if (!box) return;
                    asked = box->buttons().size() == 3 && box->button(QMessageBox::Ok) && box->button(QMessageBox::Cancel);
                    for (QAbstractButton* b : box->buttons())
                        if (b == box->button(QMessageBox::Cancel) ? !more : more && b->text().remove(QLatin1Char('&')) == QStringLiteral("En savoir plus")) return b->click();
                    box->reject();
                });
                emit canvas->brushRasterizationRequested();
                return asked && s->history().index() == index;
            };
            QVERIFY(ask(false) && pages.seen.isEmpty());
            QVERIFY(ask(true) && d.activeLayer()->text);
            QCOMPARE(pages.seen.size(), 1);
            w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
            QVERIFY(d.activeLayer()->smart);
            const int smart = s->history().index();
            QTimer::singleShot(0, &w, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                for (QAbstractButton* b : box->buttons())
                    if (b->text().remove(QLatin1Char('&')) == QStringLiteral("En savoir plus")) return b->click();
                box->reject();
            });
            emit canvas->brushRasterizationRequested();
            QCOMPARE(pages.seen.size(), 2);
            QVERIFY(d.activeLayer()->smart && s->history().index() == smart);
            QDesktopServices::unsetUrlHandler(QStringLiteral("https"));
            s->undo();
            QVERIFY(d.activeLayer()->text);
        }
        // Convertir en forme : un calque de forme de la couleur du texte
        w.command(QStringLiteral("type.convertToShape"))->trigger();
        QVERIFY(d.activeLayer()->shape && !d.activeLayer()->text);
        s->undo();
        QVERIFY(d.activeLayer()->text);
        // Pixelliser : le texte n'est plus modifiable
        w.command(QStringLiteral("layer.rasterize.type"))->trigger();
        QVERIFY(!d.activeLayer()->text && d.activeLayer()->hasPixels());
        // Masque de texte : la sélection prend la forme du texte, sans calque
        w.setTool(Tool::HorizontalTypeMask);
        const int count2 = d.layerCount();
        click(150, 60);
        QVERIFY(canvas->isEditingText());
        QTest::keyClicks(canvas, QStringLiteral("I"));
        {
            // Le voile rouge à 50 % se mêle au blanc en lumière linéaire : 255, 187, 187 (PhotoCraft #12083)
            const QImage view = canvasView(canvas);
            const QColor veil = view.pixelColor(at(290, 190) * view.devicePixelRatio());
            QVERIFY2(veil.red() >= 253 && std::abs(veil.green() - 187) <= 3 && std::abs(veil.blue() - 187) <= 3,
                     qPrintable(QStringLiteral("%1 %2 %3").arg(veil.red()).arg(veil.green()).arg(veil.blue())));
        }
        QTest::keyClick(canvas, Qt::Key_Return, Qt::ControlModifier);
        QCOMPARE(d.layerCount(), count2);
        QVERIFY(d.hasSelection());
        QCOMPARE(label(), QStringLiteral("Outil Masque de texte"));
        // Enregistrement : le texte se relit
        w.setTool(Tool::Type);
        click(200, 150);
        QTest::keyClicks(canvas, QStringLiteral("Fichier"));
        QTest::keyClick(canvas, Qt::Key_Enter); // Entrée du pavé numérique : valider
        QVERIFY(!canvas->isEditingText());
        const std::vector<uint8_t> bytes = img::encodeDocument(d);
        img::Document e(1, 1);
        std::string error;
        QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), e, error));
        QVERIFY(e.layer(e.layerCount() - 1).text && e.layer(e.layerCount() - 1).text->text == "Fichier");
    }

    // Contour des calques de forme : couleur, épaisseur et type dans la barre d'options ; la forme suivante le prend,
    // et le calque de forme actif suit les changements
    void alignShapeEdges()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(180, 130, false);
        auto* s = c->session();
        const auto live = img::liveRect(20.5, 24.25, 100.5, 60.25, {});
        const auto stored = img::livePath(live);
        const int shape = s->newShapeLayer(stored, {230, 20, 10, 255}, QStringLiteral("Rectangle"), {}, {}, true, live);
        w.tools().shape.mode = ToolState::ShapeMode::Shape;
        w.setTool(Tool::Rectangle);
        const auto check = [&] {
            auto* page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
            return page->findChild<QCheckBox*>(QStringLiteral("shapeAlignEdges"));
        };
        QVERIFY(check() && !check()->isChecked() && check()->isEnabled());
        const QImage original = s->render();
        const int before = s->history().index();
        check()->click();
        const auto& doc = s->doc();
        QVERIFY(doc.layer(shape).alignEdges);
        QCOMPARE(s->history().index(), before + 1);
        const QImage snapped = s->render();
        QVERIFY(original != snapped);
        QVERIFY(doc.layer(shape).vmask->path == stored && img::liveShape(*doc.layer(shape).vmask));
        s->undo();
        QVERIFY(!doc.layer(shape).alignEdges && s->render() == original);
        QTRY_VERIFY(!check()->isChecked());
        s->redo();
        QVERIFY(doc.layer(shape).alignEdges && s->render() == snapped);
        QVERIFY(s->rasterize(false));
        QVERIFY(!doc.layer(shape).vmask && !doc.layer(shape).shape);
        QVERIFY(s->render() == snapped);
        s->undo();
        QVERIFY(doc.layer(shape).alignEdges && doc.layer(shape).vmask->path == stored);
        w.setTool(Tool::DirectSelection);
        QVERIFY(check() && check()->isChecked() && check()->isEnabled());
        const auto bytes = img::encodeDocument(doc);
        img::Document restored;
        std::string err;
        QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), restored, err));
        QVERIFY(restored.layer(shape).alignEdges && restored.layer(shape).vmask->path == stored);
        QTemporaryDir dir;
        for (const auto& ext : {QString("psd"), QString("psb")}) {
            const QString file = dir.filePath("forme." + ext);
            QString error;
            QVERIFY2(psdfiles::write(file, doc, error, nullptr, true), qPrintable(error));
            QFile input(file);
            QVERIFY(input.open(QIODevice::ReadOnly));
            const auto psd = input.readAll();
            img::Document read;
            QVERIFY2(img::readPsd({reinterpret_cast<const uint8_t*>(psd.constData()), size_t(psd.size())}, read, err), err.c_str());
            QVERIFY(read.layer(shape).alignEdges && read.layer(shape).vmask);
            QVERIFY(std::abs((*read.layer(shape).vmask->path.controlBounds())[0] - 20.5) < 0.001);
        }
        check()->click();
        QVERIFY(!doc.layer(shape).alignEdges && s->render() == original);
        QSettings prefs(dir.filePath("tools.ini"), QSettings::IniFormat);
        saveToolSettings(prefs, w.tools());
        ToolState back;
        loadToolSettings(prefs, back);
        QVERIFY(!back.shape.alignEdges);
        w.setTool(Tool::EllipseShape);
        check()->click();
        w.tools().shape.newLayer = true;
        QTest::mousePress(c, Qt::LeftButton, {}, c->fromDoc({30, 30}).toPoint());
        QTest::mouseMove(c, c->fromDoc({90, 90}).toPoint());
        QTest::mouseRelease(c, Qt::LeftButton, {}, c->fromDoc({90, 90}).toPoint());
        QVERIFY(doc.active() != shape && doc.activeLayer()->alignEdges);
    }

    void customShapeDashes()
    {
        MainWindow w;
        w.resize(1500, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(240, 160, false);
        Session* s = canvas->session();
        img::ShapeStroke stroke;
        stroke.width = 4;
        stroke.opacity = 0.75f;
        stroke.color = {0, 0, 1};
        stroke.align = img::StrokeAlign::Center;
        stroke.cap = img::LineCap::Round;
        const int shape = s->newShapeLayer(img::rectShape(20, 20, 180, 95), {250, 96, 17, 255}, "Rectangle", stroke);
        w.setTool(Tool::Rectangle);
        auto* page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
        auto* type = page->findChild<QToolButton*>("shapeStrokeType");
        auto* more = type->menu()->findChild<QPushButton*>("strokeMoreOptions");
        auto* preset = type->menu()->findChild<QComboBox*>("strokeDash");
        QVERIFY(more && more->isEnabled() && preset);
        const auto initial = s->render();
        const auto current = [&] { return *s->doc().layer(shape).stroke; };
        for (const bool accept : {false, true}) {
            type->menu()->popup(type->mapToGlobal(QPoint(0, type->height())));
            QTRY_VERIFY(more->isVisible());
            bool seen = false;
            QTimer::singleShot(0, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                QCOMPARE(dlg->objectName(), "strokeDashDialog");
                auto* count = dlg->findChild<QSpinBox*>("dashPairs");
                QCOMPARE(count->value(), 1);
                count->setValue(3);
                dlg->findChild<QDoubleSpinBox*>("dashLength1")->setValue(3.5);
                dlg->findChild<QDoubleSpinBox*>("dashGap1")->setValue(1.75);
                dlg->findChild<QDoubleSpinBox*>("dashLength2")->setValue(0);
                dlg->findChild<QDoubleSpinBox*>("dashGap2")->setValue(2);
                dlg->findChild<QDoubleSpinBox*>("dashLength3")->setValue(1);
                dlg->findChild<QDoubleSpinBox*>("dashGap3")->setValue(2.5);
                dlg->findChild<QDoubleSpinBox*>("dashOffset")->setValue(-1.25);
                if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) dlg->grab().save(shots + "/tirets.png");
                seen = true;
                if (accept) dlg->accept();
                else dlg->reject();
            });
            more->click();
            QVERIFY(seen);
            if (!accept) {
                QVERIFY(current() == stroke);
                QCOMPARE(s->render(), initial);
            }
        }
        const std::vector<float> pattern{3.5f, 1.75f, 0, 2, 1, 2.5f};
        auto custom = stroke;
        custom.dashes = pattern;
        custom.dashOffset = -1.25f;
        QVERIFY(current() == custom);
        const QImage result = s->render();
        QVERIFY(initial != result);
        s->undo();
        QVERIFY(current() == stroke);
        s->redo();
        QVERIFY(current() == custom);
        QCOMPARE(s->render(), result);
        type->menu()->popup(type->mapToGlobal(QPoint(0, type->height())));
        QTRY_COMPARE(preset->currentIndex(), 3);
        type->menu()->findChild<QComboBox*>("strokeJoin")->setCurrentIndex(2);
        type->menu()->close();
        custom.join = img::LineJoin::Bevel;
        QVERIFY(current() == custom);
        auto* panel = w.propertiesPanel();
        QTRY_VERIFY(panel->findChild<QComboBox*>("shapeStrokeDash"));
        QTRY_COMPARE(panel->findChild<QComboBox*>("shapeStrokeDash")->currentIndex(), 3);
        QTemporaryDir dir;
        QSettings prefs(dir.filePath("tools.ini"), QSettings::IniFormat);
        saveToolSettings(prefs, w.tools());
        ToolState back;
        loadToolSettings(prefs, back);
        const auto next = ToolState::shapeStroke(back.shape);
        QVERIFY(next && next->dashes == pattern && next->cap == stroke.cap && next->join == custom.join && next->dashOffset == -1.25f);
        const auto bytes = img::encodeDocument(s->doc());
        img::Document restored;
        std::string err;
        QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), restored, err));
        QVERIFY(restored.layer(shape).stroke == custom);
        for (const auto& ext : {QString("psd"), QString("psb")}) {
            const QString file = dir.filePath("forme." + ext);
            QString error;
            QVERIFY2(psdfiles::write(file, s->doc(), error, nullptr, true), qPrintable(error));
            QFile input(file);
            QVERIFY(input.open(QIODevice::ReadOnly));
            const auto psd = input.readAll();
            img::Document read;
            QVERIFY2(img::readPsd({reinterpret_cast<const uint8_t*>(psd.constData()), size_t(psd.size())}, read, err), err.c_str());
            QVERIFY(read.layer(shape).stroke && read.layer(shape).stroke->dashes == pattern);
            QCOMPARE(read.layer(shape).stroke->dashOffset, -1.25f);
        }
        auto* dash = panel->findChild<QComboBox*>("shapeStrokeDash");
        dash->setCurrentIndex(1);
        QCOMPARE(current().dashes, img::strokeDashes(1));
        QCOMPARE(current().dashOffset, 0.f);
        s->undo();
        QVERIFY(current() == custom);
    }

    void shapeStroke()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        w.setTool(Tool::Rectangle);
        w.tools().foreground = Qt::red;
        w.tools().shape.fill = QColor(); // la couleur de premier plan
        auto* bar = w.findChild<OptionsBar*>();
        QWidget* page = bar->findChild<QStackedWidget*>()->currentWidget();
        auto* strokeButton = page->findChild<QToolButton*>(QStringLiteral("shapeStroke"));
        auto* width = page->findChild<QDoubleSpinBox*>(QStringLiteral("shapeStrokeWidth"));
        auto* type = page->findChild<QToolButton*>(QStringLiteral("shapeStrokeType"));
        QVERIFY(strokeButton && strokeButton->isEnabled() && width && width->isEnabled() && type && type->isEnabled());
        // Un contour noir de 1 px au départ (PhotoCraft #31020)
        QCOMPARE(w.tools().shape.stroke, QColor(Qt::black));
        w.tools().shape.stroke = QColor(0, 0, 255);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(20, 20));
        QTest::mouseMove(canvas, at(50, 40));
        QTest::mouseMove(canvas, at(80, 60));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(80, 60));
        QVERIFY(d.activeLayer()->shape && d.activeLayer()->stroke && d.activeLayer()->stroke->width == 1);
        // 4 px : le calque actif le prend (un état d'historique)
        width->setValue(4);
        QVERIFY(d.activeLayer()->stroke);
        QCOMPARE(d.activeLayer()->stroke->width, 4.0f);
        QCOMPARE(d.activeLayer()->stroke->align, img::StrokeAlign::Inside);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Modifier le calque de forme"));
        uint8_t px[4];
        d.composite({21, 40, 1, 1}, px, 4); // à l'intérieur du bord gauche
        QVERIFY(px[2] == 255 && px[0] == 0);
        d.composite({50, 40, 1, 1}, px, 4); // le fond rouge
        QVERIFY(px[0] == 255 && px[2] == 0);
        d.composite({18, 40, 1, 1}, px, 4); // dehors : le blanc
        QVERIFY(px[0] == 255 && px[1] == 255);
        // Options de contour : Extérieur
        type->menu()->popup(type->mapToGlobal(QPoint(0, type->height())));
        QComboBox* align = nullptr;
        QTRY_VERIFY((align = type->menu()->findChild<QComboBox*>(QStringLiteral("strokeAlign"))) && align->isVisible());
        align->setCurrentIndex(2);
        type->menu()->close();
        QCOMPARE(d.activeLayer()->stroke->align, img::StrokeAlign::Outside);
        d.composite({18, 40, 1, 1}, px, 4);
        QVERIFY(px[2] == 255 && px[0] == 0);
        // « Aucune couleur » : plus de contour
        QAction* none = strokeButton->menu()->actions().at(0);
        QCOMPARE(none->text(), QStringLiteral("Aucune couleur"));
        none->trigger();
        QVERIFY(!d.activeLayer()->stroke);
        // La forme suivante prend le contour réglé
        w.tools().shape.stroke = QColor(0, 255, 0);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(120, 120));
        QTest::mouseMove(canvas, at(140, 140));
        QTest::mouseMove(canvas, at(160, 160));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(160, 160));
        QVERIFY(d.activeLayer()->stroke && d.activeLayer()->stroke->color[1] == 1.0f);
        // Choisir le premier rectangle (sans contour) : la barre le montre ; puis revenir au second
        s->setActiveLayer(d.layerCount() - 2);
        QVERIFY(!w.tools().shape.stroke.isValid());
        s->setActiveLayer(d.layerCount() - 1);
        QCOMPARE(w.tools().shape.stroke, QColor(0, 255, 0));
        QCOMPARE(w.tools().shape.strokeWidth, 4.0);
        // L et H : la taille du rectangle (40 × 40) ; avec le lien, L à 80 donne 80 × 80 depuis le coin haut gauche
        auto* wField = page->findChild<QDoubleSpinBox*>(QStringLiteral("shapeWidth"));
        auto* hField = page->findChild<QDoubleSpinBox*>(QStringLiteral("shapeHeight"));
        QVERIFY(wField->isEnabled() && hField->isEnabled());
        QCOMPARE(wField->value(), 40.0);
        QCOMPARE(hField->value(), 40.0);
        page->findChild<QToolButton*>(QStringLiteral("shapeKeepRatio"))->setChecked(true);
        wField->setValue(80);
        auto cb = d.activeLayer()->vmask->path.controlBounds();
        QVERIFY(cb && std::abs((*cb)[0] - 120) < 0.01 && std::abs((*cb)[2] - 200) < 0.01 && std::abs((*cb)[3] - 200) < 0.01);
        QCOMPARE(hField->value(), 80.0);
        // Rectangle dynamique : L et H changent sa taille, un état « Modifier la forme » (PhotoCraft)
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Modifier la forme"));
        s->undo();
        // L'aperçu d'une transformation montre le contour vert
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(canvas->isTransforming());
        const QImage preview = s->floatingImage();
        bool green = false;
        for (int y = 0; y < preview.height() && !green; ++y)
            for (int x = 0; x < preview.width() && !green; ++x) green = preview.pixelColor(x, y) == QColor(0, 255, 0);
        QVERIFY(green);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isTransforming());
        if (qEnvironmentVariableIsSet("IMAGINE_CAPTURES")) {
            type->menu()->popup(type->mapToGlobal(QPoint(0, type->height())));
            QTest::qWait(50);
            type->menu()->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/options-contour.png"));
            type->menu()->close();
            bar->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/barre-forme.png"));
        }
    }

    void shapeTools()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}, bool atPress = true) {
            QTest::mousePress(canvas, Qt::LeftButton, atPress ? mods : Qt::KeyboardModifiers(), at(a.x(), a.y()));
            for (int i = 1; i <= 6; ++i) {
                const QPointF p = a + (b - a) * i / 6;
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton,
                                 mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(b.x(), b.y()));
        };
        // U donne le Rectangle ; Maj + U passe par l'Ellipse, le Triangle, le Polygone, le Trait
        QTest::keyClick(&w, Qt::Key_U);
        QCOMPARE(w.tools().tool, Tool::Rectangle);
        QTest::keyClick(&w, Qt::Key_U, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::EllipseShape);
        // Mode Forme : un calque de forme rouge « Rectangle 1 », de 20,20 à 80,60
        w.setTool(Tool::Rectangle);
        w.tools().foreground = Qt::red;
        w.tools().shape.fill = QColor(); // la couleur de premier plan
        w.tools().shape.strokeWidth = 0; // le contour de départ élargirait la boîte de transformation
        const int before = d.layerCount();
        drag({20, 20}, {80, 60});
        QCOMPARE(d.layerCount(), before + 1);
        const img::Layer& shape = *d.activeLayer();
        QVERIFY(shape.shape && shape.fill && shape.vmask);
        QCOMPARE(QString::fromStdString(shape.name), QStringLiteral("Rectangle 1"));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Nouveau calque de forme"));
        uint8_t px[4];
        d.composite({50, 40, 1, 1}, px, 4);
        QVERIFY(px[0] == 255 && px[1] == 0 && px[3] == 255);
        d.composite({10, 10, 1, 1}, px, 4);
        QVERIFY(px[0] == 255 && px[1] == 255); // fond blanc
        // La forme est le tracé choisi, en dernière ligne du panneau Tracés
        QCOMPARE(s->activePath(), Session::kLayerPath);
        auto* paths = qobject_cast<PathsPanel*>(w.panel(QStringLiteral("paths")));
        QCOMPARE(paths->list()->count(), 1);
        QCOMPARE(paths->list()->item(0)->text(), QStringLiteral("Rectangle 1 Tracé de forme"));
        // Le Fond de la barre d'options change le calque de forme actif
        s->setShapeColor(d.active(), {0, 0, 255, 255});
        d.composite({50, 40, 1, 1}, px, 4);
        QVERIFY(px[2] == 255 && px[0] == 0);
        // Sélection directe : un coin tiré change la forme, après la question sur la forme dynamique (Oui)
        w.setTool(Tool::DirectSelection);
        QTimer::singleShot(0, [] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box && box->objectName() == QStringLiteral("liveShapePrompt"));
            box->button(QMessageBox::Yes)->click();
        });
        drag({80, 60}, {100, 90});
        QVERIFY(!img::liveShape(*d.activeLayer()->vmask));
        d.composite({95, 85, 1, 1}, px, 4);
        QVERIFY(px[2] > 200 && px[0] < 50);
        // Un deuxième rectangle : un nouveau calque « Rectangle 2 »
        w.setTool(Tool::Rectangle);
        drag({120, 120}, {150, 150});
        QCOMPARE(QString::fromStdString(d.activeLayer()->name), QStringLiteral("Rectangle 2"));
        // Opération Combiner : la forme s'ajoute au calque de forme actif
        w.tools().shape.newLayer = false;
        w.tools().pathOp = img::PathOp::Combine;
        drag({160, 20}, {190, 50});
        QCOMPARE(QString::fromStdString(d.activeLayer()->name), QStringLiteral("Rectangle 2"));
        QCOMPARE(d.activeLayer()->vmask->path.subpaths.size(), size_t(2));
        w.tools().shape.newLayer = true;
        // Comme Photoshop : Maj, Alt, Maj + Alt tenus au début du glisser ajoutent la forme au calque de forme choisi
        // (Combiner, Soustraire, Intersection), en un état d'historique
        {
            const int layers = d.layerCount();
            const size_t parts = d.activeLayer()->vmask->path.subpaths.size();
            const int states = s->history().count();
            drag({165, 85}, {180, 100}, Qt::ShiftModifier); // hors des poignées du composant qui précède (PhotoCraft #34018)
            QCOMPARE(d.layerCount(), layers);
            QCOMPARE(d.activeLayer()->vmask->path.subpaths.size(), parts + 1);
            QCOMPARE(d.activeLayer()->vmask->path.subpaths.back().op, img::PathOp::Combine);
            QCOMPARE(s->history().count(), states + 1);
            drag({125, 125}, {135, 135}, Qt::AltModifier);
            QCOMPARE(d.activeLayer()->vmask->path.subpaths.back().op, img::PathOp::Subtract);
            d.composite({130, 130, 1, 1}, px, 4); // le trou laissé dans Rectangle 2
            QVERIFY(px[0] == 255 && px[1] == 255 && px[2] == 255);
            drag({145, 155}, {175, 175}, Qt::ShiftModifier | Qt::AltModifier);
            QCOMPARE(d.activeLayer()->vmask->path.subpaths.back().op, img::PathOp::Intersect);
            QCOMPARE(d.layerCount(), layers);
            for (int k = 0; k < 3; ++k) s->undo();
            QCOMPARE(d.activeLayer()->vmask->path.subpaths.size(), parts);
        }
        // Maj après le début du glisser : un carré, sur un nouveau calque ; Alt : depuis le centre
        w.setTool(Tool::EllipseShape);
        drag({100, 100}, {130, 110}, Qt::ShiftModifier, false);
        const auto cb = d.activeLayer()->vmask->path.controlBounds();
        QVERIFY(cb && std::abs(((*cb)[2] - (*cb)[0]) - ((*cb)[3] - (*cb)[1])) < 0.5 && std::abs((*cb)[2] - (*cb)[0] - 10) < 0.5); // le petit côté (PhotoCraft #13222)
        QCOMPARE(QString::fromStdString(d.activeLayer()->name), QStringLiteral("Ellipse 1"));
        s->setActiveLayer(0); // hors des poignées de l'ellipse précédente
        drag({100, 100}, {110, 110}, Qt::AltModifier, false);
        const auto cc = d.activeLayer()->vmask->path.controlBounds();
        QVERIFY(cc && std::abs((*cc)[0] - 90) < 0.5 && std::abs((*cc)[2] - 110) < 0.5);
        // Roue dentée du Rectangle : contraintes et valeurs de PhotoCraft (#13343), en dixièmes
        {
            for (CanvasWidget* view : w.findChildren<CanvasWidget*>()) { // sans magnétisme aux formes voisines
                auto extras = view->extras();
                extras.snap = false;
                view->setExtras(extras);
            }
            w.setTool(Tool::Rectangle);
            w.tools().shape.radii = {};
            auto& set = w.tools().shape;
            const auto drawn = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}) {
                drag(a, b, mods, false);
                const auto r = *d.activeLayer()->vmask->path.controlBounds();
                s->undo();
                return QRectF(QPointF(r[0], r[1]), QPointF(r[2], r[3]));
            };
            w.findChild<QAbstractButton*>(QStringLiteral("rectSquare"))->click();
            QCOMPARE(set.constraint, ToolState::ShapeSettings::Square);
            QCOMPARE(drawn({40, 30}, {60, 40}), QRectF(40, 30, 10, 10));
            QCOMPARE(drawn({40, 30}, {20, 25}), QRectF(35, 25, 5, 5));
            QCOMPARE(drawn({40, 30}, {60, 40}, Qt::ShiftModifier), QRectF(40, 30, 20, 10)); // Maj l'enlève
            w.findChild<QAbstractButton*>(QStringLiteral("rectFixed"))->click();
            QCOMPARE(drawn({40, 30}, {60, 40}), QRectF(40, 30, 20, 10)); // champs vides : sans effet
            w.findChild<QDoubleSpinBox*>(QStringLiteral("rectFixedWidth"))->setValue(12);
            w.findChild<QDoubleSpinBox*>(QStringLiteral("rectFixedHeight"))->setValue(6);
            QCOMPARE(drawn({60, 40}, {40, 30}), QRectF(40, 30, 12, 6));
            w.findChild<QAbstractButton*>(QStringLiteral("rectRatio"))->click();
            w.findChild<QDoubleSpinBox*>(QStringLiteral("rectRatioWidth"))->setValue(2);
            QCOMPARE(drawn({40, 30}, {60, 50}), QRectF(40, 30, 20, 10));
            QCOMPARE(drawn({40, 30}, {20, 10}), QRectF(20, 20, 20, 10));
            w.findChild<QAbstractButton*>(QStringLiteral("rectUnconstrained"))->click();
            w.findChild<QCheckBox*>(QStringLiteral("rectFromCenter"))->setChecked(true);
            QCOMPARE(drawn({40, 30}, {50, 35}), QRectF(30, 25, 20, 10));
            QCOMPARE(drawn({40, 30}, {50, 35}, Qt::AltModifier), QRectF(40, 30, 10, 5));
            set.constraint = ToolState::ShapeSettings::Square;
            QCOMPARE(drawn({40, 30}, {50, 35}), QRectF(35, 25, 10, 10));
            // Les autres outils n'en tiennent pas compte ; Maj donne un triangle équilatéral (#13350)
            w.setTool(Tool::Triangle);
            QCOMPARE(drawn({40, 30}, {60, 40}), QRectF(40, 30, 20, 10));
            const QRectF tri = drawn({40, 30}, {60, 50}, Qt::ShiftModifier);
            QVERIFY(std::abs(tri.width() - 10 * std::sqrt(3.0)) < 1e-6 && std::abs(tri.height() - 15) < 1e-6 && tri.top() == 30);
            set.constraint = ToolState::ShapeSettings::Unconstrained;
            set.fromCenter = false;
        }
        // Étoile : cinq branches, dix sommets, « Étoile 1 »
        w.setTool(Tool::Star);
        drag({100, 20}, {160, 80});
        QCOMPARE(QString::fromStdString(d.activeLayer()->name), QStringLiteral("Étoile 1"));
        QCOMPARE(d.activeLayer()->vmask->path.subpaths[0].knots.size(), size_t(10));
        // Maj ou Alt au début du glisser ajoutent la forme au calque : l'état porte le nom de l'outil Triangle ou Polygone (#25225)
        for (const auto& [tool, name] : {std::pair{Tool::Rectangle, QStringLiteral("Outil Rectangle")}, std::pair{Tool::Triangle, QStringLiteral("Outil Triangle")}, std::pair{Tool::Polygon, QStringLiteral("Outil Polygone")}}) {
            w.setTool(tool);
            const size_t parts = d.activeLayer()->vmask->path.subpaths.size();
            drag({110, 30}, {140, 60}, Qt::ShiftModifier);
            QVERIFY(d.activeLayer()->vmask->path.subpaths.size() > parts);
            QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), name);
            s->undo();
        }
        w.setTool(Tool::Star);
        // Forme personnalisée : la forme choisie dans le panneau Formes, posée dans le cadre du glisser
        {
            auto* picker = w.panel(QStringLiteral("shapes"))->findChild<ShapePicker*>();
            QVERIFY(picker);
            // Une forme à trou s'ajoute à un calque de forme en un seul composant (PhotoCraft PathOp::Join)
            {
                const ShapeLibrary& lib = ShapeLibrary::instance();
                const auto pick = [&](const QString& name) {
                    for (size_t g = 0; g < lib.groups().size(); ++g)
                        for (size_t i = 0; i < lib.groups()[g].items.size(); ++i)
                            if (QString::fromStdString(lib.groups()[g].items[i].name) == name) {
                                picker->choose(int(g), int(i));
                                return true;
                            }
                    return false;
                };
                const int start = s->history().index();
                s->setActiveLayer(0);
                w.setTool(Tool::Rectangle);
                w.tools().shape.fill = QColor(0, 0, 255);
                drag({10, 100}, {110, 190}, {}, false);
                QVERIFY(pick(QStringLiteral("Anneau")));
                const int count = d.layerCount();
                drag({60, 140}, {90, 170}, Qt::AltModifier);
                const auto& subs = d.activeLayer()->vmask->path.subpaths;
                QCOMPARE(d.layerCount(), count);
                QCOMPARE(subs.size(), size_t(3));
                QVERIFY(subs[1].op == img::PathOp::Subtract && subs[2].op == img::PathOp::Join);
                d.composite({60, 140, 1, 1}, px, 4); // le centre de l'anneau reste plein
                QVERIFY(px[2] == 255 && px[0] == 0);
                d.composite({60, 114, 1, 1}, px, 4);
                QVERIFY(px[0] == 255);
                // La Sélection de tracé prend, copie et supprime l'anneau entier
                w.setTool(Tool::PathSelection);
                QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({60, 114}).toPoint());
                size_t knots = subs[1].knots.size() + subs[2].knots.size();
                QCOMPARE(canvas->pathSelection().size(), knots);
                QTest::keyClick(canvas, Qt::Key_Delete);
                QCOMPARE(d.activeLayer()->vmask->path.subpaths.size(), size_t(1));
                s->undo();
                // Un trait à pointes coupe le calque d'un bloc
                w.setTool(Tool::Line);
                auto& set = w.tools().shape;
                const auto keep = set;
                set.weight = 4;
                set.arrowStart = set.arrowEnd = true; // des têtes qui se chevauchent : plusieurs contours
                set.arrowWidth = 16;
                set.arrowLength = 40;
                set.arrowConcavity = -50;
                const int shape = d.active();
                s->setActiveLayer(0); // le cadre n'entoure plus l'anneau seul, dont une poignée est sous le geste (PhotoCraft #34018)
                s->setActiveLayer(shape);
                drag({60, 180}, {100, 180}, Qt::ShiftModifier | Qt::AltModifier);
                const auto& cut = d.activeLayer()->vmask->path;
                QCOMPARE(cut.components().size(), size_t(3));
                QVERIFY(cut.subpaths[3].op == img::PathOp::Intersect && cut.subpaths[4].op == img::PathOp::Join);
                d.composite({80, 180, 1, 1}, px, 4);
                QVERIFY(px[2] == 255 && px[0] == 0);
                d.composite({62, 173, 1, 1}, px, 4);
                QVERIFY(px[0] == 255);
                s->undo();
                set = keep;
                // Le croissant, d'un seul contour, s'ajoute comme les autres (PhotoCraft #33431)
                QVERIFY(pick(QStringLiteral("Croissant de lune")));
                drag({60, 140}, {90, 170}, Qt::AltModifier);
                QCOMPARE(d.activeLayer()->vmask->path.subpaths.size(), size_t(4));
                w.tools().shape.fill = QColor();
                while (s->history().index() > start) s->undo();
            }
            picker->choose(1, 0); // Flèches › Flèche droite
            QCOMPARE(w.tools().tool, Tool::CustomShape);
            drag({20, 100}, {120, 140});
            QCOMPARE(QString::fromStdString(d.activeLayer()->name), QStringLiteral("Flèche droite 1"));
            const auto fb = d.activeLayer()->vmask->path.controlBounds();
            QVERIFY(fb && std::abs((*fb)[0] - 20) < 0.5 && std::abs((*fb)[2] - 120) < 0.5 && std::abs((*fb)[3] - 140) < 0.5);
            // Créer une forme personnalisée d'après la forme du calque actif : elle rejoint « Mes formes »
            const size_t groups = ShapeLibrary::instance().groups().size();
            QTimer::singleShot(0, [] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
            });
            w.command(QStringLiteral("edit.defineCustomShape"))->trigger();
            QVERIFY(ShapeLibrary::instance().groups().size() >= groups);
            QCOMPARE(QString::fromStdString(ShapeLibrary::instance().groups().back().name), QStringLiteral("Mes formes"));
            // Grisée pour un calque de forme avec un outil de peinture ; un nom vide est refusé, la boîte reste ;
            // les espaces restent et le nom est coupé à 240 caractères
            s->setActivePath(-1);
            auto* define = w.command(QStringLiteral("edit.defineCustomShape"));
            QVERIFY(define->isEnabled());
            w.setTool(Tool::Brush);
            QVERIFY(!define->isEnabled());
            w.setTool(Tool::CustomShape);
            QVERIFY(define->isEnabled());
            const size_t mine = ShapeLibrary::instance().groups().back().items.size();
            int alerts = 0;
            QTimer answer;
            connect(&answer, &QTimer::timeout, this, [&] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    ++alerts;
                    box->accept();
                } else if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    dlg->findChild<QLineEdit*>(QStringLiteral("shapeName"))->setText(alerts ? QStringLiteral(" ") + QString(300, QLatin1Char('a')) : QStringLiteral("  "));
                    dlg->accept();
                }
            });
            answer.start(20);
            define->trigger();
            answer.stop();
            QCOMPARE(alerts, 1);
            QCOMPARE(ShapeLibrary::instance().groups().back().items.size(), mine + 1);
            QCOMPARE(QString::fromStdString(ShapeLibrary::instance().groups().back().items.back().name), QStringLiteral(" ") + QString(239, QLatin1Char('a')));
            // Un tracé enregistré choisi : lui et la forme du calque actif ; sur un calque sans tracé, lui seul (PhotoCraft
            // #14284)
            {
                const auto defined = [&] {
                    QTimer::singleShot(0, [] {
                        if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
                    });
                    define->trigger();
                    return ShapeLibrary::instance().groups().back().items.back().path;
                };
                const auto bounds = [](const img::Path& p) { return *p.controlBounds(); };
                const int shapeLayer = d.active();
                const auto own = bounds(d.activeLayer()->vmask->path);
                auto paths = s->paths();
                d.paths = {{"Premier", img::rectShape(150, 5, 20, 10), false}, {"Second", img::rectShape(5, 150, 10, 20), false}};
                s->setActivePath(0);
                const auto both = defined();
                QVERIFY(both.subpaths.size() > 1);
                const auto b = bounds(both);
                QVERIFY(std::abs(b[0] - own[0]) < 0.01 && std::abs(b[1] - 5) < 0.01 && std::abs(b[2] - 170) < 0.01 && std::abs(b[3] - own[3]) < 0.01);
                s->setActiveLayer(0);
                s->setActivePath(0);
                QCOMPARE(bounds(defined()), (std::array<double, 4>{150, 5, 170, 15}));
                d.paths = paths;
                s->setActiveLayer(shapeLayer);
                s->setActivePath(-1);
            }
        }
        // Mode Tracé : un tracé de travail, pas de calque
        const int layers = d.layerCount();
        s->setActiveLayer(0);
        QCOMPARE(s->activePath(), -1);
        w.tools().shape.mode = ToolState::ShapeMode::Path;
        w.setTool(Tool::Polygon);
        drag({20, 120}, {80, 180});
        QCOMPARE(d.layerCount(), layers);
        QVERIFY(s->paths().size() == 1 && s->paths()[0].work && s->paths()[0].path.subpaths[0].knots.size() == 5);
        // Mode Pixels : la forme peinte sur le calque actif, en couleur de premier plan
        w.tools().shape.mode = ToolState::ShapeMode::Pixels;
        w.tools().foreground = Qt::green;
        w.setTool(Tool::Line);
        w.tools().shape.weight = 6;
        drag({10, 190}, {190, 190});
        QVERIFY(d.layer(0).pixels.pixel(100, 190).g == 255 && d.layer(0).pixels.pixel(100, 190).r == 0);
        QVERIFY(d.layer(0).pixels.pixel(100, 180).r == 255); // hors du trait : blanc
        w.tools().shape.mode = ToolState::ShapeMode::Shape;
        // Transformation manuelle d'un calque de forme : son tracé se transforme (×2 depuis le coin haut gauche)
        s->setActiveLayer(layers - 1);
        s->setActivePath(-1); // choisi, le tracé de travail passerait devant (PhotoCraft #29673)
        {
            const auto b0 = d.activeLayer()->vmask->path.controlBounds();
            QVERIFY(w.command(QStringLiteral("edit.freeTransform"))->isEnabled());
            w.command(QStringLiteral("edit.freeTransform"))->trigger();
            QVERIFY(canvas->isTransforming());
            drag({(*b0)[2], (*b0)[3]}, {(*b0)[2] + 20, (*b0)[3] + 20});
            QTest::keyClick(canvas, Qt::Key_Return);
            QVERIFY(!canvas->isTransforming());
            const auto b1 = d.activeLayer()->vmask->path.controlBounds();
            // Coin tiré : agrandie depuis le coin opposé (proportions gardées, comme dans Photoshop)
            QVERIFY(d.activeLayer()->shape && (*b1)[2] > (*b0)[2] + 10 && std::abs((*b1)[0] - (*b0)[0]) < 1);
            // Symétrie du calque : le tracé suit
            w.command(QStringLiteral("edit.transform.flipHorizontal"))->trigger();
            QVERIFY(d.activeLayer()->shape);
        }
        // Pixellisation de la forme : un calque de pixels
        QVERIFY(d.activeLayer()->shape);
        QVERIFY(s->rasterizePart(Session::RasterizePart::Shape));
        QVERIFY(!d.activeLayer()->shape && !d.activeLayer()->vmask && !d.activeLayer()->fill);
        // Masque vectoriel d'un calque ordinaire d'après le tracé choisi, puis en masque de fusion
        s->setActiveLayer(0);
        s->setActivePath(0);
        QVERIFY(s->addVectorMask(2));
        QVERIFY(d.layer(0).vmask && !d.layer(0).shape);
        d.composite({10, 10, 1, 1}, px, 4);
        QCOMPARE(int(px[3]), 0); // hors du polygone : transparent
        QVERIFY(s->rasterizePart(Session::RasterizePart::VectorMask));
        QVERIFY(!d.layer(0).vmask && d.layer(0).mask && d.layer(0).mask->value(10, 10) == 0 && d.layer(0).mask->value(50, 150) == 255);
        s->undo();
        QVERIFY(d.layer(0).vmask);
    }

    // Correction de perspective : les côtés restent sur leurs lignes de fuite, sauf le déplacement
    // libre au clavier. Le magnétisme du milieu se mesure dans la vue (#11801, #18081).
    void perspectiveCropHandles()
    {
        MainWindow w;
        w.resize(1440, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 400);
        w.setTool(Tool::PerspectiveCrop);
        canvas->zoomTo(1, QPointF(canvas->rect().center()));
        const auto at = [&](QPointF p) { return canvas->viewRotation().map(canvas->fromDoc(p)).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(a));
            const QPointF pos = at(b);
            QMouseEvent move(QEvent::MouseMove, pos, canvas->mapToGlobal(pos), Qt::NoButton, Qt::LeftButton, mods);
            QApplication::sendEvent(canvas, &move);
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, pos.toPoint());
        };
        const auto quad = [&] { return canvas->perspectiveQuad().value_or(img::Quad{}); };
        const auto box = [&] {
            canvas->cancelCrop();
            drag({100, 100}, {300, 200});
            QVERIFY(canvas->perspectiveQuad());
        };
        ViewExtras settings = canvas->extras();
        settings.snap = settings.snapBounds = true;
        canvas->setExtras(settings);
        box();
        drag({200, 200}, {210, 180});
        QCOMPARE(quad(), (img::Quad{{{100, 100}, {300, 100}, {300, 180}, {100, 180}}}));
        QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
        QCOMPARE(quad(), (img::Quad{{{100, 100}, {300, 100}, {310, 180}, {110, 180}}}));
        box();
        drag({200, 200}, {200, 180}, Qt::ShiftModifier);
        QCOMPARE(quad(), (img::Quad{{{120, 100}, {280, 100}, {280, 180}, {120, 180}}}));
        box();
        drag({200, 200}, {200, 180}, Qt::AltModifier);
        QCOMPARE(quad(), (img::Quad{{{100, 120}, {300, 120}, {300, 180}, {100, 180}}}));
        box();
        drag({100, 100}, {75, 90}, Qt::AltModifier);
        QCOMPARE(quad(), (img::Quad{{{75, 90}, {300, 90}, {300, 200}, {75, 200}}}));
        drag({75, 90}, {59, 83}, Qt::ShiftModifier);
        QCOMPARE(quad()[0], (img::P2{59, 90}));
        box();
        QTest::mouseDClick(canvas, Qt::LeftButton, {}, at({300, 150}));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at({300, 150}));
        QVERIFY(canvas->perspectiveQuad());
        drag({300, 150}, {393, 150});
        QCOMPARE(quad(), (img::Quad{{{100, 100}, {400, 100}, {400, 200}, {100, 200}}}));
        box();
        drag({300, 150}, {393, 150}, Qt::ControlModifier);
        QCOMPARE(quad()[1][0], 393.);
        settings.snapBounds = false;
        canvas->setExtras(settings);
        box();
        drag({300, 150}, {393, 150});
        QCOMPARE(quad()[1][0], 393.);
        settings.snapBounds = true;
        canvas->setExtras(settings);
        // Le milieu du côté du bas doit rejoindre y = 300 le long de la diagonale.
        canvas->cancelCrop();
        for (auto v : {QPointF(50, 50), QPointF(150, 50), QPointF(350, 250), QPointF(250, 250)})
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at(v));
        drag({300, 250}, {343, 293});
        QCOMPARE(quad(), (img::Quad{{{50, 50}, {150, 50}, {400, 300}, {300, 300}}}));
        box();
        // Une rotation autour du centre, sans créer un autre cadre.
        drag({370, 150}, {200, 280});
        const img::Quad turned = quad();
        QVERIFY(std::abs(turned[0][0] - 250) < 1e-6 && std::abs(turned[0][1] - 50) < 1e-6);
        QVERIFY(std::abs(turned[2][0] - 150) < 1e-6 && std::abs(turned[2][1] - 250) < 1e-6);
        box();
        QTest::keyClick(canvas, Qt::Key_PageDown);
        QTest::keyClick(canvas, Qt::Key_Down);
        QCOMPARE(quad()[0], (img::P2{100, 101}));
        QCOMPARE(quad()[1], (img::P2{300, 100}));
        QTest::keyClick(canvas, Qt::Key_PageUp);
        QTest::keyClick(canvas, Qt::Key_Left);
        QCOMPARE(quad()[0], (img::P2{99, 101}));
        QCOMPARE(quad()[2], (img::P2{299, 200}));
        // À 200 %, sept pixels du document sont hors de portée, quatre sont à la limite.
        canvas->zoomTo(2, at({200, 150}));
        box();
        drag({300, 150}, {393, 150});
        QCOMPARE(quad()[1][0], 393.);
        drag({393, 150}, {396, 150});
        QCOMPARE(quad()[1][0], 400.);
        const auto before = quad();
        QTest::mousePress(canvas, Qt::LeftButton, {}, at({250, 100}));
        QTest::mouseMove(canvas, at({250, 120}));
        QVERIFY(quad() != before);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at({250, 120}));
        QCOMPARE(quad(), before);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->perspectiveQuad());
    }

    void perspectiveCrop()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 100, 200}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 200, 200));
        s->commit(QStringLiteral("Pinceau"));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(a.x(), a.y()));
            for (int i = 1; i <= 4; ++i) {
                const QPointF p = a + (b - a) * i / 4;
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton,
                                 Qt::LeftButton, {});
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(b.x(), b.y()));
        };
        // C donne le Recadrage, Maj + C la Correction de perspective
        QTest::keyClick(&w, Qt::Key_C);
        QTest::keyClick(&w, Qt::Key_C, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::PerspectiveCrop);
        auto* width = w.findChild<QLineEdit*>(QStringLiteral("perspectiveWidth"));
        QVERIFY(width && width->isVisible());
        // Un cadre tracé, puis son coin bas droit tiré : un trapèze
        drag({40, 40}, {160, 160});
        QVERIFY(canvas->perspectiveQuad().has_value());
        drag({160, 160}, {180, 180});
        const img::Quad q = *canvas->perspectiveQuad();
        QVERIFY(std::abs(q[2][0] - 180) < 1 && std::abs(q[0][0] - 40) < 1);
        // Taille imposée par la barre d'options ; Entrée applique
        const auto fill = [](QLineEdit* field, const QString& text) {
            field->selectAll();
            QTest::keyClicks(field, text);
            QTest::keyClick(field, Qt::Key_Return);
        };
        fill(width, QStringLiteral("80"));
        fill(w.findChild<QLineEdit*>(QStringLiteral("perspectiveHeight")), QStringLiteral("50"));
        QCOMPARE(canvas->perspectiveSize(), QSize(80, 50));
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(d.width(), 80);
        QCOMPARE(d.height(), 50);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Correction de perspective par recadrage"));
        QVERIFY(!canvas->perspectiveQuad());
        s->undo();
        QCOMPARE(d.width(), 200);
        // Effacer vide les champs ; Image de premier plan y met la taille du document
        w.findChild<QPushButton*>(QStringLiteral("perspectiveClear"))->click();
        QCOMPARE(w.tools().perspective.width.value, 0.);
        w.findChild<QPushButton*>(QStringLiteral("perspectiveFront"))->click();
        QCOMPARE(w.tools().perspective.width.value, 200.);
        QCOMPARE(w.tools().perspective.height.value, 200.);
        w.findChild<QPushButton*>(QStringLiteral("perspectiveClear"))->click();
        // Quatre clics posent les coins ; vides, L et H viennent du quadrilatère (ici un rectangle de 100 × 60)
        for (const QPointF c : {QPointF(50, 50), QPointF(150, 50), QPointF(150, 110), QPointF(50, 110)}) QTest::mouseClick(canvas, Qt::LeftButton, {}, at(c.x(), c.y()));
        QVERIFY(canvas->perspectiveQuad().has_value());
        QCOMPARE(canvas->perspectiveSize(), QSize(100, 60));
        // Échap abandonne
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->perspectiveQuad());
        QCOMPARE(d.width(), 200);
        // Un clic sur un autre outil demande d'abord « Recadrer l'image ? »
        const auto quad = [&](std::array<QPointF, 4> corners) {
            for (const QPointF c : corners) QTest::mouseClick(canvas, Qt::LeftButton, {}, at(c.x(), c.y()));
        };
        const auto answer = [](const QString& name, const QString& button) {
            QTimer::singleShot(0, [name, button] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box && box->objectName() == name);
                for (QAbstractButton* b : box->buttons())
                    if (button.isEmpty() ? box->standardButton(b) == QMessageBox::Cancel : b->text() == button) return b->click();
                box->reject();
                QFAIL("bouton absent");
            });
        };
        auto* toolBox = w.findChild<ToolBox*>();
        QVERIFY(toolBox);
        const std::array<QPointF, 4> rect{QPointF(50, 50), QPointF(150, 50), QPointF(150, 110), QPointF(50, 110)};
        quad(rect);
        // Recadrer, Annuler, Ne pas recadrer, dans cet ordre quel que soit le bureau ; Recadrer par défaut (PhotoCraft
        // #14965, #21052)
        QStringList row;
        bool cropByDefault = false, cancelOnEscape = false;
        QTimer::singleShot(0, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box && box->objectName() == QStringLiteral("perspectiveCropBox"));
            QMap<int, QString> byX; // le bouton standard se nomme par son rôle : son texte dépend de la langue de Qt
            for (QAbstractButton* b : box->buttons())
                byX.insert(b->mapTo(box, QPoint(0, 0)).x(), box->standardButton(b) == QMessageBox::Cancel ? QStringLiteral("Annuler") : b->text().remove(QLatin1Char('&')));
            row = byX.values();
            cropByDefault = box->defaultButton() && box->defaultButton()->text().remove(QLatin1Char('&')) == QStringLiteral("Recadrer");
            cancelOnEscape = box->escapeButton() == box->button(QMessageBox::Cancel);
            box->button(QMessageBox::Cancel)->click();
        });
        emit toolBox->toolClicked(Tool::Brush);
        QCOMPARE(row, (QStringList{QStringLiteral("Recadrer"), QStringLiteral("Annuler"), QStringLiteral("Ne pas recadrer")}));
        QVERIFY(cropByDefault && cancelOnEscape);
        QVERIFY(canvas->perspectiveQuad());
        QCOMPARE(w.tools().tool, Tool::PerspectiveCrop);
        answer(QStringLiteral("perspectiveCropBox"), {});
        emit toolBox->toolClicked(Tool::Brush);
        QVERIFY(canvas->perspectiveQuad());
        QCOMPARE(w.tools().tool, Tool::PerspectiveCrop);
        answer(QStringLiteral("perspectiveCropBox"), QStringLiteral("Ne pas recadrer"));
        emit toolBox->toolClicked(Tool::Brush);
        QVERIFY(!canvas->perspectiveQuad());
        QCOMPARE(w.tools().tool, Tool::Brush);
        QCOMPARE(d.width(), 200);
        w.setTool(Tool::PerspectiveCrop);
        quad(rect);
        answer(QStringLiteral("perspectiveCropBox"), QStringLiteral("Recadrer"));
        emit toolBox->toolClicked(Tool::Brush);
        QCOMPARE(w.tools().tool, Tool::Brush);
        QCOMPARE(d.width(), 100);
        s->undo();
        // Côtés croisés : l'alerte ; Annuler garde le quadrilatère, Ne pas recadrer l'abandonne
        w.setTool(Tool::PerspectiveCrop);
        quad({QPointF(50, 50), QPointF(150, 110), QPointF(150, 50), QPointF(50, 110)});
        QVERIFY(canvas->perspectiveQuad());
        answer(QStringLiteral("perspectiveInvalidBox"), {});
        canvas->commitCrop();
        QVERIFY(canvas->perspectiveQuad());
        answer(QStringLiteral("perspectiveInvalidBox"), QStringLiteral("Ne pas recadrer"));
        canvas->commitCrop();
        QVERIFY(!canvas->perspectiveQuad());
        QCOMPARE(d.width(), 200);
    }

    void mixerLoadPreview()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(120, 80, true);
        QTRY_VERIFY(canvas->width() > 120);
        auto* session = canvas->session();
        auto& pixels = session->doc().layer(0).pixels;
        pixels.fillRect({0, 0, 60, 80}, {0, 0, 255, 255});
        pixels.fillRect({60, 0, 60, 80}, {255, 0, 0, 255});
        session->notifyPixels(session->docRect());
        session->commit(QStringLiteral("Remplir"));
        w.setTool(Tool::MixerBrush);
        auto* bar = w.findChild<OptionsBar*>();
        auto* load = w.findChild<QToolButton*>(QStringLiteral("mixerLoad"));
        auto* solid = w.findChild<QAction*>(QStringLiteral("mixerSolidOnly"));
        QVERIFY(bar && load && load->menu() && solid && solid->isEnabled() && solid->isCheckable() && !solid->isChecked());
        w.tools().mixerBrush.size = 32;
        w.tools().mixerBrush.hardness = 1;
        w.tools().foreground = QColor(80, 160, 40);
        const auto swatch = [&] { return load->icon().pixmap(QSize(64, 64)).toImage(); };
        const auto sample = [&] { QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, canvas->fromDoc({61, 40}).toPoint()); };
        sample();
        QCOMPARE(swatch().pixelColor(16, 32), QColor(Qt::blue));
        QCOMPARE(swatch().pixelColor(48, 32), QColor(Qt::red));
        QCOMPARE(swatch().pixelColor(0, 0).alpha(), 0);
        solid->trigger();
        QVERIFY(w.tools().mixerSolidOnly);
        // Le choix s'applique au prochain prélèvement.
        QCOMPARE(swatch().pixelColor(16, 32), QColor(Qt::blue));
        sample();
        QVERIFY(w.tools().mixerState.tip.empty());
        QCOMPARE(swatch().pixelColor(0, 0), QColor(Qt::red));
        QCOMPARE(swatch().pixelColor(16, 32), QColor(Qt::red));
        load->menu()->actions()[1]->trigger();
        QVERIFY(!w.tools().mixerState.reservoir);
        QCOMPARE(swatch().pixelColor(10, 10), QColor(Qt::white));
        QVERIFY(swatch().pixelColor(32, 31).green() < 30);
        load->menu()->actions()[0]->trigger();
        QCOMPARE(swatch().pixelColor(32, 32), w.tools().foreground);
        bar->resetTools(false);
        QVERIFY(!w.tools().mixerSolidOnly && !solid->isChecked());
        w.tools().mixerBrush.hardness = 1;
        w.command(QStringLiteral("image.mode.bits32"))->trigger();
        QCOMPARE(session->doc().color.format.sample, img::SampleType::F32);
        sample();
        QCOMPARE(swatch().pixelColor(16, 32), QColor(Qt::blue));
        QCOMPARE(swatch().pixelColor(48, 32), QColor(Qt::red));
        w.tools().foreground = QColor(190, 45, 80);
        bar->refresh();
        QCOMPARE(swatch().pixelColor(16, 32), w.tools().foreground);
        load->menu()->actions()[0]->trigger();
        QCOMPARE(swatch().pixelColor(16, 32), w.tools().foreground);
        QVERIFY(w.tools().mixerState.reservoir && (*w.tools().mixerState.reservoir)[0] < 0.6f);
    }

    // Charger, Nettoyer et les trois réglages : des commandes sans ligne de menu, avec une touche au choix et une étape d'action
    // (PhotoCraft #11959). Les réglages ne changent que si le Pinceau mélangeur est choisi (#13056).
    void mixerCommands()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(80, 80, true);
        const char* ids[] = {"brush.mixer.load", "brush.mixer.clean", "brush.mixer.autoLoad", "brush.mixer.autoClean", "brush.mixer.sampleAllLayers"};
        const QStringList keys{QStringLiteral("Ctrl+F6"), QStringLiteral("Ctrl+F7"), QStringLiteral("F7"), QStringLiteral("F8"), QStringLiteral("Shift+F9")};
        bool seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { dlg->accept(); });
            auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("shortcutsTree"));
            dlg->findChild<QComboBox*>(QStringLiteral("shortcutsKind"))->setCurrentIndex(2); // Outils
            for (int i = 0; i < 5; ++i) {
                QTreeWidgetItem* row = nullptr;
                for (int k = 0; k < tree->topLevelItemCount(); ++k)
                    if (tree->topLevelItem(k)->text(0) == w.command(QLatin1String(ids[i]))->text()) row = tree->topLevelItem(k);
                QVERIFY2(row && !row->isHidden(), ids[i]);
                QVERIFY(row->text(1).isEmpty()); // aucune touche au départ
                row->setText(1, QStringLiteral("K")); // une lettre reste aux outils
                QVERIFY(row->text(1).isEmpty());
                row->setText(1, keys[i]);
            }
            seen = true;
        });
        w.command(QStringLiteral("edit.keyboardShortcuts"))->trigger();
        QVERIFY(seen);
        for (int i = 0; i < 5; ++i) QCOMPARE(w.command(QLatin1String(ids[i]))->shortcut(), QKeySequence(keys[i]));

        const auto switches = [&] { return std::array{w.tools().mixer.loadAfterStroke, w.tools().mixer.cleanAfterStroke, w.tools().mixerSampleAll}; };
        const auto start = switches();
        ActionsPanel* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        panel->setSets({img::ActionSet{"Essai", {}}});
        panel->select({0, -1, -1});
        QTimer::singleShot(0, &w, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
        });
        QVERIFY(panel->newAction() && panel->recording());
        for (const Tool tool : {Tool::Eraser, Tool::Brush, Tool::Move}) {
            w.setTool(tool);
            for (int i = 2; i < 5; ++i) {
                w.statusBar()->clearMessage();
                w.command(QLatin1String(ids[i]))->trigger();
                QVERIFY(switches() == start);
                QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("Pinceau mélangeur")));
            }
        }
        QVERIFY(std::ranges::none_of(panel->sets()[0].actions[0].steps, [](const img::ActionStep& step) { return step.command.starts_with("brush.mixer."); }));
        w.setTool(Tool::MixerBrush);
        auto* load = w.findChild<QToolButton*>(QStringLiteral("mixerLoad"));
        load->menu()->actions()[1]->trigger(); // Nettoyer la forme, dans la barre d'options
        QVERIFY(!w.tools().mixerState.reservoir);
        load->menu()->actions()[0]->trigger();
        QVERIFY(w.tools().mixerState.reservoir);
        w.activateWindow();
        canvas->setFocus();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        auto want = start;
        for (int i = 0; i < 3; ++i) {
            QTest::keySequence(canvas, QKeySequence(keys[i + 2]));
            want[size_t(i)] = !want[size_t(i)];
            QVERIFY2(switches() == want, ids[i + 2]);
        }
        panel->findChild<QToolButton*>(QStringLiteral("actionStop"))->click();
        std::vector<std::string> steps;
        for (const auto& step : panel->sets()[0].actions[0].steps)
            if (step.command.starts_with("brush.mixer.")) steps.push_back(step.command);
        QCOMPARE(steps, (std::vector<std::string>{ids[1], ids[0], ids[2], ids[3], ids[4]}));

        // Lecture : refusée avec un autre outil, sinon chaque étape bascule son réglage
        img::Action play{.name = "Mélangeur"};
        for (int i = 2; i < 5; ++i) play.steps.push_back({.command = ids[i], .label = ids[i]});
        panel->setSets({img::ActionSet{"Essai", {play}}});
        int refused = 0;
        panel->askContinue = [&](const QString&) {
            ++refused;
            return true;
        };
        w.setTool(Tool::Eraser);
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(refused, 3);
        QVERIFY(switches() == want);
        w.setTool(Tool::MixerBrush);
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(refused, 3);
        QVERIFY(switches() == start);
        // Charger et Nettoyer servent avec tous les outils
        w.setTool(Tool::Eraser);
        w.command(QLatin1String(ids[1]))->trigger();
        QVERIFY(!w.tools().mixerState.reservoir);
        w.command(QLatin1String(ids[0]))->trigger();
        QVERIFY(w.tools().mixerState.reservoir);
    }

    void mixerBrush()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 100, 60}, {0, 0, 255, 255});
        d.layer(0).pixels.fillRect({100, 0, 100, 60}, {255, 255, 255, 255});
        s->notifyPixels(QRect(0, 0, 200, 60));
        s->commit(QStringLiteral("Pinceau"));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto stroke = [&](double x0, double x1, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(x0, 30));
            for (double x = x0 + 4; x <= x1; x += 4) {
                QMouseEvent move(QEvent::MouseMove, QPointF(at(x, 30)), canvas->mapToGlobal(QPointF(at(x, 30))), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(x1, 30));
        };
        w.setTool(Tool::MixerBrush);
        QCOMPARE(w.tools().tool, Tool::MixerBrush);
        auto* wet = w.findChild<QSpinBox*>(QStringLiteral("mixerWet"));
        QVERIFY(wet && wet->isVisible() && wet->value() == 80);
        // Charge et Flux de 1 à 100 %, Humidité et Mélange de 0 à 100 % (PhotoCraft #11951)
        QCOMPARE(w.findChild<QSpinBox*>(QStringLiteral("mixerCharge"))->minimum(), 1);
        QCOMPARE(w.findChild<QSpinBox*>(QStringLiteral("mixerFlow"))->minimum(), 1);
        QCOMPARE(wet->minimum(), 0);
        w.tools().foreground = Qt::red;
        w.tools().mixerBrush.size = 8;
        w.tools().mixerBrush.hardness = 1;
        w.tools().mixerBrush.smoothing.amount = 0;
        w.tools().mixer = {.wet = 1, .load = 0.3f, .mix = 0.9f, .flow = 1};
        // Humide : le bleu ramassé est étalé dans le blanc
        stroke(4, 196);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Pinceau mélangeur"));
        const img::Rgba8 c = d.layer(0).pixels.pixel(115, 30);
        QVERIFY2(c.b > c.g + 12 && c.g < 242, qPrintable(QStringLiteral("%1 %2 %3").arg(c.r).arg(c.g).arg(c.b)));
        // Alt + clic charge la forme du bleu ; à sec, elle peint ce bleu sur le blanc
        s->undo();
        const int state = s->history().index();
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(40, 30));
        QCOMPARE(s->history().index(), state + 1); // un état « Pinceau mélangeur », pixels inchangés (PhotoCraft)
        QVERIFY(w.tools().mixerState.reservoir && (*w.tools().mixerState.reservoir)[2] > 0.99f);
        w.tools().mixer = {.wet = 0, .load = 1, .mix = 0, .flow = 1};
        stroke(120, 180);
        QVERIFY(d.layer(0).pixels.pixel(150, 30) == (img::Rgba8{0, 0, 255, 255}));
        // Après le trait, la charge prise sur l'image revient telle quelle (PhotoCraft, end_stroke) ; une autre couleur de
        // premier plan la remplace
        QVERIFY(w.tools().mixerState.reservoir && (*w.tools().mixerState.reservoir)[2] > 0.99f && !w.tools().mixerState.tip.empty());
        w.tools().foreground = QColor(0, 255, 0);
        stroke(120, 180);
        QVERIFY(d.layer(0).pixels.pixel(150, 30) == (img::Rgba8{0, 255, 0, 255}));
        // Les réglages du pinceau passent dans le trait : Diffusion, Aérographe et flux à la pression de la plume
        w.tools().mixerBrush.scattering.enabled = w.tools().mixerBrush.scattering.bothAxes = true;
        w.tools().mixerBrush.scattering.scatter.jitter = 3;
        const auto greenAt = [&](int x, int y) { return d.layer(0).pixels.pixel(x, y) == (img::Rgba8{0, 255, 0, 255}); };
        QVERIFY(!greenAt(150, 42) && !greenAt(150, 18));
        stroke(120, 180);
        int beyond = 0;
        for (int x = 110; x < 190; ++x)
            for (const int y : {18, 20, 22, 38, 40, 42}) beyond += greenAt(x, y);
        QVERIFY2(beyond > 5, qPrintable(QString::number(beyond)));
        w.tools().mixerBrush.scattering = {};
        QVERIFY(s->fill(img::Rgba8{255, 255, 255, 255}, {}, QStringLiteral("Remplir")));
        const auto pen = [&](QEvent::Type type, double pressure) {
            const QPointF p = at(150, 30);
            QTabletEvent event(type, QPointingDevice::primaryPointingDevice(), p, canvas->mapToGlobal(p), pressure, 0, 0, 0, 0, 0, {},
                               type == QEvent::TabletRelease ? Qt::NoButton : Qt::LeftButton, type == QEvent::TabletRelease ? Qt::NoButton : Qt::LeftButton);
            QApplication::sendEvent(canvas, &event);
        };
        pen(QEvent::TabletPress, 0.5);
        pen(QEvent::TabletRelease, 0);
        const img::Rgba8 light = d.layer(0).pixels.pixel(150, 30);
        QVERIFY2(light.r > 100 && light.r < 155 && light.g == 255, qPrintable(QString::number(light.r))); // Transfert : flux à la pression
        w.tools().mixerBrush.flow = 0.1f;
        w.tools().mixerBrush.buildUp = true;
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(60, 30));
        const int before = d.layer(0).pixels.pixel(60, 30).r;
        QTRY_VERIFY(d.layer(0).pixels.pixel(60, 30).r < before - 20);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(60, 30));
        w.tools().mixerBrush.flow = 1;
        w.tools().mixerBrush.buildUp = false;
        // Combinaisons utiles : Humidité, Charge et Mélange d'un coup, le Flux reste
        auto* combination = w.findChild<QComboBox*>(QStringLiteral("mixerCombination"));
        QVERIFY(combination && combination->isEnabled() && combination->currentText() == QStringLiteral("Personnalisé"));
        w.tools().mixer.flow = 0.4f;
        const int row = combination->findText(QStringLiteral("Humide, mélange important"));
        combination->setCurrentIndex(row);
        emit combination->activated(row);
        QCOMPARE(w.tools().mixer.wet, 0.1f);
        QCOMPARE(w.tools().mixer.load, 0.05f);
        QCOMPARE(w.tools().mixer.mix, 1.0f);
        QCOMPARE(w.tools().mixer.flow, 0.4f);
        QCOMPARE(combination->currentText(), QStringLiteral("Humide, mélange important"));
    }

    // Les chiffres règlent l'opacité de l'outil, Maj son flux, Alt son lissage, et l'opacité des calques pour un outil qui n'en a pas
    void digitKeys()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, false);
        QTRY_VERIFY(canvas->width() > 50);
        canvas->setFocus();
        img::Document& d = canvas->session()->doc();
        quint64 time = 10000;
        const auto type = [&](int digit, quint64 wait = 1000, Qt::KeyboardModifiers mods = {}) {
            time += wait;
            QKeyEvent press(QEvent::KeyPress, Qt::Key_0 + digit, mods);
            press.setTimestamp(time);
            QApplication::sendEvent(canvas, &press);
        };
        w.setTool(Tool::Brush);
        img::BrushSettings& brush = w.tools().brush;
        type(4);
        QCOMPARE(brush.opacity, 0.4f);
        type(5, 300); // aussitôt après : 45 %
        QCOMPARE(brush.opacity, 0.45f);
        type(7, 300); // la paire est finie
        QCOMPARE(brush.opacity, 0.7f);
        type(3, 800); // trop tard pour 73
        QCOMPARE(brush.opacity, 0.3f);
        type(0);
        QCOMPARE(brush.opacity, 1.0f);
        type(2, 1000, Qt::ShiftModifier);
        QVERIFY(brush.opacity == 1.0f && brush.flow == 0.2f);
        type(5, 1000, Qt::AltModifier);
        QVERIFY(brush.smoothing.amount == 0.5f && brush.opacity == 1.0f && brush.flow == 0.2f);
        brush.buildUp = true; // les rôles s'échangent
        type(6);
        QVERIFY(brush.flow == 0.6f && brush.opacity == 1.0f);
        brush.buildUp = false;
        // La Forme d'historique artistique n'a pas de flux : Maj règle aussi son opacité, et 00 la remet à 100 % (PhotoCraft #31978)
        w.setTool(Tool::ArtHistoryBrush);
        const img::BrushSettings& art = w.tools().artHistoryBrush;
        const float flow = art.flow;
        type(4);
        type(5, 300);
        QCOMPARE(art.opacity, 0.45f);
        type(3, 1000, Qt::ShiftModifier);
        QVERIFY(art.opacity == 0.3f && art.flow == flow);
        for (const Qt::KeyboardModifiers mods : {Qt::KeyboardModifiers(), Qt::KeyboardModifiers(Qt::ShiftModifier)}) {
            type(2);
            type(0, 1000, mods);
            type(0, 300, mods);
            QCOMPARE(art.opacity, 1.0f);
        }
        w.setTool(Tool::Move);
        d.layer(0).background = false;
        type(5);
        QCOMPARE(int(d.layer(0).opacity), 127); // 50 %
        type(3, 1000, Qt::ShiftModifier);
        QCOMPARE(int(d.layer(0).fillOpacity), 76); // 30 %
        QCOMPARE(brush.opacity, 1.0f);
        w.setTool(Tool::Gradient);
        type(8);
        QCOMPARE(w.tools().gradient.opacity, 80);
        // Densité + et Densité − : les chiffres règlent l'exposition (PhotoCraft #33261, #33525)
        w.setTool(Tool::Burn);
        float& exposure = w.tools().retouchSettings(Tool::Burn).retouch.exposure;
        type(3);
        QCOMPARE(exposure, 0.3f);
        type(0);
        QCOMPARE(exposure, 1.0f);
        type(4);
        type(5, 300);
        QCOMPARE(exposure, 0.45f);
        type(6, 1000, Qt::ShiftModifier);
        QCOMPARE(exposure, 0.45f);
        w.setTool(Tool::Dodge);
        w.tools().retouchSettings(Tool::Dodge).retouch.exposure = 0.5f;
        type(3);
        QCOMPARE(w.tools().retouchSettings(Tool::Dodge).retouch.exposure, 0.3f);
        QCOMPARE(exposure, 0.45f);
    }

    // Goutte d'eau : les chiffres règlent l'intensité, Maj aussi (PhotoCraft #33384) ; Maj + « + » et « − » et Maj + Alt + lettre son
    // Mode, ou celui du calque quand le menu de l'outil n'a pas ce mode (PhotoCraft #33380)
    void blurToolKeys()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, false);
        QTRY_VERIFY(canvas->width() > 50);
        canvas->setFocus();
        Session* s = canvas->session();
        w.setTool(Tool::Blur);
        float& strength = w.tools().retouchSettings(Tool::Blur).retouch.strength;
        quint64 time = 10000;
        const auto type = [&](std::initializer_list<int> digits, Qt::KeyboardModifiers mods = {}) {
            strength = 0.5f;
            time += 2000;
            for (const int digit : digits) {
                QKeyEvent press(QEvent::KeyPress, Qt::Key_0 + digit, mods);
                press.setTimestamp(time += 100);
                QApplication::sendEvent(canvas, &press);
            }
            return strength;
        };
        QCOMPARE(type({3}), 0.3f);
        QCOMPARE(type({4, 5}), 0.45f);
        QCOMPARE(type({0}), 1.0f);
        QCOMPARE(type({0, 7}), 0.07f);
        QCOMPARE(type({0, 0}), 1.0f);
        QCOMPARE(type({3}, Qt::ShiftModifier), 0.3f);
        const auto fields = w.findChildren<QSpinBox*>(QStringLiteral("retouchStrength"));
        QVERIFY(std::ranges::any_of(fields, [](QSpinBox* f) { return f->isVisible() && f->value() == 30; })); // la barre d'options suit

        const auto key = [&](int k, Qt::KeyboardModifiers mods) {
            QKeyEvent over(QEvent::ShortcutOverride, k, mods);
            over.ignore();
            QApplication::sendEvent(canvas, &over);
            QKeyEvent press(QEvent::KeyPress, k, mods);
            QApplication::sendEvent(canvas, &press);
            return over.isAccepted();
        };
        const Qt::KeyboardModifiers letter = Qt::ShiftModifier | Qt::AltModifier;
        img::BlendMode& mode = w.tools().retouchSettings(Tool::Blur).retouch.mode;
        const auto layerMode = [&] { return s->doc().activeLayer()->blend; };
        mode = img::BlendMode::Normal;
        const int states = s->history().count();
        QVERIFY(key(Qt::Key_Plus, Qt::ShiftModifier));
        QVERIFY(mode == img::BlendMode::Darken); // pas de Fondu dans ce menu
        key(Qt::Key_Underscore, Qt::ShiftModifier);
        QVERIFY(mode == img::BlendMode::Normal);
        key(Qt::Key_Minus, Qt::ShiftModifier);
        QVERIFY(mode == img::BlendMode::Luminosity); // la liste boucle
        key(Qt::Key_Plus, Qt::ShiftModifier);
        QVERIFY(mode == img::BlendMode::Normal);
        QVERIFY(key(Qt::Key_T, letter));
        QVERIFY(mode == img::BlendMode::Saturation && layerMode() == img::BlendMode::Normal);
        QCOMPARE(s->history().count(), states); // un réglage de l'outil, sans étape
        // Des modes absents du menu
        key(Qt::Key_D, letter);
        QVERIFY(mode == img::BlendMode::Saturation && layerMode() == img::BlendMode::ColorDodge);
        QCOMPARE(s->history().count(), states + 1);
        key(Qt::Key_P, letter); // Transfert : les groupes seulement
        QVERIFY(layerMode() == img::BlendMode::ColorDodge);
        key(Qt::Key_Q, letter); // Derrière : ni l'outil ni le calque
        QVERIFY(mode == img::BlendMode::Saturation && layerMode() == img::BlendMode::ColorDodge);
        s->addLayer();
        s->setLayerSelection({0, 1}, 1);
        key(Qt::Key_M, letter); // plusieurs calques : rien
        QVERIFY(s->doc().layer(0).blend == img::BlendMode::ColorDodge && s->doc().layer(1).blend == img::BlendMode::Normal);
        s->setActiveLayer(1);
        QVERIFY(s->groupSelected(QStringLiteral("Dossier")));
        const int group = s->doc().active();
        key(Qt::Key_M, letter);
        QVERIFY(s->doc().layer(group).blend == img::BlendMode::Multiply);
        key(Qt::Key_P, letter);
        QVERIFY(s->doc().layer(group).blend == img::BlendMode::PassThrough);
        // Netteté et Doigt n'ont pas de touches
        w.setTool(Tool::Sharpen);
        img::RetouchSettings& sharpen = w.tools().retouchSettings(Tool::Sharpen).retouch;
        const img::RetouchSettings was = sharpen;
        QCOMPARE(type({3}), 0.5);
        const int kept = s->history().count();
        QVERIFY(key(Qt::Key_T, letter)); // la touche est prise, sans effet
        QVERIFY(sharpen == was);
        QCOMPARE(s->history().count(), kept);
    }

    // Maj + « + » ou « − » et Maj + Alt + lettre : le Mode de l'outil dans son menu, sinon celui des calques choisis (PhotoCraft #3102,
    // #11896, #11928)
    void blendModeKeys()
    {
        using enum img::BlendMode;
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, false);
        QTRY_VERIFY(canvas->width() > 50);
        canvas->setFocus();
        Session* s = canvas->session();
        ToolState& t = w.tools();
        const auto key = [&](int k, bool alt = true) {
            const Qt::KeyboardModifiers mods = alt ? Qt::ShiftModifier | Qt::AltModifier : Qt::KeyboardModifiers(Qt::ShiftModifier);
            QKeyEvent over(QEvent::ShortcutOverride, k, mods);
            over.ignore();
            QApplication::sendEvent(canvas, &over);
            QKeyEvent press(QEvent::KeyPress, k, mods);
            QApplication::sendEvent(canvas, &press);
            return over.isAccepted();
        };
        const auto blend = [&](int i) { return s->doc().layer(i).blend; };
        const int states = s->history().count();
        w.setTool(Tool::Brush);
        t.brush.mode = Normal;
        QVERIFY(key(Qt::Key_M));
        QVERIFY(t.brush.mode == Multiply);
        key(Qt::Key_P); // pas de Transfert pour un pinceau
        QVERIFY(t.brush.mode == Multiply);
        key(Qt::Key_I);
        for (const img::BlendMode next : {Behind, Clear, Darken}) { // le menu, dans l'ordre
            key(Qt::Key_Plus, false);
            QVERIFY(t.brush.mode == next);
        }
        key(Qt::Key_N);
        key(Qt::Key_Minus, false);
        QVERIFY(t.brush.mode == Luminosity); // la liste boucle
        key(Qt::Key_R);
        QVERIFY(t.brush.mode == Clear);
        w.setTool(Tool::CloneStamp);
        t.clone.brush.mode = Normal;
        key(Qt::Key_S);
        QVERIFY(t.clone.brush.mode == Screen);
        key(Qt::Key_R); // pas d'Effacer dans ce menu
        QVERIFY(t.clone.brush.mode == Screen && t.brush.mode == Clear);
        w.setTool(Tool::Healing);
        key(Qt::Key_N);
        key(Qt::Key_O); // pas d'Incrustation non plus
        QVERIFY(t.heal.brush.mode == Normal);
        key(Qt::Key_Plus, false); // Remplacer n'est pas un mode
        QVERIFY(t.heal.brush.mode == Multiply && !t.heal.replace);
        w.setTool(Tool::PaintBucket);
        key(Qt::Key_R);
        QVERIFY(t.bucket.mode == Clear);
        w.setTool(Tool::Gradient);
        key(Qt::Key_O);
        QVERIFY(t.gradient.mode == Overlay);
        for (const Tool none : {Tool::SpotHealing, Tool::Dodge, Tool::ArtHistoryBrush}) {
            w.setTool(none);
            QVERIFY(key(Qt::Key_M));
        }
        QVERIFY(blend(0) == Normal);
        QCOMPARE(s->history().count(), states); // des réglages d'outil
        w.setTool(Tool::ColorReplacement);
        key(Qt::Key_S);
        key(Qt::Key_Plus, false);
        QVERIFY(blend(0) == Normal);
        key(Qt::Key_U);
        QVERIFY(blend(0) == Hue);

        w.setTool(Tool::Move);
        key(Qt::Key_N);
        s->addLayer();
        s->setLayerSelection({0, 1}, 1);
        const int before = s->history().count();
        key(Qt::Key_S);
        QVERIFY(blend(0) == Screen && blend(1) == Screen);
        QVERIFY(t.tool == Tool::Move); // la lettre ne choisit pas d'outil
        QCOMPARE(s->history().count(), before + 1); // une étape pour les deux
        key(Qt::Key_Plus, false);
        QVERIFY(blend(0) == ColorDodge && blend(1) == ColorDodge);
        key(Qt::Key_P);
        key(Qt::Key_Q);
        key(Qt::Key_R);
        QVERIFY(blend(1) == ColorDodge);
        QCOMPARE(s->history().count(), before + 2);
        // L'Arrière-plan n'a pas de mode, et reste l'Arrière-plan
        Session* back = w.newDocument(20, 20, true)->session();
        canvas = w.findChildren<CanvasWidget*>().last();
        for (CanvasWidget* c : w.findChildren<CanvasWidget*>())
            if (c->session() == back) canvas = c;
        key(Qt::Key_M);
        key(Qt::Key_Plus, false);
        QVERIFY(back->doc().layer(0).background && back->doc().layer(0).blend == Normal);
    }

    // Les touches de fusion gardent leur cible et la boîte de transformation sa place (PhotoCraft, blend_keys/tests.rs).
    void blendModeKeysDuringTransform()
    {
        using enum img::BlendMode;
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(80, 60, false);
        auto* s = canvas->session();
        auto& d = s->doc();
        auto& t = w.tools();
        d.layer(0).pixels.fillRect({4, 4, 20, 20}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Carré"));
        const int before = s->history().index();
        const auto letter = [&](Qt::Key key) { QTest::keyClick(canvas, key, Qt::ShiftModifier | Qt::AltModifier); };
        w.setTool(Tool::Brush);
        t.brush.mode = Normal;
        QVERIFY(canvas->beginTransform());
        QTest::keyClick(canvas, Qt::Key_Right);
        const auto moved = t.transform.pivot();
        letter(Qt::Key_M);
        QVERIFY(canvas->isTransforming() && t.tool == Tool::Brush && t.brush.mode == Multiply);
        QCOMPARE(t.transform.pivot(), moved);
        QVERIFY(d.layer(0).blend == Normal);
        QCOMPARE(s->history().index(), before);
        canvas->cancelTransform();

        w.setTool(Tool::Move);
        QVERIFY(canvas->beginTransform());
        QTest::keyClick(canvas, Qt::Key_Right);
        letter(Qt::Key_E);
        QVERIFY(canvas->isTransforming() && t.tool == Tool::Move && d.layer(0).blend == Difference);
        QCOMPARE(t.transform.pivot(), moved);
        QTest::keyClick(canvas, Qt::Key_Plus, Qt::ShiftModifier);
        QVERIFY(canvas->isTransforming() && d.layer(0).blend == Exclusion && s->floatingLayer().blend == Exclusion);
        QCOMPARE(t.transform.pivot(), moved);
        QCOMPARE(s->history().index(), before + 2);
        QVERIFY(canvas->commitTransform());
        QVERIFY(d.layer(0).blend == Exclusion);
        QCOMPARE(img::contentBounds(d.layer(0)), (img::Rect{5, 4, 20, 20}));
        s->undo(); // la transformation seule : les pixels ne doivent pas manquer dans l'état « Mode de fusion »
        QCOMPARE(img::contentBounds(d.layer(0)), (img::Rect{4, 4, 20, 20}));
        QVERIFY(d.layer(0).blend == Exclusion);
        s->undo();
        QVERIFY(d.layer(0).blend == Difference);

        // Échap remet les deux calques en place sans perdre le mode choisi, qui forme une seule étape.
        s->addLayer();
        d.layer(1).pixels.fillRect({40, 4, 20, 20}, {0, 0, 255, 255});
        s->commit(QStringLiteral("Carré bleu"));
        s->setLayerSelection({0, 1}, 1);
        const int both = s->history().index();
        QVERIFY(canvas->beginTransform());
        letter(Qt::Key_S);
        QVERIFY(canvas->isTransforming() && s->transformingMany());
        canvas->cancelTransform();
        QCOMPARE(s->history().index(), both + 1);
        QVERIFY(d.layer(0).blend == Screen && d.layer(1).blend == Screen);
        s->undo();
        QVERIFY(d.layer(0).blend == Difference && d.layer(1).blend == Normal);
        s->redo();
        QVERIFY(d.layer(0).visible && d.layer(1).visible && d.layer(0).blend == Screen && d.layer(1).blend == Screen);

        // Avant validation d'un placement, Échap retire toujours le calque provisoire.
        img::Layer placed;
        placed.pixels.fillRect({10, 10, 20, 20}, {0, 255, 0, 255});
        s->stagePlacement(std::move(placed), true, QStringLiteral("Importer"));
        QVERIFY(canvas->beginTransform());
        letter(Qt::Key_M);
        QVERIFY(s->placing() && d.activeLayer()->blend == Multiply);
        canvas->cancelTransform();
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(s->history().index(), both + 1);

        // Un calque lié seulement par son mode ne fait pas partie de la boîte. Il suit pourtant le changement.
        s->setLayerSelection({0, 1}, 1);
        QVERIFY(s->linkByProperty(img::ShareBlend));
        s->setLayerSelection({0}, 0);
        QVERIFY(canvas->beginTransform());
        letter(Qt::Key_M);
        QVERIFY(canvas->isTransforming() && d.layer(1).blend == Multiply);
        canvas->cancelTransform();
        QVERIFY(d.layer(0).blend == Multiply && d.layer(1).blend == Multiply);
        s->undo();
        QVERIFY(d.layer(0).blend == Screen && d.layer(1).blend == Screen);
        s->redo();
        QVERIFY(d.layer(0).blend == Multiply && d.layer(1).blend == Multiply);
    }

    // Annuler rend les calques choisis juste avant l'étape, non ceux de l'étape d'avant (PhotoCraft #1356)
    void undoKeepsChosenLayers()
    {
        MainWindow w;
        Session* s = w.newDocument(80, 60, false)->session();
        s->editLayers([](img::Document& d) {
            for (const char* name : {"un", "deux"}) d.layer(d.addLayer(name)).pixels.fillRect({0, 0, 80, 60}, {200, 60, 20, 255});
            return true;
        }, QStringLiteral("Scène"));
        s->setLayerSelection({1, 2}, 2);
        s->toggleLinkLayers();
        s->setActiveLayer(1);
        QVERIFY(s->fill(img::Rgba8{0, 0, 255, 255}, {}, QStringLiteral("Remplir")));
        s->undo();
        QCOMPARE(s->doc().selectedLayers(), std::vector<int>{1});
        s->setActiveLayer(2);
        s->redo();
        QCOMPARE(s->doc().selectedLayers(), std::vector<int>{1}); // rétablir : les calques de l'étape
        s->undo();
        QCOMPARE(s->doc().selectedLayers(), std::vector<int>{2});
        s->undo(); // Lier les calques : les deux
        QCOMPARE(s->doc().selectedLayers(), (std::vector<int>{1, 2}));
    }

    // Où part un trait droit (Maj + clic), et ce que refusent le Pinceau et la Gomme (PhotoCraft #31941, #28494, #31937, #31702)
    void brushLineAndRefusals()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, false);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto clear = [&](int x, int y) { return d.layer(d.active()).pixels.pixel(x, y).a == 0; };
        w.setTool(Tool::Brush);
        w.tools().brush = {.size = 5, .hardness = 1};
        w.tools().brush.smoothing.amount = 0;
        const auto click = [&](double x, double y, Qt::KeyboardModifiers mods = {}) { QTest::mouseClick(canvas, Qt::LeftButton, mods, at(x, y)); };
        click(10, 10);
        click(10, 50);
        s->undo();
        click(50, 10, Qt::ShiftModifier); // du premier trait, le seul encore en vigueur
        QVERIFY(!clear(30, 10) && clear(30, 30));
        s->undo();
        s->undo();
        click(50, 30, Qt::ShiftModifier); // plus aucun trait : un seul tampon
        QVERIFY(clear(30, 20) && clear(30, 30) && !clear(50, 30));

        // La Gomme repart de rien dès que son mode change
        d.layer(0).pixels.fillRect({0, 0, 100, 60}, {200, 0, 0, 255});
        s->commit(QStringLiteral("Remplir"));
        w.setTool(Tool::Eraser);
        w.tools().eraser = {.size = 5, .hardness = 1};
        w.tools().eraser.smoothing.amount = 0;
        click(10, 10);
        ++w.tools().lineBreaks;
        click(50, 10, Qt::ShiftModifier);
        QVERIFY(clear(10, 10) && !clear(30, 10) && clear(50, 10));
        click(50, 40, Qt::ShiftModifier);
        QVERIFY(clear(50, 25));

        // Plusieurs calques choisis : une alerte, rien de peint
        s->addLayer();
        QSignalSpy refused(canvas, &CanvasWidget::refused);
        const int step = s->history().index();
        for (const Tool tool : {Tool::Brush, Tool::Eraser}) {
            w.setTool(tool);
            d.layer(0).selected = d.layer(1).selected = true;
            click(20, 40);
        }
        QCOMPARE(refused.count(), 2);
        QVERIFY(refused[0][0].toString().contains(QStringLiteral("plusieurs calques sont sélectionnés")));
        QCOMPARE(s->history().index(), step);

        // Densité − et +, la Goutte d'eau et la Forme d'historique aussi (#33526, #33250, #33407, #33975), l'œil éteint du calque actif passant avant pour celle-ci
        refused.clear();
        for (const Tool tool : {Tool::Dodge, Tool::Burn, Tool::Healing, Tool::Blur, Tool::HistoryBrush}) {
            w.setTool(tool);
            d.layer(0).selected = d.layer(1).selected = true;
            click(20, 40);
        }
        QCOMPARE(refused.count(), 5);
        for (const auto& why : refused) QVERIFY(why[0].toString().contains(QStringLiteral("plusieurs calques sont sélectionnés")));
        // Alt + clic définit quand même la source du Correcteur (#33978)
        w.setTool(Tool::Healing);
        d.layer(0).selected = d.layer(1).selected = true;
        click(20, 40, Qt::AltModifier);
        QCOMPARE(refused.count(), 5);
        QVERIFY(w.tools().clone.slot().source.has_value());
        w.setTool(Tool::HistoryBrush);
        d.layer(0).selected = d.layer(1).selected = true;
        d.layer(d.active()).visible = false;
        click(20, 40);
        QVERIFY(refused.count() < 6 || !refused[5][0].toString().contains(QStringLiteral("plusieurs calques")));
        d.layer(d.active()).visible = true;

        // Remplacement de couleur : seulement si chaque calque choisi a des pixels affichés et libres (#33324)
        w.setTool(Tool::ColorReplacement);
        const auto several = [&] {
            refused.clear();
            d.layer(0).selected = d.layer(1).selected = true;
            click(20, 40);
            return std::ranges::any_of(refused, [](const auto& why) { return why[0].toString().contains(QStringLiteral("plusieurs calques")); });
        };
        QVERIFY(several());
        const int other = d.active() == 0 ? 1 : 0;
        d.layer(other).visible = false;
        QVERIFY(!several());
        d.layer(other).visible = true;
        d.layer(other).locks = img::LockAll;
        QVERIFY(!several());
        d.layer(other).locks = 0;
        s->jumpTo(step);
        w.setTool(Tool::HistoryBrush);
        d.layer(d.active()).visible = true;
        QCOMPARE(s->history().index(), step);

        // Un calque de texte verrouillé, avec « Créer un nouveau calque lors du tracé au pinceau »
        w.setTool(Tool::Brush);
        d.layer(0).selected = false;
        s->setActiveLayer(1);
        d.layer(1).text = std::make_shared<img::TextContent>();
        d.layer(1).locks = img::LockAll;
        w.tools().createNewLayerWhenBrushing = true;
        const int layers = d.layerCount();
        click(20, 40);
        QCOMPARE(d.layerCount(), layers + 1);
        QVERIFY(!d.layer(d.active()).text && !clear(20, 40));
    }

    // Un appui de stylet sur place peint à sa plus forte pression ; la ligne du Maj + clic qui suit repart de celle où il a fini, sans la
    // chute de la pointe qui se lève (PhotoCraft #28526)
    void eraserLineStartsWhereTapEnded()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 80, false);
        QTRY_VERIFY(canvas->width() > 50);
        img::Document& d = canvas->session()->doc();
        d.layer(0).pixels.fillRect({0, 0, 200, 80}, {200, 0, 0, 255});
        canvas->session()->commit(QStringLiteral("Remplir"));
        w.setTool(Tool::Eraser);
        w.tools().eraser = {.size = 40, .hardness = 1};
        w.tools().eraser.smoothing.amount = 0;
        w.tools().eraser.shapeDynamics.enabled = true;
        w.tools().eraser.shapeDynamics.size.control = img::BrushControl::PenPressure;
        const auto pen = [&](QEvent::Type type, double x, double pressure, Qt::KeyboardModifiers mods = {}) {
            const QPointF p = canvas->fromDoc({x, 40.5});
            const bool up = type == QEvent::TabletRelease;
            QTabletEvent event(type, QPointingDevice::primaryPointingDevice(), p, canvas->mapToGlobal(p), pressure, 0, 0, 0, 0, 0, mods, type == QEvent::TabletMove ? Qt::NoButton : Qt::LeftButton,
                               up ? Qt::NoButton : Qt::LeftButton);
            QApplication::sendEvent(canvas, &event);
        };
        pen(QEvent::TabletPress, 40.5, 0.2);
        pen(QEvent::TabletMove, 40.5, 1);
        pen(QEvent::TabletMove, 40.5, 0.25);
        QTest::qWait(130);
        pen(QEvent::TabletMove, 40.5, 0.05); // la pointe se lève
        pen(QEvent::TabletRelease, 40.5, 0);
        const auto clear = [&](int x, int y) { return d.layer(0).pixels.pixel(x, y).a == 0; };
        QVERIFY(clear(40, 56)); // le tampon, à pleine pression
        pen(QEvent::TabletPress, 160.5, 0.25, Qt::ShiftModifier);
        pen(QEvent::TabletRelease, 160.5, 0, Qt::ShiftModifier);
        QVERIFY(clear(70, 40) && clear(70, 43) && !clear(70, 49)); // 10 px de large, pas 35
        canvas->session()->setUnsaved(false);
    }

    // Le Crayon quitté là où Derrière et Effacer sont refusés prend le Normal qu'il montrait ; une lettre tenue le rend tel quel
    // (PhotoCraft #28572)
    void pencilLeavesItsRefusedMode()
    {
        using img::BlendMode;
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, false);
        Session* s = canvas->session();
        BlendMode& mode = w.tools().pencil.mode;
        w.setTool(Tool::Pencil);
        mode = BlendMode::Behind;
        w.setTool(Tool::Brush);
        QCOMPARE(mode, BlendMode::Behind); // une image RVB le permet
        w.setTool(Tool::Pencil);
        s->toggleQuickMask();
        w.setTool(Tool::Brush);
        QCOMPARE(mode, BlendMode::Normal);
        w.setTool(Tool::Pencil);
        mode = BlendMode::Multiply;
        w.setTool(Tool::Brush);
        QCOMPARE(mode, BlendMode::Multiply);
        // Une lettre : l'outil n'est quitté que si elle est brève
        w.setTool(Tool::Pencil);
        mode = BlendMode::Clear;
        canvas->setFocus();
        QTRY_VERIFY(canvas->hasFocus());
        QTest::keyPress(canvas, Qt::Key_E);
        QCOMPARE(w.tools().tool, Tool::Eraser);
        QTest::qWait(Preferences::load().springTimingMs + 60);
        QTest::keyRelease(canvas, Qt::Key_E);
        QVERIFY(w.tools().tool == Tool::Pencil && mode == BlendMode::Clear);
        QTest::keyPress(canvas, Qt::Key_E);
        QCOMPARE(mode, BlendMode::Clear);
        QTest::keyRelease(canvas, Qt::Key_E);
        QVERIFY(w.tools().tool == Tool::Eraser && mode == BlendMode::Normal);
        s->toggleQuickMask();
        s->setUnsaved(false);
        // Un document indexé qui se ferme, seulement s'il est actif
        for (const bool active : {false, true}) {
            CanvasWidget* other = w.newDocument(20, 20, true);
            QVERIFY(img::convertToIndexed(other->session()->doc(), img::IndexedOptions{}, "Index", "Fond"));
            other->session()->setUnsaved(false);
            w.setTool(Tool::Pencil);
            mode = BlendMode::Behind;
            if (!active) {
                CanvasWidget* front = w.newDocument(20, 20, true);
                front->session()->setUnsaved(false);
            }
            QVERIFY(w.closeDocumentView(other));
            QCOMPARE(mode, active ? BlendMode::Normal : BlendMode::Behind);
        }
    }

    // Densité − et +, Gomme d'arrière-plan, Goutte d'eau, Tampon, Forme d'historique artistique : ce qui les arrête ou non
    void toneToolRefusals()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, false);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto click = [&](double x, double y, Qt::KeyboardModifiers mods = {}) { QTest::mouseClick(canvas, Qt::LeftButton, mods, at(x, y)); };
        const auto tip = [&](Tool tool) {
            w.setTool(tool);
            img::BrushSettings& b = w.tools().activeBrush();
            b = {.size = 6, .hardness = 1};
            b.smoothing.amount = 0;
        };
        d.layer(0).pixels.fillRect({0, 0, 100, 60}, {128, 128, 128, 255});
        s->commit(QStringLiteral("Remplir"));
        const auto value = [&](int x, int y) { return int(d.layer(0).pixelAt(x, y).r); };

        // Densité − : après une annulation, Maj + clic ne pose qu'un tampon (#33522) ; Densité + trace encore la ligne
        for (const Tool tool : {Tool::Dodge, Tool::Burn}) {
            tip(tool);
            click(10, 30);
            click(10, 10);
            s->undo();
            click(80, 30, Qt::ShiftModifier);
            QVERIFY(value(80, 30) != 128);
            QCOMPARE(value(45, 20) != 128 || value(45, 30) != 128, tool == Tool::Burn);
            while (value(80, 30) != 128) s->undo();
        }
        // Sous un groupe masqué, elles peignent les pixels du calque ; son œil, ou Alt, les arrête (#33248, #33523)
        s->addLayer();
        d.layer(1).pixels.fillRect({0, 0, 100, 60}, {128, 128, 128, 255});
        s->commit(QStringLiteral("Remplir"));
        QVERIFY(s->groupSelected(QStringLiteral("Groupe")));
        int group = -1, inside = -1;
        for (int i = 0; i < d.layerCount(); ++i) (d.layer(i).group ? group : inside) = i == 0 ? inside : i;
        QVERIFY(group > 0 && inside > 0);
        d.layer(group).visible = false;
        s->setActiveLayer(inside);
        QSignalSpy refused(canvas, &CanvasWidget::refused);
        for (const Tool tool : {Tool::Dodge, Tool::Burn}) {
            tip(tool);
            const int step = s->history().index();
            click(20, 20);
            QCOMPARE(s->history().index(), step + 1);
            QCOMPARE(refused.count(), 0);
            click(20, 20, Qt::AltModifier);
            d.layer(inside).visible = false;
            click(20, 20);
            d.layer(inside).visible = true;
            QCOMPARE(s->history().index(), step + 1);
            QCOMPARE(refused.count(), 2);
            refused.clear();
        }
        d.layer(group).visible = true;

        // Gomme d'arrière-plan et Tampon : une alerte quand plusieurs calques sont choisis (#33251, #33264)
        int step = s->history().index();
        for (const Tool tool : {Tool::BackgroundEraser, Tool::CloneStamp}) {
            tip(tool);
            if (tool == Tool::CloneStamp) click(11, 10, Qt::AltModifier);
            d.layer(0).selected = d.layer(inside).selected = true;
            click(50, 40);
            QCOMPARE(refused.count(), 1);
            QVERIFY(refused[0][0].toString().contains(QStringLiteral("plusieurs calques sont sélectionnés")));
            QCOMPARE(s->history().index(), step);
            refused.clear();
        }
        d.layer(0).selected = false;
        s->setActiveLayer(inside);

        // Échap : le trait de la Goutte d'eau, du Tampon et du Remplacement de couleur s'arrête là et reste (#33408, #33270, #33310)
        d.layer(inside).pixels.fillRect({0, 0, 100, 60}, {80, 60, 60, 255});
        for (int x = 0; x < 100; x += 4) d.layer(inside).pixels.fillRect({x, 0, 2, 60}, {200, 190, 190, 255});
        s->commit(QStringLiteral("Bandes"));
        w.tools().foreground = Qt::blue;
        for (const Tool tool : {Tool::Blur, Tool::Dodge, Tool::CloneStamp, Tool::ColorReplacement}) { // Densité − : #33505
            tip(tool);
            w.tools().activeBrush().buildUp = tool != Tool::Blur && tool != Tool::Dodge;
            if (tool == Tool::CloneStamp) click(11, 10, Qt::AltModifier);
            const img::TileBuffer before = d.layer(inside).pixels;
            step = s->history().index();
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(10, 40));
            QTest::mouseMove(canvas, at(40, 40));
            QTest::keyClick(canvas, Qt::Key_Escape);
            QVERIFY(!canvas->isStroking());
            QTest::mouseMove(canvas, at(80, 40));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(80, 40));
            QCOMPARE(s->history().index(), step + 1);
            const auto changed = [&](int from, int to) {
                for (int x = from; x < to; ++x)
                    if (!(before.pixel(x, 40) == d.layer(inside).pixels.pixel(x, 40))) return true;
                return false;
            };
            QVERIFY(changed(18, 32) && !changed(55, 95));
            s->undo();
        }

        // Échap sans rien en cours : Déplacement, Déplacement basé sur le contenu, le Crayon, le Lasso, Densité − et les rectangles de
        // sélection gardent la sélection, sans état d'historique ; la Pipette la retire (#28387, #33338, #33022, #33060, #34073, #33502)
        s->selectAll();
        const int idle = s->history().index();
        for (const Tool tool : {Tool::Move, Tool::ContentAwareMove, Tool::Pencil, Tool::Lasso, Tool::Dodge, Tool::Blur, Tool::RectMarquee, Tool::EllipseMarquee, Tool::SingleRowMarquee, Tool::SingleColumnMarquee}) {
            w.setTool(tool);
            QTest::keyClick(canvas, Qt::Key_Escape);
            QVERIFY2(d.hasSelection(), qPrintable(QString::number(int(tool))));
            QCOMPARE(s->history().index(), idle);
        }
        w.setTool(Tool::Eyedropper);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!d.hasSelection());

        // Pinceau de réglage : Alt + clic prélève la couleur, « Choisir un objet » choisi ou non (#31615)
        d.layer(inside).pixels.fillRect({0, 0, 100, 60}, {200, 40, 20, 255});
        s->commit(QStringLiteral("Remplir"));
        w.setTool(Tool::AdjustmentBrush);
        const int layers = d.layerCount();
        for (const bool choose : {true, false}) {
            w.tools().adjustmentBrush.chooseObject = choose;
            w.tools().foreground = Qt::black;
            click(30, 30, Qt::AltModifier);
            QCOMPARE(w.tools().foreground, QColor(200, 40, 20));
            QCOMPARE(w.tools().adjustmentBrush.chooseObject, choose);
            QCOMPARE(d.layerCount(), layers);
        }
        w.tools().adjustmentBrush.chooseObject = false;

        // Forme d'historique artistique en mode Masque : une alerte, la source n'a pas de masque (#32243)
        tip(Tool::ArtHistoryBrush);
        s->toggleQuickMask();
        refused.clear();
        step = s->history().index();
        click(30, 30);
        QCOMPARE(refused.count(), 1);
        QVERIFY(refused[0][0].toString().contains(QStringLiteral("couche correspondante")));
        QCOMPARE(s->history().index(), step);
    }

    // Petites règles de peinture relevées dans PhotoCraft : touches pendant un trait, rectangle de sélection des calques, tons
    // directs, dégradés, source de duplication
    void paintSmallRules()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, false);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };

        // Un trait tenu : X, Suppr et les lettres d'outil ne font rien (#31184)
        w.setTool(Tool::Brush);
        w.tools().brush = {.size = 5, .hardness = 1};
        w.tools().brush.smoothing.amount = 0;
        w.tools().foreground = Qt::red;
        w.tools().background = Qt::blue;
        canvas->setFocus();
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(10, 10));
        QVERIFY(canvas->isStroking());
        for (const int key : {Qt::Key_X, Qt::Key_D, Qt::Key_E, Qt::Key_Delete}) QTest::keyClick(canvas, static_cast<Qt::Key>(key));
        QCOMPARE(w.tools().foreground, QColor(Qt::red));
        QCOMPARE(w.tools().tool, Tool::Brush);
        QVERIFY(canvas->isStroking());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(10, 10));
        QTest::keyClick(canvas, Qt::Key_X);
        QCOMPARE(w.tools().foreground, QColor(Qt::blue));

        // Échap pendant un trait à la souris : il s'arrête là et reste, en une étape ; la suite du geste ne peint rien (#17608, #33021)
        for (const Tool tool : {Tool::Brush, Tool::Pencil}) {
            w.setTool(tool);
            w.tools().pencil = {.size = 5, .hardness = 1};
            w.tools().pencil.smoothing.amount = 0; // lissé, le trait attend un second point après une pause
            w.tools().foreground = tool == Tool::Pencil ? Qt::green : Qt::blue;
            const auto painted = [&](int x) { return d.layer(d.active()).pixelAt(x, 50) == img::Rgba8{0, uint8_t(tool == Tool::Pencil ? 255 : 0), uint8_t(tool == Tool::Pencil ? 0 : 255), 255}; };
            const int before = s->history().index();
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(10, 50));
            QTest::mouseMove(canvas, at(30, 50));
            QTest::keyClick(canvas, Qt::Key_Escape);
            QVERIFY(!canvas->isStroking());
            QCOMPARE(s->history().index(), before + 1);
            QTest::mouseMove(canvas, at(80, 50));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(80, 50));
            QVERIFY2(painted(10) && painted(28) && !painted(60) && !painted(80),
                     qPrintable(QStringLiteral("%1 : %2 %3 %4 %5").arg(toolShortName(tool)).arg(painted(10)).arg(painted(28)).arg(painted(60)).arg(painted(80))));
            QCOMPARE(s->history().index(), before + 1);
            s->undo();
        }
        // La Gomme aussi ; en Crayon, l'aérographe resté coché ne compte pas (#33097)
        const int plain = s->history().index();
        s->addLayer();
        s->fill({0, 0, 255, 255}, {}, QStringLiteral("Remplir"));
        w.setTool(Tool::Eraser);
        for (const EraserMode mode : {EraserMode::Brush, EraserMode::Pencil}) {
            w.tools().eraserMode = mode;
            w.tools().eraser = {.size = 5, .hardness = 1};
            w.tools().eraser.smoothing.amount = 0;
            w.tools().eraser.buildUp = mode == EraserMode::Pencil;
            const auto left = [&](int x) { return int(d.layer(d.active()).pixelAt(x, 50).a); };
            const int before = s->history().index();
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(10, 50));
            QTest::mouseMove(canvas, at(30, 50));
            QTest::keyClick(canvas, Qt::Key_Escape);
            QVERIFY(!canvas->isStroking());
            QCOMPARE(s->history().index(), before + 1);
            QTest::mouseMove(canvas, at(80, 50));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(80, 50));
            QVERIFY(left(10) == 0 && left(28) == 0 && left(60) == 255 && left(80) == 255);
            QCOMPARE(s->history().index(), before + 1);
            s->undo();
        }
        w.tools().eraserMode = EraserMode::Brush;
        w.tools().eraser.buildUp = false;
        while (s->history().index() > plain) s->undo();
        // Le Tampon de duplication, la Goutte d'eau et le Correcteur aussi (#33270, #33408, #33996)
        s->addLayer();
        d.activeLayer()->pixels.fillRect({0, 0, 100, 30}, {0, 0, 255, 255});
        for (int x = 0; x < 100; x += 2) d.activeLayer()->pixels.fillRect({x, 45, 1, 10}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Image"));
        for (const Tool tool : {Tool::CloneStamp, Tool::Blur, Tool::Healing}) {
            w.setTool(tool);
            img::BrushSettings& b = w.tools().activeBrush();
            b.size = 5, b.hardness = 1;
            b.smoothing.enabled = false;
            CloneSlot& slot = w.tools().clone.slot();
            slot.owner = s;
            slot.source = QPointF(10, 10);
            slot.offset.reset();
            const img::Plane was = *d.activeLayer();
            const auto changed = [&](int x) {
                for (int k = x; k < x + 2; ++k)
                    if (!(d.activeLayer()->pixelAt(k, 50) == was.pixelAt(k, 50))) return true;
                return false;
            };
            const int before = s->history().index();
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(10, 50));
            QTest::mouseMove(canvas, at(30, 50));
            QTest::keyClick(canvas, Qt::Key_Escape);
            QVERIFY(!canvas->isStroking());
            QCOMPARE(s->history().index(), before + 1);
            QTest::mouseMove(canvas, at(80, 50));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(80, 50));
            QVERIFY(changed(10) && changed(26) && !changed(60) && !changed(79));
            QCOMPARE(s->history().index(), before + 1);
            s->undo();
        }
        while (s->history().index() > plain) s->undo();
        // Un contour de Lasso tenu prend les touches de même (#34063)
        w.setTool(Tool::Lasso);
        const int kept = d.layerCount();
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(20, 10));
        QTest::mouseMove(canvas, at(60, 10));
        for (const int key : {Qt::Key_X, Qt::Key_V, Qt::Key_Delete}) QTest::keyClick(canvas, static_cast<Qt::Key>(key));
        QTest::mouseMove(canvas, at(60, 40));
        QTest::mouseMove(canvas, at(20, 40));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(20, 40));
        QVERIFY(w.tools().tool == Tool::Lasso && d.layerCount() == kept && d.selection().at(50, 20) == 255);
        s->deselect();
        w.setTool(Tool::Brush);

        // Une couleur unie ne se prend que là où son masque la montre ; un calque de pixels, aussi où il est caché (#28546)
        const int fill = s->newFillLayer({.kind = img::FillContent::Kind::Solid, .color = {1, 0, 0}}, QStringLiteral("Uni"), QStringLiteral("Uni"), img::BlendMode::Normal, 100, false);
        QVERIFY(fill >= 0);
        d.layer(fill).mask = img::LayerMask(0);
        d.layer(fill).mask->pixels.fillRect({60, 0, 40, 60}, {255, 255, 255, 255});
        s->setActiveLayer(0);
        QVERIFY(!s->selectLayersIn(QRectF(30, 20, 20, 20), false, false, Session::LayerPick::Movable));
        QVERIFY(s->selectLayersIn(QRectF(30, 20, 40, 20), false, false, Session::LayerPick::Movable));
        QCOMPARE(d.active(), fill);
        d.layer(fill).mask->density = 0.5f; // il se voit alors partout
        s->setActiveLayer(0);
        QVERIFY(s->selectLayersIn(QRectF(30, 20, 20, 20), false, false, Session::LayerPick::Movable));

        // Un calque caché par le masque de son groupe, ou écrêté hors de sa base, ne se prend pas (#27052)
        {
            Session pick(img::Document(40, 20), QStringLiteral("Choix"));
            img::Document& p = pick.doc();
            p.addLayer("Bas");
            p.layer(0).pixels.fillRect({0, 0, 10, 20}, {255, 0, 0, 255});
            p.addLayer("Haut");
            p.layer(1).pixels.fillRect({0, 0, 40, 20}, {0, 0, 255, 255});
            QCOMPARE(pick.layerAt({30, 10}, false, Session::LayerPick::Movable), 1);
            p.layer(1).clipped = true;
            QCOMPARE(pick.layerAt({30, 10}, false, Session::LayerPick::Movable), -1);
            QCOMPARE(pick.layerAt({5, 10}, false, Session::LayerPick::Movable), 1);
        }

        // Alt + Retour arrière sur un ton direct, calque verrouillé : rien (#28475)
        s->setActiveLayer(0);
        img::AlphaChannel ink;
        ink.name = "Ton";
        ink.spot = true;
        d.channels.push_back(ink);
        s->selectChannel(img::alphaBase(d), false);
        QVERIFY(s->spotTarget());
        const auto step = s->history().index();
        d.layer(0).locks = img::LockPixels;
        QTest::keyClick(canvas, Qt::Key_Backspace, Qt::AltModifier);
        QCOMPARE(s->history().index(), step);
        d.layer(0).locks = 0;
        QTest::keyClick(canvas, Qt::Key_Backspace, Qt::AltModifier);
        QVERIFY(s->history().index() != step);
        s->selectChannel(-1, false);

        // Source de duplication : les champs sont toujours là, à 0 px sans source, et une saisie n'y garde rien (#27599, #27621)
        CloneSourcePanel* panel = nullptr; // panneau flottant : hors des enfants de la fenêtre
        for (QWidget* widget : QApplication::allWidgets())
            if (auto* p = qobject_cast<CloneSourcePanel*>(widget)) panel = p;
        QVERIFY(panel);
        w.tools().clone.sources = {};
        panel->refresh();
        auto* x = panel->findChild<QDoubleSpinBox*>(QStringLiteral("cloneOffsetX"));
        QVERIFY(x->isEnabledTo(panel) && x->value() == 0 && x->maximum() == 300000);
        x->setValue(40);
        QCOMPARE(x->value(), 0.0);
        QVERIFY(panel->findChild<QLabel*>(QStringLiteral("cloneSourceName"))->text().isEmpty());

        // En mode Dégradé, un clic sur l'aperçu montre les dégradés prédéfinis (#28938)
        w.setTool(Tool::Gradient);
        auto* preview = w.findChild<OptionsBar*>()->findChild<QToolButton*>(QStringLiteral("gradientPreview"));
        bool shown = false;
        QTimer::singleShot(0, [&] {
            shown = preview->menu()->isVisible() && !QApplication::activeModalWidget();
            preview->menu()->close();
        });
        QTest::mouseClick(preview, Qt::LeftButton, {}, QPoint(10, preview->height() / 2)); // sans touche : l'Alt d'avant est relâché
        QVERIFY(shown);

        // Pas de calque Dégradé en couleurs indexées, mais en Multicouche (#27115)
        const auto offered = [&] { return w.command(QStringLiteral("layer.newFillLayer.gradient"))->isEnabled(); };
        QVERIFY(offered());
        CanvasWidget* other = w.newDocument(20, 20, true);
        QVERIFY(img::convertToIndexed(other->session()->doc(), img::IndexedOptions{}, "Index", "Fond"));
        other->session()->commit(QStringLiteral("Mode"));
        QTRY_VERIFY(!offered());

        // Le Crayon perd ses modes de couleur en Niveaux de gris (#28570)
        CanvasWidget* gray = w.newDocument(20, 20, false);
        QVERIFY(img::convertMode(gray->session()->doc(), img::ColorMode::Grayscale, false, "Fond"));
        gray->session()->commit(QStringLiteral("Mode"));
        w.setTool(Tool::Pencil);
        const auto offers = [&](img::BlendMode mode) {
            for (auto* box : w.findChild<OptionsBar*>()->findChildren<QComboBox*>()) {
                if (!box->isVisible() || box->findData(int(img::BlendMode::Clear)) < 0) continue;
                return qobject_cast<QStandardItemModel*>(box->model())->item(box->findData(int(mode)))->isEnabled();
            }
            return false;
        };
        QTRY_VERIFY(!offers(img::BlendMode::Hue));
        QVERIFY(offers(img::BlendMode::Multiply) && offers(img::BlendMode::Behind));

        // En RVB 32 bits, le Crayon garde Derrière et Effacer sur les pixels d'un calque, le Pinceau non (#28568)
        CanvasWidget* light = w.newDocument(20, 20, true);
        QVERIFY(img::convertDepth(light->session()->doc(), img::SampleType::F32, false, "Fond", "Fusion"));
        light->session()->addLayer();
        light->session()->commit(QStringLiteral("Mode"));
        QTRY_VERIFY(!offers(img::BlendMode::Screen));
        QVERIFY(offers(img::BlendMode::Behind) && offers(img::BlendMode::Clear) && offers(img::BlendMode::Multiply));
        w.setTool(Tool::Brush);
        QTRY_VERIFY(!offers(img::BlendMode::Behind));
        QVERIFY(!offers(img::BlendMode::Clear) && !offers(img::BlendMode::Screen) && offers(img::BlendMode::Multiply));

        // Sur un ton direct d'un document RVB et sur une encre d'un Multicouche, le Pinceau perd huit modes ; pas sur une couche
        // alpha ordinaire (#28471)
        CanvasWidget* plate = w.newDocument(20, 20, true);
        const auto greyed = [&] {
            QList<img::BlendMode> out;
            for (const img::BlendMode m : {img::BlendMode::Behind, img::BlendMode::Clear, img::BlendMode::DarkerColor, img::BlendMode::LighterColor, img::BlendMode::Hue,
                                           img::BlendMode::Saturation, img::BlendMode::Color, img::BlendMode::Luminosity})
                if (!offers(m)) out << m;
            return out.size();
        };
        img::AlphaChannel spot;
        spot.name = "Or", spot.spot = true;
        QVERIFY(plate->session()->newSpotChannel(spot));
        plate->session()->selectChannel(img::alphaBase(plate->session()->doc()), false);
        QTRY_COMPARE(greyed(), 8);
        QVERIFY(offers(img::BlendMode::Multiply));
        plate->session()->doc().channels[0].spot = false;
        plate->session()->commit(QStringLiteral("Couche alpha"));
        QTRY_VERIFY(offers(img::BlendMode::Hue) && offers(img::BlendMode::Color));
        img::convertToMultichannel(plate->session()->doc(), {"C", "M", "J", "Alpha"}, "Fond");
        plate->session()->commit(QStringLiteral("Mode"));
        QTRY_COMPARE(greyed(), 8);
        {
            // Opacité et Flux : le signe décimal de la région se garde, l'autre et les lettres se perdent (#28391)
            QSpinBox* opacity = nullptr;
            for (auto* box : w.findChild<OptionsBar*>()->findChildren<QSpinBox*>())
                if (!opacity && box->isVisible() && box->suffix() == QStringLiteral(" %")) opacity = box;
            QVERIFY(opacity);
            const auto typed = [&](const QLocale& region, const QString& text) {
                opacity->setLocale(region);
                opacity->setValue(50);
                opacity->setFocus();
                opacity->selectAll();
                QTest::keyClicks(opacity, text);
                QTest::keyClick(opacity, Qt::Key_Return);
                return opacity->value();
            };
            const QLocale comma(QLocale::French, QLocale::France), dot(QLocale::English, QLocale::UnitedStates);
            QCOMPARE(typed(comma, QStringLiteral("5,5")), 6);
            QCOMPARE(typed(comma, QStringLiteral("5.5")), 55);
            QCOMPARE(typed(dot, QStringLiteral("5.5")), 6);
            QCOMPARE(typed(dot, QStringLiteral("5,5")), 55);
            QCOMPARE(typed(comma, QStringLiteral("a7b")), 7);
            QCOMPARE(w.tools().brush.opacity, 0.07f);
            opacity->setValue(100);
        }
    }

    // Ce que garde un outil prédéfini : le dégradé, le motif du Pot de peinture, la forme personnalisée
    void toolPresetContents()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(40, 40, true);
        auto& lib = ToolPresetLibrary::instance();
        while (!lib.presets().empty()) lib.remove(0);
        const auto save = [&](Tool tool, const char* name) {
            w.setTool(tool);
            w.toolPresetName_ = QString::fromLatin1(name);
            w.createToolPreset();
            for (size_t i = 0; i < lib.presets().size(); ++i)
                if (lib.presets()[i].name == QLatin1String(name)) return static_cast<int>(i);
            return -1;
        };
        const img::GradientPreset mine{"Mien", {{0, img::GradientPreset::Source::Rgb, {1, 0, 0}}, {0.5f, img::GradientPreset::Source::Background, {}}, {1, img::GradientPreset::Source::Rgb, {0, 0, 1}}}, {{0, 1}, {1, 0.25f}}, {0.3f}, {}, 0.5f};
        const img::GradientPreset start = w.tools().gradient.preset;
        w.tools().gradient.preset = mine;
        const int gradient = save(Tool::Gradient, "G");
        w.tools().gradient.preset = start;
        w.chooseToolPreset(gradient);
        QVERIFY(w.tools().gradient.preset == mine);

        const auto& patterns = PatternLibrary::instance().groups().front().items;
        QVERIFY(patterns.size() > 1);
        w.tools().pattern = patterns[1];
        w.tools().bucket.usePattern = true;
        const int bucket = save(Tool::PaintBucket, "P");
        w.tools().pattern = patterns[0];
        w.tools().bucket.usePattern = false;
        w.chooseToolPreset(bucket);
        QVERIFY(w.tools().bucket.usePattern && w.tools().pattern.name == patterns[1].name);

        const auto& shapes = ShapeLibrary::instance().groups().front().items;
        QVERIFY(shapes.size() > 1);
        w.tools().shape.custom = shapes[1];
        const int shape = save(Tool::CustomShape, "F");
        w.tools().shape.custom = shapes[0];
        w.chooseToolPreset(shape);
        QCOMPARE(w.tools().shape.custom->name, shapes[1].name);
        // Une forme absente de la bibliothèque : l'outil garde la sienne et le dit
        w.tools().shape.custom = img::ShapePreset{"Inconnue", *img::parseShape("M 0 0 L 100 0 L 100 12.3 Z")};
        const int lost = save(Tool::CustomShape, "I");
        w.tools().shape.custom = shapes[0];
        w.chooseToolPreset(lost);
        QCOMPARE(w.tools().shape.custom->name, shapes[0].name);
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("Inconnue")));
        while (!lib.presets().empty()) lib.remove(0);
    }

    // Le Crayon sur une seule couche de couleur : un niveau de gris, les autres couches intactes (PhotoCraft #28557)
    void pencilOneComponent()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        for (const auto& [mode, sample, level] : {std::tuple{img::ColorMode::Rgb, img::SampleType::U8, 102 / 255.0}, {img::ColorMode::Rgb, img::SampleType::U16, 26162 / 65535.0},
                                                 {img::ColorMode::Rgb, img::SampleType::F32, 0.3992}, {img::ColorMode::Lab, img::SampleType::U16, 26162 / 65280.0}}) {
            CanvasWidget* canvas = w.newDocument(40, 40, true);
            QTRY_VERIFY(canvas->width() > 50);
            Session* s = canvas->session();
            img::Document& d = s->doc();
            if (sample != img::SampleType::U8) QVERIFY(img::convertDepth(d, sample, false, "Fond", "Fond"));
            if (mode != img::ColorMode::Rgb) QVERIFY(img::convertMode(d, mode, false, "Fond"));
            s->commit(QStringLiteral("Mode"));
            const auto px = [&] {
                std::array<float, 5> v{};
                const std::shared_ptr<const img::DocumentColor> c = d.layer(0).pixels.color();
                if (c) img::readNative(d.layer(0).pixels, *c, {20, 20, 1, 1}, v.data());
                else {
                    const img::Rgba8 p = d.layer(0).pixels.pixel(20, 20);
                    v = {float(p.r) / 255, float(p.g) / 255, float(p.b) / 255, 1, 0};
                }
                return v;
            };
            const auto was = px();
            s->selectChannel(1, false);
            w.setTool(Tool::Pencil);
            w.tools().pencil = {.size = 9, .hardness = 1};
            w.tools().pencil.smoothing.amount = 0;
            w.tools().foreground = QColor(30, 120, 200);
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({20.5, 20.5}).toPoint());
            const auto now = px();
            QVERIFY2(std::abs(now[1] - level) < 2e-4, qPrintable(QStringLiteral("%1 au lieu de %2").arg(now[1]).arg(level)));
            QVERIFY(now[0] == was[0] && now[2] == was[2]);
        }
    }

    // L'Effacement automatique sur une ou deux couches : elles seules se comparent, et la couleur d'arrière-plan y prend son
    // niveau (PhotoCraft #28558)
    void pencilAutoEraseComponents()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        using Levels = std::array<int, 3>;
        const auto clicks = [&](QColor fill, QColor fore, QColor back, std::initializer_list<int> targets, img::ColorMode mode = img::ColorMode::Rgb) {
            CanvasWidget* canvas = w.newDocument(40, 40, false);
            Session* s = canvas->session();
            img::Document& d = s->doc();
            d.layer(0).pixels.fillRect({0, 0, 40, 40}, {uint8_t(fill.red()), uint8_t(fill.green()), uint8_t(fill.blue()), 255});
            if (mode != img::ColorMode::Rgb) img::convertMode(d, mode, false, "Fond");
            s->commit(QStringLiteral("Remplir"));
            w.setTool(Tool::Pencil);
            w.tools().pencil = {.size = 9, .hardness = 1};
            w.tools().pencil.smoothing.amount = 0;
            w.tools().autoErase = true;
            w.tools().foreground = fore;
            w.tools().background = back;
            for (const int c : targets) s->selectChannel(c, c != *targets.begin());
            std::array<Levels, 3> out{};
            for (Levels& level : out) {
                QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({20.5, 20.5}).toPoint());
                if (const auto c = d.layer(0).pixels.color()) {
                    std::array<float, 5> v{};
                    img::readNative(d.layer(0).pixels, *c, {20, 20, 1, 1}, v.data());
                    for (size_t i = 0; i < 3; ++i) level[i] = int(std::lround(v[i] * 255));
                } else {
                    const img::Rgba8 p = d.layer(0).pixels.pixel(20, 20);
                    level = {p.r, p.g, p.b};
                }
            }
            return out;
        };
        const auto off = qScopeGuard([&] { w.tools().autoErase = false; });
        const QColor red(220, 30, 30), white(Qt::white);
        using Three = std::array<Levels, 3>;
        QCOMPARE(clicks(white, red, white, {0}), (Three{{{87, 255, 255}, {255, 255, 255}, {87, 255, 255}}}));
        QCOMPARE(clicks(white, red, QColor(0x1e, 0x78, 0xc8), {0}), (Three{{{87, 255, 255}, {102, 255, 255}, {87, 255, 255}}}));
        QCOMPARE(clicks(white, red, white, {0, 1}), (Three{{{220, 30, 255}, {255, 255, 255}, {220, 30, 255}}}));
        QCOMPARE(clicks(QColor(220, 31, 0), red, white, {0, 1}), (Three{{{220, 30, 0}, {255, 255, 0}, {220, 30, 0}}})); // les deux doivent convenir
        QCOMPARE(clicks(white, red, white, {}), (Three{{{220, 30, 30}, {255, 255, 255}, {220, 30, 30}}}));
        const Three ab = clicks(white, red, white, {1, 2}, img::ColorMode::Lab);
        QVERIFY(ab[0] == (Levels{ab[1][0], 197, 180}) && ab[1] == (Levels{ab[1][0], 128, 128}) && ab[2] == ab[0]);
        const Three lab = clicks(white, red, QColor(0x1e, 0x78, 0xc8), {0}, img::ColorMode::Lab);
        QVERIFY(lab[0][0] == 87 && lab[1][0] == 102 && lab[2][0] == 87);
        const Three cyan = clicks(white, QColor(0x50, 0x3c, 0x28), white, {0}, img::ColorMode::Cmyk);
        QVERIFY(cyan[0] != cyan[1] && cyan[2] == cyan[0]);
    }

    // Le Crayon et les repères (PhotoCraft #33047) ; une taille paire part du pixel sous le pointeur (#33053)
    void pencilGrid()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(200, 60, false);
        QTRY_VERIFY(c->width() > 50);
        c->zoomTo(1, QPointF());
        Session* s = c->session();
        img::Document& d = s->doc();
        w.setTool(Tool::Pencil);
        w.tools().foreground = Qt::black;
        const auto set = [&](float size) {
            w.tools().pencil = {.size = size, .hardness = 1};
            w.tools().pencil.smoothing.enabled = false;
        };
        const auto send = [&](QEvent::Type type, QPointF at, Qt::KeyboardModifiers mods = {}) {
            const QPointF p = c->fromDoc(at);
            QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
            QApplication::sendEvent(c, &e);
        };
        // Le trait, puis les colonnes et les rangées qu'il a peintes
        const auto stroke = [&](std::initializer_list<QPointF> points, Qt::KeyboardModifiers mods = {}) {
            send(QEvent::MouseButtonPress, *points.begin());
            for (const QPointF& p : points) send(QEvent::MouseMove, p, mods);
            send(QEvent::MouseButtonRelease, *(points.end() - 1), mods);
            const img::Rect r = img::contentBounds(d.layer(0));
            s->undo();
            return QRect(r.x, r.y, r.w, r.h);
        };
        ViewExtras e = c->extras();
        e.snap = e.snapGuides = e.guides = true;
        e.snapBounds = e.snapGrid = e.snapLayers = e.snapSlices = false;
        c->setExtras(e);
        // Une taille paire : où que soit le pointeur dans son pixel, les mêmes pixels
        for (const float size : {2.f, 4.f, 1.f, 3.f}) {
            set(size);
            const int n = int(size);
            for (const double in : {0.0, 0.3, 0.7, 0.95}) QCOMPARE(stroke({{30 + in, 20 + in}}), QRect(30 - n / 2, 20 - n / 2, n, n));
        }
        s->addGuide({true, 100}, QStringLiteral("Repère"));
        s->addGuide({true, 200}, QStringLiteral("Repère"));
        set(1);
        QCOMPARE(stroke({{94.5, 20.5}}), QRect(100, 20, 1, 1));
        QCOMPARE(stroke({{106.5, 20.5}}), QRect(100, 20, 1, 1));
        QCOMPARE(stroke({{80.5, 20.5}}), QRect(80, 20, 1, 1));
        QCOMPARE(stroke({{197.5, 20.5}}), QRect(199, 20, 1, 1)); // un repère au bord : la dernière colonne
        QCOMPARE(stroke({{98.5, 10.5}, {103.5, 20.5}, {97.5, 30.5}}), QRect(100, 10, 1, 21));
        // Maj : la direction suit le pointeur, le repère ne la tourne pas
        QCOMPARE(stroke({{98.5, 10.5}, {99.5, 20.5}, {106.5, 40.5}}, Qt::ShiftModifier), QRect(100, 10, 1, 31));
        QCOMPARE(stroke({{80.5, 20.5}, {90.5, 21.5}, {98.5, 22.5}}, Qt::ShiftModifier).height(), 1);
        set(2);
        QCOMPARE(stroke({{94.5, 20.5}}), QRect(99, 19, 2, 2));
        set(1);
        e.snap = false;
        c->setExtras(e);
        QCOMPARE(stroke({{94.5, 20.5}}), QRect(94, 20, 1, 1));
    }

    // Échap : le trait à la souris de la Forme d'historique et de la Gomme d'arrière-plan reste (PhotoCraft #33987, #33096)
    void escapeKeepsHistoryStroke()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        d.layer(0).pixels.fillRect({0, 0, 100, 60}, {0, 0, 255, 255});
        s->commit(QStringLiteral("Bleu"));
        for (const auto& [tool, airbrush, kept] : {std::tuple{Tool::HistoryBrush, false, true}, {Tool::HistoryBrush, true, false}, {Tool::BackgroundEraser, false, true}}) {
            w.setTool(tool);
            w.tools().activeBrush() = {.size = 6, .hardness = 1};
            w.tools().activeBrush().smoothing.amount = 0;
            w.tools().activeBrush().buildUp = airbrush;
            const auto changed = [&](int x) { return !(d.layer(0).pixelAt(x, 30) == img::Rgba8{0, 0, 255, 255}); };
            const int step = s->history().index();
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(10, 30));
            QTest::mouseMove(canvas, at(30, 30));
            QTest::keyClick(canvas, Qt::Key_Escape);
            QVERIFY(!canvas->isStroking());
            QTest::mouseMove(canvas, at(80, 30));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(80, 30));
            QCOMPARE(s->history().index(), step + (kept ? 1 : 0));
            QVERIFY(changed(12) == kept && changed(26) == kept && !changed(60) && !changed(80));
            if (kept) s->undo();
        }
    }

    // Crayon en Produit sur plusieurs couches d'un document CMJN ou Lab : leurs valeurs mêmes se mélangent (PhotoCraft #28564)
    void pencilChannelMultiply()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const QColor warm(200, 100, 50), blue(30, 120, 200);
        struct Case {
            img::ColorMode mode;
            img::SampleType sample;
            QColor fill;
            int first, clicks;
            std::vector<double> want; // sur 255 ; mesuré en Lab
        };
        for (const Case& k : {Case{img::ColorMode::Lab, img::SampleType::U8, warm, 1, 2, {237, 227}}, {img::ColorMode::Lab, img::SampleType::U16, warm, 1, 2, {236.1, 226.5}},
                              {img::ColorMode::Lab, img::SampleType::U8, blue, 1, 1, {192, 110}}, {img::ColorMode::Lab, img::SampleType::U8, warm, 0, 1, {67, 215}},
                              {img::ColorMode::Cmyk, img::SampleType::U8, warm, 0, 2, {}}, {img::ColorMode::Cmyk, img::SampleType::U16, warm, 0, 2, {}}}) {
            CanvasWidget* canvas = w.newDocument(40, 40, true);
            QTRY_VERIFY(canvas->width() > 50);
            Session* s = canvas->session();
            img::Document& d = s->doc();
            if (k.sample != img::SampleType::U8) QVERIFY(img::convertDepth(d, k.sample, false, "Fond", "Fond"));
            QVERIFY(img::convertMode(d, k.mode, false, "Fond"));
            s->commit(QStringLiteral("Mode"));
            const auto put = [&](const QColor& c) {
                s->fill(s->docColor(toToolColor(c)), {}, QStringLiteral("Remplir"));
                std::array<float, 5> v{};
                img::readNative(d.layer(0).pixels, d.color, {20, 20, 1, 1}, v.data());
                return v;
            };
            const auto color = put(QColor(220, 30, 30)), was = put(k.fill);
            s->selectChannel(k.first, false);
            s->selectChannel(k.first + 1, true);
            w.setTool(Tool::Pencil);
            w.tools().pencil = {.size = 9, .hardness = 1};
            w.tools().pencil.smoothing.amount = 0;
            w.tools().pencil.mode = img::BlendMode::Multiply;
            w.tools().foreground = QColor(220, 30, 30);
            for (int i = 0; i < k.clicks; ++i) QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({20.5, 20.5 + i}).toPoint());
            std::array<float, 5> now{};
            img::readNative(d.layer(0).pixels, d.color, {20, 20, 1, 1}, now.data());
            for (size_t c = 0; c < static_cast<size_t>(d.color.format.colors()); ++c) {
                const size_t at = c - static_cast<size_t>(k.first);
                if (c < static_cast<size_t>(k.first) || at > 1) QCOMPARE(now[c], was[c]);
                else {
                    const double want = k.want.empty() ? 255 * (1 - (1 - was[c]) * std::pow(1 - color[c], k.clicks)) : k.want[at];
                    QVERIFY2(std::abs(now[c] * 255 - want) <= 2, qPrintable(QStringLiteral("couche %1 : %2 au lieu de %3").arg(c).arg(now[c] * 255).arg(want)));
                }
            }
        }
        w.tools().pencil.mode = img::BlendMode::Normal;
    }

    // Pinceau de réglage : un calque de réglage sans masque refuse, et la couleur choisie par l'utilisateur peint son gris
    // (PhotoCraft #31669, #31172)
    // PhotoCraft #2166, #17490, #28469 : l'image, un masque ou une couche, et le mode Masque ont chacun leurs deux couleurs
    void colorPairsByTarget()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const QColor red(255, 0, 0), blue(0, 0, 255), green(0, 255, 0), gray(128, 128, 128), white(Qt::white), black(Qt::black);
        const auto pair = [&] { return std::pair{w.tools().foreground, w.tools().background}; };
        const auto choose = [&](const QColor& front, const QColor& back) {
            w.tools().foreground = front;
            w.tools().background = back;
            emit w.toolBox()->colorWell()->changed();
        };
        const auto key = [&](Qt::Key k) { QTest::keyClick(&w, k); };
        choose(red, blue);
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        QVERIFY(s->editingMask());
        QCOMPARE(pair(), std::pair(white, black));
        key(Qt::Key_X);
        QCOMPARE(pair(), std::pair(black, white));
        key(Qt::Key_D); // blanc et noir pour un masque
        QCOMPARE(pair(), std::pair(white, black));
        choose(gray, black);
        s->setEditingMask(false);
        QCOMPARE(pair(), std::pair(red, blue));
        choose(green, blue);
        s->setEditingMask(true);
        QCOMPARE(pair(), std::pair(gray, black));
        // Un autre document montre les couleurs de sa cible, son onglet refermé celles de celui-ci
        CanvasWidget* second = w.newDocument(30, 30, true);
        QCOMPARE(pair(), std::pair(green, blue));
        QVERIFY(w.closeDocumentView(second));
        QCOMPARE(w.currentSession(), s);
        QCOMPARE(pair(), std::pair(gray, black));
        // Annuler l'ajout du masque, puis Rétablir
        s->undo();
        QVERIFY(!d.layer(0).mask);
        QCOMPARE(pair(), std::pair(green, blue));
        s->redo();
        QCOMPARE(pair(), s->editingMask() ? std::pair(gray, black) : std::pair(green, blue));
        s->setEditingMask(false);

        // Une couche de couleur garde la paire de l'image ; une couche alpha ou un ton direct prend celle des masques
        img::AlphaChannel alpha;
        alpha.name = "Alpha 1";
        alpha.plane = img::LayerMask(0);
        d.channels.push_back(alpha);
        s->selectChannel(0, false);
        QCOMPARE(pair(), std::pair(green, blue));
        s->selectChannel(3, false);
        QCOMPARE(pair(), std::pair(gray, black));
        d.channels[0].spot = true;
        emit s->layersChanged();
        QCOMPARE(pair(), std::pair(gray, black));

        // Mode Masque : ses couleurs à lui, D y donne noir et blanc, et elles reviennent la fois suivante
        s->toggleQuickMask();
        QVERIFY(s->inQuickMask());
        QCOMPARE(pair(), std::pair(white, black));
        key(Qt::Key_D);
        QCOMPARE(pair(), std::pair(black, white));
        choose(blue, red);
        s->toggleQuickMask();
        s->selectChannel(-1, false);
        QCOMPARE(pair(), std::pair(green, blue));
        s->toggleQuickMask();
        QCOMPARE(pair(), std::pair(blue, red));

        // Réglages : l'image et les masques, même pendant le mode Masque dont les couleurs ne durent que la session
        QTemporaryDir dir;
        QSettings prefs(dir.filePath(QStringLiteral("tools.ini")), QSettings::IniFormat);
        saveToolSettings(prefs, w.tools());
        ToolState back;
        loadToolSettings(prefs, back);
        QCOMPARE(back.foreground, green);
        QCOMPARE(back.background, blue);
        QVERIFY(back.showColorPair(ToolState::ColorPair::Mask));
        QCOMPARE(back.foreground, gray);
        QVERIFY(back.showColorPair(ToolState::ColorPair::QuickMask));
        QCOMPARE(back.foreground, white);
        s->toggleQuickMask();

        // Multicouche : toutes les encres ont leur paire, une seule celle des couches (PhotoCraft #28469)
        s->selectChannel(-1, false);
        img::convertToMultichannel(d, {"Cyan", "Magenta", "Jaune", "Noir", "Alpha"}, "Arrière-plan");
        s->commit(QStringLiteral("Multicouche"));
        QCOMPARE(pair(), std::pair(black, white));
        s->selectChannel(img::alphaBase(d), false);
        QCOMPARE(pair(), std::pair(gray, black));
    }

    // Ce qui passe par le masque sans y peindre garde les couleurs de l'image
    void colorPairsKeepPixels()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const QColor green(0, 160, 0), yellow(255, 255, 0), white(Qt::white), black(Qt::black);
        w.tools().foreground = green;
        w.tools().background = yellow;
        emit w.toolBox()->colorWell()->changed();
        // Pinceau de réglage : le masque du nouveau calque prend les couleurs du trait, pas l'image
        w.setTool(Tool::AdjustmentBrush);
        w.tools().adjustmentBrush.brush = {.size = 10, .hardness = 1};
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({20.5, 20.5}).toPoint());
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(d.layer(1).mask->value(20, 20), uint8_t(255));
        QCOMPARE(w.tools().foreground, white);
        QCOMPARE(w.tools().pairColors(ToolState::ColorPair::Pixels)[0], green);
        QCOMPARE(w.tools().pairColors(ToolState::ColorPair::Pixels)[1], yellow);
        // X vaut Soustraire sur ce masque (PhotoCraft #31172)
        QTest::keyClick(&w, Qt::Key_X);
        QCOMPARE(w.tools().foreground, black);
        QVERIFY(w.tools().adjustmentBrush.subtract);
        // Sur un calque sans masque de réglage, le trait en créerait un : retour à Ajouter (PhotoCraft #31618)
        s->setActiveLayer(0);
        QVERIFY(!w.tools().adjustmentBrush.subtract);
        QCOMPARE(w.tools().foreground, green);
        w.setTool(Tool::Brush);
        QCOMPARE(w.tools().foreground, green);
        // Arrière-plan d'après un calque dont le masque est la cible (PhotoCraft #20647)
        s->addMask(Session::MaskKind::RevealAll);
        QVERIFY(s->editingMask());
        QCOMPARE(w.tools().background, white);
        d.layer(0).pixels.fillRect({0, 0, 60, 40}, {0, 0, 0, 0});
        s->notifyPixels(QRect(0, 0, 60, 40));
        w.command(QStringLiteral("layer.new.backgroundFromLayer"))->trigger();
        QVERIFY(d.layer(0).background);
        QCOMPARE(d.layer(0).pixels.pixel(30, 20), (img::Rgba8{255, 255, 0, 255}));
        // Une forme masquée garde les couleurs de l'image tant que son masque n'est pas choisi
        QVERIFY(s->newShapeLayer(img::rectShape(10, 10, 20, 20), img::Rgba8{0, 0, 255, 255}, QStringLiteral("Forme")) >= 0);
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        QCOMPARE(w.tools().colorPair, ToolState::ColorPair::Mask);
        s->setEditingMask(false);
        QCOMPARE(w.tools().foreground, green);
        s->setEditingMask(true);
        QCOMPARE(w.tools().foreground, black);
    }

    void adjustmentBrushColors()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto click = [&](double x, double y) { QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({x, y}).toPoint()); };
        w.setTool(Tool::AdjustmentBrush);
        w.tools().adjustmentBrush.brush = {.size = 10, .hardness = 1};
        w.tools().adjustmentBrush.brush.smoothing.amount = 0;
        click(20.5, 20.5);
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(d.layer(1).mask->value(20, 20), uint8_t(255));
        w.tools().foreground = QColor(128, 128, 128);
        emit w.toolBox()->colorWell()->changed();
        click(50.5, 20.5);
        QCOMPARE(d.layerCount(), 2);
        QVERIFY(std::abs(int(d.layer(1).mask->value(50, 20)) - 128) <= 1);
        QCOMPARE(w.tools().foreground, QColor(128, 128, 128));
        // Sans masque : un message, rien ne change
        d.layer(1).mask.reset();
        s->setEditingMask(false);
        s->commit(QStringLiteral("Supprimer le masque"));
        const int step = s->history().index();
        QSignalSpy told(canvas, &CanvasWidget::message);
        click(70.5, 20.5);
        QCOMPARE(s->history().index(), step);
        QCOMPARE(d.layerCount(), 2);
        QVERIFY(told.count() > 0 && told.last()[0].toString().contains(QStringLiteral("masque de fusion")));
    }

    // Barre des tâches du Pinceau de réglage : Taille, et « Ajouter un nouveau réglage » sur un calque de réglage masqué (PhotoCraft #31781)
    void adjustmentBrushTaskBar()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(160, 80, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const img::Document& d = s->doc();
        w.setTool(Tool::AdjustmentBrush);
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("adjustmentBrush"));
        auto* size = w.taskBar()->findChild<QSpinBox*>("adjustmentTaskSize");
        QVERIFY(size && size->value() == 100);
        size->setValue(37);
        QCOMPARE(w.tools().adjustmentBrush.brush.size, 37.0f);
        w.tools().adjustmentBrush.brush.size = 52;
        w.findChild<OptionsBar*>()->refresh();
        QCOMPARE(size->value(), 52);

        const auto fresh = [&] { return w.taskBar()->findChild<QToolButton*>("adjustmentTaskNew"); };
        QVERIFY(!fresh());
        QVERIFY(canvas->addAdjustmentBrushLayer(15)); // Isohélie
        QTRY_VERIFY(fresh());
        const auto left = [&](const char* name) { return w.taskBar()->findChild<QWidget*>(QLatin1String(name))->x(); };
        const char* order[] = {"adjustmentTaskKind", "adjustmentTaskObject", "adjustmentTaskSubtract", "adjustmentTaskAdd", "adjustmentTaskSize", "adjustmentTaskOverlay", "adjustmentTaskNew"};
        QTRY_VERIFY(std::ranges::is_sorted(order, {}, left));
        w.taskBar()->findChild<QToolButton*>("adjustmentTaskSubtract")->click();

        // Un second calque du même réglage, en une étape, sans rien de peint ; Soustraire et ses couleurs restent
        auto* panel = w.findChild<ActionsPanel*>();
        const auto sets = panel->sets();
        const auto restore = qScopeGuard([&] {
            panel->stop();
            panel->setSets(sets);
        });
        panel->setSets({img::ActionSet{.name = "Essai", .actions = {img::Action{.name = "Réglage"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        const auto pick = [&](const QString& name) {
            QMenu* menu = fresh()->menu();
            emit menu->aboutToShow();
            for (QAction* a : menu->actions())
                if (a->text() == name) return a;
            return static_cast<QAction*>(nullptr);
        };
        const int steps = s->history().index();
        QVERIFY(pick(QStringLiteral("Isohélie"))->isChecked() && !pick(QStringLiteral("Seuil"))->isChecked());
        pick(QStringLiteral("Isohélie"))->trigger();
        panel->stop();
        QCOMPARE(s->history().index(), steps + 1);
        QCOMPARE(s->history().label(steps + 1), QStringLiteral("Nouveau calque Isohélie"));
        QVERIFY(d.layerCount() == 3 && d.activeLayer()->name == "Isohélie 2" && s->editingMask());
        QCOMPARE(d.activeLayer()->mask->value(80, 40), uint8_t(0));
        QVERIFY(w.tools().adjustmentBrush.subtract && w.tools().foreground == QColor(Qt::black) && w.tools().background == QColor(Qt::white));
        QVERIFY(panel->playAction(0, 0));
        QVERIFY(d.layerCount() == 4 && d.activeLayer()->adjustment->kind == img::Adjustment::Kind::Posterize);
        QCOMPARE(d.activeLayer()->mask->value(80, 40), uint8_t(0));
        // La sélection devient le masque ; la liste suit
        s->combineSelection(img::Mask::rect(160, 80, {0, 0, 20, 80}), img::Mask::Op::Replace, QStringLiteral("essai"));
        pick(QStringLiteral("Seuil"))->trigger();
        QVERIFY(d.activeLayer()->mask->value(5, 40) == 255 && d.activeLayer()->mask->value(80, 40) == 0 && !d.hasSelection());
        QCOMPARE(w.taskBar()->findChild<QComboBox*>("adjustmentTaskKind")->currentText(), QStringLiteral("Seuil"));
        // Grisé là où le mode du document refuse le calque
        s->doc().color.format.mode = img::ColorMode::Grayscale;
        QVERIFY(!pick(QStringLiteral("Teinte/Saturation"))->isEnabled() && pick(QStringLiteral("Niveaux"))->isEnabled());
        s->doc().color.format.mode = img::ColorMode::Rgb;
    }

    void adjustmentBrush()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(160, 80, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 160, 80}, {100, 100, 100, 255});
        d.layer(0).pixels.fillRect({110, 20, 30, 30}, {220, 30, 30, 255}); // un objet rouge pour « Choisir un objet »
        s->notifyPixels(QRect(0, 0, 160, 80));
        s->commit(QStringLiteral("Remplir"));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto stroke = [&](double x0, double x1, double y) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(x0, y));
            for (double x = x0 + 3; x <= x1; x += 3) {
                QMouseEvent move(QEvent::MouseMove, QPointF(at(x, y)), canvas->mapToGlobal(QPointF(at(x, y))), Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(x1, y));
        };
        const auto label = [&] { return s->history().label(s->history().index()); };
        const auto maskAt = [&](int layer, int x, int y) { return d.layer(layer).mask->value(x, y); };

        // Les deux barres proposent Lumière au départ, Ajouter coché.
        QVERIFY(toolInfo(Tool::AdjustmentBrush).done);
        w.setTool(Tool::AdjustmentBrush);
        auto* kind = w.findChild<QComboBox*>(QStringLiteral("adjustmentBrushKind"));
        QVERIFY(kind && kind->isVisible());
        QCOMPARE(kind->count(), 18 + 3);
        auto* model = qobject_cast<QStandardItemModel*>(kind->model());
        QVERIFY(model && model->item(0)->isEnabled() && model->item(1)->isEnabled() && model->item(2)->isEnabled() && model->item(3)->isEnabled());
        QCOMPARE(kind->currentText(), QStringLiteral("Lumière"));
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("adjustmentBrush"));
        auto* local = w.taskBar()->findChild<QComboBox*>("adjustmentTaskKind");
        // Sans calque de réglage masqué, la barre des tâches n'a ni Soustraire ni incrustation (PhotoCraft #31781)
        QVERIFY(local && !w.taskBar()->findChild<QToolButton*>("adjustmentTaskSubtract") && !w.taskBar()->findChild<QToolButton*>("adjustmentTaskOverlay"));
        QCOMPARE(local->currentIndex(), kind->currentIndex());
        local->setCurrentIndex(local->findText(QStringLiteral("Niveaux")));
        QCOMPARE(kind->currentText(), QStringLiteral("Niveaux"));
        auto* add = w.findChild<QToolButton*>(QStringLiteral("adjustmentBrushAdd"));
        auto* subtract = w.findChild<QToolButton*>(QStringLiteral("adjustmentBrushSubtract"));
        QVERIFY(add && subtract && add->isChecked() && !subtract->isChecked());
        QCOMPARE(w.tools().adjustmentBrush.brush.size, 100.0f);
        w.tools().adjustmentBrush.brush = {.size = 10, .hardness = 1};
        w.tools().adjustmentBrush.brush.smoothing.amount = 0;

        // Premier trait : un calque « Niveaux 1 » au-dessus, son masque noir sauf le trait (blanc), masque ciblé
        stroke(10, 60, 20);
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(d.layer(1).name, std::string("Niveaux 1"));
        QVERIFY(d.layer(1).adjustment && d.layer(1).adjustment->kind == img::Adjustment::Kind::Levels && d.layer(1).mask);
        QCOMPARE(d.active(), 1);
        QVERIFY(s->editingMask());
        QCOMPARE(label(), QStringLiteral("Nouveau calque de réglage"));
        QCOMPARE(maskAt(1, 30, 20), uint8_t(255));
        QCOMPARE(maskAt(1, 30, 60), uint8_t(0));
        QCOMPARE(w.tools().foreground, QColor(Qt::white));
        std::vector<uint8_t> px(4);
        d.composite({30, 20, 1, 1}, px.data(), 4);
        QVERIFY(px[0] != 100); // le réglage de départ se voit sous le trait
        d.composite({30, 60, 1, 1}, px.data(), 4);
        QCOMPARE(px[0], uint8_t(100));
        // Deuxième trait : le même calque, état « Pinceau de réglage »
        stroke(10, 60, 50);
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(label(), QStringLiteral("Pinceau de réglage"));
        QCOMPARE(maskAt(1, 30, 50), uint8_t(255));
        // Soustraire : noir sur blanc, le trait retire le réglage
        QTRY_VERIFY(w.taskBar()->findChild<QToolButton*>("adjustmentTaskSubtract"));
        auto* localSub = w.taskBar()->findChild<QToolButton*>("adjustmentTaskSubtract");
        localSub->click();
        QVERIFY(subtract->isChecked() && localSub->isChecked());
        QCOMPARE(w.tools().foreground, QColor(Qt::black));
        stroke(10, 60, 20);
        QCOMPARE(maskAt(1, 30, 20), uint8_t(0));
        add->click();
        QVERIFY(s->history().index() > 0);
        s->undo();
        QCOMPARE(maskAt(1, 30, 20), uint8_t(255));

        // Un autre réglage : un nouveau calque « Courbes 1 » ; la liste suit ensuite le calque actif
        kind->setCurrentIndex(kind->findText(QStringLiteral("Courbes")));
        QCOMPARE(w.tools().adjustmentBrush.entry, 5);
        stroke(10, 40, 70);
        QCOMPARE(d.layerCount(), 3);
        QCOMPARE(d.layer(2).name, std::string("Courbes 1"));
        QVERIFY(d.layer(2).adjustment->kind == img::Adjustment::Kind::Curves);
        s->setActiveLayer(1);
        QCOMPARE(kind->currentText(), QStringLiteral("Niveaux"));
        {
            // Sans calque actif, « Choisir un objet » s'éteint et se grise dans les deux barres (PhotoCraft #28456)
            auto* object = w.findChild<QToolButton*>(QStringLiteral("adjustmentBrushChooseObject"));
            object->click();
            QVERIFY(w.tools().adjustmentBrush.chooseObject);
            s->deselectLayers();
            QTRY_VERIFY(!object->isEnabled());
            QVERIFY(!w.tools().adjustmentBrush.chooseObject && !object->isChecked());
            if (auto* task = w.findChild<QToolButton*>(QStringLiteral("adjustmentTaskObject"))) QVERIFY(!task->isEnabled() && !task->isChecked());
            s->setActiveLayer(1);
            QTRY_VERIFY(object->isEnabled());
        }
        // Incrustation : les zones révélées du masque actif teintées (affichage seulement)
        auto* overlay = w.findChild<QCheckBox*>(QStringLiteral("adjustmentBrushOverlay"));
        QVERIFY(overlay);
        QTRY_VERIFY(w.taskBar()->findChild<QToolButton*>("adjustmentTaskOverlay"));
        w.taskBar()->findChild<QToolButton*>("adjustmentTaskOverlay")->click();
        QVERIFY(overlay->isChecked());
        QVERIFY(d.maskTint && !img::viewIsPlain(d));
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            QApplication::processEvents();
            w.grab().save(out + QStringLiteral("/pinceau-de-reglage.png"));
        }
        overlay->setChecked(false);
        QVERIFY(!d.maskTint);

        // Avec une sélection : elle devient le masque du nouveau calque et disparaît
        kind->setCurrentIndex(kind->findText(QStringLiteral("Négatif")));
        s->combineSelection(img::Mask::rect(160, 80, {0, 0, 20, 80}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        stroke(70, 90, 70);
        const int neg = d.active();
        QVERIFY(d.layer(neg).adjustment->kind == img::Adjustment::Kind::Invert);
        QVERIFY(!d.hasSelection());
        QCOMPARE(maskAt(neg, 5, 40), uint8_t(255));  // la sélection
        QCOMPARE(maskAt(neg, 80, 70), uint8_t(255)); // le trait
        QCOMPARE(maskAt(neg, 50, 40), uint8_t(0));

        // Choisir un objet : un clic sur l'objet rouge le met dans le masque d'un nouveau calque, à bord net ; le bouton
        // revient ensuite
        kind->setCurrentIndex(kind->findText(QStringLiteral("Exposition")));
        auto* choose = w.findChild<QToolButton*>(QStringLiteral("adjustmentBrushChooseObject"));
        QVERIFY(choose);
        choose->click();
        QVERIFY(w.tools().adjustmentBrush.chooseObject);
        // Un autre outil éteint le bouton, reprendre le même non ; Alt + clic prélève le gris du masque ciblé
        w.setTool(Tool::AdjustmentBrush);
        QVERIFY(w.tools().adjustmentBrush.chooseObject);
        w.setTool(Tool::Brush);
        QVERIFY(!w.tools().adjustmentBrush.chooseObject);
        w.setTool(Tool::AdjustmentBrush);
        choose->click();
        const int untouched = s->history().index();
        w.tools().foreground = Qt::red;
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(50, 40)); // masque noir
        QCOMPARE(w.tools().foreground, QColor(Qt::black));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(5, 40)); // masque blanc
        QCOMPARE(w.tools().foreground, QColor(Qt::white));
        QVERIFY(w.tools().adjustmentBrush.chooseObject && s->history().index() == untouched);
        const int before = d.layerCount();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(125, 35));
        QCOMPARE(d.layerCount(), before + 1);
        const int obj = d.active();
        QVERIFY(d.layer(obj).adjustment->kind == img::Adjustment::Kind::Exposure);
        QCOMPARE(maskAt(obj, 125, 35), uint8_t(255));
        QCOMPARE(maskAt(obj, 20, 10), uint8_t(0));
        QCOMPARE(label(), QStringLiteral("Nouveau calque de réglage"));
        QVERIFY(!w.tools().adjustmentBrush.chooseObject && !choose->isChecked());
        kind->setCurrentIndex(0);
        stroke(15, 55, 40);
        using K = img::Adjustment::Kind;
        const int light = d.active();
        QVERIFY(d.layer(light).adjustment && d.layer(light).adjustment->kind == K::Light);
        QCOMPARE(maskAt(light, 30, 40), uint8_t(255));
        QCOMPARE(maskAt(light, 30, 65), uint8_t(0));
        auto* editor = w.propertiesPanel()->adjustmentEditor();
        QVERIFY(editor && editor->findChildren<QDoubleSpinBox*>().size() == 6);
        auto* exposure = editor->findChild<QDoubleSpinBox*>("adjustLightExposure");
        QVERIFY(exposure && exposure->value() == 1);
        exposure->setValue(-.75);
        QTRY_COMPARE(d.layer(light).adjustment->exposure, -.75f);
        editor->flush();
        s->undo();
        QCOMPARE(d.layer(light).adjustment->exposure, 1.f);
        s->redo();
        QCOMPARE(d.layer(light).adjustment->exposure, -.75f);
        kind->setCurrentIndex(1);
        stroke(15, 55, 50);
        editor = w.propertiesPanel()->adjustmentEditor();
        QVERIFY(editor && d.activeLayer()->adjustment->kind == K::Vibrance);
        auto* temp = editor->findChild<QDoubleSpinBox*>("adjustTemperature");
        auto* tint = editor->findChild<QDoubleSpinBox*>("adjustTint");
        QVERIFY(temp && tint);
        const auto previous = s->render();
        temp->setValue(51);
        tint->setValue(-18);
        QTRY_COMPARE(d.activeLayer()->adjustment->temperature, 51.f);
        editor->flush();
        QCOMPARE(d.activeLayer()->adjustment->tint, -18.f);
        QVERIFY(previous != s->render());
        // « Utiliser l'ancienne version » décochée au départ ; la pipette Balance des blancs neutralise ce qu'on clique
        auto* legacy = editor->findChild<QCheckBox*>("vibranceLegacy");
        QVERIFY(legacy && !legacy->isChecked() && !d.activeLayer()->adjustment->legacy);
        const auto modern = s->render();
        legacy->setChecked(true);
        QTRY_VERIFY(d.activeLayer()->adjustment->legacy);
        QVERIFY(modern != s->render());
        legacy->setChecked(false);
        auto* balance = editor->findChild<QToolButton*>("whiteBalance");
        QVERIFY(balance && balance->isEnabled());
        balance->click();
        QVERIFY(imagepick::active());
        const auto below = s->sampleBeforeAdjustment({5, 5}, imagepick::sampleSize(), d.activeOrNone());
        QVERIFY(below);
        const auto wanted = img::vibrancetable::whiteBalance({float(below->redF()), float(below->greenF()), float(below->blueF())}, *d.activeLayer()->adjustment);
        QVERIFY(wanted);
        imagepick::clickAt(w.currentCanvas()->mapToGlobal(w.currentCanvas()->fromDoc(QPointF(5.5, 5.5)).toPoint()));
        QCOMPARE(int(temp->value()), wanted->first);
        QCOMPARE(int(tint->value()), wanted->second);
        balance->click();
        QVERIFY(!imagepick::active());
        editor->flush();
        s->setActiveLayer(light);
        QTRY_COMPARE(w.taskBar()->findChild<QComboBox*>("adjustmentTaskKind")->currentIndex(), 0);
    }

    // Hors du RVB 8 et 16 bits, l'entrée Lumière fait un calque Luminosité/Contraste ; un tel calque actif reçoit les traits de
    // Lumière dans tout document (PhotoCraft #25441)
    void adjustmentBrushLight()
    {
        using K = img::Adjustment::Kind;
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const img::PixelFormat formats[] = {{}, {img::ColorMode::Rgb, img::SampleType::U16}, {img::ColorMode::Grayscale}, {img::ColorMode::Cmyk}, {img::ColorMode::Lab}, {img::ColorMode::Rgb, img::SampleType::F32}};
        for (const img::PixelFormat& f : formats) {
            CanvasWidget* canvas = w.newDocument(160, 80, true);
            QTRY_VERIFY(canvas->width() > 50);
            Session* s = canvas->session();
            img::Document& d = s->doc();
            d.layer(0).pixels.fillRect({0, 0, 160, 80}, {170, 170, 170, 255});
            if (f.mode != img::ColorMode::Rgb) QVERIFY(img::convertMode(d, f.mode, false, "Fond"));
            if (f.sample != img::SampleType::U8) QVERIFY(img::convertDepth(d, f.sample, false, "Fond", "Fond"));
            s->notifyPixels(QRect(0, 0, 160, 80));
            s->commit(QStringLiteral("Mode"));
            const bool classic = f.mode != img::ColorMode::Rgb || f.sample == img::SampleType::F32;
            const QByteArray mode = QByteArray::number(int(f.mode)) + '/' + QByteArray::number(int(f.sample));
            w.setTool(Tool::AdjustmentBrush);
            w.tools().adjustmentBrush.brush = {.size = 20, .hardness = 1};
            w.tools().adjustmentBrush.brush.smoothing.amount = 0;
            auto* kind = w.findChild<QComboBox*>(QStringLiteral("adjustmentBrushKind"));
            kind->setCurrentIndex(0);
            const auto click = [&](double x) { QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({x, 40}).toPoint()); };
            const auto maskAt = [&](int x) { return int(d.activeLayer()->mask->value(x, 40)); };
            click(30);
            QCOMPARE(d.layerCount(), 2);
            QCOMPARE(d.activeLayer()->name, std::string("Lumière 1"));
            const auto made = d.activeLayer()->adjustment;
            QVERIFY2(made && made->kind == (classic ? K::BrightnessContrast : K::Light), mode.constData());
            if (classic) QVERIFY(made->brightness == 50 && made->contrast == 50 && !made->legacy);
            QVERIFY(maskAt(30) == 255 && maskAt(120) == 0);
            const auto gray = [&](int x) { return s->render().pixelColor(x, 40).green(); };
            QVERIFY2(gray(30) > gray(80) + 10, (mode + " : " + QByteArray::number(gray(30)) + " " + QByteArray::number(gray(80))).constData());
            click(120);
            QCOMPARE(d.layerCount(), 2);
            QVERIFY(maskAt(30) == 255 && maskAt(120) == 255);
            QVERIFY(d.activeLayer()->adjustment == made); // les valeurs ne changent pas
            // Un calque Luminosité/Contraste devenu actif choisit Lumière, garde ses valeurs et reçoit le trait
            kind->setCurrentIndex(kind->findText(QStringLiteral("Courbes")));
            const img::Adjustment own{.kind = K::BrightnessContrast, .brightness = 20, .contrast = 10, .legacy = true};
            s->newAdjustmentLayer(own, QStringLiteral("Mien"), QStringLiteral("Mien"));
            const auto mine = d.activeLayer()->adjustment;
            QTRY_COMPARE(kind->currentText(), QStringLiteral("Lumière"));
            w.tools().adjustmentBrush.subtract = true;
            click(30);
            w.tools().adjustmentBrush.subtract = false;
            QCOMPARE(d.layerCount(), 3);
            QCOMPARE(d.activeLayer()->name, std::string("Mien"));
            QVERIFY(d.activeLayer()->adjustment == mine);
            QVERIFY(maskAt(30) == 0 && maskAt(120) == 255);
        }
    }

    // Graine d'un calque Grain : celle du premier trait, ou de la première modification d'un calque du menu ; elle reste
    // ensuite, et deux calques n'ont pas le même motif (PhotoCraft #25442)
    void grainLayerSeeds()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(120, 80, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto grain = [&] { return *s->doc().activeLayer()->adjustment; };
        w.setTool(Tool::AdjustmentBrush);
        w.tools().adjustmentBrush.entry = adjustmentBrushEntryOf(img::Adjustment::Kind::Grain);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({30, 40}).toPoint());
        QVERIFY(s->doc().activeLayer()->adjustment);
        const int first = grain().grainSeed;
        QVERIFY(first != 0 && grain().grainAmount == 50);
        img::Adjustment zero;
        zero.kind = img::Adjustment::Kind::Grain;
        zero.grainAmount = 0;
        s->newAdjustmentLayer(zero, QStringLiteral("Grain 2"), QStringLiteral("Grain"));
        QCOMPARE(grain().grainSeed, 0);
        const int at = s->doc().active();
        img::Adjustment edit = zero;
        edit.grainAmount = 30;
        s->setLayerAdjustment(at, edit); // l'aperçu, puis la validation : même motif
        const int second = grain().grainSeed;
        QCOMPARE(second, first + 1);
        s->setLayerAdjustment(at, zero);
        edit.grainAmount = 60;
        s->setLayerAdjustment(at, edit);
        QCOMPARE(grain().grainSeed, second);
    }

    // Le pointeur dit avant l'appui qu'un verrou refuse le trait ou le dégradé (PhotoCraft #28277)
    void lockedLayerCursors()
    {
        const auto capsOff = qScopeGuard([] { CapsLock::instance().force(std::nullopt); });
        CapsLock::instance().force(false);
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(120, 80, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 120, 80}, {90, 120, 150, 255});
        s->commit(QStringLiteral("Fond"));
        QVERIFY(s->setHistorySource(s->history().index()));
        const auto forbidden = [&](Tool t) {
            w.setTool(t == Tool::Hand ? Tool::Move : Tool::Hand);
            w.setTool(t);
            return canvas->cursor().shape() == Qt::ForbiddenCursor;
        };
        const QList<Tool> stopped{Tool::Brush, Tool::Pencil, Tool::PaintBucket, Tool::Dodge, Tool::CloneStamp};
        const QList<Tool> allOnly{Tool::Eraser, Tool::Gradient, Tool::PatternStamp, Tool::Healing, Tool::SpotHealing, Tool::Remove, Tool::MixerBrush,
                                  Tool::HistoryBrush, Tool::ArtHistoryBrush, Tool::Blur, Tool::Sharpen, Tool::Smudge, Tool::Burn, Tool::Sponge};
        const auto check = [&](bool a, bool b) {
            for (const Tool t : stopped) QVERIFY2(forbidden(t) == a, qPrintable(QString::number(int(t))));
            for (const Tool t : allOnly) QVERIFY2(forbidden(t) == b, qPrintable(QString::number(int(t))));
        };
        const int at = s->doc().active();
        check(false, false);
        s->setLayerLocks(at, img::LockAll);
        check(true, true);
        s->setLayerLocks(at, img::LockPixels);
        check(true, false);
        s->setLayerLocks(at, img::LockTransparency | img::LockPosition);
        check(false, false);
        // Masqué : les pixels verrouillés n'arrêtent plus le pointeur, Tout verrouiller si
        s->doc().activeLayer()->visible = false;
        s->setLayerLocks(at, img::LockPixels);
        QVERIFY(!forbidden(Tool::Brush));
        s->setLayerLocks(at, img::LockAll);
        QVERIFY(forbidden(Tool::Brush));
        // Le masque se peint malgré le verrou
        s->doc().activeLayer()->visible = true;
        s->setLayerLocks(at, 0);
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        s->setLayerLocks(at, img::LockAll);
        s->setEditingMask(true);
        QVERIFY(!forbidden(Tool::Brush));
        s->setEditingMask(false);
        QVERIFY(forbidden(Tool::Brush));
    }

    // Sur un calque de texte, les outils de peinture relevés montrent le curseur interdit ; pas sur son masque, ni masqué
    // (PhotoCraft #28274)
    void typeLayerCursors()
    {
        const auto capsOff = qScopeGuard([] { CapsLock::instance().force(std::nullopt); });
        CapsLock::instance().force(false);
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(120, 80, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        s->addLayer();
        s->doc().activeLayer()->text = std::make_shared<const img::TextContent>();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 120, 80}, {90, 120, 150, 255});
        s->commit(QStringLiteral("Texte"));
        const auto forbidden = [&](Tool t) {
            w.setTool(t == Tool::Hand ? Tool::Move : Tool::Hand);
            w.setTool(t);
            return canvas->cursor().shape() == Qt::ForbiddenCursor;
        };
        const QList<Tool> masks{Tool::Brush, Tool::Pencil, Tool::Eraser, Tool::PaintBucket, Tool::CloneStamp, Tool::PatternStamp, Tool::Healing,
                                Tool::SpotHealing, Tool::MixerBrush, Tool::Blur, Tool::Smudge, Tool::Dodge};
        const QList<Tool> others{Tool::Remove, Tool::HistoryBrush, Tool::BackgroundEraser, Tool::MagicEraser, Tool::ColorReplacement};
        for (const Tool t : masks + others) QVERIFY2(forbidden(t), qPrintable(QString::number(int(t))));
        for (const Tool t : {Tool::Gradient, Tool::Move, Tool::RectMarquee, Tool::Eyedropper}) QVERIFY2(!forbidden(t), qPrintable(QString::number(int(t))));
        s->doc().activeLayer()->visible = false;
        for (const Tool t : masks) QVERIFY2(!forbidden(t), qPrintable(QString::number(int(t))));
        s->doc().activeLayer()->visible = true;
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        s->setEditingMask(true);
        for (const Tool t : masks) QVERIFY2(!forbidden(t), qPrintable(QString::number(int(t))));
        s->setEditingMask(false);
        QVERIFY(forbidden(Tool::Pencil));
    }

    // Objet dynamique et calque de remplissage : curseur interdit dans tous les modes et toutes les profondeurs, sauf le Pinceau
    // qui crée un calque au-dessus d'un objet dynamique (PhotoCraft #28282)
    void smartAndFillCursors()
    {
        const auto capsOff = qScopeGuard([] { CapsLock::instance().force(std::nullopt); });
        CapsLock::instance().force(false);
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const QList<Tool> tools{Tool::Brush, Tool::Pencil, Tool::Eraser, Tool::PaintBucket, Tool::CloneStamp, Tool::PatternStamp, Tool::HistoryBrush,
                                Tool::ArtHistoryBrush, Tool::Blur, Tool::Sharpen, Tool::Dodge, Tool::Burn, Tool::Sponge, Tool::Smudge, Tool::SpotHealing,
                                Tool::Healing, Tool::MixerBrush, Tool::BackgroundEraser, Tool::MagicEraser, Tool::ColorReplacement};
        for (const auto format : {img::PixelFormat{}, img::PixelFormat{img::ColorMode::Rgb, img::SampleType::U16}, img::PixelFormat{img::ColorMode::Cmyk, img::SampleType::U8}})
        for (const bool smart : {true, false}) {
            CanvasWidget* canvas = w.newDocument(120, 80, true);
            QTRY_VERIFY(canvas->width() > 50);
            Session* s = canvas->session();
            s->doc().color.format = format;
            s->addLayer();
            s->doc().activeLayer()->pixels.fillRect({0, 0, 120, 80}, {90, 120, 150, 255});
            s->commit(QStringLiteral("Calque"));
            if (smart) QVERIFY(img::convertToSmartObject(s->doc()));
            else s->doc().activeLayer()->fill = std::make_shared<const img::FillContent>();
            const auto forbidden = [&](Tool t) {
                w.setTool(t == Tool::Hand ? Tool::Move : Tool::Hand);
                w.setTool(t);
                return canvas->cursor().shape() == Qt::ForbiddenCursor;
            };
            for (const Tool t : tools) QVERIFY2(forbidden(t), qPrintable(QString::number(int(t))));
            w.tools().createNewLayerWhenBrushing = true;
            QCOMPARE(forbidden(Tool::Brush), !smart);
            QVERIFY(forbidden(Tool::Pencil));
            const int at = s->doc().active();
            s->setLayerLocks(at, img::LockAll);
            QCOMPARE(forbidden(Tool::Brush), !smart); // le nouveau calque n'est pas verrouillé (PhotoCraft #31702)
            s->setLayerLocks(at, 0);
            w.tools().createNewLayerWhenBrushing = false;
            s->doc().activeLayer()->visible = false;
            QVERIFY(!forbidden(Tool::Pencil));
        }
    }

    // Un outil qui peint, pressé sur un texte, une forme, un remplissage ou un objet dynamique : la question de la pixellisation,
    // une étape « Pixelliser le calque », et rien de peint par cet appui (PhotoCraft #12888, #17562, #27756)
    void paintToolsAskToRasterize()
    {
        enum Kind { Text, Shape, Fill, Smart };
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.tools().createNewLayerWhenBrushing = false;
        w.tools().gradient.classic = true;
        const auto make = [&](Kind kind) {
            CanvasWidget* canvas = w.newDocument(200, 150, true);
            Session* s = canvas->session();
            s->addLayer();
            img::Layer& l = *s->doc().activeLayer();
            l.pixels.fillRect({0, 0, 200, 150}, {90, 120, 150, 255});
            if (kind == Text) {
                img::TextContent text;
                text.text = "Titre";
                l.text = std::make_shared<const img::TextContent>(text);
            } else if (kind == Smart) {
                img::convertToSmartObject(s->doc());
            } else {
                l.fill = std::make_shared<const img::FillContent>();
                if (kind == Shape) {
                    l.shape = true;
                    l.vmask = img::VectorMask{};
                    l.vmask->path = img::rectShape(20, 20, 150, 100);
                }
            }
            s->commit(QStringLiteral("Préparation"));
            return canvas;
        };
        QString asked;
        int buttons = 0;
        const auto press = [&](CanvasWidget* canvas, bool ok) {
            asked.clear();
            buttons = 0;
            QTimer::singleShot(0, &w, [&] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    asked = box->text();
                    buttons = int(box->buttons().size());
                    QAbstractButton* yes = box->button(QMessageBox::Ok);
                    if (ok && yes) yes->click();
                    else box->reject();
                }
            });
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({60., 60.}).toPoint());
            QCoreApplication::processEvents();
        };
        for (const Kind kind : {Text, Shape, Fill, Smart})
            for (const Tool t : {Tool::Brush, Tool::Eraser, Tool::PatternStamp, Tool::Blur, Tool::PaintBucket}) {
                CanvasWidget* canvas = make(kind);
                QTRY_VERIFY(canvas->width() > 100);
                Session* s = canvas->session();
                w.setTool(t);
                const int before = s->history().index();
                press(canvas, false);
                QVERIFY2(asked.contains(QStringLiteral("doit être pixellisé")), qPrintable(QStringLiteral("%1/%2 : %3").arg(kind).arg(int(t)).arg(asked)));
                QCOMPARE(buttons, kind == Text || kind == Smart ? 3 : 2);
                QCOMPARE(s->history().index(), before);
                press(canvas, true);
                QCOMPARE(s->history().index(), before + 1);
                QCOMPARE(QString::fromStdString(s->history().label(before + 1)), QStringLiteral("Pixelliser le calque"));
                const img::Layer& l = *s->doc().activeLayer();
                QVERIFY(l.hasPixels() && !l.text && !l.smart && !l.shape && !l.fill);
            }
        // Un verrou se dit avant la question, et le masque se peint sans elle
        {
            CanvasWidget* canvas = make(Shape);
            QTRY_VERIFY(canvas->width() > 100);
            Session* s = canvas->session();
            w.setTool(Tool::Brush);
            s->setLayerLocks(s->doc().active(), img::LockPixels);
            press(canvas, false);
            QVERIFY(!asked.contains(QStringLiteral("doit être pixellisé")));
            QVERIFY(s->doc().activeLayer()->shape);
        }
        // Le Dégradé classique dit pourquoi il ne peut rien sur un texte ou un objet dynamique ; Retirer ignore un texte
        for (const Kind kind : {Text, Smart}) {
            CanvasWidget* canvas = make(kind);
            QTRY_VERIFY(canvas->width() > 100);
            const int before = canvas->session()->history().index();
            w.setTool(Tool::Gradient);
            QSignalSpy refused(canvas, &CanvasWidget::refused);
            press(canvas, false);
            QCOMPARE(refused.count(), 1);
            if (kind == Text) {
                w.setTool(Tool::Remove);
                press(canvas, false);
                QVERIFY(asked.isEmpty());
            }
            QCOMPARE(canvas->session()->history().index(), before);
        }
    }

    // Alt avec un outil de forme : l'appui prélève le premier plan et le Fond, le curseur l'annonce (PhotoCraft #13245, #28276)
    void shapeAltEyedropper()
    {
        const auto capsOff = qScopeGuard([] { CapsLock::instance().force(std::nullopt); });
        CapsLock::instance().force(false);
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 150, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 100, 150}, {220, 30, 30, 255});
        s->commit(QStringLiteral("Rouge"));
        const QColor red(220, 30, 30);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint a, QPoint b, Qt::KeyboardModifiers press, Qt::KeyboardModifiers rest) {
            QTest::mousePress(canvas, Qt::LeftButton, press, a);
            QMouseEvent move(QEvent::MouseMove, b, canvas->mapToGlobal(b), Qt::NoButton, Qt::LeftButton, rest);
            QApplication::sendEvent(canvas, &move);
            QTest::mouseRelease(canvas, Qt::LeftButton, rest, b);
        };
        const auto reset = [&] {
            w.tools().foreground = Qt::black;
            w.tools().shape.fill = Qt::green;
        };
        const Qt::KeyboardModifiers alt = Qt::AltModifier, shiftAlt = Qt::AltModifier | Qt::ShiftModifier;
        const int layers = s->doc().layerCount(), step = s->history().index();
        for (const Tool t : {Tool::Rectangle, Tool::EllipseShape, Tool::Triangle, Tool::Polygon, Tool::Star, Tool::Line, Tool::CustomShape}) {
            w.setTool(t);
            const bool draws = t == Tool::Star || t == Tool::Line;
            for (const auto mods : {alt, shiftAlt}) {
                if (mods == shiftAlt && draws) continue;
                reset();
                drag(at(50, 50), at(50, 50), mods, mods);
                QCOMPARE(w.tools().foreground, red);
                QCOMPARE(w.tools().shape.fill, red);
                drag(at(50, 50), at(150, 50), mods, mods); // la couleur sous le relâchement
                QCOMPARE(w.tools().foreground, QColor(Qt::white));
                QCOMPARE(w.tools().shape.fill, QColor(Qt::white));
            }
            QCOMPARE(s->doc().layerCount(), layers);
            QCOMPARE(s->history().index(), step);
        }
        // Le curseur l'annonce sur l'image, pas à côté
        w.setTool(Tool::Rectangle);
        const auto image = [&](QPoint p, Qt::KeyboardModifiers mods) {
            QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::NoButton, mods);
            QApplication::sendEvent(canvas, &move);
            // L'état des touches lu par le curseur est celui du dernier événement de clavier
            if (mods) QTest::keyPress(canvas, Qt::Key_Alt, mods);
            else QTest::keyRelease(canvas, Qt::Key_Alt);
            const QImage out = canvas->cursor().pixmap().toImage();
            if (mods) QTest::keyRelease(canvas, Qt::Key_Alt);
            return out;
        };
        const QImage own = image(at(50, 50), Qt::NoModifier);
        const QImage pipette = image(at(50, 50), alt);
        QVERIFY(pipette != own);
        QCOMPARE(image(at(50, 50), Qt::NoModifier), own);
        QVERIFY(image(at(-20, 50), alt) != pipette);
        // Mode Pixels : la forme se dessine
        reset();
        w.tools().shape.mode = ToolState::ShapeMode::Pixels;
        QVERIFY(image(at(50, 50), alt) != pipette);
        w.tools().shape.mode = ToolState::ShapeMode::Shape;
        // Alt enfoncé après l'appui : la forme part toujours de son centre
        drag(at(100, 75), at(140, 95), Qt::NoModifier, alt);
        QCOMPARE(w.tools().foreground, QColor(Qt::black));
        QCOMPARE(s->doc().layerCount(), layers + 1);
        QVERIFY(s->doc().activeLayer()->shape);
        // Calque de forme actif : Alt ne prélève plus
        QVERIFY(image(at(20, 20), alt) != pipette);
        drag(at(20, 20), at(60, 60), alt, alt);
        QCOMPARE(w.tools().foreground, QColor(Qt::black));
    }

    // Transformer une partie choisie de l'arrière-plan le laisse arrière-plan ; le vide prend la couleur d'arrière-plan
    // (PhotoCraft #28099)
    void transformBackgroundSelection()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto px = [&](int x, int y) { return s->doc().layer(0).pixelAt(x, y); };
        const img::Rgba8 black{0, 0, 0, 255}, white{255, 255, 255, 255}, red{255, 0, 0, 255};
        QVERIFY(s->doc().hasBackground());
        s->doc().layer(0).pixels.fillRect({0, 0, 50, 80}, black);
        s->commit(QStringLiteral("Noir"));
        const std::string name = s->doc().layer(0).name;
        const auto locks = s->doc().layer(0).locks;
        w.tools().background = QColor(255, 0, 0);
        for (const bool feather : {false, true})
            for (const int way : {0, 1, 2}) {
                img::Mask sel = img::Mask::rect(100, 80, {10, 20, 50, 40});
                if (feather) sel = img::featherSelection(sel, 4, false);
                s->doc().setSelection(sel);
                s->commit(QStringLiteral("Sélection"));
                const int before = s->history().index();
                TransformState& t = w.tools().transform;
                QVERIFY(canvas->beginTransform(way == 1 ? CanvasWidget::TransformMode::Warp : way == 2 ? CanvasWidget::TransformMode::Distort : CanvasWidget::TransformMode::Free));
                if (!feather) QCOMPARE(px(15, 40), red); // l'aperçu le montre déjà
                if (way == 1)
                    for (auto& p : t.warp->mesh->points) p[0] += 20;
                else if (way == 2)
                    for (QPointF& c : *t.quad) c.rx() += 20;
                else t.x += 20;
                QVERIFY(canvas->commitTransform());
                QVERIFY(s->doc().hasBackground());
                QCOMPARE(s->doc().layer(0).name, name);
                QCOMPARE(s->doc().layer(0).locks, locks);
                if (feather) {
                    for (int x = 0; x < 100; ++x) QVERIFY2(px(x, 40).a >= 254, qPrintable(QString::number(x)));
                } else {
                    QCOMPARE(px(15, 40), red);
                    QCOMPARE(px(5, 40), black);
                    QCOMPARE(px(60, 40), black);
                    QCOMPARE(px(75, 40), white);
                }
                s->undo();
                QCOMPARE(s->history().index(), before);
                QCOMPARE(px(15, 40), black);
                // Annulée, la transformation remet tout
                QVERIFY(canvas->beginTransform());
                canvas->cancelTransform();
                QCOMPARE(px(15, 40), black);
                QVERIFY(s->doc().hasBackground());
            }
        // Sans sélection, il devient un calque ordinaire
        s->deselect();
        QVERIFY(canvas->beginTransform());
        w.tools().transform.x += 20;
        QVERIFY(canvas->commitTransform());
        QVERIFY(!s->doc().hasBackground());
    }

    // Ctrl : la flèche du Déplacement avec les outils Texte hors de la saisie, et Ctrl + flèches déplacent le calque avec tous
    // les outils qui cèdent l'appui (PhotoCraft #28294)
    void ctrlMovesWithTools()
    {
        const auto capsOff = qScopeGuard([] { CapsLock::instance().force(std::nullopt); });
        CapsLock::instance().force(false);
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 120, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        s->addLayer();
        d.activeLayer()->pixels.fillRect({40, 40, 20, 20}, {200, 0, 0, 255});
        s->commit(QStringLiteral("Carré"));
        const auto left = [&] { return img::contentBounds(*d.activeLayer()).x; };
        const QCursor mover = paintcursors::arrowWithIcon(QLatin1String(toolInfo(Tool::Move).icon), canvas->devicePixelRatioF());
        const auto held = [&] {
            const QPointF p = canvas->fromDoc({100, 60});
            QTest::keyPress(canvas, Qt::Key_Control, Qt::ControlModifier);
            QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::NoButton, Qt::ControlModifier);
            QApplication::sendEvent(canvas, &move);
            const QCursor seen = canvas->cursor();
            QTest::keyRelease(canvas, Qt::Key_Control, Qt::NoModifier);
            return seen;
        };
        for (const Tool t : {Tool::Type, Tool::VerticalType, Tool::HorizontalTypeMask, Tool::VerticalTypeMask}) {
            w.setTool(t);
            QCOMPARE(held(), mover);
            QVERIFY(canvas->cursor() != mover);
        }
        int x = left();
        for (const Tool t : {Tool::Type, Tool::Brush, Tool::Eyedropper, Tool::RectMarquee, Tool::Gradient}) {
            w.setTool(t);
            QTest::keyClick(canvas, Qt::Key_Right, Qt::ControlModifier);
            QCOMPARE(left(), ++x);
            QTest::keyClick(canvas, Qt::Key_Right, Qt::ControlModifier | Qt::ShiftModifier);
            QCOMPARE(left(), x += 10);
        }
        for (const Tool t : {Tool::Crop, Tool::Hand}) {
            w.setTool(t);
            QTest::keyClick(canvas, Qt::Key_Right, Qt::ControlModifier);
            QCOMPARE(left(), x);
        }
        // Un contour de sélection : seul, il suit les flèches ; avec Ctrl, ce sont ses pixels
        w.setTool(Tool::RectMarquee);
        s->combineSelection(img::Mask::rect(200, 120, {0, 0, 200, 120}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        QTest::keyClick(canvas, Qt::Key_Right, Qt::NoModifier);
        QCOMPARE(left(), x);
        QTest::keyClick(canvas, Qt::Key_Right, Qt::ControlModifier);
        QCOMPARE(left(), x + 1);
        s->deselect();
        // Pendant la saisie, les touches restent au texte
        w.setTool(Tool::Type);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({150, 100}).toPoint());
        QVERIFY(canvas->isEditingText());
        QVERIFY(held() != mover);
        QTest::keyClick(canvas, Qt::Key_Escape);
    }

    // Ctrl+Tab suit l'ordre d'ouverture, pas celui des onglets (PhotoCraft #27775)
    void documentCycle()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTabWidget* tabs = w.documentArea()->tabs();
        std::vector<CanvasWidget*> opened;
        for (int i = 0; i < 4; ++i) opened.push_back(w.newDocument(40 + i, 30, true));
        tabs->tabBar()->moveTab(3, 1);
        w.documentArea()->activateWindow();
        tabs->setCurrentIndex(w.documentArea()->indexOf(opened[0]));
        w.command(QStringLiteral("window.arrange.newWindowForDocument"))->trigger(); // une seconde vue ne compte pas
        QCOMPARE(w.currentSession(), opened[0]->session());
        QCOMPARE(w.command(QStringLiteral("window.nextDocument"))->shortcut(), QKeySequence(QStringLiteral("Ctrl+Tab")));
        for (const int i : {1, 2, 3, 0}) {
            QTest::keyClick(w.currentCanvas(), Qt::Key_Tab, Qt::ControlModifier);
            QCOMPARE(w.currentCanvas(), opened[static_cast<size_t>(i)]);
        }
        for (const int i : {3, 2, 1, 0}) {
            QTest::keyClick(w.currentCanvas(), Qt::Key_Backtab, Qt::ControlModifier | Qt::ShiftModifier);
            QCOMPARE(w.currentCanvas(), opened[static_cast<size_t>(i)]);
        }
        // Un document flottant passe devant ; l'accueil s'efface
        tabs->setCurrentIndex(w.documentArea()->indexOf(opened[1]));
        w.command(QStringLiteral("window.arrange.floatInWindow"))->trigger();
        tabs->setCurrentIndex(w.documentArea()->indexOf(opened[0]));
        w.command(QStringLiteral("window.home"))->trigger();
        w.command(QStringLiteral("window.nextDocument"))->trigger();
        QCOMPARE(w.currentCanvas(), opened[1]);
        QVERIFY(opened[1]->isVisible());
        // Un trait en cours n'est pas interrompu
        w.setTool(Tool::Brush);
        const QPoint centre = opened[1]->rect().center();
        QTest::mousePress(opened[1], Qt::LeftButton, {}, centre);
        w.command(QStringLiteral("window.nextDocument"))->trigger();
        QCOMPARE(w.currentCanvas(), opened[1]);
        QTest::mouseRelease(opened[1], Qt::LeftButton, {}, centre);
        for (CanvasWidget* c : opened) c->session()->markSaved({});
    }

    // Main et Zoom momentanés : seul le document de l'appui bouge, qu'il soit en mosaïque ou flottant (PhotoCraft #27038, #28534)
    void heldSpaceOtherDocument()
    {
        MainWindow w;
        w.resize(1500, 900);
        w.show();
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        for (const char* arrange : {"tile", "floatInWindow"}) {
            CanvasWidget* a = w.newDocument(1600, 1200, true);
            CanvasWidget* b = w.newDocument(1600, 1200, true);
            w.command(QStringLiteral("window.arrange.") + QLatin1String(arrange))->trigger();
            QApplication::processEvents();
            QVERIFY(b->isVisible());
            if (!a->isVisible()) w.documentArea()->tabs()->setCurrentIndex(w.documentArea()->indexOf(a));
            QTRY_VERIFY(a->isVisible() && b->isVisible() && a->width() > 60 && b->width() > 60);
            w.setTool(Tool::Brush);
            const auto drag = [](CanvasWidget* on, QPoint by, Qt::KeyboardModifiers mods) {
                const QPoint from = on->rect().center();
                QTest::mousePress(on, Qt::LeftButton, mods, from);
                for (int i = 1; i <= 4; ++i) {
                    const QPointF to = from + by * i / 4;
                    QMouseEvent move(QEvent::MouseMove, to, on->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, mods);
                    QApplication::sendEvent(on, &move);
                }
                QTest::mouseRelease(on, Qt::LeftButton, mods, from + by);
            };
            for (auto [here, other] : {std::pair{a, b}, {b, a}}) {
                // Le clavier est à l'autre document ; la barre tenue vaut pour celui de l'appui
                for (CanvasWidget* keys : {here, other}) {
                    keys->window()->activateWindow(); // une fenêtre flottante a le sien
                    keys->setFocus();
                    QTRY_VERIFY(keys->hasFocus());
                    here->zoomActual();
                    other->zoomActual();
                    const QPointF mine = here->fromDoc({0, 0}), theirs = other->fromDoc({0, 0});
                    const int steps = here->session()->history().index();
                    QTest::keyPress(keys, Qt::Key_Space);
                    drag(here, {24, 16}, {});
                    QVERIFY(here->zoom() == 1 && other->zoom() == 1);
                    QVERIFY(here->fromDoc({0, 0}) != mine);
                    QCOMPARE(other->fromDoc({0, 0}), theirs);
                    // Ctrl puis Alt : Zoom avant et arrière
                    const QPointF pressed = here->toDoc(here->rect().center());
                    QTest::mouseClick(here, Qt::LeftButton, Qt::ControlModifier, here->rect().center());
                    QVERIFY(here->zoom() > 1 && other->zoom() == 1);
                    QVERIFY(QLineF(here->toDoc(here->rect().center()), pressed).length() < 1);
                    QTest::mouseClick(here, Qt::LeftButton, Qt::AltModifier, here->rect().center());
                    QCOMPARE(here->zoom(), 1.0);
                    QCOMPARE(other->fromDoc({0, 0}), theirs);
                    QTest::keyRelease(QApplication::focusWidget(), Qt::Key_Space);
                    QVERIFY(!here->spaceHeld() && !other->spaceHeld());
                    QCOMPARE(here->session()->history().index(), steps); // aucun trait
                    QCOMPARE(w.tools().tool, Tool::Brush);
                }
                // L'outil Main avec Ctrl ou Alt
                w.setTool(Tool::Hand);
                other->zoomActual();
                here->zoomActual();
                const QPointF theirs = other->fromDoc({0, 0});
                QTest::mouseClick(here, Qt::LeftButton, Qt::ControlModifier, here->rect().center());
                QVERIFY(here->zoom() > 1);
                QTest::mouseClick(here, Qt::LeftButton, Qt::AltModifier, here->rect().center());
                QCOMPARE(here->zoom(), 1.0);
                QVERIFY(other->zoom() == 1 && other->fromDoc({0, 0}) == theirs);
                w.setTool(Tool::Brush);
            }
            // Le clavier parti ailleurs que dans un document : la barre n'est plus tenue
            a->setFocus();
            QTest::keyPress(a, Qt::Key_Space);
            QVERIFY(a->spaceHeld());
            w.setFocusPolicy(Qt::StrongFocus);
            w.setFocus();
            QTRY_VERIFY(!a->hasFocus());
            QVERIFY(!a->spaceHeld() && !b->spaceHeld());
        }
    }

    // Une fenêtre flottante tient plusieurs documents : rangée d'onglets dès le deuxième (PhotoCraft #19797, #20664), dépôt
    // d'un onglet ou d'une fenêtre sur sa barre de titre ou sa rangée, fermeture, zoom
    // Un panneau ancré à côté des documents ou dessous commence petit, et ce sont les documents qui font la place (PhotoCraft #28298)
    void newDockSize()
    {
        QSettings().remove(QStringLiteral("window"));
        MainWindow w;
        w.resize(1600, 1000);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(400, 300, true);
        auto* dm = w.findChild<ads::CDockManager*>();
        const auto dock = [&](const char* id) { return dm->findDockWidget(QLatin1String(id)); };
        const auto size = [&](const char* id) { return dock(id)->dockAreaWidget()->size(); };
        const auto near = [](int a, int b) { return std::abs(a - b) <= 2; };
        const auto press = [&] { // un appui note les tailles, comme au début d'un glisser
            QMouseEvent e(QEvent::MouseButtonPress, {5, 5}, w.statusBar()->mapToGlobal(QPointF(5, 5)), Qt::LeftButton, Qt::LeftButton, {});
            QApplication::sendEvent(w.statusBar(), &e);
        };
        QTest::qWait(50);
        press();
        const int column = size("layers").width();
        // À côté : 238 points ; la colonne de droite garde sa largeur
        dm->addDockWidget(ads::LeftDockWidgetArea, dock("paths"));
        QTRY_VERIFY2(near(size("paths").width(), std::max(238, dock("paths")->dockAreaWidget()->minimumSizeHint().width())), qPrintable(QString::number(size("paths").width())));
        QVERIFY2(near(size("layers").width(), column), qPrintable(QStringLiteral("%1 %2").arg(size("layers").width()).arg(column)));
        // Dessous : 140 points pour Tracés ; un autre panneau prend la part qu'ADS lui donne
        press();
        dm->addDockWidget(ads::BottomDockWidgetArea, dock("paths"), dm->centralWidget()->dockAreaWidget());
        QTRY_VERIFY2(near(size("paths").height(), std::max(140, dock("paths")->dockAreaWidget()->minimumSizeHint().height())), qPrintable(QString::number(size("paths").height())));
        QVERIFY(near(size("layers").width(), column));
        press();
        dm->addDockWidget(ads::BottomDockWidgetArea, dock("channels"));
        QTRY_VERIFY2(near(size("channels").height(), std::max(140, dock("channels")->dockAreaWidget()->minimumSizeHint().height())), qPrintable(QString::number(size("channels").height())));
        // Une fenêtre qui flottait déjà garde sa largeur
        dock("swatches")->setFloating();
        auto* window = dock("swatches")->dockContainer()->floatingWidget();
        QTRY_VERIFY(window->isVisible());
        window->resize(330, 400);
        QTest::qWait(30);
        press();
        dm->addDockWidget(ads::LeftDockWidgetArea, dock("swatches"));
        QTRY_VERIFY2(near(size("swatches").width(), 330), qPrintable(QString::number(size("swatches").width())));
        QVERIFY(near(size("layers").width(), column));
        // Contre un autre panneau, la taille reste celle d'ADS
        press();
        const int half = size("layers").height();
        dm->addDockWidget(ads::BottomDockWidgetArea, dock("gradients"), dock("layers")->dockAreaWidget());
        QTest::qWait(50);
        QVERIFY(size("gradients").height() > half / 4);
        // Montage : bas
        w.command(QStringLiteral("window.panel.timeline"))->trigger();
        QTRY_VERIFY(!dock("timeline")->isClosed() && size("timeline").height() > 0);
        QVERIFY2(size("timeline").height() <= std::max(170, dock("timeline")->dockAreaWidget()->minimumSizeHint().height()), qPrintable(QString::number(size("timeline").height())));
        QSettings().remove(QStringLiteral("window"));
    }

    // Faute de place, les onglets de derrière raccourcissent leur titre, l'actif garde le sien, et la liste de débordement ne
    // vient qu'après ; une fenêtre flottante garde ses titres entiers (PhotoCraft #27806)
    void tabsShortenFirst()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        DocumentArea* area = w.documentArea();
        QTabWidget* tabs = area->tabs();
        auto* button = tabs->findChild<QToolButton*>(QStringLiteral("documentOverflow"));
        QVERIFY(button);
        for (int i = 0; i < 2; ++i) w.newDocument(40, 30, true);
        QTest::qWait(50);
        const int whole = tabs->tabBar()->tabRect(0).width();
        QCOMPARE(tabs->tabBar()->tabRect(1).width(), whole); // les deux tiennent : titres entiers
        const auto check = [&](const QTabWidget* t) {
            const QTabBar* bar = t->tabBar();
            for (int i = 0; i < bar->count(); ++i) {
                const int width = bar->tabRect(i).width();
                if (i == bar->currentIndex() ? width < whole : width >= whole) return false;
                const QWidget* close = bar->tabButton(i, QTabBar::RightSide);
                if (!close || !bar->tabRect(i).contains(close->geometry())) return false; // la croix reste
            }
            return true;
        };
        while (whole * tabs->count() <= tabs->width()) w.newDocument(40, 30, true);
        w.newDocument(40, 30, true);
        QTRY_VERIFY(check(tabs));
        QVERIFY(!button->isVisible());
        QVERIFY(tabs->tabBar()->tabRect(tabs->count() - 1).right() < tabs->width());
        // Un autre document devient l'actif : c'est lui qui retrouve son titre entier
        tabs->setCurrentIndex(1);
        QTRY_VERIFY(check(tabs));
        // Une fenêtre flottante
        const int count = tabs->count();
        w.command(QStringLiteral("window.arrange.floatAllInWindows"))->trigger();
        QCOMPARE(tabs->count(), count);
        for (int i = 0; i < 4; ++i) w.newDocument(40, 30, true); // ils rejoignent la fenêtre du document actif
        QTest::qWait(50);
        int seen = 0;
        for (const QTabWidget* t : area->findChildren<QTabWidget*>(QStringLiteral("floatingTabs"))) {
            if (t->count() < 2) continue;
            ++seen;
            for (int i = 0; i < t->count(); ++i) QVERIFY(t->tabBar()->tabRect(i).width() >= whole - 2);
        }
        QVERIFY(seen > 0);
        w.command(QStringLiteral("window.arrange.consolidateAllToTabs"))->trigger();
        // Raccourcis, ils ne tiennent plus tous : la liste paraît
        while (tabs->count() < 20) w.newDocument(40, 30, true);
        QTRY_VERIFY(button->isVisible());
        QVERIFY(check(tabs));
    }

    // Une barre d'onglets trop étroite a au bout la liste de ses documents (PhotoCraft #27808)
    void tabOverflowList()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        DocumentArea* area = w.documentArea();
        QTabWidget* tabs = area->tabs();
        auto* button = tabs->findChild<QToolButton*>(QStringLiteral("documentOverflow"));
        QVERIFY(button);
        std::vector<CanvasWidget*> views;
        for (int i = 0; i < 2; ++i) views.push_back(w.newDocument(40, 30, true));
        QTest::qWait(50);
        QVERIFY(!button->isVisible()); // les deux onglets tiennent
        while (views.size() < 16) views.push_back(w.newDocument(40, 30, true));
        QTRY_VERIFY(button->isVisible());
        QTRY_VERIFY(tabs->tabBar()->geometry().right() < button->x() + 1);
        views[0]->session()->setUntitledName(QStringLiteral("A & B"));
        const auto entries = [&] {
            emit button->menu()->aboutToShow();
            return button->menu()->actions();
        };
        QList<QAction*> list = entries();
        QCOMPARE(list.size(), 16);
        QCOMPARE(list[0]->text(), QStringLiteral("A && B"));
        for (int i = 1; i < 16; ++i) QCOMPARE(list[i]->text(), views[size_t(i)]->session()->title()); // sans zoom ni calque
        for (int i = 0; i < 16; ++i) QCOMPARE(list[i]->isChecked(), i == 15);
        list[3]->trigger();
        QCOMPARE(w.currentCanvas(), views[3]);
        QVERIFY(entries()[3]->isChecked());
        // Une seconde vue du même document dans la barre : les deux gardent leur titre entier
        w.command(QStringLiteral("window.arrange.newWindowForDocument"))->trigger();
        QApplication::processEvents();
        list = entries();
        QCOMPARE(list.size(), 17);
        QCOMPARE(std::ranges::count_if(list, [](QAction* a) { return a->text().contains(QStringLiteral(" @ ")); }), 2);
        // Chaque cadre d'une mosaïque a la sienne
        w.command(QStringLiteral("window.arrange.twoUpVertical"))->trigger();
        const auto frames = area->findChildren<QTabWidget*>(QStringLiteral("documentFrame"));
        QCOMPARE(frames.size(), 2);
        int listed = 0;
        for (auto* frame : frames) {
            auto* own = frame->findChild<QToolButton*>(QStringLiteral("documentOverflow"));
            QTRY_COMPARE(own->isVisible(), frame->count() > 5);
            emit own->menu()->aboutToShow();
            listed += int(own->menu()->actions().size());
        }
        QCOMPARE(listed, 17);
        w.command(QStringLiteral("window.arrange.consolidateAllToTabs"))->trigger();
        while (area->count() > 2) area->removeDocument(area->count() - 1);
        QTRY_VERIFY(!button->isVisible());
    }

    void floatingWindowTabs()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        DocumentArea* area = w.documentArea();
        QTabWidget* tabs = area->tabs();
        const auto run = [&](const char* id) {
            w.command(QStringLiteral("window.arrange.") + QLatin1String(id))->trigger();
            QApplication::processEvents();
        };
        const auto pane = [&](QWidget* view) { return area->floatingFrame(view)->findChild<QTabWidget*>(QStringLiteral("floatingTabs")); };
        CanvasWidget* a = w.newDocument(400, 300, true);
        run("floatInWindow");
        QWidget* frame = area->floatingFrame(a);
        QVERIFY(frame);
        const int height = frame->height();
        const QSize canvas = a->size();
        QVERIFY(pane(a)->tabBar()->isHidden()); // un document : pas de rangée

        // Un nouveau document rejoint la fenêtre du document actif, qui s'agrandit de la rangée ; il est montré
        CanvasWidget* b = w.newDocument(200, 200, true);
        QCOMPARE(area->floatingFrame(b), frame);
        QCOMPARE(w.currentCanvas(), b);
        QTRY_VERIFY(b->isVisible() && !a->isVisible() && pane(a)->tabBar()->isVisible());
        QCOMPARE(frame->height(), height + pane(a)->tabBar()->height());
        QCOMPARE(b->size(), canvas);
        auto* title = frame->findChild<QWidget*>(QStringLiteral("floatingTitle"))->findChild<QLabel*>();
        QVERIFY(title->text().startsWith(b->session()->title()));
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) w.grab().save(out + QStringLiteral("/fenetre-onglets.png"));
        // Un onglet de la rangée, ou Ctrl+Tab, montre son document
        QTest::mouseClick(pane(a)->tabBar(), Qt::LeftButton, {}, pane(a)->tabBar()->tabRect(0).center());
        QCOMPARE(w.currentCanvas(), a);
        QVERIFY(a->isVisible() && title->text().startsWith(a->session()->title()));
        tabs->setCurrentIndex(area->indexOf(b));
        QVERIFY(b->isVisible() && !a->isVisible());
        // Grands onglets par défaut : la fenêtre rétrécit avec la rangée, puis revient.
        const int row = pane(a)->tabBar()->height();
        area->setLargeTabs(false);
        QTRY_VERIFY(pane(a)->tabBar()->height() < row);
        QCOMPARE(frame->height(), height + pane(a)->tabBar()->height());
        area->setLargeTabs(true);
        QTRY_COMPARE(pane(a)->tabBar()->height(), row);
        QCOMPARE(frame->height(), height + row);
        // « Le zoom redimensionne les fenêtres » : la fenêtre enroule l'image de la vue montrée, sa rangée en plus
        const QSize before = frame->size();
        w.findChild<QAction*>(QStringLiteral("zoomInInverted"))->trigger();
        QTRY_COMPARE(b->size(), b->displayedDocumentSize());
        QVERIFY(b->zoom() > 1);
        frame->resize(before);
        // Fermer : la fenêtre montre et rend actif l'autre document, et rétrécit de sa rangée
        area->findChild<QToolButton*>(QStringLiteral("floatingClose"))->click();
        QCOMPARE(tabs->count(), 1);
        QCOMPARE(w.currentCanvas(), a);
        QTRY_VERIFY(a->isVisible());
        QCOMPARE(frame->height(), height);

        // Glisser
        const auto send = [](QWidget* to, QEvent::Type type, QPoint global) {
            QMouseEvent e(type, to->mapFromGlobal(global), global, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(to, &e);
        };
        const auto drag = [&](QWidget* on, QPoint from, QPoint to) {
            send(on, QEvent::MouseButtonPress, from);
            for (int i = 1; i <= 10; ++i) send(on, QEvent::MouseMove, from + (to - from) * i / 10);
            send(on, QEvent::MouseButtonRelease, to);
            QCoreApplication::processEvents();
        };
        const auto tabAt = [](QTabWidget* t, int i) { return t->tabBar()->mapToGlobal(t->tabBar()->tabRect(i).center()); };
        const QPoint grip(30, 8);
        const auto titleAt = [&](QWidget* view) { return area->floatingFrame(view)->mapToGlobal(grip); };
        const auto grab = [&](QWidget* view) { return area->floatingFrame(view)->childAt(grip); };
        run("consolidateAllToTabs");
        b = w.newDocument(210, 200, true);
        CanvasWidget *c = w.newDocument(220, 200, true), *d = w.newDocument(230, 200, true);
        tabs->setCurrentIndex(0);
        run("floatInWindow");
        area->setPlace(area->floatingFrame(a), {300, 200, 640, 360}); // large : la rangée ne défile pas
        // Un onglet de la barre sur la barre de titre : à la fin, montré
        drag(tabs->tabBar(), tabAt(tabs, area->indexOf(b)), titleAt(a));
        QCOMPARE(area->floatingFrame(b), area->floatingFrame(a));
        QCOMPARE(pane(a)->indexOf(b), 1);
        QCOMPARE(w.currentCanvas(), b);
        QVERIFY(!tabs->isTabVisible(area->indexOf(b)));
        // Sur la rangée : à la place du pointeur
        drag(tabs->tabBar(), tabAt(tabs, area->indexOf(c)), pane(a)->tabBar()->mapToGlobal(QPoint(4, 8)));
        QCOMPARE(pane(a)->indexOf(c), 0);
        QCOMPARE(pane(a)->count(), 3);
        QCOMPARE(w.currentCanvas(), c);
        // Le dernier onglet ancré qui sort de la barre : une fenêtre à lui ; lâchée sur l'autre, elle s'y joint
        drag(tabs->tabBar(), tabAt(tabs, area->indexOf(d)), area->mapToGlobal(QPoint(60, 100)));
        QVERIFY(area->isFloating(d) && area->floatingFrame(d) != area->floatingFrame(a));
        QVERIFY(!w.command(QStringLiteral("window.arrange.floatInWindow"))->isEnabled()); // plus rien d'ancré
        drag(grab(d), titleAt(d), titleAt(a));
        QCOMPARE(area->floatingFrame(d), area->floatingFrame(a));
        QCOMPARE(pane(a)->indexOf(d), 3);
        QCOMPARE(w.currentCanvas(), d);
        // Un onglet hors de sa rangée : sa propre fenêtre, les autres restent
        drag(pane(a)->tabBar(), tabAt(pane(a), 1), area->mapToGlobal(QPoint(700, 500)));
        QVERIFY(area->floatingFrame(a) != area->floatingFrame(b));
        QCOMPARE(pane(b)->count(), 3);
        QCOMPARE(pane(a)->count(), 1);
        QCOMPARE(w.currentCanvas(), a);
        // La fenêtre à onglets lâchée sur celle-ci les y met tous, dans leur ordre, son document montré actif
        tabs->setCurrentIndex(area->indexOf(b));
        drag(grab(b), titleAt(b), titleAt(a));
        QCOMPARE(pane(a)->count(), 4);
        QVERIFY(pane(a)->widget(0) == a && pane(a)->widget(1) == c && pane(a)->widget(2) == b && pane(a)->widget(3) == d);
        QCOMPARE(w.currentCanvas(), b);
        QVERIFY(b->isVisible() && !d->isVisible());
        // Cascade garde la taille de la fenêtre à onglets ; Mosaïque, qui n'a pas une fenêtre par document, ancre
        const QSize size = area->floatingFrame(a)->size();
        run("cascade");
        QCOMPARE(area->placeOf(area->floatingFrame(a)), QRect(QPoint(0, 0), size));
        run("floatAllInWindows");
        QCOMPARE(area->floatingCount(), 4);
        for (CanvasWidget* v : {a, b, c, d}) QCOMPARE(pane(v)->count(), 1);
        drag(grab(c), titleAt(c), area->floatingFrame(b)->mapToGlobal(QPoint(60, 8)));
        run("tile");
        QCOMPARE(area->floatingCount(), 0);
        QCOMPARE(area->frameCount(), 4);
        // Depuis une fenêtre à onglets, les vignettes se partagent les documents en parts égales (PhotoCraft, split_into)
        run("floatAllInWindows");
        tabs->setCurrentIndex(area->indexOf(a));
        for (CanvasWidget* v : {b, c}) drag(grab(v), titleAt(v), area->floatingFrame(a)->mapToGlobal(QPoint(300, 8)));
        QCOMPARE(pane(a)->count(), 3);
        run("twoUpVertical");
        const auto frames = area->findChildren<QTabWidget*>(QStringLiteral("documentFrame"));
        QCOMPARE(frames.size(), 2);
        for (QTabWidget* f : frames) QCOMPARE(f->count(), 2);
        // Lâchée sur la barre principale, une fenêtre à onglets s'y range entière
        run("consolidateAllToTabs");
        tabs->setCurrentIndex(0);
        run("floatInWindow");
        auto* first = w.canvasAt(0);
        auto* second = w.canvasAt(1);
        drag(tabs->tabBar(), tabAt(tabs, 1), titleAt(first));
        QCOMPARE(pane(first)->count(), 2);
        area->floatingFrame(first)->move(area->mapToGlobal(QPoint(500, 300)));
        drag(grab(first), titleAt(first), tabAt(tabs, 3));
        QCOMPARE(area->floatingCount(), 0);
        QCOMPARE(w.currentCanvas(), second);
        QCOMPARE(area->indexOf(second), area->indexOf(first) + 1);
        run("consolidateAllToTabs");
        QCOMPARE(area->frameCount(), 0);
        for (int i = 0; i < tabs->count(); ++i) QVERIFY(tabs->isTabVisible(i));
    }

    // Toutes les fenêtres flottantes et Cascade (PhotoCraft #16892, #28370) : 11 à droite et 24 vers le bas, chaque fenêtre à
    // la taille de son document ; Mosaïque garde flottantes des fenêtres d'un document (#16887) ; commandes grisées (#16890)
    void floatCascadeTile()
    {
        MainWindow w;
        w.resize(1700, 1000);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        DocumentArea* area = w.documentArea();
        const auto cmd = [&](const char* id) { return w.command(QStringLiteral("window.arrange.") + QLatin1String(id)); };
        const auto run = [&](const char* id) {
            cmd(id)->trigger();
            QApplication::processEvents();
        };
        const QSize sizes[] = {{400, 300}, {300, 400}, {500, 250}, {200, 200}, {640, 480}, {256, 512}};
        std::vector<CanvasWidget*> docs;
        for (const QSize s : sizes) docs.push_back(w.newDocument(s.width(), s.height(), true));
        QVERIFY(!cmd("cascade")->isEnabled() && cmd("consolidateAllToTabs")->isEnabled() && cmd("sixUp")->isEnabled());
        area->tabs()->setCurrentIndex(0);
        // Fenêtre flottante : le document entier à son zoom ; la barre d'onglets passe à son dernier document
        run("floatInWindow");
        QVERIFY(cmd("cascade")->isEnabled() && cmd("floatInWindow")->isEnabled());
        QCOMPARE(w.currentCanvas(), docs[0]);
        QCOMPARE(docs[0]->zoom(), 1.0);
        QTRY_COMPARE(docs[0]->size(), QSize(400, 300) + docs[0]->chromeSize());
        for (size_t i = 1; i < docs.size(); ++i) QCOMPARE(docs[i]->isVisible(), i == 5);
        // Cascade avec une seule fenêtre : elle revient en haut à gauche, sous la barre d'onglets, sans changer de taille
        const QRect placed = area->placeOf(area->floatingFrame(docs[0]));
        QCOMPARE(placed.topLeft(), QPoint(0, area->tabs()->tabBar()->height()));
        area->floatingFrame(docs[0])->move(area->mapToGlobal(QPoint(90, 200)));
        run("cascade");
        QCOMPARE(area->placeOf(area->floatingFrame(docs[0])), placed);
        QCOMPARE(area->floatingCount(), 1);

        // Toutes : dans l'ordre des onglets, la fenêtre active en dernier
        const auto rects = [&] {
            QList<QRect> out;
            for (const int i : {1, 2, 3, 4, 5, 0}) out << area->placeOf(area->floatingFrame(docs[static_cast<size_t>(i)]));
            return out;
        };
        run("floatAllInWindows");
        const QList<QRect> floated = rects();
        QCOMPARE(floated[0].topLeft(), QPoint(0, 0));
        for (int i = 0; i < 6; ++i) QVERIFY(QRect(QPoint(0, 0), area->size()).contains(floated[i]));
        for (int i = 1; i < 6; ++i) QCOMPARE(floated[i].topLeft() - floated[i - 1].topLeft(), QPoint(11, 24));
        QTRY_COMPARE(docs[4]->size(), QSize(640, 480) + docs[4]->chromeSize());
        QVERIFY(!cmd("floatInWindow")->isEnabled());
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) w.grab().save(out + QStringLiteral("/flottantes.png"));
        run("cascade");
        QCOMPARE(rects(), floated);

        // Mosaïque, une ou deux fois : une case de la grille chacune, colonne par colonne, l'active en bas à droite
        run("tile");
        run("tile");
        const QList<QRect> tiled = rects();
        QCOMPARE(area->floatingCount(), 6);
        QCOMPARE(area->frameCount(), 0);
        for (int i = 0; i < 6; ++i) QCOMPARE(tiled[i].topLeft(), QPoint(area->width() * (i / 2) / 3, area->height() * (i % 2) / 2));
        QCOMPARE(tiled[5].bottomRight(), area->rect().bottomRight());
        QCOMPARE(w.currentCanvas(), docs[0]);
        // Cascade rend les tailles d'avant Mosaïque, sauf à une fenêtre redimensionnée depuis
        area->floatingFrame(docs[2])->resize(tiled[1].size() + QSize(30, 20));
        run("cascade");
        const QList<QRect> back = rects();
        for (int i = 0; i < 6; ++i) QCOMPARE(back[i].size(), i == 1 ? tiled[1].size() + QSize(30, 20) : floated[i].size());
        // Une taille de mosaïque redonnée à la main reste : elle n'est rendue qu'une fois
        area->floatingFrame(docs[1])->resize(tiled[0].size());
        run("cascade");
        QCOMPARE(rects()[0].size(), tiled[0].size());

        // Une fenêtre suivante qui sortirait de la zone repart du bord, axe par axe
        const QRect zone(10, 20, 500, 300);
        QCOMPARE(DocumentArea::cascadeAt({10, 20}, {200, 100}, zone, {11, 24}), QPoint(21, 44));
        QCOMPARE(DocumentArea::cascadeAt({300, 44}, {200, 100}, zone, {11, 24}), QPoint(10, 68));
        QCOMPARE(DocumentArea::cascadeAt({299, 200}, {200, 100}, zone, {11, 24}), QPoint(310, 20));

        // Deux vues d'un document : 2 vignettes dès la deuxième
        run("consolidateAllToTabs");
        QVERIFY(!cmd("cascade")->isEnabled());
        while (area->count() > 1) QVERIFY(w.closeDocumentView(w.canvasAt(area->count() - 1)));
        QVERIFY(!cmd("twoUpVertical")->isEnabled());
        run("newWindowForDocument");
        QVERIFY(cmd("twoUpVertical")->isEnabled());
    }

    // Tout flotter : le document actif le reste, au premier plan et au bout de l'escalier, même s'il flottait déjà (PhotoCraft #28371)
    void floatAllKeepsActive()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QVERIFY(w.newDocument(50, 50, true));
        QVERIFY(w.newDocument(50, 50, true));
        QVERIFY(w.newDocument(50, 50, true));
        auto* area = w.findChild<DocumentArea*>();
        auto* tabs = w.findChild<QTabWidget*>(QStringLiteral("documentTabs"));
        QVERIFY(area && tabs);
        tabs->setCurrentIndex(1);
        CanvasWidget* active = w.currentCanvas();
        w.command(QStringLiteral("window.arrange.floatInWindow"))->trigger();
        QCOMPARE(w.currentCanvas(), active);
        w.command(QStringLiteral("window.arrange.floatAllInWindows"))->trigger();
        QCOMPARE(w.currentCanvas(), active);
        QWidget* top = area->floatingFrame(active);
        QVERIFY(top);
        for (int i = 0; i < tabs->count(); ++i) {
            QWidget* f = area->floatingFrame(w.canvasAt(i));
            QVERIFY(f);
            if (f == top) continue;
            QVERIFY(top->x() > f->x() && top->y() > f->y());
            const QWidget* seen = area->floatingAt(top->mapToGlobal(QPoint(5, 5))); // l'autre fenêtre passe aussi par là
            QVERIFY(f->geometry().contains(top->pos() + QPoint(5, 5)) && seen && seen->window() == top);
        }
    }

    // Créer un tracé de travail pendant la saisie : elle est validée et le tracé montré ; un calque neuf resté vide n'en donne
    // pas, et un masque de texte reste en saisie (PhotoCraft #28145)
    void workPathWhileTyping()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 160, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        QAction* make = w.command(QStringLiteral("type.createWorkPath"));
        w.setTool(Tool::Type);
        const auto click = [&](double x, double y) { QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({x, y}).toPoint()); };
        click(30, 60);
        QVERIFY(canvas->isEditingText());
        QTest::keyClicks(canvas, QStringLiteral("HI"));
        QTRY_VERIFY(make->isEnabled());
        make->trigger();
        QVERIFY(!canvas->isEditingText());
        QVERIFY(d.activeLayer()->text && d.activeLayer()->text->text == "HI");
        QVERIFY(s->pathAt(s->activePath()) && s->pathAt(s->activePath())->subpaths.size() == 2);
        // Un nouveau calque sans caractère : ni tracé, ni celui du voisin
        s->undo();
        QVERIFY(!s->pathAt(s->activePath()));
        const int layers = d.layerCount();
        click(30, 140);
        QVERIFY(canvas->isEditingText());
        QTest::keyClick(canvas, Qt::Key_Backspace); // le texte de substitution, sélectionné
        make->trigger();
        QVERIFY(!canvas->isEditingText());
        QCOMPARE(d.layerCount(), layers);
        QVERIFY(!s->pathAt(s->activePath()));
        // Masque de texte : le tracé des lettres, et la saisie continue
        s->setActiveLayer(0); // aucun calque de texte choisi
        w.setTool(Tool::HorizontalTypeMask);
        click(30, 140); // à côté du texte : sur lui, le clic le modifie (PhotoCraft #12075)
        QTest::keyClicks(canvas, QStringLiteral("HIH"));
        QVERIFY(canvas->isTypingMask());
        QTRY_VERIFY(make->isEnabled());
        make->trigger();
        QVERIFY(canvas->isTypingMask());
        QVERIFY(s->pathAt(s->activePath()) && s->pathAt(s->activePath())->subpaths.size() == 3);
        QTest::keyClick(canvas, Qt::Key_Escape);
    }

    // Pinceau de réglage : les réglages que le mode de l'image n'a pas sont grisés (relevés de PhotoCraft)
    void adjustmentBrushModes()
    {
        using K = img::Adjustment::Kind;
        using M = img::ColorMode;
        using D = img::SampleType;
        // La règle, entrée par entrée
        const auto greyed = [](img::PixelFormat f) {
            QStringList out;
            for (const AdjustmentBrushEntry& e : adjustmentBrushEntries())
                if (!adjustmentBrushOffered(e, f)) out << QString::fromUtf8(e.label);
            return out;
        };
        const QStringList tone{QStringLiteral("Clarté et correction du voile"), QStringLiteral("Grain")}; // RVB 8 et 16 bits seulement
        const QStringList gray{QStringLiteral("Couleur et vibrance"), tone[0], tone[1], QStringLiteral("Teinte/Saturation"), QStringLiteral("Balance des couleurs"),
                               QStringLiteral("Noir et blanc"), QStringLiteral("Filtre photo"), QStringLiteral("Mélangeur de couches"),
                               QStringLiteral("Correspondance de couleurs"), QStringLiteral("Correction sélective")};
        const QStringList real{QStringLiteral("Négatif"), QStringLiteral("Isohélie"), QStringLiteral("Seuil"), QStringLiteral("Courbe de transfert de dégradé")};
        const QStringList cmyk{QStringLiteral("Couleur et vibrance"), tone[0], tone[1], QStringLiteral("Exposition"), QStringLiteral("Noir et blanc")};
        const QStringList lab{QStringLiteral("Couleur et vibrance"), tone[0], tone[1], QStringLiteral("Exposition"), QStringLiteral("Noir et blanc"), QStringLiteral("Mélangeur de couches"),
                              QStringLiteral("Correction sélective")};
        QCOMPARE(greyed({}), QStringList());
        QCOMPARE(greyed({M::Rgb, D::U16}), QStringList());
        QCOMPARE(greyed({M::Rgb, D::F32}), QStringList{QStringLiteral("Couleur et vibrance")} + tone + real);
        QCOMPARE(greyed({M::Grayscale}), gray);
        QCOMPARE(greyed({M::Grayscale, D::U16}), gray);
        QCOMPARE(greyed({M::Grayscale, D::F32}), gray + real);
        QCOMPARE(greyed({M::Cmyk}), cmyk);
        QCOMPARE(greyed({M::Lab, D::U16}), lab);
        // Les modes non relevés ne grisent rien de plus, même en 32 bits pour Couleur et vibrance
        for (M mode : {M::Bitmap, M::Duotone, M::Multichannel}) QCOMPARE(greyed({mode}), tone);
        QCOMPARE(greyed({M::Indexed}), QStringList());
        QCOMPARE(greyed({M::Multichannel, D::F32}), tone + real);
        const auto& entries = adjustmentBrushEntries();
        const int vibrance = adjustmentBrushEntryOf(K::Vibrance), grain = adjustmentBrushEntryOf(K::Grain), exposure = adjustmentBrushEntryOf(K::Exposure);
        // Le choix grisé : la première entrée proposée sert à sa place, sauf les trois cas où l'outil refuse
        QCOMPARE(adjustmentBrushEntryIn(exposure, {M::Cmyk}), 0);
        QCOMPARE(adjustmentBrushEntryIn(exposure, {}), exposure);
        QVERIFY(adjustmentBrushUnavailable(entries[size_t(vibrance)], {M::Grayscale}) && adjustmentBrushUnavailable(entries[size_t(grain)], {M::Grayscale}) &&
                adjustmentBrushUnavailable(entries[size_t(vibrance)], {M::Rgb, D::F32}) && adjustmentBrushUnavailable(entries[size_t(vibrance)], {M::Lab, D::U16}));
        QVERIFY(!adjustmentBrushUnavailable(entries[size_t(vibrance)], {M::Cmyk}) && !adjustmentBrushUnavailable(entries[size_t(vibrance)], {}) &&
                !adjustmentBrushUnavailable(entries[size_t(exposure)], {M::Cmyk}));

        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.setTool(Tool::AdjustmentBrush);
        w.tools().adjustmentBrush.brush = {.size = 20, .hardness = 1};
        w.tools().adjustmentBrush.brush.smoothing.amount = 0;
        auto* kind = w.findChild<QComboBox*>(QStringLiteral("adjustmentBrushKind"));
        auto* model = kind ? qobject_cast<QStandardItemModel*>(kind->model()) : nullptr;
        QVERIFY(model);
        const auto shownGreyed = [&] {
            QStringList out;
            for (int i = 0; i < kind->count(); ++i)
                if (kind->itemData(i).isValid() && !model->item(i)->isEnabled()) out << kind->itemText(i);
            return out;
        };
        const auto document = [&](img::PixelFormat f) {
            CanvasWidget* canvas = w.newDocument(160, 80, true);
            Session* s = canvas->session();
            img::Document& d = s->doc();
            d.layer(0).pixels.fillRect({0, 0, 160, 80}, {170, 150, 120, 255});
            if (f.mode != M::Rgb) img::convertMode(d, f.mode, false, "Fond");
            if (f.sample != D::U8) img::convertDepth(d, f.sample, false, "Fond", "Fond");
            s->notifyPixels(QRect(0, 0, 160, 80));
            s->commit(QStringLiteral("Mode"));
            return canvas;
        };
        const auto click = [&](CanvasWidget* canvas) { QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({30, 40}).toPoint()); };
        const auto choose = [&](const QString& label) {
            const int row = kind->findText(label);
            QVERIFY(row >= 0 && model->item(row)->isEnabled());
            kind->setCurrentIndex(row);
        };
        // Sans grisé en RVB 8 bits ; la liste suit le document actif
        CanvasWidget* rgb = document({});
        QTRY_VERIFY(rgb->width() > 50);
        QTabWidget* tabs = w.findChild<QTabWidget*>(QStringLiteral("documentTabs"));
        QVERIFY(tabs);
        QTRY_COMPARE(shownGreyed(), QStringList());
        choose(QStringLiteral("Exposition"));
        QCOMPARE(w.tools().adjustmentBrush.entry, exposure);
        // CMJN : Exposition est grisée. La liste montre la première entrée proposée, le choix reste, et le trait fait un
        // calque de cette entrée
        CanvasWidget* canvas = document({M::Cmyk});
        QTRY_VERIFY(canvas->width() > 50);
        QTRY_COMPARE(shownGreyed(), cmyk);
        QCOMPARE(kind->currentText(), QStringLiteral("Lumière"));
        QCOMPARE(w.tools().adjustmentBrush.entry, exposure);
        // La barre des tâches contextuelle, refaite à chaque document, montre la même entrée
        const auto local = [&] {
            auto* box = w.taskBar()->findChild<QComboBox*>("adjustmentTaskKind");
            return box ? box->currentText() : QString();
        };
        QTRY_COMPARE(local(), QStringLiteral("Lumière"));
        click(canvas);
        QVERIFY(!QApplication::activeModalWidget());
        QCOMPARE(canvas->session()->doc().layerCount(), 2);
        QCOMPARE(canvas->session()->doc().activeLayer()->name, std::string("Lumière 1"));
        QVERIFY(canvas->session()->doc().activeLayer()->adjustment->kind == K::BrightnessContrast);
        // Lab et niveaux de gris 32 bits : leurs entrées
        canvas = document({M::Lab});
        QTRY_COMPARE(shownGreyed(), lab);
        canvas = document({M::Grayscale, D::F32});
        QTRY_COMPARE(shownGreyed(), gray + real);
        // Les trois cas relevés où le choix reste affiché, grisé, et où l'outil refuse : ni calque ni état d'historique
        struct Case {
            int entry;
            img::PixelFormat format;
            const char* label;
        };
        for (const Case& c : {Case{vibrance, {M::Rgb, D::F32}, "Couleur et vibrance"}, Case{vibrance, {M::Grayscale}, "Couleur et vibrance"}, Case{grain, {M::Grayscale}, "Grain"}}) {
            tabs->setCurrentIndex(0);
            QTRY_COMPARE(w.currentCanvas(), rgb);
            QTRY_COMPARE(shownGreyed(), QStringList());
            choose(QString::fromUtf8(c.label));
            QCOMPARE(w.tools().adjustmentBrush.entry, c.entry);
            canvas = document(c.format);
            QTRY_VERIFY(!shownGreyed().isEmpty());
            QCOMPARE(kind->currentText(), QString::fromUtf8(c.label));
            QVERIFY(!model->item(kind->currentIndex())->isEnabled());
            QTRY_COMPARE(local(), QString::fromUtf8(c.label));
            Session* s = canvas->session();
            const int states = s->history().index();
            click(canvas);
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            QCOMPARE(box->text(), QStringLiteral("Impossible de terminer votre requête, car le type de réglage sélectionné pour l'outil n'est pas disponible dans le mode d'image actuel."));
            box->accept();
            QCOMPARE(s->doc().layerCount(), 1);
            QCOMPARE(s->history().index(), states);
            QVERIFY(!canvas->isStroking());
            // Un autre réglage, proposé, peint
            choose(QStringLiteral("Courbes"));
            click(canvas);
            QVERIFY(!QApplication::activeModalWidget());
            QCOMPARE(s->doc().layerCount(), 2);
            QCOMPARE(s->doc().activeLayer()->name, std::string("Courbes 1"));
        }
        // Couleurs indexées : la liste est celle du RVB, et l'outil refuse
        tabs->setCurrentIndex(0);
        QTRY_COMPARE(w.currentCanvas(), rgb);
        QTRY_COMPARE(shownGreyed(), QStringList());
        rgb->session()->doc().color.format.mode = M::Indexed;
        const int states = rgb->session()->history().index();
        click(rgb);
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        QVERIFY(box && box->text().contains(QStringLiteral("couleurs indexées")));
        box->accept();
        QCOMPARE(rgb->session()->doc().layerCount(), 1);
        QCOMPARE(rgb->session()->history().index(), states);
        rgb->session()->doc().color.format.mode = M::Rgb;
        click(rgb);
        QVERIFY(!QApplication::activeModalWidget());
        QCOMPARE(rgb->session()->doc().activeLayer()->name, std::string("Courbes 1"));
    }

    void puppetWarp()
    {
        QSettings().remove(QStringLiteral("puppet"));
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true); // un arrière-plan blanc
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        const auto label = [&] { return s->history().label(s->history().index()); };
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(a.x(), a.y()));
            for (int k = 1; k <= 4; ++k) {
                const QPointF p = a + (b - a) * (k / 4.0);
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(b.x(), b.y()));
        };
        const auto click = [&](double x, double y, Qt::KeyboardModifiers mods = {}) { QTest::mouseClick(canvas, Qt::LeftButton, mods, at(x, y)); };
        // Sur l'arrière-plan : grisée (PhotoCraft) ; sur un calque de pixels : active
        QVERIFY(s->activeIsBackground());
        QVERIFY(!cmd("edit.puppetWarp")->isEnabled());
        s->editLayers(
            [](img::Document& d) {
                const int i = d.addLayer("Barre");
                d.layer(i).pixels.fillRect({50, 80, 200, 40}, {200, 60, 30, 255});
                return true;
            },
            QStringLiteral("Test"));
        const int layer = s->doc().active();
        QVERIFY(cmd("edit.puppetWarp")->isEnabled());
        const QImage before = s->render();

        // La barre d'options de Photoshop : Mode, Densité, Extension, Afficher le maillage, profondeur, rotation
        cmd("edit.puppetWarp")->trigger();
        QVERIFY(canvas->isPuppetWarping());
        QVERIFY(!canvas->puppetMesh().tris.empty());
        auto* mode = w.findChild<QComboBox*>(QStringLiteral("puppetMode"));
        auto* density = w.findChild<QComboBox*>(QStringLiteral("puppetDensity"));
        auto* expansion = w.findChild<QSpinBox*>(QStringLiteral("puppetExpansion"));
        auto* mesh = w.findChild<QCheckBox*>(QStringLiteral("puppetShowMesh"));
        auto* rotation = w.findChild<QComboBox*>(QStringLiteral("puppetRotation"));
        QVERIFY(mode && density && expansion && mesh && rotation);
        QTRY_VERIFY(mode->isVisible());
        QCOMPARE(mode->currentText(), QStringLiteral("Normal"));
        QCOMPARE(density->currentText(), QStringLiteral("Normal"));
        QCOMPARE(expansion->value(), 2);
        QVERIFY(mesh->isChecked());
        QVERIFY(!rotation->isEnabled()); // aucune épingle choisie

        // Deux épingles aux bouts ; un clic hors du maillage n'en pose pas
        const auto& pins = [&]() -> const std::vector<img::PuppetPin>& { return w.tools().transform.puppet->warp.pins; };
        auto& pw = *w.tools().transform.puppet;
        // La pose suivie d'un glissement est un geste unique. Une annulation reprend aussi la pose.
        drag({70, 100}, {85, 115});
        QCOMPARE(pins().size(), size_t(1));
        QCOMPARE(pins()[0].dst, (std::array<double, 2>{85, 115}));
        QCOMPARE(pw.undo.size(), size_t(1));
        cmd("edit.undo")->trigger();
        QVERIFY(pins().empty());
        QVERIFY(pw.selected.empty());
        const auto pressAndMove = [&](QPoint a, QPoint b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, a);
            QMouseEvent motion(QEvent::MouseMove, QPointF(b), canvas->mapToGlobal(QPointF(b)), Qt::NoButton, Qt::LeftButton, mods);
            QApplication::sendEvent(canvas, &motion);
        };
        pressAndMove(at(70, 100), at(90, 110));
        QCOMPARE(pins().size(), size_t(1));
        QTest::keyClick(canvas, Qt::Key_Escape);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(90, 110));
        QVERIFY(canvas->isPuppetWarping() && pins().empty() && pw.undo.empty());
        QCOMPARE(pw.redo.size(), size_t(1));
        // Le dernier événement peut être le relâchement, sans mouvement intermédiaire.
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(60, 100));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(75, 110));
        QCOMPARE(pins()[0].dst, (std::array<double, 2>{75, 110}));
        QVERIFY(canvas->puppetUndo());
        QVERIFY(pins().empty());
        QTest::mouseMove(canvas, at(10, 10));
        QTest::keyClick(canvas, Qt::Key_Insert);
        QCOMPARE(pins().size(), size_t(1));
        QVERIFY(std::abs(pins()[0].dst[0] - 150) < 10 && std::abs(pins()[0].dst[1] - 100) < 10);
        QVERIFY(canvas->puppetUndo());
        click(60, 100);
        click(240, 100);
        click(150, 20);
        QCOMPARE(pins().size(), size_t(2));
        QCOMPARE(w.tools().transform.puppet->selected, std::vector<int>{});
        // Les commandes de sélection ne changent ni l'image ni l'historique.
        const auto pair = pins();
        const auto undoCount = pw.undo.size();
        QTest::keyClick(canvas, Qt::Key_PageDown);
        QCOMPARE(pw.selected, std::vector<int>{0});
        QTest::keyClick(canvas, Qt::Key_PageUp);
        QCOMPARE(pw.selected, std::vector<int>{1});
        QTest::keyClick(canvas, Qt::Key_Home);
        QCOMPARE(pw.selected, std::vector<int>{0});
        QTest::keyClick(canvas, Qt::Key_End);
        QCOMPARE(pw.selected, std::vector<int>{1});
        QTest::keyClick(canvas, Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(pw.selected, (std::vector<int>{0, 1}));
        QVERIFY(!s->doc().hasSelection());
        QCOMPARE(pw.undo.size(), undoCount);
        const auto pinPixel = [&] { return canvas->grab().toImage().pixelColor(at(60, 100)); };
        const QColor visible = pinPixel();
        QTest::keyClick(canvas, Qt::Key_H);
        QVERIFY(pinPixel() != visible);
        QVERIFY(pw.showMesh);
        QTest::keyClick(canvas, Qt::Key_H);
        QCOMPARE(pinPixel(), visible);
        canvas->setViewFlipped(true);
        QTest::keyClick(canvas, Qt::Key_Left, Qt::ShiftModifier);
        QCOMPARE(pins()[1].dst[0], 250.0);
        QCOMPARE(pins()[0], pair[0]);
        canvas->setViewFlipped(false);
        QVERIFY(canvas->puppetUndo());
        drag({60, 100}, {80, 110});
        QCOMPARE(pins()[0].dst[0], 80.0);
        QCOMPARE(pins()[1].dst[0], 260.0);
        QVERIFY(canvas->puppetUndo());
        pressAndMove(at(60, 100), at(50, 95));
        QTest::keyClick(canvas, Qt::Key_Escape);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(50, 95));
        QCOMPARE(pw.selected, (std::vector<int>{0, 1}));
        QCOMPARE(pins(), pair);
        QCOMPARE(pw.undo.size(), undoCount);
        click(150, 100, Qt::AltModifier); // trop loin pour tourner, pas de nouvelle épingle
        QCOMPARE(pins(), pair);
        drag({60, 100}, {75, 110}, Qt::ShiftModifier);
        QCOMPARE(pw.selected, std::vector<int>{1});
        QCOMPARE(pins(), pair);
        // Glisser l'épingle de droite vers le bas : le bout droit suit ; elle reste choisie
        drag({240, 100}, {240, 160});
        QCOMPARE(pins()[1].dst[1], 160.0);
        QCOMPARE(w.tools().transform.puppet->selected, std::vector<int>{1});
        QVERIFY(rotation->isEnabled());
        // Ctrl+Z reprend le glissement, Ctrl+Maj+Z le refait ; l'historique du document ne bouge pas
        cmd("edit.undo")->trigger();
        QVERIFY(canvas->isPuppetWarping());
        QCOMPARE(pins()[1].dst[1], 100.0);
        cmd("edit.redo")->trigger();
        QCOMPARE(pins()[1].dst[1], 160.0);
        // L'angle automatique suit la barre. Alt tourne à partir de cet angle, sans saut à zéro.
        auto* angle = w.findChild<QDoubleSpinBox*>(QStringLiteral("puppetAngle"));
        QVERIFY(angle && !angle->isEnabled());
        const double turn = pw.autoAngle;
        QVERIFY(turn > 5 && turn < 35);
        QCOMPARE(angle->value(), std::round(turn));
        drag({260, 160}, {240, 180}, Qt::AltModifier);
        QVERIFY(pins()[1].rotate.has_value());
        QVERIFY(std::abs(*pins()[1].rotate - turn - 90) < 1e-6);
        QVERIFY(angle->isEnabled());
        QVERIFY(canvas->puppetUndo());
        QVERIFY(!pins()[1].rotate);
        QCOMPARE(angle->value(), std::round(turn));
        // Rotation fixe de l'épingle choisie, puis de nouveau automatique
        rotation->setCurrentIndex(1);
        QVERIFY(pins()[1].rotate.has_value());
        rotation->setCurrentIndex(0);
        QVERIFY(!pins()[1].rotate.has_value());
        // Profondeur : au premier plan
        w.findChild<QToolButton*>(QStringLiteral("puppetDepthUp"))->click();
        QCOMPARE(pins()[1].depth, 1);
        // Densité : un autre maillage
        const size_t normalVerts = canvas->puppetMesh().verts.size();
        density->setCurrentIndex(2);
        QVERIFY(canvas->puppetMesh().verts.size() > normalVerts);
        density->setCurrentIndex(1);
        // Affichage › Afficher › Filet et la case « Afficher le maillage » vont ensemble
        QAction* meshCmd = cmd("view.show.mesh");
        QVERIFY(meshCmd->isEnabled() && meshCmd->isChecked());
        meshCmd->trigger();
        QVERIFY(!w.tools().transform.puppet->showMesh);
        QTRY_VERIFY(!mesh->isChecked());
        mesh->setChecked(true);
        QVERIFY(meshCmd->isChecked() && w.tools().transform.puppet->showMesh);
        // Une épingle de plus, supprimée par Alt + clic ; Maj + clic en choisit plusieurs ; Suppr les retire
        click(90, 100);
        QCOMPARE(pins().size(), size_t(3));
        click(90, 100, Qt::AltModifier);
        QCOMPARE(pins().size(), size_t(2));
        click(60, 100);
        QTest::keyClick(canvas, Qt::Key_Right);
        QCOMPARE(pins()[0].dst[0], 61.0);
        QTest::keyClick(canvas, Qt::Key_Left);
        if (const QString dirPath = qEnvironmentVariable("IMAGINE_CAPTURES"); !dirPath.isEmpty()) w.grab().save(dirPath + QStringLiteral("/marionnette.png"));

        // Entrée : un seul état « Déformation de la marionnette » ; le bout droit est descendu
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!canvas->isPuppetWarping());
        QCOMPARE(label(), QStringLiteral("Déformation de la marionnette"));
        const img::Layer& bar = s->doc().layer(layer);
        QCOMPARE(bar.pixelAt(240, 160).a, uint8_t(255));
        QCOMPARE(bar.pixelAt(240, 100).a, uint8_t(0));
        QCOMPARE(bar.pixelAt(60, 100).a, uint8_t(255));
        QVERIFY(!QSettings().contains(QStringLiteral("puppet/density")));
        s->undo();
        QCOMPARE(s->render(), before);

        // Chaque déformation repart de Normal, Normale et 2 px ; l'affichage du maillage est gardé (PhotoCraft #31126)
        for (const bool applied : {false, true}) {
            cmd("edit.puppetWarp")->trigger();
            auto& puppet = *w.tools().transform.puppet;
            puppet.warp.mode = img::PuppetMode::Rigid;
            puppet.warp.density = img::PuppetDensity::More;
            puppet.warp.expansion = 7;
            puppet.showMesh = false;
            canvas->puppetOptionsChanged();
            if (applied) {
                click(60, 100);
                drag({60, 100}, {60, 90});
            }
            QTest::keyClick(canvas, applied ? Qt::Key_Return : Qt::Key_Escape);
            QVERIFY(!canvas->isPuppetWarping());
            if (applied) s->undo();
            cmd("edit.puppetWarp")->trigger();
            const auto& again = *w.tools().transform.puppet;
            QVERIFY(again.warp.mode == img::PuppetMode::Normal && again.warp.density == img::PuppetDensity::Normal && again.warp.expansion == 2 && !again.showMesh);
            QTest::keyClick(canvas, Qt::Key_Escape);
        }
        QSettings().remove(QStringLiteral("puppet"));

        // Un calque de texte demande d'abord à être pixellisé ; Annuler le garde, un texte sans pixel ne demande rien (PhotoCraft #29675)
        {
            const int start = s->history().index();
            img::TextContent t;
            t.text = "Texte";
            t.size = 60;
            t.m = {1, 0, 0, 1, 30, 150};
            s->newTextLayer(t);
            s->commitText(QStringLiteral("Texte"));
            QTRY_VERIFY(cmd("edit.puppetWarp")->isEnabled());
            QVERIFY(!cmd("edit.perspectiveWarp")->isEnabled());
            const int typed = s->history().index();
            QString box;
            const auto answer = [&](QMessageBox::StandardButton which) {
                box.clear();
                QTimer::singleShot(0, &w, [&, which] {
                    if (auto* m = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box = m->objectName(), m->button(which)->click();
                });
                cmd("edit.puppetWarp")->trigger();
            };
            answer(QMessageBox::Cancel);
            QCOMPARE(box, QStringLiteral("rasterizeBox"));
            QVERIFY(s->doc().activeLayer()->text && !canvas->isPuppetWarping() && s->history().index() == typed);
            answer(QMessageBox::Ok);
            QVERIFY(!s->doc().activeLayer()->text && canvas->isPuppetWarping() && s->history().index() == typed + 1);
            QTest::keyClick(canvas, Qt::Key_Escape);
            s->undo();
            QVERIFY(s->doc().activeLayer()->text);
            s->setLayerLocks(s->doc().active(), img::LockPosition);
            QApplication::processEvents();
            QVERIFY(!cmd("edit.puppetWarp")->isEnabled());
            s->setLayerLocks(s->doc().active(), 0);
            t.text = " ";
            s->setLayerText(s->doc().active(), t);
            s->commit(QStringLiteral("Espace"));
            QApplication::processEvents();
            answer(QMessageBox::Ok);
            QVERIFY(box != QStringLiteral("rasterizeBox") && s->doc().activeLayer()->text && !canvas->isPuppetWarping());
            while (s->history().index() > start) s->undo();
        }

        // Échap : rien ne change ; Supprimer toutes les épingles vide la liste
        cmd("edit.puppetWarp")->trigger();
        click(60, 100);
        drag({60, 100}, {60, 40});
        w.findChild<QToolButton*>(QStringLiteral("puppetRemoveAll"))->click();
        QVERIFY(pins().empty());
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isPuppetWarping());
        QCOMPARE(s->render(), before);
        QCOMPARE(label(), QStringLiteral("Test"));
        QSettings().remove(QStringLiteral("puppet"));
    }

    // L'arrière-plan avec une sélection : ses pixels choisis se déforment, il devient un calque et la place quittée est
    // transparente (PhotoCraft #29674). Un calque lié à un autre grise les deux déformations (#25372)
    void puppetOnBackground()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(200, 120, true);
        Session* s = canvas->session();
        const auto enabled = [&](const char* id) {
            QApplication::processEvents();
            return w.command(QLatin1String(id))->isEnabled();
        };
        QVERIFY(s->activeIsBackground() && !enabled("edit.puppetWarp"));
        s->doc().layer(0).pixels.fillRect({20, 40, 120, 20}, {200, 60, 30, 255});
        s->commit(QStringLiteral("Barre"));
        s->selectMask(img::Mask::rect(200, 120, {20, 40, 120, 20}), QStringLiteral("Rectangle"));
        QVERIFY(enabled("edit.puppetWarp") && !enabled("edit.perspectiveWarp"));
        // Échap laisse l'arrière-plan
        QVERIFY(canvas->beginPuppetWarp());
        QCOMPARE(s->doc().layer(0).pixelAt(60, 50).a, uint8_t(0)); // l'aperçu : transparent sous les pixels
        canvas->cancelTransform();
        QVERIFY(s->activeIsBackground());
        QCOMPARE(s->doc().layer(0).pixelAt(60, 50), (img::Rgba8{200, 60, 30, 255}));
        QVERIFY(canvas->beginPuppetWarp());
        img::PuppetWarp warp;
        warp.pins = {{{25, 50}, {25, 90}}, {{135, 50}, {135, 90}}};
        const int before = s->history().index();
        s->endTransformPuppet(warp, img::Resample::Bilinear);
        QCOMPARE(s->history().index(), before + 1);
        QVERIFY(!s->activeIsBackground());
        QCOMPARE(QString::fromStdString(s->doc().layer(0).name), QStringLiteral("Calque 0"));
        QCOMPARE(s->doc().layer(0).pixelAt(80, 90), (img::Rgba8{200, 60, 30, 255}));
        QCOMPARE(s->doc().layer(0).pixelAt(80, 45).a, uint8_t(0));
        QCOMPARE(s->doc().layer(0).pixelAt(5, 5), (img::Rgba8{255, 255, 255, 255}));
        canvas->cancelTransform();
        s->undo();
        QVERIFY(s->activeIsBackground());
        // Calque lié
        s->editLayers(
            [](img::Document& d) {
                d.clearSelection();
                for (const char* name : {"A", "B"}) d.layer(d.addLayer(name)).pixels.fillRect({20, 20, 60, 60}, {0, 0, 0, 255});
                return true;
            },
            QStringLiteral("Test"));
        QVERIFY(enabled("edit.puppetWarp") && enabled("edit.perspectiveWarp"));
        s->editLayers([](img::Document& d) { return d.layer(1).link = d.layer(2).link = 7, true; }, QStringLiteral("Lier"));
        QVERIFY(!enabled("edit.puppetWarp") && !enabled("edit.perspectiveWarp"));
    }

    // La sélection devient ce que couvrent les pixels déformés ; le masque de fusion lié suit (PhotoCraft #31167)
    void puppetMovesTheSelection()
    {
        Session s(img::Document(200, 120), QStringLiteral("Test"));
        img::Document& d = s.doc();
        d.addLayer("Barre");
        d.layer(0).pixels.fillRect({20, 40, 120, 20}, {200, 60, 30, 255});
        d.layer(0).mask = img::LayerMask(255);
        d.layer(0).mask->pixels.fillRect({100, 40, 20, 20}, {0, 0, 0, 255});
        s.commit(QStringLiteral("Barre"));
        s.selectMask(img::Mask::rect(200, 120, {80, 20, 100, 60}), QStringLiteral("Rectangle")); // déborde sur du vide
        const img::Mask before = d.selection();
        QVERIFY(s.beginTransform());
        img::PuppetWarp w;
        w.pins = {{{85, 50}, {85, 50}}, {{135, 50}, {135, 50}}};
        s.endTransformPuppet(w, img::Resample::Bilinear); // rien ne bouge
        QVERIFY(d.selection().at(170, 30) == before.at(170, 30));
        QVERIFY(s.beginTransform());
        for (auto& p : w.pins) p.dst[1] += 40;
        s.endTransformPuppet(w, img::Resample::Bilinear);
        QCOMPARE(d.layer(0).pixelAt(110, 90).a, uint8_t(255));
        QVERIFY(d.selection().at(110, 90) == 255 && d.selection().at(110, 50) == 0 && d.selection().at(170, 30) == 0 && d.selection().at(60, 50) == 0);
        QVERIFY(img::selectionFromMask(*d.layer(0).mask, 200, 120).at(110, 90) == 0);
        s.undo();
        QVERIFY(d.selection().at(170, 30) == 255 && d.selection().at(110, 90) == 0);
    }

    void puppetPinMenu()
    {
        QSettings().remove(QStringLiteral("puppet"));
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        auto* s = canvas->session();
        s->editLayers([](img::Document& doc) {
            doc.layer(doc.addLayer("Barre")).pixels.fillRect({50, 80, 200, 40}, {200, 60, 30, 255});
            return true;
        }, QStringLiteral("Test"));
        const QImage before = s->render();
        QVERIFY(canvas->beginPuppetWarp());
        auto& pw = *w.tools().transform.puppet;
        const auto& pins = pw.warp.pins;
        const auto menu = [&](QPointF doc, const QString& action) {
            w.contextChoice_ = action;
            return w.execContextMenu(w.canvasContextItems(doc), {});
        };
        const QPointF a(60, 100), b(240, 100), centre(150, 100);
        QVERIFY(w.canvasContextItems({40, 20}).empty());
        QVERIFY(!menu(a, QStringLiteral("Supprimer toutes les épingles")));
        QCOMPARE(w.lastContextLabels_, (QStringList{QStringLiteral("Ajouter une épingle"), QStringLiteral("---"),
                 QStringLiteral("Supprimer toutes les épingles"), QStringLiteral("Sélectionner toutes les épingles"), QStringLiteral("Masquer le maillage")}));
        // Le clic droit est transmis par la vue, même avec un outil de peinture actif.
        const QPoint at = canvas->fromDoc(a).toPoint();
        w.contextChoice_ = QStringLiteral("Ajouter une épingle");
        QContextMenuEvent ev(QContextMenuEvent::Mouse, at, canvas->mapToGlobal(at));
        QApplication::sendEvent(canvas, &ev);
        QCOMPARE(pins.size(), size_t(1));
        QVERIFY(!menu(a, QStringLiteral("Sélectionner toutes les épingles")));
        QVERIFY(menu(b, QStringLiteral("Ajouter une épingle")));
        QCOMPARE(pins.size(), size_t(2));
        QVERIFY(!menu(a, QStringLiteral("Rotation automatique")));
        QCOMPARE(pw.selected, std::vector<int>{0});
        QCOMPARE(w.lastContextLabels_, (QStringList{QStringLiteral("Supprimer l'épingle"), QStringLiteral("Rotation automatique"),
                 QStringLiteral("Réinitialiser la profondeur"), QStringLiteral("---"), QStringLiteral("Avancer l'épingle"),
                 QStringLiteral("Reculer l'épingle"), QStringLiteral("---"), QStringLiteral("Supprimer toutes les épingles"),
                 QStringLiteral("Sélectionner toutes les épingles"), QStringLiteral("Masquer le maillage")}));
        canvas->puppetSetRotation(25);
        QVERIFY(menu(a, QStringLiteral("Rotation automatique")));
        QVERIFY(!pins[0].rotate);
        const auto stale = w.canvasContextItems(b);
        QVERIFY(menu(centre, QStringLiteral("Sélectionner toutes les épingles")));
        QCOMPARE(pw.selected, (std::vector<int>{0, 1}));
        QVERIFY(menu(b, QStringLiteral("Avancer l'épingle")));
        QCOMPARE(pins[1].depth, 1);
        QCOMPARE(pins[0].depth, 0);
        QCOMPARE(pw.selected, (std::vector<int>{0, 1}));
        w.contextChoice_ = QStringLiteral("Supprimer l'épingle");
        w.execContextMenu(stale, {}); // l'épingle a changé depuis l'ouverture du menu
        QCOMPARE(pins.size(), size_t(2));
        QVERIFY(menu(b, QStringLiteral("Réinitialiser la profondeur")));
        QCOMPARE(pins[1].depth, 0);
        QVERIFY(menu(a, QStringLiteral("Reculer l'épingle")));
        QCOMPARE(pins[0].depth, -1);
        QVERIFY(canvas->puppetUndo());
        QCOMPARE(pins[0].depth, 0);
        const auto n = pw.undo.size();
        QVERIFY(menu(a, QStringLiteral("Masquer le maillage")));
        QVERIFY(!pw.showMesh && !w.command(QStringLiteral("view.show.mesh"))->isChecked());
        QVERIFY(menu(centre, QStringLiteral("Afficher le maillage")));
        QVERIFY(pw.showMesh && w.command(QStringLiteral("view.show.mesh"))->isChecked());
        QCOMPARE(pw.undo.size(), n);
        QVERIFY(menu(a, QStringLiteral("Supprimer l'épingle")));
        QVERIFY(pins.empty());
        QVERIFY(canvas->puppetUndo());
        QCOMPARE(pins.size(), size_t(2));
        QVERIFY(menu(centre, QStringLiteral("Supprimer toutes les épingles")));
        QVERIFY(pins.empty());
        canvas->cancelTransform();
        QCOMPARE(s->render(), before);
        QSettings().remove(QStringLiteral("puppet"));
    }
};

static const UiTestsIn<UiTest07> registered;

#include "test_07.moc"

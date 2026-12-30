#include "common.h"

#include "contentawarefilldialog.h"
#include "recovery.h"

#include <QDeadlineTimer>
#include <QThread>

class UiTest463ObjetsA : public UiTests {
    Q_OBJECT
    static void noise(img::Document& d)
    {
        QByteArray px(qsizetype(d.width()) * d.height() * 4, Qt::Uninitialized);
        quint32 v = 1;
        for (qsizetype i = 0; i < px.size(); ++i) px[i] = i % 4 == 3 ? char(255) : char((v = v * 1664525 + 1013904223) >> 24);
        d.layer(0).pixels.writeRect(d.bounds(), reinterpret_cast<const uint8_t*>(px.constData()), qsizetype(d.width()) * 4);
    }
    static void edit(Session* s, img::Rgba8 color)
    {
        s->doc().activeLayer()->pixels.fillRect({40, 50, 120, 90}, color);
        s->commit(QStringLiteral("Retouche"));
    }
    static void quiet(MainWindow& w)
    {
        w.recovery()->saveNow();
        QTRY_VERIFY(!w.recovery()->working());
    }
    static void copyFolder(const QString& from, const QString& to)
    {
        QVERIFY(QDir().mkpath(to));
        for (const QFileInfo& f : QDir(from).entryInfoList({QStringLiteral("*.imagine")}, QDir::Files)) QVERIFY(QFile::copy(f.filePath(), to + QLatin1Char('/') + f.fileName()));
    }

private slots:
    // Arrêt brutal entre la fin d'un enregistrement à part et la suppression de la copie de secours : au retour, la copie est plus
    // ancienne que le fichier. L'enregistrer demande d'abord, et annuler garde le fichier
    void olderCopyAsksBeforeReplacing463_data()
    {
        QTest::addColumn<bool>("unknown");
        QTest::newRow("version connue") << false;
        QTest::newRow("version inconnue") << true; // le fichier d'origine n'a pas pu être daté
    }
    void olderCopyAsksBeforeReplacing463()
    {
        QFETCH(bool, unknown);
        QTemporaryDir dir;
        const QString place = dir.filePath(QStringLiteral("Recovery")), crash = dir.filePath(QStringLiteral("arrêt")), path = dir.filePath(QStringLiteral("image.imagine"));
        const auto wait = qScopeGuard([] { MainWindow::saveWaitMs = 60000; });
        {
            MainWindow w;
            w.show();
            w.startRecovery(place);
            CanvasWidget* c = w.newDocument(900, 700, true);
            Session* s = c->session();
            QVERIFY(w.writeFile(c, path));
            if (unknown) s->setFileStamp(std::nullopt);
            edit(s, {250, 10, 20, 255});
            quiet(w);
            copyFolder(place, crash); // ce que le disque garde si le programme meurt ici
            edit(s, {10, 240, 30, 255});
            MainWindow::saveWaitMs = 0;
            w.command(QStringLiteral("file.save"))->trigger();
            QVERIFY(w.savingLate(s));
            QTRY_VERIFY(!w.savingLate() && !s->isModified());
            QTRY_VERIFY(!w.recovery()->working());
            w.dropDocuments();
        }
        const QByteArray newer = readBytes(path);
        MainWindow w;
        w.show();
        w.startRecovery(crash);
        QTRY_VERIFY(!w.recovery()->working());
        Session* s = w.currentSession();
        QVERIFY(s && s->path() == path && s->isModified());
        QCOMPARE(s->doc().layer(0).pixels.pixel(60, 60), (img::Rgba8{250, 10, 20, 255}));
        QVERIFY(s->changedOnDisk());
        int asked = 0;
        const auto answer = [&](bool replace) {
            QTimer::singleShot(100, &w, [&, replace] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                asked += box->objectName() == QLatin1String("changedOnDisk");
                replace ? box->defaultButton()->click() : box->reject();
            });
            w.command(QStringLiteral("file.save"))->trigger();
            QTRY_VERIFY(!w.savingLate());
        };
        answer(false);
        QCOMPARE(asked, 1);
        QCOMPARE(readBytes(path), newer);
        QVERIFY(s->isModified());
        answer(true);
        QCOMPARE(asked, 2);
        QVERIFY(!s->isModified() && readBytes(path) != newer);
    }

    // Retouché pendant l'écriture, puis copié avant sa fin : la copie apprend la version que l'enregistrement vient de poser, et le
    // retour ne la prend pas pour celle d'une autre application
    void copyLearnsTheSavedVersion463()
    {
        QTemporaryDir dir;
        const QString place = dir.filePath(QStringLiteral("Recovery")), crash = dir.filePath(QStringLiteral("arrêt")), path = dir.filePath(QStringLiteral("image.imagine"));
        const auto wait = qScopeGuard([] { MainWindow::saveWaitMs = 60000; });
        {
            MainWindow w;
            w.show();
            w.startRecovery(place);
            CanvasWidget* c = w.newDocument(900, 700, true);
            Session* s = c->session();
            QVERIFY(w.writeFile(c, path));
            edit(s, {250, 10, 20, 255});
            MainWindow::saveWaitMs = 0;
            w.command(QStringLiteral("file.save"))->trigger();
            QVERIFY(w.savingLate(s));
            edit(s, {10, 240, 30, 255});
            w.recovery()->saveNow();
            QTRY_VERIFY(!w.savingLate() && !w.recovery()->working());
            QVERIFY(s->isModified());
            quiet(w); // l'intervalle suivant, sans autre retouche
            copyFolder(place, crash);
            w.dropDocuments();
        }
        MainWindow w;
        w.show();
        w.startRecovery(crash);
        QTRY_VERIFY(!w.recovery()->working());
        Session* s = w.currentSession();
        QVERIFY(s && s->path() == path && s->isModified() && !s->changedOnDisk());
        QCOMPARE(s->doc().layer(0).pixels.pixel(60, 60), (img::Rgba8{10, 240, 30, 255}));
    }

    // Une application tuée à différents moments d'un enregistrement à part : le fichier est l'ancien ou le nouveau, entier. Relancer
    // n'y touche pas, et la copie d'avant demande avant de remplacer le nouveau
    void killedWhileSaving463()
    {
        const auto file = [](const QString& root) { return root + QStringLiteral("/images/grande.imagine"); };
        const auto store = [](const QString& root) { return root + QStringLiteral("/Recovery"); };
        if (const QString root = qEnvironmentVariable("IMAGINE_KILLED_SAVE"); !root.isEmpty()) { // l'application à tuer
            MainWindow w;
            w.show();
            w.startRecovery(store(root));
            QVERIFY(w.openFile(file(root)));
            edit(w.currentSession(), {250, 10, 20, 255});
            quiet(w);
            MainWindow::saveWaitMs = 0;
            std::puts("SAVE");
            std::fflush(stdout);
            w.command(QStringLiteral("file.save"))->trigger();
            QTest::qWait(60000 * kPatience);
            return;
        }
        QTemporaryDir dir;
        QByteArray original;
        int before = 0, after = 0;
        for (const int delay : {-1, 5, 50, 150, 400, 0}) { // -1 : dès que le fichier d'à côté paraît ; 0 : dès que le nouveau est en place
            const QString root = dir.filePath(QString::number(delay)), path = file(root), images = QFileInfo(path).path();
            QVERIFY(QDir().mkpath(images) && QDir().mkpath(store(root)));
            if (original.isEmpty()) {
                img::Document d(3000, 2000);
                d.addLayer("Fond");
                noise(d);
                Session s(std::move(d), QStringLiteral("grande"));
                QString error;
                QVERIFY2(s.writeNative(path, error), qPrintable(error));
                original = readBytes(path);
            } else {
                QFile f(path);
                QVERIFY(f.open(QIODevice::WriteOnly) && f.write(original) == original.size());
            }
            Piloted app({QStringLiteral("killedWhileSaving463")}, {QStringLiteral("IMAGINE_KILLED_SAVE=") + root}, QCoreApplication::applicationFilePath());
            const QDateTime stamp = QFileInfo(path).lastModified();
            QByteArray line;
            for (int i = 0; i < 200 && !line.startsWith("SAVE"); ++i) line = app.line();
            QVERIFY(line.startsWith("SAVE"));
            const auto writes = [&] { return QDir(images).entryList(QDir::Files | QDir::Hidden).size() > 1 || QFileInfo(path).lastModified() != stamp; };
            for (QDeadlineTimer limit(60000 * kPatience); delay < 0 && !writes() && !limit.hasExpired();) QThread::usleep(200); // sans pause : l'écriture est courte
            if (delay > 0) QTest::qWait(delay);
            else if (delay == 0) QVERIFY(QTest::qWaitFor([&] { return QFileInfo(path).lastModified() != stamp; }, 60000 * kPatience));
            app.p.kill();
            QVERIFY(app.p.waitForFinished(20000 * kPatience));
            const QByteArray left = readBytes(path);
            (left == original ? before : after) += 1;
            img::Document d;
            QString error;
            QVERIFY2(Session::readNative(path, d, error), qPrintable(error));
            QCOMPARE(d.layer(0).pixels.pixel(60, 60) == (img::Rgba8{250, 10, 20, 255}), left != original);
            MainWindow w;
            w.show();
            w.startRecovery(store(root));
            QTRY_VERIFY(!w.recovery()->working());
            if (Session* s = w.currentSession()) { // tué avant que la copie ne soit retirée
                QCOMPARE(s->path(), path);
                QCOMPARE(s->changedOnDisk(), left != original);
            } else {
                QVERIFY(left != original);
            }
            QCOMPARE(readBytes(path), left);
            w.dropDocuments();
        }
        QVERIFY2(before > 0 && after > 0, qPrintable(QStringLiteral("%1 avant, %2 après").arg(before).arg(after)));
    }

    // Des pixels déjà déplacés, repris avec Alt et lâchés sur un autre document : il en reçoit une copie, et l'original garde son
    // premier déplacement, sans copie ni étape de plus (PhotoCraft #10059)
    void movedPiecesGoToAnotherDocument463()
    {
        MainWindow w;
        w.resize(1700, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* a = w.newDocument(300, 200, true);
        Session* from = a->session();
        from->layerFromBackground(QStringLiteral("Fond"));
        const int blue = from->doc().addLayer("Bleu");
        from->doc().layer(blue).pixels.fillRect({40, 50, 30, 20}, {0, 0, 200, 255});
        from->setActiveLayer(blue);
        from->commitLayerOpacity();
        CanvasWidget* b = w.newDocument(400, 300, true);
        Session* to = b->session();
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = false;
        w.tools().move.transformControls = false;
        auto* tabs = w.documentArea()->tabs();
        const auto tabAt = [&](CanvasWidget* c) { return tabs->tabBar()->mapToGlobal(tabs->tabBar()->tabRect(w.documentArea()->indexOf(c)).center()); };
        const auto at = [](CanvasWidget* c, QPointF doc) { return c->mapToGlobal(c->fromDoc(doc).toPoint()); };
        const auto send = [&](QWidget* to_, QEvent::Type type, QPoint global, Qt::KeyboardModifiers mods = Qt::NoModifier) {
            QMouseEvent e(type, to_->mapFromGlobal(global), global, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
            QApplication::sendEvent(to_, &e);
        };
        for (CanvasWidget* c : {b, a}) {
            tabs->setCurrentIndex(w.documentArea()->indexOf(c));
            QCoreApplication::processEvents();
            c->fitToWindow();
            QCoreApplication::processEvents();
        }
        from->combineSelection(img::Mask::rect(300, 200, {40, 50, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        send(a, QEvent::MouseButtonPress, at(a, {45, 55}));
        send(a, QEvent::MouseMove, at(a, {100, 90}));
        send(a, QEvent::MouseMove, at(a, {145, 115}));
        send(a, QEvent::MouseButtonRelease, at(a, {145, 115}));
        const auto shown = [&] { return from->render(); };
        const QImage moved = shown();
        const img::Rect outline = from->doc().selection().bounds();
        QVERIFY(std::abs(outline.x - 140) <= 1 && std::abs(outline.y - 110) <= 1);
        QCOMPARE(moved.pixelColor(outline.x + 5, outline.y + 5), QColor(0, 0, 200));
        const int steps = from->history().count(), index = from->history().index();
        const QPointF grab(outline.x + 5, outline.y + 5);
        send(a, QEvent::MouseButtonPress, at(a, grab), Qt::AltModifier);
        send(a, QEvent::MouseMove, at(a, grab + QPointF(12, 9)), Qt::AltModifier);
        send(a, QEvent::MouseMove, tabAt(b), Qt::AltModifier);
        QCOMPARE(w.currentCanvas(), b);
        QCoreApplication::processEvents();
        send(&w, QEvent::MouseMove, at(b, {200, 150}));
        send(&w, QEvent::MouseButtonRelease, at(b, {200, 150}));
        QCoreApplication::processEvents();
        QCOMPARE(to->doc().layerCount(), 2);
        const img::Rect got = img::contentBounds(*to->doc().activeLayer());
        QVERIFY(got.w == 10 && got.h == 10 && std::abs(got.x - 195) <= 1 && std::abs(got.y - 145) <= 1);
        QCOMPARE(shown(), moved);
        QVERIFY(from->doc().selection().bounds() == outline);
        QCOMPARE(from->history().count(), steps);
        QCOMPARE(from->history().index(), index);
        // L'original se déplace encore, d'un seul morceau
        tabs->setCurrentIndex(w.documentArea()->indexOf(a));
        QCoreApplication::processEvents();
        send(a, QEvent::MouseButtonPress, at(a, grab));
        send(a, QEvent::MouseMove, at(a, grab + QPointF(20, 20)));
        send(a, QEvent::MouseButtonRelease, at(a, grab + QPointF(20, 20)));
        QVERIFY(shown().pixelColor(outline.x + 2, outline.y + 2) != QColor(0, 0, 200));
        QCOMPARE(shown().pixelColor(outline.x + 25, outline.y + 25), QColor(0, 0, 200));
    }

    // Atténuer garde « Normal » en Couleurs indexées, où Remplir dit « Seuil » ; fermer un document en mode Masque rend au suivant
    // ses couleurs (PhotoCraft #18551, #18039, #18135)
    void fadeNameAndMaskColors463()
    {
        MainWindow w;
        w.show();
        img::Document doc(80, 60);
        doc.color.format = {img::ColorMode::Indexed, img::SampleType::U8};
        img::ColorTable table;
        table.colors = {{255, 255, 255}, {0, 0, 0}};
        doc.color.table = std::make_shared<const img::ColorTable>(table);
        doc.addLayer("Index");
        doc.layer(0).pixels.fillRect(doc.bounds(), {255, 255, 255, 255});
        Session* s = w.addDocument(std::move(doc), {}, QStringLiteral("index"))->session();
        const auto first = [&](const char* id, const char* box) {
            QString name;
            QTimer::singleShot(100, &w, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!d) return;
                if (const auto* mode = d->findChild<QComboBox*>(QLatin1String(box))) name = mode->itemText(mode->findData(int(img::BlendMode::Normal)));
                d->reject();
            });
            w.command(QLatin1String(id))->trigger();
            return name;
        };
        QCOMPARE(first("edit.fill", "fillMode"), QStringLiteral("Seuil"));
        QVERIFY(s->fill(toToolColor(Qt::black), {}, QStringLiteral("Remplir")));
        QVERIFY(s->fadeable());
        QCOMPARE(first("edit.fade", "fadeMode"), QStringLiteral("Normal"));
        s->setUnsaved(false);

        w.tools().foreground = QColor(200, 0, 0);
        w.tools().background = QColor(0, 0, 200);
        CanvasWidget* masked = w.newDocument(80, 60, true);
        w.command(QStringLiteral("select.editInQuickMaskMode"))->trigger();
        QVERIFY(masked->session()->inQuickMask() && w.tools().foreground != QColor(200, 0, 0));
        masked->session()->setUnsaved(false);
        w.command(QStringLiteral("file.close"))->trigger();
        QCOMPARE(w.currentSession(), s);
        QCOMPARE(w.tools().foreground, QColor(200, 0, 0));
        QCOMPARE(w.tools().background, QColor(0, 0, 200));
    }

    // Toute la zone d'échantillonnage effacée : l'aperçu le dit, OK garde la boîte ouverte avec l'erreur (PhotoCraft #7384)
    void erasedSamplingAreaIsSaid463()
    {
        QSettings().remove(QStringLiteral("contentAwareFill"));
        MainWindow w;
        Session* s = w.newDocument(120, 80, true)->session();
        s->selectMask(img::Mask::rect(120, 80, {48, 28, 24, 24}), QStringLiteral("Sélection"));
        const int steps = s->history().count();
        {
            ContentAwareFillDialog d(&w, s);
            d.show();
            d.setSampling(img::CafSampling::Rectangular);
            d.setTool(ContentAwareFillDialog::Tool::Brush);
            d.setBrushAdd(false);
            d.setBrushSize(400);
            d.press({60, 40}, Qt::NoModifier);
            d.move({62, 40});
            d.release({62, 40});
            d.waitPreview();
            QVERIFY(!d.previewReady());
            QVERIFY2(d.hintText().contains(QStringLiteral("Rien à échantillonner")), qPrintable(d.hintText()));
            const auto buttons = d.findChildren<QPushButton*>();
            const auto ok = std::ranges::find_if(buttons, [](QPushButton* b) { return b->objectName() == QLatin1String("cafOk"); });
            QVERIFY(ok != buttons.end());
            (*ok)->click();
            QVERIFY(d.isVisible());
            QVERIFY2(d.errorText().contains(QStringLiteral("Rien à échantillonner")), qPrintable(d.errorText()));
            d.reject();
        }
        QCOMPARE(s->history().count(), steps);
        QSettings().remove(QStringLiteral("contentAwareFill"));
    }

    // La Sélection de tracé déplace le tracé d'un texte par sa ligne, et le texte avec lui ; ses lettres glissent toujours le long du
    // tracé, un calque verrouillé reste en place, et rien ne reste choisi que Suppr effacerait
    void pathSelectionMovesTheTypePath463()
    {
        using img::Knot;
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, from);
            for (int i = 1; i <= 6; ++i) {
                const QPointF p = from + (to - from) * i / 6;
                QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, to);
        };
        img::TextContent line, area;
        line.text = "abc", line.size = 20;
        QVERIFY(img::putTextOnPath(line, img::Subpath{false, {Knot::corner(40, 150), Knot::corner(200, 150), Knot::corner(360, 150)}}, 20));
        area.text = "un texte dans une forme", area.size = 14;
        QVERIFY(img::putTextInArea(area, img::Path{{img::Subpath{true, {Knot::corner(50, 50), Knot::corner(200, 50), Knot::corner(200, 120), Knot::corner(50, 120)}}}}));
        w.setTool(Tool::PathSelection);
        for (const auto& [content, grab] : {std::pair{line, QPointF(280, 150)}, std::pair{area, QPointF(125, 120)}}) {
            const int i = s->newTextLayer(content);
            s->commit(QStringLiteral("Texte"));
            const auto text = [&]() -> const img::TextContent& { return *s->doc().layer(i).text; };
            const auto first = [&] { return img::typePath(text())->subpaths.front().knots.front().anchor; };
            const auto was = first();
            const img::TextContent before = text();
            const img::Rect ink = img::contentBounds(s->doc().layer(i));
            const int steps = s->history().index();
            for (const Qt::KeyboardModifiers mods : {Qt::KeyboardModifiers(), Qt::KeyboardModifiers(Qt::AltModifier)}) {
                drag(at(grab.x(), grab.y()), at(grab.x() + 30, grab.y() + 40), mods);
                QCOMPARE(s->history().index(), steps + 1);
                QVERIFY2(std::abs(first().x - was.x - 30) < 1.5 && std::abs(first().y - was.y - 40) < 1.5, qPrintable(QStringLiteral("%1 %2").arg(first().x - was.x).arg(first().y - was.y)));
                QCOMPARE(img::typePath(text())->subpaths.size(), size_t(1)); // Alt n'en fait pas une copie
                const img::Rect now = img::contentBounds(s->doc().layer(i));
                QVERIFY(std::abs(now.x - ink.x - 30) <= 2 && std::abs(now.y - ink.y - 40) <= 2 && std::abs(now.w - ink.w) <= 2);
                QCOMPARE(text().text, before.text);
                QVERIFY(s->doc().paths.empty() && s->activePath() == -1 && s->editedPath() == -1 && !w.tools().typePathMoves);
                s->undo();
                QVERIFY(text() == before);
            }
            // Un clic ne change rien
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at(grab.x(), grab.y()));
            QVERIFY(s->history().index() == steps && !w.tools().typePathMoves);
            s->setLayerLocks(i, img::LockPosition);
            const int locked = s->history().index();
            drag(at(grab.x(), grab.y()), at(grab.x() + 30, grab.y() + 40));
            QCOMPARE(s->history().index(), locked);
            QVERIFY(text() == before && !w.tools().typePathMoves);
            s->setLayerLocks(i, 0);
            s->setLayerVisible(i, false);
        }
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest463ObjetsA> registered;
#include "test_463_objetsa.moc"

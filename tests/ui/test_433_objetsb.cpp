#include "common.h"
#include "contentawarefilldialog.h"
#include "exportdialog.h"
#include "remote/appcontrol.h"
#include "selectmaskdialog.h"
#include "vanishingdialog.h"

// Règles reprises de PhotoCraft : le zoom montré compte des pixels de l'écran, à toutes les densités
class UiTest433ObjetsB : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.resize(1200, 900);
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }

    // Relance cet essai dans un autre processus, avec ces variables ; faux dans ce processus-là
    static bool relaunched(const char* test, const QList<std::pair<QString, QString>>& vars)
    {
        QProcess child;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("IMAGINE_SCALE_PROBE"), QStringLiteral("1"));
        for (const auto& [name, value] : vars) env.insert(name, value);
        child.setProcessEnvironment(env);
        child.setProcessChannelMode(QProcess::MergedChannels);
        child.start(QCoreApplication::applicationFilePath(), {QString::fromLatin1(test)});
        const bool ok = child.waitForFinished(400000) && child.exitCode() == 0;
        if (!ok) qWarning("%s", child.readAll().constData());
        return ok;
    }
    static bool probing() { return qEnvironmentVariableIsSet("IMAGINE_SCALE_PROBE"); }

    // La plus longue suite de pixels rouges de l'écran sur une ligne
    static int redRun(QWidget* view)
    {
        const QImage shot = view->grab().toImage();
        int best = 0;
        for (int y = 0; y < shot.height(); ++y)
            for (int x = 0, run = 0; x < shot.width(); ++x) {
                const QColor c = shot.pixelColor(x, y);
                run = c.red() > 200 && c.green() < 60 && c.blue() < 60 ? run + 1 : 0;
                best = std::max(best, run);
            }
        return best;
    }

    static CanvasWidget* redDocument(MainWindow& w, int width, int height)
    {
        CanvasWidget* c = w.newDocument(width, height, true);
        c->session()->doc().layer(0).pixels.fillRect({0, 0, width, height}, {255, 0, 0, 255});
        c->session()->commit(QStringLiteral("Fond"));
        return c;
    }

private slots:
    // À 100 %, un pixel de l'image couvre un pixel de l'écran, à toutes les densités ; le champ, l'onglet, le Navigateur, le
    // pilotage, les paliers et les bornes disent ce pourcentage (PhotoCraft #1978, #2121). Une petite image s'ouvre à 100 %, pas
    // à la densité de l'écran (PhotoCraft #5089)
    void zoomCountsScreenPixels()
    {
        if (!probing()) {
            for (const char* scale : {"1", "1.25", "1.5", "2"})
                QVERIFY2(relaunched("zoomCountsScreenPixels", {{QStringLiteral("QT_SCALE_FACTOR"), QString::fromLatin1(scale)}}), scale);
            return;
        }
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = redDocument(w, 100, 80);
        const double dpr = c->devicePixelRatioF();
        QTRY_VERIFY(!c->awaitsFit());
        QCOMPARE(c->shownZoom(), 1.);
        QVERIFY(std::abs(c->zoom() * dpr - 1) < 1e-9);
        QCOMPARE(redRun(c), 100);
        auto* field = w.findChild<QLineEdit*>(QStringLiteral("statusZoom"));
        const auto says = [&](double percent) { // champ, onglet et Navigateur
            const QString text = field->text();
            return text.startsWith(QLocale().toString(percent, 'f', 2)) && w.documentArea()->tabs()->tabText(w.documentArea()->indexOf(c)).contains(QStringLiteral("@ %1").arg(QLocale().toString(percent, 'g', 4)));
        };
        QTRY_VERIFY(says(100));
        w.command(QStringLiteral("view.zoomIn"))->trigger();
        QCOMPARE(c->shownZoom(), 2.);
        QTRY_VERIFY(says(200));
        QTRY_VERIFY(std::abs(redRun(c) - 200) <= 1); // au bout du palier ; le bord peut tomber entre deux pixels
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        w.command(QStringLiteral("view.zoomOut"))->trigger();
        QCOMPARE(c->shownZoom(), 2. / 3);
        w.command(QStringLiteral("view.twoHundredPercent"))->trigger();
        QCOMPARE(c->shownZoom(), 2.);
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        QTRY_COMPARE(redRun(c), 100);

        // Taille d'impression : la résolution de l'écran des préférences, sur celle du document
        w.command(QStringLiteral("view.printSize"))->trigger();
        QCOMPARE(c->shownZoom(), std::floor(Preferences().screenPpi()) / c->session()->doc().resolution);

        // Le champ : ce que l'on y tape, dans les bornes dites en pixels de l'écran
        field->setFocus();
        field->setText(QStringLiteral("300 %"));
        emit field->editingFinished();
        QCOMPARE(c->shownZoom(), 3.);
        c->zoomTo(1e9, c->viewRect().center());
        QCOMPARE(c->shownZoom(), CanvasWidget::maxZoom());
        QVERIFY(c->zoomFull());
        c->zoomTo(0, c->viewRect().center());
        QCOMPARE(c->shownZoom(), c->minZoom());
        QVERIFY(c->zoomLeast());

        // Navigateur : sa valeur suit, et la choisit
        NavigatorPanel panel;
        panel.setCanvas(c);
        auto* percent = panel.findChild<QDoubleSpinBox*>();
        QVERIFY(percent);
        c->zoomToShown(0.5, c->viewRect().center());
        QTRY_COMPARE(percent->value(), 50.);
        percent->setValue(400);
        QCOMPARE(c->shownZoom(), 4.);

        // Pilotage
        auto* app = new remote::AppControl(w); // à la fenêtre
        remote::Access access;
        access.token = QString(64, QLatin1Char('a'));
        QString announce, error;
        QVERIFY2(app->start(0, access, announce, error), qPrintable(error));
        img::json::Value ask = img::json::Value::object();
        ask.set("zoom", 1.0);
        const img::json::Value state = app->handle("ui.set", ask);
        QCOMPARE(c->shownZoom(), 1.);
        QVERIFY(state.find("zoom") && state.find("zoom")->toNumber() == 1);
    }

    // La grille de pixels se montre au-delà de 500 % montrés, d'un trait d'un pixel de l'écran
    void pixelGridFollowsShownZoom()
    {
        if (!probing()) {
            for (const char* scale : {"1", "2"})
                QVERIFY2(relaunched("pixelGridFollowsShownZoom", {{QStringLiteral("QT_SCALE_FACTOR"), QString::fromLatin1(scale)}}), scale);
            return;
        }
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = redDocument(w, 20, 20);
        QTRY_VERIFY(!c->awaitsFit());
        c->zoomToShown(5, c->viewRect().center());
        QCOMPARE(redRun(c), 100);
        c->zoomToShown(8, c->viewRect().center());
        QTRY_COMPARE(redRun(c), 7);
    }

    // La fenêtre passe d'un écran à un autre plus dense : le pourcentage et le milieu de la vue restent, au retour aussi
    void zoomKeptAcrossScreens()
    {
        if (!probing()) {
            QTemporaryDir dir;
            const QString path = dir.filePath(QStringLiteral("ecrans.json"));
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(R"({"screens":[{"name":"a","x":0,"y":0,"width":1600,"height":1000,"logicalDpi":96,"logicalBaseDpi":96,"dpr":1},)"
                    R"({"name":"b","x":1600,"y":0,"width":3200,"height":2000,"logicalDpi":192,"logicalBaseDpi":96,"dpr":1}]})");
            f.close();
            QVERIFY(relaunched("zoomKeptAcrossScreens", {{QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen:configfile=") + path}}));
            return;
        }
        QCOMPARE(QGuiApplication::screens().size(), 2);
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = redDocument(w, 3000, 2000);
        QTRY_VERIFY(!c->awaitsFit());
        QCOMPARE(c->devicePixelRatioF(), 1.);
        c->zoomToShown(1, c->viewRect().center());
        c->centerOn({900, 700});
        const auto middle = [&] { return c->toDoc(QRectF(c->viewRect()).center()); };
        w.windowHandle()->setScreen(QGuiApplication::screens()[1]);
        w.move(QGuiApplication::screens()[1]->geometry().topLeft() + QPoint(20, 20));
        QTRY_COMPARE(c->devicePixelRatioF(), 2.);
        QTRY_COMPARE(c->shownZoom(), 1.);
        QVERIFY(QLineF(middle(), {900, 700}).length() < 2);
        QVERIFY(w.findChild<QLineEdit*>(QStringLiteral("statusZoom"))->text().startsWith(QStringLiteral("100")));
        w.windowHandle()->setScreen(QGuiApplication::screens()[0]);
        w.move(20, 20);
        QTRY_COMPARE(c->devicePixelRatioF(), 1.);
        QTRY_COMPARE(c->shownZoom(), 1.);
        QVERIFY(QLineF(middle(), {900, 700}).length() < 2);
    }

    // Les boîtes plein écran et l'aperçu d'Exporter sous comptent aussi des pixels de l'écran
    void dialogsCountScreenPixels()
    {
        if (!probing()) {
            for (const char* scale : {"1", "2"})
                QVERIFY2(relaunched("dialogsCountScreenPixels", {{QStringLiteral("QT_SCALE_FACTOR"), QString::fromLatin1(scale)}}), scale);
            return;
        }
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = redDocument(w, 120, 90);
        Session* s = c->session();
        const auto check = [](QDialog& d, const char* what, int percent) {
            d.resize(1000, 700);
            d.show();
            if (!QTest::qWaitForWindowExposed(&d)) return false;
            const bool ok = QTest::qWaitFor([&] {
                return redRun(&d) == 120 * percent / 100 && (!d.windowTitle().contains(QLatin1Char('%')) || d.windowTitle().contains(QStringLiteral("%1 %").arg(percent)));
            }, 4000);
            if (!ok) qWarning("%s : %d, %s", what, redRun(&d), qPrintable(d.windowTitle()));
            d.close();
            return ok;
        };
        {
            VanishingDialog d(nullptr, s);
            QVERIFY(check(d, "Point de fuite", 100));
        }
        {
            ExportAsDialog d(nullptr, s);
            QVERIFY(check(d, "Exporter sous", 100));
        }
        s->doc().setSelection(img::Mask::rect(120, 90, {0, 0, 120, 90}));
        s->commit(QStringLiteral("Sélection"));
        {
            SelectMaskDialog d(nullptr, s, false);
            d.show();
            QVERIFY(QTest::qWaitForWindowExposed(&d));
            QVERIFY2(d.windowTitle().contains(QStringLiteral("100 %")), qPrintable(d.windowTitle()));
        }
        // Fluidité agrandit une petite image jusqu'à 400 %
        bool seen = false;
        QTimer watch;
        QObject::connect(&watch, &QTimer::timeout, &watch, [&] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!d || seen) return;
            seen = d->windowTitle().contains(QStringLiteral("400 %")) && redRun(d) == 480;
            if (!seen) qWarning("%d %s", redRun(d), qPrintable(d->windowTitle()));
            d->reject();
        });
        watch.start(300);
        w.command(QStringLiteral("filter.liquify"))->trigger();
        QVERIFY(seen);
    }

    // Pixelliser agit sur tous les calques choisis qu'elle concerne, en une étape, et se grise quand aucun ne convient
    // (PhotoCraft #2244)
    void rasterizesEverySelectedLayer()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(200, 150, true);
        Session* s = c->session();
        img::Document& d = s->doc();
        img::FillContent red;
        red.color = {1, 0, 0};
        const auto text = std::make_shared<const img::TextContent>();
        for (const char* name : {"Pixels", "Forme", "Remplissage", "Texte 1", "Texte 2"}) d.addLayer(name);
        d.layer(2).fill = d.layer(3).fill = std::make_shared<const img::FillContent>(red);
        d.layer(2).shape = true;
        img::VectorMask outline;
        outline.path = img::rectShape(20, 20, 60, 40);
        d.layer(2).vmask = outline;
        d.layer(4).text = d.layer(5).text = text;
        s->commit(QStringLiteral("Calques"));
        const auto choose = [&](const std::vector<int>& layers) {
            s->setActiveLayer(0); // oublie la sélection d'avant
            s->setActiveLayer(layers.front());
            for (size_t i = 1; i < layers.size(); ++i) s->toggleLayerSelected(layers[i]);
        };
        const auto on = [&](const char* id) { return w.command(QStringLiteral("layer.rasterize.") + QLatin1String(id))->isEnabled(); };
        // Le calque actif n'a que des pixels : les autres suffisent
        choose({4, 5, 1});
        QTRY_VERIFY(on("type") && on("layer") && !on("shape") && !on("fillContent"));
        const int before = s->history().index();
        w.command(QStringLiteral("layer.rasterize.type"))->trigger();
        QVERIFY(!d.layer(4).text && !d.layer(5).text);
        QCOMPARE(s->history().index(), before + 1);
        s->undo();
        QVERIFY(d.layer(4).text && d.layer(5).text);
        choose({1, 2, 3, 4});
        QTRY_VERIFY(on("type") && on("layer") && on("shape") && on("fillContent"));
        w.command(QStringLiteral("layer.rasterize.layer"))->trigger();
        for (int i : {2, 3, 4})
            QVERIFY2(!d.layer(i).fill && !d.layer(i).text && !d.layer(i).vmask, qPrintable(QStringLiteral("%1 : %2 %3 %4").arg(i).arg(!d.layer(i).fill).arg(!d.layer(i).text).arg(!d.layer(i).vmask)));
        QVERIFY(d.layer(5).text);
        QCOMPARE(s->history().index(), before + 1);
        s->undo();
        // Le fond : la forme garde son tracé en masque vectoriel
        choose({2, 3});
        w.command(QStringLiteral("layer.rasterize.fillContent"))->trigger();
        QVERIFY(!d.layer(2).fill && d.layer(2).vmask && !d.layer(2).shape && !d.layer(3).fill);
        QCOMPARE(s->history().index(), before + 1);
        choose({1});
        QTRY_VERIFY(!on("type") && !on("layer") && !on("shape") && !on("fillContent"));
    }

    // La touche d'une commande grisée : la barre d'état dit pourquoi, et quoi faire dans l'ordre (PhotoCraft #7107)
    void greyedShortcutSaysWhy()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        QAction* scale = w.command(QStringLiteral("edit.contentAwareScale"));
        scale->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+Shift+Y")));
        const auto press = [&](QWidget* on) {
            w.statusBar()->clearMessage();
            QTest::keyClick(on, Qt::Key_Y, Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier);
            return w.statusBar()->currentMessage();
        };
        QTRY_VERIFY(!scale->isEnabled());
        QVERIFY(press(&w).contains(QStringLiteral("aucun document")));
        CanvasWidget* c = w.newDocument(200, 150, true);
        QTRY_VERIFY(!c->awaitsFit());
        QVERIFY(!scale->isEnabled());
        c->setFocus();
        const QString background = press(c);
        QVERIFY2(background.contains(QStringLiteral("d'après l'arrière-plan")) && !background.contains(QStringLiteral("puis")), qPrintable(background));
        // Un recadrage en cours, d'abord
        w.setTool(Tool::Crop);
        c->fitToWindow();
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        QTest::mousePress(c, Qt::LeftButton, {}, at(20, 20));
        QTest::mouseMove(c, at(80, 70));
        QTest::mouseMove(c, at(150, 120));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(150, 120));
        QVERIFY(c->cropPending());
        const QString crop = press(c);
        QVERIFY2(crop.indexOf(QStringLiteral("recadrage")) > 0 && crop.indexOf(QStringLiteral("d'après l'arrière-plan")) > crop.indexOf(QStringLiteral("recadrage")), qPrintable(crop));
        QVERIFY(c->cropPending());
        c->cancelCrop();
        w.setTool(Tool::Move);
        w.command(QStringLiteral("layer.new.layerFromBackground"))->setEnabled(true);
        c->session()->layerFromBackground(QStringLiteral("Calque 0"));
        QTRY_VERIFY(scale->isEnabled());
        QCOMPARE(press(c), QString());
        QTRY_VERIFY(c->isTransforming());
    }

    // Un palier de zoom : le zoom est tout de suite le nouveau, l'image montrée y va en 185 ms ; Alt relâché l'achève (PhotoCraft
    // #18683)
    void zoomStepGlides()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.tools().animatedZoom = true;
        CanvasWidget* c = redDocument(w, 100, 80);
        QTRY_VERIFY(!c->awaitsFit());
        const double one = c->zoom();
        w.command(QStringLiteral("view.zoomIn"))->trigger();
        QCOMPARE(c->shownZoom(), 2.);
        QVERIFY(c->paintedZoom() >= one && c->paintedZoom() < c->zoom());
        QTRY_COMPARE_WITH_TIMEOUT(c->paintedZoom(), c->zoom(), 2000);
        QTRY_COMPARE(redRun(c), 200);
        // Un deuxième palier pendant le premier part de l'image montrée
        w.command(QStringLiteral("view.zoomOut"))->trigger();
        const double from = c->paintedZoom();
        w.command(QStringLiteral("view.zoomIn"))->trigger();
        QVERIFY(c->paintedZoom() <= from + 1e-9);
        QTRY_COMPARE_WITH_TIMEOUT(c->paintedZoom(), c->zoom(), 2000);
        // Alt + clic de l'outil Zoom ; la touche relâchée
        w.setTool(Tool::Zoom);
        c->setFocus();
        QTest::mouseClick(c, Qt::LeftButton, Qt::AltModifier, c->viewRect().center());
        QCOMPARE(c->shownZoom(), 1.);
        QVERIFY(c->paintedZoom() > c->zoom());
        QTest::keyRelease(c, Qt::Key_Alt);
        QCOMPARE(c->paintedZoom(), c->zoom());
        // Un autre changement de la vue l'interrompt, et sans « Zoom animé » il n'y en a pas
        w.command(QStringLiteral("view.zoomIn"))->trigger();
        c->zoomToShown(4, c->viewRect().center());
        QCOMPARE(c->paintedZoom(), c->zoom());
        w.tools().animatedZoom = false;
        w.command(QStringLiteral("view.zoomOut"))->trigger();
        QCOMPARE(c->paintedZoom(), c->zoom());
    }

    // Déplacement basé sur le contenu d'une zone vide du calque : refusé et dit, sauf si tous les calques s'échantillonnent
    // (PhotoCraft #12387)
    void contentMoveNeedsPixels()
    {
        img::Document doc(120, 90);
        doc.layer(doc.addLayer("Fond")).pixels.fillRect({0, 0, 120, 90}, {40, 90, 160, 255});
        doc.addLayer("Vide");
        doc.setActive(1);
        doc.setSelection(img::Mask::rect(120, 90, {10, 10, 20, 20}));
        Session s(std::move(doc), QStringLiteral("Test"));
        PatchSettings p;
        p.moveAllLayers = false;
        QString why;
        const int at = s.history().index();
        QVERIFY(!s.contentAwareMove({50, 20}, p, {}, &why));
        QVERIFY2(why.contains(QStringLiteral("vide")), qPrintable(why));
        QCOMPARE(s.history().index(), at);
        p.moveAllLayers = true;
        QVERIFY(s.contentAwareMove({50, 20}, p, {}, &why));
        QCOMPARE(s.history().index(), at + 1);
    }

    // Sélectionner et masquer › Tracés de sélection : animés, et sans rupture d'un pixel à l'autre, comme dans l'image
    // (PhotoCraft #10506)
    void selectMaskAntsMarch()
    {
        img::Document doc(60, 60);
        doc.layer(doc.addLayer("Photo")).pixels.fillRect({0, 0, 60, 60}, {255, 0, 0, 255});
        doc.setSelection(img::Mask::rect(60, 60, {10, 10, 40, 40}));
        Session s(std::move(doc), QStringLiteral("Test"));
        SelectMaskDialog d(nullptr, &s, false);
        d.show();
        QVERIFY(QTest::qWaitForWindowExposed(&d));
        d.setView(SelectMaskDialog::View::MarchingAnts);
        auto* view = d.findChild<QWidget*>(QStringLiteral("selectMaskView"));
        QVERIFY(view);
        QTRY_VERIFY(!d.previewPending() && !d.ants().empty());
        const auto outline = [&] { // le bord du haut, de gauche à droite : noir ou blanc
            const QImage shot = view->grab().toImage();
            QString row;
            for (int y = 0; y < shot.height() && row.size() < 40; ++y) {
                row.clear();
                for (int x = 0; x < shot.width(); ++x) {
                    const QColor c = shot.pixelColor(x, y);
                    if (c == QColor(Qt::black)) row += QLatin1Char('n');
                    else if (c == QColor(Qt::white)) row += QLatin1Char('b');
                    else if (row.size() < 40) row.clear();
                    else break;
                }
            }
            return row;
        };
        const QString first = outline();
        QVERIFY2(first.size() >= 40 && first.contains(QStringLiteral("nnnnbbbbnnnnbbbb")), qPrintable(first));
        QTRY_VERIFY(outline() != first);
        d.reject();
    }

    // La déformation d'un grand calque se calcule à part, avec son avancement ; Annuler rouvre la grille telle qu'elle était, et
    // le résultat ne fait qu'une étape (PhotoCraft #1015)
    void largeWarpRunsApart()
    {
        const auto clean = qScopeGuard([wait = Session::wholeWaitMs] { Session::wholeWaitMs = wait; });
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(900, 700, false);
        Session* s = c->session();
        s->editLayers([](img::Document& d) {
            const int i = d.addLayer("Motif");
            for (int y = 100; y < 600; y += 20)
                for (int x = 100; x < 800; x += 20) d.layer(i).pixels.fillRect({x, y, 20, 20}, {uint8_t(x / 4), uint8_t(y / 3), uint8_t(x * y % 251), 255});
            return true;
        }, QStringLiteral("Motif"));
        const int layer = s->doc().active();
        const auto pixels = [&] {
            std::vector<img::Rgba8> all;
            for (int y = 0; y < 700; y += 7)
                for (int x = 0; x < 900; x += 7) all.push_back(s->doc().layer(layer).pixelAt(x, y));
            return all;
        };
        const auto bend = [&] {
            w.command(QStringLiteral("edit.transform.warp"))->trigger();
            auto* style = w.findChild<QComboBox*>(QStringLiteral("warpStyle"));
            style->setCurrentIndex(style->findData(int(img::WarpStyle::Arc)));
            return c->isTransforming() && w.tools().transform.warp && w.tools().transform.warp->style == img::WarpStyle::Arc;
        };
        const auto progress = [&] { return w.findChild<QProgressDialog*>(QStringLiteral("wholeProgress")); };
        const auto start = pixels();
        const int at = s->history().index();
        // Court : sans boîte
        Session::wholeWaitMs = 60000;
        QVERIFY(bend());
        const img::Warp asked = *w.tools().transform.warp;
        QTest::keyClick(c, Qt::Key_Return);
        QVERIFY(!s->isLate() && !c->isTransforming());
        QCOMPARE(s->history().index(), at + 1);
        const auto wanted = pixels();
        QVERIFY(wanted != start);
        s->undo();
        QVERIFY(pixels() == start);
        // Long : le document d'avant et la boîte ; Annuler rend la grille
        Session::wholeWaitMs = 0;
        QVERIFY(bend());
        QTest::keyClick(c, Qt::Key_Return);
        QVERIFY(s->isLate() && progress());
        QVERIFY(pixels() == start);
        progress()->findChild<QPushButton*>()->click();
        QTRY_VERIFY(!s->isLate() && c->isTransforming());
        QCOMPARE(s->history().index(), at);
        QVERIFY(w.tools().transform.warp && *w.tools().transform.warp == asked);
        // Appliquée de nouveau, jusqu'au bout
        QTest::keyClick(c, Qt::Key_Return);
        QVERIFY(s->isLate());
        QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
        QCOMPARE(s->history().index(), at + 1);
        QVERIFY(pixels() == wanted && !c->isTransforming());
        s->undo();
        QVERIFY(pixels() == start);
    }

    // Texte › Options de langue : les chiffres et le romain vertical, sur tous les textes choisis en une étape, avec leur coche ; le
    // compositeur, qui ne faisait rien, n'y est plus (PhotoCraft #32323, #32326)
    void languageOptionsActOnText()
    {
        using D = img::CharStyle::Digits;
        MainWindow w;
        QVERIFY(shown(w));
        const auto cmd = [&](const char* k) { return w.command(QLatin1String("type.languageOptions.") + QLatin1String(k)); };
        QVERIFY(!cmd("middleEasternAndSouthAsianComposer"));
        CanvasWidget* c = w.newDocument(300, 200, true);
        Session* s = c->session();
        for (const char* text : {"12", "345"}) {
            img::TextContent t;
            t.text = text;
            t.size = 30;
            t.m = {1, 0, 0, 1, 40, 80};
            s->newTextLayer(t);
            s->commitText(QStringLiteral("Texte"));
        }
        s->setActiveLayer(1);
        s->toggleLayerSelected(2);
        QTRY_VERIFY(cmd("hindiDigits")->isEnabled() && !cmd("hindiDigits")->isChecked());
        QVERIFY(!cmd("standardVerticalRomanAlignment")->isEnabled()); // texte horizontal
        const int at = s->history().index();
        const auto digits = [&](int i) { return s->doc().layer(i).text->digits; };
        cmd("hindiDigits")->trigger();
        QVERIFY(digits(1) == D::ArabicIndic && digits(2) == D::ArabicIndic);
        QCOMPARE(s->history().index(), at + 1);
        QTRY_VERIFY(cmd("hindiDigits")->isChecked());
        cmd("farsiDigits")->trigger();
        QVERIFY(digits(1) == D::Persian && digits(2) == D::Persian);
        QTRY_VERIFY(cmd("farsiDigits")->isChecked() && !cmd("hindiDigits")->isChecked());
        cmd("ltrArabicDigits")->trigger();
        QVERIFY(digits(1) == D::Western);
        w.command(QStringLiteral("type.orientation.vertical"))->trigger();
        QTRY_VERIFY(cmd("standardVerticalRomanAlignment")->isEnabled() && cmd("standardVerticalRomanAlignment")->isChecked());
        cmd("standardVerticalRomanAlignment")->trigger();
        QVERIFY(s->doc().layer(1).text->hasFeature(img::CharStyle::RotateRoman) && s->doc().layer(2).text->hasFeature(img::CharStyle::RotateRoman));
        QTRY_VERIFY(!cmd("standardVerticalRomanAlignment")->isChecked());
    }
};

static const UiTestsIn<UiTest433ObjetsB> registered;
#include "test_433_objetsb.moc"

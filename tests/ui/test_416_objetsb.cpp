#include "common.h"

// Règles reprises de PhotoCraft : Comparer avec l'original, Statistiques, nom de l'épreuve, repères
class UiTest416ObjetsB : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }
    static QColor colour(CanvasWidget* c, QPointF at)
    {
        const QImage image = c->grab().toImage();
        return image.pixelColor((c->viewRotation().map(c->fromDoc(at)) * image.devicePixelRatio()).toPoint());
    }

private slots:
    // Pendant la comparaison, Historique, Couches et Tracés refusent, avec la raison, et la comparaison continue (PhotoCraft #28255)
    void comparePanelsRefuse()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(80, 60, true);
        Session* s = c->session();
        s->addLayer();
        s->commit(QStringLiteral("Calque"));
        const int at = s->history().index();
        c->startCompare();
        c->endCompare();
        w.command(QStringLiteral("view.compareWithOriginal"))->trigger();
        for (const char* id : {"history", "channels", "paths"}) {
            QWidget* panel = w.panel(QLatin1String(id));
            QVERIFY2(panel && !panel->isEnabled(), id);
            w.statusBar()->clearMessage();
            QTest::mouseClick(panel, Qt::LeftButton, {}, QPoint(20, 12));
            QVERIFY2(w.statusBar()->currentMessage().contains(QStringLiteral("comparaison")), id);
        }
        QVERIFY(c->comparing());
        QCOMPARE(s->history().index(), at);
        w.command(QStringLiteral("view.compareWithOriginal"))->trigger();
        for (const char* id : {"history", "channels", "paths", "properties"}) QVERIFY(w.panel(QLatin1String(id))->isEnabled());
    }

    // La ligne saisie se déplace au clavier : 1 % de la vue, 10 % avec Maj ou Page, Début et Fin aux bords ; un appui ailleurs la
    // quitte (PhotoCraft CompareLine)
    void compareLineKeys()
    {
        QSettings().remove(QStringLiteral("compare/view"));
        MainWindow w;
        w.resize(1100, 760);
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(200, 100, true);
        w.command(QStringLiteral("view.compareWithOriginal"))->trigger();
        const auto press = [&](int key, Qt::KeyboardModifiers mods = {}) {
            QTest::keyClick(c, static_cast<Qt::Key>(key), mods);
            return qRound(c->comparePosition() * 1000);
        };
        c->setComparePosition(0.5);
        QCOMPARE(press(Qt::Key_Right), 500); // elle n'est pas saisie
        const auto grab = [&] {
            const bool level = c->compareShown() == CanvasWidget::CompareView::TopBottom;
            const double at = c->comparePosition();
            QTest::mouseClick(c, Qt::LeftButton, {}, level ? QPoint(30, int(at * c->height())) : QPoint(int(at * c->width()), 30));
        };
        grab();
        QCOMPARE(press(Qt::Key_Right), 510);
        QCOMPARE(press(Qt::Key_Left), 500);
        QCOMPARE(press(Qt::Key_Up), 500); // l'autre sens ne fait rien
        QCOMPARE(press(Qt::Key_Right, Qt::ShiftModifier), 600);
        QCOMPARE(press(Qt::Key_PageDown), 500);
        QCOMPARE(press(Qt::Key_PageUp), 600);
        QCOMPARE(press(Qt::Key_Home), 0);
        QCOMPARE(press(Qt::Key_End), 1000);
        c->setCompareView(CanvasWidget::CompareView::TopBottom);
        c->setComparePosition(0.5);
        grab();
        QCOMPARE(press(Qt::Key_Down), 510);
        QCOMPARE(press(Qt::Key_Up), 500);
        QCOMPARE(press(Qt::Key_PageDown), 600);
        QTest::mouseClick(c, Qt::LeftButton, {}, QPoint(30, 30));
        QCOMPARE(press(Qt::Key_Up), 600);
        c->setCompareView(CanvasWidget::CompareView::LeftRight);
    }

    // L'original suit l'épreuve et les couches montrées, choisies avant ou pendant la comparaison
    void compareFollowsView()
    {
        MainWindow w;
        w.resize(900, 700);
        QVERIFY(shown(w));
        img::Document doc(200, 100);
        doc.addLayer("Rouge");
        doc.activeLayer()->pixels.fillRect({0, 0, 200, 100}, {200, 60, 30, 255});
        CanvasWidget* c = w.addDocument(std::move(doc), {}, QStringLiteral("Vue"));
        c->setCompareView(CanvasWidget::CompareView::Single);
        const QPointF spot(100, 50);
        w.command(QStringLiteral("view.proofSetup.workingCyanPlate"))->trigger(); // elle attend pendant la comparaison
        w.command(QStringLiteral("view.proofColors"))->trigger();
        w.command(QStringLiteral("view.compareWithOriginal"))->trigger();
        QVERIFY(c->comparing());
        const QColor plain = colour(c, spot);
        QCOMPARE(plain, QColor(200, 60, 30));
        w.command(QStringLiteral("view.proofColors"))->trigger();
        QVERIFY(c->comparing() && c->proofColors());
        const QColor proof = colour(c, spot);
        QVERIFY(proof != plain);
        w.command(QStringLiteral("view.compareWithOriginal"))->trigger();
        QCOMPARE(colour(c, spot), proof);
        w.command(QStringLiteral("view.proofColors"))->trigger();
        c->session()->doc().colorShown = {true, false, false, true};
        emit c->session()->pixelsChanged(QRect(0, 0, 200, 100));
        const QColor red = colour(c, spot);
        w.command(QStringLiteral("view.compareWithOriginal"))->trigger();
        QCOMPARE(colour(c, spot), red);
        c->setCompareView(CanvasWidget::CompareView::LeftRight);
    }

    // Fermer un autre document laisse la comparaison ; fermer le sien la finit avant la question. Modifier la barre d'outils attend et
    // dit pourquoi ; elle ne commence pas pendant une action en pause (PhotoCraft #28255)
    void compareCloseAndWaits()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(80, 60, true);
        CanvasWidget* c = w.newDocument(80, 60, true);
        c->session()->addLayer();
        QAction* compare = w.command(QStringLiteral("view.compareWithOriginal"));
        compare->trigger();
        QVERIFY(c->comparing());
        w.statusBar()->clearMessage();
        emit w.toolBox()->customizeRequested();
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("comparaison")));
        emit w.documentArea()->closeRequested(0);
        QCOMPARE(w.documentArea()->count(), 1);
        QVERIFY(c->comparing());
        c->session()->setUnsaved(true);
        bool during = true;
        QTimer::singleShot(0, [&] {
            during = c->comparing();
            if (QWidget* box = QApplication::activeModalWidget()) box->close();
        });
        w.command(QStringLiteral("file.close"))->trigger();
        QCOMPARE(w.documentArea()->count(), 1);
        QVERIFY(!during && !c->comparing());
        c->session()->setUnsaved(false);
    }

    // Après Taille de l'image, l'original refait ses styles comme l'image courante, à la nouvelle taille ou à l'ancienne ; un quart
    // de tour et l'annulation les suivent (PhotoCraft #28255)
    void compareRedrawsStyles()
    {
        MainWindow w;
        w.resize(1100, 900);
        QVERIFY(shown(w));
        img::Document doc(100, 60);
        doc.addLayer("Fond");
        doc.activeLayer()->pixels.fillRect({0, 0, 100, 60}, {255, 255, 255, 255});
        doc.addLayer("Carré");
        doc.activeLayer()->pixels.fillRect({30, 20, 20, 20}, {0, 160, 0, 255});
        img::LayerStyle style;
        img::Effect stroke = img::defaultEffect(img::FxKind::Stroke);
        stroke.size = 4;
        style.items.push_back(stroke);
        doc.activeLayer()->style = std::make_shared<const img::LayerStyle>(style);
        CanvasWidget* c = w.addDocument(std::move(doc), {}, QStringLiteral("Styles"));
        Session* s = c->session();
        c->setCompareView(CanvasWidget::CompareView::Single);
        const auto same = [&](const char* step) {
            c->zoomActual();
            c->centerOn({s->doc().width() / 2., s->doc().height() / 2.});
            const QImage now = c->grab().toImage();
            QVERIFY2(c->startCompare(), step);
            const QImage was = c->grab().toImage();
            c->endCompare();
            int far = 0;
            const QRect image = QRectF(c->fromDoc({0, 0}), c->fromDoc(QPointF(s->doc().width(), s->doc().height()))).toAlignedRect().adjusted(2, 2, -2, -2).intersected(now.rect());
            for (int y = image.top(); y <= image.bottom(); ++y)
                for (int x = image.left(); x <= image.right(); ++x) {
                    const QColor a = now.pixelColor(x, y), b = was.pixelColor(x, y);
                    far = std::max({far, std::abs(a.red() - b.red()), std::abs(a.green() - b.green()), std::abs(a.blue() - b.blue())});
                }
            QVERIFY2(far <= 1, qPrintable(QStringLiteral("%1 : %2").arg(QLatin1String(step)).arg(far)));
        };
        same("ouvert");
        s->resizeImage(300, 180, img::Resample::Bicubic, 0, false, 0);
        QTRY_COMPARE(s->doc().width(), 300);
        same("effets gardés");
        s->undo();
        QCOMPARE(s->doc().openedSize, img::Document::OpenedSize{});
        s->turn(img::Turn::Rotate90Cw);
        QTRY_COMPARE(s->doc().width(), 60);
        s->resizeImage(180, 200, img::Resample::Bicubic, 0, true, 0);
        QTRY_COMPARE(s->doc().width(), 180);
        QCOMPARE(s->doc().openedSize.x, 2.);
        QCOMPARE(s->doc().openedSize.y, 3.);
        c->setCompareView(CanvasWidget::CompareView::LeftRight);
    }

    // Statistiques : le mode et l'alignement choisis restent pour la séance, rien n'est écrit dans les réglages (PhotoCraft)
    void statisticsForTheRun()
    {
        QSettings().setValue(QStringLiteral("statistics/mode"), 2);
        MainWindow w;
        QTimer::singleShot(0, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            QCOMPARE(dlg->findChild<QComboBox*>(QStringLiteral("stackMode"))->currentText(), QStringLiteral("Moyenne"));
            dlg->reject();
        });
        w.command(QStringLiteral("file.scripts.statistics"))->trigger();
        QSettings().remove(QStringLiteral("statistics"));
    }

    // RVB standard Internet et RVB du moniteur : l'onglet porte la description du profil (PhotoCraft #27962)
    void proofProfileName()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(50, 50, true);
        auto* tabs = w.findChild<QTabWidget*>();
        const auto title = [&] { return tabs->tabText(tabs->currentIndex()); };
        const QString name = QLatin1Char('/') + colorui::profileLabel(QStringLiteral("srgb")) + QLatin1Char(')');
        for (const char* id : {"view.proofSetup.internetStandardRgb", "view.proofSetup.monitorRgb"}) {
            w.command(QLatin1String(id))->trigger();
            QVERIFY2(title().contains(name), qPrintable(title()));
        }
    }

    // Comptage : une seule sorte de repères, son nombre ; plusieurs, les repères visibles puis ceux du groupe actif, 0 s'il est
    // masqué (PhotoCraft #11764)
    void countReadout()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(100, 100, true);
        Session* s = c->session();
        w.setTool(Tool::Count);
        const auto text = [&] { return w.findChild<QLabel*>(QStringLiteral("countTotal"))->text(); };
        const auto show = [&](bool on) { s->editCountGroup([on](img::CountGroup& g) { g.visible = on; }, QStringLiteral("Groupe")); };
        QCOMPARE(text(), QStringLiteral("Nombre : 0"));
        for (int i = 0; i < 3; ++i) s->addCount({10. + 5 * i, 10});
        QCOMPARE(text(), QStringLiteral("Nombre : 3"));
        show(false);
        QCOMPARE(text(), QStringLiteral("Nombre : 3"));
        show(true);
        s->newCountGroup(QStringLiteral("Deux"));
        QCOMPARE(text(), QStringLiteral("Nombre : 3 (0)"));
        for (int i = 0; i < 2; ++i) s->addCount({10. + 5 * i, 40});
        QCOMPARE(text(), QStringLiteral("Nombre : 5 (2)"));
        show(false);
        QCOMPARE(text(), QStringLiteral("Nombre : 3 (0)"));
        s->setActiveCountGroup(0);
        QCOMPARE(text(), QStringLiteral("Nombre : 3 (3)"));
        show(false);
        QCOMPARE(text(), QStringLiteral("Nombre : 0 (0)"));
    }

    // Magnétisme et ses cibles sont ceux de chaque document ; un nouveau prend ceux du document courant ; sans document, la
    // dernière bascule de Magnétisme. Ce qui est décoché le reste au lancement suivant (PhotoCraft #19809, #19610, #3762)
    void snapPerDocumentAndRestart()
    {
        const auto checked = [](MainWindow& w, const char* id) { return w.command(QLatin1String(id))->isChecked(); };
        {
            MainWindow w;
            QVERIFY(shown(w));
            QTabWidget* tabs = w.documentArea()->tabs();
            CanvasWidget* a = w.newDocument(48, 32, true);
            CanvasWidget* b = w.newDocument(48, 32, true);
            const auto go = [&](CanvasWidget* c) { tabs->setCurrentIndex(w.documentArea()->indexOf(c)); };
            w.command(QStringLiteral("view.snap"))->trigger();
            w.command(QStringLiteral("view.snapTo.grid"))->setChecked(false);
            QVERIFY(!b->extras().snap && a->extras().snap && a->extras().snapGrid);
            go(a);
            QVERIFY(checked(w, "view.snap") && checked(w, "view.snapTo.grid"));
            CanvasWidget* c = w.newDocument(48, 32, true); // comme A, quoique la dernière bascule ait décoché B
            QVERIFY(checked(w, "view.snap") && c->extras().snap);
            w.command(QStringLiteral("view.snapTo.layers"))->trigger();
            go(b);
            QVERIFY(!checked(w, "view.snap") && !checked(w, "view.snapTo.grid") && checked(w, "view.snapTo.layers"));
            go(c);
            QVERIFY(checked(w, "view.snap") && !checked(w, "view.snapTo.layers"));
            for (const char* id : {"view.show.pixelGrid", "view.show.notes", "view.show.count", "view.extras"}) w.command(QLatin1String(id))->setChecked(false);
        }
        MainWindow w;
        QVERIFY(shown(w));
        for (const char* id : {"view.snap", "view.snapTo.layers", "view.show.pixelGrid", "view.show.notes", "view.show.count", "view.extras"}) QVERIFY2(!checked(w, id), id);
        QVERIFY(checked(w, "view.snapTo.grid") && checked(w, "view.snapTo.guides"));
        CanvasWidget* c = w.newDocument(48, 32, true);
        QVERIFY(!c->extras().snap && !c->extras().snapLayers && !c->extras().pixelGrid && c->extras().snapGuides);
    }

    // Centre à centre, à l'écart l'un de l'autre : le trait va d'un centre à l'autre ; par un bord, il longe les deux calques
    // (PhotoCraft #16856)
    void centreGuideBetweenCentres()
    {
        MainWindow w;
        w.resize(1200, 900);
        QVERIFY(shown(w));
        img::Document doc(1000, 800);
        const auto add = [&](const char* name, img::Rect r) {
            doc.addLayer(name);
            doc.activeLayer()->pixels.fillRect(r, {200, 0, 0, 255});
        };
        add("A", {100, 100, 200, 160});
        add("C", {400, 100, 100, 100});
        add("B", {600, 400, 150, 120});
        CanvasWidget* c = w.addDocument(std::move(doc), {}, QStringLiteral("Centres"));
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = false;
        c->fitOnScreen();
        const auto drag = [&](QPointF by) {
            const QPointF from(675, 460);
            QTest::mousePress(c, Qt::LeftButton, {}, c->fromDoc(from).toPoint());
            QTest::mouseMove(c, c->fromDoc(from + by / 2).toPoint());
            QTest::mouseMove(c, c->fromDoc(from + by).toPoint());
            const auto lines = c->smartGuides();
            QTest::mouseRelease(c, Qt::LeftButton, {}, c->fromDoc(from + by).toPoint());
            c->session()->undo();
            return lines;
        };
        const auto at = [](const std::vector<QLineF>& lines, double x) {
            for (const QLineF& l : lines)
                if (l.x1() == x && l.x2() == x) return l;
            return QLineF();
        };
        const QLineF centre = at(drag({-225, 100}), 450);
        QCOMPARE(centre.y1(), 150.);
        QVERIFY2(std::abs(centre.y2() - 560) < 3, qPrintable(QString::number(centre.y2())));
        const QLineF edge = at(drag({-500, 0}), 100);
        QCOMPARE(edge.y1(), 100.);
        QVERIFY2(std::abs(edge.y2() - 520) < 3, qPrintable(QString::number(edge.y2())));
    }

    // Fenêtre › Disposition : chaque document garde son zoom et le point au centre de sa vue (PhotoCraft #16885)
    void arrangeKeepsViews()
    {
        MainWindow w;
        w.resize(1200, 900);
        QVERIFY(shown(w));
        std::vector<CanvasWidget*> all;
        for (const QSize size : {QSize(1600, 1200), QSize(1200, 1600), QSize(2000, 900)}) all.push_back(w.newDocument(size.width(), size.height(), true));
        const auto middle = [](CanvasWidget* c) { return c->toDoc(QPointF(c->width(), c->height()) / 2); };
        for (size_t i = 0; i < all.size(); ++i) {
            all[i]->zoomTo(i == 1 ? 3 : 1, QPointF(all[i]->rect().center()));
            all[i]->centerOn({600, 450});
        }
        for (const char* id : {"window.arrange.threeUpVertical", "window.arrange.tile", "window.arrange.consolidateAllToTabs"}) {
            w.command(QLatin1String(id))->trigger();
            QTest::qWait(50);
            for (size_t i = 0; i < all.size(); ++i) {
                w.documentArea()->tabs()->setCurrentIndex(w.documentArea()->indexOf(all[i])); // un onglet caché aussi, une fois montré
                QTest::qWait(20);
                QCOMPARE(all[i]->zoom(), i == 1 ? 3. : 1.);
                const QPointF now = middle(all[i]);
                QVERIFY2(QLineF(now, {600, 450}).length() < 2, qPrintable(QStringLiteral("%1 %2 : %3 ; %4").arg(QLatin1String(id)).arg(i).arg(now.x()).arg(now.y())));
            }
        }
    }

    // Un SVG aux dégradés répétés ou en miroir s'ouvre avec toutes ses bandes (PhotoCraft #31738)
    void svgGradientSpread()
    {
        QTemporaryDir dir;
        MainWindow w;
        QVERIFY(shown(w));
        for (const char* spread : {"repeat", "reflect"}) {
            const QString path = dir.filePath(QLatin1String(spread) + QStringLiteral(".svg"));
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QByteArray("<svg xmlns='http://www.w3.org/2000/svg' width='200' height='20'><linearGradient id='g' gradientUnits='userSpaceOnUse' x1='0' y1='0' x2='50' y2='0' spreadMethod='") + spread +
                    "'><stop offset='0' stop-color='#000'/><stop offset='1' stop-color='#fff'/></linearGradient><rect width='200' height='20' fill='url(#g)'/></svg>");
            f.close();
            QVERIFY(w.openFile(path));
            const img::Document& doc = w.currentSession()->doc();
            QCOMPARE(doc.width(), 200);
            const auto tone = [&](int x) {
                uint8_t px[4];
                doc.composite({x, 10, 1, 1}, px, 4);
                return int(px[0]);
            };
            const bool mirrored = qstrcmp(spread, "reflect") == 0;
            for (const auto& [x, want] : std::initializer_list<std::pair<int, int>>{{5, 28}, {45, 232}, {55, mirrored ? 227 : 28}, {95, mirrored ? 23 : 232}, {105, 28}, {145, 232}})
                QVERIFY2(std::abs(tone(x) - want) < 12, qPrintable(QStringLiteral("%1 %2 : %3").arg(QLatin1String(spread)).arg(x).arg(tone(x))));
        }
    }
};
static const UiTestsIn<UiTest416ObjetsB> registered;
#include "test_416_objetsb.moc"

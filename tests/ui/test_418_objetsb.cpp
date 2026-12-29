#include "common.h"

// Règles reprises de PhotoCraft : centre de la vue, lame de l'outil Tranche, Comparer d'un Bitmap, menus sans document
class UiTest418ObjetsB : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }

private slots:
    // Une vue qui change de taille garde au centre le même point du document, son zoom et des pixels entiers ; à l'ouverture elle
    // s'ajuste encore (PhotoCraft, View.center)
    void resizeKeepsCentre()
    {
        MainWindow w;
        w.resize(1200, 900);
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(3000, 2000, true);
        QCoreApplication::processEvents();
        QVERIFY(QLineF(c->toDoc(QPointF(c->width(), c->height()) / 2), {1500, 1000}).length() < 80);
        const auto middle = [&] { return c->toDoc(QPointF(c->width(), c->height()) / 2); };
        for (const double angle : {0., 30.}) {
            c->setViewAngle(angle);
            c->zoomTo(1, QPointF(c->rect().center()));
            c->centerOn({1400, 900});
            const QPointF before = middle(), start = c->fromDoc({0, 0});
            // Des écarts impairs à la suite : le demi-pixel ne s'accumule pas
            for (const QSize size : {QSize(1101, 850), QSize(1000, 801), QSize(1003, 804), QSize(1006, 807), QSize(1150, 850), QSize(1200, 900)}) {
                w.resize(size);
                QCoreApplication::processEvents();
                const QPointF now = middle();
                QVERIFY2(QLineF(now, before).length() < 1.5, qPrintable(QStringLiteral("%1° %2 × %3 : %4 ; %5").arg(angle).arg(size.width()).arg(size.height()).arg(now.x()).arg(now.y())));
                QCOMPARE(c->zoom(), 1.);
                if (angle == 0) {
                    const QPointF moved = c->fromDoc({0, 0}) - start;
                    QCOMPARE(moved, QPointF(moved.toPoint()));
                }
            }
        }
        // Un onglet caché aussi, une fois montré
        c->setViewAngle(0);
        c->centerOn({1400, 900});
        w.newDocument(200, 200, true);
        w.resize(900, 700);
        QCoreApplication::processEvents();
        w.documentArea()->tabs()->setCurrentIndex(w.documentArea()->indexOf(c));
        QCoreApplication::processEvents();
        QVERIFY(QLineF(middle(), {1400, 900}).length() < 1.5);
        QCOMPARE(c->zoom(), 1.);
    }

    // Cliquer d'un document à l'autre dans une mosaïque ne déplace pas leurs images : les pieds de tous les cadres ont la même
    // hauteur, celui du document actif compris (PhotoCraft #28304)
    void activePaneKeepsImage()
    {
        MainWindow w;
        w.resize(1400, 900);
        QVERIFY(shown(w));
        std::vector<CanvasWidget*> all;
        for (int i = 0; i < 3; ++i) all.push_back(w.newDocument(1600, 1200, true));
        for (const char* id : {"window.arrange.threeUpVertical", "window.arrange.tile", "window.arrange.twoUpHorizontal"}) {
            w.command(QLatin1String(id))->trigger();
            QTRY_VERIFY(all.back()->isVisible() && all.back()->width() > 60);
            QTest::qWait(100);
            for (CanvasWidget* c : all) c->zoomActual();
            for (int turn = 0; turn < 2; ++turn)
                for (CanvasWidget* c : all) {
                    if (!c->isVisible()) continue;
                    std::vector<std::tuple<bool, QSize, QPointF>> before;
                    for (const CanvasWidget* v : all) before.push_back({v->isVisible(), v->size(), v->fromDoc({0, 0})});
                    QTest::mouseClick(c, Qt::LeftButton, {}, QPoint(c->width() / 2, 40));
                    QTest::qWait(30);
                    QCOMPARE(w.currentCanvas(), c);
                    std::vector<int> feet;
                    for (const auto* f : w.findChildren<QWidget*>(QStringLiteral("documentFoot"))) feet.push_back(f->height());
                    for (const int h : feet) QCOMPARE(h, feet.front());
                    for (size_t k = 0; k < all.size(); ++k) {
                        const auto& [visible, size, at] = before[k];
                        QCOMPARE(all[k]->isVisible(), visible);
                        if (!visible) continue;
                        QVERIFY2(all[k]->size() == size, qPrintable(QStringLiteral("%1 : %2 × %3, %4 × %5").arg(QLatin1String(id)).arg(size.width()).arg(size.height()).arg(all[k]->width()).arg(all[k]->height())));
                        QCOMPARE(all[k]->fromDoc({0, 0}), at);
                    }
                }
        }
    }

    // L'outil Tranche montre la croix quand le calque actif, ou un groupe qui le tient, a Tout verrouiller ; un verrou partiel et
    // l'arrière-plan gardent la lame, des tranches verrouillées la flèche (PhotoCraft #26608)
    void sliceKnifeLockAll()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        Session* s = c->session();
        w.setTool(Tool::Slice);
        const auto hover = [c] {
            const QPointF p = c->fromDoc({150, 100});
            QEnterEvent in(p, p, c->mapToGlobal(p));
            QApplication::sendEvent(c, &in);
            QMouseEvent move(QEvent::MouseMove, p, c->mapToGlobal(p), Qt::NoButton, Qt::NoButton, {});
            QApplication::sendEvent(c, &move);
            return c->cursor();
        };
        const double ratio = c->devicePixelRatioF();
        const QCursor blade = paintcursors::iconAt(QLatin1String(toolInfo(Tool::Slice).icon), {2, 20}, ratio), cross = paintcursors::cross(ratio);
        s->setActiveLayer(0);
        QVERIFY(hover() == blade);
        s->addLayer();
        const int layer = s->doc().active();
        s->setLayerLocks(layer, img::LockPixels | img::LockPosition | img::LockTransparency);
        QVERIFY(hover() == blade);
        s->setLayerLocks(layer, img::LockAll);
        QVERIFY(hover() == cross);
        s->setLayerLocks(layer, 0);
        QVERIFY(hover() == blade);
        w.command(QStringLiteral("layer.groupLayers"))->trigger();
        const int group = s->doc().active();
        QVERIFY(s->doc().isGroup(group));
        s->setLayerLocks(group, img::LockAll);
        s->setActiveLayer(s->doc().childrenOf(group).front());
        QVERIFY(hover() == cross);
        s->setSlicesLocked(true);
        QCOMPARE(hover().shape(), Qt::ArrowCursor);
    }

    // Un Bitmap rééchantillonné à la conversion : l'original comparé prend la même taille, au plus proche, sans gris (PhotoCraft)
    void bitmapCompareSize()
    {
        MainWindow w;
        QVERIFY(shown(w));
        QTemporaryDir dir;
        QImage image(120, 80, QImage::Format_RGB32);
        for (int y = 0; y < 80; ++y)
            for (int x = 0; x < 120; ++x) image.setPixelColor(x, y, (x / 3 + y / 3) % 2 ? Qt::black : Qt::white);
        QVERIFY(image.save(dir.filePath(QStringLiteral("damier.png"))));
        QVERIFY(w.openFile(dir.filePath(QStringLiteral("damier.png"))));
        CanvasWidget* c = w.currentCanvas();
        Session* s = c->session();
        const double ppi = s->doc().resolution;
        QTimer answers;
        connect(&answers, &QTimer::timeout, &w, [ppi] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!d) return;
            if (auto* output = d->findChild<QDoubleSpinBox*>(QStringLiteral("resolution"))) {
                output->setValue(ppi / 2);
                d->findChild<QComboBox*>(QStringLiteral("method"))->setCurrentIndex(0);
            }
            if (auto* box = qobject_cast<QMessageBox*>(d); box && box->defaultButton()) box->defaultButton()->click(); // Supprimer les couleurs
            else d->accept();
        });
        answers.start(50);
        w.command(QStringLiteral("image.mode.grayscale"))->trigger();
        QCOMPARE(s->doc().color.format.mode, img::ColorMode::Grayscale);
        w.command(QStringLiteral("image.mode.bitmap"))->trigger();
        QCOMPARE(s->doc().color.format.mode, img::ColorMode::Bitmap);
        QCOMPARE(QSize(s->doc().width(), s->doc().height()), QSize(60, 40));
        QCOMPARE(s->doc().openedSize.x, .5);
        QCOMPARE(s->doc().openedSize.y, .5);
        QCOMPARE(s->doc().openedSize.method, static_cast<int>(img::Resample::Nearest));
        c->zoomTo(8, QPointF(c->rect().center()));
        c->centerOn({30, 20});
        const QImage now = c->grab().toImage();
        QVERIFY(c->startCompare());
        const QImage was = c->grab().toImage();
        c->endCompare();
        for (int y = 14; y < 26; ++y)
            for (int x = 20; x < 40; ++x) {
                const QPoint at = (c->fromDoc({x + .5, y + .5}) * now.devicePixelRatio()).toPoint();
                const int light = was.pixelColor(at).lightness();
                QVERIFY2(light < 5 || light > 250, qPrintable(QString::number(light)));
                QCOMPARE(now.pixelColor(at).lightness() > 127, light > 127);
            }
    }

    // Déplacer un calque d'un plan de travail le montre coupé par son plan pendant le glisser, comme une fois lâché (PhotoCraft #13078)
    void artboardDragClips()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 200, true);
        Session* s = c->session();
        QVERIFY(s->makeArtboard(QRect(20, 20, 150, 150), QStringLiteral("Plan")) >= 0);
        s->addLayer(); // dans le plan, qui est actif
        s->doc().activeLayer()->pixels.fillRect({60, 60, 60, 60}, {200, 20, 20, 255});
        s->commit(QStringLiteral("Carré"));
        QVERIFY(img::artboardOf(s->doc(), s->doc().active()) >= 0);
        c->fitOnScreen();
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = false;
        const auto send = [c](QEvent::Type type, QPointF doc, Qt::MouseButtons held) {
            const QPointF p = c->fromDoc(doc);
            QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, held, {});
            QApplication::sendEvent(c, &e);
        };
        const auto red = [c](QPointF doc) {
            const QImage im = c->grab().toImage();
            const QColor k = im.pixelColor((c->fromDoc(doc) * im.devicePixelRatio()).toPoint());
            return k.red() > 150 && k.green() < 80;
        };
        const img::Rect box = img::contentBounds(*s->doc().activeLayer()), board = s->doc().layer(std::max(0, img::artboardOf(s->doc(), s->doc().active()))).artboard.value_or(img::Artboard{}).rect;
        QCOMPARE(box.w, 60);
        const double y = box.y + 30, x = box.x + 30, edge = board.right();
        QVERIFY(red({x, y}));
        send(QEvent::MouseButtonPress, {x, y}, Qt::LeftButton);
        for (const double k : {.3, .6, 1.}) send(QEvent::MouseMove, {x + (edge - x) * k, y}, Qt::LeftButton); // la moitié dépasse
        QVERIFY(red({edge - 15, y}));
        QVERIFY(!red({edge + 15, y})); // hors du plan
        send(QEvent::MouseButtonRelease, {edge, y}, {});
        QVERIFY(red({edge - 15, y}));
        QVERIFY(!red({edge + 15, y}));
    }

    // Sans document, les sous-menus Repères et Magnétisme sont grisés en entier ; avec un document ils s'ouvrent (PhotoCraft #31241)
    void guidesMenuNeedsDocument()
    {
        MainWindow w;
        QVERIFY(shown(w));
        const auto submenu = [&](const char* child) -> QAction* {
            for (QObject* o : w.command(QLatin1String(child))->associatedObjects())
                if (auto* m = qobject_cast<QMenu*>(o)) return m->menuAction();
            return nullptr;
        };
        QAction *guides = submenu("view.lockGuides"), *snap = submenu("view.snapTo.grid");
        QVERIFY(guides && snap);
        QVERIFY(!guides->isEnabled());
        QVERIFY(!snap->isEnabled());
        w.newDocument(48, 32, true);
        QVERIFY(guides->isEnabled());
        QVERIFY(snap->isEnabled());
        QAction* lock = w.command(QStringLiteral("view.lockGuides"));
        const bool before = lock->isChecked();
        lock->trigger();
        QCOMPARE(lock->isChecked(), !before);
        lock->trigger();
    }

    // Taille de grille personnalisée : hors de 1 à 50, la valeur la plus proche et l'alerte ; la boîte reste ouverte (PhotoCraft #12502)
    void warpGridRangeAlert()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        Session* s = c->session();
        s->addLayer();
        s->fill({10, 120, 200, 255}, {}, QStringLiteral("Remplir"));
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        QVERIFY(w.tools().transform.warp);
        auto* grid = w.findChild<QComboBox*>(QStringLiteral("warpGrid"));
        QVERIFY(grid);
        QStringList told;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QLatin1String("warpCustomGridDialog"));
            const QScopeGuard closes([dlg] { dlg->accept(); });
            struct Row { const char* field; const char* typed; int kept; };
            for (const Row& row : {Row{"warpGridColumns", "0", 1}, {"warpGridRows", "99", 50}}) {
                auto* f = dlg->findChild<QSpinBox*>(QLatin1String(row.field));
                auto* line = f->findChild<QLineEdit*>();
                line->clear();
                QTest::keyClicks(line, QLatin1String(row.typed)); // le champ laisse taper la valeur entière
                f->interpretText();
                QMessageBox* alert = nullptr;
                QTRY_VERIFY((alert = dlg->findChild<QMessageBox*>(QStringLiteral("emptiedFieldAlert"))));
                told << alert->text();
                alert->accept();
                QTRY_VERIFY(!dlg->findChild<QMessageBox*>(QStringLiteral("emptiedFieldAlert")));
                QCOMPARE(f->value(), row.kept);
                QVERIFY(dlg->isVisible());
            }
        });
        emit grid->activated(grid->findData(-1));
        QCOMPARE(told.size(), 2);
        for (const QString& t : told) QVERIFY2(t.contains(QStringLiteral("1 et 50")), qPrintable(t));
        QCOMPARE(w.tools().transform.warp->mesh->us.size(), size_t(2));
        QCOMPARE(w.tools().transform.warp->mesh->vs.size(), size_t(51));
        c->cancelTransform();
    }

    // Barre d'un calque détouré : après Supprimer l'arrière-plan, à la place de celle du masque ; couleur dessous en une étape,
    // Pinceau noir ou blanc, réglages, menu ; elle reste pendant ses propres retouches et finit avec un autre calque (PhotoCraft #19674)
    void cutoutTaskBar()
    {
        QSettings().remove(QStringLiteral("taskBar"));
        MainWindow w;
        w.resize(1400, 900);
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(200, 150, true);
        Session* s = c->session();
        img::Document& d = s->doc();
        s->addLayer();
        d.activeLayer()->pixels.fillRect({50, 40, 80, 70}, {220, 30, 20, 255});
        s->commit(QStringLiteral("Pinceau"));
        w.command(QStringLiteral("layer.removeBackground"))->trigger();
        const int cut = d.active();
        QVERIFY(d.layer(cut).mask);
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("cutout"));
        const auto button = [&](const char* name) { return w.taskBar()->findChild<QToolButton*>(QLatin1String(name)); };
        const int step = s->history().index();
        button("cutoutTaskBarAdd")->click();
        QCOMPARE(w.tools().tool, Tool::Brush);
        QCOMPARE(w.tools().foreground, QColor(Qt::white));
        button("cutoutTaskBarSubtract")->click();
        QCOMPARE(w.tools().foreground, QColor(Qt::black));
        QCOMPARE(w.tools().background, QColor(Qt::white));
        QCOMPARE(s->history().index(), step);
        // Réglages : curseurs, affichage du masque, Sélectionner et masquer
        QMenu* settings = button("cutoutTaskBarSettings")->menu();
        emit settings->aboutToShow();
        QStringList views;
        for (QAction* a : settings->actions())
            if (a->isCheckable()) views << a->text() + (a->isChecked() ? QStringLiteral("*") : QString());
        QCOMPARE(views, QStringList({QStringLiteral("Afficher l'incrustation"), QStringLiteral("Noir et blanc"), QStringLiteral("Sur les calques*")}));
        QCOMPARE(settings->actions().last(), w.command(QStringLiteral("select.selectAndMask")));
        for (QAction* a : settings->actions())
            if (a->text() == QStringLiteral("Noir et blanc")) a->trigger();
        QCOMPARE(s->maskView(), 1);
        s->setMaskView(0);
        QCOMPARE(s->history().index(), step);
        // Ses retouches du masque la gardent ; Inverser vise le masque même quand les pixels sont la cible
        const auto more = [&](const QString& text) -> QAction* {
            auto* menu = w.taskBar()->findChild<QMenu*>(QStringLiteral("cutoutTaskBarMenu"));
            emit menu->aboutToShow();
            for (QAction* a : menu->actions())
                if (a->text() == text) return a;
            return nullptr;
        };
        s->setMaskProperties(.5f, 0, true);
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("cutout"));
        QVERIFY(more(QStringLiteral("Désactiver le masque")));
        more(QStringLiteral("Désactiver le masque"))->trigger();
        QVERIFY(!d.layer(cut).mask->enabled);
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("cutout"));
        QVERIFY(more(QStringLiteral("Activer le masque")));
        more(QStringLiteral("Activer le masque"))->trigger();
        s->setEditingMask(false);
        const auto before = d.layer(cut).pixelAt(90, 75);
        const int held = d.layer(cut).mask->value(10, 10);
        more(QStringLiteral("Inverser le masque"))->trigger();
        QCOMPARE(int(d.layer(cut).mask->value(10, 10)), 255 - held);
        QCOMPARE(d.layer(cut).pixelAt(90, 75), before);
        QVERIFY(!s->editingMask());
        // Le fond : Annuler ne laisse rien ; OK pose un calque dessous, en une étape, et la barre s'en va avec le calque
        const int layers = d.layerCount(), at = s->history().index();
        for (const bool ok : {false, true}) {
            QTRY_COMPARE(w.taskBarKind(), QStringLiteral("cutout"));
            bool opened = false;
            QTimer::singleShot(200, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                opened = true;
                ok ? dlg->accept() : dlg->reject();
            });
            button("cutoutTaskBarFill")->click();
            QTRY_VERIFY(opened);
            QTRY_COMPARE(s->history().index(), at + ok);
            QCOMPARE(d.layerCount(), layers + ok);
        }
        QCOMPARE(d.active(), cut);
        QVERIFY(d.layer(cut).fill && d.layer(cut).fill->kind == img::FillContent::Kind::Solid);
        QCOMPARE(QString::fromStdString(d.layer(cut).name), QStringLiteral("Arrière-plan 1"));
        QVERIFY(d.layer(cut + 1).mask);
        QTRY_VERIFY(w.taskBarKind() != QStringLiteral("cutout"));
        s->setActiveLayer(cut + 1); // revenir au calque ne la rouvre pas
        s->setEditingMask(true);
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("mask"));
        s->setUnsaved(false);
    }
};
static const UiTestsIn<UiTest418ObjetsB> registered;
#include "test_418_objetsb.moc"

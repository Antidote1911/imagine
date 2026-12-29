#include "common.h"
#include "cli/namedparams.h"
#include "cli/player.h"
#include "icons.h"
#include "paintcursors.h"

// Règles reprises de PhotoCraft : tolérance de Convertir en forme dans une action, fichiers déposés sur les onglets
class UiTest432ObjetsB : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.resize(1200, 900);
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }

    // Un disque : son contour a d'autant moins de points que la tolérance est grande
    static Session* disc(MainWindow& w)
    {
        Session* s = w.newDocument(200, 200, true)->session();
        s->doc().setSelection(img::Mask::ellipse(200, 200, 20, 20, 180, 180, true));
        emit s->selectionChanged();
        s->commit(QStringLiteral("Disque"));
        return s;
    }

    static size_t knots(const Session* s)
    {
        size_t n = 0;
        if (const img::Layer* l = s->doc().activeLayer(); l && l->vmask)
            for (const img::Subpath& p : l->vmask->path.subpaths) n += p.knots.size();
        return n;
    }

    static size_t expected(const Session* s, double tolerance)
    {
        size_t n = 0;
        for (const img::Subpath& p : img::traceSelection(s->doc().selection(), tolerance).subpaths) n += p.knots.size();
        return n;
    }

    // Compte les boîtes qui s'ouvrent, et les ferme
    struct Boxes : QObject {
        int seen = 0;
        Boxes() { qApp->installEventFilter(this); }
        bool eventFilter(QObject* o, QEvent* e) override
        {
            if (auto* d = qobject_cast<QDialog*>(o); d && e->type() == QEvent::Show) {
                ++seen;
                QTimer::singleShot(0, d, &QDialog::reject);
            }
            return false;
        }
    };

private slots:
    // La tolérance choisie s'enregistre avec l'étape et sert à la lecture, sans boîte ; une étape sans valeur garde 2 px. La
    // dernière valeur de l'utilisateur ne compte pas et ne bouge pas (PhotoCraft #214)
    void shapeToleranceInActions()
    {
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = disc(w);
        const size_t fine = expected(s, 0.5), usual = expected(s, 2), coarse = expected(s, 10);
        QVERIFY(fine > usual && usual > coarse);
        ActionsPanel* panel = w.actionsPanel();
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Forme"}}}});
        panel->select({0, 0, -1});
        QAction* convert = w.command(QStringLiteral("select.convertToShape"));
        QTRY_VERIFY(convert->isEnabled());
        const auto choose = [&](double value) {
            QTimer watch;
            double first = -1;
            QObject::connect(&watch, &QTimer::timeout, &watch, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                auto* field = d ? d->findChild<QDoubleSpinBox*>(QStringLiteral("pathTolerance")) : nullptr;
                if (!field) return;
                first = field->value();
                field->setValue(value);
                d->accept();
            });
            watch.start(20);
            if (!QTest::qWaitFor([&] { return convert->isEnabled(); })) qWarning("commande grisée");
            convert->trigger();
            return first;
        };
        panel->startRecording();
        QCOMPARE(choose(0.5), 2.0);
        panel->stop();
        QCOMPARE(knots(s), fine);
        const std::vector<img::ActionStep> steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(steps.size(), size_t(1));
        QCOMPARE(QString::fromStdString(steps[0].command), QStringLiteral("select.convertToShape"));
        QCOMPARE(steps[0].values, std::vector<std::string>{"s:0.5"});
        s->undo();
        QCOMPARE(choose(10), 0.5); // la dernière valeur de l'utilisateur, autre que celle de l'étape
        QCOMPARE(knots(s), coarse);
        s->undo();
        Boxes boxes;
        QTRY_VERIFY(convert->isEnabled());
        QVERIFY(panel->playSteps(steps));
        QCOMPARE(knots(s), fine);
        s->undo();
        img::ActionStep old = steps[0]; // enregistrée avant la boîte
        QTRY_VERIFY(convert->isEnabled());
        old.values.clear();
        old.details.clear();
        old.hasDialog = false;
        QVERIFY(panel->playSteps({old}));
        QCOMPARE(knots(s), usual);
        s->undo();
        QTRY_VERIFY(convert->isEnabled());
        old.values = {"s:400"}; // hors de la plage
        old.hasDialog = true;
        QVERIFY(panel->playSteps({old}));
        QCOMPARE(knots(s), coarse);
        s->undo();
        QCOMPARE(boxes.seen, 0);
        qApp->removeEventFilter(&boxes);
        QCOMPARE(choose(2), 10.0); // la lecture ne l'a pas changée
        w.dropDocuments();
    }

    // imagine-cli et le pilotage externe : la commande se joue sans boîte, avec tolerance, simplifyTolerance à défaut, ou 2 px
    void shapeToleranceFromOutside()
    {
        MainWindow w;
        QVERIFY(shown(w));
        const auto params = [](const char* json) { return *img::json::parse(json); };
        const QString id = QStringLiteral("select.convertToShape");
        const auto played = [&](cli::Player& player, const img::ActionStep& step) -> size_t {
            const cli::Outcome o = player.play(step);
            const Session* s = player.window().currentSession();
            if (!o.ok) qWarning() << o.why;
            return o.ok ? knots(s) : 0;
        };
        const auto check = [&](cli::Player& player) {
            Session* s = disc(player.window());
            const size_t fine = expected(s, 0.5), usual = expected(s, 2), coarse = expected(s, 10);
            Boxes boxes;
            for (const auto& [json, wanted] : {std::pair{"null", usual}, {"{}", usual}, {R"({"tolerance":0.5})", fine}, {R"({"simplifyTolerance":10})", coarse},
                                               {R"({"tolerance":0.5,"simplifyTolerance":10})", fine}, {R"({"tolerance":99})", coarse}, {R"(["s:0.5"])", fine}}) {
                QTRY_VERIFY(player.window().command(id)->isEnabled());
                QCOMPARE(played(player, cli::stepFor(id, params(json), player.place())), wanted);
                s->undo();
            }
            QCOMPARE(boxes.seen, 0);
        };
        QVERIFY_THROWS_EXCEPTION(cli::Error, cli::stepFor(id, params(R"({"tolerence":1})")));
        QVERIFY_THROWS_EXCEPTION(cli::Error, cli::stepFor(id, params(R"({"tolerance":"2"})")));
        {
            cli::Player live(w); // piloté : la fenêtre de l'utilisateur
            live.allow = [](const img::ActionStep&) { return QString(); };
            check(live);
        }
        cli::Player own; // imagine-cli : sa propre fenêtre
        check(own);
        w.dropDocuments();
    }

    // Des fichiers glissés sur les onglets : un trait montre la place, où ils s'ouvrent à la suite, dans l'ordre de leurs noms
    // (PhotoCraft #739)
    void filesDropOnTabs()
    {
        MainWindow w;
        QVERIFY(shown(w));
        QTemporaryDir dir;
        QList<QUrl> urls;
        for (const char* name : {"b10.png", "b2.png"}) {
            QImage image(20, 20, QImage::Format_RGB32);
            image.fill(Qt::red);
            QVERIFY(image.save(dir.filePath(QLatin1String(name))));
            urls << QUrl::fromLocalFile(dir.filePath(QLatin1String(name)));
        }
        std::vector<QWidget*> views;
        for (int i = 0; i < 3; ++i) views.push_back(w.newDocument(60, 60, true));
        DocumentArea* area = w.documentArea();
        QTabBar* bar = area->tabs()->tabBar();
        QTRY_VERIFY(bar->isVisible() && bar->tabRect(1).width() > 10);
        const auto over = [&](int tab, bool after) { // le début ou la fin d'un onglet
            const QRect r = bar->tabRect(tab);
            return bar->mapTo(&w, QPoint(after ? r.right() - 3 : r.left() + 3, r.center().y()));
        };
        QMimeData mime;
        mime.setUrls(urls);
        const auto enter = [&](QPoint p) { // Qt ne suit un glisser qu'après son entrée
            QDragEnterEvent e(p, Qt::CopyAction, &mime, Qt::LeftButton, {});
            QApplication::sendEvent(&w, &e);
        };
        const auto hover = [&](QPoint p) {
            enter(p);
            QDragMoveEvent move(p, Qt::CopyAction, &mime, Qt::LeftButton, {});
            QApplication::sendEvent(&w, &move);
            const auto* mark = area->findChild<QWidget*>(QStringLiteral("tabDropMark"));
            return mark && mark->isVisible() ? std::optional(mark->mapTo(&w, QPoint())) : std::nullopt;
        };
        const auto drop = [&](QPoint p) {
            enter(p);
            QDropEvent e(QPointF(p), Qt::CopyAction, &mime, Qt::LeftButton, {});
            QApplication::sendEvent(&w, &e);
        };
        const auto name = [&](int i) { return QFileInfo(w.canvasAt(i)->session()->path()).fileName(); };
        const auto mark = hover(over(0, true));
        QVERIFY(mark && std::abs(mark->x() - bar->mapTo(&w, bar->tabRect(0).topRight()).x()) <= 3);
        QVERIFY(!hover(views.back()->mapTo(&w, views.back()->rect().center()))); // sur l'image : le fichier s'y placera
        QVERIFY(hover(over(1, false)));
        QDragLeaveEvent leave;
        QApplication::sendEvent(&w, &leave);
        QVERIFY(!area->findChild<QWidget*>(QStringLiteral("tabDropMark"))->isVisible());
        drop(over(1, false));
        QCOMPARE(area->count(), 5);
        QCOMPARE(area->documentAt(0), views[0]);
        QCOMPARE(name(1), QStringLiteral("b2.png"));
        QCOMPARE(name(2), QStringLiteral("b10.png"));
        QCOMPARE(area->documentAt(3), views[1]);
        QCOMPARE(w.currentCanvas(), w.canvasAt(2)); // le dernier ouvert
        // Déjà ouverts : rien ne bouge
        drop(over(4, true));
        QCOMPARE(area->count(), 5);
        QCOMPARE(name(1), QStringLiteral("b2.png"));
        // Dans une mosaïque : le cadre visé
        QVERIFY(QFile::copy(dir.filePath(QStringLiteral("b2.png")), dir.filePath(QStringLiteral("c.png"))));
        mime.setUrls({QUrl::fromLocalFile(dir.filePath(QStringLiteral("c.png")))});
        area->arrange(DocumentArea::Layout::TwoUpVertical);
        QTRY_COMPARE(area->frameCount(), 2);
        const std::vector<DocumentArea::Foot> feet = area->feet();
        QTabWidget* other = nullptr;
        for (const auto& f : feet)
            for (QWidget* p = f.view; p && !other; p = p->parentWidget())
                if (auto* t = qobject_cast<QTabWidget*>(p); t && t->indexOf(w.currentCanvas()) < 0) other = t;
        QVERIFY(other);
        QTRY_VERIFY(other->tabBar()->tabRect(0).width() > 10);
        const QRect first = other->tabBar()->tabRect(0);
        drop(other->tabBar()->mapTo(&w, QPoint(first.left() + 3, first.center().y())));
        QCOMPARE(area->count(), 6);
        QCOMPARE(QFileInfo(w.currentSession()->path()).fileName(), QStringLiteral("c.png"));
        QCOMPARE(other->indexOf(w.currentCanvas()), 0);
        w.dropDocuments();
    }

    // Écran à 125 et 200 % : quand un pixel de l'image tombe sur un pixel de l'écran, aucun n'est mêlé à son voisin ; le cran
    // réduit est celui de l'écran (PhotoCraft #1978, #8321). QT_SCALE_FACTOR se lit au départ : un programme par densité
    void sharpOnScaledDisplays()
    {
        const QByteArray mark = "IMAGINE_SCALE_PROBE";
        if (!qEnvironmentVariableIsSet(mark)) {
            for (const char* scale : {"1.25", "2"}) {
                QProcess child;
                QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
                env.insert(QString::fromLatin1(mark), QStringLiteral("1"));
                env.insert(QStringLiteral("QT_SCALE_FACTOR"), QString::fromLatin1(scale));
                child.setProcessEnvironment(env);
                child.setProcessChannelMode(QProcess::MergedChannels);
                child.start(QCoreApplication::applicationFilePath(), {QStringLiteral("sharpOnScaledDisplays")});
                QVERIFY(child.waitForFinished(60000));
                QVERIFY2(child.exitCode() == 0, child.readAll().constData());
            }
            return;
        }
        MainWindow w;
        QVERIFY(shown(w));
        // À gauche un damier d'un pixel, à droite un damier de deux pixels, uni au cran de moitié
        QImage image(400, 400, QImage::Format_RGB32);
        for (int y = 0; y < 400; ++y)
            for (int x = 0; x < 400; ++x) image.setPixel(x, y, (x < 200 ? x + y : x / 2 + y / 2) % 2 ? 0xffffffff : 0xff000000);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("damier.png"));
        QVERIFY(image.save(path));
        QVERIFY(w.openFile(path));
        CanvasWidget* c = w.currentCanvas();
        const double dpr = c->devicePixelRatioF();
        QVERIFY(dpr > 1);
        const auto mixed = [&](double zoom, QRectF part) { // la part des pixels de l'écran qui ne sont ni noirs ni blancs
            c->zoomTo(zoom / dpr, c->fromDoc({200, 200}));
            const QImage shot = c->grab().toImage();
            const QRect r = QRectF(c->fromDoc(part.topLeft()) * dpr, c->fromDoc(part.bottomRight()) * dpr).toRect().intersected(shot.rect());
            int n = 0;
            for (int y = r.top(); y <= r.bottom(); ++y)
                for (int x = r.left(); x <= r.right(); ++x) {
                    const int v = qRed(shot.pixel(x, y));
                    n += v > 2 && v < 253;
                }
            if (const QString to = qEnvironmentVariable("IMAGINE_SCALE_SHOTS"); !to.isEmpty())
                shot.copy(r).save(QStringLiteral("%1/%2-%3.png").arg(to).arg(dpr).arg(zoom));
            qInfo("densite %g zoom %g : %d %% de pixels meles", dpr, zoom, int(std::lround(100. * n / std::max(1, r.width() * r.height()))));
            return double(n) / std::max(1, r.width() * r.height());
        };
        const double one = mixed(1, {120, 160, 60, 60}), two = mixed(2, {120, 160, 60, 60}), half = mixed(0.5, {220, 160, 60, 60});
        QCOMPARE(one, 0.);
        QCOMPARE(two, 0.);
        QCOMPARE(half, 0.);
    }

    // Un panneau que l'on fait défiler continue quand un réglage arrive sous le pointeur ; la molette règle celui sur lequel son
    // mouvement a commencé (PhotoCraft #11353)
    void wheelScrollsPastFields()
    {
        MainWindow w; // le filtre de l'application
        QScrollArea area;
        auto* inside = new QWidget;
        auto* column = new QVBoxLayout(inside);
        auto* blank = new QLabel(QStringLiteral("Titre"));
        auto* spin = new QSpinBox;
        auto* list = new QComboBox;
        auto* slider = new QSlider(Qt::Horizontal);
        list->addItems({QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")});
        list->setCurrentIndex(1);
        spin->setValue(20);
        slider->setValue(20);
        for (QWidget* one : {static_cast<QWidget*>(blank), static_cast<QWidget*>(spin), static_cast<QWidget*>(list), static_cast<QWidget*>(slider)}) column->addWidget(one);
        column->setContentsMargins(20, 200, 20, 200);
        inside->setFixedSize(200, 2000);
        area.setWidget(inside);
        area.resize(240, 300);
        area.show();
        QVERIFY(QTest::qWaitForWindowExposed(&area));
        // Le pointeur ne bouge pas : c'est le panneau qui défile sous lui
        const QPoint point(60, 100);
        const auto wheel = [&] { QTest::wheelEvent(area.windowHandle(), QPointF(point), QPoint(0, -120)); };
        QScrollBar* bar = area.verticalScrollBar();
        const auto under = [&](QWidget* one) { // place ce réglage sous le pointeur
            bar->setValue(one->mapTo(inside, one->rect().center()).y() - point.y());
            return area.childAt(point) == one || one->isAncestorOf(area.childAt(point));
        };
        const auto place = [&] { return bar->value(); };
        QVERIFY(under(blank));
        int before = place();
        wheel();
        QVERIFY(place() > before);
        for (QWidget* field : {static_cast<QWidget*>(spin), static_cast<QWidget*>(list), static_cast<QWidget*>(slider)}) {
            QVERIFY(under(field));
            before = place();
            wheel();
            QVERIFY2(place() > before, qPrintable(QStringLiteral("%1 %2 %3 %4 %5").arg(QLatin1String(field->metaObject()->className())).arg(before).arg(place()).arg(spin->value()).arg(slider->value())));
        }
        QCOMPARE(spin->value(), 20);
        QCOMPARE(list->currentIndex(), 1);
        QCOMPARE(slider->value(), 20);
        QTest::qWait(350); // un autre mouvement, commencé sur le champ
        QVERIFY(under(spin));
        before = place();
        wheel();
        QCOMPARE(spin->value(), 19);
        QCOMPARE(place(), before);
        QTest::qWait(350);
        QVERIFY(under(list));
        before = place();
        wheel();
        QCOMPARE(list->currentIndex(), 2);
        QCOMPARE(place(), before);
    }

    // La molette au-dessus des styles de la Déformation ne remplace pas une déformation faite à la main (PhotoCraft #15011)
    void warpStyleIgnoresWheel()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.resize(1900, 900);
        CanvasWidget* c = w.newDocument(200, 200, true);
        c->session()->addLayer();
        c->session()->doc().activeLayer()->pixels.fillRect({50, 50, 80, 80}, {200, 40, 40, 255});
        c->session()->commit(QStringLiteral("Carré"));
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        QTRY_VERIFY(c->isTransforming() && w.tools().transform.warp);
        auto* styles = w.findChild<OptionsBar*>()->findChild<QComboBox*>(QStringLiteral("warpStyle"));
        QTRY_VERIFY(styles && styles->isVisible());
        const int before = styles->currentIndex();
        QWheelEvent e(QPointF(5, 5), styles->mapToGlobal(QPointF(5, 5)), {}, QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(styles, &e);
        QCOMPARE(styles->currentIndex(), before);
        styles->setCurrentIndex(before + 2); // la liste change toujours autrement
        QVERIFY(styles->currentIndex() != before);
        c->cancelTransform();
    }

    // Un double-clic dans le panneau Calques, boîte de transformation ouverte : elle s'applique, puis le style s'ouvre (PhotoCraft #4821)
    void styleAppliesOpenTransform()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(200, 200, true);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({50, 50, 40, 40}, {200, 40, 40, 255});
        s->commit(QStringLiteral("Carré"));
        QVERIFY(c->beginTransform());
        w.tools().transform.x += 30;
        bool opened = false, transforming = true;
        QTimer closer;
        connect(&closer, &QTimer::timeout, &w, [&] {
            if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                opened = true;
                transforming = c->isTransforming();
                d->reject();
            }
        });
        closer.start(20);
        emit w.findChild<LayersPanel*>()->editStyle(s->doc().active(), -1);
        closer.stop();
        QVERIFY(opened && !transforming);
        QCOMPARE(img::contentBounds(*s->doc().activeLayer()).x, 80);
    }

    // Le bouton « Ajouter un masque » ne reste pas sans effet sur un calque masqué : il ajoute un masque vectoriel, du tracé choisi
    // s'il y en a un, Alt le cache ; le bouton du panneau Tracés le donne aussi (PhotoCraft #2075, #4728)
    void maskButtonAddsVectorMask()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(200, 200, true);
        Session* s = c->session();
        s->addLayer();
        const auto layer = [&] { return s->doc().activeLayer(); };
        const auto button = [&](const QString& tip) -> QToolButton* {
            for (QToolButton* b : w.findChild<LayersPanel*>()->findChildren<QToolButton*>())
                if (b->toolTip() == tip) return b;
            return nullptr;
        };
        const QString first = QStringLiteral("Ajouter un masque de fusion"), second = QStringLiteral("Ajouter un masque vectoriel");
        QVERIFY(button(first));
        button(first)->click();
        QVERIFY(layer()->mask && !layer()->vmask);
        QTRY_VERIFY(button(second) && button(second)->isEnabled());
        button(second)->click();
        QVERIFY(layer()->mask && layer()->vmask && !layer()->vmask->inverted && layer()->vmask->path.subpaths.empty());
        QTRY_VERIFY(!button(second)->isEnabled());
        s->undo();
        QTRY_VERIFY(button(second) && button(second)->isEnabled());
        QTest::keyPress(button(second), Qt::Key_Alt);
        QTest::mouseClick(button(second), Qt::LeftButton, Qt::AltModifier);
        QTest::keyRelease(button(second), Qt::Key_Alt);
        QVERIFY(layer()->vmask && layer()->vmask->inverted);
        s->undo();
        // Avec un tracé choisi
        s->newPath(QStringLiteral("T"));
        s->doc().paths.back().path.subpaths.push_back({true, {img::Knot::corner(40, 30), img::Knot::corner(100, 30), img::Knot::corner(100, 70)}});
        s->commit(QStringLiteral("Tracé"));
        QTRY_VERIFY(button(second) && button(second)->isEnabled());
        button(second)->click();
        QVERIFY(layer()->vmask && layer()->vmask->path.subpaths.size() == 1 && s->editingVectorMask());
        s->undo();
        QVERIFY(!layer()->vmask);
        auto* paths = w.panel(QStringLiteral("paths"))->findChild<QToolButton*>(QStringLiteral("pathMask"));
        QTRY_VERIFY(paths->isEnabled());
        paths->click();
        QVERIFY(layer()->vmask && layer()->vmask->path.subpaths.size() == 1);
        QTRY_VERIFY(!paths->isEnabled());
    }

    // Règle : Alt sur une extrémité montre la marque d'angle du rapporteur, pas ailleurs (PhotoCraft #12037)
    void rulerShowsAngleMark()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        c->fitToWindow();
        w.setTool(Tool::Ruler);
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        QTest::mousePress(c, Qt::LeftButton, {}, at(60, 60));
        QTest::mouseMove(c, at(200, 140));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(200, 140));
        QVERIFY(c->ruler());
        const auto hover = [&](QPoint p, Qt::KeyboardModifiers mods) {
            QTest::keyPress(w.windowHandle(), Qt::Key_F24, mods); // Qt retient les touches tenues
            QMouseEvent move(QEvent::MouseMove, QPointF(p), c->mapToGlobal(QPointF(p)), Qt::NoButton, Qt::NoButton, mods);
            QApplication::sendEvent(c, &move);
            return c->cursor();
        };
        const double ratio = c->devicePixelRatioF();
        const QCursor plain = paintcursors::arrowWithIcon(QStringLiteral("ruler"), ratio), angle = paintcursors::arrowWithIcon(QStringLiteral("angle"), ratio);
        QVERIFY(plain != angle);
        QVERIFY(hover(at(200, 140), {}) == plain);
        QVERIFY(hover(at(200, 140), Qt::AltModifier) == angle);
        QVERIFY(hover(at(60, 60), Qt::AltModifier) == angle);
        QVERIFY(hover(at(250, 30), Qt::AltModifier) == plain);
        QVERIFY(hover(at(200, 140), {}) == plain);
    }

    // Définir une forme personnalisée montre la forme que l'on nomme (PhotoCraft #16186)
    void defineShapeShowsIt()
    {
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(200, 200, true)->session();
        s->newPath(QStringLiteral("T"));
        s->doc().paths.back().path.subpaths.push_back({true, {img::Knot::corner(20, 20), img::Knot::corner(180, 20), img::Knot::corner(180, 180)}});
        s->commit(QStringLiteral("Tracé"));
        bool seen = false, inked = false;
        QTimer watch;
        connect(&watch, &QTimer::timeout, &w, [&] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!d) return;
            if (const auto* preview = d->findChild<QLabel*>(QStringLiteral("shapePreview"))) {
                seen = true;
                const QImage image = preview->pixmap().toImage();
                inked = image.pixelColor(image.width() * 3 / 4, image.height() / 4) != image.pixelColor(image.width() / 8, image.height() * 7 / 8);
            }
            d->reject();
        });
        watch.start(20);
        QAction* define = w.command(QStringLiteral("edit.defineCustomShape"));
        QTRY_VERIFY(define->isEnabled());
        define->trigger();
        QVERIFY(seen && inked);
    }

    // Premier lancement : l'outil Déplacement ; ensuite, celui de la fois d'avant (PhotoCraft #5355)
    void firstLaunchPicksMove()
    {
        QSettings().remove(QStringLiteral("tools"));
        {
            MainWindow w;
            w.firstTool();
            QCOMPARE(w.tools().tool, Tool::Move);
        }
        QSettings().setValue(QStringLiteral("tools/tool"), int(Tool::Pencil));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("tools")); });
        MainWindow w;
        w.setTool(Tool::Pencil);
        w.firstTool();
        QCOMPARE(w.tools().tool, Tool::Pencil);
    }

    // Le Lasso polygonal et le Cadre ont leur icône ; le Finder n'est nommé que là où il existe (PhotoCraft #8584, #2914, #11401)
    void ownIconsAndFileManager()
    {
        const auto drawn = [](const char* name) {
            const QImage image = icons::get(QString::fromLatin1(name)).pixmap(24, 24).toImage();
            for (int y = 0; y < image.height(); ++y)
                for (int x = 0; x < image.width(); ++x)
                    if (qAlpha(image.pixel(x, y)) > 128) return true;
            return false;
        };
        for (const auto& [tool, other] : {std::pair{Tool::PolygonLasso, Tool::Polygon}, {Tool::PolygonLasso, Tool::Lasso}, {Tool::Frame, Tool::Artboard}}) {
            QVERIFY(QByteArray(toolInfo(tool).icon) != QByteArray(toolInfo(other).icon));
            QVERIFY(drawn(toolInfo(tool).icon));
        }
#ifndef Q_OS_MACOS
        MainWindow w;
        QCOMPARE(w.command(QStringLiteral("layer.smartObjects.revealInFinder"))->text(), QStringLiteral("Afficher dans le gestionnaire de fichiers"));
#endif
    }

    // Aligner des calques sans rien de commun : une alerte, que « Ne plus afficher » réduit à la barre d'état (PhotoCraft #14200)
    void autoAlignAlertCanStayQuiet()
    {
        const QString key = QStringLiteral("dialogs/autoAlignNoMatchSkip");
        QSettings().remove(key);
        const auto clean = qScopeGuard([&] { QSettings().remove(key); });
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(300, 300, true)->session();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 300, 300}, {200, 40, 40, 255});
        const int second = s->doc().addLayer("Uni");
        s->doc().layer(second).pixels.fillRect({0, 0, 300, 300}, {40, 40, 200, 255});
        for (int i = 0; i < s->doc().layerCount(); ++i) s->doc().layer(i).background = false, s->doc().setLayerSelected(i, true);
        emit s->layersChanged();
        QTRY_VERIFY(w.command(QStringLiteral("edit.autoAlignLayers"))->isEnabled());
        int alerts = 0;
        QTimer closer;
        connect(&closer, &QTimer::timeout, &w, [&] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!d) return;
            if (auto* box = qobject_cast<QMessageBox*>(d)) {
                ++alerts;
                if (box->checkBox()) box->checkBox()->setChecked(true);
            }
            d->accept();
        });
        closer.start(20);
        w.command(QStringLiteral("edit.autoAlignLayers"))->trigger();
        QCOMPARE(alerts, 1);
        QVERIFY(QSettings().value(key).toBool());
        w.command(QStringLiteral("edit.autoAlignLayers"))->trigger();
        closer.stop();
        QCOMPARE(alerts, 1);
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("détails communs")));
    }
};

static const UiTestsIn<UiTest432ObjetsB> registered;
#include "test_432_objetsb.moc"

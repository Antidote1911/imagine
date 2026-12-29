#include "common.h"

#include "textstylespanel.h"

class UiTest412ObjetsA : public UiTests {
    Q_OBJECT
    static CanvasWidget* open(MainWindow& w, int width = 400, int height = 300)
    {
        w.resize(1800, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true);
        if (!QTest::qWaitFor([&] { return c->width() > 100; })) return nullptr;
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        c->setFocus();
        return c;
    }
    static void mouse(CanvasWidget* c, QEvent::Type type, QPointF doc, Qt::KeyboardModifiers mods = {})
    {
        const QPointF p = c->fromDoc(doc);
        const bool move = type == QEvent::MouseMove;
        QMouseEvent e(type, p, c->mapToGlobal(p), move ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
        QApplication::sendEvent(c, &e);
    }
    static void drag(CanvasWidget* c, QPointF a, QPointF b, Qt::KeyboardModifiers mods = {})
    {
        mouse(c, QEvent::MouseButtonPress, a, mods);
        mouse(c, QEvent::MouseMove, (a + b) / 2, mods);
        mouse(c, QEvent::MouseMove, b, mods);
        mouse(c, QEvent::MouseButtonRelease, b, mods);
    }
    static QString label(Session* s) { return QString::fromStdString(s->history().label(s->history().index())); }
    static void select(Session* s, QRect r)
    {
        s->combineSelection(img::Mask::rect(s->doc().width(), s->doc().height(), {r.x(), r.y(), r.width(), r.height()}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
    }
    static QRect bounds(Session* s)
    {
        const img::Rect b = s->doc().selection().bounds();
        return QRect(b.x, b.y, b.w, b.h);
    }
    static img::TextContent content(const std::string& text, double x = 40, double y = 100, float size = 40)
    {
        img::TextContent t;
        t.text = text;
        t.size = size;
        t.m = {1, 0, 0, 1, x, y};
        return t;
    }
    static int addText(Session* s, const img::TextContent& t)
    {
        const int i = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        return i;
    }
    // Ce que dit la boîte de message modale que ferait ouvrir act, refermée ; vide si aucune
    static QString said(const std::function<void()>& act)
    {
        QString text;
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, &timer, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                text += box->text();
                box->accept();
            }
        });
        timer.start(10);
        act();
        QTest::qWait(50);
        return text;
    }
    static void fill(QLineEdit* field, const QString& text)
    {
        field->setFocus();
        field->selectAll();
        if (text.isEmpty()) QTest::keyClick(field, Qt::Key_Delete);
        else QTest::keyClicks(field, text);
        QTest::keyClick(field, Qt::Key_Return);
    }

private slots:
    // La Plume reprend le bout le plus proche de tous les sous-tracés, pas le premier à portée (PhotoCraft #9396)
    void penNearestEnd412()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        img::Path p;
        for (const double y : {100., 106.}) {
            img::Subpath sub;
            for (const double x : {50., 150.}) sub.knots.push_back({{x, y}, {x, y}, {x, y}});
            p.subpaths.push_back(sub);
        }
        s->workPathFromPath(p, QStringLiteral("Tracé"));
        w.setTool(Tool::Pen);
        drag(c, {150, 104}, {150, 104}); // à portée des deux bouts, plus près du second
        drag(c, {220, 160}, {220, 160});
        QCOMPARE(s->pathAt(s->editedPath())->subpaths.size(), size_t(2));
        QCOMPARE(s->pathAt(s->editedPath())->subpaths[0].knots.size(), size_t(2));
        QCOMPARE(s->pathAt(s->editedPath())->subpaths[1].knots.size(), size_t(3));
    }

    // Conversion de point sur un segment : il se déplace seul, avec tout le tracé quand tous les points sont choisis, et Alt prend
    // son sous-tracé, qu'un glisser copie (PhotoCraft #12741, #12742)
    void convertPointSegments412()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        img::Path p;
        for (const double x : {50., 200.}) {
            img::Subpath sub;
            sub.closed = true;
            for (const QPointF q : {QPointF(x, 50), QPointF(x + 100, 50), QPointF(x + 100, 150), QPointF(x, 150)}) sub.knots.push_back(img::Knot::corner(q.x(), q.y()));
            p.subpaths.push_back(sub);
        }
        s->workPathFromPath(p, QStringLiteral("Tracé"));
        const auto path = [s] { return *s->pathAt(s->editedPath()); };
        const auto near = [](img::PathPoint a, double x, double y) { return std::abs(a.x - x) < 0.6 && std::abs(a.y - y) < 0.6; };
        w.setTool(Tool::ConvertPoint);
        drag(c, {100, 150}, {100, 190});
        QCOMPARE(label(s), QStringLiteral("Faire glisser le segment"));
        QVERIFY(near(path().subpaths[0].knots[2].anchor, 150, 190) && near(path().subpaths[0].knots[3].anchor, 50, 190));
        QVERIFY(near(path().subpaths[0].knots[0].anchor, 50, 50) && path().subpaths[1] == p.subpaths[1]);
        s->undo();
        const int states = s->history().index();
        drag(c, {100, 150}, {100, 150}, Qt::AltModifier); // un clic choisit le sous-tracé, sans rien changer
        QCOMPARE(s->history().index(), states);
        QVERIFY(path() == p);
        mouse(c, QEvent::MouseButtonPress, {100, 150}, Qt::AltModifier); // ramenée à son départ : pas de copie
        for (const double y : {190., 150.}) mouse(c, QEvent::MouseMove, {100, y}, Qt::AltModifier);
        mouse(c, QEvent::MouseButtonRelease, {100, 150}, Qt::AltModifier);
        QCOMPARE(s->history().index(), states);
        QVERIFY(path() == p);
        drag(c, {100, 150}, {100, 190}, Qt::AltModifier);
        QCOMPARE(label(s), QStringLiteral("Faire glisser le tracé"));
        QCOMPARE(path().subpaths.size(), size_t(3));
        QVERIFY(path().subpaths[0] == p.subpaths[0] && near(path().subpaths[2].knots[0].anchor, 50, 90));
        s->undo();
        drag(c, {10, 10}, {390, 290}, Qt::ControlModifier); // tous les points, comme avec la Sélection directe
        drag(c, {100, 150}, {100, 190});
        QCOMPARE(label(s), QStringLiteral("Faire glisser le tracé"));
        QCOMPARE(path().subpaths.size(), size_t(2));
        QVERIFY(near(path().subpaths[0].knots[0].anchor, 50, 90) && near(path().subpaths[1].knots[0].anchor, 200, 90));
    }

    // Le mode Masque attend la fin d'une transformation (PhotoCraft #17799), et l'outil Tranche montre sa lame, sauf tranches
    // verrouillées ou avec Précis (PhotoCraft #26608)
    void quickMaskWaitsTransform412()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        s->addLayer();
        select(s, QRect(20, 20, 60, 50));
        s->fill({10, 20, 30, 255}, {}, QStringLiteral("Remplir"));
        QAction* quick = w.command(QStringLiteral("select.editInQuickMaskMode"));
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(c->isTransforming());
        quick->trigger();
        QVERIFY(c->isTransforming());
        QVERIFY(!s->inQuickMask());
        QVERIFY(!quick->isChecked());
        c->cancelTransform();
        quick->trigger();
        QVERIFY(s->inQuickMask());
        quick->trigger();
        w.setTool(Tool::Slice);
        const auto hover = [c] {
            const QPointF p = c->fromDoc({200, 150});
            QEnterEvent in(p, p, c->mapToGlobal(p));
            QApplication::sendEvent(c, &in);
            QMouseEvent move(QEvent::MouseMove, p, c->mapToGlobal(p), Qt::NoButton, Qt::NoButton, {});
            QApplication::sendEvent(c, &move);
            return c->cursor();
        };
        const QCursor blade = paintcursors::iconAt(QStringLiteral("slice-knife"), {3, 21}, c->devicePixelRatioF());
        QVERIFY(hover() == blade);
        s->setSlicesLocked(true);
        QCOMPARE(hover().shape(), Qt::ArrowCursor);
    }

    // Un texte de point dans un document Multicouche s'imprime dans les encres visées et devient la sélection, en un état ; la
    // sélection d'avant borne l'encre (PhotoCraft #17919)
    void multichannelType412()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.command(QStringLiteral("image.mode.multichannel"))->trigger();
        QVERIFY(s->allInks());
        select(s, QRect(0, 0, 60, 300));
        const auto inked = [s](size_t k) {
            const img::Rect b = {0, 0, s->doc().width(), s->doc().height()};
            int left = 0, right = 0;
            for (int y = 0; y < b.h; y += 2)
                for (int x = 0; x < b.w; x += 2)
                    if (s->doc().channels[k].plane.value(x, y) == 255) (x < 60 ? left : right)++;
            return std::pair(left, right);
        };
        const auto before = std::pair(inked(0), inked(1));
        const int states = s->history().index(), layers = s->doc().layerCount();
        w.setTool(Tool::Type);
        w.tools().text.size = 80;
        drag(c, {20, 150}, {20, 150});
        QVERIFY(c->isEditingText());
        QTest::keyClicks(c, QStringLiteral("HHH"));
        c->commitText();
        QCOMPARE(s->history().index(), states + 1);
        QCOMPARE(label(s), QStringLiteral("Calque de texte"));
        QCOMPARE(s->doc().layerCount(), layers);
        for (const size_t k : {size_t(0), size_t(1)}) {
            const auto was = k ? before.second : before.first, now = inked(k);
            QVERIFY(now.first != was.first);
            QCOMPARE(now.second, was.second);
        }
        QVERIFY(bounds(s).right() > 70); // les lettres entières
    }

    // Transformation manuelle : un côté se tire de 1 à 12 pixels hors de sa ligne, une poignée à 11, la rotation commence à 13 ; le
    // bord avance de la course du pointeur, sans sauter à lui (PhotoCraft #28326, #28327)
    void transformZones412()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 600, 500);
        QVERIFY(c);
        if (std::abs(c->devicePixelRatioF() - 1) > 1e-3) QSKIP("mesuré à l'échelle d'écran 100 %");
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({200, 200, 200, 150}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Carré"));
        w.command(QStringLiteral("view.snap"))->trigger();
        const auto after = [&](QPointF from, QPointF by) {
            w.command(QStringLiteral("edit.freeTransform"))->trigger();
            drag(c, from, from + by);
            const TransformState t = w.tools().transform;
            c->cancelTransform();
            return t;
        };
        const auto box = [](const TransformState& t) { return QPolygonF({t.map(t.box.topLeft()), t.map(t.box.topRight()), t.map(t.box.bottomRight()), t.map(t.box.bottomLeft())}).boundingRect(); };
        const auto near = [](QRectF a, QRectF b) { return QLineF(a.topLeft(), b.topLeft()).length() < 1 && QLineF(a.bottomRight(), b.bottomRight()).length() < 1; };
        for (const QPointF from : {QPointF(412, 300), QPointF(401, 300), QPointF(390, 275)}) { // hors du côté droit, et dedans près de sa poignée
            const TransformState t = after(from, {30, 0});
            QCOMPARE(t.angle, 0.);
            QVERIFY(near(box(t), QRectF(200, 188.75, 230, 172.5))); // la hauteur suit, autour du milieu (PhotoCraft #1873)
        }
        QVERIFY(after({413.5, 300}, {0, 60}).angle != 0);
        const TransformState moved = after({385, 300}, {30, 0});
        QVERIFY(near(box(moved), QRectF(230, 200, 200, 150)));
    }

    // Échantillonnage : un point part de la table de montage et se pose où le bouton se relâche ; Échap l'abandonne ou le rend à sa
    // place (PhotoCraft #11729)
    void samplerFromOutside412()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.setTool(Tool::ColorSampler);
        drag(c, {-30, 50}, {60, 70});
        QCOMPARE(s->samplers(), (std::vector<QPoint>{{60, 70}}));
        drag(c, {-30, 50}, {-20, 60}); // relâché dehors : rien
        QCOMPARE(s->samplers().size(), size_t(1));
        mouse(c, QEvent::MouseButtonPress, {60, 70});
        mouse(c, QEvent::MouseMove, {120, 90});
        QVERIFY(s->samplers() != (std::vector<QPoint>{{60, 70}}));
        QTest::keyClick(c, Qt::Key_Escape);
        QCOMPARE(s->samplers(), (std::vector<QPoint>{{60, 70}}));
        mouse(c, QEvent::MouseButtonRelease, {120, 90});
        QCOMPARE(s->samplers(), (std::vector<QPoint>{{60, 70}}));
        mouse(c, QEvent::MouseButtonPress, {200, 200});
        mouse(c, QEvent::MouseMove, {220, 210});
        QCOMPARE(s->samplers().size(), size_t(2));
        QTest::keyClick(c, Qt::Key_Escape);
        mouse(c, QEvent::MouseButtonRelease, {220, 210});
        QCOMPARE(s->samplers(), (std::vector<QPoint>{{60, 70}}));
    }

    // Recadrage : une proportion choisie sur le cadre intact d'une sélection vaut pour toute l'image, au centre (PhotoCraft #11011) ;
    // « Redresser » se lit à côté de son icône (#10888) ; l'unité de la résolution convertit sa valeur
    void cropRatioOnSelection412()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        select(c->session(), {30, 40, 100, 50});
        w.setTool(Tool::Crop);
        QCOMPARE(c->cropFrame().width(), 100.);
        w.tools().crop.ratio = CropSettings::Sides;
        w.tools().crop.sideWidth = w.tools().crop.sideHeight = 1;
        c->refitCrop();
        const img::CropFrame f = c->cropFrame();
        QCOMPARE(f.width(), 300.);
        QCOMPARE(f.height(), 300.);
        QCOMPARE(f.x0, 50.);
        QCOMPARE(f.y0, 0.);
        bool named = false;
        for (auto* b : w.findChildren<QToolButton*>()) named = named || (b->isVisible() && b->text() == QStringLiteral("Redresser") && b->toolButtonStyle() == Qt::ToolButtonTextBesideIcon);
        QVERIFY(named);
        CropSettings size{.ratio = CropSettings::Size};
        size.resolution = 254;
        size.setPerCentimeter(true);
        QCOMPARE(size.resolution, 100.);
        QCOMPARE(size.fieldPpi(), 254.);
        size.clear();
        QVERIFY(!size.perCentimeter);
    }

    // Lassos : ce qui dépasse de l'image se combine dans les quatre modes ; le Lasso n'ajoute rien dehors ; pas avec un contour
    // progressif (PhotoCraft #18117, #34074)
    void lassoOutside412()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const auto polygon = [&](QRect r, Qt::KeyboardModifiers mods = {}) {
            const QPointF at[5] = {r.topLeft(), {double(r.right() + 1), double(r.top())}, {double(r.right() + 1), double(r.bottom() + 1)}, {double(r.left()), double(r.bottom() + 1)}, r.topLeft()};
            for (int k = 0; k < 5; ++k) drag(c, at[k], at[k], k == 0 ? mods : Qt::KeyboardModifiers());
        };
        const auto moved = [&](QPointF a, QPointF b) { // ce que montre la sélection déplacée, remise ensuite
            drag(c, a, b);
            const QRect r = bounds(s);
            s->undo();
            return r;
        };
        w.setTool(Tool::PolygonLasso);
        // Ajouter
        select(s, {40, 50, 40, 100});
        polygon({-60, 50, 110, 100}, Qt::ShiftModifier);
        QCOMPARE(bounds(s), QRect(0, 50, 80, 100));
        QCOMPARE(moved({40, 100}, {140, 100}), QRect(40, 50, 140, 100));
        // Soustraire, dedans comme dehors
        polygon({-60, 40, 180, 40}, Qt::AltModifier);
        QCOMPARE(bounds(s), QRect(0, 80, 80, 70));
        QCOMPARE(moved({40, 100}, {140, 100}), QRect(40, 80, 140, 70));
        // Croiser
        polygon({-20, 40, 60, 120}, Qt::ShiftModifier | Qt::AltModifier);
        QCOMPARE(bounds(s), QRect(0, 80, 40, 70));
        QCOMPARE(moved({20, 100}, {120, 100}), QRect(80, 80, 60, 70));
        // Un contour progressif garde la règle d'avant
        w.tools().selectionSettings().feather = 4;
        s->deselect();
        polygon({-60, 50, 140, 100});
        const int right = bounds(s).right();
        drag(c, {40, 100}, {140, 100});
        QVERIFY(bounds(s).left() >= 95 && bounds(s).right() == right + 100);
        w.tools().selectionSettings().feather = 0;
        // Le Lasso : rien de nouveau dehors
        s->deselect();
        w.setTool(Tool::Lasso);
        const auto lasso = [&](QRect r, Qt::KeyboardModifiers mods = {}) {
            mouse(c, QEvent::MouseButtonPress, r.topLeft(), mods);
            for (const QPointF p : {QPointF(r.right() + 1, r.top()), QPointF(r.right() + 1, r.bottom() + 1), QPointF(r.left(), r.bottom() + 1)}) mouse(c, QEvent::MouseMove, p, mods);
            mouse(c, QEvent::MouseButtonRelease, QPointF(r.left(), r.bottom() + 1), mods);
        };
        lasso({-60, 60, 130, 90});
        QCOMPARE(bounds(s), QRect(0, 60, 70, 90));
        QCOMPARE(moved({40, 100}, {140, 100}).left(), 100);
    }

    // Recadrage de perspective : L et H avec leur unité, Résolution, bornes, saisies illisibles, Effacer, Image de premier plan
    // (PhotoCraft #11977)
    void perspectiveFields412()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.setTool(Tool::PerspectiveCrop);
        auto* width = w.findChild<QLineEdit*>(QStringLiteral("perspectiveWidth"));
        auto* height = w.findChild<QLineEdit*>(QStringLiteral("perspectiveHeight"));
        auto* resolution = w.findChild<QLineEdit*>(QStringLiteral("perspectiveResolution"));
        auto* unit = w.findChild<QComboBox*>(QStringLiteral("perspectiveUnit"));
        QVERIFY(width && height && resolution && unit && resolution->isEnabled());
        QCOMPARE(said([&] { fill(resolution, QStringLiteral("100")); }), QString());
        QCOMPARE(said([&] { fill(width, QStringLiteral("2 in")); }), QString());
        QCOMPARE(said([&] { fill(height, QStringLiteral("80")); }), QString());
        drag(c, {40, 40}, {240, 200});
        QCOMPARE(c->perspectiveSize(), QSize(200, 80));
        // Trop grand, trop petit : le plus proche ; illisible : la valeur d'avant
        QVERIFY(!said([&] { fill(height, QStringLiteral("400000")); }).isEmpty());
        QCOMPARE(w.tools().perspective.height.value, 300000.);
        QVERIFY(!said([&] { fill(height, QStringLiteral("0")); }).isEmpty());
        QCOMPARE(w.tools().perspective.height.value, 1.);
        QVERIFY(!said([&] { fill(height, QStringLiteral("abc")); }).isEmpty());
        QCOMPARE(w.tools().perspective.height.value, 1.);
        QVERIFY(!said([&] { fill(resolution, QStringLiteral("40000")); }).isEmpty());
        QCOMPARE(w.tools().perspective.resolution, 29999.999);
        fill(height, QStringLiteral("80"));
        fill(resolution, QStringLiteral("254"));
        // L'unité convertit
        unit->setCurrentIndex(1);
        emit unit->activated(1);
        QCOMPARE(resolution->text(), QStringLiteral("100"));
        QCOMPARE(c->perspectiveSize(), QSize(508, 80));
        c->setFocus();
        QTest::keyClick(c, Qt::Key_Return);
        QCOMPARE(s->doc().width(), 508);
        QCOMPARE(s->doc().resolution, 254.);
        s->undo();
        // Effacer rend aussi les pixels par pouce ; Image de premier plan prend la taille et la résolution du document
        w.findChild<QPushButton*>(QStringLiteral("perspectiveClear"))->click();
        QVERIFY(width->text().isEmpty() && height->text().isEmpty() && resolution->text().isEmpty() && unit->currentIndex() == 0);
        w.findChild<QPushButton*>(QStringLiteral("perspectiveFront"))->click();
        QCOMPARE(w.tools().perspective.width.value, 400.);
        QCOMPARE(w.tools().perspective.resolution, s->doc().resolution);
    }

    // Césure : case en tête, longueur de mot, bornes avec alerte, aperçu pendant la saisie seulement (PhotoCraft #29152)
    void hyphenationBox412()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        img::TextContent t = content("incomprehensible characteristics representation", 20, 20, 20);
        t.box = true;
        t.boxW = 120;
        t.boxH = 250;
        t.language = "en-US";
        const int layer = addText(s, t);
        w.setTool(Tool::Type);
        auto* panel = w.paragraphPanel();
        QVERIFY(panel);
        const auto dialog = [&](const std::function<void(QDialog*)>& steps) {
            bool ran = false;
            QTimer::singleShot(0, this, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                steps(dlg);
                ran = true;
                if (dlg->isVisible()) dlg->reject();
            });
            panel->editHyphenation();
            return ran;
        };
        const auto number = [](QDialog* d, const char* name) { return d->findChild<QDoubleSpinBox*>(QLatin1String(name)); };
        const auto box = [](QDialog* d, const char* name) { return d->findChild<QCheckBox*>(QLatin1String(name)); };
        QVERIFY(dialog([&](QDialog* d) {
            QVERIFY(!box(d, "hyphenOn")->isChecked());
            QVERIFY(!number(d, "hyphenWordSize")->isEnabled());
            QVERIFY(!box(d, "hyphenPreview")->isEnabled());
            box(d, "hyphenOn")->setChecked(true);
            QVERIFY(number(d, "hyphenWordSize")->isEnabled());
            auto* size = number(d, "hyphenWordSize");
            const QString warned = said([&] {
                size->setFocus();
                size->selectAll();
                QTest::keyClicks(size, QStringLiteral("30"));
                QTest::keyClick(size, Qt::Key_Tab);
                size->interpretText();
            });
            QVERIFY(!warned.isEmpty());
            QCOMPARE(size->value(), 25.);
            size->setValue(6);
            d->accept();
        }));
        QVERIFY(s->doc().layer(layer).text->hyphenate);
        QCOMPARE(s->doc().layer(layer).text->hyphenation.wordSize, 7);
        // Pendant la saisie : l'aperçu ne touche pas au texte, Annuler le retire
        QVERIFY(c->editTextLayer(layer));
        QVERIFY(dialog([&](QDialog* d) {
            QVERIFY(box(d, "hyphenPreview")->isEnabled() && box(d, "hyphenPreview")->isChecked());
            box(d, "hyphenOn")->setChecked(false);
            QTest::qWait(50);
            QVERIFY(s->doc().layer(layer).text->hyphenate);
        }));
        QVERIFY(s->doc().layer(layer).text->hyphenate);
        QVERIFY(dialog([&](QDialog* d) {
            box(d, "hyphenOn")->setChecked(false);
            d->accept();
        }));
        QVERIFY(!s->doc().layer(layer).text->hyphenate);
    }

    // Ctrl + Maj + Q, X, Ctrl + Alt + Maj + X, A remettent approche, échelles et interligne ; au point d'insertion, pour la frappe qui
    // vient (PhotoCraft #28588)
    void textResetKeys412()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        img::TextContent t = content("abcd");
        t.tracking = 50;
        t.hscale = 80;
        t.vscale = 120;
        t.leading = 70;
        const int layer = addText(s, t);
        w.setTool(Tool::Type);
        QVERIFY(c->editTextLayer(layer));
        const auto text = [&] { return *s->doc().layer(layer).text; };
        constexpr auto two = Qt::ControlModifier | Qt::ShiftModifier, three = Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier;
        c->setTextSelection(0, 2);
        QTest::keyClick(c, Qt::Key_Q, two);
        QTest::keyClick(c, Qt::Key_X, two);
        QTest::keyClick(c, Qt::Key_X, three);
        QTest::keyClick(c, Qt::Key_A, three);
        QCOMPARE(c->editedText(), QStringLiteral("abcd"));
        const img::CharStyle a = text().styleAt(0), z = text().styleAt(3);
        QVERIFY(a.tracking == 0 && a.hscale == 100 && a.vscale == 100 && a.leading == 0);
        QVERIFY(z.tracking == 50 && z.hscale == 80 && z.vscale == 120 && z.leading == 70);
        c->setTextSelection(4, 4);
        QTest::keyClick(c, Qt::Key_Q, two);
        QTest::keyClick(c, Qt::Key_X, two);
        QCOMPARE(text().styleAt(3).tracking, 50);
        QTest::keyClicks(c, QStringLiteral("e"));
        QCOMPARE(c->editedText(), QStringLiteral("abcde"));
        QVERIFY(text().styleAt(4).tracking == 0 && text().styleAt(4).hscale == 100 && text().styleAt(4).vscale == 120);
        QVERIFY(!QApplication::activeModalWidget());
        const int states = s->history().count();
        c->commitText();
        QCOMPARE(s->history().count(), states + 1); // une seule étape pour toute la saisie
    }

    // Déformer le texte : une ligne de texte de point se courbe sur le cadre de ses polices, plusieurs lignes sur celui des lignes
    // (PhotoCraft #32423)
    void warpTextBox412()
    {
        img::TextContent t = content("Hxg", 0, 0);
        const auto frame = textFrame(t, true);
        QVERIFY(frame);
        t.warpStyle = static_cast<uint8_t>(img::WarpStyle::Arc);
        t.warpBend = 50;
        const auto info = layoutText(t);
        const auto one = textWarp(t, *info);
        QVERIFY(one);
        QVERIFY(std::abs(one->bounds[1] - frame->top()) < 0.01 && std::abs(one->bounds[3] - frame->bottom()) < 0.01);
        QVERIFY(std::abs(one->bounds[0] - frame->left()) < 0.01 && std::abs(one->bounds[2] - frame->right()) < 0.01);
        t.text = "Hxg\nHxg";
        const auto lines = layoutText(t);
        const auto two = textWarp(t, *lines);
        QVERIFY(two && std::abs(two->bounds[1] - lines->bounds.top()) < 0.01);
    }

    // Déformer le texte sur plusieurs calques : tous la prennent en une étape ; une position verrouillée la refuse avec une alerte
    // (PhotoCraft #32434)
    void warpTextLocked412()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const int a = addText(s, content("Un", 20, 60)), b = addText(s, content("Deux", 20, 160));
        s->setActiveLayer(a);
        s->toggleLayerSelected(b);
        QCOMPARE(s->selectedTextLayers().size(), size_t(2));
        QAction* warp = w.command(QStringLiteral("type.warpText"));
        const auto bend = [&] {
            QTimer::singleShot(0, this, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg || dlg->objectName() != QLatin1String("warpTextDialog")) return;
                auto* style = dlg->findChild<QComboBox*>(QStringLiteral("warpTextStyle"));
                style->setCurrentText(QStringLiteral("Drapeau"));
                QVERIFY(!style->itemIcon(style->currentIndex()).isNull()); // une icône par style (#3656)
                dlg->accept();
            });
            warp->trigger();
        };
        const int states = s->history().count();
        bend();
        QCOMPARE(int(s->doc().layer(a).text->warpStyle), int(img::WarpStyle::Flag));
        QCOMPARE(int(s->doc().layer(b).text->warpStyle), int(img::WarpStyle::Flag));
        QCOMPARE(s->history().count(), states + 1);
        s->undo();
        QVERIFY(!s->doc().layer(a).text->warped() && !s->doc().layer(b).text->warped());
        s->setLayerLocks(b, img::LockPosition);
        QVERIFY(warp->isEnabled());
        QCOMPARE(said([&] { warp->trigger(); }), QStringLiteral("Impossible de déformer le texte, car l'un des calques est verrouillé."));
        s->toggleLayerSelected(a);
        QCOMPARE(s->selectedTextLayers().size(), size_t(1));
        QCOMPARE(said([&] { warp->trigger(); }), QStringLiteral("Impossible de déformer le texte, car le calque est verrouillé."));
        QVERIFY(!s->doc().layer(b).text->warped());
    }

    // Glyphes : la police choisie va aux calques de texte en une étape, sinon à l'outil ; pendant la saisie elle reste au panneau, et
    // le glyphe inséré l'apporte (PhotoCraft #30288, #30291)
    void glyphsFont412()
    {
        const QString other = QStringLiteral("DejaVu Sans"), first = defaultFontFamily();
        if (!QFontDatabase::hasFamily(other) || other == first) QSKIP("Polices d'essai absentes");
        const auto keep = qScopeGuard([was = QSettings().value(QStringLiteral("glyphs/recent"))] { QSettings().setValue(QStringLiteral("glyphs/recent"), was); });
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.command(QStringLiteral("window.panel.glyphs"))->trigger();
        GlyphsPanel* panel = w.glyphsPanel();
        QVERIFY(panel && panel->isVisible());
        const auto pick = [&](const QString& family) {
            const int i = panel->family()->findText(family);
            QVERIFY(i >= 0);
            panel->family()->setCurrentIndex(i);
            emit panel->family()->activated(i);
        };
        w.setTool(Tool::Type);
        pick(other);
        QCOMPARE(QString::fromStdString(w.tools().text.family), other);
        pick(first);
        const int layer = addText(s, content("ab"));
        s->setActiveLayer(layer);
        const auto text = [&] { return *s->doc().layer(layer).text; };
        int states = s->history().count();
        pick(other);
        QCOMPARE(QString::fromStdString(text().family), other);
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(label(s), QStringLiteral("Définir le style de caractère"));
        QVERIFY(c->editTextLayer(layer));
        c->setTextSelection(2, 2);
        pick(first);
        QCOMPARE(QString::fromStdString(text().family), other);
        c->setTextSelection(1, 1); // le panneau garde le choix
        QCOMPARE(panel->family()->currentFont().family(), first);
        const QAbstractItemModel* model = panel->grid()->model();
        for (int i = 0; i < model->rowCount(); ++i)
            if (model->index(i, 0).data(Qt::UserRole) == QStringLiteral("z")) {
                emit panel->grid()->doubleClicked(model->index(i, 0));
                break;
            }
        QCOMPARE(c->editedText(), QStringLiteral("azb"));
        QCOMPARE(QString::fromStdString(text().styleAt(1).family), first);
        QCOMPARE(QString::fromStdString(text().styleAt(2).family), other);
        c->commitText();
        QCOMPARE(panel->family()->currentFont().family(), other); // la saisie finie, la police du calque
    }

    // Styles de caractères : Renommer change le nom dans sa ligne, Échap y renonce, un nom pris est refusé, sans étape ; grisé pour un
    // texte à plusieurs styles (PhotoCraft #27589)
    void renameStyleInRow412()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        for (const char* name : {"Fort", "Doux"}) s->editTextStyleList([&](img::Document& d) { return img::createTextStyle(d, false, name, std::nullopt); });
        w.command(QStringLiteral("window.panel.characterStyles"))->trigger();
        TextStylesPanel* panel = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (auto* p = qobject_cast<TextStylesPanel*>(x); p && p->list()->objectName() == QStringLiteral("characterStylesList")) panel = p;
        QVERIFY(panel);
        QListWidget* list = panel->list();
        QCOMPARE(list->count(), 3);
        const auto rename = [&]() -> QLineEdit* {
            QMenu menu;
            panel->fillMenu(menu);
            for (QAction* a : menu.actions())
                if (a->text() == QStringLiteral("Renommer le style") && a->isEnabled()) {
                    a->trigger();
                    return list->findChild<QLineEdit*>(QStringLiteral("styleRename"));
                }
            return nullptr;
        };
        const auto names = [&] {
            QStringList out;
            for (const img::TextStyle& t : s->doc().textStyles.character) out << QString::fromStdString(t.name);
            return out;
        };
        const int states = s->history().count();
        list->setCurrentRow(0);
        QVERIFY(!rename()); // Aucun
        list->setCurrentRow(2, QItemSelectionModel::ClearAndSelect);
        QLineEdit* field = rename();
        QVERIFY(field);
        QCOMPARE(field->text(), QStringLiteral("Doux"));
        QCOMPARE(field->selectedText(), QStringLiteral("Doux"));
        QTest::keyClicks(field, QStringLiteral("Autre"));
        QTest::keyClick(field, Qt::Key_Escape);
        QCOMPARE(names(), (QStringList{"Fort", "Doux"}));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        for (const auto& [typed, last] : {std::pair("Fort", "Doux"), std::pair(" ", "Doux"), std::pair("Leger", "Leger")}) {
            field = rename();
            QVERIFY(field);
            field->selectAll();
            QTest::keyClicks(field, QLatin1String(typed));
            QTest::keyClick(field, Qt::Key_Return);
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QCOMPARE(names(), (QStringList{"Fort", last}));
        }
        QCOMPARE(s->history().count(), states);
        img::TextContent t = content("abcd");
        t.restyle(0, 2, [](img::CharStyle& k) { k.charStyle = "Fort"; });
        addText(s, t);
        list->setCurrentRow(1, QItemSelectionModel::ClearAndSelect);
        QVERIFY(!rename());
    }

    // Nouveau style de paragraphe : tout le texte sélectionné, d'un même aspect, le prend ; un bout, non (PhotoCraft #31488)
    void newParagraphStyleApplies412()
    {
        for (const bool whole : {false, true}) {
            MainWindow w;
            CanvasWidget* c = open(w);
            QVERIFY(c);
            Session* s = c->session();
            const int layer = addText(s, content("abcd"));
            w.setTool(Tool::Type);
            w.command(QStringLiteral("window.panel.paragraphStyles"))->trigger();
            QVERIFY(c->editTextLayer(layer));
            c->setTextSelection(0, whole ? 4 : 2);
            QListWidget* list = nullptr;
            for (QWidget* x : QApplication::allWidgets())
                if (auto* p = qobject_cast<TextStylesPanel*>(x); p && p->list()->objectName() == QStringLiteral("paragraphStylesList")) list = p->list();
            QVERIFY(list);
            QToolButton* make = nullptr;
            for (QWidget* p = list->parentWidget(); p && !make; p = p->parentWidget()) make = p->findChild<QToolButton*>(QStringLiteral("styleNew"));
            QVERIFY(make);
            make->click();
            QCOMPARE(s->doc().textStyles.paragraph.size(), size_t(1));
            QCOMPARE(s->doc().layer(layer).text->paraAt(0).paraStyle, whole ? s->doc().textStyles.paragraph.front().name : std::string());
        }
    }

    // Un texte ouvert et laissé tel quel : validé sur place, une étape ; quitté pour un autre outil, calque ou document, aucune
    // (PhotoCraft #12050) ; un Masque de texte fait l'étape « Outil Masque de texte » (#13097)
    void unchangedTextEdit412()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const int layer = addText(s, content("abcd"));
        w.setTool(Tool::Type);
        int states = s->history().count();
        QVERIFY(c->editTextLayer(layer));
        w.setTool(Tool::Move);
        QVERIFY(!c->isEditingText());
        QCOMPARE(s->history().count(), states);
        w.setTool(Tool::Type);
        QVERIFY(c->editTextLayer(layer));
        emit s->aboutToPickLayer(s->doc().layer(0).uid);
        QVERIFY(!c->isEditingText());
        QCOMPARE(s->history().count(), states);
        QVERIFY(c->editTextLayer(layer));
        emit s->aboutToPickLayer(s->doc().layer(layer).uid); // son propre calque : validé sur place
        QCOMPARE(s->history().count(), ++states);
        QVERIFY(c->editTextLayer(layer));
        c->setTextSelection(4, 4);
        QTest::keyClicks(c, QStringLiteral("e"));
        w.setTool(Tool::Move);
        QCOMPARE(s->history().count(), ++states);
        QCOMPARE(s->doc().layer(layer).text->text, std::string("abcde"));
        w.setTool(Tool::HorizontalTypeMask);
        drag(c, {60, 200}, {60, 200});
        QTest::keyClicks(c, QStringLiteral("H"));
        c->commitText();
        QCOMPARE(label(s), QStringLiteral("Outil Masque de texte"));
    }
};

static const UiTestsIn<UiTest412ObjetsA> registered;
#include "test_412_objetsa.moc"

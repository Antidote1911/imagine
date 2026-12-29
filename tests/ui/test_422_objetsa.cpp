#include "common.h"

class UiTest422ObjetsA : public UiTests {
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
    static void addLayer(Session* s, const QString& name) { s->newLayer(name, 0, img::BlendMode::Normal, 100, false, {}); }

private slots:
    // Mode Nouvelle sélection : un clic dans la sélection la désélectionne en un état, un glisser déplace son contour ; Maj et
    // Alt gardent leur geste (PhotoCraft #11782, #12853, #18116)
    void clickInsideDeselects422()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        for (const Tool t : {Tool::RectMarquee, Tool::EllipseMarquee, Tool::Lasso, Tool::PolygonLasso, Tool::MagicWand}) {
            w.setTool(t);
            w.tools().selectionOp = img::Mask::Op::Replace;
            const QByteArray name = QByteArray::number(int(t));
            select(s, {60, 60, 120, 90});
            int before = s->history().index();
            drag(c, {100, 100}, {100, 100});
            QVERIFY2(!s->doc().hasSelection(), name);
            QCOMPARE(s->history().index(), before + 1);
            QCOMPARE(label(s), QStringLiteral("Désélectionner"));
            // Le glisser déplace le contour
            select(s, {60, 60, 120, 90});
            before = s->history().index();
            drag(c, {100, 100}, {137, 121});
            QVERIFY2(s->doc().hasSelection(), name);
            const img::Rect b = s->doc().selection().bounds();
            QVERIFY2(b.x == 97 && b.y == 81 && b.w == 120, name);
            QCOMPARE(s->history().index(), before + 1);
            // Revenu à son départ, il garde la sélection sans état
            select(s, {60, 60, 120, 90});
            before = s->history().index();
            mouse(c, QEvent::MouseButtonPress, {100, 100});
            mouse(c, QEvent::MouseMove, {150, 100});
            mouse(c, QEvent::MouseMove, {100, 100});
            mouse(c, QEvent::MouseButtonRelease, {100, 100});
            QVERIFY2(s->doc().hasSelection(), name);
            QCOMPARE(s->history().index(), before);
        }
        // Maj : le Lasso polygonal commence un contour et garde la sélection
        w.setTool(Tool::PolygonLasso);
        select(s, {60, 60, 120, 90});
        const int before = s->history().index();
        drag(c, {100, 100}, {100, 100}, Qt::ShiftModifier);
        QVERIFY(s->doc().hasSelection());
        QCOMPARE(s->history().index(), before);
        QTest::keyClick(c, Qt::Key_Escape);
    }

    // Repère en tirets : un pixel de l'écran sur deux, l'image dans les vides, du noir sur la table de montage (#18989)
    void dashedGuide422()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 200, 150);
        QVERIFY(c);
        Session* s = c->session();
        const QColor ink(188, 37, 77);
        ViewExtras e = c->extras();
        e.prefs.guideColor = ink;
        e.prefs.guideStyle = 1;
        c->setExtras(e);
        s->addGuide({false, 50, std::nullopt}, QStringLiteral("Nouveau repère"));
        s->addGuide({true, 60, std::nullopt}, QStringLiteral("Nouveau repère"));
        const auto row = [&](bool vertical, double from, double to) { // les couleurs le long du repère, en points du document
            const QImage shown = c->grab().toImage();
            const double ratio = shown.devicePixelRatio();
            const QPointF a = vertical ? c->fromDoc({60, from}) : c->fromDoc({from, 50}), b = vertical ? c->fromDoc({60, to}) : c->fromDoc({to, 50});
            QList<QColor> out;
            const int across = static_cast<int>(std::round(vertical ? a.x() : a.y()) * ratio);
            const int first = static_cast<int>((vertical ? a.y() : a.x()) * ratio), last = static_cast<int>((vertical ? b.y() : b.x()) * ratio);
            for (int k = first; k < last; ++k) out << (vertical ? shown.pixelColor(across, k) : shown.pixelColor(k, across));
            return out;
        };
        const auto alternates = [&](const QList<QColor>& line, QColor gap) {
            if (line.size() < 10) return false;
            for (int i = 0; i < line.size(); ++i) {
                const QColor want = (line[0] == ink) == (i % 2 == 0) ? ink : gap;
                if (line[i] != want) return false;
            }
            return true;
        };
        QVERIFY(alternates(row(false, 80, 180), Qt::white));
        QVERIFY(alternates(row(true, 60, 140), Qt::white));
        QVERIFY(alternates(row(false, 210, 260), Qt::black));
        QVERIFY(alternates(row(true, -40, -10), Qt::black));
        // Style Lignes : un trait plein
        e.prefs.guideStyle = 0;
        c->setExtras(e);
        for (const QColor& k : row(false, 80, 180)) QCOMPARE(k, ink);
        for (const QColor& k : row(false, 210, 260)) QCOMPARE(k, ink);
    }

    // Un cadre vide s'aimante par ses bords, pas par son centre ; avec Maj, le long de l'axe tenu seulement (#15155)
    void frameSnapsByEdges422()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({283, 187, 100, 40}, {0, 0, 255, 255});
        s->setActiveLayer(0);
        const int f = s->makeFrame(img::rectShape(20, 30, 60, 24), std::nullopt, QStringLiteral("Cadre 1"), -1);
        w.setTool(Tool::Frame);
        const auto at = [&] {
            const auto b = *s->doc().layer(f).vmask->path.controlBounds();
            return QPointF(b[0], b[1]);
        };
        const auto back = [&] {
            s->undo();
            QCOMPARE(at(), QPointF(20, 30));
        };
        // Le bord droit (80) près de 283 : il s'y pose ; en hauteur, rien n'est proche
        drag(c, {50, 42}, {50 + 201, 42 + 61});
        QCOMPARE(at(), QPointF(223, 91));
        back();
        // Le centre (50) près de 283 : il n'attire pas
        drag(c, {50, 42}, {50 + 231, 42 + 61});
        QCOMPARE(at(), QPointF(251, 91));
        back();
        // Maj, axe horizontal : le bas (54) à trois pixels de 187 ne l'attire pas hors de l'axe
        s->doc().layer(1).pixels.fillRect({0, 57, 10, 3}, {0, 0, 255, 255});
        drag(c, {50, 42}, {50 + 201, 42 + 3}, Qt::ShiftModifier);
        QCOMPARE(at(), QPointF(223, 30));
        back();
        // Maj en diagonale : aucun aimant
        drag(c, {50, 42}, {50 + 151, 42 + 151}, Qt::ShiftModifier);
        QCOMPARE(at(), QPointF(171, 181));
    }

    // Ajouter un point d'ancrage prend un segment à cinq pixels de l'écran, pas à six (#12732)
    void addAnchorReach422()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        QVERIFY(s->workPathFromPath(img::rectShape(100, 100, 100, 80), QStringLiteral("Plume")));
        w.setTool(Tool::AddAnchorPoint);
        const auto knots = [&] { return s->doc().paths.front().path.subpaths.front().knots.size(); };
        for (const double zoom : {1., 2.}) {
            if (zoom == 2) w.command(QStringLiteral("view.zoomIn"))->trigger();
            QCOMPARE(c->zoom(), zoom);
            drag(c, {140, 100 - 6 / zoom}, {140, 100 - 6 / zoom});
            QCOMPARE(knots(), size_t(4));
            drag(c, {140, 100 - 5 / zoom}, {140, 100 - 5 / zoom});
            QCOMPARE(knots(), size_t(5));
            s->undo();
            QCOMPARE(knots(), size_t(4));
        }
    }

    // Tracés vers Illustrator : les tracés enregistrés d'abord, le tracé de travail après eux (#13776)
    void illustratorPathOrder422()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        QVERIFY(s->workPathFromPath(img::rectShape(10, 10, 20, 20), QStringLiteral("Plume")));
        img::NamedPath saved;
        saved.name = "Tracé 1";
        saved.path = img::rectShape(200, 50, 30, 30);
        s->doc().paths.push_back(saved);
        QCOMPARE(w.illustratorPathChoices().mid(2), (QStringList{QStringLiteral("Tracé 1"), QStringLiteral("Tracé de travail")}));
        s->setActivePath(0);
        QCOMPARE(w.illustratorPathChoice(), 3);
        s->setActivePath(1);
        QCOMPARE(w.illustratorPathChoice(), 2);
        s->setActivePath(-1);
        QCOMPARE(w.illustratorPathChoice(), 1);
        QTemporaryDir dir;
        const auto written = [&](int choice) {
            QFile f(dir.filePath(QStringLiteral("%1.ai").arg(choice)));
            if (!w.exportPathsToIllustrator(choice, f.fileName()) || !f.open(QIODevice::ReadOnly)) return QByteArray();
            return f.readAll();
        };
        QVERIFY(written(2).contains("200.0000 250.0000 m") && !written(2).contains("10.0000 290.0000 m"));
        QVERIFY(written(3).contains("10.0000 290.0000 m") && !written(3).contains("200.0000 250.0000 m"));
    }

    // Maj-clic de l'outil Texte : au-dessus du plus haut des calques choisis à la racine (#17916)
    void shiftClickAboveTopmost422()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        for (const char* n : {"A", "B", "C", "D"}) addLayer(s, QString::fromLatin1(n));
        const auto find = [&](const std::string& n) {
            for (int i = 0; i < s->doc().layerCount(); ++i)
                if (s->doc().layer(i).name == n) return i;
            return -1;
        };
        w.setTool(Tool::Type);
        const auto below = [&](Qt::KeyboardModifiers mods) { // le calque sous le nouveau texte
            drag(c, {250, 200}, {250, 200}, mods);
            const std::string name = c->isEditingText() ? s->doc().layer(s->doc().active() - 1).name : std::string();
            c->cancelText();
            return name;
        };
        for (const bool topActive : {false, true}) {
            s->setLayerSelection({find("A"), find("C")}, find(topActive ? "C" : "A"));
            QCOMPARE(below(Qt::ShiftModifier), std::string("C"));
            s->setLayerSelection({find("A"), find("C")}, find(topActive ? "C" : "A"));
            QCOMPARE(below({}), std::string(topActive ? "C" : "A"));
        }
        s->setLayerSelection({}, find("A"));
        QCOMPARE(below(Qt::ShiftModifier), std::string("A"));
        // Une sélection de part et d'autre d'un groupe : le calque actif reste l'ancre
        s->setLayerSelection({}, find("A"));
        s->groupSelected(QStringLiteral("G"));
        s->setLayerSelection({find("A"), find("C")}, find("A"));
        QCOMPARE(below(Qt::ShiftModifier), std::string("A"));
    }

    // Texte › Orientation : la coche suit le plus haut des textes choisis, et la commande les tourne tous (#32349)
    void orientationOfTopmost422()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const int low = addText(s, content("Bas", 40, 80));
        img::TextContent t = content("Haut", 200, 80);
        t.vertical = true;
        const int high = addText(s, t);
        addLayer(s, QStringLiteral("Pixels"));
        const int pixels = s->doc().active();
        QAction *h = w.command(QStringLiteral("type.orientation.horizontal")), *v = w.command(QStringLiteral("type.orientation.vertical"));
        const std::vector<std::pair<std::vector<int>, int>> choices{{{low, high}, high}, {{low, high}, low}, {{high, pixels}, pixels}, {{low, high, pixels}, pixels}};
        for (const auto& [chosen, active] : choices) {
            s->setLayerSelection(chosen, active);
            QApplication::processEvents();
            QVERIFY(h->isEnabled() && v->isEnabled());
            QVERIFY(v->isChecked() && !h->isChecked());
        }
        s->setLayerSelection({}, pixels);
        QApplication::processEvents();
        QVERIFY(!h->isEnabled() && !v->isEnabled() && !v->isChecked());
        // Tous les textes choisis, en un état
        s->setLayerSelection({low, high, pixels}, pixels);
        QApplication::processEvents();
        const int before = s->history().index();
        h->trigger();
        QVERIFY(!s->doc().layer(low).text->vertical && !s->doc().layer(high).text->vertical);
        QCOMPARE(s->history().index(), before + 1);
        // Le bouton de la barre d'options, sans que le calque actif soit un texte
        w.setTool(Tool::Type);
        QApplication::processEvents();
        QToolButton* button = nullptr;
        for (QToolButton* b : w.findChildren<QToolButton*>(QStringLiteral("textOrientation")))
            if (b->isVisible()) button = b;
        QVERIFY(button && button->isEnabled());
        button->click();
        QVERIFY(s->doc().layer(low).text->vertical && s->doc().layer(high).text->vertical);
        // Un seul verrouillé les refuse tous
        s->doc().layer(low).locks = img::LockAll;
        h->trigger();
        QVERIFY(s->doc().layer(low).text->vertical && s->doc().layer(high).text->vertical);
    }

    // Convertir en texte de paragraphe ou de point : grisé pendant la saisie, pas les autres (#18339)
    void convertGreyedWhileTyping422()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        for (const bool box : {false, true}) {
            img::TextContent t = content("Bonjour", 60, 80);
            if (box) {
                t.box = true;
                t.boxW = 200;
                t.boxH = 80;
            }
            const int i = addText(s, t);
            w.setTool(Tool::Type);
            const QString id = box ? QStringLiteral("type.convertToPointText") : QStringLiteral("type.convertToParagraphText");
            QApplication::processEvents();
            QVERIFY(w.command(id)->isEnabled());
            c->editTextLayer(i);
            QVERIFY(c->isEditingText());
            QApplication::processEvents();
            for (const char* off : {"type.convertToParagraphText", "type.convertToPointText", "type.convertTextShape"})
                QVERIFY2(!w.command(QLatin1String(off))->isEnabled(), off);
            for (const char* on : {"type.createWorkPath", "type.convertToShape", "type.rasterizeTypeLayer", "type.warpText", "type.togglePointParagraph"})
                QVERIFY2(w.command(QLatin1String(on))->isEnabled(), on);
            c->cancelText();
            QApplication::processEvents();
            QVERIFY(w.command(id)->isEnabled());
        }
    }

    // Pipette, Ctrl+Alt : le conseil du panneau Informations parle de la copie (#17729)
    void eyedropperMoveCopyHint422()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        w.setTool(Tool::Eyedropper);
        const auto hint = [&](Qt::KeyboardModifiers mods) {
            mouse(c, QEvent::MouseMove, {100, 100}, mods);
            return c->infoHint();
        };
        QVERIFY(hint(Qt::ControlModifier | Qt::AltModifier).contains(QStringLiteral("une copie de la sélection")));
        QVERIFY(hint(Qt::ControlModifier | Qt::ShiftModifier).contains(QStringLiteral("par pas de 45°")));
        QVERIFY(!hint(Qt::ControlModifier).contains(QStringLiteral("copie")));
        QVERIFY(!hint(Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier).contains(QStringLiteral("copie")));
        w.setTool(Tool::Gradient);
        QVERIFY(!hint(Qt::ControlModifier | Qt::AltModifier).contains(QStringLiteral("copie")));
    }
};

static const UiTestsIn<UiTest422ObjetsA> registered;
#include "test_422_objetsa.moc"

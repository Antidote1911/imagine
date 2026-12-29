#include "common.h"

// Règles reprises de PhotoCraft : l'en-tête du panneau Calques et l'historique pendant une transformation, Contours du calque,
// alerte d'une saisie illisible, repères d'après une forme, image prise par un cadre tracé, taille d'une forme en cours de tracé
class UiTest429ObjetsB : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.resize(1200, 900);
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }

    static QPoint at(CanvasWidget* c, QPointF doc) { return c->viewRotation().map(c->fromDoc(doc)).toPoint(); }

    static void slide(QWidget* w, QPointF p, Qt::KeyboardModifiers mods = {})
    {
        QMouseEvent e(QEvent::MouseMove, p, w->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, mods);
        QApplication::sendEvent(w, &e);
    }

    static void move(CanvasWidget* c, QPointF doc, Qt::KeyboardModifiers mods = {}) { slide(c, at(c, doc), mods); }

    static void drag(CanvasWidget* c, std::initializer_list<QPointF> way, Qt::KeyboardModifiers mods = {})
    {
        QTest::mousePress(c, Qt::LeftButton, mods, at(c, *way.begin()));
        for (const QPointF& p : way) move(c, p, mods);
        QTest::mouseRelease(c, Qt::LeftButton, mods, at(c, *(way.end() - 1)));
    }

    static QString label(Session* s) { return QString::fromStdString(s->history().label(s->history().index())); }

    static int named(Session* s, const char* name)
    {
        for (int i = 0; i < s->doc().layerCount(); ++i)
            if (s->doc().layer(i).name == name) return i;
        return -1;
    }

    static bool on(MainWindow& w, const char* name) { return w.findChild<LayersPanel*>()->findChild<QWidget*>(QLatin1String(name))->isEnabled(); }

    // Un calque « Bleu » de 60 × 40 en (100, 80), actif
    static CanvasWidget* blue(MainWindow& w)
    {
        CanvasWidget* c = w.newDocument(400, 300, true);
        c->fitToWindow();
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->name = "Bleu";
        s->doc().activeLayer()->pixels.fillRect({100, 80, 60, 40}, {0, 0, 255, 255});
        s->commit(QStringLiteral("Bleu"));
        return c;
    }

private slots:
    // Transformation d'un calque de pixels : l'en-tête reste, puis le filtre et les verrous s'effacent quand la boîte change
    // (PhotoCraft #17889, #20038)
    void transformHoldsPartOfTheLayersHeader()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = blue(w);
        Session* s = c->session();
        QVERIFY(on(w, "layerFilterRow") && on(w, "newLayerButton"));
        w.findChild<LayersPanel*>()->findChild<QListWidget*>()->setFocus(); // la boîte lui reprend le clavier
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(c->isTransforming());
        QTest::qWait(20);
        QVERIFY(on(w, "newLayerButton")); // il applique la boîte, puis agit (PhotoCraft #5667)
        QVERIFY(on(w, "layerBlendMode") && on(w, "panelOpacity") && on(w, "fill") && on(w, "layerFilterRow"));
        drag(c, {{120, 90}, {150, 110}, {180, 130}});
        QVERIFY(c->isTransforming() && !w.tools().transform.isIdentity());
        QTRY_VERIFY(!on(w, "layerFilterRow"));
        QVERIFY(on(w, "layerBlendMode") && on(w, "panelOpacity") && on(w, "fill"));
        // Les lignes montrent le calque d'avant la boîte ; un appui sur la sienne n'y change rien
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        const int active = s->doc().active();
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualItemRect(list->item(0)).center());
        QVERIFY(!list->hasFocus()); // ni les flèches
        QCOMPARE(s->doc().active(), active);
        QVERIFY(c->isTransforming());
        QCOMPARE(img::contentBounds(s->restingDocument().layer(active)), (img::Rect{100, 80, 60, 40}));
        c->setFocus();
        QTest::keyClick(c, Qt::Key_Escape);
        QVERIFY(!c->isTransforming());
        QTRY_VERIFY(on(w, "layerFilterRow") && on(w, "newLayerButton"));
        QCOMPARE(list->focusPolicy(), Qt::StrongFocus);
        s->setUnsaved(false);
    }

    // Une forme dynamique efface tout l'en-tête dès l'ouverture ; un objet dynamique incorporé, rien ; un objet lié changé, le fond aussi
    void transformHeaderByLayerKind()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = blue(w);
        Session* s = c->session();
        w.setTool(Tool::Rectangle);
        drag(c, {{200, 100}, {240, 130}, {280, 160}});
        QVERIFY(s->doc().activeLayer()->shape);
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(c->isTransforming());
        for (const char* part : {"layerBlendMode", "panelOpacity", "fill", "layerFilterRow"}) QTRY_VERIFY(!on(w, part));
        c->setFocus();
        QTest::keyClick(c, Qt::Key_Escape);
        QTRY_VERIFY(on(w, "panelOpacity"));
        for (const bool linked : {false, true}) {
            s->setActiveLayer(named(s, "Bleu"));
            if (!s->doc().activeLayer()->smart) QVERIFY(s->editLayers([](img::Document& d) { return img::convertToSmartObject(d); }, QStringLiteral("Objet")));
            if (linked) {
                auto object = std::make_shared<img::SmartObject>(*s->doc().activeLayer()->smart);
                object->linkedPath = "/tmp/imagine-objet-lie.png";
                s->doc().activeLayer()->smart = object;
            }
            w.command(QStringLiteral("edit.freeTransform"))->trigger();
            QVERIFY(c->isTransforming());
            QVERIFY(on(w, "fill") && on(w, "layerFilterRow"));
            drag(c, {{120, 90}, {150, 110}, {180, 130}});
            QVERIFY(c->isTransforming() && !w.tools().transform.isIdentity());
            QTRY_COMPARE(on(w, "layerFilterRow"), !linked);
            QCOMPARE(on(w, "fill"), !linked);
            QVERIFY(on(w, "layerBlendMode") && on(w, "panelOpacity"));
            c->setFocus();
            QTest::keyClick(c, Qt::Key_Escape);
            QVERIFY(!c->isTransforming());
        }
        s->setUnsaved(false);
    }

    // L'opacité réglée sous la boîte reste, que la transformation soit annulée ou validée
    void opacityUnderTheBoxIsKept()
    {
        MainWindow w;
        QVERIFY(shown(w));
        for (const bool keep : {false, true}) {
            CanvasWidget* c = blue(w);
            Session* s = c->session();
            const int layer = s->doc().active();
            w.command(QStringLiteral("edit.freeTransform"))->trigger();
            QVERIFY(c->isTransforming());
            drag(c, {{120, 90}, {150, 110}, {180, 130}});
            const int before = s->history().index();
            s->setSelectedOpacity(50);
            s->commitLayerOpacity();
            s->setSelectedFillOpacity(40);
            s->commitLayerFillOpacity();
            QVERIFY(c->isTransforming());
            QCOMPARE(s->history().index(), before + 2);
            c->setFocus();
            QTest::keyClick(c, keep ? Qt::Key_Return : Qt::Key_Escape);
            QVERIFY(!c->isTransforming());
            const img::Layer& l = s->doc().layer(layer);
            QCOMPARE(qRound(l.opacity / 2.55), 50);
            QCOMPARE(qRound(l.fillOpacity / 2.55), 40);
            QCOMPARE(img::contentBounds(l).x > 100, keep);
            QCOMPARE(img::contentBounds(l).w, 60);
            if (keep) s->undo();
            QCOMPARE(img::contentBounds(s->doc().layer(layer)), (img::Rect{100, 80, 60, 40}));
            QCOMPARE(qRound(s->doc().layer(layer).opacity / 2.55), 50);
            s->undo();
            s->undo();
            QCOMPARE(qRound(s->doc().layer(layer).opacity / 2.55), 100);
            QCOMPARE(img::contentBounds(s->doc().layer(layer)), (img::Rect{100, 80, 60, 40}));
            s->setUnsaved(false);
        }
    }

    // L'historique reste clair pendant la transformation ; ses lignes et ses boutons ne changent rien
    void historyStaysClearDuringTransform()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = blue(w);
        Session* s = c->session();
        auto* panel = w.findChild<HistoryPanel*>();
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(c->isTransforming() && panel->isEnabled());
        const int state = s->history().index(), snapshots = s->history().snapshotCount();
        auto* list = panel->findChild<QListWidget*>(QStringLiteral("historyList"));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualItemRect(list->item(snapshots)).center());
        panel->findChild<QToolButton*>(QStringLiteral("historyNewSnapshot"))->click();
        panel->findChild<QToolButton*>(QStringLiteral("historyDelete"))->click();
        QTest::qWait(30);
        QCOMPARE(s->history().index(), state);
        QCOMPARE(s->history().snapshotCount(), snapshots);
        QVERIFY(c->isTransforming());
        c->setFocus();
        QTest::keyClick(c, Qt::Key_Escape);
        s->setUnsaved(false);
    }

    // Contours du calque : un cadre pour chaque calque choisi, le contenu visible d'un groupe, rien pour l'Arrière-plan (PhotoCraft #2413)
    void layerEdgesOfEverySelectedLayer()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = blue(w);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->name = "Rouge";
        s->doc().activeLayer()->pixels.fillRect({200, 150, 50, 20}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Rouge"));
        QVERIFY(c->layerEdges().empty());
        w.command(QStringLiteral("view.show.layerEdges"))->trigger();
        const auto edges = [&] { return c->layerEdges(); };
        QCOMPARE(edges(), (std::vector<img::Rect>{{200, 150, 50, 20}}));
        s->setLayerSelection({0, named(s, "Bleu"), named(s, "Rouge")}, named(s, "Bleu"));
        QCOMPARE(edges(), (std::vector<img::Rect>{{100, 80, 60, 40}, {200, 150, 50, 20}}));
        s->setLayerSelection({named(s, "Bleu"), named(s, "Rouge")}, named(s, "Rouge"));
        s->groupSelected(QStringLiteral("Grp"));
        s->setLayerSelection({named(s, "Grp")}, named(s, "Grp"));
        QCOMPARE(edges(), (std::vector<img::Rect>{{100, 80, 150, 90}}));
        s->doc().layer(named(s, "Rouge")).visible = false;
        QCOMPARE(edges(), (std::vector<img::Rect>{{100, 80, 60, 40}}));
        s->setActiveLayer(0);
        QVERIFY(edges().empty());
        s->setUnsaved(false);
    }

    // Une longueur illisible garde le nombre qui la commence, ou la valeur d'avant, et l'alerte le dit ; une valeur valable ne dit rien
    // (PhotoCraft #28395)
    void unreadableLengthAlert()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        w.setTool(Tool::Rectangle);
        QDoubleSpinBox* radius = nullptr;
        const auto find = [&] {
            for (auto* f : w.findChildren<QDoubleSpinBox*>(QStringLiteral("shapeRadius")))
                if (f->isVisible()) radius = f;
            return radius != nullptr;
        };
        QTRY_VERIFY(find());
        const auto alert = [&] { return w.findChild<QMessageBox*>(QStringLiteral("emptiedFieldAlert")); };
        const auto type = [&](const QString& text) {
            radius->setFocus();
            radius->selectAll();
            QTest::keyClicks(radius, text);
            QTest::keyClick(radius, Qt::Key_Return);
        };
        type(QStringLiteral("12.5"));
        QCOMPARE(radius->value(), 12.5);
        QVERIFY(!alert());
        type(QStringLiteral("7,5"));
        QCOMPARE(radius->value(), 7.5);
        QVERIFY(!alert());
        for (const auto& [text, kept] : {std::pair{QStringLiteral("abc"), 7.5}, {QStringLiteral("20abc"), 20.}}) {
            type(text);
            QTRY_VERIFY(alert());
            QVERIFY2(alert()->text().startsWith(QStringLiteral("Saisie numérique incorrecte. Un nombre compris entre 0")), qPrintable(alert()->text()));
            alert()->button(QMessageBox::Ok)->click();
            QTRY_VERIFY(!alert());
            QCOMPARE(radius->value(), kept);
        }
        c->session()->setUnsaved(false);
    }

    // Nouveaux repères d'après la forme : offerts par le menu de la Sélection de tracé sans calque de forme, avec la raison (PhotoCraft
    // #13289) ; la Plume les offre sur un tracé enregistré, pas sur le tracé de travail (#27723)
    void guidesFromShapeRowIsOffered()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        Session* s = c->session();
        const auto row = [&] {
            const QString name = w.command(QStringLiteral("view.newGuidesFromShape"))->text();
            for (const auto& item : w.canvasContextItems({40, 40}))
                if (item.label == name && item.enabled) return item.run;
            return std::function<void()>();
        };
        img::Subpath line;
        line.knots = {img::Knot::corner(40, 40), img::Knot::corner(200, 40), img::Knot::corner(200, 150)};
        s->newPath(QStringLiteral("Tracé 1"));
        s->pathAt(0)->subpaths = {line};
        s->pathEdited(QStringLiteral("Tracé"));
        w.setTool(Tool::PathSelection);
        QVERIFY(row());
        row()();
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("pas un calque de forme")));
        QVERIFY(s->doc().guides.empty());
        w.setTool(Tool::Pen);
        QVERIFY(row());
        w.setTool(Tool::DirectSelection);
        QVERIFY(!row());
        s->setUnsaved(false);
    }

    // Un cadre tracé prend le calque de pixels ou l'objet dynamique le plus haut sous lui, quel que soit le calque actif (PhotoCraft #13860)
    void frameTakesTheContentUnderIt()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = blue(w);
        Session* s = c->session();
        for (const auto& [name, box] : {std::pair{"Haut", img::Rect{110, 90, 50, 30}}, {"Loin", img::Rect{300, 200, 60, 60}}}) {
            s->addLayer();
            s->doc().activeLayer()->name = name;
            s->doc().activeLayer()->pixels.fillRect(box, {255, 0, 0, 255});
        }
        s->addLayer();
        s->doc().activeLayer()->name = "Vide";
        s->commit(QStringLiteral("Calques"));
        const img::Rect box{90, 70, 80, 60};
        const auto name = [&] {
            const int i = img::frameContentUnder(s->doc(), box);
            return i < 0 ? std::string() : s->doc().layer(i).name;
        };
        QCOMPARE(name(), std::string("Haut"));
        img::Layer& top = s->doc().layer(named(s, "Haut"));
        top.visible = false;
        QCOMPARE(name(), std::string("Bleu"));
        top.visible = true;
        top.locks = img::LockAll;
        QCOMPARE(name(), std::string("Bleu"));
        top.locks = 0;
        top.mask = img::LayerMask(0); // tout caché
        QCOMPARE(name(), std::string("Bleu"));
        top.mask.reset();
        QCOMPARE(img::frameContentUnder(s->doc(), {10, 10, 40, 40}), -1); // l'Arrière-plan seul
        // Une sélection limite un calque de pixels
        s->combineSelection(img::Mask::rect(400, 300, {300, 200, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Sélection"));
        QCOMPARE(name(), std::string());
        s->deselect();
        const int before = s->history().index();
        w.setTool(Tool::Frame);
        drag(c, {{90, 70}, {130, 100}, {170, 130}});
        QCOMPARE(s->history().index(), before + 1);
        const int content = named(s, "Haut"), frame = img::frameOf(s->doc(), content);
        QVERIFY(frame >= 0 && s->doc().layer(content).smart);
        QVERIFY(img::frameOf(s->doc(), named(s, "Bleu")) < 0);
        s->undo();
        // Ailleurs, le cadre est vide, même avec un calque de pixels actif
        s->setActiveLayer(named(s, "Bleu"));
        drag(c, {{20, 200}, {50, 230}, {80, 260}});
        for (int i = 0; i < s->doc().layerCount(); ++i) QVERIFY(!s->doc().layer(i).smart);
        QVERIFY(s->doc().activeLayer()->frame);
        s->undo();
        // Un calque de remplissage actif sert encore d'image là où rien d'autre n'est dessous, mais une image passe avant lui
        s->addLayer();
        s->doc().activeLayer()->name = "Couleur";
        s->doc().activeLayer()->fill = std::make_shared<const img::FillContent>();
        s->commit(QStringLiteral("Couleur"));
        QVERIFY(s->doc().activeLayer()->fill);
        drag(c, {{10, 10}, {200, 150}, {395, 295}});
        QVERIFY(img::frameOf(s->doc(), named(s, "Couleur")) < 0);
        s->undo();
        for (int i = 0; i < s->doc().layerCount(); ++i)
            if (s->doc().layer(i).hasPixels() && !s->doc().layer(i).background) s->doc().layer(i).visible = false;
        s->setActiveLayer(named(s, "Couleur"));
        drag(c, {{10, 10}, {200, 150}, {395, 295}});
        QVERIFY(img::frameOf(s->doc(), named(s, "Couleur")) >= 0);
        s->setUnsaved(false);
    }

    // Une plume en mode Forme montre dans L et H la taille de la forme en cours ; finie, celle du calque (PhotoCraft #12907)
    void penDraftSizeInOptions()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.resize(1900, 900); // la barre de la Plume libre entière
        CanvasWidget* c = w.newDocument(400, 300, true);
        c->fitToWindow();
        Session* s = c->session();
        w.tools().penShape = true;
        w.setTool(Tool::Pen);
        const auto field = [&](const char* name) -> QDoubleSpinBox* {
            for (auto* f : w.findChildren<QDoubleSpinBox*>(QLatin1String(name)))
                if (f->isVisible()) return f;
            return nullptr;
        };
        QTRY_VERIFY(field("shapeWidth") && field("shapeHeight"));
        for (const QPointF p : {QPointF(50, 60), QPointF(150, 60), QPointF(150, 200)}) QTest::mouseClick(c, Qt::LeftButton, {}, at(c, p));
        QVERIFY(c->penDraftSize());
        QTRY_VERIFY(std::abs(field("shapeWidth")->value() - 100) <= 1);
        QVERIFY(std::abs(field("shapeHeight")->value() - 140) <= 1);
        QVERIFY(!field("shapeWidth")->isEnabled());
        QTest::keyClick(c, Qt::Key_Return);
        QVERIFY(!c->penDraftSize());
        QTRY_VERIFY(field("shapeWidth")->isEnabled() == s->doc().activeLayer()->shape);
        // Plume libre, pendant le glisser
        w.setTool(Tool::FreeformPen);
        QTest::mousePress(c, Qt::LeftButton, {}, at(c, {200, 100}));
        move(c, {240, 120});
        move(c, {280, 130});
        QVERIFY(c->penDraftSize());
        QCOMPARE(qRound(c->penDraftSize()->width()), 80);
        QTRY_VERIFY(field("shapeWidth"));
        QTRY_COMPARE(qRound(field("shapeWidth")->value()), 80);
        QVERIFY(std::abs(field("shapeHeight")->value() - 30) <= 2);
        QTest::keyClick(c, Qt::Key_Escape);
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(c, {280, 130}));
        QVERIFY(!c->penDraftSize());
        s->setUnsaved(false);
    }

    // Déplacement, Sélection automatique : Maj + clic ôte un calque choisi, actif ou non, et le glisser déplace les autres ; seul, il
    // reste (PhotoCraft #11102)
    void shiftClickTogglesAnyPickedLayer()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        c->fitToWindow();
        Session* s = c->session();
        for (const auto& [name, x] : {std::pair{"A", 40}, {"B", 160}, {"C", 280}}) {
            s->addLayer();
            s->doc().activeLayer()->name = name;
            s->doc().activeLayer()->pixels.fillRect({x, 40, 60, 60}, {255, 0, 0, 255});
        }
        s->commit(QStringLiteral("Calques"));
        w.command(QStringLiteral("view.snap"))->setChecked(false);
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = true;
        w.tools().move.autoGroup = false;
        const auto picked = [&] {
            std::string names;
            for (const int i : s->doc().selectedLayers()) names += s->doc().layer(i).name;
            return names;
        };
        const auto left = [&](const char* name) { return img::contentBounds(s->doc().layer(named(s, name))).x; };
        const auto click = [&](double x, Qt::KeyboardModifiers mods = {}) { QTest::mouseClick(c, Qt::LeftButton, mods, at(c, {x, 70})); };
        click(70);
        click(190, Qt::ShiftModifier);
        click(310, Qt::ShiftModifier);
        QCOMPARE(picked(), std::string("ABC"));
        QCOMPARE(s->doc().activeLayer()->name, std::string("C"));
        click(190, Qt::ShiftModifier); // choisi, mais pas actif
        QCOMPARE(picked(), std::string("AC"));
        // L'appui choisit déjà : le glisser ne déplace que les calques restés choisis
        drag(c, {{70, 70}, {70, 90}, {70, 110}}, Qt::ShiftModifier);
        QCOMPARE(picked(), std::string("C"));
        const auto top = [&](const char* name) { return img::contentBounds(s->doc().layer(named(s, name))).y; };
        QCOMPARE(top("A"), 40);
        QVERIFY(top("C") > 60);
        QCOMPARE(left("C"), 280);
        QTest::mouseClick(c, Qt::LeftButton, Qt::ShiftModifier, at(c, {310, top("C") + 30.})); // seul : il reste
        QCOMPARE(picked(), std::string("C"));
        s->setUnsaved(false);
    }

    // Nouveau tracé : sa ligne est choisie et le tracé suivant de la Plume y va (PhotoCraft #31557)
    void newPathTakesTheNextPenPath()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        c->fitToWindow();
        Session* s = c->session();
        w.setTool(Tool::Pen);
        w.tools().penShape = false;
        s->newPath(QStringLiteral("Tracé 1"));
        s->newPath(QStringLiteral("Tracé 2"));
        QCOMPARE(s->activePath(), 1);
        for (const QPointF p : {QPointF(50, 60), QPointF(150, 60)}) QTest::mouseClick(c, Qt::LeftButton, {}, at(c, p));
        QTest::keyClick(c, Qt::Key_Return);
        QCOMPARE(s->paths().size(), size_t(2));
        QVERIFY(s->paths()[0].path.subpaths.empty());
        QCOMPARE(s->paths()[1].path.subpaths.size(), size_t(1));
        s->setUnsaved(false);
    }

    // Opacité et Fond : un clic pose le point d'insertion, un double-clic prend le nombre (PhotoCraft #19893)
    void opacityFieldClicks()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = blue(w);
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        for (const char* name : {"panelOpacity", "fill"}) {
            auto* line = w.findChild<LayersPanel*>()->findChild<QSpinBox*>(QLatin1String(name))->findChild<QLineEdit*>();
            QTRY_VERIFY(line->isVisible());
            const QPoint p(8, line->height() / 2);
            QTest::mouseClick(line, Qt::LeftButton, {}, p);
            QVERIFY(line->hasFocus() && !line->hasSelectedText());
            QTest::mouseDClick(line, Qt::LeftButton, {}, p);
            QVERIFY2(line->selectedText().startsWith(QStringLiteral("100")), qPrintable(line->selectedText()));
        }
        c->session()->setUnsaved(false);
    }
};
static const UiTestsIn<UiTest429ObjetsB> registered;
#include "test_429_objetsb.moc"

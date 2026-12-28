#include "common.h"

#include "unitspin.h"

class UiTest406ObjetsA : public UiTests {
    Q_OBJECT
    static CanvasWidget* open(MainWindow& w, int width = 400, int height = 300)
    {
        w.resize(1800, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true);
        if (!QTest::qWaitFor([&] { return c->width() > 100; })) return nullptr;
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        return c;
    }
    static void drag(CanvasWidget* c, QPointF a, QPointF b, Qt::KeyboardModifiers mods = {})
    {
        const auto send = [&](QEvent::Type type, QPointF doc, Qt::MouseButton button, Qt::MouseButtons held) {
            const QPointF p = c->fromDoc(doc);
            QMouseEvent e(type, p, c->mapToGlobal(p), button, held, mods);
            QApplication::sendEvent(c, &e);
        };
        send(QEvent::MouseButtonPress, a, Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseMove, (a + b) / 2, Qt::NoButton, Qt::LeftButton);
        send(QEvent::MouseMove, b, Qt::NoButton, Qt::LeftButton);
        send(QEvent::MouseButtonRelease, b, Qt::LeftButton, Qt::NoButton);
    }
    static QString label(Session* s) { return QString::fromStdString(s->history().label(s->history().index())); }
    static void select(Session* s, QRect r)
    {
        s->combineSelection(img::Mask::rect(s->doc().width(), s->doc().height(), {r.x(), r.y(), r.width(), r.height()}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
    }
    // Le menu du clic droit de la souris ; vide s'il ne s'ouvre pas
    static QStringList menu(MainWindow& w, CanvasWidget* c, QPointF doc, const QString& choice = QStringLiteral("\x01"))
    {
        w.lastContextLabels_ = {QStringLiteral("aucun")};
        w.contextChoice_ = choice;
        const QPoint p = c->fromDoc(doc).toPoint();
        QContextMenuEvent e(QContextMenuEvent::Mouse, p, c->mapToGlobal(p), {});
        QApplication::sendEvent(c, &e);
        w.contextChoice_ = QString();
        return w.lastContextLabels_;
    }
    static bool lit(MainWindow& w, QPointF doc, const QString& id)
    {
        for (const auto& i : w.canvasContextItems(doc))
            if (i.id == id || i.label == id) return i.enabled && (i.id.isEmpty() || w.command(i.id)->isEnabled());
        return false;
    }
    template <class Box>
    static Box* shown(MainWindow& w, const char* name)
    {
        Box* found = nullptr;
        QTest::qWaitFor([&] {
            for (auto* b : w.findChildren<Box*>(QLatin1String(name)))
                if (b->isVisible()) found = b;
            return found != nullptr;
        }, 500);
        return found;
    }
    static void type(QAbstractSpinBox* box, const QString& text)
    {
        box->setFocus();
        box->selectAll();
        QTest::keyClicks(box, text);
        QTest::keyClick(box, Qt::Key_Return);
        QCoreApplication::processEvents();
    }
    // Le texte de la seule alerte ouverte, refermée ; vide sans alerte
    static QString alert(MainWindow& w)
    {
        QCoreApplication::processEvents();
        QString text;
        for (QWidget* top : QApplication::topLevelWidgets())
            if (auto* box = qobject_cast<QMessageBox*>(top); box && box->objectName() == QLatin1String("emptiedFieldAlert") && box->isVisible()) {
                text += box->text();
                box->accept();
            }
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        w.activateWindow();
        return text;
    }
    static QString range(int low, int high) { return QStringLiteral("Un entier compris entre %1 et %2 est requis. La valeur la plus proche a été insérée.").arg(low).arg(high); }

private slots:
    // Pièce, clic droit dans la sélection : le motif, la source ou la destination, puis Plage de couleurs et Récupérer ; hors
    // d'elle, le menu de la sélection (PhotoCraft #12122)
    void patchMenuInsideSelection406()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.setTool(Tool::Patch);
        select(s, {100, 100, 100, 100});
        const QStringList inside = menu(w, c, {150, 150});
        QCOMPARE(inside.size(), 7);
        QCOMPARE(inside[0], QStringLiteral("Utiliser le motif pour réparer la sélection"));
        QCOMPARE(inside[2], QStringLiteral("Utiliser la pièce comme source"));
        QCOMPARE(inside[3], QStringLiteral("Utiliser la pièce comme destination"));
        QVERIFY(!lit(w, {150, 150}, QStringLiteral("select.loadSelection")));
        QVERIFY(!w.tools().patch.destination);
        for (const bool destination : {true, false}) {
            for (const auto& i : w.canvasContextItems({150, 150}))
                if (i.label == (destination ? inside[3] : inside[2])) i.run();
            QCOMPARE(w.tools().patch.destination, destination);
            const auto radio = w.findChild<OptionsBar*>()->findChildren<QRadioButton*>();
            for (auto* b : radio)
                if (b->isVisible() && b->text() == QStringLiteral("Destination")) QCOMPARE(b->isChecked(), destination);
        }
        s->saveSelection(-1, QStringLiteral("Alpha 1"), img::Mask::Op::Replace);
        QVERIFY(lit(w, {150, 150}, QStringLiteral("select.loadSelection")));
        const QStringList outside = menu(w, c, {250, 250});
        QVERIFY(outside.contains(QStringLiteral("Sélectionner l'inverse")) && !outside.contains(inside[2]));
        // Sans sélection, le menu du calque ou « Tout sélectionner », comme avant
        s->deselect();
        QVERIFY(!menu(w, c, {150, 150}).contains(inside[2]));
    }

    // Déplacement basé sur le contenu : deux commandes dans la sélection, le menu général autour, et sans sélection de quoi en
    // faire une (PhotoCraft #12194)
    void contentMoveMenu406()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.setTool(Tool::ContentAwareMove);
        const QStringList none = menu(w, c, {150, 150});
        QCOMPARE(none.size(), 5);
        QCOMPARE(none[3], QStringLiteral("---"));
        QVERIFY(lit(w, {150, 150}, QStringLiteral("select.all")));
        select(s, {100, 100, 100, 100});
        QCOMPARE(menu(w, c, {150, 150}).size(), 2);
        const QStringList outside = menu(w, c, {250, 250});
        QVERIFY(outside.contains(QStringLiteral("Torsion")) && outside.contains(QStringLiteral("Perspective")));
        // En Multicouche : pas de menu
        img::Document doc = s->doc();
        img::convertToMultichannel(doc, {"Cyan", "Magenta", "Jaune", "Noir", "Alpha"}, "Arrière-plan");
        s->replaceColors(std::move(doc), QStringLiteral("Multicouche"));
        QCOMPARE(int(s->doc().color.format.mode), int(img::ColorMode::Multichannel));
        QCOMPARE(menu(w, c, {150, 150}), QStringList());
    }

    // Œil rouge : un document RVB d'un seul calque de pixels, sans sélection ou dans celle-ci (PhotoCraft #12577). Masque de
    // texte vertical : les mêmes menus, partout (#12091)
    void redEyeAndVerticalMaskMenus406()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const QString duplicate = w.command(QStringLiteral("layer.duplicate"))->text(), inverse = QStringLiteral("Sélectionner l'inverse");
        const QStringList nothing;
        w.setTool(Tool::RedEye);
        QVERIFY(menu(w, c, {150, 150}).contains(duplicate));
        select(s, {100, 100, 100, 100});
        QVERIFY(menu(w, c, {150, 150}).contains(inverse));
        QCOMPARE(menu(w, c, {250, 250}), nothing);
        w.setTool(Tool::VerticalTypeMask);
        QVERIFY(menu(w, c, {250, 250}).contains(inverse));
        s->deselect();
        QVERIFY(menu(w, c, {250, 250}).contains(duplicate));
        s->addLayer();
        QVERIFY(menu(w, c, {250, 250}).contains(duplicate));
        w.setTool(Tool::RedEye);
        QCOMPARE(menu(w, c, {150, 150}), nothing);
    }

    // Baguette magique : ses tailles d'échantillon en tête, la courante cochée, puis les modes de sélection, Étendre et
    // Généraliser (PhotoCraft #11783)
    void wandMenu406()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const auto keep = qScopeGuard([&w, was = w.tools().wand, op = w.tools().selectionOp] { w.tools().wand = was, w.tools().selectionOp = op; });
        w.tools().wand.sampleSize = 1;
        w.setTool(Tool::MagicWand);
        const QStringList none = menu(w, c, {150, 150});
        QCOMPARE(none.size(), 12);
        QCOMPARE(none[0], QStringLiteral("Échantillon ponctuel"));
        const auto choose = [&](const QString& text) {
            for (const auto& i : w.canvasContextItems({150, 150}))
                if (i.label == text) return i.run(), true;
            return false;
        };
        QVERIFY(choose(QStringLiteral("Moyenne 5 × 5")));
        QCOMPARE(w.tools().wand.sampleSize, 5);
        QCOMPARE(shown<QComboBox>(w, "wandSampleSize")->currentData().toInt(), 5);
        QCOMPARE(w.canvasContextItems({150, 150})[2].checked, 1);
        QCOMPARE(w.canvasContextItems({150, 150})[0].checked, 0);
        select(s, {100, 100, 100, 100});
        const QStringList some = menu(w, c, {150, 150});
        QVERIFY(some.contains(w.command(QStringLiteral("select.grow"))->text()) && some.contains(w.command(QStringLiteral("select.similar"))->text()));
        QVERIFY(!some.contains(w.command(QStringLiteral("edit.fill"))->text()));
        QVERIFY(choose(QStringLiteral("Soustraire de la sélection")));
        QCOMPARE(int(w.tools().selectionOp), int(img::Mask::Op::Subtract));
        QVERIFY(choose(QStringLiteral("Intersection avec la sélection")));
        QCOMPARE(int(w.tools().selectionOp), int(img::Mask::Op::Intersect));
    }

    // Un nombre tapé hors des limites prend la plus proche, avec une alerte : comptage (PhotoCraft #11768), côtés du polygone
    // (#13304) et branches de l'étoile (#16867)
    void rangeAlerts406()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        const auto keep = qScopeGuard([&w, was = w.tools().shape] { w.tools().shape = was; });
        struct Case {
            Tool tool;
            const char* name;
            int low, high;
        };
        for (const Case& k : {Case{Tool::Polygon, "shapeSides", 3, 100}, Case{Tool::Star, "shapeSides", 3, 20}, Case{Tool::Count, "countMarkerSize", 1, 10},
                              Case{Tool::Count, "countLabelSize", 8, 72}}) {
            w.setTool(k.tool);
            if (k.tool == Tool::Count) c->session()->addCount({50, 50});
            auto* box = shown<QSpinBox>(w, k.name);
            QVERIFY2(box, k.name);
            for (const int typed : {k.high + 1, k.low - 1}) {
                type(box, QString::number(typed));
                QCOMPARE(box->value(), typed > k.high ? k.high : k.low);
                QCOMPARE(alert(w), range(k.low, k.high));
            }
            type(box, QString::number(k.low + 1));
            QCOMPARE(box->value(), k.low + 1);
            QCOMPARE(alert(w), QString());
            // Une flèche au bout de la plage ne prévient pas
            type(box, QString::number(k.high));
            QTest::keyClick(box, Qt::Key_Up);
            QTest::keyClick(box, Qt::Key_Return);
            QCOMPARE(box->value(), k.high);
            QCOMPARE(alert(w), QString());
        }
    }

    // Incrustation de Sélection d'objet : Contour et Opacité préviennent aussi (PhotoCraft #12860)
    void objectOverlayAlerts406()
    {
        MainWindow w;
        QVERIFY(open(w));
        const auto keep = qScopeGuard([&w, was = w.tools().object] { w.tools().object = was; });
        w.setTool(Tool::ObjectSelection);
        for (const auto& [name, high] : {std::pair{"objectOverlayOutline", 50}, std::pair{"objectOverlayOpacity", 100}}) {
            auto* box = w.findChild<QSpinBox*>(QLatin1String(name));
            QVERIFY(box);
            box->findChild<QLineEdit*>()->setText(QStringLiteral("250") + box->suffix());
            box->interpretText();
            QCOMPARE(box->value(), high);
            QCOMPARE(alert(w), range(0, high));
        }
    }

    // Adoucissement : vidé, il revient à 0 ; au-delà de 1000, à 1000. Tolérance et Lasso magnétique : la limite la plus proche,
    // sans alerte (PhotoCraft #19768)
    void silentClamps406()
    {
        MainWindow w;
        QVERIFY(open(w));
        const auto keep = qScopeGuard([&w, wand = w.tools().wand, magnetic = w.tools().magnetic] { w.tools().wand = wand, w.tools().magnetic = magnetic; });
        w.setTool(Tool::RectMarquee);
        auto* feather = shown<QDoubleSpinBox>(w, "selectionFeather");
        QVERIFY(feather);
        type(feather, QStringLiteral("5000"));
        QCOMPARE(feather->value(), 1000.0);
        QCOMPARE(w.tools().selectionSettings().feather, 1000.0);
        feather->selectAll();
        QTest::keyClick(feather, Qt::Key_Backspace);
        QTest::keyClick(feather, Qt::Key_Return);
        QCOMPARE(feather->value(), 0.0);
        QCOMPARE(alert(w), QString());
        w.setTool(Tool::MagicWand);
        auto* tolerance = shown<QSpinBox>(w, "wandTolerance");
        QVERIFY(tolerance);
        type(tolerance, QStringLiteral("300"));
        QCOMPARE(w.tools().wand.tolerance, 255);
        w.setTool(Tool::MagneticLasso);
        auto* width = shown<QSpinBox>(w, "magneticWidth");
        QVERIFY(width);
        type(width, QStringLiteral("999"));
        QCOMPARE(w.tools().magnetic.width, 256);
        type(width, QStringLiteral("0"));
        QCOMPARE(w.tools().magnetic.width, 1);
        QCOMPARE(alert(w), QString());
    }

    // Sélection directe : plusieurs ancrages tirés le disent au pluriel (PhotoCraft #13205)
    void draggedAnchorsLabel406()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const auto keep = qScopeGuard([&w, was = w.tools().shape.mode] { w.tools().shape.mode = was; });
        w.tools().shape.mode = ToolState::ShapeMode::Path;
        w.setTool(Tool::EllipseShape);
        drag(c, {100, 100}, {200, 200});
        w.setTool(Tool::DirectSelection);
        drag(c, {200, 150}, {210, 150});
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        QCOMPARE(label(s), QStringLiteral("Faire glisser le point d'ancrage"));
        drag(c, {80, 80}, {240, 240}); // tous les points
        drag(c, {210, 150}, {220, 150});
        QCOMPARE(label(s), QStringLiteral("Faire glisser les points d'ancrage"));
    }

    // Ctrl + Entrée sur un tracé : Maj l'ajoute à la sélection, Alt l'en retire, les deux la croisent (PhotoCraft #8015, #7726)
    void pathIntoSelection406()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const auto keep = qScopeGuard([&w, was = w.tools().shape.mode] { w.tools().shape.mode = was; });
        w.tools().shape.mode = ToolState::ShapeMode::Path;
        struct Case {
            Qt::KeyboardModifiers mods;
            bool only, both, path; // dans la sélection seule, dans les deux, dans le tracé seul
        };
        for (const Case& k : {Case{{}, false, true, true}, Case{Qt::ShiftModifier, true, true, true}, Case{Qt::AltModifier, true, false, false},
                              Case{Qt::ShiftModifier | Qt::AltModifier, false, true, false}}) {
            w.setTool(Tool::EllipseShape);
            s->deselect();
            drag(c, {150, 100}, {250, 200});
            select(s, {100, 100, 100, 100});
            w.setTool(Tool::PathSelection);
            c->setFocus();
            QTest::keyClick(c, Qt::Key_Return, Qt::ControlModifier | k.mods);
            const img::Mask& m = s->doc().selection();
            QCOMPARE(m.at(120, 150) > 127, k.only);
            QCOMPARE(m.at(180, 150) > 127, k.both);
            QCOMPARE(m.at(220, 150) > 127, k.path);
        }
    }

    // Nouveau repère : un calcul sur des longueurs (PhotoCraft #10440)
    void guideArithmetic406()
    {
        UnitSpin box(2);
        box.sums = true;
        box.whole = [] { return 400.0; };
        box.resolution = [] { return 100.0; };
        box.setRange(-30000, 30000);
        box.setSuffix(QStringLiteral(" px"));
        const auto typed = [&](const char* text) {
            box.setValue(7);
            box.findChild<QLineEdit*>()->setText(QString::fromUtf8(text));
            box.interpretText();
            return box.value();
        };
        QCOMPARE(typed("300 / 2 px"), 150.0);
        QCOMPARE(typed("100% / 4"), 100.0);
        QCOMPARE(typed("100% - 50px px"), 350.0);
        QCOMPARE(typed("1in + 10"), 1100.0); // 10 pouces : l'unité du premier
        QCOMPARE(typed("2 * 50 px"), 100.0);
        QCOMPARE(typed("10+2*3"), 16.0);
        QCOMPARE(typed("-5"), -5.0);
        QCOMPARE(typed("-5 - -10"), 5.0);
        QCOMPARE(typed("2in * 2in"), 7.0); // ni deux longueurs multipliées, ni une division par zéro
        QCOMPARE(typed("10 / 0"), 7.0);
        QCOMPARE(typed("50%"), 200.0);
        box.sums = false;
        QCOMPARE(typed("300 / 2"), 7.0);
        // Dans la boîte
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            auto* f = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("guidePosition"));
            f->selectAll();
            QTest::keyClicks(f, QStringLiteral("100% / 4"));
            f->interpretText();
            dlg->accept();
        });
        w.command(QStringLiteral("view.newGuide"))->trigger();
        QCOMPARE(c->session()->doc().guides.size(), size_t(1));
        QCOMPARE(c->session()->doc().guides[0].position, 100.0);
    }

    // Recadrage de perspective : Annuler et Valider ne se montrent que le temps d'un cadre, dès le premier coin (PhotoCraft #11978)
    void perspectiveCropButtons406()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        w.setTool(Tool::PerspectiveCrop);
        const auto up = [&] { return shown<QToolButton>(w, "perspectiveCropCancel") && shown<QToolButton>(w, "perspectiveCropCommit"); };
        QVERIFY(!up());
        drag(c, {50, 50}, {200, 200});
        QVERIFY(up());
        shown<QToolButton>(w, "perspectiveCropCancel")->click();
        QVERIFY(!c->perspectiveQuad() && !up());
        drag(c, {50, 50}, {50, 50});
        QVERIFY(up());
        c->setFocus();
        QTest::keyClick(c, Qt::Key_Escape);
        QVERIFY(!up());
        drag(c, {50, 50}, {200, 200});
        shown<QToolButton>(w, "perspectiveCropCommit")->click();
        QCOMPARE(c->session()->doc().width(), 150);
        QVERIFY(!up());
    }

    // Couleurs indexées : la Plume libre aussi garde le mode Tracé, même si Forme était choisi ailleurs (PhotoCraft #12840)
    void freeformIndexed406()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 100, 100);
        QVERIFY(c);
        Session* s = c->session();
        const auto keep = qScopeGuard([&w, was = w.tools().penShape] { w.tools().penShape = was; });
        img::IndexedOptions o;
        img::Document doc = s->doc();
        QVERIFY(img::convertToIndexed(doc, o, "Index", "Arrière-plan"));
        s->replaceColors(std::move(doc), QStringLiteral("Couleurs indexées"));
        w.setTool(Tool::Pen);
        w.tools().penShape = true;
        w.setTool(Tool::FreeformPen);
        QVERIFY(!w.tools().penShape);
        auto* mode = shown<QComboBox>(w, "penMode");
        QVERIFY(mode && mode->currentIndex() == 1);
        mode->setCurrentIndex(0);
        QVERIFY(!w.tools().penShape && mode->currentIndex() == 1);
    }
};

static const UiTestsIn<UiTest406ObjetsA> registered;

#include "test_406_objetsa.moc"

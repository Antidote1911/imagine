#include "common.h"

#include "paintcursors.h"

class UiTest408ObjetsA : public UiTests {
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
    static QString alert(QWidget& w)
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
    static void addText(Session* s, double x, double y)
    {
        img::TextContent t;
        t.text = "Bonjour";
        t.size = 40;
        t.m = {1, 0, 0, 1, x, y};
        s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
    }

private slots:
    // Créer un triangle : une taille en pixels hors des limites prend la plus proche, et l'alerte passe avant la création. Les
    // autres formes l'ont aussi (PhotoCraft #13509, #13230)
    void triangleSizeAlert408()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        QPointer<QDialog> opened; // elle reprend la main après l'alerte
        const auto alerts = [&] { return alert(opened ? static_cast<QWidget&>(*opened) : w); };
        const auto ask = [&](auto&& steps) {
            bool ran = false;
            QTimer::singleShot(0, this, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                ran = true;
                opened = dlg;
                steps(dlg, dlg->findChild<QDoubleSpinBox*>(QStringLiteral("shapeWidth")), dlg->findChild<QDoubleSpinBox*>(QStringLiteral("shapeHeight")));
                if (dlg->isVisible()) dlg->reject();
            });
            emit c->shapeDialogRequested(QPointF(100, 100));
            return ran;
        };
        const auto retype = [](QDoubleSpinBox* box, const QString& text) {
            box->setFocus();
            box->selectAll();
            QTest::keyClicks(box, text);
        };
        const auto leave = [](QWidget* box) { // la boîte n'est pas toujours la fenêtre active sans écran
            QFocusEvent out(QEvent::FocusOut, Qt::TabFocusReason);
            QApplication::sendEvent(box, &out);
        };
        QLocale locale;
        locale.setNumberOptions(QLocale::OmitGroupSeparator);
        const QString message = QStringLiteral("Une valeur comprise entre %1 px et %2 px est requise. La valeur la plus proche a été insérée.").arg(locale.toString(1., 'f', 2), locale.toString(300000., 'f', 2));
        w.setTool(Tool::Triangle);
        const int before = s->doc().layerCount();
        QVERIFY(ask([&](QDialog* dlg, QDoubleSpinBox* width, QDoubleSpinBox* height) {
            retype(width, QStringLiteral("0"));
            QTest::keyClick(width, Qt::Key_Return);
            QCOMPARE(alerts(), message);
            QVERIFY(dlg->isVisible());
            QCOMPARE(width->value(), 1.);
            QCOMPARE(s->doc().layerCount(), before);
            QTest::qWait(60);
            QVERIFY(alerts().isEmpty()); // une seule
            retype(height, QStringLiteral("400000"));
            leave(height);
            QString text;
            QTest::qWaitFor([&] { return !(text = alerts()).isEmpty(); });
            QCOMPARE(text, message);
            QCOMPARE(height->value(), 300000.);
            width->setValue(60);
            height->setValue(50);
            QTest::keyClick(height, Qt::Key_Return);
            QVERIFY(!dlg->isVisible());
        }));
        QCOMPARE(s->doc().layerCount(), before + 1);
        QVERIFY(ask([&](QDialog* dlg, QDoubleSpinBox* width, QDoubleSpinBox*) { // Annuler emporte l'alerte
            retype(width, QStringLiteral("0"));
            dlg->reject();
        }));
        QTest::qWait(60);
        QVERIFY(alerts().isEmpty());
        QCOMPARE(s->doc().layerCount(), before + 1);
        w.setTool(Tool::EllipseShape);
        QVERIFY(ask([&](QDialog*, QDoubleSpinBox* width, QDoubleSpinBox*) {
            retype(width, QStringLiteral("0"));
            leave(width);
            QString text;
            QTest::qWaitFor([&] { return !(text = alerts()).isEmpty(); });
            QCOMPARE(text, message);
        }));
    }

    // Recadrage de perspective : le premier geste désélectionne, dans un état à lui qui reste après Échap (PhotoCraft #11975)
    void perspectiveCropDeselects408()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.setTool(Tool::PerspectiveCrop);
        select(s, {30, 30, 60, 40});
        const int before = s->history().index();
        drag(c, {50, 50}, {200, 200});
        QVERIFY(c->perspectiveQuad());
        QVERIFY(!s->doc().hasSelection());
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(label(s), QStringLiteral("Désélectionner"));
        c->cancelCrop();
        QVERIFY(!s->doc().hasSelection());
        // Quatre coins cliqués : une seule fois
        select(s, {30, 30, 60, 40});
        const int again = s->history().index();
        for (const QPointF p : {QPointF(20, 20), QPointF(180, 25), QPointF(175, 130), QPointF(25, 125)}) drag(c, p, p);
        QVERIFY(c->perspectiveQuad());
        QCOMPARE(s->history().index(), again + 1);
        // Un glisser du cadre ne touche plus à rien
        select(s, {30, 30, 60, 40});
        const int third = s->history().index();
        drag(c, {100, 75}, {110, 80});
        QVERIFY(s->doc().hasSelection());
        QCOMPARE(s->history().index(), third);
    }

    // Recadrage de perspective : un glisser tout droit ne fait pas de cadre et garde les coins cliqués (PhotoCraft #13065)
    void perspectiveCropKeepsCorners408()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        w.setTool(Tool::PerspectiveCrop);
        drag(c, {40, 40}, {40, 40});
        drag(c, {200, 45}, {200, 45});
        drag(c, {100, 100}, {160, 100});
        QVERIFY(!c->perspectiveQuad());
        drag(c, {190, 150}, {190, 150});
        QVERIFY(!c->perspectiveQuad());
        drag(c, {45, 145}, {45, 145});
        QVERIFY(c->perspectiveQuad());
        QVERIFY(std::abs((*c->perspectiveQuad())[0][0] - 40) < 1 && std::abs((*c->perspectiveQuad())[2][1] - 150) < 1);
        c->cancelCrop();
        // Un vrai cadre remplace les coins
        drag(c, {40, 40}, {40, 40});
        drag(c, {100, 100}, {160, 140});
        QVERIFY(c->perspectiveQuad());
        c->cancelCrop();
        for (const QPointF p : {QPointF(20, 20), QPointF(180, 25), QPointF(175, 130)}) drag(c, p, p);
        QVERIFY(!c->perspectiveQuad());
    }

    // Texte vertical : la barre en I couchée dans un cadre pointillé, sur l'image, à côté et sur un texte ; Masque de texte vertical :
    // sans cadre (PhotoCraft #12063)
    void verticalTypeCursor408()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        addText(c->session(), 200, 150);
        const qreal ratio = c->devicePixelRatioF();
        const auto over = [&](QPointF doc) {
            QTest::mouseMove(c, c->fromDoc(doc).toPoint());
            return c->cursor();
        };
        for (const auto& [tool, boxed] : {std::pair(Tool::VerticalType, true), std::pair(Tool::VerticalTypeMask, false)}) {
            w.setTool(tool);
            const QCursor want = paintcursors::verticalType(boxed, ratio);
            for (const QPointF at : {QPointF(50, 50), QPointF(-30, 50), QPointF(220, 140)}) {
                const QCursor now = over(at);
                QCOMPARE(now.hotSpot(), want.hotSpot());
                QCOMPARE(now.pixmap().toImage(), want.pixmap().toImage());
            }
        }
        const QCursor boxed = paintcursors::verticalType(true, 1), bare = paintcursors::verticalType(false, 1);
        QVERIFY(boxed.pixmap().height() > bare.pixmap().height());
        w.setTool(Tool::Type);
        QCOMPARE(over({50, 50}).hotSpot(), paintcursors::newText(ratio).hotSpot()); // un nouveau texte (PhotoCraft #12060)
        QCOMPARE(over({220, 140}).shape(), Qt::IBeamCursor); // celui qu'un clic reprendrait
        w.setTool(Tool::HorizontalTypeMask);
        QCOMPARE(over({60, 60}).shape(), Qt::IBeamCursor);
    }

    // Icône d'une note : 20 points de côté, sa couleur, le coin bas droit replié ; la note ouverte seule a du texte et un crayon. Un
    // clic la prend sur toute l'icône (PhotoCraft #11794)
    void noteIcon408()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        s->addNote(QPointF(100, 100), QStringLiteral("Moi"), {255, 200, 130, 255});
        s->addNote(QPointF(200, 100), QStringLiteral("Moi"), {130, 200, 255, 255});
        s->selectNote(0);
        w.setTool(Tool::Note);
        QTest::mouseMove(c, c->fromDoc({300, 250}).toPoint());
        const auto pixel = [&, dpr = c->devicePixelRatioF()](const QImage& shot, QPointF doc, QPointF by) { return shot.pixelColor(((c->fromDoc(doc) + by) * dpr).toPoint()); };
        QImage shot = c->grab().toImage();
        const QPointF first(100, 100), second(200, 100);
        QCOMPARE(pixel(shot, first, {3, 16}), QColor(255, 200, 130));
        QCOMPARE(pixel(shot, second, {3, 16}), QColor(130, 200, 255));
        QCOMPARE(pixel(shot, second, {17, 3}), QColor(130, 200, 255)); // le haut n'est plus replié
        QCOMPARE(pixel(shot, second, {15.4, 15.4}), QColor(97, 150, 191)); // le pli
        QCOMPARE(pixel(shot, second, {14, 9}), QColor(130, 200, 255)); // pas de crayon
        QVERIFY(pixel(shot, first, {14, 9}).lightness() < 40);
        QVERIFY(pixel(shot, first, {-2, 10}) == pixel(shot, second, {-2, 10})); // plus de cadre
        QCOMPARE(c->noteAtDoc(first + QPointF(19, 19)), 0);
        QCOMPARE(c->noteAtDoc(first + QPointF(21, 10)), -1);
        QCOMPARE(c->noteAtDoc(second + QPointF(18, 2)), 1);
    }

    // Masque de texte : un clic sur un texte le reprend avec l'outil Texte de son sens, et le masque revient après ; Maj, ou un
    // verrou partiel, commencent un masque (PhotoCraft #12075)
    void typeMaskEditsText408()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        addText(s, 100, 150);
        const int layer = s->doc().active();
        const auto click = [&](Qt::KeyboardModifiers mods = {}) { drag(c, {130, 140}, {130, 140}, mods); };
        for (const Tool tool : {Tool::HorizontalTypeMask, Tool::VerticalTypeMask}) {
            w.setTool(tool);
            click();
            QVERIFY(c->isEditingText() && !c->isTypingMask());
            QCOMPARE(w.tools().tool, Tool::Type);
            QCOMPARE(s->doc().active(), layer);
            c->cancelText();
            QCOMPARE(w.tools().tool, tool);
        }
        click(Qt::ShiftModifier);
        QVERIFY(c->isTypingMask());
        c->cancelText();
        s->setLayerLocks(layer, img::LockPosition);
        click();
        QVERIFY(c->isTypingMask());
        c->cancelText();
        s->setLayerLocks(layer, 0);
        drag(c, {300, 40}, {300, 40});
        QVERIFY(c->isTypingMask());
        c->cancelText();
    }

    // Menu d'une sélection, rectangles et lassos : l'état du calque actif grise des lignes (PhotoCraft #19571)
    void selectionMenuLayerState408()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        s->addLayer();
        s->fill({200, 30, 30, 255}, {}, QStringLiteral("Remplir"));
        const int pixels = s->doc().active();
        select(s, {100, 100, 100, 100});
        const auto greyed = [&](std::initializer_list<const char*> ids, bool grey) {
            for (const char* id : ids)
                if (lit(w, {150, 150}, QLatin1String(id)) == grey) return QString::fromLatin1(id);
            return QString();
        };
        for (const Tool tool : {Tool::RectMarquee, Tool::PolygonLasso}) {
            w.setTool(tool);
            QCOMPARE(greyed({"select.selectAndMask", "edit.freeTransform", "edit.fill", "edit.stroke", "edit.contentAwareFill", "layer.new.layerViaCut"}, false), QString());
            s->setLayerVisible(pixels, false);
            QCOMPARE(greyed({"select.selectAndMask", "edit.freeTransform", "edit.fill", "edit.stroke", "edit.contentAwareFill"}, true), QString());
            s->setLayerVisible(pixels, true);
            s->setLayerLocks(pixels, img::LockPixels);
            QCOMPARE(greyed({"edit.freeTransform"}, true), QString());
            s->setLayerLocks(pixels, 0);
        }
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        s->setEditingMask(true);
        select(s, {100, 100, 100, 100});
        QCOMPARE(greyed({"layer.new.layerViaCut", "edit.deleteAndFillSelection"}, true), QString());
        QCOMPARE(greyed({"edit.fill"}, false), QString());
        s->setEditingMask(false);
        addText(s, 120, 150);
        select(s, {100, 100, 100, 100});
        QCOMPARE(greyed({"edit.freeTransform"}, true), QString());
        // Un texte parmi plusieurs calques
        s->setLayerSelection({pixels, s->doc().active()}, pixels);
        QCOMPARE(s->doc().selectedLayers().size(), size_t(2));
        QCOMPARE(greyed({"select.selectAndMask", "layer.new.layerViaCut", "edit.fill", "edit.stroke", "edit.contentAwareFill", "edit.deleteAndFillSelection"}, true), QString());
    }

    // Lasso polygonal : la part hors de l'image reste au contour ; déplacé, il la montre, aussi après Annuler (PhotoCraft #18117)
    void polygonKeepsOutside408()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.setTool(Tool::PolygonLasso);
        const auto bounds = [&] {
            const img::Rect b = s->doc().selection().bounds();
            return QRect(b.x, b.y, b.w, b.h);
        };
        for (const QPointF p : {QPointF(-60, 50), QPointF(80, 50), QPointF(80, 150), QPointF(-60, 150), QPointF(-60, 50)}) drag(c, p, p);
        QCOMPARE(bounds(), QRect(0, 50, 80, 100));
        drag(c, {40, 100}, {140, 100});
        QCOMPARE(bounds(), QRect(40, 50, 140, 100));
        drag(c, {100, 100}, {20, 110}); // dehors de nouveau, puis une flèche
        QCOMPARE(bounds(), QRect(0, 60, 100, 100));
        QTest::keyClick(c, Qt::Key_Right, Qt::ShiftModifier);
        QCOMPARE(bounds(), QRect(0, 60, 110, 100));
        s->undo();
        s->undo();
        QCOMPARE(bounds(), QRect(40, 50, 140, 100));
        s->undo();
        QCOMPARE(bounds(), QRect(0, 50, 80, 100));
        drag(c, {40, 100}, {100, 100});
        QCOMPARE(bounds(), QRect(0, 50, 140, 100));
        // Une autre sélection de la même place ne prend rien d'ailleurs
        select(s, {0, 50, 20, 20});
        drag(c, {10, 60}, {60, 60});
        QCOMPARE(bounds(), QRect(50, 50, 20, 20));
    }

    // Sélectionner des points de données : OK en demande au moins un ; sans point pour la source, l'alerte de l'enregistrement mène à
    // leur choix (PhotoCraft #17406, #17407)
    void dataPointsNeeded408()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const auto keep = qScopeGuard([was = QSettings().value(QStringLiteral("analysis/dataPoints"))] { QSettings().setValue(QStringLiteral("analysis/dataPoints"), was); });
        bool checked = false;
        QTimer::singleShot(0, this, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* ok = dlg->findChild<QPushButton*>(QStringLiteral("ok"));
            QVERIFY(ok && ok->isEnabled());
            for (auto* box : dlg->findChildren<QCheckBox*>()) box->setChecked(false);
            QVERIFY(!ok->isEnabled());
            dlg->findChild<QCheckBox*>(QStringLiteral("dataPoint_length"))->setChecked(true);
            QVERIFY(ok->isEnabled());
            checked = true;
            ok->click();
        });
        w.command(QStringLiteral("image.analysis.selectDataPoints"))->trigger();
        QVERIFY(checked);
        w.setTool(Tool::RectMarquee);
        select(s, {30, 30, 60, 40});
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        bool alerted = false, led = false;
        QTimer::singleShot(0, this, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            alerted = true;
            QTimer::singleShot(0, this, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                led = dlg && dlg->objectName() == QLatin1String("dataPointsDialog");
                if (dlg) dlg->reject();
            });
            for (QAbstractButton* b : box->buttons())
                if (box->buttonRole(b) == QMessageBox::ActionRole) b->click();
        });
        w.command(QStringLiteral("image.analysis.recordMeasurements"))->trigger();
        QVERIFY(alerted && led);
    }

    // Lasso magnétique : le contour ouvert fait défiler la vue au bord, sans bouton (PhotoCraft #17239)
    void magneticEdgeScroll408()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 3000, 2000);
        QVERIFY(c);
        w.setTool(Tool::MagneticLasso);
        c->centerOn({1500, 1000});
        const QPointF centre(c->width() / 2., c->height() / 2.);
        const auto move = [&](QPointF p) {
            QMouseEvent e(QEvent::MouseMove, p, c->mapToGlobal(p), Qt::NoButton, Qt::NoButton, {});
            QApplication::sendEvent(c, &e);
        };
        const QPointF at = c->toDoc(centre);
        QEnterEvent in(centre, centre, c->mapToGlobal(centre));
        QApplication::sendEvent(c, &in);
        move({c->width() - 2., c->height() / 2.});
        QTest::qWait(150);
        QCOMPARE(c->toDoc(centre), at);
        move(centre);
        drag(c, at, at);
        QCOMPARE(c->magneticAnchors(), size_t(1));
        move({c->width() - 2., c->height() / 2.});
        QTRY_VERIFY(c->toDoc(centre).x() > at.x() + 1);
        QTest::keyClick(c, Qt::Key_Escape);
    }

    // Recadrage de perspective : dès le deuxième coin, l'aperçu suit le pointeur avec sa grille (PhotoCraft #11804)
    void perspectiveCropPreview408()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        w.setTool(Tool::PerspectiveCrop);
        const auto move = [&](QPointF doc) {
            const QPointF p = c->fromDoc(doc);
            QEnterEvent in(p, p, c->mapToGlobal(p));
            QApplication::sendEvent(c, &in);
            QMouseEvent e(QEvent::MouseMove, p, c->mapToGlobal(p), Qt::NoButton, Qt::NoButton, {});
            QApplication::sendEvent(c, &e);
        };
        const auto grey = [&](QPointF doc) {
            const QImage shot = c->grab().toImage();
            return qGray(shot.pixel((c->fromDoc(doc) * shot.devicePixelRatio()).toPoint())) < 200;
        };
        drag(c, {40, 40}, {40, 40});
        move({150, 150});
        QVERIFY(!grey({350, 250}));
        drag(c, {240, 45}, {240, 45});
        move({150, 200});
        QVERIFY(grey({350, 250}) && grey({60, 180}) && !c->perspectiveQuad());
        move({60, 200});
        QVERIFY(!grey({62, 183}));
        drag(c, {230, 210}, {230, 210});
        move({50, 200});
        QVERIFY(grey({350, 250}) && !grey({72, 183}) && !c->perspectiveQuad());
        drag(c, {50, 200}, {50, 200});
        QVERIFY(c->perspectiveQuad());
    }

    // Trait avec Maj : sur l'axe à 30° ou moins, sinon la diagonale au plus petit des deux écarts (PhotoCraft #13243)
    void lineShiftSnap408()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 800, 600);
        QVERIFY(c);
        w.setTool(Tool::Line);
        const std::pair<QPointF, QPointF> cases[] = {{{600, 400}, {600, 300}}, {{600, 480}, {580, 480}}, {{600, 520}, {600, 500}}, {{300, 420}, {300, 400}}, {{450, 500}, {400, 500}}};
        for (const auto& [to, want] : cases) {
            drag(c, {400, 300}, to, Qt::ShiftModifier);
            const img::Layer* l = c->session()->doc().activeLayer();
            QVERIFY(l && l->shape && l->vmask);
            const auto b = l->vmask->path.controlBounds();
            QVERIFY(b);
            const double dx = std::abs(want.x() - 400), dy = std::abs(want.y() - 300);
            QVERIFY2(std::abs((*b)[2] - (*b)[0] - dx) <= 2 && std::abs((*b)[3] - (*b)[1] - dy) <= 2,
                     qPrintable(QStringLiteral("%1 x %2, attendu %3 x %4").arg((*b)[2] - (*b)[0]).arg((*b)[3] - (*b)[1]).arg(dx).arg(dy)));
            c->session()->undo();
        }
    }

    // Outils de forme en mode Tracé : Créer Sélection, Masque ou Forme, grisés sans tracé (PhotoCraft #13582)
    void shapeMakeButtons408()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.tools().shape.mode = ToolState::ShapeMode::Path;
        w.setTool(Tool::Triangle);
        auto* shape = shown<QPushButton>(w, "shapeMakeShape");
        auto* selection = shown<QPushButton>(w, "shapeMakeSelection");
        QVERIFY(shape && selection && !shape->isEnabled() && !selection->isEnabled());
        drag(c, {50, 50}, {150, 150});
        QCOMPARE(s->paths().size(), size_t(1));
        QTRY_VERIFY(shape->isEnabled() && selection->isEnabled());
        const int layers = s->doc().layerCount();
        shape->click();
        QCOMPARE(s->doc().layerCount(), layers + 1);
        QVERIFY(s->doc().activeLayer()->shape);
        w.tools().shape.mode = ToolState::ShapeMode::Shape;
        w.setTool(Tool::Rectangle);
        QVERIFY(!shown<QPushButton>(w, "shapeMakeShape"));
    }

    // Deux documents à l'écran : le cadre du Recadrage sur le document actif seulement (PhotoCraft #18368)
    void cropFrameActiveOnly408()
    {
        MainWindow w;
        CanvasWidget* a = open(w);
        QVERIFY(a);
        w.setTool(Tool::Crop);
        const QImage framed = a->grab().toImage();
        CanvasWidget* b = w.newDocument(400, 300, true);
        QVERIFY(b != a);
        const QImage bare = a->grab().toImage();
        QVERIFY(framed != bare);
        w.setTool(Tool::Hand);
        QCOMPARE(a->grab().toImage(), bare);
    }

    // Échantillonnage de couleur : à côté d'un point, les lignes de son menu sont grisées (PhotoCraft #11733)
    void samplerMenuGreyed408()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        w.setTool(Tool::ColorSampler);
        drag(c, {60, 60}, {60, 60});
        QCOMPARE(c->session()->samplers().size(), size_t(1));
        const auto on = w.canvasContextItems({60, 60}), off = w.canvasContextItems({250, 200});
        QCOMPARE(off.size(), on.size());
        QVERIFY(on.front().enabled && !off.front().enabled);
        for (const auto& i : off) QVERIFY(!i.enabled || i.label.isEmpty());
    }

    // Un repère garde la couleur des préférences de sa création (PhotoCraft #18988)
    void guideKeepsColor408()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const auto prefer = [&](QColor color) {
            ViewExtras e = c->extras();
            e.prefs.guideColor = color;
            c->setExtras(e);
        };
        prefer(QColor(255, 74, 74));
        s->addGuide({true, 100, std::nullopt}, QStringLiteral("Nouveau repère"));
        prefer(QColor(74, 255, 74));
        auto more = s->doc().guides;
        more.push_back({true, 200, std::nullopt});
        s->setGuides(more, QStringLiteral("Nouvelle disposition de repères"));
        const auto& g = s->doc().guides;
        QCOMPARE(g.size(), size_t(2));
        QVERIFY(g[0].color && g[0].color->r == 255 && g[0].color->g == 74);
        QVERIFY(g[1].color && g[1].color->r == 74 && g[1].color->g == 255);
        s->undo();
        QVERIFY(s->doc().guides.size() == 1 && s->doc().guides[0].color->r == 255);
        // Sur un plan de travail, la couleur des repères de plan de travail reste la sienne ; un repère ancien ne change pas
        s->setGuides({{true, 50, std::nullopt}}, QString());
        s->setGuides({{true, 50, std::nullopt}, {false, 80, std::nullopt}}, QStringLiteral("Nouveau repère"));
        QVERIFY(!s->doc().guides[0].color && s->doc().guides[1].color);
    }

    // Plume : Annuler après la fin d'un tracé le rend à la Plume, puis en ôte les points ; Rétablir le finit (PhotoCraft #6619)
    void penUndoResumes408()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.tools().penShape = false;
        w.setTool(Tool::Pen);
        const auto click = [&](QPointF p) { drag(c, p, p); };
        const auto knots = [&](size_t sub = 0) { return s->paths().empty() || s->paths()[0].path.subpaths.size() <= sub ? size_t(0) : s->paths()[0].path.subpaths[sub].knots.size(); };
        for (const QPointF p : {QPointF(50, 50), QPointF(150, 60), QPointF(140, 160)}) click(p);
        click({50, 50});
        QVERIFY(s->paths()[0].path.subpaths[0].closed);
        QCOMPARE(c->penSubpath(), -1);
        s->undo();
        QVERIFY(!s->paths()[0].path.subpaths[0].closed);
        QCOMPARE(c->penSubpath(), 0);
        click({60, 170});
        QCOMPARE(knots(), size_t(4));
        QCOMPARE(s->paths()[0].path.subpaths.size(), size_t(1));
        // Fini par Entrée : la première annulation ôte le dernier point, le suivant s'ajoute au même tracé
        QTest::keyClick(c, Qt::Key_Return);
        QCOMPARE(c->penSubpath(), -1);
        s->undo();
        QCOMPARE(knots(), size_t(3));
        QCOMPARE(c->penSubpath(), 0);
        s->redo();
        QCOMPARE(knots(), size_t(4));
        QCOMPARE(c->penSubpath(), -1);
        s->undo();
        s->undo();
        QCOMPARE(knots(), size_t(2));
        click({200, 200});
        QCOMPARE(knots(), size_t(3));
        QCOMPARE(s->paths()[0].path.subpaths.size(), size_t(1));
        // Avec un autre outil, rien n'est rendu
        QTest::keyClick(c, Qt::Key_Return);
        w.setTool(Tool::Move);
        s->undo();
        QCOMPARE(c->penSubpath(), -1);
    }

    // Un échantillonnage posé ouvre le panneau Informations fermé ; le onzième lève une alerte (PhotoCraft #11745, #11743)
    void samplerInfoAndLimit408()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const QAction* info = w.command(QStringLiteral("window.panel.info"));
        QVERIFY(info && !info->isChecked());
        w.setTool(Tool::ColorSampler);
        drag(c, {60, 60}, {60, 60});
        QCOMPARE(s->samplers().size(), size_t(1));
        QVERIFY(info->isChecked());
        std::vector<QPoint> full;
        for (int i = 0; i < Session::kMaxSamplers; ++i) full.emplace_back(20 + i * 20, 20);
        s->setSamplers(full);
        drag(c, {200, 200}, {200, 200});
        QCOMPARE(s->samplers(), full);
        auto* box = c->findChild<QMessageBox*>(QStringLiteral("samplerLimit"));
        QVERIFY(box && box->isVisible());
        box->button(QMessageBox::Ok)->click();
    }

    // Un repère sur le bord de la sélection ne cache pas ses pointillés (PhotoCraft #10671)
    void antsOverGuides408()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.setTool(Tool::Hand);
        select(s, {100, 60, 120, 120});
        s->addGuide({true, 100, img::Rgba8{255, 0, 255, 255}}, QStringLiteral("Nouveau repère"));
        const QImage shot = c->grab().toImage();
        const double k = shot.devicePixelRatio();
        const auto pink = [&](double doc) {
            const QPoint p = (c->fromDoc({100, doc}) * k).toPoint();
            for (int dx = -1; dx <= 1; ++dx)
                if (shot.pixelColor(p.x() + dx, p.y()) == QColor(255, 0, 255)) return true;
            return false;
        };
        int beside = 0, along = 0;
        for (int y = 0; y < 40; ++y) beside += pink(10 + y), along += pink(80 + y);
        QCOMPARE(beside, 40);
        QCOMPARE(along, 0);
    }
};

static const UiTestsIn<UiTest408ObjetsA> registered;

#include "test_408_objetsa.moc"

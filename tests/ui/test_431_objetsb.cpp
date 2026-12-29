#include "common.h"
#include "icons.h"

// Règles reprises de PhotoCraft : poignées et aperçu de la transformation, règles, grille de pixels, molette, pas du recadrage,
// Couper et Copier pendant la saisie d'un texte, méthodes de saisie, sélection à formes géométriques, vignettes des tracés, icône
class UiTest431ObjetsB : public UiTests {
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

    static QDoubleSpinBox* field(MainWindow& w, const char* name)
    {
        for (auto* f : w.findChild<OptionsBar*>()->findChildren<QDoubleSpinBox*>(QLatin1String(name)))
            if (f->isVisible()) return f;
        return nullptr;
    }

    static void type(QDoubleSpinBox* f, const QString& text)
    {
        f->setFocus();
        f->selectAll();
        QTest::keyClicks(f, text);
        QTest::keyClick(f, Qt::Key_Return);
    }

    // Sans magnétisme : les poignées vont exactement où on les tire
    static CanvasWidget* loose(MainWindow& w)
    {
        CanvasWidget* c = blue(w);
        auto extras = c->extras();
        extras.snap = false;
        c->setExtras(extras);
        w.setTool(Tool::Move);
        return c;
    }

    static bool near(QPointF a, QPointF b, double by = 0.6) { return std::hypot(a.x() - b.x(), a.y() - b.y()) < by; }

    static bool corners(const std::optional<std::array<QPointF, 4>>& q, std::array<QPointF, 4> want)
    {
        if (!q) return false;
        for (size_t i = 0; i < 4; ++i)
            if (!near((*q)[i], want[i])) return qWarning() << i << (*q)[i] << want[i], false;
        return true;
    }

    static QColor shot(const QImage& image, CanvasWidget* c, QPointF doc) { return image.pixelColor((c->viewRotation().map(c->fromDoc(doc)) * image.devicePixelRatio()).toPoint()); }

    static void wheel(QWidget* c, int notch, Qt::KeyboardModifiers mods, QPoint pixels = {})
    {
        const QPointF p(100, 100);
        QWheelEvent e(p, c->mapToGlobal(p), pixels, {0, notch}, Qt::NoButton, mods, Qt::NoScrollPhase, false);
        QApplication::sendEvent(c, &e);
    }

    // Un texte de point ouvert en saisie, qui contient ces mots
    static CanvasWidget* typing(MainWindow& w, const QString& words)
    {
        CanvasWidget* c = w.newDocument(400, 300, true);
        c->fitToWindow();
        w.setTool(Tool::Type);
        w.tools().text.size = 30;
        QTest::mouseClick(c, Qt::LeftButton, {}, at(c, {60, 120}));
        QTest::keyClicks(c, words);
        return c;
    }

    static QVariant asked(CanvasWidget* c, Qt::InputMethodQuery query)
    {
        QInputMethodQueryEvent e(query);
        QApplication::sendEvent(c, &e);
        return e.value(query);
    }

    static void compose(CanvasWidget* c, const QString& preedit, const QString& commit = {})
    {
        QInputMethodEvent e(preedit, {});
        if (!commit.isEmpty()) e.setCommitString(commit);
        QApplication::sendEvent(c, &e);
    }

private slots:
    // Vue tournée ou retournée : les règles restent en haut et à gauche de la fenêtre, on en tire un repère là où il se voit
    // (PhotoCraft #1835, #3233)
    void rulersOfTurnedView()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = blue(w);
        w.setTool(Tool::Move);
        auto extras = c->extras();
        extras.rulers = extras.guides = true;
        extras.snap = false;
        c->setExtras(extras);
        Session* s = c->session();
        const auto pull = [&](QPoint from, QPoint to) {
            QTest::mousePress(c, Qt::LeftButton, {}, from);
            slide(c, (from + to) / 2);
            slide(c, to);
            QTest::mouseRelease(c, Qt::LeftButton, {}, to);
        };
        c->setViewFlipped(true);
        QCOMPARE(s->doc().guides.size(), size_t(0));
        pull({5, c->height() / 2}, at(c, {300, 150}));
        QCOMPARE(s->doc().guides.size(), size_t(1));
        QVERIFY(s->doc().guides[0].vertical && std::abs(s->doc().guides[0].position - 300) < 1);
        pull(at(c, {300, 150}), {4, c->height() / 2});
        QCOMPARE(s->doc().guides.size(), size_t(0)); // ramené sur la règle qu'on voit : supprimé
        c->setViewFlipped(false);
        c->setViewAngle(180);
        pull({c->width() / 2, 5}, at(c, {200, 220}));
        QCOMPARE(s->doc().guides.size(), size_t(1));
        QVERIFY(!s->doc().guides[0].vertical && std::abs(s->doc().guides[0].position - 220) < 1);
        c->setViewAngle(0);
        s->setUnsaved(false);
    }

    // La grille de pixels : claire sur un pixel sombre, sombre sur un clair, rien sur un pixel vide (PhotoCraft #1491, #2990)
    void pixelGridFollowsPixels()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(60, 40, true);
        Session* s = c->session();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 60, 40}, {255, 255, 255, 255});
        s->doc().activeLayer()->pixels.fillRect({20, 10, 10, 10}, {0, 0, 0, 255});
        s->doc().activeLayer()->pixels.fillRect({30, 10, 10, 10}, {0, 0, 0, 0});
        s->commit(QStringLiteral("Essai"));
        w.setTool(Tool::Hand);
        c->zoomTo(16, c->fromDoc({30, 20}));
        auto extras = c->extras();
        extras.pixelGrid = false;
        c->setExtras(extras);
        const auto picture = [&] {
            QApplication::processEvents();
            return c->grab().toImage();
        };
        const QImage without = picture();
        extras.pixelGrid = true;
        c->setExtras(extras);
        const QImage with = picture();
        const auto change = [&](QPointF doc) { // sur le bord gauche d'un pixel, à mi-hauteur
            int least = 0, most = 0;
            for (int dx = -1; dx <= 1; ++dx) {
                const QPoint p = c->fromDoc(doc).toPoint() + QPoint(dx, 0);
                const int d = with.pixelColor(p).lightness() - without.pixelColor(p).lightness();
                least = std::min(least, d), most = std::max(most, d);
            }
            return std::pair(least, most);
        };
        const auto dark = change({25, 15.5}), light = change({15, 15.5}), empty = change({35, 15.5});
        QVERIFY2(dark.first == 0 && dark.second > 40, qPrintable(QStringLiteral("%1 %2").arg(dark.first).arg(dark.second)));
        QVERIFY2(light.first < -25 && light.second == 0, qPrintable(QStringLiteral("%1 %2").arg(light.first).arg(light.second)));
        QCOMPARE(empty, std::pair(0, 0));
        s->setUnsaved(false);
    }

    // Annuler et Rétablir pendant un recadrage ne vont pas au-delà des pas du cadre (PhotoCraft #7730)
    void cropStepsKeepTheDocument()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = blue(w);
        Session* s = c->session();
        w.setTool(Tool::Crop);
        const int index = s->history().index();
        QAction *undo = w.command(QStringLiteral("edit.undo")), *redo = w.command(QStringLiteral("edit.redo"));
        drag(c, {{60, 50}, {140, 110}, {220, 150}});
        QTRY_VERIFY(undo->isEnabled() && !redo->isEnabled());
        while (c->canStepCrop(-1)) undo->trigger();
        QTRY_VERIFY(redo->isEnabled() && !undo->isEnabled());
        undo->trigger();
        QCOMPARE(s->history().index(), index);
        redo->trigger();
        QVERIFY(c->canStepCrop(-1));
        QCOMPARE(s->history().index(), index);
        c->cancelCrop();
        QTRY_VERIFY(undo->isEnabled()); // le document, de nouveau
        s->setUnsaved(false);
    }

    // La molette grossit de 10 % par cran ; Maj avec une souris défile d'une page (PhotoCraft #293, #12029)
    void wheelNotches()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(3000, 3000, true);
        const bool before = w.tools().wheelZooms;
        const auto back = qScopeGuard([&] { w.tools().wheelZooms = before; });
        w.tools().wheelZooms = false;
        c->zoomTo(1, QPointF());
        wheel(c, 120, Qt::AltModifier);
        QVERIFY(std::abs(c->zoom() - 1.1) < 1e-9);
        wheel(c, -120, Qt::AltModifier);
        QVERIFY(std::abs(c->zoom() - 1) < 1e-9);
        const QPointF from = c->fromDoc({1500, 1500});
        wheel(c, -120, Qt::ShiftModifier);
        QVERIFY(near(c->fromDoc({1500, 1500}), from - QPointF(0, c->height() - 16), 1.1));
        wheel(c, 120, Qt::ShiftModifier);
        QVERIFY(near(c->fromDoc({1500, 1500}), from, 1.1));
        wheel(c, -120, Qt::ShiftModifier, {0, -30}); // un pavé tactile garde son défilement fin
        QVERIFY(std::abs(c->fromDoc({1500, 1500}).y() - from.y()) < 200);
    }

    // L'aperçu de la transformation s'arrête au bord du document (PhotoCraft #2027)
    void transformPreviewStopsAtTheCanvas()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = loose(w);
        c->zoomTo(1, QPointF());
        c->fitToWindow();
        c->zoomTo(c->zoom() / 2, c->fromDoc({200, 150}));
        QVERIFY(c->beginTransform());
        drag(c, {{130, 100}, {60, 100}, {0, 100}}); // le calque à cheval sur le bord gauche
        QApplication::processEvents();
        const QImage image = c->grab().toImage();
        const auto blueAt = [&](QPointF doc) {
            const QColor k = shot(image, c, doc);
            return k.blue() > 200 && k.red() < 60;
        };
        QVERIFY(blueAt({12, 108}));
        QVERIFY(!blueAt({-12, 108}));
        c->cancelTransform();
        c->session()->setUnsaved(false);
    }

    // Édition › Couper, Copier et Sélection › Tout pendant la saisie portent sur le texte, qui reste ouvert (PhotoCraft #1448, #2893)
    void menuActsOnTypedText()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = typing(w, QStringLiteral("Bonjour"));
        QVERIFY(c->isEditingText());
        QAction *cut = w.command(QStringLiteral("edit.cut")), *copy = w.command(QStringLiteral("edit.copy")), *all = w.command(QStringLiteral("select.all"));
        QTRY_VERIFY(!cut->isEnabled() && !copy->isEnabled());
        all->trigger();
        QVERIFY(c->isEditingText());
        QVERIFY(c->hasTextSelection() && !c->session()->doc().hasSelection());
        QTRY_VERIFY(cut->isEnabled() && copy->isEnabled());
        copy->trigger();
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("Bonjour"));
        QCOMPARE(c->editedText(), QStringLiteral("Bonjour"));
        cut->trigger();
        QVERIFY(c->isEditingText());
        QCOMPARE(c->editedText(), QString());
        c->textUndo();
        QCOMPARE(c->editedText(), QStringLiteral("Bonjour"));
        c->cancelText();
        c->session()->setUnsaved(false);
    }

    // Une méthode de saisie compose dans le texte ; la composition ne fait qu'un pas, abandonnée elle n'en laisse aucun
    // (PhotoCraft #101, #1381)
    void composedTextShows()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = typing(w, QStringLiteral("ab"));
        QTest::keyClick(c, Qt::Key_Left);
        compose(c, QStringLiteral("に"));
        QCOMPARE(c->editedText(), QStringLiteral("aにb"));
        compose(c, QStringLiteral("にほ"));
        QCOMPARE(c->editedText(), QStringLiteral("aにほb"));
        QCOMPARE(asked(c, Qt::ImSurroundingText).toString(), QStringLiteral("aにほb"));
        QCOMPARE(asked(c, Qt::ImCursorPosition).toInt(), 3);
        compose(c, {}, QStringLiteral("日本"));
        QCOMPARE(c->editedText(), QStringLiteral("a日本b"));
        c->textUndo();
        QCOMPARE(c->editedText(), QStringLiteral("ab"));
        c->textRedo();
        QCOMPARE(c->editedText(), QStringLiteral("a日本b"));
        c->textUndo();
        // Abandonnée : le texte d'avant ; vide sans composition : rien ne change
        compose(c, QStringLiteral("x"));
        compose(c, {});
        QCOMPARE(c->editedText(), QStringLiteral("ab"));
        compose(c, {});
        QCOMPARE(c->editedText(), QStringLiteral("ab"));
        c->textUndo();
        QVERIFY(c->editedText() != QStringLiteral("ab")); // le pas d'avant, sans pas vide entre les deux
        c->cancelText();
        c->session()->setUnsaved(false);
    }

    // Un côté de la boîte emporte l'autre axe dans la même proportion ; Maj, ou le lien ouvert, n'étire que le sien (PhotoCraft #1873)
    void sideHandlesKeepProportions()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = loose(w);
        const auto pull = [&](QPointF from, QPointF to, Qt::KeyboardModifiers mods, bool link) {
            c->beginTransform();
            w.tools().transform.link = link;
            drag(c, {from, to}, mods);
            const TransformState& t = w.tools().transform;
            const QRectF box = QPolygonF({t.map(t.box.topLeft()), t.map(t.box.bottomRight())}).boundingRect();
            c->cancelTransform();
            return box;
        };
        const auto same = [](QRectF a, QRectF b) { return near(a.topLeft(), b.topLeft()) && near(a.bottomRight(), b.bottomRight()) ? true : (qWarning() << a << b, false); };
        QVERIFY(same(pull({160, 100}, {190, 100}, {}, true), {100, 70, 90, 60}));
        QVERIFY(same(pull({160, 100}, {190, 100}, Qt::ShiftModifier, true), {100, 80, 90, 40}));
        QVERIFY(same(pull({160, 100}, {190, 100}, {}, false), {100, 80, 90, 40}));
        QVERIFY(same(pull({160, 100}, {190, 100}, Qt::ShiftModifier, false), {100, 70, 90, 60}));
        QVERIFY(same(pull({130, 120}, {130, 160}, {}, true), {70, 80, 120, 80}));
        QVERIFY(same(pull({160, 100}, {175, 100}, Qt::AltModifier, true), {85, 70, 90, 60})); // autour du point de référence
    }

    // Une boîte déformée se met à l'échelle comme une autre : un coin ou un côté tiré sans touche garde sa forme (PhotoCraft #11096)
    void distortedBoxScales()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = loose(w);
        QVERIFY(c->beginTransform());
        w.tools().transform.link = true;
        TransformState& t = w.tools().transform;
        t.makeQuad();
        const std::array<QPointF, 4> slanted{QPointF(120, 80), QPointF(180, 80), QPointF(160, 120), QPointF(100, 120)};
        t.quad = slanted;
        c->warpChanged();
        drag(c, {{160, 120}, {180, 160}}); // le long de la diagonale : 1,5 depuis (120, 80)... jusqu'à deux fois la hauteur
        QVERIFY(t.quad);
        // Le parallélogramme reste semblable : mêmes directions, même rapport
        const auto side = [&](size_t a, size_t b) { return (*t.quad)[b] - (*t.quad)[a]; };
        QVERIFY(near((*t.quad)[0], {120, 80}));
        const double k = side(0, 1).x() / 60;
        QVERIFY(k > 1.5);
        QVERIFY(near(side(0, 1), QPointF(60, 0) * k) && near(side(0, 3), QPointF(-20, 40) * k));
        t.quad = slanted;
        drag(c, {{170, 100}, {200, 100}}, Qt::ShiftModifier); // le côté droit seul, étiré le long de la largeur
        QVERIFY(corners(t.quad, {QPointF(120, 80), QPointF(210, 80), QPointF(190, 120), QPointF(100, 120)}));
        t.quad = slanted;
        drag(c, {{170, 100}, {200, 100}}); // et avec l'autre axe, autour du milieu
        QVERIFY(corners(t.quad, {QPointF(125, 70), QPointF(215, 70), QPointF(185, 130), QPointF(95, 130)}));
        c->cancelTransform();
    }

    // Torsion : un coin s'arrête avant que la boîte se replie sur elle-même (PhotoCraft #1323)
    void distortCornerStopsBeforeFolding()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = loose(w);
        QVERIFY(c->beginTransform(CanvasWidget::TransformMode::Distort));
        drag(c, {{100, 80}, {150, 118}}); // au-delà de la diagonale opposée
        const TransformState& t = w.tools().transform;
        QVERIFY(t.quad);
        const QPointF p = (*t.quad)[0];
        // Sur le chemin du pointeur, juste avant la diagonale (160, 80)–(100, 120)
        QVERIFY(std::abs((p.y() - 80) / (p.x() - 100) - 38. / 50) < 0.03);
        const double before = (p.x() - 160) * 40 + (p.y() - 80) * 60;
        QVERIFY2(before < 0 && before > -40, qPrintable(QString::number(before)));
        QVERIFY(t.homography());
        c->cancelTransform();
    }

    // Côtés : libres en Torsion, le long d'eux-mêmes en Perspective et avec Ctrl et Maj ; Ctrl et Alt bougent aussi l'opposé
    // (PhotoCraft #10085)
    void sidesOfDistortAndPerspective()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = loose(w);
        const TransformState& t = w.tools().transform;
        QVERIFY(c->beginTransform(CanvasWidget::TransformMode::Distort));
        drag(c, {{130, 80}, {150, 60}});
        QVERIFY(corners(t.quad, {QPointF(120, 60), QPointF(180, 60), QPointF(160, 120), QPointF(100, 120)}));
        c->cancelTransform();
        QVERIFY(c->beginTransform(CanvasWidget::TransformMode::Perspective));
        drag(c, {{130, 80}, {150, 60}});
        QVERIFY(corners(t.quad, {QPointF(120, 80), QPointF(180, 80), QPointF(160, 120), QPointF(100, 120)}));
        c->cancelTransform();
        QVERIFY(c->beginTransform());
        drag(c, {{130, 80}, {150, 60}}, Qt::ControlModifier | Qt::ShiftModifier);
        QVERIFY(near(t.map({100, 80}), {120, 80}) && near(t.map({160, 80}), {180, 80}) && near(t.map({100, 120}), {100, 120}));
        c->cancelTransform();
        QVERIFY(c->beginTransform());
        w.tools().transform.makeQuad();
        drag(c, {{130, 80}, {150, 60}}, Qt::ControlModifier | Qt::AltModifier);
        QVERIFY(corners(t.quad, {QPointF(120, 60), QPointF(180, 60), QPointF(140, 140), QPointF(80, 140)}));
        c->cancelTransform();
    }

    // Ctrl + clic sur la vignette d'un tracé : Maj ajoute sa forme à la sélection, Alt la soustrait, les deux gardent l'intersection
    // (PhotoCraft #3449)
    void pathThumbnailsCombine()
    {
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(100, 80, true)->session();
        s->combineSelection(img::Mask::rect(100, 80, {10, 10, 40, 20}), img::Mask::Op::Replace, QStringLiteral("Essai"));
        QVERIFY(s->workPathFromSelection(0.5));
        PathsPanel panel;
        panel.setSession(s);
        panel.resize(260, 300);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        QListWidget* list = panel.list();
        QVERIFY(list->count() == 1 && !list->item(0)->icon().isNull());
        const auto click = [&](Qt::KeyboardModifiers mods) {
            s->combineSelection(img::Mask::rect(100, 80, {30, 10, 40, 20}), img::Mask::Op::Replace, QStringLiteral("Essai"));
            QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::ControlModifier | mods, QPoint(10, list->visualItemRect(list->item(0)).center().y()));
            return s->doc().hasSelection() ? s->doc().selection().bounds() : img::Rect{};
        };
        QCOMPARE(click({}), (img::Rect{10, 10, 40, 20}));
        QCOMPARE(click(Qt::ShiftModifier), (img::Rect{10, 10, 60, 20}));
        QCOMPARE(click(Qt::AltModifier), (img::Rect{50, 10, 20, 20}));
        QCOMPARE(click(Qt::ShiftModifier | Qt::AltModifier), (img::Rect{30, 10, 20, 20}));
        s->setUnsaved(false);
    }

    // Rectangle de sélection : Maj fait un carré du plus petit côté du tracé, dès l'appui quand rien n'est sélectionné ; avec une
    // sélection, la touche de l'appui choisit l'opération, puis agit si on la reprend (PhotoCraft #16790)
    void marqueeSquares()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        c->fitToWindow();
        auto extras = c->extras();
        extras.snap = false;
        c->setExtras(extras);
        w.setTool(Tool::RectMarquee);
        w.tools().selectionSettings().style = {};
        const img::Document& d = c->session()->doc();
        const auto near = [&](img::Rect want) {
            const img::Rect r = d.selection().bounds();
            const bool ok = std::abs(r.x - want.x) < 2 && std::abs(r.y - want.y) < 2 && std::abs(r.w - want.w) < 2 && std::abs(r.h - want.h) < 2 && (want.w != want.h || r.w == r.h);
            if (!ok) qWarning() << r.x << r.y << r.w << r.h;
            return ok;
        };
        drag(c, {{100, 100}, {150, 120}, {300, 150}}, Qt::ShiftModifier);
        QVERIFY(near({100, 100, 50, 50}));
        // Une sélection existe : Maj l'ajoute, sans carré ; relâchée et reprise, un carré
        drag(c, {{100, 200}, {150, 220}, {300, 250}}, Qt::ShiftModifier);
        QVERIFY(near({100, 100, 200, 150}));
        c->session()->deselect();
        drag(c, {{100, 100}, {110, 110}}, {});
        QTest::mousePress(c, Qt::LeftButton, Qt::ShiftModifier, at(c, {200, 200}));
        move(c, {210, 210}, Qt::ShiftModifier);
        move(c, {300, 230}, {});
        move(c, {300, 230}, Qt::ShiftModifier);
        QTest::mouseRelease(c, Qt::LeftButton, Qt::ShiftModifier, at(c, {300, 230}));
        QVERIFY(near({100, 100, 130, 130}));
        // Alt dès l'appui, sans sélection : à partir du centre
        c->session()->deselect();
        drag(c, {{200, 150}, {210, 160}, {240, 170}}, Qt::AltModifier);
        QVERIFY(near({160, 130, 80, 40}));
        // Proportionnel : le plus grand cadre qui tient dans le tracé (PhotoCraft #18142)
        c->session()->deselect();
        w.tools().selectionSettings().style = {RectStyle::FixedRatio, 2, 1, 64, 64};
        drag(c, {{100, 100}, {150, 120}, {300, 150}});
        QVERIFY(near({100, 100, 100, 50}));
        w.tools().selectionSettings().style = {};
        c->session()->setUnsaved(false);
    }

    // La boîte du Déplacement basé sur le contenu suit la même règle (PhotoCraft #1873)
    void contentMoveBoxSides()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(320, 220, true);
        c->fitToWindow();
        w.setTool(Tool::ContentAwareMove);
        c->session()->combineSelection(img::Mask::rect(320, 220, {40, 40, 40, 20}), img::Mask::Op::Replace, QStringLiteral("Essai"));
        QVERIFY(c->beginContentMoveBox({60, 30}));
        drag(c, {{140, 80}, {160, 80}});
        QVERIFY(c->contentMoveBox() && std::abs(c->contentMoveBox()->scaleX - 1.5) < 0.05 && std::abs(c->contentMoveBox()->scaleY - 1.5) < 0.05);
        drag(c, {{160, 80}, {180, 80}}, Qt::ShiftModifier);
        QVERIFY(c->contentMoveBox() && std::abs(c->contentMoveBox()->scaleX - 2) < 0.05 && std::abs(c->contentMoveBox()->scaleY - 1.5) < 0.05);
        QTest::keyClick(c, Qt::Key_Escape);
        c->session()->setUnsaved(false);
    }

    // Sélection de tranche a son icône, un couteau et un pointeur : ce n'est pas celle de l'outil Tranche (PhotoCraft #7859)
    void sliceSelectIcon()
    {
        const QString knife = QString::fromLatin1(toolInfo(Tool::Slice).icon), select = QString::fromLatin1(toolInfo(Tool::SliceSelect).icon);
        QVERIFY(knife != select);
        const QImage a = icons::get(knife).pixmap(24, 24).toImage(), b = icons::get(select).pixmap(24, 24).toImage();
        QVERIFY(!b.isNull());
        QVERIFY(a != b);
        bool drawn = false;
        for (int y = 0; y < b.height(); ++y)
            for (int x = 0; x < b.width(); ++x) drawn |= qAlpha(b.pixel(x, y)) > 128;
        QVERIFY(drawn);
    }
};

static const UiTestsIn<UiTest431ObjetsB> registered;
#include "test_431_objetsb.moc"

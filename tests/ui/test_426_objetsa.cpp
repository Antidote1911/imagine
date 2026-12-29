#include "common.h"

class UiTest426ObjetsA : public UiTests {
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

    static QAction* cmd(MainWindow& w, const char* id) { return w.command(QLatin1String(id)); }
    static void rightClick(CanvasWidget* c, QPointF at)
    {
        QContextMenuEvent e(QContextMenuEvent::Mouse, at.toPoint(), c->mapToGlobal(at.toPoint()));
        QApplication::sendEvent(c, &e);
    }
    static QPolygonF box(MainWindow& w)
    {
        const TransformState& t = w.tools().transform;
        QPolygonF out;
        for (const QPointF& p : {t.box.topLeft(), t.box.topRight(), t.box.bottomRight(), t.box.bottomLeft()}) {
            const QPointF q = t.map(p);
            out << QPointF(std::round(q.x() * 100) / 100, std::round(q.y() * 100) / 100);
        }
        return out;
    }
    static void block(Session* s, const QString& name, img::Rect r)
    {
        addLayer(s, name);
        s->doc().activeLayer()->pixels.fillRect(r, {255, 0, 0, 255});
        s->commitText(name);
    }
    static QString picked(const QString& face, bool style) { return face.section(QLatin1Char('\t'), style ? 1 : 0, style ? 1 : 0); }

private slots:
    // Haut et Bas dans un champ de la barre : un pas, dix avec Maj depuis la valeur telle quelle ; rien avec Ctrl ni les touches
    // de page (PhotoCraft #16807, #16811)
    void arrowsStepBarFields426()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        w.setTool(Tool::RectMarquee);
        QDoubleSpinBox* feather = nullptr;
        for (auto* f : w.findChild<OptionsBar*>()->findChildren<QDoubleSpinBox*>(QStringLiteral("selectionFeather")))
            if (f->isVisible()) feather = f;
        QVERIFY(feather);
        const auto press = [](QAbstractSpinBox* f, Qt::Key key, Qt::KeyboardModifiers m = {}) { QTest::keyClick(f, key, m); };
        feather->setValue(5.3);
        feather->setFocus();
        press(feather, Qt::Key_Up);
        QCOMPARE(feather->value(), 5.4);
        press(feather, Qt::Key_Up, Qt::ShiftModifier);
        QCOMPARE(feather->value(), 6.4);
        press(feather, Qt::Key_Down, Qt::AltModifier);
        QCOMPARE(feather->value(), 6.3);
        press(feather, Qt::Key_Up, Qt::ControlModifier);
        press(feather, Qt::Key_PageUp);
        press(feather, Qt::Key_PageDown);
        QCOMPARE(feather->value(), 6.3);
        press(feather, Qt::Key_Down, Qt::ShiftModifier);
        QCOMPARE(feather->value(), 5.3);
        w.setTool(Tool::MagicWand);
        auto* tolerance = w.findChild<OptionsBar*>()->findChild<QSpinBox*>(QStringLiteral("wandTolerance"));
        QVERIFY(tolerance && tolerance->isVisible());
        tolerance->setValue(53);
        tolerance->setFocus();
        press(tolerance, Qt::Key_Up, Qt::ShiftModifier);
        QCOMPARE(tolerance->value(), 63);
        press(tolerance, Qt::Key_Down, Qt::ControlModifier);
        QCOMPARE(tolerance->value(), 63);
        tolerance->setValue(4);
        press(tolerance, Qt::Key_Down, Qt::ShiftModifier);
        QCOMPARE(tolerance->value(), 0); // la borne
    }

    // Taper dans le champ des polices liste les « Famille Style » qui ont tous les mots ; une ligne donne les deux d'un seul
    // état, un nom de famille entier la famille seule (PhotoCraft #17345)
    void fontSearchFindsStyles426()
    {
        using Box = TypeFields::FamilyBox;
        QString family, style;
        for (const QString& f : QFontDatabase::families())
            if (const QStringList styles = QFontDatabase::styles(f); styles.size() > 1 && !QFontDatabase::isPrivateFamily(f)) {
                for (const QString& st : styles)
                    if (st != QLatin1String("Regular") && !st.contains(QLatin1Char(' ')) && st != styles.first()) style = st;
                if (!style.isEmpty()) {
                    family = f;
                    break;
                }
            }
        if (family.isEmpty()) QSKIP("aucune famille de plusieurs styles");
        const QString typed = style.toLower() + QLatin1Char(' ') + family.toLower();
        const QStringList found = Box::foundFaces(typed);
        QVERIFY(found.contains(family + QLatin1Char('\t') + style));
        for (const QString& face : found)
            for (const QString& word : typed.split(QLatin1Char(' '))) QVERIFY(face.contains(word, Qt::CaseInsensitive));
        QVERIFY(Box::foundFaces(QStringLiteral("  ")).isEmpty() && Box::foundFaces(QStringLiteral("zzqqxx")).isEmpty());
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const int layer = addText(s, content("Bonjour"));
        w.setTool(Tool::Type);
        const auto shown = [&] { return s->doc().layer(layer).text; };
        auto* bar = static_cast<Box*>(w.findChild<OptionsBar*>()->findChild<QFontComboBox*>(QStringLiteral("textFamily")));
        Box* panel = nullptr;
        for (auto* f : w.characterPanel()->findChildren<QFontComboBox*>()) panel = static_cast<Box*>(f);
        QVERIFY(bar && panel);
        for (Box* box : {bar, panel}) {
            const int before = s->history().index();
            box->lineEdit()->selectAll();
            QTest::keyClicks(box->lineEdit(), typed);
            QCOMPARE(box->search()->model()->rowCount(), int(found.size()));
            QCOMPARE(box->search()->model()->index(0, 0).data().toString(), QString(found.first()).replace(QLatin1Char('\t'), QLatin1Char(' ')));
            QCOMPARE(s->history().index(), before); // la frappe ne change rien
            QTest::keyClick(box->lineEdit(), Qt::Key_Return);
            QCOMPARE(QString::fromStdString(shown()->family), picked(found.first(), false));
            QCOMPARE(QString::fromStdString(shown()->style), picked(found.first(), true));
            QCOMPARE(s->history().index(), before + 1);
            QVERIFY(!box->search()->popup()->isVisible());
            QCOMPARE(QSettings().value(QStringLiteral("fonts/recent")).toStringList().value(0), picked(found.first(), false));
            // Une ligne choisie dans la liste
            box->lineEdit()->selectAll();
            QTest::keyClicks(box->lineEdit(), family);
            auto* rows = box->search()->model();
            const auto at = rows->match(rows->index(0, 0), Qt::DisplayRole, family + QLatin1Char(' ') + style, 1, Qt::MatchExactly);
            QCOMPARE(at.size(), 1);
            emit box->search()->activated(at.first());
            QCOMPARE(QString::fromStdString(shown()->family), family);
            QCOMPARE(QString::fromStdString(shown()->style), style);
            box->search()->popup()->hide();
            while (s->history().index() > before) s->undo(); // la même police reprise n'ajoute pas d'étape
            QCOMPARE(QString::fromStdString(shown()->family), QString());
        }
        // Le nom de la famille en entier : la famille seule, dans son style de départ
        w.tools().setTextFamily(family);
        const std::string start = w.tools().text.style;
        w.tools().showText(*shown(), 0, 1, 1);
        bar->lineEdit()->selectAll();
        QTest::keyClicks(bar->lineEdit(), family.toLower());
        QTest::keyClick(bar->lineEdit(), Qt::Key_Return);
        QCOMPARE(QString::fromStdString(shown()->family), family);
        QCOMPARE(shown()->style, start);
    }

    // Le menu du placement d'un objet dynamique s'ouvre vers le haut, dans la Déformation aussi (PhotoCraft #27208)
    void placementMenuOpensUpward426()
    {
        MainWindow w;
        w.resize(780, 780);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(300, 300, true);
        QTRY_VERIFY(c->width() > 100);
        Session* s = c->session();
        block(s, QStringLiteral("Bloc"), {20, 20, 260, 260});
        cmd(w, "layer.smartObjects.convertToSmartObject")->trigger();
        QVERIFY(s->doc().activeLayer()->smart);
        const auto shown = [&](const QPoint& at) {
            QRect frame;
            QString first;
            QTimer::singleShot(100, &w, [&] {
                if (auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget())) {
                    frame = menu->geometry();
                    first = menu->actions().first()->text();
                    menu->close();
                }
            });
            rightClick(c, at);
            return std::pair{frame, first};
        };
        QVERIFY(c->beginTransform());
        for (const bool warp : {false, true}) {
            if (warp) {
                cmd(w, "edit.transform.warp")->trigger();
                QVERIFY(w.tools().transform.warp);
            }
            const QPoint at(c->fromDoc({150, 200}).toPoint().x(), c->height() - 6);
            const int y = c->mapToGlobal(at).y();
            const auto [frame, first] = shown(at);
            QCOMPARE(first, QStringLiteral("Placer"));
            if (frame.height() > y) QSKIP(qPrintable(QStringLiteral("menu de %1 pixels, pointeur à %2").arg(frame.height()).arg(y)));
            QCOMPARE(frame.top() + frame.height(), y);
        }
        c->cancelTransform();
        // Un calque de pixels : vers le bas, comme les autres menus
        s->undo();
        QVERIFY(c->beginTransform());
        const QPoint at = c->fromDoc({150, 30}).toPoint();
        const auto [frame, first] = shown(at);
        QVERIFY(first != QStringLiteral("Placer") && !frame.isEmpty());
        QVERIFY(frame.top() + frame.height() > c->mapToGlobal(at).y());
        c->cancelTransform();
    }

    // Dans le cadre de plusieurs calques, un paragraphe compte par sa boîte de texte et non par son encre (PhotoCraft)
    void paragraphBoxInCommonFrame426()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        block(s, QStringLiteral("Bloc"), {300, 200, 50, 40});
        const int under = s->doc().active();
        img::TextContent t = content("Un mot", 20, 30, 20);
        t.box = true;
        t.boxW = 200;
        t.boxH = 120;
        const int text = addText(s, t);
        const QRect ink = QRect(0, 0, 400, 300) & [&] {
            const img::Rect r = img::layerFrame(s->doc().layer(text));
            return QRect(r.x, r.y, r.w, r.h);
        }();
        QVERIFY(ink.height() < 60);
        s->setLayerSelection({under, text}, text);
        const QRectF frame(20, 30, 330, 210); // de la boîte au bloc
        const auto several = s->severalFrame();
        QVERIFY(several);
        QCOMPARE(QRectF(several->x, several->y, several->w, several->h), frame);
        QVERIFY(c->beginTransform());
        QCOMPARE(w.tools().transform.box, frame);
        c->cancelTransform();
        // Un demi-tour garde ce centre
        QVERIFY(s->turnLayer(img::Turn::Rotate180));
        QCOMPARE(img::contentBounds(s->doc().layer(under)), (img::Rect{20, 30, 50, 40}));
        s->undo();
        // Un texte qui sort de sa boîte : l'aperçu le montre en entier, la boîte ne change pas
        img::TextContent tall = t;
        tall.boxW = 20.4;
        tall.boxH = 20;
        s->setLayerText(text, tall);
        s->commitText(QStringLiteral("Texte"));
        QVERIFY(c->beginTransform());
        QCOMPARE(w.tools().transform.box, QRectF(20, 30, 330, 210));
        QVERIFY(QRectF(s->floatingRect()).contains(w.tools().transform.box));
        c->cancelTransform();
    }

    // Supprimer le fractionnement : actif au seul croisement de deux lignes, hors du bord (PhotoCraft #12942)
    void removeSplitNeedsCrossing426()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        block(s, QStringLiteral("Bloc"), {100, 60, 200, 180});
        QTRY_VERIFY(cmd(w, "edit.transform.warp")->isEnabled());
        cmd(w, "edit.transform.warp")->trigger();
        const TransformState& t = w.tools().transform;
        QVERIFY(t.warp && t.warp->mesh);
        QAction* remove = cmd(w, "edit.transform.removeWarpSplit");
        QTRY_VERIFY(!remove->isEnabled());
        c->setWarpGrid(3);
        const size_t nx = t.warp->mesh->nx();
        const auto pick = [&](size_t column, size_t row) {
            const img::P2 p = t.warp->mesh->points[row * nx + column];
            drag(c, {p[0], p[1]}, {p[0], p[1]});
        };
        QTRY_VERIFY(!remove->isEnabled()); // fractionnée, sans point choisi
        pick(3, 0);
        QTRY_VERIFY(!remove->isEnabled()); // sur le bord
        pick(0, 0);
        QTRY_VERIFY(!remove->isEnabled());
        pick(6, 3);
        QCOMPARE(c->warpSelectedAnchors().size(), size_t(1));
        QTRY_VERIFY(remove->isEnabled());
        remove->trigger();
        QCOMPARE(t.warp->mesh->us.size(), size_t(3));
        QCOMPARE(t.warp->mesh->vs.size(), size_t(3));
        c->cancelTransform();
    }

    // Une torsion ou une perspective ne se répète pas sur du texte modifiable, même au fond d'un groupe (PhotoCraft #19416)
    void againRefusesProjectiveOnType426()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        w.setTool(Tool::Move);
        Session* s = c->session();
        const int text = addText(s, content("Texte"));
        block(s, QStringLiteral("Bloc"), {100, 60, 100, 80});
        const int pixels = s->doc().active();
        QAction* again = cmd(w, "edit.transform.again");
        const auto shape = [&](QPointF corner) {
            s->setLayerSelection({pixels}, pixels);
            QVERIFY(c->beginTransform(CanvasWidget::TransformMode::Distort));
            QVERIFY(w.tools().transform.quad);
            (*w.tools().transform.quad)[1] += corner;
            if (corner.x() == 0) (*w.tools().transform.quad)[2] += corner; // un parallélogramme
            c->commitTransform();
            QCoreApplication::processEvents();
        };
        shape({-20, 10});
        QTRY_VERIFY(again->isEnabled());
        s->setLayerSelection({text}, text);
        QTRY_VERIFY(!again->isEnabled());
        s->setLayerSelection({text, pixels}, pixels);
        QTRY_VERIFY(!again->isEnabled());
        const int step = s->history().index();
        w.findChild<QAction*>(QStringLiteral("transformAgainCopy"))->trigger(); // sur une copie, non plus
        QCOMPARE(s->history().index(), step);
        cmd(w, "layer.groupLayers")->trigger();
        QVERIFY(s->doc().activeLayer()->group);
        QTRY_VERIFY(!again->isEnabled());
        s->undo();
        // Une rotation faite depuis se répète, elle
        s->setLayerSelection({text, pixels}, pixels);
        cmd(w, "edit.transform.rotate180")->trigger();
        QTRY_VERIFY(again->isEnabled());
        s->undo();
        // Une torsion qui reste un parallélogramme aussi
        shape({0, 12});
        s->setLayerSelection({text, pixels}, pixels);
        QTRY_VERIFY(again->isEnabled());
    }

    // Une étape d'action Transformation manuelle, jouée sur plusieurs calques avec une sélection, tourne autour du centre de la
    // boîte : les calques entiers. PhotoCraft prend le centre de leurs seuls pixels choisis.
    void actionStepTurnsAboutTheBox426()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 200, 200);
        QVERIFY(c);
        Session* s = c->session();
        block(s, QStringLiteral("Haut"), {10, 10, 40, 20});
        const int top = s->doc().active();
        block(s, QStringLiteral("Bas"), {10, 40, 40, 20});
        const int low = s->doc().active();
        select(s, {0, 0, 30, 200});
        s->setLayerSelection({top, low}, low);
        using Op = img::atn::Op;
        img::ActionStep step;
        step.command = "edit.freeTransform";
        step.values = {img::atn::value(Op{.kind = Op::Kind::Transform, .v = {100, 100, 180, 0, 0, 0}})};
        auto* panel = w.findChild<ActionsPanel*>();
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "A", .steps = {step}}}}});
        QVERIFY(panel->playAction(0, 0));
        // Centre (30, 35) : 10..30 devient 30..50 ; 10..30 et 40..60 échangent leurs hauteurs
        const auto alpha = [&](int i, int x, int y) { return int(s->doc().layer(i).pixelAt(x, y).a); };
        QCOMPARE(alpha(top, 20, 15), 0);
        QCOMPARE(alpha(top, 40, 15), 255); // hors de la sélection
        QCOMPARE(alpha(top, 40, 50), 255);
        QCOMPARE(alpha(low, 20, 50), 0);
        QCOMPARE(alpha(low, 40, 20), 255);
        panel->setSets(ActionsPanel::defaultSets());
    }

    // Boutons Liste à puces et Liste numérotée du panneau Paragraphe (PhotoCraft #26175)
    void paragraphListButtons426()
    {
        using List = img::TextContent::List;
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.setTool(Tool::Move);
        const int low = addText(s, content("Un\nDeux\nTrois", 40, 60, 20));
        QCoreApplication::processEvents();
        ParagraphPanel* panel = w.paragraphPanel();
        QToolButton *bullets = panel->listButton(0), *numbers = panel->listButton(1);
        QVERIFY(bullets && numbers);
        const auto lists = [&](int i) { return s->doc().layer(i).text->lists; };
        const auto pressed = [&] { return std::pair{bullets->isChecked(), numbers->isChecked()}; };
        QCOMPARE(pressed(), std::pair(false, false));
        const int before = s->history().index();
        bullets->click();
        QCOMPARE(lists(low), std::vector<List>(3, List::Bullet));
        QCOMPARE(s->doc().layer(low).text->listMarkers().front(), std::string("\xe2\x80\xa2"));
        QCOMPARE(label(s), QStringLiteral("Définir le style de paragraphe"));
        QCOMPARE(pressed(), std::pair(true, false));
        numbers->click();
        QCOMPARE(lists(low), std::vector<List>(3, List::Decimal));
        QCOMPARE(pressed(), std::pair(false, true));
        numbers->click(); // le bouton enfoncé retire la liste
        QVERIFY(lists(low).empty());
        QCOMPARE(pressed(), std::pair(false, false));
        QCOMPARE(s->history().index(), before + 3);
        // Un seul paragraphe en liste : rien d'enfoncé, un clic les met tous
        img::TextContent t = *s->doc().layer(low).text;
        t.setList(0, List::Star);
        s->setLayerText(low, t);
        s->commitText(QStringLiteral("Texte"));
        QTRY_COMPARE(pressed(), std::pair(false, false));
        bullets->click();
        QCOMPARE(lists(low), std::vector<List>(3, List::Bullet));
        // Plusieurs calques : celui du bas se montre, tous changent
        const int top = addText(s, content("Haut", 40, 200, 20));
        s->setLayerSelection({low, top}, top);
        QTRY_COMPARE(pressed(), std::pair(true, false));
        bullets->click();
        QVERIFY(lists(low).empty() && lists(top).empty());
        numbers->click();
        QCOMPARE(lists(top), std::vector<List>{List::Decimal});
        QCOMPARE(lists(low).size(), size_t(3));
        // Pendant la saisie : les paragraphes du point d'insertion ou de la sélection
        s->setLayerSelection({low}, low);
        numbers->click();
        QVERIFY(lists(low).empty());
        w.setTool(Tool::Type);
        c->editTextLayer(low);
        QVERIFY(c->isEditingText());
        QTest::keyClick(c, Qt::Key_Home, Qt::ControlModifier);
        bullets->click();
        QCOMPARE(c->editedContent()->lists, std::vector<List>{List::Bullet});
        QCOMPARE(pressed(), std::pair(true, false));
        c->setFocus();
        QTest::keyClick(c, Qt::Key_Down, Qt::ShiftModifier);
        QTRY_COMPARE(pressed(), std::pair(false, false));
        bullets->click();
        QCOMPARE(c->editedContent()->lists, std::vector<List>(2, List::Bullet));
        c->commitText();
        // Sans texte visé : pour le prochain
        block(s, QStringLiteral("Bloc"), {300, 200, 50, 40});
        QTRY_COMPARE(pressed(), std::pair(false, false));
        const int steps = s->history().index();
        bullets->click();
        QCOMPARE(s->history().index(), steps);
        QCOMPARE(pressed(), std::pair(true, false));
        drag(c, {200, 40}, {380, 140});
        QVERIFY(c->isEditingText());
        QCOMPARE(c->editedContent()->listAt(0), List::Bullet);
        c->commitText();
        // Le fichier garde la puce
        const std::vector<uint8_t> file = img::encodeDocument(s->doc());
        img::Document read(1, 1);
        std::string error;
        QVERIFY(img::decodeDocument(file.data(), file.size(), read, error));
        QCOMPARE(read.layer(low).text->lists, lists(low));
    }

    // Sous un menu ou une liste ouverts, le raccourci d'une commande les ferme et la lance ; une lettre reste au menu
    // (PhotoCraft #9065)
    void shortcutClosesOpenMenu426()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        const double zoom = c->zoom();
        QMenu menu(&w);
        menu.addAction(QStringLiteral("Ligne"));
        menu.popup(w.mapToGlobal(QPoint(50, 50)));
        QTRY_COMPARE(QApplication::activePopupWidget(), &menu);
        QTest::keyClick(&menu, Qt::Key_X);
        QVERIFY(menu.isVisible());
        const QKeySequence keys = cmd(w, "view.zoomIn")->shortcut();
        QVERIFY(!keys.isEmpty());
        QTest::keyClick(&menu, keys[0].key(), keys[0].keyboardModifiers());
        QVERIFY(!menu.isVisible());
        QTRY_VERIFY(c->zoom() > zoom);
        // Une liste déroulante ; son choix ne change pas
        w.setTool(Tool::Type);
        auto* list = w.findChild<OptionsBar*>()->findChild<QComboBox*>(QStringLiteral("textAntialias"));
        if (!list)
            for (auto* box : w.findChild<OptionsBar*>()->findChildren<QComboBox*>())
                if (box->isVisible() && !box->isEditable() && box->count() > 1) list = box;
        QVERIFY(list);
        const int at = list->currentIndex();
        const double now = c->zoom();
        list->showPopup();
        QTRY_VERIFY(list->view()->isVisible());
        QTest::keyClick(list->view(), keys[0].key(), keys[0].keyboardModifiers());
        QVERIFY(!list->view()->isVisible());
        QTRY_VERIFY(c->zoom() > now);
        QCOMPARE(list->currentIndex(), at);
        // Un champ du menu garde ses touches
        QMenu holder(&w);
        auto* field = new QLineEdit(QStringLiteral("abc"));
        auto* row = new QWidgetAction(&holder);
        row->setDefaultWidget(field);
        holder.addAction(row);
        holder.popup(w.mapToGlobal(QPoint(50, 50)));
        QTRY_COMPARE(QApplication::activePopupWidget(), &holder);
        field->setFocus();
        QTest::keyClick(field, Qt::Key_A, Qt::ControlModifier);
        QVERIFY(holder.isVisible());
        QCOMPARE(field->selectedText(), QStringLiteral("abc"));
        holder.close();
    }
};

static const UiTestsIn<UiTest426ObjetsA> registered;
#include "test_426_objetsa.moc"

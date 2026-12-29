#include "common.h"

#include "psdfiles.h"
#include "similarfonts.h"
#include "typefields.h"

class UiTest432ObjetsA : public UiTests {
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
    static void click(CanvasWidget* c, QPointF at)
    {
        mouse(c, QEvent::MouseMove, at);
        mouse(c, QEvent::MouseButtonPress, at);
        mouse(c, QEvent::MouseButtonRelease, at);
        QTest::qWait(QApplication::doubleClickInterval() / 40);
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
    static QString label(const Session* s) { return QString::fromStdString(s->history().label(s->history().index())); }

private slots:
    // Texte déformé, OK sur un champ vidé : l'alerte de valeur non valide, la valeur d'avant, et la boîte reste ouverte
    // (PhotoCraft #32429)
    void warpTextEmptyField432()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        img::TextContent t = content("Vague");
        t.warpStyle = uint8_t(img::WarpStyle::Flag);
        t.warpBend = -30, t.warpHDistort = 20, t.warpVDistort = -10;
        const int i = addText(s, t);
        const int states = s->history().count();
        int alerts = 0;
        bool stayed = true, restored = true, closed = false;
        QTimer::singleShot(0, this, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg || dlg->objectName() != QLatin1String("warpTextDialog")) return;
            auto* ok = dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            const auto alerted = [&] {
                QMessageBox* box = nullptr;
                if (!QTest::qWaitFor([&] { return (box = dlg->findChild<QMessageBox*>(QStringLiteral("rangeAlert"))) && box->isVisible(); }, 2000)) return false;
                const bool said = box->text().startsWith(QStringLiteral("Saisie numérique incorrecte")) && box->text().contains(QStringLiteral("100")) && box->text().contains(QStringLiteral("rétablie"));
                const QPointer<QMessageBox> gone(box);
                box->accept();
                return QTest::qWaitFor([&] { return !gone; }, 2000) && said;
            };
            for (const auto& [name, was] : {std::pair{"warpTextBend", -30}, {"warpTextHDistort", 20}, {"warpTextVDistort", -10}})
                for (const bool enter : {false, true}) {
                    auto* field = dlg->findChild<QSpinBox*>(QLatin1String(name));
                    field->setFocus();
                    field->selectAll();
                    QTest::keyClick(field, Qt::Key_Backspace);
                    if (enter) QTest::keyClick(field, Qt::Key_Return);
                    else QTest::mouseClick(ok, Qt::LeftButton);
                    alerts += alerted();
                    stayed = stayed && dlg->isVisible();
                    restored = restored && field->value() == was && field->text().startsWith(field->locale().toString(was));
                }
            QTest::mouseClick(ok, Qt::LeftButton); // tous remplis
            closed = !dlg->isVisible();
            if (!closed) dlg->reject();
        });
        w.command(QStringLiteral("type.warpText"))->trigger();
        QCOMPARE(alerts, 6);
        QVERIFY(stayed && restored && closed);
        QCOMPARE(s->history().count(), states); // rien n'a changé
        QCOMPARE(s->doc().layer(i).text->warpBend, -30.f);
        s->setUnsaved(false);
    }

    // Ctrl + Entrée juste après un trait de Plume libre : une sélection, dans un état nommé comme celui de la boîte, et le tracé de
    // travail reste (PhotoCraft #22326)
    void controlEnterAfterStroke432()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        for (const auto& mods : {Qt::KeyboardModifiers(Qt::ControlModifier), Qt::ControlModifier | Qt::ShiftModifier}) {
            w.setTool(Tool::FreeformPen);
            mouse(c, QEvent::MouseMove, {60, 60});
            mouse(c, QEvent::MouseButtonPress, {60, 60});
            for (const QPointF p : {QPointF(120, 50), QPointF(200, 80), QPointF(190, 180), QPointF(80, 170)}) mouse(c, QEvent::MouseMove, p);
            mouse(c, QEvent::MouseButtonRelease, {80, 170});
            const int states = s->history().count();
            QTest::keyClick(c, Qt::Key_Return, mods);
            QVERIFY(s->doc().hasSelection());
            QCOMPARE(s->history().count(), states + 1);
            QCOMPARE(label(s), QStringLiteral("Modification de la sélection"));
            QCOMPARE(s->paths().size(), size_t(1));
            QVERIFY(s->activePath() < 0);
        }
        s->setUnsaved(false);
    }

    // Vue agrandie, un clic au milieu du pixel d'un échantillon le prend, de tous les côtés à la même distance (PhotoCraft #33272)
    void samplerTakenZoomedIn432()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.setTool(Tool::ColorSampler);
        for (const double zoom : {1.0, 16.0, 32.0}) {
            s->setSamplers({});
            c->zoomTo(zoom, QPointF(c->width() / 2., c->height() / 2.));
            c->centerOn({25.5, 30.5});
            click(c, {25.5, 30.5});
            QCOMPARE(s->samplers(), std::vector<QPoint>{QPoint(25, 30)});
            click(c, {25.5, 30.5});
            QCOMPARE(s->samplers().size(), size_t(1));
        }
        s->setUnsaved(false);
    }

    // Enregistrer par-dessus son propre PSD, sans image fusionnée cette fois, ne touche ni au tracé en cours d'une plume ni au
    // tracé et aux points choisis ; de même par une action (PhotoCraft 3839d9a236, 4cc3f69c44)
    void savingKeepsDraftAndChosenPath432()
    {
        const auto keep = qScopeGuard([was = QSettings().value(QStringLiteral("prefs/maximizePsd"))] {
            if (was.isValid()) QSettings().setValue(QStringLiteral("prefs/maximizePsd"), was);
            else QSettings().remove(QStringLiteral("prefs/maximizePsd"));
        });
        QTemporaryDir dir;
        const QString own = dir.filePath(QStringLiteral("a.psd"));
        MainWindow w;
        QVERIFY(open(w));
        QString error;
        QVERIFY(psdfiles::write(own, w.currentCanvas()->session()->doc(), error));
        QVERIFY(w.openFile(own));
        CanvasWidget* c = w.currentCanvas();
        QTRY_VERIFY(c->width() > 100);
        c->setFocus();
        Session* s = c->session();
        QCOMPARE(QFileInfo(s->path()).fileName(), QStringLiteral("a.psd"));
        auto* panel = w.findChild<ActionsPanel*>();
        const auto save = [&](bool action, int maximize) {
            QSettings().setValue(QStringLiteral("prefs/maximizePsd"), maximize);
            s->setUnsaved(true);
            if (!action) return w.command(QStringLiteral("file.save"))->trigger(), !s->isModified();
            panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Copie", .steps = {{.command = "file.save", .label = "Enregistrer"}}}}}});
            return panel->playAction(0, 0) && !s->isModified();
        };
        for (const Tool tool : {Tool::Pen, Tool::CurvaturePen})
            for (const bool action : {false, true}) {
                w.setTool(tool);
                for (const QPointF p : {QPointF(60, 60), QPointF(160, 60), QPointF(160, 160)}) click(c, p);
                QVERIFY(c->hasUnfinishedEdit());
                QVERIFY(save(action, action));
                QVERIFY(c->hasUnfinishedEdit());
                click(c, {80, 180});
                const int at = s->editedPath();
                QVERIFY(s->pathAt(at));
                QCOMPARE(s->pathAt(at)->subpaths.back().knots.size(), size_t(4));
                QTest::keyClick(c, Qt::Key_Escape);
                QVERIFY(!c->hasUnfinishedEdit());
                s->setActivePath(at);
                // Sélection directe : un point choisi
                w.setTool(Tool::DirectSelection);
                click(c, {160, 60});
                const auto points = c->pathSelection();
                QVERIFY(!points.empty());
                QVERIFY(save(action, !action));
                QCOMPARE(s->activePath(), at);
                QCOMPARE(c->pathSelection(), points);
                s->deletePath(at, QStringLiteral("Supprimer"));
            }
        s->setUnsaved(false);
    }

    // Une bascule de Texte › OpenType enregistrée garde sa valeur : rejouée là où la fonction est déjà active, elle ne l'ôte pas.
    // Pendant la saisie, le texte validé dit tout
    void actionKeepsTextToggleValue432()
    {
        using Kind = img::atn::Op::Kind;
        using OT = img::CharStyle;
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const int i = addText(s, content("1/2 st"));
        w.setTool(Tool::Type);
        auto* panel = w.findChild<ActionsPanel*>();
        const auto record = [&](const std::function<void()>& run) {
            panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Texte"}}}});
            panel->select({0, 0, -1});
            panel->startRecording();
            run();
            panel->stop();
            return panel->sets()[0].actions[0].steps;
        };
        const auto run = [&](const char* id) {
            QAction* a = w.command(QLatin1String(id));
            a->setEnabled(true); // même si la police d'essai n'a pas la fonction
            a->trigger();
        };
        // Un calque où la fonction est déjà posée, et un où elle ne l'est pas
        const auto replay = [&](uint32_t openType, uint32_t sets) {
            img::TextContent t = content("3/4");
            t.openType = openType, t.stylisticSets = sets;
            const int k = addText(s, t);
            const bool played = panel->playAction(0, 0);
            const auto out = std::pair{played ? s->doc().layer(k).text->openType : ~0u, s->doc().layer(k).text->stylisticSets};
            s->setActiveLayer(i);
            return out;
        };
        const uint32_t start = s->doc().layer(i).text->openType;
        auto steps = record([&] { run("type.openType.fractions"); });
        QCOMPARE(s->doc().layer(i).text->openType, start | OT::Frac);
        QCOMPARE(steps.size(), size_t(1));
        const auto op = img::atn::op(steps[0].values);
        QVERIFY(op && op->kind == Kind::TextOptions);
        QCOMPARE(QString::fromStdString(steps[0].label), QStringLiteral("Définir le style de caractère"));
        QCOMPARE(replay(OT::Liga | OT::Frac, 0).first, OT::Liga | OT::Frac);
        QCOMPARE(replay(OT::Onum, 0).first, OT::Onum | OT::Frac);
        steps = record([&] { run("type.openType.fractions"); }); // et de même pour l'ôter
        QCOMPARE(replay(OT::Onum, 0).first, uint32_t(OT::Onum));
        QCOMPARE(replay(OT::Frac, 0).first, 0u);
        steps = record([&] { run("type.openType.stylisticSets.set2"); });
        QCOMPARE(steps.size(), size_t(1));
        QCOMPARE(replay(0, 2).second, 2u);
        QCOMPARE(replay(0, 5).second, 7u);
        // Ce qui pose déjà une valeur reste la commande
        steps = record([&] { run("type.openType.numerals.lining"); run("type.antiAlias.strong"); });
        QCOMPARE(steps.size(), size_t(2));
        QCOMPARE(QString::fromStdString(steps[0].command), QStringLiteral("type.openType.numerals.lining"));
        QCOMPARE(QString::fromStdString(steps[1].command), QStringLiteral("type.antiAlias.strong"));
        // Pendant la saisie : la seule étape est celle du texte
        steps = record([&] {
            QVERIFY(c->editTextLayer(i));
            c->setTextSelection(0, 3);
            for (const char* id : {"type.openType.swash", "type.openType.numerals.oldstyle", "type.antiAlias.crisp", "type.orientation.vertical", "type.orientation.horizontal"}) run(id);
            c->commitText();
        });
        QCOMPARE(steps.size(), size_t(1));
        const auto text = img::atn::op(steps[0].values);
        QVERIFY(text && text->kind == Kind::AddText);
        s->setUnsaved(false);
    }

    // Un texte copié de 72 à 300 ppp garde ses pixels, et ses styles les leurs : le panneau Caractère montre le même corps des deux
    // côtés et la copie n'a pas de « + ». Un style de même nom garde sa définition, et la copie montre alors le « + », comme dans
    // PhotoCraft (#10500), qui réduit le texte et ses styles ensemble
    void copiedTypeAcrossResolutions432()
    {
        const auto keep = qScopeGuard([] { QSettings().remove(QStringLiteral("prefs/typeUnit")); });
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        s->doc().resolution = 72;
        img::TextStyle title;
        title.name = "Titre";
        title.chars.fields = img::CharPatch::Size | img::CharPatch::Leading;
        title.chars.value.size = 24, title.chars.value.leading = 30;
        title.paras.fields = img::ParaPatch::IndentLeft;
        title.paras.value.indentLeft = 12;
        s->doc().textStyles.paragraph.push_back(title);
        img::TextContent t = content("Bonjour", 40, 100, 24);
        t.leading = 30, t.indentLeft = 12, t.paraStyle = "Titre";
        addText(s, t);
        for (const bool paragraph : {false, true}) QVERIFY(!img::textStyleOverridden(s->doc().textStyles, *s->doc().activeLayer()->text, paragraph));
        for (const bool taken : {false, true}) {
            CanvasWidget* d = w.newDocument(600, 400, true);
            Session* to = d->session();
            to->doc().resolution = 300;
            if (taken) {
                img::TextStyle own = title;
                own.chars.value.size = 100;
                to->doc().textStyles.paragraph.push_back(own);
            }
            QVERIFY(to->receiveLayers(s->doc(), s->doc().activeLayer()->name.c_str(), {}, nullptr));
            const img::TextContent& copy = *to->doc().activeLayer()->text;
            QCOMPARE(copy.paraStyle, std::string("Titre"));
            QCOMPARE(copy.size, 24.f);
            const auto* style = img::findTextStyle(to->doc().textStyles, true, "Titre");
            QVERIFY(style);
            QCOMPARE(style->chars.value.size, taken ? 100.f : 24.f);
            QCOMPARE(img::textStyleOverridden(to->doc().textStyles, copy, false), taken); // le corps est un réglage de caractère
            // Ce que lit l'utilisateur
            w.setTool(Tool::Move);
            w.setTool(Tool::Type);
            w.documentArea()->tabs()->setCurrentIndex(w.documentArea()->indexOf(d));
            if (!w.characterPanel()->isVisible()) w.command(QStringLiteral("window.panel.character"))->trigger();
            // 24 pixels à 300 ppp font 5,76 points, comme dans PhotoCraft et Photoshop (lot 434)
            QCOMPARE(w.characterPanel()->sizeBox()->currentText(), QLocale().toString(5.76, 'f', 2) + QStringLiteral(" pt"));
            to->setUnsaved(false);
        }
        s->setUnsaved(false);
    }

    // Afficher les polices similaires : fermer la liste pendant la recherche, ou la rouvrir, ne fige pas la fenêtre
    void similarFontsCloseWhileSearching432()
    {
        const QStringList families = QFontDatabase::families();
        if (families.size() < 5) QSKIP("trop peu de polices");
        TypeFields::FamilyBox box;
        box.show();
        QVERIFY(QTest::qWaitForWindowExposed(&box));
        qint64 longest = 0;
        for (int k = 0; k < 4; ++k) {
            box.setCurrentFont(QFont(families[families.size() * k / 4]));
            box.showPopup();
            auto* similar = box.view()->window()->findChild<QCheckBox*>(QStringLiteral("similarFonts"));
            QVERIFY(similar);
            similar->click();
            QTest::qWait(60);
            QElapsedTimer clock;
            clock.start();
            box.hidePopup();
            box.showPopup(); // attend la fin du fil
            const qint64 took = clock.elapsed();
            longest = std::max(longest, took);
            QVERIFY(!similar->isChecked() && box.view()->isVisible());
            box.hidePopup();
        }
        QVERIFY2(longest < 1000, qPrintable(QString::number(longest)));
        if (qEnvironmentVariableIsSet("MESURE432")) {
            std::atomic<bool> cancel{false};
            for (const char* f : {"DejaVu Sans", "DejaVu Serif", "DejaVu Sans"}) {
                QElapsedTimer clock;
                clock.start();
                const auto n = similarfonts::nearest(QLatin1String(f), cancel).size();
                qInfo() << f << n << clock.elapsed() << "ms" << families.size() << "familles";
            }
            qInfo() << "fermer et rouvrir" << longest;
        }
    }

    // Pendant la saisie d'un texte de paragraphe, ses huit poignées changent le cadre : le côté opposé reste, Maj garde les
    // proportions, Alt le centre, un geste est un pas d'annulation, et les lettres gardent leur corps (PhotoCraft #8311)
    void paragraphBoxHandles432()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        if (w.command(QStringLiteral("view.snap"))->isChecked()) w.command(QStringLiteral("view.snap"))->trigger();
        img::TextContent t = content("un deux trois quatre", 100, 80, 20);
        t.box = true, t.boxW = 160, t.boxH = 100;
        const int i = addText(s, t);
        w.setTool(Tool::Type);
        QEnterEvent enter(QPointF(5, 5), QPointF(5, 5), c->mapToGlobal(QPointF(5, 5)));
        QApplication::sendEvent(c, &enter);
        // Un glisser pendant la saisie, puis ce que le calque a reçu
        const auto dragged = [&](QPointF from, QPointF to, Qt::KeyboardModifiers mods = {}, bool undone = false) {
            c->editTextLayer(i);
            mouse(c, QEvent::MouseMove, from);
            const Qt::CursorShape shape = c->cursor().shape();
            mouse(c, QEvent::MouseButtonPress, from, mods);
            mouse(c, QEvent::MouseMove, (from + to) / 2, mods);
            mouse(c, QEvent::MouseMove, to, mods);
            mouse(c, QEvent::MouseButtonRelease, to, mods);
            const bool typing = c->isEditingText();
            if (undone) QTest::keyClick(c, Qt::Key_Z, Qt::ControlModifier);
            c->commitText();
            const img::TextContent& now = *s->doc().layer(i).text;
            const QRectF box(now.m[4], now.m[5], now.boxW, now.boxH);
            const bool plain = now.size == 20 && now.m[0] == 1 && now.m[3] == 1;
            s->setLayerText(i, t);
            s->commitText(QStringLiteral("Texte"));
            return std::tuple{typing && plain ? box : QRectF(), shape};
        };
        const auto near = [](const QRectF& a, const QRectF& b) {
            return std::abs(a.x() - b.x()) < 1.1 && std::abs(a.y() - b.y()) < 1.1 && std::abs(a.width() - b.width()) < 1.1 && std::abs(a.height() - b.height()) < 1.1;
        };
        const QRectF was(100, 80, 160, 100);
        const auto check = [&](QPointF from, QPointF to, const QRectF& expected, Qt::CursorShape shape, Qt::KeyboardModifiers mods = {}, bool undone = false) {
            const auto [box, cursor] = dragged(from, to, mods, undone);
            if (near(box, expected) && cursor == shape) return true;
            qWarning() << box << expected << cursor;
            return false;
        };
        QVERIFY(check({260, 130}, {200, 150}, {100, 80, 100, 100}, Qt::SizeHorCursor));
        QVERIFY(check({180, 180}, {150, 220}, {100, 80, 160, 140}, Qt::SizeVerCursor));
        QVERIFY(check({260, 180}, {300, 200}, {100, 80, 200, 120}, Qt::SizeFDiagCursor));
        QVERIFY(check({100, 80}, {120, 60}, {120, 60, 140, 120}, Qt::SizeFDiagCursor));
        QVERIFY(check({260, 80}, {240, 100}, {100, 100, 140, 80}, Qt::SizeBDiagCursor));
        QVERIFY(check({260, 180}, {340, 190}, {100, 80, 240, 150}, Qt::SizeFDiagCursor, Qt::ShiftModifier));
        QVERIFY(check({260, 130}, {240, 130}, {120, 80, 120, 100}, Qt::SizeHorCursor, Qt::AltModifier));
        QVERIFY(check({260, 130}, {20, 130}, {100, 80, 1, 100}, Qt::SizeHorCursor)); // jamais retourné
        QVERIFY(check({260, 180}, {300, 200}, was, Qt::SizeFDiagCursor, {}, true)); // Annuler : tout le geste d'un coup
        s->setUnsaved(false);
    }

    // Un cadre trop petit pour son texte le dit d'un « + » dans son coin bas droit, plus grand ; agrandi, le « + » s'en va
    // (PhotoCraft #8311)
    void paragraphBoxOverflow432()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        img::TextContent t = content("un deux trois quatre cinq six", 100, 80, 20);
        t.box = true, t.boxW = 90, t.boxH = 30;
        const int i = addText(s, t);
        w.setTool(Tool::Type);
        const auto dark = [&](QPointF doc) { // le carré noir et blanc du coin
            const QPoint at = c->fromDoc(doc).toPoint();
            const QImage image = c->grab(QRect(at - QPoint(3, 3), QSize(7, 7))).toImage().convertToFormat(QImage::Format_RGB32);
            int n = 0;
            for (int k = 0; k < 7; ++k) n += qGray(image.pixel(k, 3)) < 60;
            return n;
        };
        QVERIFY(c->editTextLayer(i));
        QVERIFY(dark({190, 110}) >= 6);
        mouse(c, QEvent::MouseMove, {190, 110});
        mouse(c, QEvent::MouseButtonPress, {190, 110});
        mouse(c, QEvent::MouseMove, {300, 220});
        mouse(c, QEvent::MouseButtonRelease, {300, 220});
        QVERIFY(c->isEditingText());
        const int left = dark({300, 220});
        QVERIFY2(left <= 3, qPrintable(QString::number(left)));
        c->commitText();
        s->setUnsaved(false);
    }

    // Yeux rouges en CMJN, en niveaux de gris et en couleurs indexées : une alerte, et rien ne change (PhotoCraft #12575)
    void redEyeRefusedModes432()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 100, 100);
        QVERIFY(c);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({40, 40, 20, 20}, {240, 20, 20, 255});
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::RedEye);
        const int states = s->history().count();
        const auto rgb = s->doc().color.format.mode;
        for (const auto mode : {img::ColorMode::Cmyk, img::ColorMode::Grayscale, img::ColorMode::Indexed}) {
            s->doc().color.format.mode = mode;
            click(c, {50, 50});
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            s->doc().color.format.mode = rgb;
            QVERIFY(box && box->text().contains(QStringLiteral("Yeux rouges")));
            const QPointer<QMessageBox> gone(box);
            box->accept();
            QTRY_VERIFY(!gone);
            QCOMPARE(s->history().count(), states);
        }
        click(c, {50, 50});
        QCOMPARE(s->history().count(), states + 1);
        s->setUnsaved(false);
    }

    // Un PSD qui nomme l'instance droite d'une police variable (« InterRoman-Bold ») s'ouvre avec la famille installée, et
    // s'enregistre sous le même nom (PhotoCraft #11527)
    void psdVariableFontName432()
    {
        std::string family;
        for (const char* f : {"Inter", "Cantarell", "Liberation Sans"})
            if (family.empty() && QFontDatabase::hasFamily(QLatin1String(f)) && !QFontDatabase::hasFamily(QLatin1String(f) + QStringLiteral(" Roman"))) family = f;
        if (family.empty()) QSKIP("aucune des polices attendues");
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("a.psd"));
        QString error;
        {
            MainWindow w;
            CanvasWidget* c = open(w);
            QVERIFY(c);
            img::TextContent t = content("Titre");
            t.family = family + " Roman", t.style = "Bold";
            addText(c->session(), t);
            t.family = "Introuvable Roman";
            addText(c->session(), t);
            QVERIFY(psdfiles::write(path, c->session()->doc(), error));
            c->session()->setUnsaved(false);
        }
        const auto families = [](const img::Document& d) {
            std::vector<std::string> out;
            for (const img::Layer& l : d.layers())
                if (l.text) out.push_back(l.text->family + "/" + l.text->style);
            return out;
        };
        img::Document d(1, 1);
        QVERIFY(psdfiles::read(path, d, error));
        QCOMPARE(families(d), (std::vector<std::string>{family + "/Bold", "Introuvable Roman/Bold"}));
        // Modifié puis enregistré : le nom du fichier d'origine reste
        for (int i = 0; i < d.layerCount(); ++i)
            if (d.layer(i).text) {
                img::TextContent t = *d.layer(i).text;
                t.text = "Titres";
                d.layer(i).text = std::make_shared<const img::TextContent>(std::move(t));
            }
        QVERIFY(psdfiles::write(path, d, error));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray bytes = f.readAll();
        img::Document raw(1, 1);
        std::string why;
        QVERIFY(img::readPsd({reinterpret_cast<const uint8_t*>(bytes.constData()), size_t(bytes.size())}, raw, why));
        QCOMPARE(families(raw), (std::vector<std::string>{family + " Roman/Bold", "Introuvable Roman/Bold"}));
    }

    // Charger les calques : Supprimer attend une ligne choisie (PhotoCraft #14004)
    void stackRemoveNeedsRows432()
    {
        MainWindow w;
        QVERIFY(open(w));
        bool before = true, one = false, after = true;
        int left = -1;
        QTimer::singleShot(0, this, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            const auto done = qScopeGuard([&] { dlg->reject(); });
            auto* list = dlg->findChild<QListWidget*>();
            QPushButton* remove = nullptr;
            for (auto* b : dlg->findChildren<QPushButton*>())
                if (b->text() == QStringLiteral("Supprimer")) remove = b;
            if (!list || !remove) return;
            list->addItems({QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")});
            before = remove->isEnabled();
            list->item(0)->setSelected(true), list->item(2)->setSelected(true);
            one = remove->isEnabled();
            remove->click();
            left = list->count(), after = remove->isEnabled() && list->selectedItems().isEmpty();
        });
        w.command(QStringLiteral("file.scripts.loadFilesIntoStack"))->trigger();
        QVERIFY(!before && one && !after);
        QCOMPARE(left, 1);
        w.currentCanvas()->session()->setUnsaved(false);
    }

    // Le Trait d'un pixel, posé entre deux pixels, remplit une seule rangée ; à 45°, il garde son angle (PhotoCraft #9506)
    void onePixelLineFillsOneRow432()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 100, 100);
        QVERIFY(c);
        Session* s = c->session();
        if (w.command(QStringLiteral("view.snap"))->isChecked()) w.command(QStringLiteral("view.snap"))->trigger();
        w.setTool(Tool::Line);
        w.tools().shape.weight = 1;
        w.tools().shape.alignEdges = true;
        w.tools().foreground = Qt::black;
        const auto drag = [&](QPointF from, QPointF to) {
            mouse(c, QEvent::MouseMove, from);
            mouse(c, QEvent::MouseButtonPress, from);
            mouse(c, QEvent::MouseMove, to);
            mouse(c, QEvent::MouseButtonRelease, to);
        };
        drag({10.2, 20.3}, {60.2, 20.3});
        QVERIFY(s->doc().activeLayer()->shape);
        // Les pixels touchés d'une image, et ceux qui sont noirs
        const auto drawn = [&] {
            QImage im(100, 100, QImage::Format_RGBA8888);
            s->doc().composite(s->doc().bounds(), im.bits(), im.bytesPerLine());
            QRect touched;
            int black = 0;
            for (int y = 0; y < 100; ++y)
                for (int x = 0; x < 100; ++x)
                    if (const int g = qGray(im.pixel(x, y)); g < 250) touched |= QRect(x, y, 1, 1), black += g == 0;
            return std::pair{touched, black};
        };
        const auto [row, black] = drawn();
        QCOMPARE(row.height(), 1);
        QVERIFY(row.width() == 50 && black == 50);
        w.command(QStringLiteral("edit.undo"))->trigger();
        QVERIFY(drawn().first.isNull());
        drag({20.4, 40.7}, {60.4, 80.7});
        const QRect slanted = drawn().first;
        QCOMPARE(slanted.width(), slanted.height());
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest432ObjetsA> registered;
#include "test_432_objetsa.moc"

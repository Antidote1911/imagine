#include "common.h"

// Règles reprises de PhotoCraft : commandes Disposition grisées aux bouts du document, Ctrl + clic sur un dossier de groupe,
// rotation de la vue par pas de 15°, marque décimale de la région, Alt + glisser des outils de points d'ancrage, lecture de
// l'échelle de mesure ; et les alertes des boîtes Créer en pouces et de la Sélection d'objet au lasso
class UiTest428ObjetsB : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.resize(1200, 900);
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }

    // La prochaine boîte de ce titre reçoit act, dès qu'elle est ouverte
    static void whenDialog(QObject* owner, const QString& title, std::function<void(QDialog*)> act)
    {
        auto* watch = new QTimer(owner);
        QObject::connect(watch, &QTimer::timeout, watch, [watch, title, act] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg || dlg->windowTitle() != title) return;
            watch->stop();
            watch->deleteLater();
            act(dlg);
        });
        watch->start(5);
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

    // Du bas vers le haut : Arrière-plan, A, B, Grp { G1, G2 }, C, D
    static CanvasWidget* stacked(MainWindow& w)
    {
        CanvasWidget* c = w.newDocument(200, 150, true);
        Session* s = c->session();
        for (const char* name : {"A", "B", "G1", "G2", "C", "D"}) {
            s->addLayer();
            s->doc().activeLayer()->name = name;
        }
        s->setLayerSelection({named(s, "G1"), named(s, "G2")}, named(s, "G2"));
        s->groupSelected(QStringLiteral("Grp"));
        return c;
    }

    // Ce que l'alerte ouverte dit, puis OK ; chaque texte vu est gardé
    struct Alerts : QObject {
        QStringList told;
        QTimer timer;
        Alerts()
        {
            connect(&timer, &QTimer::timeout, this, [this] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                told << box->text();
                box->accept();
            });
            timer.start(5);
        }
    };

    static void enter(QLineEdit* field, const QString& text)
    {
        field->setFocus();
        field->selectAll();
        QTest::keyClicks(field, text);
        QTest::keyClick(field, Qt::Key_Return);
    }

    static img::Path squares()
    {
        img::Path p;
        for (const double x : {50., 200.}) {
            img::Subpath sub;
            sub.closed = true;
            for (const QPointF q : {QPointF(x, 50), QPointF(x + 100, 50), QPointF(x + 100, 150), QPointF(x, 150)}) sub.knots.push_back(img::Knot::corner(q.x(), q.y()));
            p.subpaths.push_back(sub);
        }
        return p;
    }

private slots:
    // Calque › Disposition : grisée avec l'Arrière-plan ; aux bouts du document, selon le nombre de calques choisis (PhotoCraft #30465)
    void arrangeGreyedAtTheEnds()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = stacked(w);
        Session* s = c->session();
        QCOMPARE(s->doc().layer(s->doc().layerCount() - 1).name, std::string("D"));
        const QString background = QString::fromStdString(s->doc().layer(0).name);
        QVERIFY(s->doc().layer(0).background);
        const auto states = [&](const QStringList& names) {
            std::vector<int> chosen;
            for (const QString& n : names) chosen.push_back(n == QStringLiteral("Fond") ? 0 : named(s, qPrintable(n)));
            s->setLayerSelection(chosen, chosen.back());
            QTest::qWait(30);
            QString out;
            for (const char* id : {"bringToFront", "bringForward", "sendBackward", "sendToBack", "reverse"})
                out += w.command(QStringLiteral("layer.arrange.") + QLatin1String(id))->isEnabled() ? QLatin1Char('1') : QLatin1Char('0');
            return out;
        };
        const std::pair<const char*, const char*> table[] = {
            {"D", "00110"},   {"A", "11000"},    {"G2", "11110"},    {"G1", "11110"},  {"Grp", "11110"}, {"B C", "11111"},     {"A C", "11101"},
            {"A G1", "11100"}, {"D A", "10101"}, {"C D", "10111"}, {"Fond", "00000"}, {"Fond B", "00000"}, {"B Fond", "00000"}};
        for (const auto& [names, expected] : table)
            QVERIFY2(states(QString::fromLatin1(names).split(QLatin1Char(' '))).startsWith(QLatin1String(expected)), names);
        // Un document à plans de travail : seul l'Arrière-plan compte
        s->doc().layer(named(s, "Grp")).artboard = img::Artboard{.rect = {0, 0, 60, 40}};
        QCOMPARE(states({QStringLiteral("D")}).left(4), QStringLiteral("1111"));
        QCOMPARE(states({QStringLiteral("A")}).left(4), QStringLiteral("1111"));
        s->setUnsaved(false);
    }

    // Panneau Calques : Ctrl + clic sur le dossier d'un groupe ne fait rien ; sur celui d'un plan de travail, l'ajoute aux calques
    // choisis ou l'en retire, sauf avec Maj ou Alt (PhotoCraft #16785, #20363)
    void ctrlClickOnGroupIcon()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = stacked(w);
        Session* s = c->session();
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        const auto choose = [&](const char* name) {
            s->setLayerSelection({named(s, name)}, named(s, name));
            QTest::qWait(30);
        };
        const auto click = [&](Qt::KeyboardModifiers mods) {
            for (int i = 0; i < list->count(); ++i) {
                if (list->item(i)->text() != QStringLiteral("Grp")) continue;
                const QRect r = list->visualItemRect(list->item(i));
                QTest::mouseClick(list->viewport(), Qt::LeftButton, mods, QPoint(64, r.center().y()));
                QTest::qWait(30);
                return;
            }
            QFAIL("pas de groupe");
        };
        choose("A");
        const int steps = s->history().index();
        const Qt::KeyboardModifiers ctrl = Qt::ControlModifier, shift = Qt::ShiftModifier, alt = Qt::AltModifier;
        for (const Qt::KeyboardModifiers mods : {ctrl, ctrl | shift, ctrl | alt}) {
            click(mods);
            QCOMPARE(s->doc().selectedLayers(), std::vector<int>{named(s, "A")});
            QVERIFY(!s->doc().hasSelection());
            QCOMPARE(s->history().index(), steps);
        }
        click({}); // le clic simple le choisit : c'est bien son icône
        QCOMPARE(s->doc().active(), named(s, "Grp"));
        s->doc().layer(named(s, "Grp")).artboard = img::Artboard{.rect = {0, 0, 60, 40}};
        s->commit(QStringLiteral("Plan de travail"));
        choose("A");
        for (const Qt::KeyboardModifiers mods : {ctrl | shift, ctrl | alt}) {
            click(mods);
            QCOMPARE(s->doc().selectedLayers(), std::vector<int>{named(s, "A")});
        }
        click(ctrl);
        QCOMPARE(s->doc().selectedLayers(), (std::vector<int>{named(s, "A"), named(s, "Grp")}));
        click(ctrl);
        QCOMPARE(s->doc().selectedLayers(), std::vector<int>{named(s, "A")});
        QVERIFY(!s->doc().hasSelection());
        s->setUnsaved(false);
    }

    // Affichage › Rotation de la vue : 15° depuis l'angle courant, la fenêtre active seule, au clavier aussi (PhotoCraft #4911)
    void rotateViewSteps()
    {
        MainWindow w;
        QVERIFY(shown(w));
        const auto run = [&](const char* id, int times = 1) {
            while (times--) w.command(QLatin1String(id))->trigger();
        };
        for (const char* id : {"view.rotateLeft", "view.rotateRight", "view.resetView"}) QVERIFY(!w.command(QLatin1String(id))->isEnabled());
        CanvasWidget* other = w.newDocument(200, 150, true);
        CanvasWidget* c = w.newDocument(200, 150, true);
        w.setTool(Tool::Move);
        Session* s = c->session();
        const int steps = s->history().count();
        for (const char* id : {"view.rotateLeft", "view.rotateRight", "view.resetView"}) QTRY_VERIFY(w.command(QLatin1String(id))->isEnabled());
        const double zoom = c->zoom();
        const QPointF middle = c->toDoc(QRectF(c->viewRect()).center());
        c->setViewAngle(7);
        run("view.rotateRight", 3);
        QCOMPARE(c->viewAngle(), 52.);
        run("view.rotateLeft");
        QCOMPARE(c->viewAngle(), 37.);
        c->setViewAngle(175);
        run("view.rotateRight");
        QCOMPARE(c->viewAngle(), -170.);
        run("view.rotateLeft");
        QCOMPARE(c->viewAngle(), 175.);
        run("view.resetView");
        QCOMPARE(c->viewAngle(), 0.);
        // En symétrie, « vers la droite » reste le sens horaire à l'écran
        const auto tilt = [&] {
            const QPointF d = c->viewRotation().map(QPointF(0, 100)) - c->viewRotation().map(QPointF(0, 0));
            return qRadiansToDegrees(std::atan2(-d.x(), d.y()));
        };
        run("view.rotateRight");
        QVERIFY(std::abs(tilt() - 15) < 1e-6);
        run("view.resetView");
        c->setViewFlipped(true);
        run("view.rotateRight");
        QVERIFY(std::abs(tilt() - 15) < 1e-6);
        run("view.resetView");
        c->setViewFlipped(false);
        QTest::qWaitForWindowActive(&w);
        c->setFocus();
        for (int i = 0; i < 3; ++i) QTest::keyClick(c, Qt::Key_Period, Qt::AltModifier | Qt::ShiftModifier);
        QCOMPARE(c->viewAngle(), 45.);
        QTest::keyClick(c, Qt::Key_Comma, Qt::AltModifier | Qt::ShiftModifier);
        QCOMPARE(c->viewAngle(), 30.);
        QCOMPARE(other->viewAngle(), 0.);
        QCOMPARE(c->zoom(), zoom);
        QVERIFY(QLineF(c->toDoc(QRectF(c->viewRect()).center()), middle).length() < 1e-6);
        QCOMPARE(s->history().count(), steps);
        w.setTool(Tool::Crop); // le cadre se pose sur une vue droite
        QTRY_VERIFY(!w.command(QStringLiteral("view.rotateRight"))->isEnabled());
        QCOMPARE(c->viewAngle(), 0.);
    }

    // Recadrage et Corps : l'autre marque décimale arrête la lecture au nombre qui la précède, avec l'alerte (PhotoCraft #19767)
    void otherDecimalMarkIsAlerted()
    {
        const auto restore = qScopeGuard([locale = QLocale()] { QLocale::setDefault(locale); });
        for (const auto& [region, mark, other] : {std::tuple{"fr_FR", ',', '.'}, std::tuple{"en_US", '.', ','}}) {
            QLocale::setDefault(QLocale(QLatin1String(region)));
            MainWindow w;
            QVERIFY(shown(w));
            CanvasWidget* c = w.newDocument(400, 300, true);
            Alerts alerts;
            const auto told = [&](bool invalid) {
                const QStringList seen = std::exchange(alerts.told, {});
                return invalid ? seen.size() == 1 && seen[0].startsWith(QStringLiteral("Saisie numérique incorrecte")) &&
                                     seen[0].endsWith(QStringLiteral("La dernière valeur valide a été rétablie."))
                               : seen.isEmpty();
            };
            const auto text = [&](QString t) { return t.replace(QLatin1Char('d'), QLatin1Char(mark)).replace(QLatin1Char('o'), QLatin1Char(other)); };
            w.setTool(Tool::Crop);
            CropSettings& crop = w.tools().crop;
            auto* width = w.findChild<QLineEdit*>(QStringLiteral("cropWidth"));
            auto* dpi = w.findChild<QLineEdit*>(QStringLiteral("cropResolution"));
            for (const auto& [typed, kept, invalid] : {std::tuple{"1d5", 1.5, false}, std::tuple{"2o5", 2., true}, std::tuple{"1o500", 1., true},
                                                       std::tuple{"o5", 1., true}, std::tuple{"3d25", 3.25, false}}) {
                enter(width, text(QString::fromLatin1(typed)));
                QCOMPARE(crop.sideWidth, kept);
                QVERIFY2(told(invalid), typed);
            }
            QCOMPARE(width->text(), text(QStringLiteral("3d25"))); // le champ montre la marque qu'il relit
            auto* preset = w.findChild<QComboBox*>(QStringLiteral("cropPreset"));
            emit preset->activated(preset->findText(QStringLiteral("L x H x Résolution")));
            enter(width, QStringLiteral("2 in"));
            QVERIFY(told(false));
            enter(width, text(QStringLiteral("1o000 px"))); // l'unité tapée après n'est pas lue
            QVERIFY(crop.width == (CropLength{1, 1}));
            QVERIFY(told(true));
            enter(width, text(QStringLiteral("12d345 in")));
            QVERIFY(crop.width == (CropLength{12.345, 1}));
            QVERIFY(told(false));
            for (const char* typed : {"118d11", "118o11"}) { // la Résolution lit les deux
                enter(dpi, text(QString::fromLatin1(typed)));
                QCOMPARE(crop.resolution, 118.11);
                QVERIFY2(told(false), typed);
            }
            w.setTool(Tool::Type);
            QComboBox* size = nullptr;
            QTRY_VERIFY(([&] {
                for (QComboBox* b : w.findChildren<QComboBox*>(QStringLiteral("textSize")))
                    if (b->isVisible()) size = b;
                return size != nullptr;
            }()));
            for (const auto& [typed, kept, invalid] : {std::tuple{"50", 50., false}, std::tuple{"12o5", 12., true}, std::tuple{"1o000", 1., true},
                                                       std::tuple{"12d5", 12.5, false}, std::tuple{"o5", 12.5, true}}) {
                enter(size->lineEdit(), text(QString::fromLatin1(typed)));
                QCOMPARE(double(w.tools().text.size), kept);
                QVERIFY2(told(invalid), typed);
            }
            c->session()->setUnsaved(false);
        }
    }

    // Ajout et Suppression de point d'ancrage : Alt + glisser d'un point copie son sous-tracé ; ramené à son départ, rien ne
    // change ; avec Maj non plus (PhotoCraft #33085, #33470)
    void altDragCopiesSubpathFromAnchor()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        c->fitToWindow();
        Session* s = c->session();
        const img::Path p = squares();
        s->workPathFromPath(p, QStringLiteral("Tracé"));
        const auto path = [s] { return *s->pathAt(s->editedPath()); };
        const auto near = [](img::PathPoint a, double x, double y) { return std::abs(a.x - x) < 0.8 && std::abs(a.y - y) < 0.8; };
        const std::set<std::pair<int, int>> first{{0, 0}, {0, 1}, {0, 2}, {0, 3}}, second{{1, 0}, {1, 1}, {1, 2}, {1, 3}}, copy{{2, 0}, {2, 1}, {2, 2}, {2, 3}};
        for (const Tool tool : {Tool::AddAnchorPoint, Tool::DeleteAnchorPoint}) {
            w.setTool(tool);
            drag(c, {{200, 50}}, Qt::AltModifier); // un clic : le sous-tracé seulement
            const int steps = s->history().index();
            QCOMPARE(c->pathSelection(), second);
            QVERIFY(path() == p);
            drag(c, {{50, 50}, {70, 90}, {50, 50}}, Qt::AltModifier);
            QVERIFY(path() == p);
            QCOMPARE(s->history().index(), steps);
            QCOMPARE(c->pathSelection(), second); // les points d'avant l'appui
            drag(c, {{50, 50}, {60, 80}, {70, 90}}, Qt::AltModifier | Qt::ShiftModifier);
            QVERIFY(path() == p);
            QCOMPARE(s->history().index(), steps);
            drag(c, {{50, 50}, {60, 80}, {73, 87}}, Qt::AltModifier);
            QCOMPARE(path().subpaths.size(), size_t(3));
            QVERIFY(path().subpaths[0] == p.subpaths[0] && path().subpaths[1] == p.subpaths[1]);
            QVERIFY(near(path().subpaths[2].knots[0].anchor, 73, 87) && near(path().subpaths[2].knots[2].anchor, 173, 187));
            QCOMPARE(c->pathSelection(), copy);
            QCOMPARE(s->history().index(), steps + 1);
            QCOMPARE(label(s), QStringLiteral("Dupliquer les tracés"));
            s->undo();
            QVERIFY(path() == p);
        }
        w.setTool(Tool::AddAnchorPoint); // depuis un segment, l'autre nom d'étape
        drag(c, {{100, 50}, {110, 80}, {123, 87}}, Qt::AltModifier);
        QCOMPARE(path().subpaths.size(), size_t(3));
        QCOMPARE(label(s), QStringLiteral("Faire glisser le tracé"));
        s->undo();
        s->setUnsaved(false);
    }

    // Échelle de mesure : la ligne sous les champs suit la frappe, sur une ligne, sans élargir la boîte (PhotoCraft #17414)
    void measurementScaleReadout()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        w.command(QStringLiteral("image.analysis.setMeasurementScale.custom"))->trigger();
        QDialog* dlg = nullptr;
        QTRY_VERIFY((dlg = c->findChild<QDialog*>(QStringLiteral("measurementScaleDialog"))) && dlg->isVisible());
        auto* line = dlg->findChild<QLabel*>(QStringLiteral("measurementScaleRatio"));
        auto* pixels = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("measurementScalePixels"));
        auto* logical = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("measurementScaleLogical"));
        auto* units = dlg->findChild<QLineEdit*>(QStringLiteral("measurementScaleUnits"));
        QVERIFY(line && pixels && logical && units);
        QCOMPARE(line->text(), QStringLiteral("1 pixel(s) = 1,0000 pixels"));
        pixels->setValue(1234567);
        logical->setValue(2.5);
        units->setText(QStringLiteral("cm"));
        QCOMPARE(line->text(), QStringLiteral("1234567 pixel(s) = 2,5000 cm"));
        const QSize size = dlg->size(), least = dlg->minimumSizeHint();
        const QImage before = line->grab().toImage();
        units->setText(QString(300, QLatin1Char('m')));
        QTest::qWait(30);
        QCOMPARE(dlg->size(), size);
        QCOMPARE(dlg->minimumSizeHint(), least);
        QVERIFY(line->grab().toImage() != before);
        QVERIFY(line->height() < 2 * line->fontMetrics().height());
        dlg->reject();
        c->session()->setUnsaved(false);
    }

    // Boîte Créer en pouces : la borne et l'alerte sont dans cette unité
    void createShapeAlertInInches()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true, Qt::white, 100);
        w.setTool(Tool::Rectangle);
        QString text;
        double kept = -1, most = -2;
        whenDialog(&w, QStringLiteral("Créer un rectangle"), [&](QDialog* dlg) {
            const auto close = qScopeGuard([dlg] { dlg->reject(); });
            auto* width = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("shapeWidth"));
            width->actions().at(1)->trigger();
            most = width->maximum();
            width->setFocus();
            width->selectAll();
            QTest::keyClicks(width, QStringLiteral("400000"));
            QFocusEvent out(QEvent::FocusOut, Qt::TabFocusReason);
            QApplication::sendEvent(width, &out);
            const auto box = [dlg] { return dlg->findChild<QMessageBox*>(QStringLiteral("emptiedFieldAlert")); };
            if (!QTest::qWaitFor([&] { return box() != nullptr; }, 2000)) return;
            kept = width->value();
            text = box()->text();
            box()->button(QMessageBox::Ok)->click();
        });
        emit c->shapeDialogRequested(QPointF(50, 50));
        QCOMPARE(most, 3000.); // 300 000 pixels à 100 px/in
        QCOMPARE(kept, most);
        QVERIFY2(text.contains(QStringLiteral("3000")) && text.contains(QStringLiteral(" in")), qPrintable(text));
        QVERIFY(text.contains(QStringLiteral("La valeur la plus proche a été insérée")));
        c->session()->setUnsaved(false);
    }

    // Sélection d'objet au lasso : le même avis quand rien n'est trouvé
    void objectLassoNotFoundAlert()
    {
        const QString key = QStringLiteral("dialogs/objectNotFoundSkip");
        QSettings().remove(key);
        const auto restore = qScopeGuard([key] { QSettings().remove(key); });
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        c->fitToWindow();
        Session* s = c->session();
        w.setTool(Tool::ObjectSelection);
        w.tools().object.finder = true;
        w.tools().object.allLayers = false;
        w.tools().object.lasso = true;
        drag(c, {{70, 70}, {150, 75}, {145, 130}, {75, 125}}); // dans la couleur unie
        const auto alert = [&] { return c->findChild<QMessageBox*>(QStringLiteral("objectNotFound")); };
        QVERIFY(alert());
        QVERIFY(!s->doc().hasSelection());
        alert()->button(QMessageBox::Ok)->click();
        QTRY_VERIFY(!alert());
        s->setUnsaved(false);
    }

    // Molette sur Mode du Pot de peinture : les lignes grisées et les séparateurs sont sautés, sans repartir de l'autre bout (PhotoCraft #2061)
    void wheelOverModeSkipsGreyedRows()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(200, 150, true);
        Session* s = c->session();
        s->addLayer();
        w.setTool(Tool::PaintBucket);
        auto* mode = w.findChild<QComboBox*>(QStringLiteral("bucketMode"));
        QTRY_VERIFY(mode && mode->isVisible());
        c->setFocus();
        const auto wheel = [&](int notch) {
            const QPointF p = mode->rect().center();
            QEnterEvent in(p, p, mode->mapToGlobal(p));
            QApplication::sendEvent(mode, &in);
            QWheelEvent e(p, mode->mapToGlobal(p), {}, {0, 120 * notch}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(mode, &e);
            return mode->currentText();
        };
        for (const char* name : {"Fondu", "Derrière", "Effacer", "Obscurcir"}) QCOMPARE(wheel(-1), QString::fromUtf8(name));
        for (const char* name : {"Effacer", "Derrière", "Fondu", "Normal", "Normal"}) QCOMPARE(wheel(1), QString::fromUtf8(name));
        s->setActiveLayer(0);
        QTest::qWait(30);
        for (const char* name : {"Fondu", "Obscurcir"}) QCOMPARE(wheel(-1), QString::fromUtf8(name));
        s->setUnsaved(false);
    }
};
static const UiTestsIn<UiTest428ObjetsB> registered;
#include "test_428_objetsb.moc"

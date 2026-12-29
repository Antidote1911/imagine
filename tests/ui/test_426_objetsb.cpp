#include "common.h"

// Règles reprises de PhotoCraft : motif et tampon dans le calque vide, icône de panneau fermée d'une séance à l'autre, changement d'outil
// pendant un geste, Ctrl et le magnétisme, note du format des pixels, clic entre les plans de travail, noms de l'historique
class UiTest426ObjetsB : public UiTests {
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

    static void move(CanvasWidget* c, QPointF doc, Qt::KeyboardModifiers mods = {})
    {
        const QPointF p = at(c, doc);
        QMouseEvent e(QEvent::MouseMove, p, c->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, mods);
        QApplication::sendEvent(c, &e);
    }

    static void drag(CanvasWidget* c, QPointF from, QPointF to, Qt::KeyboardModifiers press = {}, Qt::KeyboardModifiers held = {})
    {
        QTest::mousePress(c, Qt::LeftButton, press, at(c, from));
        for (const double t : {0.3, 0.7, 1.0}) move(c, from + (to - from) * t, held);
        QTest::mouseRelease(c, Qt::LeftButton, held, at(c, to));
    }

    static QString label(Session* s) { return QString::fromStdString(s->history().label(s->history().index())); }

private slots:
    // Calque › Nouveau calque de remplissage › Motif : le calque de pixels vide actif devient le motif et garde ce que la boîte n'a pas changé
    void patternFillTakesEmptyLayer()
    {
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(80, 60, true)->session();
        const img::Document& d = s->doc();
        QAction* pattern = w.command(QStringLiteral("layer.newFillLayer.pattern"));
        const QString form = QStringLiteral("Nouveau calque"), box = QStringLiteral("Remplissage de motif");
        s->addLayer();
        QCOMPARE(d.emptyPixelLayer(), 1);
        s->doc().layer(1).name = "Fond de page";
        s->doc().layer(1).blend = img::BlendMode::Multiply;
        s->doc().layer(1).opacity = 128; // 50 % à peu près : la boîte arrondit, le calque garde sa valeur
        s->doc().layer(1).color = 2;
        s->commit(QStringLiteral("Propriétés"));
        const uint64_t uid = d.layer(1).uid;
        const int before = s->history().index();
        const auto open = [&](std::function<void(QDialog*)> act, bool keep) {
            whenDialog(&w, form, [&, act, keep](QDialog* dlg) {
                act(dlg);
                whenDialog(&w, box, [keep](QDialog* fill) { keep ? fill->accept() : fill->reject(); });
                dlg->accept();
            });
            pattern->trigger();
        };
        // Annuler rend le calque vide
        QString name;
        int opacity = 0, color = 0;
        open([&](QDialog* dlg) {
            name = dlg->findChild<QLineEdit*>(QStringLiteral("layerName"))->text();
            opacity = dlg->findChild<QSpinBox*>(QStringLiteral("layerOpacity"))->value();
            color = dlg->findChild<QComboBox*>(QStringLiteral("layerColor"))->currentIndex();
        }, false);
        QCOMPARE(name, QStringLiteral("Fond de page"));
        QCOMPARE(opacity, 50);
        QCOMPARE(color, 2);
        QCOMPARE(d.layerCount(), 2);
        QVERIFY(!d.layer(1).fill && d.layer(1).name == "Fond de page");
        QCOMPARE(s->history().index(), before);
        // Une seule valeur changée : le reste vient du calque
        open([](QDialog* dlg) { dlg->findChild<QComboBox*>(QStringLiteral("layerColor"))->setCurrentIndex(4); }, true);
        QCOMPARE(d.layerCount(), 2);
        QVERIFY(d.layer(1).fill && d.layer(1).fill->kind == img::FillContent::Kind::Pattern);
        QCOMPARE(d.layer(1).uid, uid);
        QCOMPARE(d.layer(1).name, std::string("Fond de page"));
        QVERIFY(d.layer(1).blend == img::BlendMode::Multiply);
        QCOMPARE(int(d.layer(1).opacity), 128);
        QCOMPARE(int(d.layer(1).color), 4);
        QCOMPARE(s->history().index(), before + 1);
        // Un calque au nom d'usine prend le nom du motif ; un calque peint reste, et le motif se pose au-dessus
        s->addLayer();
        open([](QDialog*) {}, true);
        QCOMPARE(d.layerCount(), 3);
        QVERIFY(d.layer(2).fill && QString::fromStdString(d.layer(2).name).startsWith(QStringLiteral("Motif ")));
        s->addLayer();
        s->doc().layer(3).pixels.fillRect({5, 5, 20, 20}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Peint"));
        open([](QDialog*) {}, true);
        QCOMPARE(d.layerCount(), 5);
        QVERIFY(!d.layer(3).fill && d.layer(4).fill);
        s->setUnsaved(false);
    }

    // L'étape enregistrée ne garde du calque de motif que ce qui a changé : rejouée sur un calque vide, elle lui laisse le reste
    void patternFillStepKeepsWhatChanged()
    {
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(80, 60, true)->session();
        const img::Document& d = s->doc();
        auto* panel = w.findChild<ActionsPanel*>();
        const auto sets = panel->sets();
        const auto restore = qScopeGuard([&] {
            panel->stop();
            panel->setSets(sets);
        });
        panel->setSets({img::ActionSet{.name = "Essai", .actions = {img::Action{.name = "Motif"}}}});
        panel->select({0, 0, -1});
        s->addLayer();
        s->doc().layer(1).blend = img::BlendMode::Screen;
        s->commit(QStringLiteral("Mode"));
        panel->startRecording();
        whenDialog(&w, QStringLiteral("Nouveau calque"), [&](QDialog* dlg) {
            dlg->findChild<QSpinBox*>(QStringLiteral("layerOpacity"))->setValue(40);
            whenDialog(&w, QStringLiteral("Remplissage de motif"), [](QDialog* fill) { fill->accept(); });
            dlg->accept();
        });
        w.command(QStringLiteral("layer.newFillLayer.pattern"))->trigger();
        panel->stop();
        const auto steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(steps.size(), size_t(1));
        const auto ops = img::atn::ops(steps[0].values);
        QVERIFY(ops.size() == 1 && ops[0].kind == img::atn::Op::Kind::NewFill);
        QCOMPARE(ops[0].v[0], double(img::BlendMode::Normal)); // le mode du calque n'était pas un choix
        QCOMPARE(ops[0].v[1], 40.0);
        QVERIFY(img::atn::parted(ops[0].text).first.empty());
        // Rejouée sur un autre calque vide
        s->addLayer();
        s->doc().layer(2).name = "Papier";
        s->doc().layer(2).blend = img::BlendMode::Overlay;
        s->commit(QStringLiteral("Mode"));
        const int before = s->history().index();
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(d.layerCount(), 3);
        QVERIFY(d.layer(2).fill && d.layer(2).fill->kind == img::FillContent::Kind::Pattern);
        QCOMPARE(d.layer(2).name, std::string("Papier"));
        QVERIFY(d.layer(2).blend == img::BlendMode::Overlay);
        QCOMPARE(int(d.layer(2).opacity), 102);
        QCOMPARE(s->history().index(), before + 1);
        // Sur un calque de motif, l'étape en ajoute un
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(d.layerCount(), 4);
        QVERIFY(d.layer(3).blend == img::BlendMode::Normal);
        s->setUnsaved(false);
    }

    // Une icône fermée seule le reste au lancement suivant
    void closedPanelIconIsRemembered()
    {
        QStringList pair;
        {
            MainWindow w;
            QVERIFY(shown(w));
            PanelIcons* icons = w.panelIcons();
            for (const QStringList& g : icons->groups())
                if (g.size() > 1 && pair.isEmpty() && icons->isRevealed(g[0]) && icons->isRevealed(g[1])) pair = g;
            QVERIFY(!pair.isEmpty());
            icons->closePanels({pair[0]});
            QCOMPARE(icons->closedPanels().contains(pair[0]), true);
            QVERIFY(w.close());
        }
        MainWindow w;
        QVERIFY(shown(w));
        PanelIcons* icons = w.panelIcons();
        QVERIFY(!icons->isRevealed(pair[0]));
        QVERIFY(icons->isRevealed(pair[1]));
        // Le menu Fenêtre la ramène, et elle reste ensuite
        w.command(QStringLiteral("window.panel.") + pair[0])->trigger();
        QVERIFY(icons->isRevealed(pair[0]));
        icons->close();
        QVERIFY(w.close());
        MainWindow again;
        QVERIFY(shown(again));
        QVERIFY(again.panelIcons()->isRevealed(pair[0]) && again.panelIcons()->isRevealed(pair[1]));
    }

    // Un autre outil choisi bouton tenu abandonne le glisser, sans rien valider (PhotoCraft #9223)
    void toolChangeDropsTheDrag()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        Session* s = c->session();
        const int states = s->history().count();
        // Un cadre de recadrage neuf : rien n'est recadré
        w.setTool(Tool::Crop);
        QTest::mousePress(c, Qt::LeftButton, {}, at(c, {60, 40}));
        move(c, {120, 90});
        move(c, {200, 150});
        w.setTool(Tool::Brush);
        move(c, {250, 170});
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(c, {250, 170}));
        QCOMPARE(s->docRect().size(), QSize(300, 200));
        QCOMPARE(s->history().count(), states);
        // Un cadre déjà réglé reprend sa forme d'avant le glisser, et c'est elle qui est validée
        w.setTool(Tool::Crop);
        drag(c, {60, 40}, {200, 150});
        const QRect frame = c->cropRect();
        QVERIFY(c->cropPending() && frame.width() < 300);
        const QPointF corner(frame.x() + frame.width(), frame.y() + frame.height());
        const QPoint grip = at(c, corner);
        QTest::mousePress(c, Qt::LeftButton, {}, grip);
        for (const QPoint by : {QPoint(-10, -10), QPoint(-30, -30)}) {
            QMouseEvent e(QEvent::MouseMove, QPointF(grip + by), c->mapToGlobal(QPointF(grip + by)), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(c, &e);
        }
        QVERIFY(c->cropRect() != frame);
        w.setTool(Tool::Move);
        QTest::mouseRelease(c, Qt::LeftButton, {}, grip);
        QCOMPARE(s->docRect().size(), frame.size());
        // Un rectangle de sélection ne se pose pas
        w.setTool(Tool::RectMarquee);
        const int before = s->history().count();
        QTest::mousePress(c, Qt::LeftButton, {}, at(c, {10, 10}));
        move(c, {40, 30});
        w.setTool(Tool::Brush);
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(c, {60, 50}));
        QVERIFY(!s->doc().hasSelection());
        QCOMPARE(s->history().count(), before);
        s->setUnsaved(false);
    }

    // Ctrl tenu pendant un glisser suspend le magnétisme : sélection, forme, cadre et ligne de redressement (PhotoCraft, SnapSuspend et #9277)
    void ctrlSuspendsSnapping()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        Session* s = c->session();
        c->zoomTo(1.0, c->rect().center());
        s->addGuide(img::Guide{.vertical = true, .position = 150}, QStringLiteral("Nouveau repère"));
        w.setTool(Tool::RectMarquee);
        drag(c, {40, 40}, {147, 90});
        QCOMPARE(s->doc().selection().bounds().w, 110);
        drag(c, {40, 100}, {147, 150}, {}, Qt::ControlModifier);
        QCOMPARE(s->doc().selection().bounds().w, 107);
        s->deselect();
        // Le cadre de recadrage, tracé puis redimensionné
        w.setTool(Tool::Crop);
        drag(c, {40, 40}, {147, 90});
        QCOMPARE(c->cropRect().width(), 110);
        c->cancelCrop();
        drag(c, {40, 40}, {147, 90}, {}, Qt::ControlModifier);
        QCOMPARE(c->cropRect().width(), 107);
        c->cancelCrop();
        // Ctrl trace une ligne de redressement : ses bouts restent sous le pointeur
        const bool classic = std::exchange(w.tools().crop.classic, true);
        const auto back = qScopeGuard([&] { w.tools().crop.classic = classic; });
        drag(c, {20, 20}, {280, 180});
        drag(c, {60, 100}, {147, 110}, Qt::ControlModifier, Qt::ControlModifier);
        const double turned = std::abs(c->cropFrame().angle);
        QVERIFY2(std::abs(turned - qRadiansToDegrees(std::atan2(10.0, 87.0))) < 0.01, qPrintable(QString::number(turned)));
        c->cancelCrop();
        s->setUnsaved(false);
    }

    // Affichage › Correction du format des pixels, remise à la main : l'étirement n'est qu'un aperçu (PhotoCraft #27928)
    void pixelCorrectionNote()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(100, 80, true);
        const QString key = QStringLiteral("dialogs/pixelCorrectionSkip");
        const auto restore = qScopeGuard([&, before = QSettings().value(key)] { before.isValid() ? QSettings().setValue(key, before) : QSettings().remove(key); });
        QSettings().remove(key);
        QAction* correction = w.command(QStringLiteral("view.pixelAspectRatioCorrection"));
        w.command(QStringLiteral("view.pixelAspectRatio.anamorphic2To1"))->trigger();
        int notes = 0;
        bool silence = false;
        QTimer watch;
        connect(&watch, &QTimer::timeout, &w, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box || box->objectName() != QLatin1String("pixelCorrectionNote")) return;
            ++notes;
            box->checkBox()->setChecked(silence);
            box->accept();
        });
        watch.start(5);
        correction->trigger();
        QCOMPARE(c->viewStretch(), 1.0);
        QCOMPARE(notes, 0); // rien quand on l'enlève
        correction->trigger();
        QCOMPARE(c->viewStretch(), 2.0);
        QCOMPARE(notes, 1);
        silence = true;
        correction->trigger();
        correction->trigger();
        QCOMPARE(notes, 2);
        correction->trigger();
        correction->trigger();
        QCOMPARE(notes, 2);
        resetWarningDialogs(); // Préférences › Réinitialiser toutes les boîtes d'avertissement
        correction->trigger();
        correction->trigger();
        QCOMPARE(notes, 3);
        c->session()->setUnsaved(false);
    }

    // Déplacement, sélection automatique : un clic entre deux plans de travail désélectionne les calques, un glisser en choisit (PhotoCraft #25460)
    void clickBetweenArtboardsDeselects()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 120, true);
        Session* s = c->session();
        s->addLayer();
        s->doc().layer(1).pixels.fillRect({20, 20, 30, 30}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Peint"));
        s->makeArtboard({0, 0, 100, 120}, QStringLiteral("Plan 1"));
        s->makeArtboard({200, 0, 100, 120}, QStringLiteral("Plan 2"));
        const img::Document& d = s->doc();
        int red = -1;
        for (int i = 0; i < d.layerCount(); ++i)
            if (d.layer(i).hasPixels() && !d.layer(i).group && d.layer(i).pixelAt(30 - d.layer(i).x, 30 - d.layer(i).y).r == 255 && d.layer(i).pixelAt(30 - d.layer(i).x, 30 - d.layer(i).y).g == 0) red = i;
        QVERIFY(red >= 0);
        w.setTool(Tool::Move);
        const bool autoSelect = std::exchange(w.tools().move.autoSelect, false);
        const auto back = qScopeGuard([&] { w.tools().move.autoSelect = autoSelect; });
        const QPointF gap(150, 60);
        const auto click = [&](Qt::KeyboardModifiers mods = {}) { QTest::mouseClick(c, Qt::LeftButton, mods, at(c, gap)); };
        s->setActiveLayer(red);
        click();
        QVERIFY(d.hasActive()); // sans sélection automatique
        w.tools().move.autoSelect = true;
        s->setActiveLayer(red);
        click(Qt::ShiftModifier);
        QCOMPARE(d.selectedLayers(), std::vector<int>{red});
        const int steps = s->history().count();
        click();
        QVERIFY(!d.hasActive() && d.selectedLayers().empty());
        QCOMPARE(s->history().count(), steps);
        // Le glisser parti de là choisit ce qu'il touche
        drag(c, gap, {30, 30});
        const auto picked = d.selectedLayers();
        QVERIFY(std::ranges::find(picked, red) != picked.end());
        s->setUnsaved(false);
    }

    // Historique : « Décalage » pour les flèches, « Dupliquer » pour Alt + glisser des pixels sélectionnés (PhotoCraft #11383)
    void moveStepNames()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(200, 120, true);
        Session* s = c->session();
        s->addLayer();
        s->doc().layer(1).pixels.fillRect({20, 20, 30, 30}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Peint"));
        w.setTool(Tool::Move);
        c->setFocus();
        const int start = s->history().index();
        drag(c, {30, 30}, {60, 40});
        QCOMPARE(label(s), QStringLiteral("Déplacement"));
        QTest::keyClick(c, Qt::Key_Right);
        QTest::keyClick(c, Qt::Key_Down);
        QCOMPARE(label(s), QStringLiteral("Décalage"));
        QVERIFY(s->history().index() > start + 1);
        s->endNudges();
        // Alt + flèche copie le calque : le nom du déplacement reste
        const int layers = s->doc().layerCount();
        QTest::keyClick(c, Qt::Key_Right, Qt::AltModifier);
        QCOMPARE(s->doc().layerCount(), layers + 1);
        QCOMPARE(label(s), QStringLiteral("Déplacement"));
        // Des pixels sélectionnés : un glisser les déplace, Alt + glisser les copie ; reprendre la copie ne fait pas d'autre état
        const img::Rect b = img::contentBounds(*s->doc().activeLayer());
        s->combineSelection(img::Mask::rect(200, 120, b), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        const QPointF middle(b.x + b.w / 2., b.y + b.h / 2.);
        drag(c, middle, middle + QPointF(40, 20), Qt::AltModifier, Qt::AltModifier);
        QCOMPARE(label(s), QStringLiteral("Dupliquer"));
        const int copied = s->history().count();
        QVERIFY(s->hasFloatingPixels());
        drag(c, middle + QPointF(40, 20), middle + QPointF(45, 30));
        QCOMPARE(s->history().count(), copied);
        QCOMPARE(label(s), QStringLiteral("Dupliquer"));
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest426ObjetsB> registered;
#include "test_426_objetsb.moc"

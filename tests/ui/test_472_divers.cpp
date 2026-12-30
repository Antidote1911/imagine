#include "common.h"

#include "../../src/ui/channelspanel.h"

// Règles de PhotoCraft du 30 décembre : couche de ton direct, Aperçu du motif, Sélectionner et masquer, champs, dépôt d'une forme
class UiTest472Divers : public UiTests {
    Q_OBJECT

private slots:
    // L'encre prend la place de la sélection, en une étape ; Annuler rend la sélection (PhotoCraft #32125)
    void spotTakesSelection()
    {
        Session s(img::Document(40, 30), QStringLiteral("Nouveau"));
        s.combineSelection(img::Mask::rect(40, 30, {5, 5, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        const int before = s.history().index();
        QSignalSpy changed(&s, &Session::selectionChanged);
        QVERIFY(s.newSpotChannel({}));
        QVERIFY(!s.doc().hasSelection() && s.doc().channels.size() == 1 && changed.size() >= 1);
        QCOMPARE(int(s.doc().channels[0].plane.value(7, 7)), 255);
        QCOMPARE(int(s.doc().channels[0].plane.value(30, 20)), 0);
        QCOMPARE(s.history().index(), before + 1);
        s.undo();
        QVERIFY(s.doc().hasSelection() && s.doc().channels.empty());
    }

    // Ctrl + clic sur Créer une couche : la boîte d'une couche de ton direct
    void spotFromNewButton()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(40, 30, true)->session();
        QWidget* dock = w.panel(QStringLiteral("channels"));
        auto* panel = dock ? dock->findChild<ChannelsPanel*>() : nullptr;
        if (!panel) panel = qobject_cast<ChannelsPanel*>(dock);
        QVERIFY(panel);
        auto* add = panel->findChild<QToolButton*>(QStringLiteral("newChannel"));
        QVERIFY(add);
        QSignalSpy asked(panel, &ChannelsPanel::newSpotRequested);
        QString shown;
        QTimer::singleShot(0, &w, [&] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) shown = dlg->objectName(), dlg->reject();
        });
        QTest::mouseClick(add, Qt::LeftButton, Qt::ControlModifier);
        QCOMPARE(asked.size(), 1);
        QCOMPARE(shown, QStringLiteral("newSpotChannel"));
        QVERIFY(s->doc().channels.empty());
        QTest::mouseClick(add, Qt::LeftButton);
        QCOMPARE(s->doc().channels.size(), size_t(1));
        QVERIFY(!s->doc().channels[0].spot && asked.size() == 1);
        s->setUnsaved(false);
    }

    // La note vient à la mise en marche, pas à l'arrêt ; Ne plus afficher la coupe
    void patternPreviewNote()
    {
        QSettings().remove(QStringLiteral("dialogs/patternPreviewSkip"));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(40, 30, true);
        QAction* pattern = w.command(QStringLiteral("view.patternPreview"));
        const auto note = [&] { return w.findChild<QMessageBox*>(QStringLiteral("patternPreviewNote")); };
        pattern->trigger();
        QVERIFY(pattern->isChecked() && note() && note()->text().contains(QStringLiteral("objets dynamiques")));
        note()->accept();
        QTRY_VERIFY(!note());
        pattern->trigger();
        QVERIFY(!pattern->isChecked() && !note());
        pattern->trigger();
        QVERIFY(note());
        note()->checkBox()->setChecked(true);
        note()->accept();
        QTRY_VERIFY(!note());
        pattern->trigger();
        pattern->trigger();
        QVERIFY(pattern->isChecked() && !note());
    }

    // Sélectionner et masquer : refusé en Couleurs indexées, même avec une sélection
    void selectAndMaskModes()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(40, 30, true)->session();
        const auto select = [&] { s->combineSelection(img::Mask::rect(40, 30, {5, 5, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle")); };
        select();
        QAction* command = w.command(QStringLiteral("select.selectAndMask"));
        QTRY_VERIFY(command->isEnabled() && s->canSelectAndMask());
        s->doc().color.format.mode = img::ColorMode::Indexed;
        emit s->layersChanged();
        select();
        QVERIFY(s->doc().hasSelection() && !s->canSelectAndMask() && !s->selectAndMaskMode());
        QTRY_VERIFY(!command->isEnabled());
        s->setUnsaved(false);
    }

    // Les flèches de Taille du texte de paragraphe : 100, ou 1000 avec Maj, depuis la valeur telle quelle (PhotoCraft #29457)
    void paragraphSizeArrows()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(200, 150, true);
        QList<double> seen;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            auto* width = dlg->findChildren<QDoubleSpinBox*>().value(0);
            seen << width->value();
            for (const auto& [key, mods] : {std::pair(Qt::Key_Up, Qt::KeyboardModifiers()), std::pair(Qt::Key_Up, Qt::KeyboardModifiers(Qt::ShiftModifier)),
                                            std::pair(Qt::Key_Down, Qt::KeyboardModifiers()), std::pair(Qt::Key_Down, Qt::KeyboardModifiers(Qt::ShiftModifier)),
                                            std::pair(Qt::Key_Down, Qt::KeyboardModifiers())}) {
                QTest::keyClick(width, key, mods);
                seen << width->value();
            }
            dlg->reject();
        });
        emit c->paragraphSizeRequested(QRectF(20, 20, 99.5, 60));
        QCOMPARE(seen, (QList<double>{99.5, 199.5, 1199.5, 1099.5, 99.5, 0}));
    }

    // Tourbillon et Ondulation : le nom souligne sa lettre, Alt + cette lettre va au champ
    void filterFieldKeys()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(40, 30, true);
        c->session()->addLayer();
        c->session()->doc().activeLayer()->pixels.fillRect({0, 0, 20, 20}, {200, 20, 20, 255});
        QMap<QString, QStringList> names;
        for (const char* id : {"filter.distort.twirl", "filter.distort.ripple"}) {
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                for (const QLabel* l : dlg->findChildren<QLabel*>())
                    if (l->buddy() && l->text().startsWith(QLatin1Char('&'))) names[QLatin1String(id)] << l->text();
                dlg->reject();
            });
            w.command(QLatin1String(id))->trigger();
        }
        QCOMPARE(names.value(QStringLiteral("filter.distort.twirl")), QStringList{QStringLiteral("&Angle :")});
        QStringList ripple = names.value(QStringLiteral("filter.distort.ripple"));
        ripple.sort();
        QCOMPARE(ripple, (QStringList{QStringLiteral("&Quantité :"), QStringLiteral("&Taille :")}));
        c->session()->setUnsaved(false);
    }

    // Toutes les formes choisies, et celles d'un groupe ; une forme masquée n'en donne pas (PhotoCraft #30852)
    void guidesFromShapes()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(200, 200, true)->session();
        const auto shape = [&](double at) {
            img::Path path;
            img::Subpath sub;
            sub.closed = true;
            for (const auto [x, y] : {std::pair{at, at}, std::pair{at + 20, at}, std::pair{at + 20, at + 20}, std::pair{at, at + 20}})
                sub.knots.push_back({.anchor = {x, y}, .in = {x, y}, .out = {x, y}});
            path.subpaths = {sub};
            return s->newShapeLayer(path, {}, QStringLiteral("Forme"), std::nullopt, QStringLiteral("Forme"));
        };
        QAction* guides = w.command(QStringLiteral("view.newGuidesFromShape"));
        QVERIFY(!guides->isEnabled());
        const int a = shape(10), b = shape(100);
        QVERIFY(a >= 0 && b > a);
        s->setLayerSelection({a, b}, b);
        QTRY_VERIFY(guides->isEnabled());
        guides->trigger();
        QCOMPARE(int(s->doc().guides.size()), 8);
        s->undo();
        s->setLayerSelection({a, b}, b);
        QVERIFY(s->groupSelected(QStringLiteral("Groupe 1")));
        QVERIFY(s->doc().activeLayer()->group);
        QTRY_VERIFY(guides->isEnabled());
        guides->trigger();
        QCOMPARE(int(s->doc().guides.size()), 8);
        s->setUnsaved(false);
    }

    // Supprimer est grisé quand aucun calque ne resterait (PhotoCraft #30492)
    void deleteKeepsALayer()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(40, 40, true)->session();
        QAction *del = w.command(QStringLiteral("layer.delete")), *hidden = w.command(QStringLiteral("layer.delete.hiddenLayers"));
        QTRY_VERIFY(!del->isEnabled());
        s->addLayer();
        QTRY_VERIFY(del->isEnabled());
        s->setLayerSelection({0, 1}, 1);
        QTRY_VERIFY(!del->isEnabled());
        s->setActiveLayer(1);
        s->setLayerVisible(1, false);
        QTRY_VERIFY(hidden->isEnabled());
        s->setLayerVisible(0, false);
        QTRY_VERIFY(!hidden->isEnabled());
        s->setUnsaved(false);
    }

    // Chaque document garde son information ; un nouveau prend la dernière choisie (PhotoCraft #27867)
    void statusItemPerDocument()
    {
        using Info = MainWindow::StatusInfo;
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.setStatusInfo(Info::DocumentSizes);
        CanvasWidget *a = w.newDocument(40, 40, true), *b = w.newDocument(50, 50, true);
        auto* tabs = w.documentArea()->tabs();
        w.setStatusInfo(Info::LayerCount);
        QVERIFY(w.statusInfoText().startsWith(QStringLiteral("Calques")));
        tabs->setCurrentIndex(w.documentArea()->indexOf(a));
        QVERIFY(w.statusInfoText().startsWith(QStringLiteral("Doc :")));
        QMenu* menu = w.findChild<QToolButton*>(QStringLiteral("statusInfoMenu"))->menu();
        emit menu->aboutToShow();
        QVERIFY(menu->actions().at(int(Info::DocumentSizes))->isChecked());
        CanvasWidget* c = w.newDocument(60, 60, true);
        QVERIFY(w.statusInfoText().startsWith(QStringLiteral("Calques")));
        w.setStatusInfo(Info::DocumentDimensions, a); // depuis le cadre d'un autre document
        QVERIFY(w.statusInfoText().startsWith(QStringLiteral("Calques")));
        for (CanvasWidget* one : {a, b, c}) one->session()->setUnsaved(false);
        w.setStatusInfo(Info::DocumentSizes);
    }
};
static const UiTestsIn<UiTest472Divers> registered;

#include "test_472_divers.moc"

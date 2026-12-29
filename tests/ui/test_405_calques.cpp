#include "common.h"
#include "../../src/ui/optionsbar.h"
#include "../../src/ui/toolbox.h"

// Panneau Calques, compositions, remplissage : troisième passage, lot 405
class UiTest405Calques : public UiTests {
    Q_OBJECT

    static QString label(const Session* s) { return QString::fromStdString(s->history().label(s->history().index())); }
    static int paint(Session* s, const char* name, const QRect& r, img::Rgba8 color)
    {
        int at = -1;
        s->editLayers([&](img::Document& d) {
            at = d.addLayer(name);
            d.layer(at).pixels.fillRect({r.x(), r.y(), r.width(), r.height()}, color);
            d.setActive(at);
            return true;
        }, QStringLiteral("Scène"));
        return at;
    }
    static void show(MainWindow& w)
    {
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
    }
    static img::Rect bounds(const Session* s) { return img::contentBounds(*s->doc().activeLayer()); }
    static img::Pattern quarters() // rouge, vert, bleu, noir : le carreau de 20 se reconnaît partout
    {
        const auto& groups = PatternLibrary::instance().groups();
        for (const auto& g : groups)
            for (const auto& p : g.items) return p;
        return {};
    }

private slots:
    // Remplir sans sélection prend aussi les pixels du calque hors de la zone de travail (#17466) ; une sélection et un masque non
    void fillPastCanvas()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(40, 40, false)->session();
        const int first = s->history().index();
        paint(s, "A", {-10, -8, 30, 30}, {255, 0, 0, 255});
        const img::Rect all{-10, -8, 50, 48};
        QVERIFY(s->fill(img::Rgba8{0, 0, 255, 255}, {}, QStringLiteral("Remplir"), nullptr));
        QVERIFY(bounds(s) == all);
        QCOMPARE(s->doc().activeLayer()->pixelAt(-10, -8).b, uint8_t(255));
        s->undo();
        // Le motif garde l'origine de la zone de travail
        const img::Pattern p = quarters();
        QVERIFY(p.valid());
        QVERIFY(s->fill(img::Rgba8{}, {}, QStringLiteral("Remplir"), &p));
        QVERIFY(s->doc().activeLayer()->pixelAt(-3, -2) == p.at(-3, -2));
        QVERIFY(s->doc().activeLayer()->pixelAt(-3, -2) != (img::Rgba8{255, 0, 0, 255}));
        s->undo();
        s->selectAll();
        QVERIFY(s->fill(img::Rgba8{0, 0, 255, 255}, {}, QStringLiteral("Remplir"), nullptr));
        QVERIFY(s->doc().activeLayer()->pixelAt(-5, -5) == (img::Rgba8{255, 0, 0, 255}));
        s->undo();
        s->undo();
        // Avec l'historique, un calque que la source n'a pas s'efface en entier
        s->setHistorySource(first);
        QVERIFY(s->fillHistoryUsable());
        QCOMPARE(s->fillHistory({}, QStringLiteral("Remplir")), QString());
        QVERIFY(bounds(s).empty());
        s->undo();
        img::FillOptions half;
        half.opacity = 0.5f;
        QCOMPARE(s->fillHistory(half, QStringLiteral("Remplir")), QString());
        const img::Rgba8 faded = s->doc().activeLayer()->pixelAt(0, 0);
        QVERIFY(std::abs(int(faded.a) - 128) <= 1 && faded.r == faded.a && faded.g == 0); // la moitié du rouge, prémultipliée
        s->undo();
        half.preserveTransparency = true; // une source vide ne change pas la couleur
        QCOMPARE(s->fillHistory(half, QStringLiteral("Remplir")), QString());
        QVERIFY(s->doc().activeLayer()->pixelAt(0, 0) == (img::Rgba8{255, 0, 0, 255}));
        s->setUnsaved(false);
    }

    // Un motif par script s'arrête aussi au plan de travail du calque, aux mêmes places que sur toute la zone (#17467)
    void scriptedFillStaysOnArtboard()
    {
        MainWindow w;
        show(w);
        const img::Rect board{17, 13, 60, 50};
        const img::Pattern p = quarters();
        img::ScriptedPattern script;
        script.script = img::PatternScript::SymmetryFill;
        std::vector<img::Rgba8> free;
        for (const bool boarded : {false, true}) {
            Session* s = w.newDocument(120, 90, false)->session();
            s->editLayers([&](img::Document& d) {
                if (boarded) img::makeArtboard(d, board, {}, "Plan", false);
                d.setActive(d.addLayer("Dedans"));
                return true;
            }, QStringLiteral("Scène"));
            QString why;
            QVERIFY2(s->fillScripted(p, script, {}, QStringLiteral("Remplir"), &why), qPrintable(why));
            const img::Layer& l = *s->doc().activeLayer();
            if (boarded) QVERIFY(!bounds(s).empty() && bounds(s).intersected(board) == bounds(s));
            size_t k = 0, differ = 0;
            for (int y = board.y; y < board.bottom(); ++y)
                for (int x = board.x; x < board.right(); ++x, ++k) {
                    if (!boarded) free.push_back(l.pixelAt(x, y));
                    else differ += !(l.pixelAt(x, y) == free[k]);
                }
            QCOMPARE(differ, size_t(0));
        }
    }

    // La boîte Remplir montre la Pipette sans changer d'outil (#14654)
    void fillShowsEyedropper()
    {
        MainWindow w;
        show(w);
        w.newDocument(40, 40, true);
        auto* pages = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>();
        w.setTool(Tool::Eyedropper);
        const int eyedropper = pages->currentIndex();
        w.setTool(Tool::Lasso);
        const int own = pages->currentIndex();
        QVERIFY(own != eyedropper);
        int during = -1;
        bool kept = false;
        QTimer::singleShot(0, this, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            during = pages->currentIndex();
            kept = w.tools().tool == Tool::Lasso;
            dlg->reject();
        });
        w.command(QStringLiteral("edit.fill"))->trigger();
        QCOMPARE(during, eyedropper);
        QVERIFY(kept);
        QCOMPARE(pages->currentIndex(), own);
    }

    // Ctrl + clic sur Créer un calque, enregistré dans une action puis relu, aussi par un fichier d'actions (#4475)
    void newLayerBelowInActions()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(60, 40, true)->session();
        const img::Document& d = s->doc();
        paint(s, "A", {0, 0, 10, 10}, {255, 0, 0, 255});
        paint(s, "B", {5, 5, 10, 10}, {0, 255, 0, 255}); // 0 : l'arrière-plan ; 1 : A ; 2 : B
        auto* panel = w.findChild<ActionsPanel*>();
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Calque"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        QTest::mouseClick(w.findChild<LayersPanel*>()->findChild<QToolButton*>(QStringLiteral("newLayerButton")), Qt::LeftButton, Qt::ControlModifier);
        panel->stop();
        QVERIFY(d.layerCount() == 4 && d.active() == 2 && d.layer(3).name == "B");
        const std::vector<img::ActionStep> steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(steps.size(), size_t(1));
        QCOMPARE(steps[0].command, std::string("layer.new.layer"));
        QVERIFY(steps[0].values == std::vector<std::string>{img::atn::kGroupBelow});
        s->undo();
        for (const bool file : {false, true}) {
            if (file) {
                img::atn::Report report;
                panel->setSets(img::atn::read(img::atn::write({img::ActionSet{"Essai", {img::Action{.name = "Fichier", .steps = steps}}}}, report), report));
                QCOMPARE(panel->sets()[0].actions[0].steps.size(), size_t(1));
            }
            s->setActiveLayer(2);
            panel->select({0, 0, -1});
            panel->play();
            QCOMPARE(d.layerCount(), 4);
            QCOMPARE(d.active(), 2);
            QVERIFY(d.layer(1).name == "A" && d.layer(3).name == "B" && !d.layer(2).group);
            QVERIFY(img::contentBounds(d.layer(2)).empty());
            QVERIFY(!QApplication::activeModalWidget());
            s->undo();
            QCOMPARE(d.layerCount(), 3);
        }
        s->setUnsaved(false);
    }

    // Double-clic sur le nom d'une composition : il se change sur place ; à côté, la boîte des options (#6496)
    void compRenamedInPlace()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(60, 40, false)->session();
        s->editLayers([](img::Document& d) {
            for (const char* name : {"Une", "Deux"}) img::newLayerComp(d, name, "", true, true, true);
            return true;
        }, QStringLiteral("Scène"));
        w.showPanel(QStringLiteral("layerComps"));
        auto* panel = w.findChild<LayerCompsPanel*>();
        QVERIFY(panel);
        panel->resize(300, 200);
        QListWidget* list = panel->list();
        QTRY_VERIFY(list->isVisible());
        const auto name = [&](int row) { return QString::fromStdString(s->doc().comps.list[static_cast<size_t>(row)].name); };
        const auto rename = [&](int row, const QString& text, Qt::Key key) {
            const QRect r = list->visualItemRect(list->item(row + 1));
            const QPoint at(r.left() + 34, r.center().y());
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, at);
            QTest::mouseDClick(list->viewport(), Qt::LeftButton, {}, at);
            auto* field = list->findChild<QLineEdit*>(QStringLiteral("compRename"));
            QVERIFY(field);
            QCOMPARE(field->text(), name(row));
            field->selectAll();
            QTest::keyClicks(field, text);
            QTest::keyClick(field, key);
            QTest::qWait(20);
        };
        const int before = s->history().index();
        rename(1, QStringLiteral("Trois"), Qt::Key_Escape);
        QCOMPARE(name(1), QStringLiteral("Deux"));
        QVERIFY(list->isVisible()); // Échap ne referme pas le volet qui porte le champ
        rename(1, QStringLiteral("  "), Qt::Key_Return);
        QCOMPARE(name(1), QStringLiteral("Deux"));
        QCOMPARE(s->history().index(), before);
        rename(1, QStringLiteral("Trois"), Qt::Key_Return);
        QCOMPARE(name(1), QStringLiteral("Trois"));
        QCOMPARE(name(0), QStringLiteral("Une"));
        QCOMPARE(label(s), QStringLiteral("Renommer la composition de calques"));
        QCOMPARE(s->history().index(), before + 1);
        // À côté du nom, la boîte
        bool asked = false;
        QTimer::singleShot(0, this, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            asked = dlg->objectName() == QStringLiteral("layerCompOptionsDialog");
            dlg->reject();
        });
        const QRect r = list->visualItemRect(list->item(2));
        QTest::mouseDClick(list->viewport(), Qt::LeftButton, {}, {r.right() - 80, r.center().y()});
        QVERIFY(asked);
    }

    // Ctrl + clic sur la vignette de l'Arrière-plan : un simple clic (#7165). Ctrl au-dessus d'une vignette : la main et le signe
    // de ce que fait le clic (#7824)
    void thumbnailLoads()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(60, 40, true)->session();
        const int a = paint(s, "A", {0, 0, 10, 10}, {255, 0, 0, 255});
        paint(s, "B", {0, 0, 10, 10}, {0, 0, 255, 255});
        s->toggleLayerSelected(a);
        QCOMPARE(s->doc().selectedLayers().size(), size_t(2));
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 3);
        const auto thumb = [&](int row) {
            const QRect r = list->visualItemRect(list->item(row));
            return QPoint(r.left() + 45, r.center().y());
        };
        const auto hover = [&](QPoint at, Qt::KeyboardModifiers mods) {
            QMouseEvent move(QEvent::MouseMove, QPointF(at), QPointF(list->viewport()->mapToGlobal(at)), Qt::NoButton, Qt::NoButton, mods);
            QApplication::sendEvent(list->viewport(), &move);
            return list->viewport()->cursor();
        };
        const Qt::CursorShape plain = hover(thumb(1), {}).shape();
        QVERIFY(plain != Qt::BitmapCursor);
        const QCursor load = hover(thumb(1), Qt::ControlModifier);
        QCOMPARE(load.shape(), Qt::BitmapCursor);
        QVERIFY(hover(thumb(1), Qt::ControlModifier | Qt::ShiftModifier).pixmap().toImage() != load.pixmap().toImage());
        QCOMPARE(hover(thumb(2), Qt::ControlModifier).shape(), plain); // l'Arrière-plan
        const QRect r = list->visualItemRect(list->item(1));
        QCOMPARE(hover({r.left() + 110, r.center().y()}, Qt::ControlModifier).shape(), plain); // le nom
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::ControlModifier, thumb(2));
        QTRY_COMPARE(s->doc().active(), 0);
        QCOMPARE(s->doc().selectedLayers().size(), size_t(1));
        QVERIFY(!s->doc().hasSelection());
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::ControlModifier, thumb(1));
        QTRY_VERIFY(s->doc().hasSelection());
        QCOMPARE(s->doc().active(), 0); // le calque choisi ne change pas
    }

    // Un nouveau calque de remplissage met Propriétés au premier plan (#4028)
    void fillLayerShowsProperties()
    {
        MainWindow w;
        show(w);
        w.newDocument(60, 40, true);
        w.showPanel(QStringLiteral("properties"));
        QTRY_VERIFY(w.propertiesPanel()->isVisible());
        w.togglePanel(QStringLiteral("properties"));
        QTRY_VERIFY(!w.propertiesPanel()->isVisible());
        QTimer closer;
        connect(&closer, &QTimer::timeout, this, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
        });
        closer.start(20);
        w.command(QStringLiteral("layer.newFillLayer.gradient"))->trigger();
        closer.stop();
        QVERIFY(w.currentSession()->doc().activeLayer()->fill);
        QTRY_VERIFY(w.propertiesPanel()->isVisible());
    }
};

static const UiTestsIn<UiTest405Calques> registered;
#include "test_405_calques.moc"

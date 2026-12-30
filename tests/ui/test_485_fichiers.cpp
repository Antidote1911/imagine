#include "common.h"

#include "canvaswidget.h"
#include "core/path.h"
#include "core/textstyles.h"
#include "optionsbar.h"
#include "recovery.h"
#include "session.h"
#include "textstylespanel.h"
#include "toolpresets.h"

#include <QProgressDialog>

// Lot 485 : tracés, styles de texte et outils prédéfinis
class UiTest485Fichiers : public UiTests {
    Q_OBJECT

    static CanvasWidget* open(MainWindow& w, int width, int height)
    {
        w.resize(1300, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true);
        c->zoomTo(1.0, QPointF(c->width() / 2., c->height() / 2.));
        return c;
    }

    static void drag(CanvasWidget* c, QPointF from, QPointF to, Qt::KeyboardModifiers mods = {})
    {
        const auto at = [&](QPointF p) { return c->fromDoc(p).toPoint(); };
        QTest::mousePress(c, Qt::LeftButton, mods, at(from));
        for (const QPointF p : {(from + to) / 2, to}) {
            QMouseEvent move(QEvent::MouseMove, at(p), c->mapToGlobal(at(p)), Qt::NoButton, Qt::LeftButton, mods);
            QApplication::sendEvent(c, &move);
        }
        QTest::mouseRelease(c, Qt::LeftButton, mods, at(to));
    }

    static bool near(img::PathPoint p, QPointF q, double by = 2) { return std::hypot(p.x - q.x(), p.y - q.y()) <= by; }

    static void showPanel(MainWindow& w, const char* id)
    {
        QAction* a = w.command(QLatin1String(id));
        QVERIFY(a);
        const QString dock = QString::fromLatin1(id).section(u'.', -1);
        for (QWidget* x : QApplication::allWidgets())
            if (auto* d = qobject_cast<ads::CDockWidget*>(x); d && d->objectName() == dock) {
                if (d->isClosed()) a->trigger();
                if (d->isInFloatingContainer()) d->dockManager()->addDockWidget(ads::LeftDockWidgetArea, d); // une fenêtre flottante ne prend pas le clavier ici
                d->setAsCurrentTab();
            }
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
    }
    template <class W> static W* anywhere(const char* name) // un panneau derrière un autre n'est plus un enfant de la fenêtre
    {
        for (QWidget* x : QApplication::allWidgets())
            if (auto* f = qobject_cast<W*>(x); f && f->objectName() == QLatin1String(name)) return f;
        return nullptr;
    }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // Sélection directe : un segment courbe tiré se plie, ses ancrages restent ; avec « Contraindre le déplacement du tracé », ses
    // tangentes gardent leur direction, sauf avec une touche (PhotoCraft #13214, ses mesures à la moitié de l'échelle)
    void curvedSegmentBends()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 400, 300);
        QVERIFY(c);
        Session* s = c->session();
        s->newPath(QStringLiteral("Tracé"));
        const img::Knot a{{200, 225}, {200, 225}, {250, 175}, true}, b{{350, 225}, {300, 275}, {350, 225}, true};
        for (const bool on : {false, true}) {
            w.setTool(Tool::Move);
            s->pathAt(0)->subpaths = {img::Subpath{.closed = false, .knots = {a, b}}};
            s->pathEdited(QStringLiteral("Tracé"));
            s->setActivePath(0);
            w.setTool(Tool::DirectSelection);
            auto* box = w.findChild<OptionsBar*>()->findChild<QCheckBox*>(QStringLiteral("pathConstrainDragging"));
            QTRY_VERIFY(box && box->isVisible());
            QCOMPARE(box->isChecked(), false);
            if (on) box->click();
            QCOMPARE(w.tools().constrainPathDragging, on);
            const int before = s->history().index();
            drag(c, {275, 225}, {275, 200});
            const auto& k = s->paths()[0].path.subpaths.at(0).knots;
            QCOMPARE(s->history().index(), before + 1);
            QVERIFY(k[0].anchor == a.anchor && k[1].anchor == b.anchor);
            const QString got = QStringLiteral("%1,%2 %3,%4").arg(k[0].out.x).arg(k[0].out.y).arg(k[1].in.x).arg(k[1].in.y);
            QVERIFY2(near(k[0].out, on ? QPointF(263.75, 161.25) : QPointF(250, 141.5)), qPrintable(got));
            QVERIFY2(near(k[1].in, on ? QPointF(310.45, 264.55) : QPointF(300, 241.7)), qPrintable(got));
        }
        // Réinitialiser l'outil la décoche
        w.findChild<OptionsBar*>()->resetTools(false);
        QVERIFY(!w.tools().constrainPathDragging);
        s->setUnsaved(false);
    }

    // Conversion de point : le bout d'une tangente, tirée du point ou saisie, se pose sur un repère, pas sur le bord du document
    // ni sur un calque ; Ctrl ne l'aimante pas (PhotoCraft #33382)
    void convertPointHandlesSnapToGuides()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 300, 300);
        QVERIFY(c);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({180, 20, 40, 40}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Carré"));
        s->setGuides({img::Guide{true, 150.}}, QStringLiteral("Repère"));
        s->newPath(QStringLiteral("Tracé"));
        const auto reset = [&](img::Knot k) {
            w.setTool(Tool::Move);
            s->pathAt(0)->subpaths = {img::Subpath{.closed = false, .knots = {img::Knot::corner(60, 250), k, img::Knot::corner(270, 250)}}};
            s->pathEdited(QStringLiteral("Tracé"));
            s->setActivePath(0);
            w.setTool(Tool::ConvertPoint);
        };
        const auto knot = [&]() -> img::Knot { return s->paths()[0].path.subpaths.at(0).knots.at(1); };
        reset(img::Knot::corner(100, 120));
        QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({60, 250}).toPoint()); // montre les points
        drag(c, {100, 120}, {147, 100});
        QCOMPARE(knot().out.x, 150.0);
        QVERIFY2(near(knot().in, {50, 140}), qPrintable(QStringLiteral("%1,%2").arg(knot().in.x).arg(knot().in.y)));
        drag(c, {150, knot().out.y}, {178, 90}); // la même tangente, saisie, près du bord du calque
        QVERIFY(std::abs(knot().out.x - 178) < 1.5 && knot().out.x != 180);
        drag(c, {knot().out.x, knot().out.y}, {147, 80});
        QCOMPARE(knot().out.x, 150.0);
        drag(c, {150, knot().out.y}, {240, 3}); // le bord du document
        QVERIFY(knot().out.y != 0);
        s->setUnsaved(false);
    }

    // Styles de paragraphe : Maj + clic et Alt + clic appliquent à un calque de texte ce qu'applique un clic (PhotoCraft #31493),
    // Maj + clic de même un style de caractère (#27583) ; dans une saisie, Alt + clic efface encore les remplacements
    void styleModifierClicks()
    {
        for (const bool paragraph : {true, false}) {
            std::optional<img::TextContent> plain;
            for (const auto mods : {Qt::KeyboardModifiers(), Qt::KeyboardModifiers(Qt::ShiftModifier), Qt::KeyboardModifiers(Qt::AltModifier)}) {
                MainWindow w;
                CanvasWidget* c = open(w, 300, 200);
                QVERIFY(c);
                Session* s = c->session();
                img::TextContent t;
                t.text = "abcd";
                t.m = {1, 0, 0, 1, 20, 90};
                t.size = 12;
                s->editTextStyleList([&](img::Document& d) { return img::createTextStyle(d, paragraph, "Doux", t); });
                t.size = 40;
                const int layer = s->newTextLayer(t);
                s->commit(QStringLiteral("Texte"));
                showPanel(w, paragraph ? "window.panel.paragraphStyles" : "window.panel.characterStyles");
                auto* list = anywhere<QListWidget>(paragraph ? "paragraphStylesList" : "characterStylesList");
                QVERIFY(list);
                QTRY_COMPARE(list->count(), 2);
                QVERIFY(!list->item(1)->toolTip().contains(QStringLiteral("Alt")));
                const int before = s->history().index();
                QTest::mouseClick(list->viewport(), Qt::LeftButton, mods, list->visualItemRect(list->item(1)).center());
                const img::TextContent now = *s->doc().layer(layer).text;
                if (!mods) plain = now;
                const bool applied = paragraph || !(mods & Qt::AltModifier);
                QCOMPARE(s->history().index(), before + (applied ? 1 : 0));
                QVERIFY(applied ? now == *plain : now.charStyle.empty());
                if (paragraph) QCOMPARE(now.size, 40.f);
                w.dropDocuments();
            }
        }
    }

    // Plus de groupes l'un dans l'autre que n'en garde un enregistrement : celui-ci le dit, la copie de secours les rend tous
    void deepGroupsComeBackFromTheCopy()
    {
        std::vector<img::Layer> stack(1);
        stack[0].name = "Fond";
        stack[0].pixels.fillRect({0, 0, 8, 8}, {200, 30, 30, 255});
        stack[0].depth = 1200;
        for (int k = 1199; k >= 0; --k) {
            img::Layer g;
            g.group = true;
            g.depth = k;
            stack.push_back(std::move(g));
        }
        img::Document doc(8, 8), back;
        doc.restore(std::move(stack), 0);
        QTemporaryDir dir;
        QString error;
        QVERIFY(!Session::writeCopy(doc, dir.filePath(QStringLiteral("a.imagine")), error) && error.contains(QStringLiteral("1000")));
        RecoveryStore store(dir.filePath(QStringLiteral("Recovery")));
        const QString key = store.newKey();
        QVERIFY2(store.write(key, doc, {}, error), qPrintable(error));
        QVERIFY2(store.read(key, back, error), qPrintable(error));
        QVERIFY(img::encodeDocument(back) == img::encodeDocument(doc));
    }

    // Un geste qui attend l'historique alors qu'un menu est ouvert : pas de boîte, que le menu empêcherait de répondre, mais l'attente
    // se dit dans la barre d'état et sous le pointeur ; le menu fermé en route, la boîte se montre
    void historyWaitUnderAMenu()
    {
        for (const bool closes : {false, true}) {
            MainWindow w;
            CanvasWidget* c = open(w, 100, 80);
            QVERIFY(c);
            QMenu menu;
            menu.addAction(QStringLiteral("a"));
            menu.popup(w.mapToGlobal(QPoint(100, 100)));
            QTRY_VERIFY(QApplication::activePopupWidget());
            QElapsedTimer clock;
            clock.start();
            std::atomic<bool> stop{false};
            bool said = false, box = false, pointer = false;
            c->session()->waitHistory([&] {
                said = said || w.statusBar()->currentMessage().contains(QStringLiteral("historique"));
                pointer = pointer || (QGuiApplication::overrideCursor() && QGuiApplication::overrideCursor()->shape() == Qt::WaitCursor);
                const auto* waiting = w.findChild<QProgressDialog*>(QStringLiteral("asideDialog"));
                box = box || (waiting && waiting->isVisible());
                if (closes && said) menu.close();
                QTest::qSleep(5);
                return clock.elapsed() > 5000 || (said && pointer && (box || (!closes && clock.elapsed() > 900)));
            }, stop);
            QVERIFY(said && pointer && !stop);
            QCOMPARE(box, closes);
            QVERIFY(!QGuiApplication::overrideCursor() && !w.statusBar()->currentMessage().contains(QStringLiteral("historique")));
            menu.close();
            w.dropDocuments();
        }
    }

    // Sélecteur d'outils prédéfinis, une liste qui défile : un clic sous la dernière ligne ne laisse aucune ligne en surbrillance et
    // garde le défilement ; la barre de défilement ne désélectionne rien ; Bas n'éclaire que la ligne choisie (PhotoCraft #32015)
    void presetPickerKeepsItsScroll()
    {
        ToolState tools;
        const auto& presets = ToolPresetLibrary::instance().presets();
        QVERIFY(presets.size() > 4);
        ToolPresetList picker(&tools, true);
        picker.currentOnly()->setChecked(false);
        picker.setFixedSize(300, 220);
        picker.show();
        picker.refresh();
        QVERIFY(QTest::qWaitForWindowExposed(&picker));
        QListWidget* list = picker.list();
        QScrollBar* bar = list->verticalScrollBar();
        QTRY_VERIFY(bar->maximum() > 0);
        const auto choose = [&](int row) {
            tools.toolPreset = presets[size_t(row)].name;
            tools.toolPresetId = presets[size_t(row)].id;
            picker.mark();
        };
        choose(0);
        QTest::mouseClick(bar, Qt::LeftButton, {}, {bar->width() / 2, bar->height() - bar->width() - 4});
        QVERIFY(bar->value() > 0);
        QCOMPARE(list->currentRow(), 0);
        QCOMPARE(tools.toolPresetId, presets[0].id);
        bar->setValue(bar->maximum());
        const int at = bar->value();
        const QPoint blank(20, list->viewport()->height() - 1);
        if (!list->itemAt(blank)) {
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, blank);
            QVERIFY(!list->currentItem() && list->selectedItems().isEmpty() && tools.toolPreset.isEmpty());
            QCOMPARE(bar->value(), at);
        } else {
            tools.toolPreset.clear();
            picker.mark();
            QCOMPARE(bar->value(), at);
        }
        for (int row = 0; row < 2; ++row) {
            QTest::keyClick(list, Qt::Key_Down);
            QCOMPARE(list->currentRow(), row);
            QCOMPARE(list->selectedItems(), QList<QListWidgetItem*>{list->item(row)});
        }
    }
};

static const UiTestsIn<UiTest485Fichiers> registered;
#include "test_485_fichiers.moc"

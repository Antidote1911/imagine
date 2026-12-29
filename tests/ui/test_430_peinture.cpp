#include "common.h"

#include "mainwindow_p.h"

#include "core/contentfill.h"
#include "core/plugin.h"
#include "panelicons.h"

#include <DockAreaTitleBar.h>

// Aperçu du motif : la sélection et le Correcteur passent d'un bord à l'autre ; Remplir d'après le contenu avec des pièces
// tournées, réduites et retournées ; Dernier filtre rouvre un module externe ; « Réduire » un groupe de panneaux ; courbure
// des formes de flou
class UiTest430Peinture : public UiTests {
    Q_OBJECT

    static CanvasWidget* open(MainWindow& w, int width, int height)
    {
        w.resize(1500, 1000);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* canvas = w.newDocument(width, height, true);
        if (!QTest::qWaitFor([&] { return canvas->width() > 300; })) return nullptr;
        canvas->fitToWindow();
        return canvas;
    }
    static ads::CDockWidget* dockOf(MainWindow& w, const char* id) { return w.findChild<ads::CDockManager*>()->findDockWidget(QLatin1String(id)); }
    static void drag(CanvasWidget* c, QPointF from, QPointF to)
    {
        QTest::mousePress(c, Qt::LeftButton, {}, c->fromDoc(from).toPoint());
        QTest::mouseMove(c, c->fromDoc((from + to) / 2).toPoint());
        QTest::mouseMove(c, c->fromDoc(to).toPoint());
        QTest::mouseRelease(c, Qt::LeftButton, {}, c->fromDoc(to).toPoint());
    }
    // La boîte ouverte par run, réglée par act puis validée
    static bool inDialog(const std::function<void()>& run, const std::function<void(QDialog*)>& act, bool ok = true)
    {
        bool seen = false;
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, &timer, [&] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!d || seen) return;
            seen = true;
            timer.stop();
            const auto close = qScopeGuard([&] { ok ? d->accept() : d->reject(); });
            act(d);
        });
        timer.start(10);
        run();
        return seen;
    }
    static void shot(QWidget* w, const char* name)
    {
        if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) w->grab().save(dir + u'/' + QLatin1String(name));
    }
    // La ligne d'un menu ouvert par un clic droit sur l'onglet du panneau ; faux si elle manque ou est grisée
    static bool pickInTabMenu(MainWindow& w, const char* id, const QString& label, bool* checked = nullptr)
    {
        QWidget* tab = dockOf(w, id)->tabWidget();
        bool found = false;
        QTimer::singleShot(0, tab, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if (!menu) return;
            QAction* run = nullptr;
            for (QAction* a : menu->actions())
                if (a->text() == label && a->isEnabled()) run = a;
            if (run && checked) *checked = run->isChecked();
            menu->close();
            found = run;
            if (run && !checked) run->trigger();
        });
        QContextMenuEvent e(QContextMenuEvent::Mouse, {5, 5}, tab->mapToGlobal(QPoint(5, 5)));
        QApplication::sendEvent(tab, &e);
        return found;
    }

private slots:
    // Aperçu du motif : la sélection déplacée au-delà du bord revient par l'autre ; sans l'aperçu, elle s'y arrête
    void outlineWrapsInPatternPreview()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 120, 80);
        QVERIFY(canvas);
        Session* s = canvas->session();
        w.setTool(Tool::RectMarquee);
        for (const bool wrap : {false, true}) {
            canvas->setPatternPreview(wrap);
            s->doc().setSelection(img::Mask::rect(120, 80, {90, 20, 20, 20}));
            drag(canvas, {100, 30}, {122, 30}); // de 22 px : 112 à 132
            const img::Mask& m = s->doc().selection();
            QCOMPARE(m.at(115, 30), 255);
            QCOMPARE(m.at(105, 30), 0);
            QCOMPARE(m.at(5, 30), wrap ? 255 : 0);
            QCOMPARE(m.at(20, 30), 0);
        }
        s->setUnsaved(false);
    }

    // Les pixels sélectionnés, déplacés avec l'outil Déplacement, reviennent de même, et leur sélection avec eux
    void movedPixelsWrapInPatternPreview()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 120, 80);
        QVERIFY(canvas);
        Session* s = canvas->session();
        for (const bool wrap : {false, true}) {
            canvas->setPatternPreview(wrap);
            s->deselect();
            s->addLayer();
            const int layer = s->doc().active();
            s->doc().layer(layer).pixels.fillRect({90, 20, 20, 20}, {200, 0, 0, 255});
            s->pixelsChanged(QRect(0, 0, 120, 80));
            s->commit(QStringLiteral("Tache"));
            s->doc().setSelection(img::Mask::rect(120, 80, {90, 20, 20, 20}));
            w.setTool(Tool::Move);
            drag(canvas, {100, 30}, {122, 30});
            s->finishLate();
            QCOMPARE(int(s->doc().layer(layer).pixelAt(115, 30).r), 200);
            QCOMPARE(int(s->doc().layer(layer).pixelAt(95, 30).a), 0);
            QCOMPARE(int(s->doc().layer(layer).pixelAt(5, 30).a), wrap ? 255 : 0);
            QCOMPARE(s->doc().selection().at(5, 30), wrap ? 255 : 0);
            s->doc().layer(layer).visible = false;
        }
        // Un objet dynamique ne se coupe pas au bord : la sélection qui le suit non plus (PhotoCraft #21860)
        s->deselect();
        s->addLayer();
        s->doc().layer(s->doc().active()).pixels.fillRect({90, 20, 20, 20}, {0, 0, 200, 255});
        s->pixelsChanged(QRect(0, 0, 120, 80));
        s->commit(QStringLiteral("Objet"));
        QVERIFY(w.convertToSmartObject());
        s->doc().setSelection(img::Mask::rect(120, 80, {90, 20, 20, 20}));
        drag(canvas, {100, 30}, {122, 30});
        QCOMPARE(s->doc().selection().at(115, 30), 255);
        QCOMPARE(s->doc().selection().at(5, 30), 0);
        s->setUnsaved(false);
    }

    // Correcteur en Aperçu du motif : l'aperçu pendant le trait se raccorde déjà par-delà le bord
    void healingPreviewCrossesTheEdge()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 120, 80);
        QVERIFY(canvas);
        Session* s = canvas->session();
        const auto ground = [](int x) { return uint8_t(140 + 60 * std::sin(x * 2 * std::numbers::pi / 120)); };
        for (int x = 0; x < 120; ++x) s->doc().layer(0).pixels.fillRect({x, 0, 1, 80}, {ground(x), ground(x), ground(x), 255});
        s->doc().layer(0).pixels.fillRect({114, 34, 6, 12}, {0, 0, 0, 255});
        s->doc().layer(0).pixels.fillRect({0, 34, 6, 12}, {0, 0, 0, 255});
        s->commit(QStringLiteral("Fond"));
        canvas->setPatternPreview(true);
        w.setTool(Tool::Healing);
        ToolState& t = w.tools();
        t.heal.brush.size = 24;
        t.heal.brush.hardness = 1;
        t.heal.brush.smoothing.enabled = false;
        t.heal.usePattern = false;
        CloneSlot& slot = t.clone.slot();
        slot = {};
        slot.source = QPointF(60, 40);
        slot.owner = s;
        t.clone.aligned = false;
        QTest::mousePress(canvas, Qt::LeftButton, {}, canvas->fromDoc({112, 40}).toPoint());
        QTest::mouseMove(canvas, canvas->fromDoc({128, 40}).toPoint());
        const auto value = [&](int x) { return int(s->doc().layer(0).pixels.pixel((x + 120) % 120, 40).r); };
        const auto jump = [&] {
            int most = 0;
            for (int x = 108; x < 133; ++x) most = std::max(most, std::abs(value(x) - value(x + 1)));
            return most;
        };
        QTRY_VERIFY_WITH_TIMEOUT(value(3) > 60 && value(117) > 60, 3000); // les taches ne se voient plus
        QVERIFY2(jump() <= 12, qPrintable(QString::number(jump())));
        for (const int x : {30, 60, 96}) QCOMPARE(value(x), int(ground(x))); // loin du trait, rien ne bouge
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->fromDoc({128, 40}).toPoint());
        QTRY_VERIFY(!s->healing());
        QVERIFY2(jump() <= 8, qPrintable(QString::number(jump())));
        s->setUnsaved(false);
    }

    // Remplir, Contenu pris en compte : rotation, échelle et miroir éteints au départ, gardés ensuite, et enregistrés dans l'étape
    void fillTurnsItsSources()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 90, 70);
        QVERIFY(canvas);
        Session* s = canvas->session();
        for (int y = 0; y < 70; ++y)
            for (int x = 0; x < 90; ++x) {
                const uint8_t v = uint8_t(60 + (x * 7 + y * 3 + (x * x / 5) % 23 * 6) % 160);
                s->doc().layer(0).pixels.fillRect({x, y, 1, 1}, {v, uint8_t(255 - v), uint8_t(x * 2), 255});
            }
        s->doc().setSelection(img::Mask::rect(90, 70, {35, 25, 18, 16}));
        s->commit(QStringLiteral("Fond"));
        img::Plane plain = s->doc().layer(0), turned = plain;
        const img::Rect all{0, 0, 90, 70};
        QVERIFY(!img::contentAwareFill(plain, s->doc().selection(), all, img::BlendMode::Normal, 1, false).empty());
        img::contentAwareFill(turned, s->doc().selection(), all, img::BlendMode::Normal, 1, false, true, {}, nullptr, false, {true, false, true});
        const auto same = [&](const img::Plane& wanted, const img::Plane* got = nullptr) {
            if (!got) got = &s->doc().layer(0);
            for (int y = 0; y < 70; ++y)
                for (int x = 0; x < 90; ++x)
                    if (got->pixels.pixel(x, y) != wanted.pixels.pixel(x, y)) return false;
            return true;
        };
        QVERIFY(!same(plain, &turned)); // les pièces tournées changent bien les pixels
        const char* const names[] = {"fillColorAdaptation", "fillRotationAdaptation", "fillScaleAdaptation", "fillMirror"};
        const auto fill = [&](const std::array<bool, 4>& shown, const std::array<bool, 4>& set) {
            return inDialog([&] { w.command(QStringLiteral("edit.fill"))->trigger(); }, [&](QDialog* d) {
                auto* contents = d->findChild<QComboBox*>();
                contents->setCurrentIndex(contents->findText(QStringLiteral("Contenu pris en compte")));
                for (size_t i = 0; i < 4; ++i) {
                    auto* box = d->findChild<QCheckBox*>(QLatin1String(names[i]));
                    QVERIFY2(box && box->isVisible(), names[i]);
                    QCOMPARE(box->isChecked(), shown[i]);
                    box->setChecked(set[i]);
                }
                shot(d, "430-remplir.png");
                contents->setCurrentIndex(contents->findText(QStringLiteral("Noir")));
                QVERIFY(!d->findChild<QCheckBox*>(QStringLiteral("fillMirror"))->isVisible());
                contents->setCurrentIndex(contents->findText(QStringLiteral("Contenu pris en compte")));
            });
        };
        const std::array<bool, 4> start{true, false, false, false}, both{true, true, false, true};
        QVERIFY(fill(start, start));
        QVERIFY(same(plain));
        s->undo();
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        const auto restore = qScopeGuard([&, saved = panel->sets()] { panel->stop(); panel->setSets(saved); });
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "A"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        QVERIFY(fill(start, both));
        panel->stop();
        QVERIFY(same(turned));
        s->undo();
        // L'étape rejoue les mêmes cases, et la boîte les a gardées
        const auto steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(int(steps.size()), 1);
        const auto op = img::atn::op(steps[0].values);
        QVERIFY(op && op->kind == img::atn::Op::Kind::Fill && op->v[0] == 'a');
        QCOMPARE(int(op->v[4]), img::atn::Op::FillColor | img::atn::Op::FillRotation | img::atn::Op::FillMirror);
        panel->playAction(0, 0);
        QVERIFY(same(turned));
        s->undo();
        QVERIFY(fill(both, start));
        QVERIFY(same(plain));
        s->setUnsaved(false);
    }

    // Alt + clic sur Dernier filtre rouvre la boîte d'un module externe, sur un calque et sur un objet dynamique
    void lastFilterReopensAPlugin()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        for (const char* name : {"invert.wasm", "posterize.wasm"})
            QVERIFY(QFile::copy(QStringLiteral(IMAGINE_TEST_FIXTURES) + QLatin1Char('/') + QLatin1String(name), dir.filePath(QLatin1String(name))));
        QSettings().setValue(QStringLiteral("prefs/extraPluginsOn"), true);
        QSettings().setValue(QStringLiteral("prefs/extraPluginsFolder"), dir.path());
        QSettings().remove(QStringLiteral("plugins/params"));
        const auto restore = qScopeGuard([] {
            QSettings().remove(QStringLiteral("prefs/extraPluginsOn"));
            QSettings().remove(QStringLiteral("prefs/extraPluginsFolder"));
            QSettings().remove(QStringLiteral("plugins/params"));
            img::plugin::registry::clear();
        });
        MainWindow w;
        CanvasWidget* canvas = open(w, 40, 30);
        QVERIFY(canvas);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 40, 30}, {60, 120, 200, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Fond"));
        QString invert, posterize;
        for (const auto& p : img::plugin::registry::list())
            (QFileInfo(QString::fromStdString(p->source())).fileName() == QStringLiteral("invert.wasm") ? invert : posterize) = QString::fromStdString(p->id());
        QVERIFY(!invert.isEmpty() && !posterize.isEmpty());
        QAction* const last = w.command(QStringLiteral("filter.lastFilter"));
        const auto levels = [](QDialog* d) { return d->findChild<QDoubleSpinBox*>(QStringLiteral("plugin_niveaux")); };
        const auto withAlt = [&] {
            QTest::keyPress(&w, Qt::Key_Alt, Qt::AltModifier);
            const auto up = qScopeGuard([&] { QTest::keyRelease(&w, Qt::Key_Alt); });
            last->trigger();
        };
        QVERIFY(inDialog([&] { w.runPlugin(posterize); }, [&](QDialog* d) { levels(d)->setValue(2); }));
        const int once = s->history().index();
        QCOMPARE(s->render().pixelColor(5, 5), QColor(0, 0, 255));
        QTRY_VERIFY(last->isEnabled());
        double shown = 0;
        QVERIFY(inDialog(withAlt, [&](QDialog* d) {
            QVERIFY(levels(d));
            shown = levels(d)->value();
        }, false));
        QCOMPARE(shown, 2.);
        QCOMPARE(s->history().index(), once); // Annuler : rien de plus
        // Un module sans réglage n'a rien à rouvrir : il s'applique encore
        w.runPlugin(invert);
        const QColor inverted = s->render().pixelColor(5, 5);
        QTRY_VERIFY(last->isEnabled());
        QVERIFY(!inDialog(withAlt, [](QDialog*) {}));
        QVERIFY(s->render().pixelColor(5, 5) != inverted);
        // Sur un objet dynamique, un filtre dynamique de plus
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        QVERIFY(inDialog([&] { w.runPlugin(posterize); }, [&](QDialog* d) { levels(d)->setValue(3); }));
        QTRY_VERIFY(last->isEnabled());
        QVERIFY(inDialog(withAlt, [&](QDialog* d) {
            QVERIFY(levels(d));
            shown = levels(d)->value();
            levels(d)->setValue(2);
        }));
        QCOMPARE(shown, 3.);
        QCOMPARE(int(s->doc().activeLayer()->smart->filters.size()), 2);
        s->setUnsaved(false);
    }

    // « Réduire » ne laisse au groupe que ses onglets, donne sa place à ses voisins, et revient avec l'espace de travail
    void panelGroupIsReduced()
    {
        const QString reduce = QStringLiteral("Réduire");
        QSettings().remove(QStringLiteral("window/docks"));
        {
            MainWindow w;
            QVERIFY(open(w, 60, 40));
            ads::CDockAreaWidget *layers = dockOf(w, "layers")->dockAreaWidget(), *color = dockOf(w, "color")->dockAreaWidget();
            const int before = color->height(), free = layers->height();
            QVERIFY(before > 100);
            QVERIFY(pickInTabMenu(w, "color", reduce));
            QVERIFY2(color->height() < 60, qPrintable(QString::number(color->height())));
            QTRY_VERIFY(layers->height() > free);
            QVERIFY(color->titleBar()->isVisible() && !dockOf(w, "color")->isVisible() && !dockOf(w, "color")->isClosed());
            bool checked = false;
            QVERIFY(pickInTabMenu(w, "color", reduce, &checked));
            QVERIFY(checked);
            shot(&w, "430-reduit.png");
            // La fenêtre change de hauteur : le groupe reste réduit à ses onglets
            w.resize(1500, 800);
            QTest::qWait(50);
            w.resize(1500, 1000);
            QTest::qWait(50);
            QVERIFY2(color->height() < 60, qPrintable(QString::number(color->height())));
            // Un autre onglet du groupe le développe, à sa hauteur d'avant
            dockOf(w, "swatches")->setAsCurrentTab();
            QTRY_VERIFY2(std::abs(color->height() - before) <= 12, qPrintable(QStringLiteral("%1 %2").arg(color->height()).arg(before)));
            QVERIFY(dockOf(w, "swatches")->isVisible());
            // Fenêtre › Nuancier aussi, au lieu de fermer le panneau
            QVERIFY(pickInTabMenu(w, "swatches", reduce));
            QVERIFY(color->height() < 60);
            w.togglePanel(QStringLiteral("swatches"));
            QVERIFY(dockOf(w, "swatches")->isVisible());
            QTRY_VERIFY(color->height() > 100);
            // Tous réduits : la colonne garde sa place, la fenêtre aussi
            const QSize size = w.size();
            for (const char* id : {"swatches", "properties", "layers"}) QVERIFY(pickInTabMenu(w, id, reduce));
            QTest::qWait(50);
            QCOMPARE(w.size(), size);
            shot(&w, "430-tous-reduits.png");
            const auto top = [&](const char* id) { return dockOf(w, id)->dockAreaWidget()->titleBar()->mapTo(&w, QPoint()).y(); }; // les onglets
            QVERIFY2(top("properties") - top("swatches") < 70 && top("layers") - top("properties") < 60, // l'un sous l'autre, sans trou
                     qPrintable(QStringLiteral("%1 %2 %3").arg(top("swatches")).arg(top("properties")).arg(top("layers"))));
            QVERIFY(w.currentCanvas()->height() > 400);
            QVERIFY(pickInTabMenu(w, "layers", reduce));
            QVERIFY(dockOf(w, "layers")->isVisible());
            w.close();
        }
        MainWindow w;
        QVERIFY(open(w, 60, 40));
        QVERIFY(!dockOf(w, "swatches")->isVisible() && !dockOf(w, "swatches")->isClosed());
        QTRY_VERIFY(dockOf(w, "swatches")->dockAreaWidget()->height() < 60);
        QVERIFY(dockOf(w, "layers")->isVisible());
        w.command(QStringLiteral("workspace.reset"))->trigger();
        QTRY_VERIFY(dockOf(w, "color")->isVisible() && dockOf(w, "color")->dockAreaWidget()->height() > 100);
        w.close();
    }

    // Un panneau sorti de la colonne d'icônes puis fermé quitte l'espace de travail : son icône ne revient qu'avec le menu Fenêtre
    void closedPanelLeavesTheIconColumn()
    {
        QSettings().remove(QStringLiteral("window/docks"));
        MainWindow w;
        QVERIFY(open(w, 60, 40));
        PanelIcons* icons = w.panelIcons();
        const QString history = QStringLiteral("history");
        QToolButton* icon = nullptr;
        for (auto* b : icons->findChildren<QToolButton*>())
            if (b->accessibleName() == QStringLiteral("Historique")) icon = b;
        QVERIFY(icon && icons->isRevealed(history));
        QTest::mousePress(icon, Qt::LeftButton, {}, QPoint(15, 15));
        QTest::mouseMove(icon, QPoint(-30, 25));
        QTest::mouseRelease(icons, Qt::LeftButton, {}, QPoint(-150, 80));
        QVERIFY(icons->isDetached(history));
        dockOf(w, "history")->toggleView(false);
        QVERIFY(!icons->isDetached(history) && !icons->isRevealed(history) && !icon->isVisible());
        QVERIFY(icons->isRevealed(QStringLiteral("actions")));
        QVERIFY(!w.command(QStringLiteral("window.panel.history"))->isChecked());
        // Fenêtre le ramène où il flottait (lot 431)
        w.command(QStringLiteral("window.panel.history"))->trigger();
        QVERIFY(icons->isDetached(history) && !icon->isVisible());
        w.close();
    }

    // Modifier les formes de flou : le point du milieu d'une flèche la courbe, et la traînée suit l'arc
    void blurShapesBend()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 240, 160);
        QVERIFY(canvas);
        Session* s = canvas->session();
        for (int x = 0; x < 240; x += 20) s->doc().layer(0).pixels.fillRect({x, 70, 6, 20}, {0, 0, 0, 255});
        s->commit(QStringLiteral("Traits"));
        const QImage original = s->render();
        canvas->zoomTo(2, QPointF(canvas->rect().center()));
        const auto field = [](QDialog* d, const char* name) { return d->findChild<QDoubleSpinBox*>(QLatin1String(name)); };
        const auto at = [&](QPointF p) { return canvas->mapToGlobal(canvas->fromDoc(p).toPoint()); };
        QString bent;
        const auto run = [&](const std::function<void(QDialog*)>& act) { return inDialog([&] { w.command(QStringLiteral("filter.blurGallery.pathBlur"))->trigger(); }, act); };
        QVERIFY(run([&](QDialog* d) { field(d, "galleryAmount")->setValue(80); }));
        const QImage straight = s->render();
        s->undo();
        QVERIFY(run([&](QDialog* d) {
            field(d, "galleryAmount")->setValue(80);
            d->findChild<QCheckBox*>("galleryEditShapes")->setChecked(true);
            QVERIFY(field(d, "galleryEndBend")->isVisible());
            QCOMPARE(field(d, "galleryEndBend")->value(), 0.);
            auto* state = d->findChild<QLineEdit*>("blurGalleryState");
            field(d, "galleryStartBend")->setValue(120);
            field(d, "galleryEndBend")->setValue(120);
            bent = state->text();
            QCOMPARE(QJsonDocument::fromJson(bent.toUtf8())["paths"][0]["ends"].toArray().size(), 6);
            // À la souris : le milieu de la flèche de la fin, au bout de (192, 80), à 200 %. Sa corde commence à la moitié de
            // l'anneau (22 px d'écran) et finit 80 px après lui
            field(d, "galleryEndBend")->setValue(0);
            const double from = 192 + 5.5, to = 192 + 11 + 80, middle = (from + to) / 2;
            imagepick::dragAt(d, at({middle, 80}), at({middle, 65}));
            const double wanted = 4 * std::atan(2 * 15 / (to - from)) * 180 / std::numbers::pi;
            QVERIFY2(std::abs(field(d, "galleryEndBend")->value() - wanted) <= 3, qPrintable(QStringLiteral("%1 %2").arg(field(d, "galleryEndBend")->value()).arg(wanted)));
            QCOMPARE(field(d, "galleryEndAngle")->value(), 0.);
            field(d, "galleryEndBend")->setValue(120);
            QCOMPARE(state->text(), bent);
            shot(d, "430-courbure.png");
            shot(d->findChild<QWidget*>("canvasDrag"), "430-courbure-image.png");
        }));
        const QImage curved = s->render();
        QVERIFY(curved != straight && curved != original);
        // La traînée droite reste entre les lignes 70 et 90 ; l'arc en sort
        const auto grey = [](const QImage& i, int y) {
            int most = 255;
            for (int x = 60; x < 180; ++x) most = std::min(most, qGray(i.pixel(x, y)));
            return most;
        };
        QCOMPARE(grey(straight, 64), 255);
        QVERIFY(grey(curved, 64) < 250 || grey(curved, 95) < 250);
        // L'état se relit ; une courbure hors plage est refusée
        const auto state = [](const QString& t) { return std::vector<std::string>{"l:" + t.toStdString()}; };
        QVERIFY(recordedBlurGallery(state(bent)));
        QString bad = bent;
        bad.replace(QStringLiteral("120,120]"), QStringLiteral("120,190]"));
        QVERIFY(bad != bent && !recordedBlurGallery(state(bad)));
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest430Peinture> registered;
#include "test_430_peinture.moc"

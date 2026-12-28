#include "common.h"
#include "../../src/ui/optionsbar.h"
#include "../../src/ui/toolbox.h"

// Panneau Calques, styles, objets dynamiques, plans de travail et cadres : second passage du lot 404
class UiTest404Calques : public UiTests {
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
    static img::SmartFilter filter(const char* name)
    {
        img::SmartFilter f;
        f.command = "filter.essai";
        f.name = name;
        f.fn = [](img::Plane&, const img::FilterArea&, const img::Mask&) { return img::Rect{}; };
        return f;
    }
    static QStringList filters(const Session* s, int layer)
    {
        QStringList out;
        for (const img::SmartFilter& f : s->doc().layer(layer).smart->filters) out << QString::fromStdString(f.name);
        return out;
    }
    static QList<img::FxKind> kinds(const Session* s, int layer)
    {
        QList<img::FxKind> out;
        if (const auto& style = s->doc().layer(layer).style)
            for (const img::Effect& e : style->items) out << e.kind;
        return out;
    }
    static QPoint rowPoint(LayersPanel* panel, const QString& text, int from, double at)
    {
        auto* list = panel->findChild<QListWidget*>();
        for (int r = from; r < list->count(); ++r)
            if (list->item(r)->text() == text) {
                const QRect box = list->visualItemRect(list->item(r));
                return {box.left() + 100, box.top() + int(at * box.height())};
            }
        return {-1, -1};
    }
    static void show(MainWindow& w)
    {
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
    }

private slots:
    // Un filtre dynamique glissé dans sa pile (#4897), sur un autre objet dynamique ou sur la corbeille (#4271)
    void smartFiltersMoveAndCross()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(60, 40, false)->session();
        const int a = paint(s, "A", {0, 0, 10, 10}, {255, 0, 0, 255}), b = paint(s, "B", {20, 0, 10, 10}, {0, 0, 255, 255});
        for (const int i : {a, b}) {
            s->setActiveLayer(i);
            w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
            QVERIFY(s->doc().layer(i).smart);
        }
        QVERIFY(s->editSmartFilters(b, QStringLiteral("Scène"), [](img::SmartObject& sm) {
            sm.filters = {filter("Un"), filter("Deux"), filter("Trois")};
            sm.filterMask = img::LayerMask(255);
        }));
        QCoreApplication::processEvents();
        LayersPanel* panel = w.findChild<LayersPanel*>();
        const uint64_t uid = s->doc().layer(b).uid;
        const int states = s->history().count();
        // Un, le premier appliqué, au-dessus de Trois ; puis sous Deux ; puis sur « Filtres dynamiques »
        QVERIFY(panel->dropFx(uid, -10, rowPoint(panel, QStringLiteral("Trois"), 0, 0.2), false));
        QCOMPARE(filters(s, b), QStringList({"Deux", "Trois", "Un"}));
        QCOMPARE(label(s), QStringLiteral("Déplacer le filtre dynamique"));
        QCOMPARE(s->history().count(), states + 1);
        QCoreApplication::processEvents();
        QVERIFY(panel->dropFx(uid, -12, rowPoint(panel, QStringLiteral("Deux"), 0, 0.8), false));
        QCOMPARE(filters(s, b), QStringList({"Un", "Deux", "Trois"}));
        QCoreApplication::processEvents();
        QVERIFY(panel->dropFx(uid, -10, rowPoint(panel, QStringLiteral("Filtres dynamiques"), 0, 0.5), false));
        QCOMPARE(filters(s, b), QStringList({"Deux", "Trois", "Un"}));
        QCoreApplication::processEvents();
        QVERIFY(panel->fxDropMark(uid, -10, rowPoint(panel, QStringLiteral("Deux"), 0, 0.2)).isEmpty()); // sur lui-même
        QVERIFY(panel->fxDropMark(uid, -10, rowPoint(panel, QStringLiteral("Trois"), 0, 0.8)).isEmpty()); // où il est déjà
        // Un filtre copié, puis toute la pile déplacée, sur l'autre objet
        QVERIFY(panel->dropFx(uid, -11, rowPoint(panel, QStringLiteral("A"), 0, 0.5), true));
        QCOMPARE(filters(s, a), QStringList({"Trois"}));
        QCOMPARE(filters(s, b).size(), 3);
        QVERIFY(s->doc().layer(a).smart->filterMask);
        QCOMPARE(label(s), QStringLiteral("Copier le filtre dynamique"));
        QCoreApplication::processEvents();
        QVERIFY(panel->dropFx(uid, -3, rowPoint(panel, QStringLiteral("A"), 0, 0.5), false));
        QCOMPARE(filters(s, a), QStringList({"Trois", "Deux", "Trois", "Un"}));
        QVERIFY(filters(s, b).isEmpty() && !s->doc().layer(b).smart->filterMask);
        s->undo();
        QCOMPARE(filters(s, a).size(), 1);
        QCOMPARE(filters(s, b).size(), 3);
        // La corbeille : un filtre, puis tous, et leur masque avec eux
        QVERIFY(panel->droppedFxOnTrash(uid, -11));
        QCOMPARE(filters(s, b), QStringList({"Deux", "Un"}));
        QVERIFY(panel->droppedFxOnTrash(uid, -3));
        QVERIFY(filters(s, b).isEmpty() && !s->doc().layer(b).smart->filterMask);
    }

    // Les effets de calque glissés sur un autre calque : tous remplacent son style, un seul s'y ajoute (#1719, #16909)
    void effectsCrossLayers()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(60, 40, false)->session();
        const int a = paint(s, "A", {0, 0, 10, 10}, {255, 0, 0, 255}), b = paint(s, "B", {20, 0, 10, 10}, {0, 0, 255, 255});
        img::LayerStyle one, two;
        one.items = {img::defaultEffect(img::FxKind::DropShadow), img::defaultEffect(img::FxKind::Satin)};
        two.items = {img::defaultEffect(img::FxKind::Stroke), img::defaultEffect(img::FxKind::Satin)};
        two.items[1].size = 33;
        QVERIFY(s->setLayerStyle(a, one, QStringLiteral("Scène")) && s->setLayerStyle(b, two, QStringLiteral("Scène")));
        s->editLayers([&](img::Document& d) { d.layer(a).opacity = 129; return true; }, QStringLiteral("Scène"));
        QCoreApplication::processEvents();
        LayersPanel* panel = w.findChild<LayersPanel*>();
        const uint64_t uid = s->doc().layer(b).uid;
        using K = img::FxKind;
        const int states = s->history().count();
        // Satin, d'un genre unique, remplace celui de A ; copié, il reste sur B
        QVERIFY(panel->dropFx(uid, 1, rowPoint(panel, QStringLiteral("A"), 0, 0.5), true));
        QCOMPARE(kinds(s, a), QList<K>({K::Satin, K::DropShadow}));
        QCOMPARE(s->doc().layer(a).style->items[0].size, 33.f);
        QCOMPARE(int(s->doc().layer(a).opacity), 129); // le style seul change
        QCOMPARE(kinds(s, b).size(), 2);
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(label(s), QStringLiteral("Copier les effets de calque"));
        QCoreApplication::processEvents();
        QVERIFY(panel->dropFx(uid, 0, rowPoint(panel, QStringLiteral("A"), 0, 0.5), false));
        QCOMPARE(kinds(s, a), QList<K>({K::Stroke, K::Satin, K::DropShadow}));
        QCOMPARE(kinds(s, b), QList<K>({K::Satin}));
        QCoreApplication::processEvents();
        QVERIFY(panel->dropFx(uid, -2, rowPoint(panel, QStringLiteral("A"), 0, 0.5), false));
        QCOMPARE(kinds(s, a), QList<K>({K::Satin}));
        QVERIFY(kinds(s, b).isEmpty());
        QCOMPARE(label(s), QStringLiteral("Déplacer tous les effets de calque"));
        QCoreApplication::processEvents();
        QVERIFY(panel->fxDropMark(s->doc().layer(a).uid, -2, rowPoint(panel, QStringLiteral("A"), 0, 0.5)).isEmpty()); // sur son propre calque
        QVERIFY(panel->droppedFxOnTrash(s->doc().layer(a).uid, 0));
        QVERIFY(kinds(s, a).isEmpty());
    }

    // Le contour neuf : 1 px, à l'intérieur, noir (#7765)
    void newStrokeInside()
    {
        const img::Effect e = img::defaultEffect(img::FxKind::Stroke);
        QCOMPARE(e.size, 1.f);
        QVERIFY(e.position == img::StrokePosition::Inside && e.color == (std::array<float, 3>{0, 0, 0}));
    }

    // Édition › Remplir sans sélection : le plan de travail du calque seulement (#17467)
    void fillStaysOnArtboard()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(100, 60, false)->session();
        s->editLayers([](img::Document& d) {
            const int board = img::makeArtboard(d, {10, 10, 40, 30}, {}, "Plan", false);
            const int at = d.addLayer("Dedans");
            Q_UNUSED(board);
            d.setActive(at);
            return true;
        }, QStringLiteral("Scène"));
        QVERIFY(img::artboardOf(s->doc(), s->doc().active()) >= 0);
        QVERIFY(s->fill(img::Rgba8{255, 0, 0, 255}, {}, QStringLiteral("Remplir"), nullptr));
        img::Rect b = img::contentBounds(*s->doc().activeLayer());
        QVERIFY2(b == (img::Rect{10, 10, 40, 30}), qPrintable(QStringLiteral("%1 %2 %3 %4").arg(b.x).arg(b.y).arg(b.w).arg(b.h)));
        s->undo();
        // Un calque qui dépasse de son plan : toute la zone de travail
        s->editLayers([](img::Document& d) { d.activeLayer()->pixels.fillRect({60, 5, 4, 4}, {0, 0, 255, 255}); return true; }, QStringLiteral("Scène"));
        QVERIFY(s->fill(img::Rgba8{255, 0, 0, 255}, {}, QStringLiteral("Remplir"), nullptr));
        b = img::contentBounds(*s->doc().activeLayer());
        QVERIFY(b == s->doc().bounds());
    }

    // Boîte Nouveau calque : touches d'accès (#18168), Opacité vidée (#17372), pas de dix et de un (#19639)
    void newLayerDialogKeys()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(40, 40, false)->session();
        bool seen = false;
        QTimer::singleShot(0, this, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            const auto close = qScopeGuard([dlg] { dlg->accept(); });
            QSet<QString> letters;
            for (const QLabel* l : dlg->findChildren<QLabel*>())
                if (l->buddy()) letters << QKeySequence::mnemonic(l->text()).toString();
            QCOMPARE(letters.size(), 4);
            QVERIFY(!QKeySequence::mnemonic(dlg->findChild<QCheckBox*>(QStringLiteral("clipPrevious"))->text()).isEmpty());
            auto* f = dlg->findChild<QSpinBox*>(QStringLiteral("layerOpacity"));
            QVERIFY(f);
            f->setFocus();
            f->setValue(47);
            QTest::keyClick(f, Qt::Key_Down, Qt::ShiftModifier);
            QCOMPARE(f->value(), 37);
            QTest::keyClick(f, Qt::Key_Up, Qt::AltModifier);
            QCOMPARE(f->value(), 38);
            QTest::keyClick(f, Qt::Key_Down, Qt::AltModifier);
            QCOMPARE(f->value(), 37);
            QVERIFY(!QApplication::activePopupWidget());
            QTest::keyClick(f, Qt::Key_PageUp);
            QTest::keyClick(f, Qt::Key_PageDown);
            QCOMPARE(f->value(), 37);
            f->selectAll();
            QTest::keyClick(f, Qt::Key_Delete);
            QCOMPARE(f->value(), 0);
            seen = true;
        });
        w.command(QStringLiteral("layer.new.layer"))->trigger();
        QVERIFY(seen);
        QCOMPARE(int(s->doc().activeLayer()->opacity), 0);
    }

    // Ajouter un cadre : un texte qui n'est pas une taille vaut 4 px, 3 cm font 85 px à 72 ppp (#18316)
    void frameSizeText()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(200, 200, false)->session();
        s->editLayers([](img::Document& d) { d.resolution = 72; return true; }, QStringLiteral("Scène"));
        paint(s, "A", {0, 0, 50, 50}, {255, 0, 0, 255});
        double wide = 0, high = 0;
        QTimer::singleShot(0, this, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            auto* width = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("frameWidth"));
            auto* height = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("frameHeight"));
            for (const auto& [f, text] : {std::pair{width, "3 cm"}, std::pair{height, "abc"}}) {
                f->setFocus();
                f->findChild<QLineEdit*>()->selectAll();
                QTest::keyClicks(f, QLatin1String(text));
            }
            wide = width->value(), high = height->value();
            dlg->reject();
        });
        w.command(QStringLiteral("layer.new.frameFromLayers"))->trigger();
        QCOMPARE(wide, 85.0);
        QCOMPARE(high, 4.0);
    }

    // Propriétés : un pourcentage tapé dans L vaut une part de la taille du calque, dans X une part du document (#10784)
    void percentInProperties()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(200, 100, false)->session();
        const int at = paint(s, "A", {20, 20, 80, 40}, {255, 0, 0, 255});
        s->setActiveLayer(at);
        QCoreApplication::processEvents();
        const auto type = [&](const char* name, const char* text) {
            auto* f = w.propertiesPanel()->field(QLatin1String(name));
            QVERIFY(f);
            f->setFocus();
            f->findChild<QLineEdit*>()->selectAll();
            QTest::keyClicks(f, QLatin1String(text));
            QTest::keyClick(f, Qt::Key_Return);
            QCoreApplication::processEvents();
        };
        type("width", "50%");
        QCOMPARE(img::contentBounds(s->doc().layer(at)).w, 40);
        type("x", "25%");
        QCOMPARE(img::contentBounds(s->doc().layer(at)).x, 50);
    }

    // Calque › Nouveau montre Calque d'après l'arrière-plan ou Arrière-plan d'après un calque, jamais les deux (#16761)
    void onlyOneBackgroundEntry()
    {
        MainWindow w;
        show(w);
        QAction* from = w.command(QStringLiteral("layer.new.layerFromBackground"));
        QAction* to = w.command(QStringLiteral("layer.new.backgroundFromLayer"));
        QVERIFY(from->isVisible() && !to->isVisible());
        Session* s = w.newDocument(40, 40, false)->session();
        paint(s, "A", {0, 0, 5, 5}, {255, 0, 0, 255});
        s->editLayers([](img::Document& d) { for (int i = 0; i < d.layerCount(); ++i) d.layer(i).background = false; return true; }, QStringLiteral("Scène"));
        QCoreApplication::processEvents();
        QVERIFY(!from->isVisible() && to->isVisible() && to->isEnabled());
        to->trigger();
        QCoreApplication::processEvents();
        QVERIFY(s->doc().hasBackground());
        QVERIFY(from->isVisible() && from->isEnabled() && !to->isVisible());
    }

    // Plan de travail d'après des calques : l'outil Plan de travail devient l'outil courant (#14579)
    void artboardFromLayersPicksTool()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(60, 60, false)->session();
        paint(s, "A", {5, 5, 20, 20}, {255, 0, 0, 255});
        w.setTool(Tool::Move);
        for (const bool ok : {false, true}) {
            QTimer::singleShot(0, this, [ok] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) ok ? dlg->accept() : dlg->reject();
            });
            w.command(QStringLiteral("layer.new.artboardFromLayers"))->trigger();
            QVERIFY(w.tools().tool == (ok ? Tool::Artboard : Tool::Move));
        }
    }

    // Remplacement de couleur montre la Pipette, sans la choisir (#26058)
    void replaceColorShowsEyedropper()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(40, 40, false)->session();
        paint(s, "A", {0, 0, 40, 40}, {255, 0, 0, 255});
        w.setTool(Tool::ColorSampler);
        auto* pages = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>();
        QVERIFY(pages);
        const int own = pages->currentIndex();
        w.setTool(Tool::Eyedropper);
        const int eyedropper = pages->currentIndex();
        QVERIFY(own != eyedropper);
        w.setTool(Tool::ColorSampler);
        int during = -1;
        bool kept = false;
        QTimer::singleShot(0, this, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            during = pages->currentIndex();
            kept = w.tools().tool == Tool::ColorSampler;
            dlg->reject();
        });
        w.command(QStringLiteral("image.adjustments.replaceColor"))->trigger();
        QCOMPARE(during, eyedropper);
        QVERIFY(kept);
        QCOMPARE(pages->currentIndex(), own);
        QVERIFY(w.tools().tool == Tool::ColorSampler);
    }

    // Clic droit de l'outil Image : les calques sous le pointeur, l'image d'un cadre sous lui, puis Isoler les calques (#13885)
    void frameToolLayerList()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(60, 60, false)->session();
        const int red = paint(s, "Rouge", {10, 10, 30, 30}, {255, 0, 0, 255});
        s->makeFrame(img::rectShape(10, 10, 30, 30), {}, QStringLiteral("Cadre rouge"), red);
        const auto rows = [&](Tool tool) {
            w.setTool(tool);
            QStringList out;
            for (const auto& item : w.canvasContextItems({20, 20})) out << (item.id.isEmpty() ? item.label : item.id);
            return out;
        };
        const QStringList frame = rows(Tool::Frame), move = rows(Tool::Move);
        const qsizetype at = frame.indexOf(QStringLiteral("Cadre rouge"));
        QVERIFY2(at >= 0, qPrintable(frame.join(QLatin1Char('|'))));
        QCOMPARE(frame.value(at + 1), QStringLiteral("    Rouge"));
        QCOMPARE(frame.last(), QStringLiteral("select.isolateLayers"));
        QVERIFY(!move.contains(QStringLiteral("Cadre rouge")));
    }

    // Ctrl + clic sur Créer un calque : sous le calque actif (#4475) ; un clic sur un cadenas ôte les verrous de sa ligne (#4723) ;
    // Ctrl+Alt+Maj+N fait le calque sans la boîte (#4794)
    void layerPanelShortcuts()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(40, 40, false)->session();
        const int a = paint(s, "A", {0, 0, 10, 10}, {255, 0, 0, 255}), b = paint(s, "B", {0, 0, 10, 10}, {0, 255, 0, 255});
        s->setActiveLayer(b);
        s->setSelectedLocks(img::LockAll, img::LockAll);
        s->setActiveLayer(a);
        QCoreApplication::processEvents();
        auto* panel = w.findChild<LayersPanel*>();
        auto* list = panel->findChild<QListWidget*>();
        const QRect row = list->visualItemRect(list->item(0));
        QCOMPARE(list->item(0)->text(), QStringLiteral("B"));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, {row.right() - 8, row.center().y()});
        QTest::qWait(20);
        QCOMPARE(int(s->doc().layer(b).locks), 0);
        s->setActiveLayer(a);
        auto* add = panel->findChild<QToolButton*>(QStringLiteral("newLayerButton"));
        QTest::mouseClick(add, Qt::LeftButton, Qt::ControlModifier);
        QCOMPARE(s->doc().layer(a + 1).name, std::string("A"));
        QCOMPARE(s->doc().active(), a);
        const int layers = s->doc().layerCount();
        QAction* now = w.findChild<QAction*>(QStringLiteral("newLayerAtOnce"));
        QVERIFY(now);
        QCOMPARE(now->shortcut(), QKeySequence(Qt::CTRL | Qt::ALT | Qt::SHIFT | Qt::Key_N));
        now->trigger();
        QCOMPARE(s->doc().layerCount(), layers + 1);
        QVERIFY(!QApplication::activeModalWidget());
    }

    // Plusieurs calques choisis : le Déplacement les prend même si le calque actif est masqué ; seul, il est refusé (#18136)
    void hiddenActiveAmongSeveral()
    {
        MainWindow w;
        show(w);
        CanvasWidget* c = w.newDocument(100, 100, false);
        Session* s = c->session();
        const int a = paint(s, "A", {10, 10, 20, 20}, {255, 0, 0, 255}), b = paint(s, "B", {50, 50, 20, 20}, {0, 255, 0, 255});
        s->setLayerVisible(b, false);
        w.setTool(Tool::Move);
        s->setActiveLayer(b);
        QTest::keyClick(c, Qt::Key_Right);
        QCOMPARE(img::contentBounds(s->doc().layer(b)).x, 50);
        s->setActiveLayer(a);
        s->toggleLayerSelected(b);
        QCOMPARE(s->doc().selectedLayers().size(), size_t(2));
        QCOMPARE(s->doc().active(), b);
        QTest::keyClick(c, Qt::Key_Right);
        QCOMPARE(img::contentBounds(s->doc().layer(a)).x, 11);
        QCOMPARE(img::contentBounds(s->doc().layer(b)).x, 51);
    }

    // Importer avec un groupe ouvert actif : l'image se pose au-dessus de lui, pas dedans (#14108)
    void placedAboveOpenGroup()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(60, 60, false)->session();
        paint(s, "A", {0, 0, 10, 10}, {255, 0, 0, 255});
        QVERIFY(s->groupSelected(QStringLiteral("Groupe")));
        const int g = s->doc().active();
        s->setGroupExpanded(g, true);
        QVERIFY(s->doc().isGroup(g) && s->doc().layer(g).expanded);
        img::Layer placed;
        placed.name = "Image";
        placed.pixels.fillRect({0, 0, 5, 5}, {0, 0, 255, 255});
        s->stagePlacement(std::move(placed), false, QStringLiteral("Importer"));
        s->finishPlacement(true);
        QCOMPARE(s->doc().active(), g + 1);
        QCOMPARE(s->doc().depth(g + 1), 0);
        QVERIFY(s->doc().layer(g).expanded);
    }

    // Charger les calques : l'invite au-dessus de « Utiliser » (#14006)
    void loadLayersHintFirst()
    {
        MainWindow w;
        show(w);
        bool above = false;
        QTimer::singleShot(0, this, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            const auto* hint = dlg->findChild<QLabel*>(QStringLiteral("stackHint"));
            const QLabel* use = nullptr;
            for (const QLabel* l : dlg->findChildren<QLabel*>())
                if (l->text() == QStringLiteral("Utiliser :")) use = l;
            above = hint && use && hint->mapTo(dlg, QPoint()).y() < use->mapTo(dlg, QPoint()).y();
            dlg->reject();
        });
        w.command(QStringLiteral("file.scripts.loadFilesIntoStack"))->trigger();
        QVERIFY(above);
    }
};

static const UiTestsIn<UiTest404Calques> registered;
#include "test_404_calques.moc"

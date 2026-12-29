#include "common.h"

#include "../../src/core/effects.h"
#include "../../src/core/filllayer.h"
#include "../../src/core/smartobject.h"

// Filtre dynamique non pris en charge, fusion automatique qui échoue, filtre du panneau Calques, pipette du Sélecteur de couleurs,
// aperçu d'une transformation : lot 427
class UiTest427Calques : public UiTests {
    Q_OBJECT

    // L'objet i avec ces filtres venus d'un fichier, son effet (du vert) dans ses pixels et un masque filtrant blanc
    static void stack(Session* s, int i, std::initializer_list<const char*> names, bool mask)
    {
        s->editLayers([&](img::Document& doc) {
            auto sm = std::make_shared<img::SmartObject>(*doc.layer(i).smart);
            sm->filters.clear();
            for (const char* name : names) {
                img::SmartFilter f;
                f.command = "psd.unsupportedFilter";
                f.name = name;
                f.visible = f.name != "Caché";
                sm->filters.push_back(f);
            }
            if (mask) sm->filterMask = img::LayerMask(255);
            else sm->filterMask.reset();
            doc.layer(i).smart = std::move(sm);
            const img::Rect r = img::contentBounds(doc.layer(i));
            doc.layer(i).pixels.fillRect(r.translated(-doc.layer(i).x, -doc.layer(i).y), {0, 255, 0, 255});
            return true;
        }, QStringLiteral("Test"));
    }
    static int smart(MoveBench& b)
    {
        const int i = b.box(100, 100, 40, 30);
        b.w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        return i;
    }

private slots:
    // Peindre, remplir, filtrer ou régler le masque filtrant d'un filtre non pris en charge perdrait son effet (#15448)
    void keptFilterMaskIsNotPainted427()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int i = smart(b);
        stack(b.s, i, {"Brut"}, true);
        b.s->setActiveLayer(i);
        b.s->setEditingFilterMask(true);
        QVERIFY(b.s->editingFilterMask());
        QStringList said;
        connect(b.s, &Session::refused, b.s, [&](const QString& why) { said << why; });
        const int steps = b.s->history().count();
        const auto& d = b.s->doc();
        QVERIFY(!b.s->fill({0, 0, 0, 255}, {}, QStringLiteral("Remplir")));
        QVERIFY(!b.s->adjust(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif")));
        QCOMPARE(said.size(), 2);
        b.w.setTool(Tool::Brush);
        b.w.tools().foreground = Qt::black;
        const QPoint at = b.c->fromDoc({120, 115}).toPoint();
        QTest::mousePress(b.c, Qt::LeftButton, {}, at);
        QVERIFY(!b.c->isStroking());
        QTest::mouseRelease(b.c, Qt::LeftButton, {}, at);
        QCOMPARE(said.size(), 3);
        b.w.command(QStringLiteral("filter.blur.gaussianBlur"))->trigger(); // aucune boîte
        QCOMPARE(said.size(), 4);
        for (const QString& why : said) QVERIFY2(why.contains(QStringLiteral("Brut")), qPrintable(why));
        b.s->doc().setSelection(img::Mask::rect(1000, 800, {105, 105, 10, 10}));
        QVERIFY(b.s->beginMoveSelected(false, {0, 0, 0, 255}).contains(QStringLiteral("Brut")));
        QVERIFY(!b.s->clearSelected(QStringLiteral("Effacer"), {0, 0, 0, 255}));
        QCOMPARE(b.s->history().count(), steps);
        QCOMPARE(int(d.layer(i).smart->filterMask->value(120, 115)), 255);
        QCOMPARE(int(d.layer(i).pixels.pixel(20, 15).g), 255);
        // Un filtre caché n'a plus d'effet à perdre
        b.s->deselect();
        b.s->setEditingFilterMask(false);
        stack(b.s, i, {"Caché"}, true);
        b.s->setEditingFilterMask(true);
        QVERIFY(b.s->fill({0, 0, 0, 255}, {}, QStringLiteral("Remplir")));
    }

    // L'objet au filtre non pris en charge garde ses pixels en se transformant ; ni réinitialisé, ni rallumé (#15448, 172075ac56)
    void keptFilterFollowsTheTransform427()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int i = smart(b);
        const auto& d = b.s->doc();
        stack(b.s, i, {"Brut"}, false);
        img::Layer l = d.layer(i);
        QVERIFY(img::transformSmartObject(l, img::homographyOf(img::Affine{2, 0, 0, 2, -120, -115})));
        img::Rect r = img::contentBounds(l);
        QVERIFY2(std::abs(r.w - 80) <= 2 && std::abs(r.h - 60) <= 2, qPrintable(QStringLiteral("%1 x %2").arg(r.w).arg(r.h)));
        QCOMPARE(int(l.pixelAt(r.x + r.w / 2, r.y + r.h / 2).g), 255);
        QCOMPARE(int(l.pixelAt(r.x + r.w / 2, r.y + r.h / 2).b), 0);
        // Un pas de plus ne redonne pas le premier
        QVERIFY(img::transformSmartObject(l, img::homographyOf(img::Affine::translation(10, 5))));
        QCOMPARE(img::contentBounds(l).x, r.x + 10);
        QCOMPARE(img::contentBounds(l).w, r.w);
        // Avec la boîte
        b.s->setActiveLayer(i);
        QVERIFY(b.c->beginTransform());
        b.w.tools().transform.scaleX = 2;
        QVERIFY(b.c->commitTransform());
        r = img::contentBounds(d.layer(i));
        QVERIFY(std::abs(r.w - 80) <= 2);
        QCOMPARE(int(d.layer(i).pixelAt(r.x + r.w / 2, r.y + r.h / 2).g), 255);
        const int steps = b.s->history().count();
        QString box;
        expectBox(b.w, &box);
        b.w.command(QStringLiteral("layer.smartObjects.resetTransform"))->trigger();
        QVERIFY2(box.contains(QStringLiteral("Brut")), qPrintable(box));
        QVERIFY(!b.w.command(QStringLiteral("layer.smartFilter.addFilterMask"))->isEnabled());
        b.s->doc().setSelection(img::Mask::rect(1000, 800, {105, 105, 10, 10}));
        QVERIFY(!b.s->addFilterMask(i));
        QVERIFY(d.hasSelection()); // le refus laisse la sélection
        QCOMPARE(b.s->history().count(), steps);
        // Celui qu'on rallumerait n'aurait pas d'effet
        stack(b.s, i, {"Caché"}, false);
        QString said;
        connect(b.s, &Session::refused, b.s, [&](const QString& why) { said = why; });
        b.w.setSmartFilterVisible(i, 0, true);
        QVERIFY(!d.layer(i).smart->filters[0].visible);
        QVERIFY2(said.contains(QStringLiteral("Caché")), qPrintable(said));
    }

    // Fusion automatique › Remplir qui échoue : le document, les étapes et les calques choisis d'avant (#21279)
    void autoBlendRestoresAfterAFailedFill427()
    {
        img::Document doc(120, 60);
        doc.addLayer("Gauche");
        doc.layer(0).pixels.fillRect({0, 10, 70, 40}, {200, 60, 40, 255});
        doc.addLayer("Droite");
        doc.layer(1).pixels.fillRect({50, 10, 60, 40}, {60, 60, 200, 255});
        Session s(std::move(doc), QStringLiteral("Image"));
        s.setLayerSelection({0, 1}, 1);
        s.groupSelected(QStringLiteral("Groupe"));
        s.editLayers([](img::Document& d) {
            d.layer(2).locks = img::LockPixels;
            d.refreshGroupLocks();
            return true;
        }, QStringLiteral("Verrou"));
        s.setLayerSelection({0, 1}, 1);
        const auto& d = s.doc();
        const int states = s.history().count(), index = s.history().index();
        const bool modified = s.isModified();
        QString error;
        QVERIFY(!s.autoBlend({}, true, error));
        QVERIFY2(error.contains(QStringLiteral("verrouillé")), qPrintable(error));
        QCOMPARE(d.layerCount(), 3);
        QCOMPARE(s.history().count(), states);
        QCOMPARE(s.history().index(), index);
        QCOMPARE(s.isModified(), modified);
        QCOMPARE(d.selectedLayers(), (std::vector<int>{0, 1}));
        QVERIFY(!d.hasSelection() && !s.canReselect());
        QVERIFY(!d.layer(0).mask && !d.layer(1).mask);
        // Sans le remplissage, la fusion passe
        QVERIFY(s.autoBlend({}, false, error));
        QCOMPARE(s.history().count(), states + 1);
    }

    // Filtre des calques : un effet activé, les trois incrustations ensemble (#10880) ; un fond n'est d'aucun type, sauf uni et
    // découpé par un masque vectoriel (#10878)
    void layerFilterEffectsAndFills427()
    {
        MoveBench b;
        QVERIFY(b.open());
        using Filter = LayersPanel::Filter;
        auto* panel = b.w.findChild<LayersPanel*>();
        const int i = b.box(100, 100, 40, 30);
        const auto style = [&](img::FxKind kind, bool on) {
            img::LayerStyle st;
            img::Effect e = img::defaultEffect(kind);
            e.enabled = on;
            st.items = {e};
            QVERIFY(b.s->setLayerStyle(i, st, QStringLiteral("Test")));
            QApplication::processEvents();
        };
        panel->setFilter(Filter::Effect);
        panel->setFilterOn(true);
        QComboBox* effect = panel->filterValue(Filter::Effect);
        QStringList names;
        for (int k = 0; k < effect->count(); ++k) names << effect->itemText(k);
        QCOMPARE(effect->count(), 8);
        QCOMPARE(names[5], QStringLiteral("Incrustation"));
        QCOMPARE(names[1], QString::fromStdString(img::effectName(img::FxKind::Stroke)));
        QCOMPARE(names[7], QString::fromStdString(img::effectName(img::FxKind::DropShadow)));
        effect->setCurrentIndex(5);
        for (const img::FxKind k : {img::FxKind::ColorOverlay, img::FxKind::GradientOverlay, img::FxKind::PatternOverlay}) {
            style(k, true);
            QCOMPARE(panel->rowCount(), 3); // le calque, « Effets » et son effet
            style(k, false);
            QCOMPARE(panel->rowCount(), 0);
        }
        style(img::FxKind::Stroke, true);
        QCOMPARE(panel->rowCount(), 0);
        effect->setCurrentIndex(1);
        QCOMPARE(panel->rowCount(), 3);
        panel->setFilter(Filter::Kind);
        img::FillContent solid;
        const int f = b.s->newFillLayer(solid, QStringLiteral("Uni"), QStringLiteral("Uni"));
        for (int k = 0; k < 5; ++k) panel->kindButton(k)->setChecked(k == 3);
        QApplication::processEvents();
        QCOMPARE(panel->rowCount(), 0);
        b.s->setActiveLayer(f);
        QVERIFY(b.s->addVectorMask(0));
        QApplication::processEvents();
        QCOMPARE(panel->rowCount(), 1);
    }

    // Sélecteur de couleurs : sa pipette suit l'Échantillon de la Pipette (#16746)
    void pickerFollowsTheSampleOption427()
    {
        MoveBench b;
        QVERIFY(b.open());
        b.box(100, 100, 80, 60);
        const int top = b.s->doc().addLayer("Dessus");
        b.s->doc().layer(top).pixels.fillRect({100, 100, 80, 60}, {200, 100, 0, 128});
        b.s->commit(QStringLiteral("Test"));
        b.s->setActiveLayer(top - 1);
        const auto pick = [&](img::SampleLayers from) {
            b.w.tools().eyedropperLayers = from;
            QTimer::singleShot(200, &b.w, [&] {
                auto* dlg = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                auto* well = dlg->findChild<QWidget*>(QStringLiteral("canvasPick"));
                if (well && QTest::qWaitFor([&] { return well->isVisible(); }))
                    QTest::mouseClick(well, Qt::LeftButton, {}, well->mapFromGlobal(b.c->mapToGlobal(b.c->fromDoc({140.5, 130.5}).toPoint())));
                dlg->accept();
            });
            QTest::mouseClick(b.w.findChild<ToolBox*>()->colorWell(), Qt::LeftButton, {}, QPoint(6, 6));
            return b.w.tools().foreground;
        };
        QCOMPARE(QColor(pick(img::SampleLayers::Current)).rgb(), QColor(48, 101, 205).rgb());
        const QColor all = pick(img::SampleLayers::All);
        QCOMPARE(all.rgb(), b.s->pickColor({140, 130}, 1)->rgb());
        QVERIFY(all.rgb() != QColor(48, 101, 205).rgb());
    }

    // Transformation dans un fond : d'un pas à l'autre, seules les tuiles que les calques touchent se recomposent (#26781)
    void transformRecomposesWhatMoves427()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int i = b.box(20, 20, 60, 40);
        b.s->doc().layer(i).blend = img::BlendMode::Multiply;
        b.s->commit(QStringLiteral("Produit"));
        QVERIFY(b.c->beginTransform() && b.s->needsMaskedTransformPreview());
        const auto step = [&](double x) {
            b.w.tools().transform.x += x;
            QHash<quint64, quint64> versions;
            for (const auto& q : b.c->frame(b.c->rect()).tiles) versions.insert(q.key, q.version);
            return versions;
        };
        step(10);
        const auto before = step(10), after = step(10);
        QVERIFY(before.size() > 4);
        int made = 0;
        for (auto it = after.begin(); it != after.end(); ++it) made += before.value(it.key()) != it.value();
        QVERIFY2(made >= 1 && made <= 4, qPrintable(QStringLiteral("%1 sur %2").arg(made).arg(after.size())));
        // Le dernier pas a bien effacé le précédent
        b.w.tools().transform.x += 400;
        const auto pixel = [&](QPointF p) {
            const QImage view = b.c->grab().toImage();
            return view.pixelColor((b.c->fromDoc(p) * view.devicePixelRatio()).toPoint());
        };
        QCOMPARE(pixel({100, 40}), QColor(Qt::white));
        QCOMPARE(pixel({480, 40}), QColor(48, 101, 205));
        b.c->cancelTransform();
    }
};

static const UiTestsIn<UiTest427Calques> registered;
#include "test_427_calques.moc"

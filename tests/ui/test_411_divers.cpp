#include "common.h"

#include "channeldialogs.h"

class UiTest411Divers : public UiTests {
    Q_OBJECT

private slots:
    // Filtres refusés selon la profondeur d'un document RVB (PhotoCraft #30263, #32466, #32177), permis sur un masque
    void filtersByDepth()
    {
        MainWindow w;
        w.show();
        const auto on = [&](const char* id) { return w.command(QStringLiteral("filter.stylize.") + QLatin1String(id))->isEnabled(); };
        CanvasWidget* c = w.newDocument(20, 20, true);
        Session* s = c->session();
        for (const char* id : {"wind", "tiles", "findEdges", "solarize"}) QTRY_VERIFY2(on(id), id);
        w.command(QStringLiteral("image.mode.bits16"))->trigger();
        QCOMPARE(s->doc().color.format.sample, img::SampleType::U16);
        QTRY_VERIFY(!on("wind") && !on("tiles") && on("findEdges") && on("solarize"));
        w.command(QStringLiteral("image.mode.bits32"))->trigger();
        QCOMPARE(s->doc().color.format.sample, img::SampleType::F32);
        for (const char* id : {"wind", "tiles", "findEdges", "solarize"}) QTRY_VERIFY2(!on(id), id);
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 20, 20}, {200, 0, 0, 255});
        s->addMask(Session::MaskKind::RevealAll);
        s->setEditingMask(true);
        QTRY_VERIFY(on("findEdges") && on("solarize"));
    }

    // Onze filtres de plus passent sur toutes les encres d'un document Multicouche, en une étape (PhotoCraft 0.26)
    void moreInkFilters()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(40, 40, true)->session();
        s->doc().layer(0).pixels.fillRect({8, 8, 17, 13}, {40, 90, 200, 255});
        s->doc().layer(0).pixels.fillRect({12, 11, 1, 1}, {250, 10, 20, 255});
        w.command(QStringLiteral("image.mode.multichannel"))->trigger();
        QCOMPARE(s->doc().color.format.mode, img::ColorMode::Multichannel);
        const auto inks = [&] {
            std::vector<std::vector<uint8_t>> out;
            for (auto& ch : s->doc().channels) {
                std::vector<uint8_t> v;
                for (int y = 0; y < 40; ++y)
                    for (int x = 0; x < 40; ++x) v.push_back(ch.plane.pixels.pixel(x, y).a);
                out.push_back(std::move(v));
            }
            return out;
        };
        const auto before = inks();
        QCOMPARE(before.size(), size_t(3));
        for (const char* id : {"other.offset", "other.maximum", "other.minimum", "pixelate.facet", "pixelate.fragment", "pixelate.mosaic", "sharpen.unsharpMask",
                               "stylize.emboss", "stylize.traceContour", "noise.dustAndScratches", "noise.median"}) {
            QAction* a = w.command(QStringLiteral("filter.") + QLatin1String(id));
            QTRY_VERIFY2(a->isEnabled(), id);
            const int at = s->history().index();
            QTimer timer;
            QObject::connect(&timer, &QTimer::timeout, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                timer.stop();
                if (QLatin1String(id) == QLatin1String("other.offset"))
                    for (auto* f : dlg->findChildren<QAbstractSpinBox*>())
                        if (auto* i = qobject_cast<QSpinBox*>(f)) i->setValue(7);
                        else if (auto* d = qobject_cast<QDoubleSpinBox*>(f)) d->setValue(7);
                dlg->accept();
            });
            timer.start(10);
            a->trigger();
            QCOMPARE(s->history().index(), at + 1);
            const auto after = inks();
            int changed = 0;
            for (size_t k = 0; k < 3; ++k) changed += after[k] != before[k];
            QVERIFY2(changed >= 2, id); // une encre unie peut rester la même
            s->undo();
            QVERIFY2(inks() == before, id);
        }
    }

    // Mémoriser la sélection : les couches alpha d'abord, Nouvelle en dernier et choisie (PhotoCraft #31821). Une action
    // enregistrée avant compte Nouvelle en premier
    void saveSelectionOrder()
    {
        std::optional<SaveSelection> got;
        const auto ask = [&](std::function<void(QDialog*, QComboBox*)> set) {
            QTimer::singleShot(0, [&, set] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { dlg->accept(); });
                auto* list = dlg->findChild<QComboBox*>(QStringLiteral("saveChannel"));
                QVERIFY(list && list->count() == 3 && list->itemText(0) == QStringLiteral("Un") && list->itemText(2) == QStringLiteral("Nouvelle"));
                QCOMPARE(list->currentIndex(), 2);
                set(dlg, list);
            });
            got = askSaveSelection(nullptr, {QStringLiteral("Un"), QStringLiteral("Deux")}, QStringLiteral("Alpha 3"));
        };
        std::vector<std::string> values, details;
        ask([&](QDialog* dlg, QComboBox*) { ActionsPanel::captureDialog(dlg, values, details); });
        QVERIFY(got && got->into == -1 && got->name == QStringLiteral("Alpha 3"));
        QVERIFY(std::ranges::any_of(values, [](const std::string& v) { return v == "c:0"; }));
        ask([&](QDialog* dlg, QComboBox* list) {
            list->setCurrentIndex(1);
            ActionsPanel::captureDialog(dlg, values, details);
        });
        QVERIFY(got && got->into == 1);
        QVERIFY(std::ranges::any_of(values, [](const std::string& v) { return v == "c:2"; }));
        ask([&](QDialog* dlg, QComboBox* list) {
            ActionsPanel::applyDialog(dlg, values);
            QCOMPARE(list->currentIndex(), 1);
        });
        QVERIFY(got && got->into == 1);
    }

    // Échelle basée sur le contenu : l'arrière-plan veut une sélection (PhotoCraft #30946). Filtre dynamique : un seul calque
    // choisi (#30609)
    void scaleAndSmartFilterStates()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(30, 30, true)->session();
        QAction* scale = w.command(QStringLiteral("edit.contentAwareScale"));
        QTRY_VERIFY(w.command(QStringLiteral("edit.fill"))->isEnabled());
        QVERIFY(!scale->isEnabled());
        s->selectMask(img::Mask::rect(30, 30, {5, 5, 10, 10}), QStringLiteral("Rectangle"));
        QTRY_VERIFY(scale->isEnabled());
        s->deselect();
        QTRY_VERIFY(!scale->isEnabled());
        s->addLayer();
        s->fill({200, 0, 0, 255}, img::FillOptions{}, QStringLiteral("Remplir"));
        QTRY_VERIFY(scale->isEnabled());
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        w.command(QStringLiteral("filter.blur.average"))->trigger();
        const int at = s->doc().active();
        QCOMPARE(s->doc().layer(at).smart->filters.size(), size_t(1));
        QAction* clear = w.command(QStringLiteral("layer.smartFilter.clearSmartFilters"));
        QTRY_VERIFY(clear->isEnabled());
        s->setLayerSelection({0, at}, at);
        QTRY_VERIFY(!clear->isEnabled());
        s->setLayerSelection({at}, at);
        QTRY_VERIFY(clear->isEnabled());
    }
};

static const UiTestsIn<UiTest411Divers> registered;
#include "test_411_divers.moc"

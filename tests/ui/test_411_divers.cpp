#include "common.h"

#include "channeldialogs.h"
#include "core/artboard.h"
#include "core/nativepixels.h"
#include "lensdialog.h"
#include "scaledslider.h"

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
                    for (int x = 0; x < 40; ++x) v.push_back(static_cast<uint8_t>(ch.plane.value(x, y)));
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

    // Ton et Contraste automatiques étirent chaque encre ciblée, en une étape ; une encre unie reste (PhotoCraft #30437)
    void autoToneOnInks()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(40, 40, true)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 40, 40}, {200, 180, 90, 255});
        s->doc().layer(0).pixels.fillRect({0, 0, 20, 40}, {120, 100, 90, 255});
        w.command(QStringLiteral("image.mode.multichannel"))->trigger();
        QVERIFY(s->allInks());
        const auto ink = [&](size_t k, int x) { return int(s->doc().channels[k].plane.value(x, 5)); };
        const int flat = ink(2, 5);
        QCOMPARE(ink(2, 35), flat);
        for (const char* id : {"image.autoTone", "image.autoContrast"}) {
            QAction* a = w.command(QLatin1String(id));
            QTRY_VERIFY2(a->isEnabled(), id);
            const int at = s->history().index();
            a->trigger();
            QCOMPARE(s->history().index(), at + 1);
            for (size_t k = 0; k < 2; ++k) QVERIFY2(std::abs(ink(k, 5) - ink(k, 35)) >= 250, id);
            QVERIFY(ink(2, 5) == flat && ink(2, 35) == flat);
            s->undo();
        }
        QVERIFY(!w.command(QStringLiteral("image.autoColor"))->isEnabled());
    }

    // Correction de l'objectif : le calque de pixels en entier malgré la sélection, aussi quand on reprend le filtre (PhotoCraft #30703)
    void lensIgnoresSelection()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(80, 60, false)->session();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 80, 60}, {80, 120, 150, 255});
        s->doc().activeLayer()->pixels.fillRect({0, 28, 80, 4}, {250, 20, 20, 255});
        s->commit(QStringLiteral("Photo"));
        s->selectMask(img::Mask::rect(80, 60, {0, 0, 10, 10}), QStringLiteral("Rectangle"));
        const auto row = [&](int x) {
            QList<int> out;
            for (int y = 0; y < 60; ++y) out << s->doc().activeLayer()->pixelAt(x, y).r;
            return out;
        };
        const auto before = row(70);
        QAction* a = w.command(QStringLiteral("filter.lensCorrection"));
        QTRY_VERIFY(a->isEnabled());
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = currentLensDialog();
            if (!dlg) return;
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            auto* angle = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("lensAngle"));
            QVERIFY(angle);
            angle->setValue(20);
            dlg->accept();
        });
        a->trigger();
        const auto once = row(70);
        QVERIFY(once != before);
        QAction* again = w.command(QStringLiteral("filter.lastFilter"));
        QTRY_VERIFY(again->isEnabled());
        again->trigger();
        QVERIFY(row(70) != once);
    }

    // Moyenne en CMJN : celle de ses propres encres (PhotoCraft #30049)
    void averageOwnInks()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(20, 20, true)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 20, 20}, {255, 255, 255, 255});
        s->doc().layer(0).pixels.fillRect({0, 0, 10, 20}, {0, 90, 200, 255});
        w.command(QStringLiteral("image.mode.cmyk"))->trigger();
        QCOMPARE(s->doc().color.format.mode, img::ColorMode::Cmyk);
        const auto inks = [&](int x) {
            std::array<float, 5> v{};
            img::readNative(s->doc().layer(0).pixels, s->doc().color, {x, 5, 1, 1}, v.data());
            return v;
        };
        const auto a = inks(3), b = inks(15);
        w.command(QStringLiteral("filter.blur.average"))->trigger();
        const auto mean = inks(3);
        QVERIFY(inks(15) == mean);
        for (size_t c = 0; c < 4; ++c) QVERIFY2(std::abs(mean[c] - (a[c] + b[c]) / 2) <= 1.01f / 255, qPrintable(QString::number(c)));
    }

    // Un style sans effet : une tuile blanche barrée de rouge du bas à gauche au haut à droite, options de fusion ou non
    void emptyStyleSwatch()
    {
        img::StylePreset none, blending, shadow;
        blending.opacity = 100;
        shadow.style.items.push_back(img::Effect{});
        const QImage tile = styleIcon(none, 40).pixmap(40, 40).toImage();
        QVERIFY(tile == styleIcon(blending, 40).pixmap(40, 40).toImage());
        QVERIFY(tile != styleIcon(shadow, 40).pixmap(40, 40).toImage());
        const auto at = [&](double x, double y) { return tile.pixelColor(int(x * tile.width()), int(y * tile.height())); };
        for (const double t : {0.35, 0.5, 0.65}) QVERIFY(at(t, 1 - t).red() > 180 && at(t, 1 - t).green() < 80);
        QCOMPARE(at(0.35, 0.35), QColor(Qt::white));
    }

    // Un SVG en unités physiques s'ouvre à sa taille, 72 pixels par pouce ; importé, un pixel par unité (PhotoCraft #31734)
    void svgPhysicalSize()
    {
        QTemporaryDir dir;
        const auto size = [&](const QByteArray& attributes) {
            const QString path = dir.filePath(QStringLiteral("page.svg"));
            QFile f(path);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return QSize();
            f.write("<svg xmlns=\"http://www.w3.org/2000/svg\" " + attributes + " viewBox=\"0 0 20 10\"><rect width=\"20\" height=\"10\" fill=\"#f00\"/></svg>");
            f.close();
            img::Document doc;
            QString error;
            return imageio::read(path, {}, doc, error, nullptr, nullptr, false, true) ? QSize(doc.width(), doc.height()) : QSize();
        };
        QCOMPARE(size("width=\"2in\" height=\"1in\""), QSize(144, 72));
        QCOMPARE(size("width=\"50.8mm\" height=\"2.54cm\""), QSize(144, 72));
        QCOMPARE(size("width=\"12pc\" height=\"72pt\""), QSize(144, 72));
        QCOMPARE(size("width=\"2in\""), QSize(144, 72));
        QCOMPARE(size("width=\"60\" height=\"30\""), QSize(60, 30));
        QCOMPARE(size("width=\"60px\" height=\"30px\""), QSize(60, 30));
        QVERIFY(imageio::svgPageSize("<svg width=\"2in\" height=\"60\"/>", {10, 10}).isEmpty());
    }

    // Ajuster les calques à l'écran : des plans de travail seuls montrent leurs cadres
    void fitSelectedArtboards()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, false);
        Session* s = c->session();
        s->editLayers([](img::Document& d) { return img::makeArtboard(d, {50, 40, 100, 100}, {}, "Plan", false) >= 0; }, QStringLiteral("Plan"));
        int board = -1;
        for (int i = 0; i < s->doc().layerCount(); ++i)
            if (s->doc().layer(i).artboard) board = i;
        QVERIFY(board >= 0);
        s->setLayerSelection({board}, board);
        w.command(QStringLiteral("view.fitLayersOnScreen"))->trigger();
        const double shown = c->zoom() * 100;
        QVERIFY2(shown > 300 && shown < std::max(c->width(), c->height()), qPrintable(QString::number(shown)));
    }

    // Ajuster les calques : un calque vide, ou seul et débordant en partie, comme Taille écran ; à plusieurs, leur contenu
    void fitLayersFallsBack()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        Session* s = c->session();
        w.command(QStringLiteral("view.fitOnScreen"))->trigger();
        const double whole = c->zoom();
        QAction* fit = w.command(QStringLiteral("view.fitLayersOnScreen"));
        s->addLayer();
        c->zoomTo(0.2, QPointF(10, 10));
        fit->trigger();
        QCOMPARE(c->zoom(), whole);
        s->doc().activeLayer()->pixels.fillRect({380, 100, 40, 20}, {200, 0, 0, 255});
        c->zoomTo(0.2, QPointF(10, 10));
        fit->trigger();
        QCOMPARE(c->zoom(), whole);
        s->doc().activeLayer()->pixels = {};
        s->doc().activeLayer()->pixels.fillRect({100, 100, 40, 20}, {200, 0, 0, 255});
        fit->trigger();
        QVERIFY(c->zoom() > whole * 3);
    }

    // Panneau Annotations : l'invite dit d'en ajouter une, ou d'en choisir une ; une annotation vide n'en a pas
    void notesHint()
    {
        Session s(img::Document(40, 40), QStringLiteral("Nouveau"));
        s.doc().addLayer("A");
        NotesPanel p;
        auto* text = p.findChild<QPlainTextEdit*>();
        p.setSession(&s);
        QCOMPARE(text->placeholderText(), QStringLiteral("Ajoutez une annotation avec l'outil Annotation"));
        s.addNote({5, 5}, QString(), {255, 255, 0, 255});
        QVERIFY(s.selectedNote() >= 0);
        QCOMPARE(text->placeholderText(), QString());
        s.selectNote(-1);
        QCOMPARE(text->placeholderText(), QStringLiteral("Cliquez sur une annotation pour l'afficher ou la modifier"));
        p.setSession(nullptr);
    }

    // Propriétés › Masques : Densité et Contour progressif tapés hors plage ou sans nombre, une alerte chacun (PhotoCraft #31690)
    void maskEntryAlerts()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, false)->session();
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        const auto type = [&](const char* name, const QString& text) {
            QDoubleSpinBox* f = nullptr;
            for (QWidget* x : QApplication::allWidgets())
                if (x->objectName() == QLatin1String(name) && x->isVisible()) f = qobject_cast<QDoubleSpinBox*>(x);
            if (!f) return QString();
            f->setFocus();
            f->selectAll();
            QTest::keyClicks(f, text);
            QTest::keyClick(f, Qt::Key_Return);
            QMessageBox* box = nullptr;
            for (int k = 0; k < 40 && !box; ++k) {
                QTest::qWait(10);
                for (QWidget* x : QApplication::topLevelWidgets())
                    if (x->objectName() == QStringLiteral("maskEntryWarning") && x->isVisible()) box = qobject_cast<QMessageBox*>(x);
            }
            if (!box) return QString();
            const QString said = box->text();
            box->accept();
            QTest::qWait(20);
            return said;
        };
        const auto mask = [&] { return *s->doc().activeLayer()->mask; };
        QVERIFY(type("maskDensityField", QStringLiteral("60")).isEmpty());
        QCOMPARE(mask().density, 0.6f);
        QVERIFY(type("maskDensityField", QStringLiteral("150")).contains(QStringLiteral("la plus proche")));
        QCOMPARE(mask().density, 1.f);
        QVERIFY(type("maskFeatherField", QStringLiteral("2000")).contains(QStringLiteral("la plus proche")));
        QCOMPARE(mask().feather, 1000.f);
        QVERIFY(type("maskFeatherField", QStringLiteral("abc")).contains(QStringLiteral("incorrecte")));
        QCOMPARE(mask().feather, 1000.f);
    }

    // L'arrière-plan seul ne prend pas de style, sauf ajouté avec Maj (PhotoCraft #32106)
    void backgroundRefusesStyle()
    {
        Session s(img::Document(20, 20), QStringLiteral("Nouveau"));
        s.doc().addLayer("Fond");
        s.doc().layer(0).background = true;
        img::StylePreset shadow;
        shadow.style.items.push_back(img::Effect{});
        QVERIFY(!s.applyStylePreset(shadow, false) && s.doc().layer(0).background && !s.doc().layer(0).style);
        QVERIFY(s.applyStylePreset(shadow, true) && !s.doc().layer(0).background && s.doc().layer(0).style);
    }

    // Diffusion refuse un calque vide, sans étape (PhotoCraft #29484)
    void diffuseRefusesEmpty()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(20, 20, false)->session();
        QAction* a = w.command(QStringLiteral("filter.stylize.diffuse"));
        QTRY_VERIFY(a->isEnabled());
        QString said;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (auto* box = qobject_cast<QMessageBox*>(dlg)) said = box->text();
            if (dlg) dlg->reject();
        });
        const int at = s->history().index();
        a->trigger();
        QVERIFY2(said.contains(QStringLiteral("est vide")), qPrintable(said));
        QCOMPARE(s->history().index(), at);
    }

    // Récupérer la sélection en mode Masque : sa couche en dernier, choisie (PhotoCraft #30738)
    void loadSelectionQuickMask()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(20, 20, true)->session(); // l'arrière-plan n'a pas de source à lui
        QVERIFY(s->newChannel(QStringLiteral("Un")));
        s->selectChannel(-1, false);
        s->toggleQuickMask();
        QVERIFY(s->inQuickMask());
        QStringList names;
        int chosen = -1;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            if (auto* list = dlg->findChild<QComboBox*>(QStringLiteral("loadChannel"))) {
                for (int i = 0; i < list->count(); ++i) names << list->itemText(i);
                chosen = list->currentIndex();
            }
            dlg->reject();
        });
        QAction* load = w.command(QStringLiteral("select.loadSelection"));
        QTRY_VERIFY(load->isEnabled());
        load->trigger();
        QVERIFY2(names.size() > 2 && names.first() == QStringLiteral("Un") && chosen == names.size() - 1, qPrintable(names.join(QLatin1Char('|'))));
        std::string quick;
        for (const auto& c : s->doc().channels)
            if (c.quickMask) quick = c.name;
        QCOMPARE(names.last(), QString::fromStdString(quick));

        // Un calque ordinaire a sa transparence : la première source reste choisie
        s->toggleQuickMask();
        s->addLayer();
        s->toggleQuickMask();
        QVERIFY(s->inQuickMask());
        names.clear();
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            if (auto* list = dlg->findChild<QComboBox*>(QStringLiteral("loadChannel"))) {
                for (int i = 0; i < list->count(); ++i) names << list->itemText(i);
                chosen = list->currentIndex();
            }
            dlg->reject();
        });
        load->trigger();
        QCOMPARE(names.value(0), QStringLiteral("Un"));
        QCOMPARE(chosen, 0);
        QVERIFY(names.last() != QString::fromStdString(quick));
    }

    // Vidée puis validée, l'Épaisseur du trait prend 1 px et le corps du texte 0,01 pt, sans alerte (PhotoCraft #28401)
    void emptiedSizesTakeTheSmallest()
    {
        MainWindow w;
        w.resize(1600, 800); // les options du texte tiennent dans la barre
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(60, 40, true);
        w.setTool(Tool::Line);
        QDoubleSpinBox* weight = nullptr;
        for (auto* b : w.findChildren<QDoubleSpinBox*>(QStringLiteral("shapeWeight")))
            if (b->isVisible()) weight = b;
        QVERIFY(weight);
        weight->setValue(12);
        weight->setFocus();
        weight->selectAll();
        QTest::keyClick(weight, Qt::Key_Backspace);
        QTest::keyClick(weight, Qt::Key_Return);
        QCOMPARE(weight->value(), 1.0);
        QTest::qWait(20);
        QVERIFY(w.findChildren<QMessageBox*>().isEmpty());
        w.setTool(Tool::Type);
        QComboBox* size = nullptr;
        QTRY_VERIFY(([&] {
            for (auto* b : w.findChildren<QComboBox*>(QStringLiteral("textSize")))
                if (b->isVisible()) size = b;
            return size != nullptr;
        }()));
        size->lineEdit()->setFocus();
        size->lineEdit()->selectAll();
        QTest::keyClick(size->lineEdit(), Qt::Key_Backspace);
        QTest::keyClick(size->lineEdit(), Qt::Key_Return);
        QVERIFY2(std::abs(w.tools().text.size - 0.01) < 1e-4, qPrintable(QString::number(w.tools().text.size)));
        QVERIFY(w.findChildren<QMessageBox*>().isEmpty());
    }

    // Le curseur du Contour progressif d'un masque vectoriel donne plus de course aux petites valeurs
    void vectorFeatherTrack()
    {
        QCOMPARE(trackValue(TrackScale::VectorFeather, 0.25, 0, 1000), 4.6);
        QCOMPARE(trackValue(TrackScale::VectorFeather, 0.5, 0, 1000), 36.2);
        QCOMPARE(trackPosition(TrackScale::VectorFeather, 159.7, 0, 1000), 0.75);
        QCOMPARE(trackValue(TrackScale::VectorFeather, 1, 0, 1000), 1000.0);
    }
};

static const UiTestsIn<UiTest411Divers> registered;
#include "test_411_divers.moc"

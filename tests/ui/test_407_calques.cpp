#include "common.h"

#include <QStatusBar>

// Style de calque, panneau Calques, plans de travail, Courbes : lot 407
class UiTest407Calques : public UiTests {
    Q_OBJECT

    static void show(MainWindow& w)
    {
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
    }
    // Un calque de pixels de 40 × 20 en (10, 10), avec ces effets
    static void styled(Session* s, std::vector<img::Effect> items)
    {
        s->editLayers([&](img::Document& d) {
            const int i = d.addLayer("Forme");
            d.layer(i).pixels.fillRect({10, 10, 40, 20}, {255, 128, 0, 255});
            d.layer(i).style = std::make_shared<const img::LayerStyle>(img::LayerStyle{true, std::move(items)});
            d.setActive(i);
            return true;
        }, QStringLiteral("Test"));
    }
    static QPoint global(const CanvasWidget* canvas, QPointF p) { return canvas->mapToGlobal(canvas->fromDoc(p).toPoint()); }
    static bool styleBox(MainWindow& w, const std::function<void(LayerStyleDialog*)>& in)
    {
        bool seen = false;
        QTimer::singleShot(20, &w, [&] {
            auto* dlg = qobject_cast<LayerStyleDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            in(dlg);
            seen = true;
        });
        w.command(QStringLiteral("layer.layerStyle.blendingOptions"))->trigger();
        return seen;
    }
    static bool adjustBox(MainWindow& w, QAction* action, const std::function<void(QDialog*)>& in)
    {
        bool seen = false;
        QTimer::singleShot(20, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            in(dlg);
            seen = true;
        });
        action->trigger();
        return seen;
    }

private slots:
    // Un glisser sur l'image déplace l'ombre, quel que soit l'outil ; Annuler la rend (#5701)
    void shadowDragOnImage()
    {
        MainWindow w;
        show(w);
        CanvasWidget* canvas = w.newDocument(60, 50, true);
        Session* s = canvas->session();
        img::Effect e = img::defaultEffect(img::FxKind::DropShadow);
        e.globalLight = false, e.angle = 90, e.distance = 20;
        img::Effect in = img::defaultEffect(img::FxKind::InnerShadow);
        in.globalLight = true, in.distance = 10;
        styled(s, {e, in});
        s->setGlobalLight({90, 30}, QStringLiteral("Test"));
        w.setTool(Tool::Brush);
        const QPoint a = global(canvas, {20, 20}), b = global(canvas, {50, 20});
        const double unit = canvas->toDoc(canvas->mapFromGlobal(b)).x() - canvas->toDoc(canvas->mapFromGlobal(a)).x();
        const auto item = [&](int k) { return s->doc().activeLayer()->style->items[static_cast<size_t>(k)]; };
        const auto expected = [&](double distance) { return QPointF(std::round(std::atan2(distance, -unit) * 180 / std::numbers::pi), std::round(std::hypot(unit, distance))); };
        QVERIFY(styleBox(w, [&](LayerStyleDialog* dlg) {
            dlg->showEffect(img::FxKind::DropShadow, false);
            imagepick::dragAt(dlg, a, b);
            QCOMPARE(dlg->current()->angle, float(expected(20).x()));
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("shadowDistance"))->value(), expected(20).y()); // le champ suit
            QVERIFY(item(0).distance == dlg->current()->distance); // l'image aussi
            dlg->reject();
        }));
        QVERIFY(item(0).angle == 90 && item(0).distance == 20);
        QVERIFY(styleBox(w, [&](LayerStyleDialog* dlg) {
            dlg->showEffect(img::FxKind::InnerShadow, false);
            imagepick::dragAt(dlg, a, b);
            dlg->accept();
        }));
        QVERIFY(item(0).angle == 90 && item(0).distance == 20);
        QCOMPARE(s->doc().light.angle, float(expected(10).x())); // l'éclairage global, commun
        QCOMPARE(item(1).distance, float(expected(10).y()));
    }

    // Satin : la partie entière de l'angle et de la distance (#14985) ; la barre d'état le dit
    void satinDragOnImage()
    {
        MainWindow w;
        show(w);
        CanvasWidget* canvas = w.newDocument(60, 50, true);
        Session* s = canvas->session();
        img::Effect e = img::defaultEffect(img::FxKind::Satin);
        e.angle = 90, e.distance = 20;
        styled(s, {e});
        const QPoint a = global(canvas, {20, 20});
        const auto moved = [&](QPoint to) {
            img::Effect got;
            const bool ran = styleBox(w, [&](LayerStyleDialog* dlg) {
                dlg->showEffect(img::FxKind::Satin, false);
                QCOMPARE(w.statusBar()->currentMessage(), QStringLiteral("Cliquez et faites glisser pour régler l'effet satin."));
                imagepick::dragAt(dlg, a, to);
                got = *dlg->current();
                dlg->reject();
            });
            return ran ? std::optional(got) : std::nullopt;
        };
        const auto same = moved(a);
        QVERIFY(same && same->angle == 90 && same->distance == 20);
        for (const QPointF to : {QPointF(50, 20), QPointF(20, 50), QPointF(25, 10), QPointF(40, 45)}) {
            const QPoint b = global(canvas, to);
            const QPointF by = canvas->toDoc(canvas->mapFromGlobal(b)) - canvas->toDoc(canvas->mapFromGlobal(a));
            const auto got = moved(b);
            QVERIFY(got);
            QCOMPARE(got->angle, float(std::trunc(std::atan2(20 + by.y(), -by.x()) * 180 / std::numbers::pi)));
            QCOMPARE(got->distance, float(std::trunc(std::hypot(by.x(), 20 + by.y()))));
        }
        QVERIFY(w.statusBar()->currentMessage().isEmpty());
    }

    // Incrustation de dégradé : le glisser déplace son centre (#10763), « Réinitialiser l'alignement » l'y ramène (#14904)
    void gradientDragOnImage()
    {
        MainWindow w;
        show(w);
        CanvasWidget* canvas = w.newDocument(60, 50, true);
        Session* s = canvas->session();
        img::Effect e = img::defaultEffect(img::FxKind::GradientOverlay);
        e.gradient.angle = 30, e.gradient.scale = 0.5f;
        styled(s, {e});
        w.setTool(Tool::Hand);
        const QPoint a = global(canvas, {20, 20}), b = global(canvas, {30, 25});
        const QPointF by = canvas->toDoc(canvas->mapFromGlobal(b)) - canvas->toDoc(canvas->mapFromGlobal(a));
        const auto gradient = [&] { return s->doc().activeLayer()->style->items[0].gradient; };
        const QImage before = s->render();
        QVERIFY(styleBox(w, [&](LayerStyleDialog* dlg) {
            dlg->showEffect(img::FxKind::GradientOverlay, false);
            QCOMPARE(w.statusBar()->currentMessage(), QStringLiteral("Cliquez et faites glisser pour repositionner le dégradé."));
            imagepick::dragAt(dlg, a, b);
            dlg->accept();
        }));
        QVERIFY(std::abs(gradient().offsetX - by.x() / 40) < 0.001 && std::abs(gradient().offsetY - by.y() / 20) < 0.001);
        QVERIFY(s->render() != before);
        QVERIFY(styleBox(w, [&](LayerStyleDialog* dlg) {
            dlg->showEffect(img::FxKind::GradientOverlay, false);
            dlg->findChild<QPushButton*>(QStringLiteral("overlayResetAlignment"))->click();
            dlg->accept();
        }));
        QVERIFY(gradient().offsetX == 0 && gradient().offsetY == 0 && gradient().angle == 30 && gradient().scale == 0.5f);
        QCOMPARE(s->render(), before);
    }

    // Case vide d'un calque masqué (#20350), cadenas plein ou en contour (#20351), cadre fin de la cible (#20347), signe d'une forme (#4619)
    void layerRowSigns()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(60, 60, false)->session();
        s->editLayers([](img::Document& d) {
            for (const char* name : {"Libre", "Partiel", "Total"}) d.layer(d.addLayer(name)).pixels.fillRect({0, 0, 60, 60}, {0, 0, 0, 255});
            d.layer(2).locks = img::LockPosition;
            d.layer(3).locks = img::LockAll;
            d.layer(1).visible = false;
            d.setActive(1);
            return true;
        }, QStringLiteral("Test"));
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 4);
        list->clearFocus();
        const auto row = [&](int r) {
            const QRect box = list->visualItemRect(list->item(r));
            const QImage all = list->viewport()->grab().toImage();
            const qreal k = all.devicePixelRatio();
            return all.copy(QRect((QPointF(box.topLeft()) * k).toPoint(), (QSizeF(box.size()) * k).toSize()));
        };
        const auto bright = [](const QImage& i, const QRect& r) {
            int n = 0;
            for (int y = r.top(); y <= r.bottom(); ++y)
                for (int x = r.left(); x <= r.right(); ++x) n += i.rect().contains(x, y) && qGray(i.pixel(x, y)) > 105;
            return n;
        };
        // L'œil : un carré vide, son centre a la couleur de la ligne
        const QImage hidden = row(2);
        const QPoint eye(kEye / 2, hidden.height() / 2);
        QVERIFY(bright(hidden, QRect(eye - QPoint(9, 9), QSize(18, 18))) >= 40);
        QCOMPARE(bright(hidden, QRect(eye - QPoint(3, 3), QSize(6, 6))), 0);
        // Le bas du cadenas
        const auto body = [&](int r) {
            const QImage i = row(r);
            return bright(i, QRect(i.width() - 20, i.height() / 2, 12, 6));
        };
        const int total = body(0), partial = body(1), background = body(3);
        QVERIFY2(total >= 50 && partial < 40 && background < 40, qPrintable(QStringLiteral("%1 %2 %3").arg(total).arg(partial).arg(background)));
        // Un seul trait blanc à gauche de la vignette du calque actif, noire
        int white = 0;
        const QImage target = row(2);
        for (int x = kEye + 1; x < target.width() / 2 && qGray(target.pixel(x, target.height() / 2)) > 5; ++x) white += qGray(target.pixel(x, target.height() / 2)) > 250;
        QCOMPARE(white, 1);
        // Un calque de forme porte un signe au coin de sa vignette, un calque de pixels non
        const auto sign = [&](int r) {
            const QImage i = row(r);
            int n = 0;
            for (int y = 0; y < i.height(); ++y)
                for (int x = kEye + 1; x < kEye + 50; ++x) n += i.pixelColor(x, y) == QColor(40, 40, 40);
            return n;
        };
        s->editLayers([](img::Document& d) {
            const int i = d.addLayer("Forme");
            d.layer(i).pixels.fillRect({0, 0, 60, 60}, {0, 0, 0, 255});
            d.setActive(0);
            return true;
        }, QStringLiteral("Test"));
        QTRY_COMPARE(list->count(), 5);
        QCOMPARE(sign(0), 0);
        s->editLayers([](img::Document& d) {
            img::Layer& l = d.layer(4);
            l.shape = true;
            l.vmask = img::VectorMask{};
            return true;
        }, QStringLiteral("Test"));
        QTRY_VERIFY(sign(0) >= 30);
    }

    // Le masque d'un calque de pixels RVB montré seul grise le mode et les opacités ; désactivé, non (#19801)
    void maskAloneGreysFields()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(60, 60, true)->session();
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        auto* blend = w.findChild<LayersPanel*>()->findChild<QComboBox*>(QStringLiteral("layerBlendMode"));
        QTRY_VERIFY(blend->isEnabled());
        s->setMaskView(1);
        QTRY_VERIFY(!blend->isEnabled());
        s->setMaskEnabled(false);
        QTRY_VERIFY(blend->isEnabled());
        s->setMaskEnabled(true);
        QTRY_VERIFY(!blend->isEnabled());
        s->setMaskView(2);
        QTRY_VERIFY(blend->isEnabled());
    }

    // La densité du masque compte quand un clic cherche le calque (#4153) ; un nom d'espaces seuls est refusé, ceux du bord restent (#2459)
    void maskDensityPicksAndBlankNames()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(60, 60, false)->session();
        s->editLayers([](img::Document& d) {
            const int i = d.addLayer("Dessus");
            d.layer(i).pixels.fillRect({0, 0, 60, 60}, {255, 0, 0, 255});
            d.setActive(i);
            return true;
        }, QStringLiteral("Test"));
        QVERIFY(s->addMask(Session::MaskKind::HideAll));
        QCOMPARE(s->layerAt({30, 30}, false), -1); // l'arrière-plan ne se choisit pas ainsi
        s->editLayers([](img::Document& d) {
            d.layer(1).mask->density = 0;
            return true;
        }, QStringLiteral("Test"));
        QCOMPARE(s->layerAt({30, 30}, false), 1);
        const int step = s->history().index();
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 2);
        list->item(0)->setText(QStringLiteral("   "));
        QTRY_COMPARE(list->item(0)->text(), QStringLiteral("Dessus"));
        QCOMPARE(s->history().index(), step);
        list->item(0)->setText(QStringLiteral(" Haut "));
        QTRY_COMPARE(s->doc().layer(1).name, std::string(" Haut "));
    }

    // D'un plan de travail à un autre, un calque glissé dans le panneau garde sa place dans le plan (#10489)
    void layerKeepsPlaceBetweenBoards()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(300, 100, true)->session();
        s->editLayers([](img::Document& d) {
            for (const char* name : {"Un", "A", "B", "Deux"}) d.addLayer(name);
            std::vector<img::Layer> layers = d.layers();
            layers.erase(layers.begin(), layers.end() - 4);
            // du bas vers le haut : le contenu, puis la ligne du plan
            std::vector<img::Layer> order{layers[1], layers[0], layers[2], layers[3]};
            order[0].depth = order[2].depth = 1;
            order[0].pixels.fillRect({0, 0, 20, 20}, {255, 0, 0, 255});
            order[0].x = 10, order[0].y = 15;
            order[2].pixels.fillRect({0, 0, 20, 20}, {0, 255, 0, 255});
            order[2].x = 170, order[2].y = 30;
            for (const int k : {1, 3}) {
                order[k].group = true;
                order[k].artboard = img::Artboard{.rect = k == 1 ? img::Rect{0, 0, 100, 100} : img::Rect{150, 10, 100, 80}};
            }
            d.restore(std::move(order), 0);
            return true;
        }, QStringLiteral("Test"));
        QCOMPARE(s->doc().layerCount(), 4);
        const auto at = [&](const char* name) -> const img::Layer& {
            for (int i = 0; i < s->doc().layerCount(); ++i)
                if (s->doc().layer(i).name == name) return s->doc().layer(i);
            return s->doc().layer(0);
        };
        s->setActiveLayer(0);
        QVERIFY(s->moveSelectedBlocks(3, true, 1, false)); // A dans Deux
        QCOMPARE(QPoint(at("A").x, at("A").y), QPoint(160, 25));
        s->undo();
        QCOMPARE(QPoint(at("A").x, at("A").y), QPoint(10, 15));
        s->setActiveLayer(0);
        QVERIFY(s->moveSelectedBlocks(3, true, 1, true)); // une copie
        QCOMPARE(QPoint(at("A").x, at("A").y), QPoint(10, 15));
        QCOMPARE(QPoint(s->doc().activeLayer()->x, s->doc().activeLayer()->y), QPoint(160, 25));
        s->undo();
        // Position verrouillée, ou hors de tout plan : la place dans l'image reste
        s->setActiveLayer(0);
        s->setLayerLocks(0, img::LockPosition);
        QVERIFY(s->moveSelectedBlocks(3, true, 1, false));
        QCOMPARE(at("A").x, 10);
        s->undo();
        s->setLayerLocks(0, 0);
        s->setActiveLayer(0);
        QVERIFY(s->moveSelectedBlocks(3, false, 0, false));
        QCOMPARE(at("A").x, 10);
    }

    // Courbes : Ctrl + clic sur l'image pose un point au ton du pixel, avec Maj sur les trois couches (#7473, #7325)
    void curvePointFromImage()
    {
        MainWindow w;
        show(w);
        CanvasWidget* canvas = w.newDocument(60, 60, true);
        Session* s = canvas->session();
        s->editLayers([](img::Document& d) {
            d.activeLayer()->pixels.fillRect({0, 0, 60, 60}, {200, 100, 50, 255});
            return true;
        }, QStringLiteral("Test"));
        const QPoint p = global(canvas, {30, 30});
        QVERIFY(adjustBox(w, w.command(QStringLiteral("image.adjustments.curves")), [&](QDialog* dlg) {
            auto* curve = dynamic_cast<CurveEditor*>(dlg->findChild<QWidget*>(QStringLiteral("curve")));
            auto* channel = dlg->findChild<QComboBox*>(QStringLiteral("channel"));
            if (!channel)
                for (auto* c : dlg->findChildren<QComboBox*>())
                    if (c->count() == 4 && c->itemData(1).toInt() == 1) channel = c;
            QVERIFY(curve && channel);
            const auto levels = [&] {
                QList<int> in;
                for (const auto& [x, y] : curve->points()) in << qRound(x * 255);
                return in;
            };
            imagepick::dragAt(dlg, p, p); // sans Ctrl : rien
            QCOMPARE(levels(), (QList<int>{0, 255}));
            imagepick::dragAt(dlg, p, p, Qt::ControlModifier);
            const int luma = qRound(0.2126 * 200 + 0.7152 * 100 + 0.0722 * 50);
            QCOMPARE(levels(), (QList<int>{0, luma, 255}));
            QCOMPARE(curve->selected(), 1);
            QCOMPARE(dlg->findChild<QSpinBox*>(QStringLiteral("curveInput"))->value(), luma);
            QCOMPARE(dlg->findChild<QSpinBox*>(QStringLiteral("curveOutput"))->value(), luma);
            imagepick::dragAt(dlg, p, p, Qt::ControlModifier); // le même : choisi seulement
            QCOMPARE(levels().size(), 3);
            channel->setCurrentIndex(channel->findData(2));
            imagepick::dragAt(dlg, p, p, Qt::ControlModifier | Qt::ShiftModifier);
            QCOMPARE(levels(), (QList<int>{0, 100, 255}));
            QCOMPARE(curve->selected(), 1);
            channel->setCurrentIndex(channel->findData(1));
            QCOMPARE(levels(), (QList<int>{0, 200, 255}));
            channel->setCurrentIndex(channel->findData(3));
            QCOMPARE(levels(), (QList<int>{0, 50, 255}));
            dlg->findChild<QToolButton*>(QStringLiteral("curvePencilMode"))->setChecked(true);
            imagepick::dragAt(dlg, p, p, Qt::ControlModifier);
            QCOMPARE(levels().size(), 256);
            dlg->reject();
        }));
    }

    // Alt avec le raccourci d'un réglage : la boîte part des réglages du dernier OK (#8900) ; Filtre photo ne garde sinon que
    // Conserver la luminosité (#9970)
    void adjustmentAtLastSettings()
    {
        MainWindow w;
        show(w);
        w.newDocument(60, 60, false);
        QAction* const vibrance = w.command(QStringLiteral("image.adjustments.vibrance"));
        const auto again = [&](const char* name) { return w.findChild<QAction*>(QStringLiteral("lastSettings.") + QLatin1String(name)); };
        const auto run = [&](QAction* action, double set, bool ok) {
            double was = -1;
            const bool ran = adjustBox(w, action, [&](QDialog* dlg) {
                auto* field = dlg->findChildren<QDoubleSpinBox*>().first();
                was = field->value();
                field->setValue(set);
                ok ? dlg->accept() : dlg->reject();
            });
            return ran ? was : -1000;
        };
        QVERIFY(again("vibrance") && again("levels") && again("curves"));
        QCOMPARE(again("levels")->shortcut(), QKeySequence(QStringLiteral("Ctrl+Alt+L")));
        QCOMPARE(run(vibrance, 40, true), 0.0);
        QCOMPARE(run(vibrance, 70, false), 0.0); // le menu : les réglages neutres
        QCOMPARE(run(again("vibrance"), 55, true), 40.0); // Annuler n'a rien retenu
        QCOMPARE(run(again("vibrance"), 0, false), 55.0);
        const auto photo = [&](QAction* action, double density, bool keep) {
            std::pair<double, bool> was{-1, false};
            const bool ran = adjustBox(w, action, [&](QDialog* dlg) {
                auto* field = dlg->findChildren<QDoubleSpinBox*>().first();
                auto* box = dlg->findChild<QCheckBox*>(QStringLiteral("photoFilterLuminosity"));
                was = {field->value(), box->isChecked()};
                field->setValue(density);
                box->setChecked(keep);
                dlg->accept();
            });
            return ran ? was : std::pair{-1000.0, false};
        };
        QAction* const filter = w.command(QStringLiteral("image.adjustments.photoFilter"));
        QCOMPARE(photo(filter, 60, false), (std::pair{25.0, true}));
        QCOMPARE(photo(filter, 70, false), (std::pair{25.0, false}));
        QCOMPARE(photo(again("photoFilter"), 25, true), (std::pair{70.0, false}));
    }

private:
    static constexpr int kEye = 30;
};

static const UiTestsIn<UiTest407Calques> registered;

#include "test_407_calques.moc"

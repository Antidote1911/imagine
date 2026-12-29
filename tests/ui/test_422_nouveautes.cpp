#include "common.h"

// Nouveautés de PhotoCraft de la nuit du 28 au 29 décembre 2026 : Maj + clic du Pinceau, texte vidé, Pinceau de réglage, Glyphes
class UiTest422Nouveautes : public UiTests {
    Q_OBJECT

private slots:
    // Maj + clic sur un calque créé après le dernier trait : un seul tampon, pas de ligne (#32202)
    void brushLineStopsAtNewLayer()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::Brush);
        w.tools().foreground = Qt::black;
        w.tools().brush = {.size = 10, .hardness = 1};
        const auto click = [&](double x, Qt::KeyboardModifiers mods) { QTest::mouseClick(canvas, Qt::LeftButton, mods, canvas->fromDoc({x, 50.5}).toPoint()); };
        const auto alpha = [&](int x) { return int(s->doc().activeLayer()->pixelAt(x, 50).a); };
        s->newLayer(QStringLiteral("Vide"), 0, img::BlendMode::Normal, 100, false, std::nullopt);
        click(30.5, {});
        click(90.5, Qt::ShiftModifier);
        QCOMPARE(alpha(60), 255);
        s->newLayer(QStringLiteral("Vide"), 0, img::BlendMode::Normal, 100, false, std::nullopt);
        click(150.5, Qt::ShiftModifier);
        QVERIFY(alpha(150) == 255 && alpha(120) == 0);
        click(180.5, Qt::ShiftModifier); // ce tampon commence une nouvelle ligne
        QCOMPARE(alpha(165), 255);
        s->setUnsaved(false);
    }

    // Texte vidé : Échap et un clic ailleurs rendent le texte, Ctrl + Entrée garde le calque vide sous le nom « Calque N » (#33088)
    void emptiedText()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto escape = qScopeGuard([&, was = w.tools().textPrefs.escCommits] { w.tools().textPrefs.escCommits = was; });
        w.tools().textPrefs.escCommits = true;
        img::TextContent t;
        t.text = "Titre";
        t.size = 30;
        t.m = {1, 0, 0, 1, 20, 60};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        QCOMPARE(s->doc().layer(layer).name, std::string("Titre"));
        w.setTool(Tool::Type);
        const int step = s->history().index();
        const auto empty = [&] {
            QVERIFY(canvas->editTextLayer(layer));
            canvas->setTextSelection(0, 5);
            QTest::keyClick(canvas, Qt::Key_Delete);
            QVERIFY(canvas->editedText().isEmpty());
        };
        empty();
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isEditingText());
        QCOMPARE(s->doc().layer(layer).text->text, std::string("Titre"));
        empty();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({300, 250}).toPoint());
        QVERIFY(!canvas->isEditingText());
        QCOMPARE(s->doc().layer(layer).text->text, std::string("Titre"));
        QCOMPARE(s->history().index(), step);
        empty();
        QTest::keyClick(canvas, Qt::Key_Return, Qt::ControlModifier);
        QVERIFY(!canvas->isEditingText());
        QVERIFY(s->doc().layer(layer).text->text.empty());
        QVERIFY2(QString::fromStdString(s->doc().layer(layer).name).startsWith(QStringLiteral("Calque ")), s->doc().layer(layer).name.c_str());
        // Retapé, le calque reprend le nom de son texte
        QVERIFY(canvas->editTextLayer(layer));
        QTest::keyClicks(canvas, QStringLiteral("Suite"));
        QTest::keyClick(canvas, Qt::Key_Return, Qt::ControlModifier);
        QCOMPARE(s->doc().layer(layer).name, std::string("Suite"));
        s->setUnsaved(false);
    }

    // Soustraire sans masque de réglage à reprendre : le bouton reste sur Ajouter (#31618)
    void subtractNeedsMask()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::AdjustmentBrush);
        auto* bar = w.findChild<OptionsBar*>();
        auto* subtract = bar->findChild<QToolButton*>("adjustmentBrushSubtract");
        auto* add = bar->findChild<QToolButton*>("adjustmentBrushAdd");
        QVERIFY(subtract && add && add->isChecked());
        subtract->click();
        QVERIFY(add->isChecked() && !subtract->isChecked() && !w.tools().adjustmentBrush.subtract);
        w.tools().adjustmentBrush.brush = {.size = 10, .hardness = 1};
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({20.5, 20.5}).toPoint());
        QCOMPARE(s->doc().layerCount(), 2);
        subtract->click();
        QVERIFY(subtract->isChecked() && w.tools().adjustmentBrush.subtract);
        // Réinitialiser l'outil : Ajouter, et ses couleurs sur ce masque (#31172)
        bar->resetTools(false);
        QVERIFY(add->isChecked() && !w.tools().adjustmentBrush.subtract);
        QVERIFY(w.tools().foreground == QColor(Qt::white) && w.tools().background == QColor(Qt::black));
        w.tools().adjustmentBrush.brush = {.size = 10, .hardness = 1};
        subtract->click();
        QCOMPARE(w.tools().foreground, QColor(Qt::black));
        s->setActiveLayer(0);
        QTRY_VERIFY(add->isChecked() && !w.tools().adjustmentBrush.subtract);
        s->setUnsaved(false);
    }

    // Échelle basée sur le contenu : une largeur ou une hauteur nulle est ignorée (#30923)
    void contentAwareZeroSize()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        Session* s = canvas->session();
        s->newLayer(QStringLiteral("Vide"), 0, img::BlendMode::Normal, 100, false, std::nullopt);
        s->doc().activeLayer()->pixels.fillRect({20, 20, 40, 30}, {200, 60, 160, 255});
        s->notifyPixels(s->docRect());
        s->commit(QStringLiteral("Bande"));
        QTRY_VERIFY(w.command(QStringLiteral("edit.contentAwareScale"))->isEnabled());
        w.command(QStringLiteral("edit.contentAwareScale"))->trigger();
        QVERIFY(canvas->isTransforming());
        const TransformState& t = w.tools().transform;
        const double x = t.scaleX, y = t.scaleY;
        w.findChild<QDoubleSpinBox*>(QStringLiteral("transformWidth"))->setValue(0);
        w.findChild<QDoubleSpinBox*>(QStringLiteral("transformHeight"))->setValue(0);
        QVERIFY(t.contentAware && t.scaleX == x && t.scaleY == y);
        canvas->cancelTransform();
        s->setUnsaved(false);
    }

    // Menu du panneau Glyphes : tri par identifiant ou par Unicode, récents à effacer (#30300)
    void glyphsMenu()
    {
        QSettings().remove(QStringLiteral("glyphs/recent"));
        GlyphsPanel panel;
        panel.resize(500, 400);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        panel.setFontFamily(QStringLiteral("DejaVu Sans"), QStringLiteral("Book"));
        const auto* model = qobject_cast<const GlyphsModel*>(panel.grid()->model());
        const auto key = [](const FontGlyph& g) { return g.unencoded ? g.unencoded : g.base; };
        QVERIFY(model && model->glyphs().size() > 500);
        QVERIFY(std::ranges::is_sorted(model->glyphs(), {}, key));
        const auto pick = [&](const QString& name, bool enabled = true) {
            QMenu menu;
            panel.fillMenu(menu);
            for (QAction* a : menu.actions())
                if (a->text() == name && a->isEnabled() == enabled) {
                    a->trigger();
                    return true;
                }
            return false;
        };
        QVERIFY(pick(QStringLiteral("Trier les glyphes par Unicode")));
        const auto bare = std::ranges::find_if(model->glyphs(), [](const FontGlyph& g) { return g.unencoded != 0; });
        QVERIFY(std::ranges::is_sorted(model->glyphs().begin(), bare, {}, &FontGlyph::ch));
        QVERIFY(std::all_of(bare, model->glyphs().end(), [](const FontGlyph& g) { return g.unencoded != 0; }));
        QVERIFY(pick(QStringLiteral("Trier les glyphes par GID/CID")));
        QVERIFY(std::ranges::is_sorted(model->glyphs(), {}, key));
        const QString clear = QStringLiteral("Effacer les glyphes récents");
        QVERIFY(pick(clear, false));
        panel.addRecent(QStringLiteral("a"), {});
        QTRY_COMPARE(panel.recent()->count(), 1);
        QVERIFY(pick(clear));
        QTRY_COMPARE(panel.recent()->count(), 0);
        QVERIFY(!QSettings().contains(QStringLiteral("glyphs/recent")));
    }

    // Une zone sélectionnée sans pixels ne se déplace pas : une alerte, pas d'étape, et la sélection reste (#27188)
    void moveEmptyArea()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        s->newLayer(QStringLiteral("Carré"), 0, img::BlendMode::Normal, 100, false, std::nullopt);
        s->doc().activeLayer()->pixels.fillRect({10, 10, 20, 20}, {200, 60, 160, 255});
        s->notifyPixels(s->docRect());
        s->commit(QStringLiteral("Carré"));
        s->selectMask(img::Mask::rect(100, 80, {60, 40, 20, 20}), QStringLiteral("Sélection"));
        w.setTool(Tool::Move);
        const int step = s->history().index();
        const auto alert = [&]() -> QMessageBox* {
            for (auto* box : w.findChildren<QMessageBox*>())
                if (box->isVisible() && box->text() == Session::emptyMoveWhy()) return box;
            return nullptr;
        };
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Right);
        QTRY_VERIFY(alert());
        alert()->button(QMessageBox::Ok)->click();
        QTRY_VERIFY(!alert());
        const QPoint at = canvas->fromDoc({70.5, 50.5}).toPoint();
        QTest::mousePress(canvas, Qt::LeftButton, {}, at);
        QTRY_VERIFY(alert());
        alert()->button(QMessageBox::Ok)->click();
        QTRY_VERIFY(!alert());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at);
        QCOMPARE(s->history().index(), step);
        QCOMPARE(s->doc().selection().bounds().x, 60);
        // Sur des pixels, rien à dire
        s->selectMask(img::Mask::rect(100, 80, {15, 15, 30, 20}), QStringLiteral("Sélection"));
        QTest::keyClick(canvas, Qt::Key_Right);
        QCoreApplication::processEvents();
        QVERIFY(!alert());
        QCOMPARE(int(s->doc().activeLayer()->pixelAt(15, 20).a), 0);
        s->setUnsaved(false);
    }

    // Supprimer un style de paragraphe demande d'abord ; « Ne plus afficher » ne compte qu'avec Oui (#31491)
    void paragraphStyleDeleteAsks()
    {
        const QString key = QStringLiteral("dialogs/paragraphStyleDeleteSkip");
        QSettings().remove(key);
        const auto back = qScopeGuard([key] { QSettings().setValue(key, true); });
        MainWindow w;
        Session& s = *w.newDocument(60, 40, true)->session();
        s.editTextStyleList([](img::Document& d) {
            for (const char* name : {"Titre", "Corps", "Note"}) {
                img::TextStyle style;
                style.name = name;
                d.textStyles.paragraph.push_back(style);
            }
            return true;
        });
        ToolState tools;
        TextStylesPanel panel(&tools, true);
        panel.setSession(&s);
        QCOMPARE(panel.list()->count(), 4);
        const auto remove = [&](bool yes) {
            QString asked;
            QTimer::singleShot(0, &panel, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                asked = box->text();
                box->checkBox()->setChecked(true);
                box->button(yes ? QMessageBox::Yes : QMessageBox::No)->click();
            });
            panel.deleteSelected();
            return asked;
        };
        panel.list()->setCurrentRow(1, QItemSelectionModel::ClearAndSelect);
        const QString name = panel.list()->item(1)->text();
        QCOMPARE(remove(false), QStringLiteral("Supprimer le style de paragraphe « %1 » ?").arg(name));
        QVERIFY(s.doc().textStyles.paragraph.size() == 3 && !QSettings().contains(key));
        panel.list()->item(2)->setSelected(true);
        QCOMPARE(remove(true), QStringLiteral("Supprimer les styles de paragraphes sélectionnés ?"));
        QVERIFY(s.doc().textStyles.paragraph.size() == 1 && QSettings().value(key).toBool());
        panel.list()->setCurrentRow(1, QItemSelectionModel::ClearAndSelect);
        QCOMPARE(remove(true), QString()); // plus de question
        QVERIFY(s.doc().textStyles.paragraph.empty());
        s.setUnsaved(false);
    }

    // Extrusion s'arrête sur un calque vide (#29825), l'alerte de plage de Flou de forme porte son nom (#31917), le journal ne
    // note que les sessions au départ (#25939)
    void extrudeShapeBlurAndLogDefault()
    {
        QCOMPARE(Preferences().historyLogDetail, 0);
        MainWindow w;
        Session* s = w.newDocument(60, 40, true)->session();
        s->newLayer(QStringLiteral("Vide"), 0, img::BlendMode::Normal, 100, false, std::nullopt);
        const int step = s->history().index();
        QString said;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            if (auto* box = qobject_cast<QMessageBox*>(dlg)) said = box->text();
            dlg->reject();
        });
        w.command(QStringLiteral("filter.stylize.extrude"))->trigger();
        QCOMPARE(said, QStringLiteral("Impossible d'exécuter la commande : la zone sélectionnée est vide."));
        QCOMPARE(s->history().index(), step);
        s->doc().activeLayer()->pixels.fillRect({10, 10, 20, 20}, {200, 60, 160, 255});
        s->notifyPixels(s->docRect());
        QString title, text;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            const auto close = qScopeGuard([dlg] { dlg->reject(); });
            for (auto* field : dlg->findChildren<QDoubleSpinBox*>())
                if (field->property("rangeAlert").toString() == QStringLiteral("Flou de forme")) {
                    auto* edit = field->findChild<QLineEdit*>();
                    edit->selectAll();
                    QTest::keyClicks(edit, QStringLiteral("2000"));
                    field->interpretText();
                    QTRY_VERIFY(dlg->findChild<QMessageBox*>(QStringLiteral("rangeAlert")));
                    auto* box = dlg->findChild<QMessageBox*>(QStringLiteral("rangeAlert"));
                    title = box->windowTitle();
                    text = box->text();
                    QCOMPARE(field->value(), 1000.);
                    box->accept();
                }
        });
        w.command(QStringLiteral("filter.blur.shapeBlur"))->trigger();
        QCOMPARE(title, QStringLiteral("Flou de forme"));
        QCOMPARE(text, QStringLiteral("Un entier compris entre 5 et 1000 est requis. La valeur la plus proche a été insérée."));
        s->setUnsaved(false);
    }

    // Renforcement, Plus net et Contours plus nets s'arrêtent sur un calque vide (#30252)
    void sharpenOnEmptyLayer()
    {
        MainWindow w;
        Session* s = w.newDocument(60, 40, true)->session();
        s->newLayer(QStringLiteral("Vide"), 0, img::BlendMode::Normal, 100, false, std::nullopt);
        const int step = s->history().index();
        for (const char* id : {"filter.sharpen.sharpen", "filter.sharpen.sharpenMore", "filter.sharpen.sharpenEdges"}) {
            QString said;
            QTimer::singleShot(0, &w, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                said = box->text();
                box->reject();
            });
            w.command(QLatin1String(id))->trigger();
            QCOMPARE(said, QStringLiteral("Impossible d'exécuter la commande : la zone sélectionnée est vide."));
            QCOMPARE(s->history().index(), step);
        }
        s->setUnsaved(false);
    }

    // Un saut dans l'historique laisse la cible et les yeux à leurs couches ; partie, la composite la remplace (#28048)
    void historyJumpChannels()
    {
        MainWindow w;
        Session* s = w.newDocument(60, 40, true)->session();
        const int first = s->history().index();
        for (const char* name : {"Un", "Deux", "Trois"}) QVERIFY(s->newChannel(QLatin1String(name)));
        QVERIFY(s->deleteChannel(0)); // les rangs se décalent
        const int last = s->history().index(), base = img::alphaBase(s->doc());
        QCOMPARE(last, first + 4);
        s->selectChannel(base + 1, false); // Trois
        const auto eyes = [&] {
            QStringList v;
            for (const img::AlphaChannel& c : s->doc().channels) v << QString::fromStdString(c.name) + (c.visible ? QStringLiteral("+") : QStringLiteral("-"));
            return v.join(QLatin1Char(' '));
        };
        QCOMPARE(eyes(), QStringLiteral("Deux- Trois+"));
        s->jumpTo(last - 1); // avant la suppression : Un revient, l'œil fermé
        QCOMPARE(eyes(), QStringLiteral("Un- Deux- Trois+"));
        QCOMPARE(s->alphaTarget(), 2);
        QCOMPARE(img::colorsShown(s->doc()), 0);
        s->jumpTo(last);
        QCOMPARE(eyes(), QStringLiteral("Deux- Trois+"));
        QCOMPARE(s->alphaTarget(), 1);
        s->jumpTo(first + 1); // Trois n'y est pas : la composite, toutes les couleurs montrées
        QCOMPARE(eyes(), QStringLiteral("Un-"));
        QVERIFY(s->allColorsTargeted());
        QCOMPARE(img::colorsShown(s->doc()), 3);
        s->jumpTo(last);
        QCOMPARE(eyes(), QStringLiteral("Deux- Trois-"));
        QVERIFY(s->allColorsTargeted());
        // Une seule couleur ciblée le reste
        s->selectChannel(0, false);
        s->jumpTo(first);
        QCOMPARE(int(s->colorTarget()), 1);
        QCOMPARE(img::colorsShown(s->doc()), 1);
        s->setUnsaved(false);
    }

    // Ctrl+Maj+/ ouvre Verrouiller les calques, Ctrl+/ bascule, aussi quand « / » se tape avec Maj (#28590)
    void lockLayersDialogKey()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(60, 40, false)->session();
        s->addLayer();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        QAction* lock = w.command(QStringLiteral("layer.lockLayers"));
        QTRY_VERIFY(lock->isEnabled());
        QCOMPARE(lock->shortcuts().size(), 2);
        const int layer = s->doc().active();
        const auto press = [&](int chord, quint32 scan) { // true : la boîte s'est ouverte
            bool opened = false;
            QTimer::singleShot(0, &w, [&] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) opened = true, dlg->reject();
            });
            QKeyEvent key(QEvent::ShortcutOverride, Qt::Key_Slash, Qt::ControlModifier | Qt::ShiftModifier, scan, 0, 0);
            QApplication::sendEvent(&w, &key);
            QShortcutEvent event(lock->shortcuts().at(chord), 1);
            QApplication::sendEvent(lock, &event);
            QCoreApplication::processEvents();
            return opened;
        };
        QVERIFY(press(1, 61)); // à la place américaine
        QCOMPARE(int(s->doc().layer(layer).locks), 0);
#ifdef Q_OS_LINUX
        QVERIFY(!press(1, 60)); // AZERTY : Maj + :
        QCOMPARE(int(s->doc().layer(layer).locks), int(img::LockAll));
        QVERIFY(!press(0, 60));
        QCOMPARE(int(s->doc().layer(layer).locks), 0);
#endif
        QVERIFY(press(1, 0)); // place inconnue
        s->setUnsaved(false);
    }

    // Marqueur d'échelle : trois polices et des tailles fixes (#25869)
    void scaleMarkerMenus()
    {
        MainWindow w;
        Session* s = w.newDocument(300, 200, true)->session();
        for (const int row : {9, 6}) { // 24 pt, puis 12 pt : le choix n'est pas gardé
            bool seen = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                const auto close = qScopeGuard([dlg, row] { row == 9 ? dlg->accept() : dlg->reject(); });
                auto* font = dlg->findChild<QComboBox*>(QStringLiteral("scaleMarkerFont"));
                auto* size = dlg->findChild<QComboBox*>(QStringLiteral("scaleMarkerSize"));
                QVERIFY(font && size);
                QCOMPARE(font->count(), 3);
                QCOMPARE(font->currentText(), QStringLiteral("Times New Roman"));
                QCOMPARE(size->count(), 15);
                QCOMPARE(size->currentData().toInt(), 12);
                size->setCurrentIndex(row);
                seen = true;
            });
            w.command(QStringLiteral("image.analysis.placeScaleMarker"))->trigger();
            QVERIFY(seen);
        }
        const auto text = std::ranges::find_if(s->doc().layers(), [](const img::Layer& l) { return l.text != nullptr; });
        QVERIFY(text != s->doc().layers().end());
        QCOMPARE(text->text->size, float(24 * s->doc().resolution / 72));
        s->setUnsaved(false);
    }
};
static const UiTestsIn<UiTest422Nouveautes> registered;
#include "test_422_nouveautes.moc"

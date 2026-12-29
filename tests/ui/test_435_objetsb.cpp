#include "common.h"
#include "contentawarefilldialog.h"
#include "exportdialog.h"
#include "icons.h"
#include "selectmaskdialog.h"
#include "shapepicker.h"
#include "vanishingdialog.h"

// Règles reprises de PhotoCraft : côtés d'un trait dynamique, tranches tracées, proportions du Recadrage, grandes transformations
class UiTest435ObjetsB : public UiTests {
    Q_OBJECT

    static CanvasWidget* opened(MainWindow& w, int width, int height)
    {
        w.resize(1600, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true);
        c->zoomTo(1., QRectF(c->rect()).center());
        return c;
    }

    static QPoint at(CanvasWidget* c, QPointF p) { return c->fromDoc(p).toPoint(); }

    static void drag(CanvasWidget* c, QPointF from, QPointF to, Qt::KeyboardModifiers mods = {})
    {
        QTest::mousePress(c, Qt::LeftButton, mods, at(c, from));
        for (int i = 1; i <= 5; ++i) {
            const QPointF p = at(c, from + (to - from) * i / 5);
            QMouseEvent move(QEvent::MouseMove, p, c->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, mods);
            QApplication::sendEvent(c, &move);
        }
        QTest::mouseRelease(c, Qt::LeftButton, mods, at(c, to));
    }

    static void snapping(CanvasWidget* c, bool on)
    {
        auto extras = c->extras();
        extras.snap = on;
        c->setExtras(extras);
    }

private slots:
    // Trait : une poignée de côté change l'épaisseur et la largeur des pointes, en un état. Le masque lié suit, sans se retourner
    // avec Alt ; un trait verrouillé reste tel quel (PhotoCraft #33981)
    void lineSideHandlesSetThickness()
    {
        MainWindow w;
        CanvasWidget* c = opened(w, 700, 500);
        QVERIFY(c);
        Session* s = c->session();
        snapping(c, false);
        const auto put = [&](const img::LiveShape& line, bool masked = false, bool linked = true) {
            img::Layer l;
            l.shape = true;
            l.fill = std::make_shared<const img::FillContent>();
            l.vmask = img::VectorMask{};
            img::setLiveShape(*l.vmask, line);
            if (masked) { // le côté gauche du trait seul (y sous 200)
                l.mask = img::maskFromSelection(img::Mask::rect(700, 500, {200, 100, 300, 100}), true);
                l.mask->each([&](img::LayerMask& m) { m.linked = linked; });
            }
            s->doc().restore({l}, 0, {});
            s->commit(QStringLiteral("Trait"));
            emit s->layersChanged();
        };
        const auto live = [&] { return *img::liveShape(*s->doc().activeLayer()->vmask); };
        w.setTool(Tool::Line);
        const img::LiveShape plain = img::liveLine({200, 200}, {500, 200}, 40), arrow = img::liveLine({200, 200}, {500, 200}, 20, false, true, 60, 40, 0);
        struct Case {
            img::LiveShape line;
            QPointF from, to;
            bool alt;
            double weight, width, y;
        };
        const Case cases[] = {
            {plain, {350, 220}, {350, 240}, false, 60, 0, 210}, // le bord d'en face reste
            {plain, {350, 180}, {350, 160}, false, 60, 0, 190},
            {plain, {350, 220}, {380, 240}, true, 80, 0, 200},   // Alt : l'axe reste
            {arrow, {350, 230}, {350, 260}, false, 30, 90, 215},
        };
        for (const Case& t : cases) {
            put(t.line);
            const int state = s->history().index();
            drag(c, t.from, t.to, t.alt ? Qt::AltModifier : Qt::NoModifier);
            QCOMPARE(s->doc().layerCount(), 1);
            QCOMPARE(s->history().index(), state + 1);
            QCOMPARE(QString::fromStdString(s->history().label(state + 1)), QStringLiteral("Transformer le tracé"));
            const img::LiveShape is = live();
            QVERIFY(std::abs(is.weight - t.weight) < 1e-6 && std::abs(is.from[1] - t.y) < 1e-6 && std::abs(is.to[1] - t.y) < 1e-6);
            QVERIFY(is.from[0] == 200 && is.to[0] == 500 && is.arrowLength == t.line.arrowLength);
            if (t.width > 0) QVERIFY(std::abs(is.arrowWidth - t.width) < 1e-6);
        }
        // Un petit geste ne revient pas au bord du trait lui-même
        snapping(c, true);
        put(plain);
        drag(c, {350, 220}, {350, 224});
        QVERIFY(std::abs(live().weight - 44) < 1e-6);
        snapping(c, false);
        // Le masque : lié, il suit ; retourné seulement quand le trait l'est ; avec Alt, jamais
        const auto shows = [&](int y) { return s->doc().activeLayer()->mask->value(350, y) > 128; };
        put(plain, true);
        QVERIFY(shows(185) && !shows(215));
        drag(c, {350, 220}, {350, 260}); // de 180 à 260
        QVERIFY(shows(210) && !shows(230));
        put(plain, true);
        drag(c, {350, 220}, {350, 120}); // de 120 à 180, retourné
        QVERIFY(!shows(130) && shows(170));
        put(plain, true);
        drag(c, {350, 220}, {350, 160}, Qt::AltModifier); // l'axe passé : le même trait
        QVERIFY(std::abs(live().weight - 80) < 1e-6 && shows(170) && !shows(230));
        put(plain, true, false);
        drag(c, {350, 220}, {350, 260});
        QVERIFY(shows(195) && !shows(210));
        // Verrouillé : rien
        put(plain);
        s->setLayerLocks(0, img::LockPosition);
        const int locked = s->history().index();
        drag(c, {350, 220}, {350, 240});
        QVERIFY(live() == plain && s->history().index() == locked);
        s->setUnsaved(false);
    }

    // Le cadre d'un outil de forme emmène aussi le masque lié du calque (PhotoCraft #33981)
    void shapeBoxCarriesLinkedMask()
    {
        for (const bool linked : {true, false}) {
            MainWindow w;
            CanvasWidget* c = opened(w, 700, 500);
            QVERIFY(c);
            Session* s = c->session();
            snapping(c, false);
            img::Layer l;
            l.shape = true;
            l.fill = std::make_shared<const img::FillContent>();
            l.vmask = img::VectorMask{};
            img::setLiveShape(*l.vmask, img::liveRect(100, 100, 200, 100, {}));
            l.mask = img::maskFromSelection(img::Mask::rect(700, 500, {100, 100, 100, 100}), true);
            l.mask->each([&](img::LayerMask& m) { m.linked = linked; });
            s->doc().restore({l}, 0, {});
            s->commit(QStringLiteral("Forme"));
            emit s->layersChanged();
            w.setTool(Tool::Rectangle);
            drag(c, {300, 150}, {500, 150}); // deux fois plus large
            QCOMPARE(img::liveShape(*s->doc().layer(0).vmask)->rect[2], 400.0);
            QCOMPARE(s->doc().layer(0).mask->value(280, 150) > 128, linked);
            s->undo();
            QVERIFY(s->doc().layer(0).mask->value(280, 150) < 128);
            s->setUnsaved(false);
        }
    }

    // Une tranche tracée s'aimante aux repères, aux calques et aux tranches, sauf magnétisme éteint ou tranches masquées ; un clic,
    // même à 2 px près, choisit la tranche sous le pointeur et un double-clic ouvre ses options (PhotoCraft #26602)
    void drawnSliceSnapsAndClicksSelect()
    {
        MainWindow w;
        CanvasWidget* c = opened(w, 400, 300);
        QVERIFY(c);
        Session* s = c->session();
        img::Document& d = s->doc();
        for (const char* id : {"view.snapTo.guides", "view.snapTo.layers", "view.snapTo.slices", "view.show.slices"})
            if (QAction* a = w.command(QLatin1String(id)); !a->isChecked()) a->trigger();
        s->addLayer();
        d.activeLayer()->pixels.fillRect({300, 200, 60, 60}, {0, 0, 255, 255});
        s->commit(QStringLiteral("Pinceau"));
        s->addGuide({true, 30, {}}, QStringLiteral("Repère"));
        const uint32_t first = s->addSlice({100, 80, 50, 40}, QStringLiteral("Tranche"));
        QVERIFY(first);
        w.setTool(Tool::Slice);
        const size_t count = d.slices.size();
        const auto drawn = [&](QPointF a, QPointF b) {
            drag(c, a, b);
            const img::Rect r = d.slices.size() == count + 1 ? d.slices.back().rect : img::Rect{};
            if (d.slices.size() == count + 1) s->undo();
            return r;
        };
        QCOMPARE(drawn({33, 20}, {97, 60}), (img::Rect{30, 20, 70, 40}));   // un repère, le bord d'une tranche
        QCOMPARE(drawn({153, 150}, {297, 180}), (img::Rect{150, 150, 150, 30})); // l'autre bord, un calque
        QAction* entry = w.command(QStringLiteral("view.snapTo.slices"));
        entry->trigger();
        QCOMPARE(drawn({40, 20}, {97, 60}), (img::Rect{40, 20, 57, 40}));
        entry->trigger();
        QAction* show = w.command(QStringLiteral("view.show.slices"));
        show->trigger();
        QCOMPARE(drawn({40, 20}, {97, 60}), (img::Rect{40, 20, 57, 40}));
        if (!show->isChecked()) show->trigger();
        snapping(c, false);
        QCOMPARE(drawn({33, 20}, {97, 60}), (img::Rect{33, 20, 64, 40}));
        snapping(c, true);
        // Un clic à 3 px du bord : la tranche sous le pointeur, pas une tranche née de l'aimantation
        const uint32_t second = s->addSlice({150, 80, 60, 40}, QStringLiteral("Tranche"));
        const auto selected = [&] { return s->selectedSlices(); };
        for (const auto& [x, want] : {std::pair{147., first}, std::pair{153., second}}) {
            s->selectSlices({});
            QTest::mouseClick(c, Qt::LeftButton, {}, at(c, {x, 100}));
            QCOMPARE(selected(), std::vector<uint32_t>{want});
            s->selectSlices({});
            drag(c, {x, 100}, {x, 102});
            QCOMPARE(selected(), std::vector<uint32_t>{want});
        }
        QCOMPARE(d.slices.size(), count + 1);
        // Une tranche automatique se choisit aussi
        QTest::mouseClick(c, Qt::LeftButton, {}, at(c, {50, 250}));
        QVERIFY(selected().empty() && s->selectedAutoSlice());
        // Double-clic : les options de cette tranche
        QSignalSpy asked(c, &CanvasWidget::sliceOptionsRequested);
        bool closed = false;
        QTimer closer;
        connect(&closer, &QTimer::timeout, this, [&] {
            if (auto* box = qobject_cast<QDialog*>(QApplication::activeModalWidget())) box->reject(), closed = true;
        });
        closer.start(20);
        QTest::mouseDClick(c, Qt::LeftButton, {}, at(c, {153, 100}));
        QCOMPARE(asked.count(), 1);
        QVERIFY(closed);
        QCOMPARE(selected(), std::vector<uint32_t>{second});
        QCOMPARE(d.slices.size(), count + 1);
        s->setUnsaved(false);
    }

    // Recadrage, champs de proportions : « 400 px » donne 400, sans alerte ; un texte sans nombre est refusé (PhotoCraft #32966)
    void cropRatioDropsUnit()
    {
        MainWindow w;
        CanvasWidget* c = opened(w, 400, 300);
        QVERIFY(c);
        QVERIFY(QTest::qWaitForWindowActive(&w));
        w.setTool(Tool::Crop);
        CropSettings& crop = w.tools().crop;
        auto* width = w.findChild<QLineEdit*>(QStringLiteral("cropWidth"));
        QVERIFY(width);
        int alerts = 0;
        QTimer closer;
        connect(&closer, &QTimer::timeout, this, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept(), ++alerts;
        });
        closer.start(5);
        const auto type = [&](const QString& text) {
            width->setFocus();
            width->selectAll();
            QTest::keyClicks(width, text);
            QTest::keyClick(width, Qt::Key_Return);
        };
        for (const auto& [text, want] : {std::pair{"400 px", 400.}, std::pair{"16", 16.}, std::pair{"2,5 px", 2.5}, std::pair{"300px", 300.}}) {
            type(QLatin1String(text));
            QCOMPARE(crop.sideWidth, want);
            QCOMPARE(width->text(), QLocale().toString(want, 'g', 10).remove(QLocale().groupSeparator()));
        }
        QCOMPARE(alerts, 0);
        type(QStringLiteral("abc"));
        QCOMPARE(crop.sideWidth, 300.);
        c->session()->setUnsaved(false);
    }

    // Liste des polices : une même ligne jusqu'à Moyenne, puis environ 1,3, 1,7 et 2,6 fois plus haute ; l'exemple grandit à chaque
    // pas et n'est jamais rogné, avec toutes les polices de la machine (PhotoCraft #32325)
    void fontRowsFitPreview()
    {
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("type/fontPreview")); });
        MainWindow w;
        w.show();
        w.setTool(Tool::Type);
        auto* family = w.findChild<QFontComboBox*>(QStringLiteral("textFamily"));
        QVERIFY(family && family->count() > 0);
        QStyleOptionViewItem option;
        option.initFrom(family->view());
        option.widget = family->view();
        const int count = family->count();
        std::vector<int> plain(size_t(count), 0), last(size_t(count), 0);
        QStringList cut;
        for (const auto& [name, high] : {std::pair{"small", 1.}, std::pair{"medium", 1.}, std::pair{"large", 25. / 19}, std::pair{"extraLarge", 33. / 19}, std::pair{"huge", 49. / 19}}) {
            w.command(QStringLiteral("type.fontPreviewSize.") + QLatin1String(name))->trigger();
            for (int k = 0; k < count; ++k) {
                const QModelIndex index = family->model()->index(k, 0);
                const int row = family->view()->itemDelegate()->sizeHint(option, index).height();
                int& base = plain[size_t(k)];
                if (!base) base = row;
                QVERIFY(std::abs(row - base * high) <= 1);
                // L'exemple, à droite, dans une image plus haute que la ligne : de l'encre, aucune sur la première ni la dernière
                constexpr int kAround = 60;
                QImage image(1500, row + 2 * kAround, QImage::Format_RGB32);
                image.fill(Qt::white);
                {
                    QPainter p(&image);
                    option.rect = QRect(0, kAround, image.width(), row);
                    option.state = QStyle::State_Enabled;
                    option.palette.setColor(QPalette::Text, Qt::black);
                    option.palette.setColor(QPalette::Base, Qt::white);
                    family->view()->itemDelegate()->paint(&p, option, index);
                }
                int top = image.height(), bottom = -1;
                for (int y = 0; y < image.height(); ++y) {
                    const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
                    if (std::any_of(line + 900, line + image.width(), [](QRgb c) { return qGray(c) < 240; })) top = std::min(top, y), bottom = y;
                }
                const QString who = QStringLiteral("%1 %2 : %3 à %4 sur %5").arg(family->itemText(k), QLatin1String(name)).arg(top - kAround).arg(bottom - kAround).arg(row);
                if (bottom < 0) { // seulement si la police a ces lettres, et sans dessin
                    if (!QFontMetricsF(QFont(family->itemText(k))).tightBoundingRect(QStringLiteral("Exemple")).isEmpty()) cut << QStringLiteral("vide ") + who;
                    continue;
                }
                if (top <= kAround || bottom >= kAround + row - 1) cut << who;
                if (bottom - top + 1 < last[size_t(k)]) cut << QStringLiteral("rapetisse ") + who;
                last[size_t(k)] = bottom - top;
            }
        }
        QVERIFY2(cut.isEmpty(), qPrintable(cut.join(QLatin1Char('\n'))));
    }

    // Sélecteur de la barre d'options : une forme créée suit le dernier groupe, hors de tout groupe, dans l'ordre ; le panneau
    // Formes la garde dans « Mes formes » (PhotoCraft #14296). Propriétés montre l'icône d'un tracé (PhotoCraft #10787)
    void definedShapesFollowGroups()
    {
        auto& library = ShapeLibrary::instance();
        const auto clean = qScopeGuard([&] { library.reset(); });
        library.reset();
        ShapePicker picker(nullptr, true), panel;
        panel.enablePanelActions();
        const int groups = int(library.groups().size());
        QCOMPARE(picker.topLevelItemCount(), groups);
        const img::Path one = library.groups()[0].items[0].path, two = library.groups()[0].items[1].path;
        library.add({"RectA", one});
        library.add({"TriS", two});
        QCOMPARE(picker.topLevelItemCount(), groups + 2);
        QCOMPARE(picker.topLevelItem(groups)->text(0), QStringLiteral("RectA"));
        QCOMPARE(picker.topLevelItem(groups + 1)->text(0), QStringLiteral("TriS"));
        QCOMPARE(panel.topLevelItemCount(), groups + 1);
        QCOMPARE(panel.topLevelItem(groups)->childCount(), 2);
        std::string got;
        connect(&picker, &ShapePicker::chosen, this, [&](const img::ShapePreset& s) { got = s.name; });
        emit picker.itemClicked(picker.topLevelItem(groups + 1), 0);
        QCOMPARE(got, std::string("TriS"));
        library.remove(int(library.names().size()) - 1);
        QCOMPARE(picker.topLevelItemCount(), groups + 1);
        QVERIFY(QFile::exists(QStringLiteral(":/icons/vector-shape.svg")) && !icons::get(QStringLiteral("vector-shape")).pixmap(16, 16).isNull());
    }

    // Rotation et Perspective d'un grand calque : à part, avec progression ; Annuler rend la boîte telle qu'elle était, et le
    // résultat est le même que tout de suite (PhotoCraft #1015)
    void largeTransformsRunApart()
    {
        const auto clean = qScopeGuard([wait = Session::wholeWaitMs] { Session::wholeWaitMs = wait; });
        MainWindow w;
        CanvasWidget* c = opened(w, 900, 700);
        QVERIFY(c);
        Session* s = c->session();
        s->editLayers([](img::Document& d) {
            const int i = d.addLayer("Motif");
            for (int y = 100; y < 600; y += 20)
                for (int x = 100; x < 800; x += 20) d.layer(i).pixels.fillRect({x, y, 20, 20}, {uint8_t(x / 4), uint8_t(y / 3), uint8_t(x * y % 251), 255});
            d.layer(i).mask = img::maskFromSelection(img::Mask::rect(900, 700, {100, 100, 500, 500}), true);
            return true;
        }, QStringLiteral("Motif"));
        const int layer = s->doc().active();
        const auto pixels = [&] {
            std::vector<img::Rgba8> all;
            const img::Layer& l = s->doc().layer(layer);
            for (int y = 0; y < 700; y += 7)
                for (int x = 0; x < 900; x += 7) {
                    all.push_back(l.pixelAt(x, y));
                    all.back().a = uint8_t(all.back().a * l.mask->value(x, y) / 255);
                }
            return all;
        };
        const auto progress = [&] { return w.findChild<QProgressDialog*>(QStringLiteral("wholeProgress")); };
        for (const bool perspective : {false, true})
            for (const bool part : {false, true}) { // tout le calque, puis une sélection
                if (part) s->combineSelection(img::Mask::rect(900, 700, {150, 150, 400, 300}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
                const auto turn = [&] {
                    w.command(QString::fromLatin1(perspective ? "edit.transform.perspective" : "edit.transform.rotate"))->trigger();
                    if (!c->isTransforming()) return false;
                    TransformState& t = w.tools().transform;
                    if (perspective) {
                        t.makeQuad();
                        (*t.quad)[0] += QPointF(60, 0), (*t.quad)[1] -= QPointF(60, 0);
                    } else {
                        t.angle = 17;
                    }
                    return true;
                };
                const auto start = pixels();
                const int before = s->history().index();
                Session::wholeWaitMs = 60000;
                QVERIFY(turn());
                const auto quad = w.tools().transform.quad;
                QTest::keyClick(c, Qt::Key_Return);
                QVERIFY(!s->isLate() && !c->isTransforming());
                QCOMPARE(s->history().index(), before + 1);
                const auto wanted = pixels();
                QVERIFY(wanted != start);
                s->undo();
                QVERIFY(pixels() == start);
                Session::wholeWaitMs = 0;
                QVERIFY(turn());
                QTest::keyClick(c, Qt::Key_Return);
                QVERIFY(s->isLate() && progress());
                progress()->findChild<QPushButton*>()->click();
                QTRY_VERIFY(!s->isLate() && c->isTransforming());
                QCOMPARE(s->history().index(), before);
                QVERIFY(perspective ? w.tools().transform.quad == quad : w.tools().transform.angle == 17);
                QTest::keyClick(c, Qt::Key_Return);
                QVERIFY(s->isLate());
                QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
                QCOMPARE(s->history().index(), before + 1);
                QVERIFY(pixels() == wanted && !c->isTransforming());
                s->undo();
                QVERIFY(pixels() == start);
                s->deselect();
            }
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest435ObjetsB> registered;
#include "test_435_objetsb.moc"

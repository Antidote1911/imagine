#include "common.h"

#include "../../src/core/psd/psd.h"
#include "../../src/ui/layerstyledialog.h"

// Ligne d'écrêtage, glisser sur les yeux, vignettes à l'écran, plan de travail replié : lot 420
class UiTest420Calques : public UiTests {
    Q_OBJECT

    static int paint(Session* s, const char* name, const QRect& r, img::Rgba8 color)
    {
        s->addLayer();
        const int i = s->doc().active();
        s->editLayers([&](img::Document& d) {
            d.layer(i).name = name;
            d.layer(i).pixels.fillRect({r.x(), r.y(), r.width(), r.height()}, color);
            return true;
        }, QStringLiteral("Test"));
        return i;
    }
    static void mouse(QListWidget* list, QEvent::Type type, QPoint at, Qt::KeyboardModifiers mods = {}, bool held = false)
    {
        const bool move = type == QEvent::MouseMove, up = type == QEvent::MouseButtonRelease;
        QMouseEvent e(type, QPointF(at), QPointF(list->viewport()->mapToGlobal(at)), move ? Qt::NoButton : Qt::LeftButton,
                      up || (move && !held) ? Qt::NoButton : Qt::LeftButton, mods);
        QApplication::sendEvent(list->viewport(), &e);
    }

private slots:
    // La ligne entre deux calques se prend de 3 px au-dessus à 5 px au-dessous, avec un pointeur pour écrêter et un pour
    // libérer (#1642)
    void clipLine()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int one = b.box(10, 10, 20, 20), two = b.box(20, 10, 20, 20);
        auto* list = b.w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 3);
        const auto& d = b.s->doc();
        const auto rect = [&](int row) { return list->visualItemRect(list->item(row)); };
        const auto click = [&](int y) {
            const QPoint at(rect(0).left() + 160, y);
            mouse(list, QEvent::MouseButtonPress, at, Qt::AltModifier);
            mouse(list, QEvent::MouseButtonRelease, at, Qt::AltModifier);
            const bool clipped = d.layer(two).clipped;
            if (clipped) b.s->toggleClippingAt(two);
            QTest::qWait(5);
            return clipped;
        };
        const int line = rect(1).top(); // premier pixel de la ligne du dessous
        QVERIFY(!click(line - 4) && click(line - 3) && click(line - 1));
        QVERIFY(click(line) && click(line + 4) && !click(line + 5));
        // Le pointeur : Alt enfoncé puis relâché, la souris immobile
        const QPoint at(rect(0).left() + 160, line);
        const auto key = [&](QEvent::Type type) {
            QKeyEvent e(type, Qt::Key_Alt, type == QEvent::KeyPress ? Qt::NoModifier : Qt::AltModifier); // l'état d'avant la touche ; modifiers() la compte
            QApplication::sendEvent(&b.w, &e);
            return list->viewport()->cursor();
        };
        mouse(list, QEvent::MouseMove, at);
        const Qt::CursorShape plain = list->viewport()->cursor().shape();
        QVERIFY(plain != Qt::BitmapCursor);
        const QCursor clip = key(QEvent::KeyPress);
        QCOMPARE(clip.shape(), Qt::BitmapCursor);
        QCOMPARE(key(QEvent::KeyRelease).shape(), plain);
        QVERIFY(b.s->toggleClippingAt(two) && d.layer(two).clipped);
        QTest::qWait(5);
        const QCursor release = key(QEvent::KeyPress);
        QCOMPARE(release.shape(), Qt::BitmapCursor);
        QVERIFY(release.pixmap().toImage() != clip.pixmap().toImage());
        key(QEvent::KeyRelease);
        mouse(list, QEvent::MouseMove, {at.x(), rect(0).center().y()}, Qt::AltModifier);
        QCOMPARE(list->viewport()->cursor().shape(), plain);
        // Entre un groupe ouvert et son calque, rien ne s'écrête
        b.s->toggleClippingAt(two);
        b.s->setActiveLayer(one);
        QVERIFY(b.s->groupSelected(QStringLiteral("Groupe")));
        QTRY_COMPARE(list->count(), 4);
        const int steps = b.s->history().index();
        click(rect(2).top());
        QCOMPARE(b.s->history().index(), steps);
    }

    // Glisser le long des yeux donne à chaque ligne l'état de la première, en un seul état d'historique (cdd74e5f53)
    void eyeSweep()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int one = b.box(10, 10, 20, 20), two = b.box(20, 10, 20, 20), three = b.box(30, 10, 20, 20);
        auto* list = b.w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        const auto& d = b.s->doc();
        const auto sweep = [&](int from, int to) {
            const auto eye = [&](int row) { return QPoint(list->visualItemRect(list->item(row)).left() + 12, list->visualItemRect(list->item(row)).center().y()); };
            const QPoint a = eye(from), z = eye(to);
            mouse(list, QEvent::MouseButtonPress, a);
            mouse(list, QEvent::MouseMove, z, {}, true);
            mouse(list, QEvent::MouseButtonRelease, z);
            QTest::qWait(10);
        };
        QTRY_COMPARE(list->count(), 4);
        b.s->setLayerVisible(two, false);
        QTest::qWait(5);
        const int active = d.active();
        int steps = b.s->history().index();
        sweep(0, 2); // du haut : trois, deux (déjà masqué), un
        QVERIFY(!d.layer(three).visible && !d.layer(two).visible && !d.layer(one).visible && d.layer(0).visible);
        QCOMPARE(b.s->history().index(), steps + 1);
        QCOMPARE(d.active(), active);
        b.s->undo();
        QVERIFY(d.layer(three).visible && !d.layer(two).visible && d.layer(one).visible);
        // Les effets comptent aussi
        b.s->editLayers([&](img::Document& doc) {
            doc.layer(three).style = std::make_shared<const img::LayerStyle>(
                img::LayerStyle{true, {img::defaultEffect(img::FxKind::DropShadow), img::defaultEffect(img::FxKind::OuterGlow)}});
            doc.layer(two).visible = true;
            return true;
        }, QStringLiteral("Test"));
        QTRY_COMPARE(list->count(), 7);
        steps = b.s->history().index();
        sweep(4, 2); // le calque deux, puis ses voisins du dessus : les deux effets
        QVERIFY(!d.layer(two).visible && d.layer(three).visible && d.layer(three).style->enabled);
        QVERIFY(!d.layer(three).style->items[0].enabled && !d.layer(three).style->items[1].enabled);
        QCOMPARE(b.s->history().index(), steps + 1);
        // Un autre glisser fait un autre état ; un simple clic aussi
        sweep(4, 4);
        QVERIFY(d.layer(two).visible);
        QCOMPARE(b.s->history().index(), steps + 2);
        b.s->undo();
        b.s->undo();
        QVERIFY(d.layer(two).visible && d.layer(three).style->items[0].enabled && d.layer(three).style->items[1].enabled);
    }

    // En Niveaux de gris et en 32 bits, la vignette passe par le profil de l'écran, comme l'image (#20355)
    void thumbnailsFollowTheScreen()
    {
        const std::string before = img::colorSettings().monitor;
        const auto back = qScopeGuard([&] { img::colorSettings().monitor = before; });
        for (const char* mode : {"rgb", "gray", "gray16", "rgb32"}) {
            img::colorSettings().monitor = before;
            MoveBench b;
            QVERIFY(b.open());
            const QString which = QLatin1String(mode);
            paint(b.s, "A", {0, 0, 1000, 800}, {200, 60, 30, 255});
            b.s->changeWhole(which, [&](img::Document& d) {
                if (which.startsWith(QLatin1String("gray"))) img::convertMode(d, img::ColorMode::Grayscale, false, "Fond");
                if (which == QLatin1String("gray16")) img::convertDepth(d, img::SampleType::U16, false, "Fond", "Fond");
                if (which == QLatin1String("rgb32")) img::convertDepth(d, img::SampleType::F32, false, "Fond", "Fond");
                return true;
            }, [&](img::Document d) { b.s->replaceColors(std::move(d), which); });
            auto* panel = b.w.findChild<LayersPanel*>();
            auto* list = panel->findChild<QListWidget*>();
            const auto shown = [&] {
                const QImage im = list->item(0)->data(Qt::DecorationRole).value<QPixmap>().toImage();
                return im.pixelColor(im.width() / 2, im.height() / 2);
            };
            const auto expected = [&] {
                QImage im(1, 1, QImage::Format_RGBA8888_Premultiplied);
                b.s->doc().composite({500, 400, 1, 1}, im.bits(), im.bytesPerLine());
                colorui::toScreen(b.s->doc().color, im);
                return im.pixelColor(0, 0);
            };
            QTRY_VERIFY(b.s->doc().color.format.mode == img::ColorMode::Grayscale || !which.startsWith(QLatin1String("gray")));
            QTest::qWait(20);
            const QColor first = shown();
            img::colorSettings().monitor = "prophoto-compat";
            panel->refreshThumbnails();
            QTest::qWait(20);
            const QColor now = shown(), want = expected();
            if (which == QLatin1String("rgb") || which == QLatin1String("gray16")) QCOMPARE(now, first);
            else {
                QVERIFY2(now != first, mode);
                QVERIFY2(std::abs(now.red() - want.red()) <= 2 && std::abs(now.green() - want.green()) <= 2 && std::abs(now.blue() - want.blue()) <= 2,
                         qPrintable(QStringLiteral("%1 : %2 au lieu de %3").arg(which, now.name(), want.name())));
            }
        }
    }

    // Densité et Contour progressif d'un masque : le séparateur décimal est celui de la langue (#31690)
    void maskFieldSeparator()
    {
        const QLocale before = QLocale();
        const auto back = qScopeGuard([&] { QLocale::setDefault(before); });
        for (const bool comma : {true, false}) {
            QLocale::setDefault(comma ? QLocale(QLocale::French, QLocale::France) : QLocale(QLocale::English, QLocale::UnitedStates));
            MoveBench b;
            QVERIFY(b.open());
            b.box(10, 10, 20, 20);
            QVERIFY(b.s->addMask(Session::MaskKind::RevealAll));
            int alerts = 0;
            const auto type = [&](const QString& text) {
                QDoubleSpinBox* f = nullptr;
                for (QWidget* x : QApplication::allWidgets())
                    if (x->objectName() == QStringLiteral("maskFeatherField") && x->isVisible()) f = qobject_cast<QDoubleSpinBox*>(x);
                if (!f) return;
                f->setLocale(QLocale());
                f->setFocus();
                f->selectAll();
                QTest::keyClicks(f, text);
                QTest::keyClick(f, Qt::Key_Return);
                QTest::qWait(30);
                for (QWidget* x : QApplication::topLevelWidgets())
                    if (x->objectName() == QStringLiteral("maskEntryWarning") && x->isVisible()) ++alerts, qobject_cast<QMessageBox*>(x)->accept();
                QTest::qWait(10);
            };
            const auto feather = [&] { return b.s->doc().activeLayer()->mask->feather; };
            const QString own = comma ? QStringLiteral("12,5") : QStringLiteral("12.5"), other = comma ? QStringLiteral("14.5") : QStringLiteral("14,5");
            type(own);
            QCOMPARE(feather(), 12.5f);
            QCOMPARE(alerts, 0);
            type(other);
            QCOMPARE(feather(), 12.5f);
            QCOMPARE(alerts, 1);
        }
    }

    // Style de calque : sans effet, le carré suit quand même le Fond et l'opacité (2533be670e)
    void swatchWithoutEffects()
    {
        const auto swatch = [&](int opacity, int fill) {
            LayerStyleDialog::State state;
            state.opacity = opacity;
            state.fill = fill;
            LayerStyleDialog dlg(nullptr, state, std::nullopt, [](const LayerStyleDialog::State&) {});
            const QImage im = dlg.findChild<QLabel*>(QStringLiteral("layerStyleSwatch"))->pixmap().toImage();
            return im.pixelColor(im.width() / 2, im.height() / 2);
        };
        const QColor full = swatch(100, 100), faint = swatch(100, 30), half = swatch(50, 60);
        QCOMPARE(faint, half);
        for (const auto& [a, c] : {std::pair{full.red(), faint.red()}, {full.green(), faint.green()}, {full.blue(), faint.blue()}})
            QVERIFY(std::abs(c - (255 + (a - 255) * 0.3)) <= 1);
        QCOMPARE(swatch(100, 0), QColor(255, 255, 255));
    }

    // Plusieurs calques dupliqués : l'état porte le nom d'un seul (#14611)
    void duplicateStepName()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int one = b.box(10, 10, 20, 20), two = b.box(40, 10, 20, 20);
        b.s->setLayerSelection({one, two}, two);
        QVERIFY(b.s->duplicateLayer());
        QCOMPARE(b.s->doc().layerCount(), 5);
        QCOMPARE(b.s->history().label(b.s->history().index()), QStringLiteral("Dupliquer le calque"));
        b.s->undo();
        QCOMPARE(b.s->doc().layerCount(), 3);
    }

    // Un plan de travail replié prend les calques de réglage et de remplissage et les groupes ; Nouveau calque va au-dessus (#9147)
    void collapsedArtboardTakesNewLayers()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int made = b.s->makeArtboard({100, 100, 300, 300}, QStringLiteral("Plan"));
        QVERIFY(made >= 0);
        const auto& d = b.s->doc();
        const auto at = [&] {
            for (int i = 0; i < d.layerCount(); ++i)
                if (d.layer(i).artboard) return i;
            return -1;
        };
        const auto inside = [&](const std::function<void()>& make, bool open) {
            b.s->setActiveLayer(at());
            b.s->setGroupExpanded(at(), open);
            const int count = d.layerCount(), steps = b.s->history().index();
            make();
            const bool in = d.layerCount() == count + 1 && d.parentOf(d.active()) == at();
            while (b.s->history().index() > steps) b.s->undo();
            return in;
        };
        img::Adjustment invert;
        invert.kind = img::Adjustment::Kind::Invert;
        const std::function<void()> adjust = [&] { b.s->newAdjustmentLayer(invert, QStringLiteral("R"), QStringLiteral("R")); };
        const std::function<void()> fill = [&] { b.s->newFillLayer({}, QStringLiteral("F"), QStringLiteral("F")); };
        const std::function<void()> group = [&] { b.s->newGroup(QStringLiteral("G")); };
        for (const auto& make : {adjust, fill, group}) QVERIFY(inside(make, true) && inside(make, false));
        QVERIFY(inside([&] { b.s->addLayer(); }, true) && !inside([&] { b.s->addLayer(); }, false));
        // Un groupe ordinaire replié ne prend rien
        b.s->setActiveLayer(0);
        b.s->newGroup(QStringLiteral("Groupe"));
        const int g = d.active();
        b.s->setGroupExpanded(g, false);
        adjust();
        QCOMPARE(d.parentOf(d.active()), d.parentOf(g));
    }

    // Un remplissage de motif fait avec une sélection garde ses carreaux dans un PSD, dont la phase part de l'origine du document (#19990)
    void patternPhaseInPsd()
    {
        MoveBench b;
        QVERIFY(b.open());
        img::FillContent f;
        f.kind = img::FillContent::Kind::Pattern;
        f.align = true;
        f.patternName = "Quarts";
        f.patternWidth = f.patternHeight = 20;
        for (int y = 0; y < 20; ++y)
            for (int x = 0; x < 20; ++x) f.patternPixels.insert(f.patternPixels.end(), {uint8_t(x * 12), uint8_t(y * 12), 60, 255});
        b.s->combineSelection(img::Mask::rect(1000, 800, {33, 47, 200, 150}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        const int i = b.s->newFillLayer(f, QStringLiteral("Motif"), QStringLiteral("Motif"));
        QVERIFY(b.s->doc().layer(i).mask);
        const auto image = [](const img::Document& d) {
            QImage im(d.width(), d.height(), QImage::Format_RGBA8888_Premultiplied);
            d.composite(d.bounds(), im.bits(), im.bytesPerLine());
            return im;
        };
        for (const float phase : {0.f, 4.f}) {
            f.patternX = phase;
            b.s->editLayers([&](img::Document& d) {
                d.layer(i).fill = std::make_shared<const img::FillContent>(f);
                return true;
            }, QStringLiteral("Test"));
            std::string error;
            const std::vector<uint8_t> file = img::writePsd(b.s->doc(), error);
            img::Document back;
            QVERIFY2(!file.empty() && img::readPsd(file, back, error), error.c_str());
            QCOMPARE(image(back), image(b.s->doc()));
            QCOMPARE(back.layer(i).fill->patternX, phase);
            const std::vector<uint8_t> again = img::writePsd(back, error); // sans retouche, le bloc du fichier reste
            const auto stored = [](const std::vector<uint8_t>& bytes) {
                const QByteArray all(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()));
                return all.mid(all.indexOf("Hrzn", all.indexOf("PtFl")) + 8, 8);
            };
            QByteArray want(8, 0);
            qToBigEndian(double(33 + phase), want.data());
            QCOMPARE(stored(file), want);
            QCOMPARE(stored(again), want);
        }
    }

    // Une forme inversée continue hors de la zone de travail : ses effets ni ceux de son groupe n'en suivent le bord (#9048)
    void invertedShapeHasNoEdgeAtTheCanvas()
    {
        img::Document d(40, 40);
        d.addLayer("Fond");
        d.layer(0).pixels.fillRect({0, 0, 40, 40}, {0, 0, 0, 255});
        const int i = d.addLayer("Forme");
        img::Layer& l = d.layer(i);
        img::FillContent f;
        f.kind = img::FillContent::Kind::Solid;
        l.fill = std::make_shared<const img::FillContent>(f);
        l.shape = true;
        l.vmask.emplace();
        l.vmask->path = img::rectShape(12, 12, 16, 16);
        l.vmask->inverted = true;
        l.fillOpacity = 0;
        img::Effect stroke = img::defaultEffect(img::FxKind::Stroke);
        stroke.size = 4;
        stroke.color = {255, 0, 0};
        l.style = std::make_shared<const img::LayerStyle>(img::LayerStyle{true, {stroke}});
        const auto lit = [&] {
            QStringList out;
            QImage im(40, 40, QImage::Format_RGBA8888_Premultiplied);
            d.composite(d.bounds(), im.bits(), im.bytesPerLine());
            for (const QPoint p : {QPoint(20, 0), QPoint(20, 1), QPoint(20, 39), QPoint(0, 20), QPoint(39, 20), QPoint(39, 39), QPoint(0, 0)})
                if (im.pixelColor(p) != QColor(0, 0, 0)) out << QStringLiteral("%1,%2 %3").arg(p.x()).arg(p.y()).arg(im.pixelColor(p).name());
            return out;
        };
        QVERIFY2(lit().isEmpty(), qPrintable(lit().join(QLatin1Char(' '))));
        d.setActive(i);
        QVERIFY(d.groupSelected("Groupe") >= 0);
        img::Effect bevel = img::defaultEffect(img::FxKind::BevelEmboss);
        bevel.style = img::BevelStyle::OuterBevel;
        bevel.size = 6;
        QVERIFY(d.activeLayer()->group);
        d.activeLayer()->style = std::make_shared<const img::LayerStyle>(img::LayerStyle{true, {bevel}});
        QVERIFY2(lit().isEmpty(), qPrintable(lit().join(QLatin1Char(' '))));
        img::convertDepth(d, img::SampleType::U16, false, "Fond", "Fond"); // l'autre fusion
        QVERIFY2(lit().isEmpty(), qPrintable(lit().join(QLatin1Char(' '))));
        // Le trou garde son contour et son biseau
        QImage im(40, 40, QImage::Format_RGBA8888_Premultiplied);
        d.composite(d.bounds(), im.bits(), im.bytesPerLine());
        QStringList column;
        for (int y = 6; y < 34; ++y) column << im.pixelColor(20, y).name();
        const QString seen = column.join(QLatin1Char(' '));
        // Contour intérieur : dans la forme, autour du trou ; le biseau éclaire le bas du trou
        QVERIFY2(im.pixelColor(20, 9) == QColor(255, 0, 0) && im.pixelColor(20, 30) == QColor(255, 0, 0), qPrintable(seen));
        QVERIFY2(im.pixelColor(20, 25).red() > 30 && im.pixelColor(20, 16) == QColor(0, 0, 0), qPrintable(seen));
    }
};

static const UiTestsIn<UiTest420Calques> registered;
#include "test_420_calques.moc"

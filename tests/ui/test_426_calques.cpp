#include "common.h"

#include "../../src/core/effects.h"
#include "../../src/core/frame.h"
#include "../../src/core/psd/psd.h"
#include "../../src/core/smartobject.h"
#include "../../src/ui/layerstyledialog.h"
#include "../../src/ui/orafile.h"

// Sélection d'objet et rapide sur un groupe, mode Masque d'un document Multicouche, case d'un cadre, filtre non pris en charge,
// aperçu d'un calque fondu : lot 426
class UiTest426Calques : public UiTests {
    Q_OBJECT

    static void show(MainWindow& w)
    {
        w.resize(1200, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
    }
    static int count(const img::Document& d)
    {
        int n = 0;
        for (int y = 0; y < d.height(); ++y)
            for (int x = 0; x < d.width(); ++x) n += d.selection().at(x, y) > 127;
        return n;
    }
    static Session* multichannel(MainWindow& w)
    {
        Session* s = w.newDocument(20, 20, true)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 20, 20}, {200, 100, 50, 255});
        w.command(QStringLiteral("image.mode.multichannel"))->trigger();
        return s;
    }
    static int quick(const Session& s)
    {
        for (size_t k = 0; k < s.doc().channels.size(); ++k)
            if (s.doc().channels[k].quickMask) return static_cast<int>(k);
        return -1;
    }

private slots:
    // Un clic de la Sélection d'objet : tout le document sur un groupe ou un calque uni ; à côté du seul objet d'un calque,
    // tout sauf lui (#12863)
    void objectClickWithoutObject()
    {
        img::Document doc(60, 40);
        doc.addLayer("Fond");
        doc.layer(0).pixels.fillRect({0, 0, 60, 40}, {255, 255, 255, 255});
        doc.addLayer("Disque");
        doc.layer(1).pixels.fillRect({10, 10, 20, 20}, {200, 30, 30, 255});
        Session s(std::move(doc), QStringLiteral("Image"));
        const auto& d = s.doc();
        s.setActiveLayer(0);
        QVERIFY(s.objectSelectionAt({20, 20}, false, img::Mask::Op::Replace));
        QCOMPARE(count(d), 60 * 40);
        s.deselect();
        s.setActiveLayer(1);
        QVERIFY(s.objectSelectionAt({50, 5}, false, img::Mask::Op::Replace));
        QCOMPARE(count(d), 60 * 40 - 20 * 20);
        QCOMPARE(int(d.selection().at(20, 20)), 0);
        s.deselect();
        s.groupSelected(QStringLiteral("Groupe"));
        QVERIFY(d.activeLayer()->group && s.plainGroupTargeted(false) && !s.plainGroupTargeted(true));
        QVERIFY(s.objectSelectionAt({20, 20}, false, img::Mask::Op::Replace));
        QCOMPARE(count(d), 60 * 40);
        QCOMPARE(s.history().label(s.history().index()), QStringLiteral("Sélection d'objet"));
        s.deselect();
        QVERIFY(!s.objectSelectionAt({70, 20}, false, img::Mask::Op::Replace)); // hors du document
        QVERIFY(!d.hasSelection());
    }

    // Sélection rapide sur un groupe : le disque de la pointe seul (#12933)
    void quickSelectionOnAGroup()
    {
        img::Document doc(400, 300);
        doc.addLayer("Fond");
        doc.layer(0).pixels.fillRect({0, 0, 400, 300}, {255, 255, 255, 255});
        doc.addLayer("Carré");
        doc.layer(1).pixels.fillRect({150, 100, 100, 100}, {200, 30, 30, 255});
        Session s(std::move(doc), QStringLiteral("Image"));
        s.setActiveLayer(1);
        s.groupSelected(QStringLiteral("Groupe"));
        QVERIFY(s.doc().activeLayer()->group);
        QVERIFY(s.quickSelection({{200, 150}}, 30, false, img::Mask::Op::Replace));
        const int disc = count(s.doc());
        QVERIFY2(disc > 600 && disc < 1300, qPrintable(QString::number(disc)));
        s.deselect();
        QVERIFY(s.quickSelection({{200, 150}}, 30, true, img::Mask::Op::Replace)); // l'image fusionnée
        QVERIFY2(count(s.doc()) > 9000, qPrintable(QString::number(count(s.doc()))));
    }

    // Annuler et rétablir l'entrée et la sortie du mode Masque d'un document Multicouche (#20747, #20748)
    void multichannelQuickMaskSteps()
    {
        MainWindow w;
        show(w);
        Session* s = multichannel(w);
        const img::Document& d = s->doc();
        QVERIFY(s->inkCount() == 3 && s->allInks());
        s->selectChannel(img::alphaBase(s->doc()) + 1, false);
        s->toggleQuickMask();
        QVERIFY(s->quickMaskTargeted());
        s->undo(); // l'entrée : l'encre redevient la cible
        QVERIFY(!s->inQuickMask());
        QCOMPARE(s->alphaTarget(), 1);
        // Une autre encre visée, un œil fermé : rétablir retient l'encre et laisse les yeux
        s->selectChannel(img::alphaBase(s->doc()) + 2, false);
        s->setChannelVisible(img::alphaBase(s->doc()) + 0, true);
        QVERIFY(d.channels[0].visible && !d.channels[1].visible && d.channels[2].visible);
        s->redo();
        QVERIFY(s->quickMaskTargeted());
        QVERIFY(d.channels[0].visible && !d.channels[1].visible && d.channels[2].visible);
        s->toggleQuickMask();
        QCOMPARE(s->alphaTarget(), 2);
        QVERIFY(!s->allInks());
        s->undo(); // la sortie : le masque redevient la cible, l'encre reste retenue
        QVERIFY(s->quickMaskTargeted());
        s->redo();
        QVERIFY(!s->inQuickMask());
        QCOMPARE(s->alphaTarget(), 2);
        s->undo();
        s->toggleQuickMask();
        QCOMPARE(s->alphaTarget(), 2);
        // Entré et quitté depuis toutes les encres, les deux annulés, une encre visée, les deux rétablis
        s->selectChannel(-1, false);
        QVERIFY(s->allInks());
        s->toggleQuickMask();
        s->toggleQuickMask();
        QVERIFY(s->allInks());
        s->undo();
        s->undo();
        QVERIFY(s->allInks());
        s->selectChannel(img::alphaBase(s->doc()) + 1, false);
        s->redo();
        QVERIFY(s->quickMaskTargeted());
        s->redo();
        QVERIFY(!s->inQuickMask() && !s->allInks());
        QCOMPARE(s->alphaTarget(), 1);
    }

    // Ctrl+2 en mode Masque d'un document Multicouche : le masque reste la cible, les yeux ne bougent pas (#19850)
    void multichannelCompositeInQuickMask()
    {
        MainWindow w;
        show(w);
        Session* s = multichannel(w);
        s->selectChannel(img::alphaBase(s->doc()) + 1, false);
        s->toggleQuickMask();
        s->setChannelVisible(img::alphaBase(s->doc()) + 0, true);
        s->selectChannel(-1, false);
        QCOMPARE(s->alphaTarget(), quick(*s));
        QVERIFY(s->doc().channels[0].visible && s->doc().channels[1].visible && !s->doc().channels[2].visible);
        s->toggleQuickMask();
        QCOMPARE(s->alphaTarget(), 1);
        QVERIFY(s->doc().channels[0].visible && s->doc().channels[1].visible && !s->doc().channels[2].visible);
        // Une encre visée pendant le mode Masque la reste ensuite
        s->toggleQuickMask();
        s->selectChannel(img::alphaBase(s->doc()) + 2, false);
        s->toggleQuickMask();
        QCOMPARE(s->alphaTarget(), 2);
    }

    // La case d'un cadre : grise, un rectangle blanc à sa place dès qu'il a un contenu, dont elle porte la marque (#20356)
    void frameCells()
    {
        img::Document doc(120, 80);
        doc.addLayer("Fond");
        const int child = doc.addLayer("Image");
        doc.layer(child).pixels.fillRect({0, 0, 120, 80}, {255, 0, 0, 255});
        img::makeFrame(doc, img::ellipseShape(30, 20, 60, 40), {}, "Plein", child);
        img::makeFrame(doc, img::rectShape(0, 0, 60, 40), {}, "Vide", -1);
        Session s(std::move(doc), QStringLiteral("Image"));
        LayersPanel panel;
        panel.setSession(&s);
        panel.resize(420, 480);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* list = panel.findChild<QListWidget*>();
        const auto item = [&](const char* name) { return list->findItems(QString::fromUtf8(name), Qt::MatchExactly).value(0); };
        const auto cell = [&](const char* name) { return item(name)->data(Qt::DecorationRole).value<QPixmap>().toImage(); };
        QVERIFY(item("Plein") && item("Vide"));
        const QImage full = cell("Plein"), empty = cell("Vide");
        const auto at = [](const QImage& im, double x, double y) { return im.pixelColor(int(im.width() * x), int(im.height() * y)); };
        QCOMPARE(at(full, 0.5, 0.5), QColor(Qt::white));
        QCOMPARE(at(full, 0.3, 0.32), QColor(Qt::white)); // le coin que l'ellipse laisse
        QCOMPARE(at(full, 0.1, 0.1), QColor(128, 128, 128));
        QCOMPARE(at(empty, 0.2, 0.2), QColor(128, 128, 128));
        // La marque du contenu : la vignette de l'objet dynamique n'est plus toute rouge
        const auto marked = [&] {
            const QImage view = list->viewport()->grab().toImage().scaled(list->viewport()->size());
            const QRect r = list->visualItemRect(item("Plein"));
            int whites = 0;
            for (int y = r.center().y(); y < r.bottom(); ++y)
                for (int x = r.left() + 95; x < r.left() + 135; ++x) whites += x < view.width() && view.pixelColor(x, y) == QColor(Qt::white);
            return whites;
        };
        const int before = marked();
        s.editLayers([&](img::Document& d) {
            d.setActive(child);
            return img::convertToSmartObject(d);
        }, QStringLiteral("Test"));
        QVERIFY(s.doc().layer(child).smart);
        QTRY_VERIFY2(marked() > before + 10, qPrintable(QString::number(marked())));
    }

    // Un filtre que l'on ne sait pas calculer et qui se montre : ce qui le garderait en recalculant l'objet est refusé (#15448)
    void unsupportedFilterKeepsItsEffect()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int i = b.box(100, 100, 40, 30);
        b.w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        const auto& d = b.s->doc();
        QVERIFY(d.layer(i).smart);
        const auto stack = [&](std::initializer_list<const char*> names) {
            b.s->editLayers([&](img::Document& doc) {
                auto sm = std::make_shared<img::SmartObject>(*doc.layer(i).smart);
                sm->filters.clear();
                for (const char* name : names) {
                    img::SmartFilter f;
                    f.command = "psd.unsupportedFilter";
                    f.name = name;
                    f.visible = f.name != "Caché";
                    sm->filters.push_back(f);
                }
                doc.layer(i).smart = std::move(sm);
                doc.layer(i).pixels.fillRect({0, 0, 40, 30}, {0, 255, 0, 255}); // l'effet, venu du fichier
                return true;
            }, QStringLiteral("Test"));
        };
        QStringList said;
        connect(b.s, &Session::refused, b.s, [&](const QString& why) { said << why; });
        const auto green = [&] { return d.layer(i).pixels.pixel(20, 15).g == 255; };
        stack({"Caché", "Brut"});
        const int steps = b.s->history().index();
        b.w.setSmartFilterVisible(i, 1, false);
        b.w.setSmartFilterVisible(i, -1, false);
        QVERIFY(!b.s->moveSmartFilter(i, 1, 0));
        QVERIFY(!b.s->addFilterMask(i));
        b.w.deleteSmartFilter(i, 0);
        b.w.command(QStringLiteral("filter.blur.average"))->trigger(); // un filtre de plus
        QCOMPARE(b.s->history().index(), steps);
        QVERIFY(green());
        QCOMPARE(said.size(), 6);
        for (const QString& why : said) QVERIFY2(why.contains(QStringLiteral("Brut")) && why.contains(QStringLiteral("Supprimez-le")), qPrintable(why));
        // Le supprimer passe, et recalcule l'objet
        b.w.deleteSmartFilter(i, 1);
        QTRY_COMPARE(d.layer(i).smart->filters.size(), size_t(1));
        QVERIFY(!green());
        // Deux : ils ne partent qu'ensemble
        stack({"Brut", "Autre"});
        said.clear();
        b.w.deleteSmartFilter(i, 0);
        QVERIFY(green());
        QVERIFY(said.size() == 1 && said[0].contains(QStringLiteral("Autre")) && said[0].contains(QStringLiteral("Effacez")));
        b.w.command(QStringLiteral("layer.smartFilter.clearSmartFilters"))->trigger();
        QTRY_VERIFY(d.layer(i).smart->filters.empty());
    }

    // Transformation manuelle : un calque du dessus en Superposition se fond déjà dans l'aperçu (#11588)
    void transformPreviewKeepsTheBlend()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int i = b.box(100, 100, 80, 60);
        QVERIFY(b.c->beginTransform() && !b.s->needsMaskedTransformPreview());
        b.c->cancelTransform();
        b.s->doc().layer(i).pixels.fillRect({0, 0, 80, 60}, {0, 0, 0, 255});
        b.s->doc().layer(i).blend = img::BlendMode::Screen;
        b.s->commit(QStringLiteral("Superposition"));
        b.s->setActiveLayer(i);
        QVERIFY(b.c->beginTransform() && b.s->needsMaskedTransformPreview());
        b.w.tools().transform.x += 30;
        b.c->update();
        QApplication::processEvents();
        const QPoint at = b.c->fromDoc({200, 145}).toPoint();
        const auto pixel = [&] {
            const QImage view = b.c->grab().toImage();
            return view.pixelColor((QPointF(at) * view.devicePixelRatio()).toPoint());
        };
        QCOMPARE(pixel(), QColor(Qt::white)); // le noir s'efface, comme à la validation
        b.c->cancelTransform();
    }

    // Style de calque sur un écran bas : la boîte y tient, quelle que soit la page (#9515)
    void styleDialogFitsTheScreen()
    {
        const int room = QGuiApplication::primaryScreen()->availableGeometry().height();
        LayerStyleDialog dlg(nullptr, LayerStyleDialog::State{}, img::FxKind::BevelEmboss, [](const LayerStyleDialog::State&) {});
        auto* pages = dlg.findChild<QStackedWidget*>();
        QVERIFY(pages);
        for (int i = 0; i < pages->count(); ++i) QVERIFY2(pages->widget(i)->minimumSizeHint().height() <= room, qPrintable(QString::number(i)));
        dlg.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dlg));
        QVERIFY2(dlg.height() <= room, qPrintable(QStringLiteral("%1 > %2").arg(dlg.height()).arg(room)));
    }

    // OpenRaster : un masque vectoriel désactivé n'est pas appliqué, l'avertissement le dit (#22849)
    void disabledVectorMaskInOpenRaster()
    {
        for (const bool enabled : {true, false}) {
            img::Document doc(40, 30);
            doc.addLayer("Calque");
            doc.layer(0).pixels.fillRect({0, 0, 40, 30}, {200, 30, 30, 255});
            doc.layer(0).vmask.emplace();
            doc.layer(0).vmask->path = img::rectShape(0, 0, 10, 10);
            doc.layer(0).vmask->enabled = enabled;
            const QString said = orafile::losses(doc).join(QLatin1Char('\n'));
            QCOMPARE(said.contains(QStringLiteral("les masques vectoriels désactivés ne sont pas enregistrés en OpenRaster")), !enabled);
            QCOMPARE(said.contains(QStringLiteral("les masques vectoriels sont appliqués aux pixels du calque")), enabled);
            QString error;
            img::Document back;
            QVERIFY(orafile::decode(orafile::encode(doc, error), back, error));
            QCOMPARE(int(back.layer(0).pixels.pixel(30 - back.layer(0).x, 20 - back.layer(0).y).a), enabled ? 0 : 255);
        }
    }

    // Un groupe d'un plan de travail converti en objet dynamique, enregistré en PSD puis relu : l'image du calque reste , et son contenu
    // aussi. Seule la marque du plan de travail manque : le dégradé du contour couvre alors tout ce contenu, qui a sa taille (#26256)
    void artboardGroupObjectThroughPsd()
    {
        img::Document doc(40, 200);
        img::Layer rect, group, board;
        rect.name = "Rectangle";
        rect.depth = 2;
        rect.pixels.fillRect({5, 170, 30, 20}, {255, 255, 255, 255});
        group.name = "Groupe";
        group.group = true;
        group.depth = 1;
        img::LayerStyle style;
        img::Effect stroke;
        stroke.kind = img::FxKind::Stroke;
        stroke.size = 5;
        stroke.position = img::StrokePosition::Inside;
        stroke.fill = img::FxFill::Gradient;
        stroke.gradient.align = true;
        stroke.gradient.angle = 90;
        style.items = {stroke};
        group.style = std::make_shared<const img::LayerStyle>(style);
        board.name = "Plan";
        board.group = true;
        board.artboard = img::Artboard{{0, 0, 40, 200}, img::Artboard::Background::Transparent};
        doc.restore({rect, group, board}, 1);
        QVERIFY(img::convertToSmartObject(doc));
        const auto at = [](const img::Document& d, int x, int y) {
            std::array<uint8_t, 4> px{};
            d.composite({x, y, 1, 1}, px.data(), 4);
            return QColor(px[0], px[1], px[2], px[3]);
        };
        const auto near = [](QColor a, QColor b) { return std::abs(a.red() - b.red()) <= 3 && std::abs(a.alpha() - b.alpha()) <= 3; };
        std::string error;
        const std::vector<uint8_t> bytes = img::writePsd(doc, error);
        QVERIFY2(!bytes.empty(), error.c_str());
        img::Document back;
        QVERIFY2(img::readPsd(bytes, back, error), error.c_str());
        const img::Layer* object = nullptr;
        for (int i = 0; i < back.layerCount(); ++i)
            if (back.layer(i).smart) object = &back.layer(i);
        QVERIFY(object && object->smart->contents);
        for (const int y : {171, 188}) QVERIFY(near(at(back, 20, y), at(doc, 20, y)));
        const img::Document& inside = *object->smart->contents;
        const img::Layer& top = inside.layer(inside.layerCount() - 1);
        const img::Document& before = *doc.activeLayer()->smart->contents;
        QVERIFY(before.layer(before.layerCount() - 1).fromArtboard);
        QVERIFY(top.group && !top.fromArtboard);
        QCOMPARE(QSize(inside.width(), inside.height()), QSize(before.width(), before.height()));
        for (const int y : {1, before.height() - 2}) QVERIFY(near(at(inside, 15, y), at(before, 15, y)));
    }
};

static const UiTestsIn<UiTest426Calques> registered;
#include "test_426_calques.moc"

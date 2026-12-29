#include "common.h"

#include "../../src/core/effects.h"
#include "../../src/core/fileformat.h"
#include "../../src/core/layercomps.h"
#include "../../src/core/smartobject.h"
#include "../../src/ui/channelspanel.h"

// Échap pendant un glisser sur les yeux, groupe pris dans un plan de travail, verrous, champs du panneau Calques : lot 425
class UiTest425Calques : public UiTests {
    Q_OBJECT

    static void mouse(QListWidget* list, QEvent::Type type, QPoint at, bool held = false)
    {
        const bool move = type == QEvent::MouseMove, up = type == QEvent::MouseButtonRelease;
        QMouseEvent e(type, QPointF(at), QPointF(list->viewport()->mapToGlobal(at)), move ? Qt::NoButton : Qt::LeftButton,
                      up || (move && !held) ? Qt::NoButton : Qt::LeftButton, {});
        QApplication::sendEvent(list->viewport(), &e);
    }
    static QPoint eye(QListWidget* list, int row)
    {
        const QRect r = list->visualItemRect(list->item(row));
        return {r.left() + 12, r.center().y()};
    }
    static void show(MainWindow& w)
    {
        w.resize(1200, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
    }

private slots:
    // Panneau Couches : Échap pendant le glisser rend les yeux d'avant, dans tous les cas, et le reste du geste ne fait rien
    void channelEyesEscape()
    {
        MainWindow w;
        show(w);
        CanvasWidget* c = w.newDocument(40, 30, false);
        Session* s = c->session();
        s->doc().channels.push_back({});
        s->doc().channels.back().name = "Alpha 1";
        s->doc().channels.back().visible = false;
        s->commit(QStringLiteral("Test"));
        w.showPanel(QStringLiteral("channels"));
        auto* list = w.findChild<QListWidget*>(QStringLiteral("channelList"));
        QVERIFY(list);
        QTRY_VERIFY(list->isVisible() && list->count() == 5); // RVB, trois couleurs, alpha
        const auto state = [&] {
            QString out;
            for (int k = 0; k < 3; ++k) out += s->doc().colorShown[static_cast<size_t>(k)] ? QLatin1Char('1') : QLatin1Char('0');
            return out + (s->doc().channels[0].visible ? QLatin1Char('1') : QLatin1Char('0'));
        };
        // Toutes montrées ; une seule montrée, que le glisser cache d'abord
        for (const QString& before : {QStringLiteral("1110"), QStringLiteral("1000"), QStringLiteral("0101")}) {
            for (int k = 0; k < 3; ++k) s->setChannelVisible(k, true);
            for (int k = 0; k < 3; ++k) s->setChannelVisible(k, before[k] == QLatin1Char('1'));
            s->setChannelVisible(img::alphaBase(s->doc()), before[3] == QLatin1Char('1'));
            QTest::qWait(10);
            QCOMPARE(state(), before);
            const int first = before[0] == QLatin1Char('1') ? 1 : 2;
            mouse(list, QEvent::MouseButtonPress, eye(list, first));
            QTest::qWait(10);
            mouse(list, QEvent::MouseMove, eye(list, first + 1), true);
            QTest::qWait(10);
            QVERIFY2(state() != before, qPrintable(before));
            QTest::keyClick(c, Qt::Key_Escape); // le clavier est au canevas
            QCOMPARE(state(), before);
            QTest::qWait(10);
            mouse(list, QEvent::MouseMove, eye(list, 4), true);
            mouse(list, QEvent::MouseButtonRelease, eye(list, 4));
            QTest::qWait(10);
            QCOMPARE(state(), before);
        }
        // Le geste suivant marche
        mouse(list, QEvent::MouseButtonPress, eye(list, 2));
        QTest::qWait(10);
        mouse(list, QEvent::MouseButtonRelease, eye(list, 2));
        QCOMPARE(state(), QStringLiteral("0001"));
    }

    // Échap après un glisser sur les yeux des calques, ou sur les marques des compositions, ne laisse pas d'état d'historique
    void droppedSweepLeavesNoState()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int one = b.box(10, 10, 20, 20), two = b.box(20, 10, 20, 20);
        Session* s = b.s;
        s->editLayers([](img::Document& d) {
            for (const char* name : {"Une", "Deux"}) img::newLayerComp(d, name, "", true, true, false);
            return true;
        }, QStringLiteral("Test"));
        s->markSaved(QStringLiteral("/tmp/essai.imagine"));
        QVERIFY(!s->isModified());
        const int states = s->history().count();
        auto* list = b.w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 3);
        QTest::qWait(10);
        mouse(list, QEvent::MouseButtonPress, eye(list, 0));
        mouse(list, QEvent::MouseMove, eye(list, 1), true);
        QVERIFY(!s->doc().layer(one).visible && !s->doc().layer(two).visible);
        QCOMPARE(s->history().count(), states + 1);
        QTest::keyClick(b.c, Qt::Key_Escape);
        mouse(list, QEvent::MouseButtonRelease, eye(list, 1));
        QTRY_COMPARE(s->history().count(), states);
        QVERIFY(s->doc().layer(one).visible && s->doc().layer(two).visible && !s->isModified());
        // Un clic gardé fait toujours son état
        mouse(list, QEvent::MouseButtonPress, eye(list, 0));
        mouse(list, QEvent::MouseButtonRelease, eye(list, 0));
        QTest::qWait(10);
        QVERIFY(s->history().count() == states + 1 && !s->doc().layer(two).visible && s->isModified());
        s->undo();
        // Les compositions
        b.w.showPanel(QStringLiteral("layerComps"));
        QListWidget* comps = b.w.findChild<LayerCompsPanel*>()->list();
        QTRY_VERIFY(comps->isVisible() && comps->count() == 3);
        const auto mark = [&](int comp) {
            const QRect r = comps->visualItemRect(comps->item(comp + 1));
            return QPoint(r.right() - 12, r.center().y());
        };
        const int index = s->history().index();
        mouse(comps, QEvent::MouseButtonPress, mark(0));
        mouse(comps, QEvent::MouseMove, mark(1), true);
        QVERIFY(s->doc().comps.list[0].appearance && s->doc().comps.list[1].appearance);
        QCOMPARE(s->history().index(), index + 1);
        QTest::keyClick(comps, Qt::Key_Escape);
        mouse(comps, QEvent::MouseButtonRelease, mark(1));
        QCOMPARE(s->history().index(), index);
        QVERIFY(!s->doc().comps.list[0].appearance && !s->doc().comps.list[1].appearance);
    }

    // Filtres dynamiques lâchés sur un calque de pixels alors qu'aucun calque n'est choisi : aucun ne le devient (#12991)
    void smartFiltersWithoutActiveLayer()
    {
        MoveBench b;
        QVERIFY(b.open());
        Session* s = b.s;
        const int source = b.box(10, 10, 20, 20);
        QVERIFY(s->editLayers([](img::Document& doc) { return img::convertToSmartObject(doc); }, QStringLiteral("Test")));
        QVERIFY(s->editSmartFilters(source, QStringLiteral("Test"), [](img::SmartObject& sm) {
            img::SmartFilter f;
            f.command = "filter.essai";
            f.fn = [](img::Plane&, const img::FilterArea&, const img::Mask&) { return img::Rect{}; };
            sm.filters.push_back(f);
        }));
        const int pixels = b.box(100, 10, 20, 20);
        s->deselectLayers();
        QVERIFY(!s->doc().hasActive());
        const int steps = s->history().index();
        QVERIFY(s->transferSmartFilters(source, -1, pixels, true));
        QVERIFY(s->doc().layer(pixels).smart && s->doc().layer(pixels).smart->filters.size() == 1);
        QVERIFY(!s->doc().hasActive() && s->doc().selectedLayers().empty());
        QCOMPARE(s->history().index(), steps + 1);
        s->undo();
        QVERIFY(!s->doc().layer(pixels).smart && !s->doc().hasActive());
    }

    // Un groupe copié ou converti hors de son plan de travail garde le dégradé de contour qu'il y montrait ; collé, il prend
    // celui d'un groupe du document (#26256)
    void groupOutOfArtboardKeepsItsStroke()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(40, 200, false)->session();
        s->editLayers([](img::Document& d) {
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
            d.restore({rect, group, board}, 1);
            return true;
        }, QStringLiteral("Test"));
        const auto at = [](const img::Document& d, int x, int y) {
            std::array<uint8_t, 4> px{};
            d.composite({x, y, 1, 1}, px.data(), 4);
            return QColor(px[0], px[1], px[2], px[3]);
        };
        const auto near = [](QColor a, QColor b) { return std::abs(a.red() - b.red()) <= 3 && std::abs(a.green() - b.green()) <= 3 && std::abs(a.alpha() - b.alpha()) <= 3; };
        const QColor top = at(s->doc(), 20, 171), low = at(s->doc(), 20, 188);
        QVERIFY(std::abs(top.red() - low.red()) > 100); // tout le dégradé tient dans le cadre du groupe
        QImage image;
        QPoint origin;
        img::PixelClip exact;
        const auto copied = s->copyLayers(&image, &origin, &exact);
        QVERIFY(copied);
        QVERIFY(near(image.pixelColor(QPoint(20, 171) - origin), top) && near(image.pixelColor(QPoint(20, 188) - origin), low));
        // Collé dans un document sans plan de travail : un groupe ordinaire, dont le dégradé couvre le document
        img::Document plain(40, 200);
        Session other(std::move(plain), QStringLiteral("Autre"));
        Session::PastePlacement same;
        same.origin = origin;
        same.inPlace = true;
        QVERIFY(other.pasteLayers(*copied, same, image.size(), nullptr));
        QVERIFY(other.doc().activeLayer()->group && !other.doc().activeLayer()->fromArtboard);
        QVERIFY(std::abs(at(other.doc(), 20, 171).red() - at(other.doc(), 20, 188).red()) < 60);
        // Converti en objet dynamique : même image, aussi quand son contenu a été enregistré puis relu
        QVERIFY(s->editLayers([](img::Document& doc) { return img::convertToSmartObject(doc); }, QStringLiteral("Test")));
        QVERIFY(near(at(s->doc(), 20, 171), top) && near(at(s->doc(), 20, 188), low));
        const img::Document& contents = *s->doc().activeLayer()->smart->contents;
        const std::vector<uint8_t> bytes = img::encodeDocument(contents);
        img::Document back;
        std::string error;
        QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), back, error));
        QVERIFY(back.layer(back.layerCount() - 1).fromArtboard);
        for (const int y : {1, back.height() - 2}) QVERIFY(near(at(back, 15, y), at(contents, 15, y)));
    }

    // Verrouiller les pixels ôte le verrou de la transparence, qui ne se pose pas tant qu'ils le sont (#4892)
    void pixelLockReplacesTransparencyLock()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(40, 40, false)->session();
        s->addLayer();
        const auto locks = [&] { return int(s->doc().activeLayer()->locks); };
        s->setSelectedLocks(img::LockTransparency, img::LockTransparency);
        QCOMPARE(locks(), int(img::LockTransparency));
        s->setSelectedLocks(img::LockPixels, img::LockPixels);
        QCOMPARE(locks(), int(img::LockPixels));
        const int steps = s->history().index();
        auto* panel = w.findChild<LayersPanel*>();
        QToolButton* button = nullptr;
        for (auto* b : panel->findChildren<QToolButton*>())
            if (b->toolTip() == QStringLiteral("Verrouiller les pixels transparents")) button = b;
        QVERIFY(button);
        QTRY_VERIFY(button->isEnabled());
        button->click();
        QVERIFY(!button->isChecked());
        QCOMPARE(locks(), int(img::LockPixels));
        QCOMPARE(s->history().index(), steps);
        s->setSelectedLocks(img::LockPixels | img::LockTransparency | img::LockPosition, img::LockPixels | img::LockTransparency | img::LockPosition);
        QCOMPARE(locks(), int(img::LockPixels | img::LockPosition));
        s->setSelectedLocks(img::LockPixels, 0);
        s->setSelectedLocks(img::LockTransparency, img::LockTransparency);
        QCOMPARE(locks(), int(img::LockTransparency | img::LockPosition));
    }

    // Un clic sur l'aperçu du recadrage valide le cadre et choisit le calque qui a pris la place de la ligne (#21144)
    void pressPastCropPreview()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int middle = b.box(10, 10, 200, 200), top = b.box(30, 30, 200, 200);
        b.w.setTool(Tool::Crop);
        b.w.tools().crop.classic = false;
        b.w.tools().cropDelete = true;
        const QPoint from = b.c->fromDoc({999, 799}).toPoint(), to = b.c->fromDoc({700, 600}).toPoint();
        QTest::mousePress(b.c, Qt::LeftButton, {}, from);
        QTest::mouseMove(b.c, (from + to) / 2);
        QTest::mouseMove(b.c, to);
        QTest::mouseRelease(b.c, Qt::LeftButton, {}, to);
        QVERIFY(b.c->cropPending());
        auto* rows = b.w.findChild<QListWidget*>(QStringLiteral("cropPreviewRows"));
        QTRY_VERIFY(rows->isVisible() && rows->count() == 2);
        QTest::qWait(20);
        QCOMPARE(b.s->doc().active(), top);
        const QRect r = rows->visualItemRect(rows->item(1));
        const QPoint second(r.left() + 110, r.center().y());
        QTest::mouseClick(rows->viewport(), Qt::LeftButton, {}, second);
        QVERIFY(!b.c->cropPending() && b.s->doc().width() < 1000);
        QTRY_COMPARE(b.s->doc().active(), middle);
        QVERIFY(rows->isHidden());
        QVERIFY(b.s->doc().layer(middle).visible);
    }

    // Opacité et Fond : rien ne change pendant la saisie ; Tab et Maj + Tab gardent la valeur et passent de l'un à l'autre (#19889, #19890)
    void opacityAndFillTab()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(60, 60, false)->session();
        s->addLayer();
        auto* panel = w.findChild<LayersPanel*>();
        auto* opacity = panel->findChild<QSpinBox*>(QStringLiteral("panelOpacity"));
        auto* fill = panel->findChild<QSpinBox*>(QStringLiteral("fill"));
        QTRY_VERIFY(opacity->isEnabled() && fill->isEnabled());
        const auto l = [&]() -> const img::Layer& { return *s->doc().activeLayer(); };
        const int steps = s->history().index();
        opacity->setFocus();
        QTRY_VERIFY(opacity->hasFocus());
        opacity->selectAll();
        QTest::keyClicks(opacity, QStringLiteral("50"));
        QTest::qWait(450);
        QCOMPARE(int(l().opacity), 255);
        QCOMPARE(s->history().index(), steps);
        QTest::keyClick(opacity, Qt::Key_Tab);
        QCOMPARE(int(l().opacity), 127);
        QCOMPARE(s->history().index(), steps + 1);
        QTRY_VERIFY(fill->hasFocus());
        QTest::keyClicks(fill, QStringLiteral("40")); // la valeur entière était choisie
        QTest::keyClick(fill, Qt::Key_Tab);
        QCOMPARE(int(l().fillOpacity), 102);
        QCOMPARE(s->history().index(), steps + 2);
        QTRY_VERIFY(opacity->hasFocus());
        QTest::keyClick(opacity, Qt::Key_Backtab, Qt::ShiftModifier);
        QTRY_VERIFY(fill->hasFocus());
        QTest::qWait(450);
        QCOMPARE(s->history().index(), steps + 2); // rien de changé : pas d'état
        QVERIFY(panel->isVisible());
    }

    // Le nom du plan de travail du calque actif est en gras, avec tous les outils (#25454)
    void activeBoardNameIsBold()
    {
        MainWindow w;
        show(w);
        CanvasWidget* c = w.newDocument(400, 200, false);
        Session* s = c->session();
        s->editLayers([](img::Document& d) {
            img::Layer in[2], board[2];
            for (int k = 0; k < 2; ++k) {
                in[k].depth = 1;
                board[k].name = "Page";
                board[k].group = true;
                board[k].artboard = img::Artboard{{k * 200, 40, 150, 100}, img::Artboard::Background::White};
            }
            d.restore({in[0], board[0], in[1], board[1]}, 0);
            return true;
        }, QStringLiteral("Test"));
        w.setTool(Tool::Brush);
        c->zoomTo(1., QRectF(c->rect()).center());
        const auto ink = [&](int k) { // ce que le nom couvre au-dessus de son plan
            QTest::qWait(20);
            const QPoint corner = c->fromDoc({k * 200., 40.}).toPoint();
            const QImage seen = c->grab(QRect(corner - QPoint(2, 18), QSize(60, 16))).toImage();
            const QColor ground = seen.pixelColor(seen.width() - 1, 0);
            int sum = 0;
            for (int y = 0; y < seen.height(); ++y)
                for (int x = 0; x < seen.width(); ++x) sum += std::abs(seen.pixelColor(x, y).red() - ground.red());
            return sum;
        };
        const int left = ink(0), right = ink(1);
        QVERIFY2(right > 0 && left > right * 1.1, qPrintable(QStringLiteral("%1 %2").arg(left).arg(right)));
        s->setActiveLayer(2);
        const int otherLeft = ink(0), otherRight = ink(1);
        QVERIFY(otherRight > otherLeft * 1.1);
    }

    // Dupliquer le calque vers un nouveau document sans nom : « Sans titre N » (#14608)
    void duplicatedDocumentIsUntitled()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(40, 40, true)->session();
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* to = dlg->findChild<QComboBox*>(QStringLiteral("duplicateLayerDocument"));
            to->setCurrentIndex(to->count() - 1);
            dlg->findChild<QLineEdit*>(QStringLiteral("duplicateLayerDocumentName"))->clear();
            dlg->accept();
        });
        w.command(QStringLiteral("layer.duplicate"))->trigger();
        Session* fresh = w.currentSession();
        QVERIFY(fresh != s);
        QVERIFY2(QRegularExpression(QStringLiteral("^Sans titre \\d+$")).match(fresh->title()).hasMatch(), qPrintable(fresh->title()));
        QVERIFY(fresh->title() != s->title());
    }

    // Rechercher les calques, quand il change le filtre, désélectionne les calques que le nom déjà tapé cache (#13157)
    void findLayersDeselectsHidden()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(40, 40, true)->session();
        s->addLayer();
        s->renameLayer(1, QStringLiteral("Ciel"));
        s->addLayer();
        s->renameLayer(2, QStringLiteral("Mer"));
        auto* panel = w.findChild<LayersPanel*>();
        panel->nameFilter()->setText(QStringLiteral("ciel"));
        QCOMPARE(panel->filter(), LayersPanel::Filter::Kind);
        s->setLayerSelection({1, 2}, 2);
        w.command(QStringLiteral("select.findLayers"))->trigger();
        QCOMPARE(panel->filter(), LayersPanel::Filter::Name);
        QCOMPARE(s->doc().selectedLayers(), std::vector<int>{1});
        QCOMPARE(s->doc().active(), 1);
    }
};

static const UiTestsIn<UiTest425Calques> registered;
#include "test_425_calques.moc"

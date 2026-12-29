#include "common.h"

#include "../../src/core/channels.h"
#include "../../src/core/effects.h"
#include "../../src/core/smartobject.h"
#include "../../src/ui/layerstyledialog.h"

// Effet gardé dans l'aperçu d'une transformation, alertes de la boîte Style de calque, appui au loin, Copier le SVG, sauts dans
// l'historique entre deux modes de couleur : lot 429
class UiTest429Calques : public UiTests {
    Q_OBJECT

    // Un objet dynamique de 40 × 30 dont le filtre non pris en charge a laissé du vert dans les pixels
    static int keptObject(MoveBench& b, int x, int y)
    {
        const int i = b.box(x, y, 40, 30);
        b.w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        b.s->editLayers([&](img::Document& doc) {
            img::Layer& l = doc.layer(i);
            auto sm = std::make_shared<img::SmartObject>(*l.smart);
            img::SmartFilter f;
            f.command = "psd.unsupportedFilter";
            f.name = "Brut";
            sm->filters = {f};
            l.smart = std::move(sm);
            l.pixels.fillRect(img::contentBounds(l).translated(-l.x, -l.y), {0, 255, 0, 255});
            return true;
        }, QStringLiteral("Test"));
        return i;
    }
    static QColor seen(MoveBench& b, QPointF at)
    {
        const QImage shot = b.c->grab().toImage();
        return shot.pixelColor((b.c->fromDoc(at) * shot.devicePixelRatio()).toPoint());
    }
    static bool green(const QColor& c) { return c.green() > 200 && c.red() < 60 && c.blue() < 60; }

    // La boîte Style de calque, montrée ; un champ rempli au clavier puis quitté par la touche
    static void typeIn(QDoubleSpinBox* f, const QString& text, Qt::Key leave = Qt::Key_Tab)
    {
        f->window()->activateWindow(); // l'alerte d'avant l'avait pris
        QVERIFY(QTest::qWaitForWindowActive(f->window()));
        f->setFocus();
        f->selectAll();
        if (text.isEmpty()) QTest::keyClick(f, Qt::Key_Delete);
        QTest::keyClicks(f, text);
        QTest::keyClick(f, leave);
        QCoreApplication::processEvents();
    }
    // Le texte de l'alerte ouverte, que OK referme ; vide sans alerte
    static QString alert(LayerStyleDialog& dlg)
    {
        auto* box = dlg.findChild<QMessageBox*>(QStringLiteral("rangeAlert"));
        if (!box || !box->isVisible()) return {};
        const QString text = box->windowTitle() + QLatin1Char('|') + box->text();
        QTest::keyClick(box, Qt::Key_Return);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        return text;
    }
    static QString closest(int low, int high)
    {
        return QStringLiteral("Style de calque|Un entier compris entre %1 et %2 est requis. La valeur la plus proche a été insérée.").arg(low).arg(high);
    }

private slots:
    // L'aperçu de la transformation manuelle montre l'effet gardé, pas l'objet sans filtre (#15448)
    void transformPreviewKeepsTheEffect429()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int one = keptObject(b, 100, 100);
        b.s->setActiveLayer(one);
        QVERIFY(b.c->beginTransform());
        b.w.tools().transform.scaleX = 2;
        b.c->update();
        QVERIFY2(green(seen(b, {120, 115})), qPrintable(seen(b, {120, 115}).name()));
        QVERIFY2(green(seen(b, {88, 115})), qPrintable(seen(b, {88, 115}).name())); // l'aperçu lui-même, hors des pixels de départ
        b.c->cancelTransform();
        // Deux objets dans la même boîte
        const int two = keptObject(b, 300, 100);
        b.s->setLayerSelection({one, two}, two);
        QVERIFY(b.c->beginTransform());
        b.w.tools().transform.scaleY = 3; // autour de 115 : de 70 à 160
        b.c->update();
        for (const QPointF at : {QPointF(120, 80), QPointF(320, 80)}) QVERIFY2(green(seen(b, at)), qPrintable(seen(b, at).name()));
        b.c->cancelTransform();
    }

    // Biseau : un nombre hors plage donne le plus proche, l'alerte au nom de la boîte le dit et OK rend le curseur au champ (#14842)
    void bevelRangeAlerts429()
    {
        LayerStyleDialog::State start;
        start.style.items = {img::defaultEffect(img::FxKind::BevelEmboss)};
        LayerStyleDialog dlg(nullptr, start, img::FxKind::BevelEmboss, {});
        dlg.show();
        QVERIFY(QTest::qWaitForWindowActive(&dlg));
        struct Case { const char* name; const char* typed; int low, high, kept; };
        for (const Case& c : {Case{"bevelDepth", "5000", 1, 1000, 1000}, Case{"bevelDepth", "0", 1, 1000, 1}, Case{"bevelSize", "300", 0, 250, 250},
                              Case{"bevelSize", "-3", 0, 250, 0}, Case{"bevelSoften", "20", 0, 16, 16}, Case{"effectAngle", "200", -180, 180, 180},
                              Case{"effectAngle", "-200", -180, 180, -180}, Case{"bevelAltitude", "95", 0, 90, 90}, Case{"bevelAltitude", "-5", 0, 90, 0},
                              Case{"bevelHighlight", "150", 0, 100, 100}, Case{"bevelShadow", "-10", 0, 100, 0}}) {
            QDoubleSpinBox* f = nullptr;
            for (auto* x : dlg.findChildren<QDoubleSpinBox*>(QLatin1String(c.name)))
                if (x->isVisible()) f = x;
            QVERIFY2(f, c.name);
            typeIn(f, QLatin1String(c.typed));
            QCOMPARE(f->value(), double(c.kept));
            QCOMPARE(alert(dlg), closest(c.low, c.high));
            QVERIFY(dlg.isVisible());
            QCOMPARE(dlg.focusWidget(), f);
            QCOMPARE(f->value(), double(c.kept));
        }
        QCOMPARE(dlg.state().style.items[0].depth, 0.01f);
        QCOMPARE(dlg.state().style.items[0].size, 0.f);
        // Dans la plage : rien à dire
        auto* depth = dlg.findChild<QDoubleSpinBox*>(QStringLiteral("bevelDepth"));
        typeIn(depth, QStringLiteral("42"));
        QCOMPARE(alert(dlg), QString());
        QCOMPARE(dlg.state().style.items[0].depth, 0.42f);
        // Entrée attend l'alerte ; dans la plage, elle valide la boîte
        typeIn(depth, QStringLiteral("5000"), Qt::Key_Return);
        QVERIFY(dlg.isVisible());
        QCOMPARE(alert(dlg), closest(1, 1000));
        typeIn(depth, QStringLiteral("60"), Qt::Key_Return);
        QVERIFY(!dlg.isVisible());
        QCOMPARE(dlg.result(), int(QDialog::Accepted));
    }

    // Options de fusion : l'opacité hors plage et l'opacité vidée ont chacune leur alerte ; l'opacité du fond se borne en silence (#14854)
    void blendingOpacityAlerts429()
    {
        LayerStyleDialog::State start;
        start.opacity = 60;
        LayerStyleDialog dlg(nullptr, start, std::nullopt, {});
        dlg.show();
        QVERIFY(QTest::qWaitForWindowActive(&dlg));
        auto* opacity = dlg.findChild<QDoubleSpinBox*>(QStringLiteral("styleOpacity"));
        auto* fill = dlg.findChild<QDoubleSpinBox*>(QStringLiteral("styleFill"));
        QVERIFY(opacity && fill);
        typeIn(opacity, QStringLiteral("150"));
        QCOMPARE(dlg.state().opacity, 100);
        QCOMPARE(alert(dlg), closest(0, 100));
        typeIn(opacity, QStringLiteral("-5"));
        QCOMPARE(dlg.state().opacity, 0);
        QCOMPARE(alert(dlg), closest(0, 100));
        typeIn(opacity, QStringLiteral("60"));
        QCOMPARE(alert(dlg), QString());
        typeIn(opacity, QString());
        QCOMPARE(dlg.state().opacity, 60);
        QCOMPARE(alert(dlg), QStringLiteral("Style de calque|Saisie numérique incorrecte. Un entier compris entre 0 et 100 est requis. La dernière valeur valide a été rétablie."));
        QCOMPARE(opacity->value(), 60.0);
        QVERIFY(dlg.isVisible());
        typeIn(opacity, QStringLiteral("abc"));
        QCOMPARE(dlg.state().opacity, 60);
        typeIn(opacity, QStringLiteral("33") + QLocale().decimalPoint() + QStringLiteral("6")); // arrondi au pourcentage
        QCOMPARE(dlg.state().opacity, 34);
        QCOMPARE(alert(dlg), QString());
        typeIn(fill, QStringLiteral("150"));
        QCOMPARE(dlg.state().fill, 100);
        QCOMPARE(alert(dlg), QString());
    }

    // L'appui au loin qui valide la transformation ne sert qu'à cela : les poignées de l'outil Déplacement n'en rouvrent pas une (#23555)
    void farPressOnlyCommits429()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int other = b.box(560, 220, 60, 60), box = b.box(150, 150, 60, 60);
        b.w.tools().move.transformControls = true;
        QVERIFY(b.c->beginTransform());
        b.w.tools().transform.scaleY = 2;
        const int steps = b.s->history().count();
        b.drag({570, 230}, {-10, 85});
        QVERIFY(!b.c->isTransforming());
        QCOMPARE(b.s->history().count(), steps + 1);
        const auto& d = b.s->doc();
        QCOMPARE(d.selectedLayers(), std::vector<int>{box});
        const img::Rect there = img::contentBounds(d.layer(other)), here = img::contentBounds(d.layer(box));
        QVERIFY(there.x == 560 && there.y == 220 && here.x == 150 && here.w == 60 && here.h == 120);
        // Le bouton relâché, une poignée ouvre de nouveau la transformation
        b.send(QEvent::MouseButtonPress, {210, 240});
        b.send(QEvent::MouseMove, {235, 265});
        QVERIFY(b.c->isTransforming());
        b.send(QEvent::MouseButtonRelease, {235, 265});
        b.c->cancelTransform();
    }

    // Des effets déposés sur un calque entièrement verrouillé : refusés, et les pixels qui flottent restent levés (#26024)
    void lockedTargetKeepsTheFloat429()
    {
        MoveBench b;
        QVERIFY(b.open());
        const int box = b.box(150, 150, 60, 60), top = b.box(300, 150, 60, 60);
        b.s->editLayers([&](img::Document& d) {
            d.layer(top).style = std::make_shared<const img::LayerStyle>(img::LayerStyle{true, {img::defaultEffect(img::FxKind::Stroke)}});
            d.layer(box).locks = img::LockAll;
            return true;
        }, QStringLiteral("Verrou"));
        b.s->setActiveLayer(top);
        b.s->doc().setSelection(img::Mask::rect(1000, 800, {310, 160, 20, 20}));
        b.drag({320, 170}, {0, 40});
        QVERIFY(b.s->hasFloatingPixels());
        const int steps = b.s->history().count();
        QVERIFY(!b.s->transferEffects(top, 0, box, true));
        QVERIFY(!b.s->doc().layer(box).style);
        QVERIFY(b.s->hasFloatingPixels());
        QCOMPARE(b.s->history().count(), steps);
    }

    // Copier le SVG : grisé pendant une transformation ; un contour à 0 % disparaît, un texte de paragraphe part du bord de ses
    // pixels et non de son ombre, un groupe porte sa propre ombre (#18300)
    void copySvgRules429()
    {
        MoveBench b;
        QVERIFY(b.open());
        QAction* copy = b.w.command(QStringLiteral("layer.copySvg"));
        const auto svg = [&] {
            QGuiApplication::clipboard()->clear();
            copy->trigger();
            return QGuiApplication::clipboard()->text();
        };
        const int shape = b.rectangle(100, 100, 80, 40, 4);
        b.s->setActiveLayer(shape);
        QTRY_VERIFY(copy->isEnabled());
        QVERIFY(svg().contains(QStringLiteral("stroke-width")));
        b.s->doc().layer(shape).stroke->opacity = 0.5f;
        QVERIFY(svg().contains(QStringLiteral("stroke-opacity=\"0.502\"")));
        b.s->doc().layer(shape).stroke->opacity = 0;
        QVERIFY(!svg().contains(QStringLiteral("stroke")));
        QVERIFY(b.c->beginTransform());
        QTRY_VERIFY(!copy->isEnabled());
        b.c->cancelTransform();
        QTRY_VERIFY(copy->isEnabled());
        // Une ombre lancée vers la gauche
        img::Effect shadow = img::defaultEffect(img::FxKind::DropShadow);
        shadow.globalLight = false;
        shadow.angle = 0;
        shadow.distance = 40;
        shadow.size = 0;
        const auto style = std::make_shared<const img::LayerStyle>(img::LayerStyle{true, {shadow}});
        img::TextContent t;
        t.text = "un deux trois quatre cinq six sept huit neuf dix";
        t.size = 24;
        t.m = {1, 0, 0, 1, 300, 300};
        t.box = true;
        t.boxW = 160;
        t.boxH = 200;
        const int text = b.s->newTextLayer(t);
        QVERIFY(text >= 0);
        const auto lineX = [&] { return svg().section(QStringLiteral("<tspan x=\""), 1).section(QStringLiteral("px"), 0, 0).toDouble(); };
        QVERIFY(svg().contains(QStringLiteral("dy=\"1.2em\"")));
        QCOMPARE(lineX(), 0.0);
        b.s->doc().layer(text).style = style;
        QVERIFY2(std::abs(lineX() - 40) <= 1, qPrintable(svg()));
        // Dans un groupe, le texte garde son bord ; l'ombre du groupe entoure ses enfants
        b.s->doc().layer(text).style.reset();
        const int far = b.box(200, 320, 20, 20);
        b.s->setLayerSelection({text, far}, far);
        QVERIFY(b.s->groupSelected(QStringLiteral("Groupe")));
        const img::Rect ink = img::contentBounds(b.s->doc().layer(text));
        QCOMPARE(lineX(), double(ink.x - 200));
        QVERIFY(!svg().contains(QStringLiteral("<g")));
        b.s->doc().layer(b.s->doc().active()).style = style;
        QCOMPARE(svg().count(QStringLiteral("<g filter=")), 1);
        QVERIFY(svg().indexOf(QStringLiteral("<g filter=")) < svg().indexOf(QStringLiteral("<text")));
    }

    // Un saut dans l'historique entre deux modes de couleur, et en Multicouche : la composite, ou toutes les encres (#28048)
    void historyJumpBetweenModes429()
    {
        struct Bench {
            MainWindow w;
            Session* s = nullptr;
            explicit Bench() { s = w.newDocument(60, 40, true)->session(); }
            ~Bench() { s->setUnsaved(false); }
            void run(const char* id) { w.command(QLatin1String(id))->trigger(); }
            void multi() { run("image.mode.multichannel"); }
            void jump(int by) { s->jumpTo(s->history().index() + by); }
            // La cible (C : la composite, E : toutes les encres, sinon le rang), les couleurs montrées, les yeux des couches
            QString view() const
            {
                QString out = s->allInks() ? QStringLiteral("E") : s->alphaTarget() >= 0 ? QString::number(s->alphaTarget()) : s->allColorsTargeted() ? QStringLiteral("C") : QStringLiteral("?");
                out += QLatin1Char(' ') + QString::number(img::hasComposite(s->doc()) ? img::colorsShown(s->doc()) : 0) + QLatin1Char(' ');
                for (const auto& c : s->doc().channels) out += c.visible ? QLatin1Char('1') : QLatin1Char('0');
                return out;
            }
            void pick(int k) { s->selectChannel(img::alphaBase(s->doc()) + k, false); }
        };
        {
            Bench b;
            b.multi();
            b.s->selectAll();
            b.jump(-2);
            QCOMPARE(b.view(), QStringLiteral("C 3 "));
            b.jump(2);
            QCOMPARE(b.view(), QStringLiteral("E 0 111"));
        }
        {
            // Une couche alpha reste la cible ; montrée seule, elle le reste
            Bench b;
            QVERIFY(b.s->newChannel(QStringLiteral("A")));
            b.multi();
            b.s->selectAll();
            b.pick(3);
            QCOMPARE(b.view(), QStringLiteral("3 0 0001"));
            b.jump(-2);
            QCOMPARE(b.view(), QStringLiteral("0 0 1"));
            b.jump(2);
            QCOMPARE(b.view(), QStringLiteral("3 0 0001"));
        }
        {
            Bench b;
            b.multi();
            b.s->setChannelVisible(img::alphaBase(b.s->doc()), false);
            b.s->selectAll();
            b.jump(-1);
            QCOMPARE(b.view(), QStringLiteral("E 0 011")); // l'œil fermé le reste
        }
        {
            Bench b;
            b.multi();
            QVERIFY(b.s->deleteChannel(0));
            b.jump(-1);
            QCOMPARE(b.view(), QStringLiteral("E 0 111"));
            QVERIFY(b.s->newChannel(QStringLiteral("A")));
            b.jump(-1);
            QCOMPARE(b.view(), QStringLiteral("E 0 111")); // la couche ciblée n'est pas dans l'état atteint
            b.pick(2);
            b.s->toggleQuickMask();
            b.jump(-1);
            QCOMPARE(b.view(), QStringLiteral("E 0 111"));
        }
        {
            // L'état atteint n'a plus qu'une encre, et ce n'était pas la cible
            Bench b;
            b.multi();
            QVERIFY(b.s->deleteChannel(0) && b.s->deleteChannel(0));
            b.jump(-2);
            b.pick(0);
            b.jump(2);
            QCOMPARE(b.view(), QStringLiteral("0 0 1"));
        }
        {
            // Une autre couleur a d'autres couches ; la couche alpha seule le reste (#29067)
            Bench b;
            QVERIFY(b.s->newChannel(QStringLiteral("A")));
            b.s->selectChannel(-1, false);
            b.run("image.mode.cmyk");
            QCOMPARE(b.s->doc().color.format.mode, img::ColorMode::Cmyk);
            b.s->selectChannel(0, false);
            b.jump(-1);
            QCOMPARE(b.view(), QStringLiteral("C 3 0"));
            b.jump(1);
            QCOMPARE(b.view(), QStringLiteral("C 4 0"));
            b.pick(0);
            QCOMPARE(b.view(), QStringLiteral("0 0 1"));
            b.jump(-1);
            QCOMPARE(b.view(), QStringLiteral("0 0 1"));
        }
    }
};

static const UiTestsIn<UiTest429Calques> registered;
#include "test_429_calques.moc"

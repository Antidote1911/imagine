#include "common.h"

#include "../../src/ui/actionrecorder.h"
#include "../../src/ui/actionspanel.h"
#include "../../src/ui/adjustdialogs.h"
#include "../../src/ui/clipsvg.h"
#include "../../src/ui/imagepick.h"
#include "../../src/ui/propertiespanel.h"

// Réinitialiser d'un calque Courbes ou Mélangeur de couches hors du RVB, lot 471
class UiTest471Calques : public UiTests {
    Q_OBJECT

    static constexpr const char* kSquare = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"20\">"
                                           "<rect x=\"4\" y=\"2\" width=\"20\" height=\"10\" fill=\"#ff0000\" stroke=\"#0000ff\" stroke-width=\"2\" stroke-linejoin=\"round\"/></svg>";
    static void put(const QByteArray& svg, const QImage& image = {})
    {
        auto* data = new QMimeData;
        data->setData(QStringLiteral("image/svg+xml"), svg);
        if (!image.isNull()) data->setImageData(image);
        QApplication::clipboard()->setMimeData(data);
    }
    // La boîte Coller : le choix, puis OK. Rend la raison d'un refus, la boîte étant alors annulée ; « - » : pas de boîte
    static QString pasteAs(MainWindow& w, const char* choice, const std::function<void()>& before = {})
    {
        QString said = QStringLiteral("-");
        QTimer timer;
        timer.callOnTimeout(&w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg || dlg->objectName() != QLatin1String("pasteVectorDialog")) return;
            timer.stop();
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            dlg->findChild<QRadioButton*>(QLatin1String(choice))->click();
            if (before) before();
            dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            const auto* why = dlg->findChild<QLabel*>(QStringLiteral("pasteVectorRefusal"));
            said = dlg->isVisible() && why->isVisible() ? why->text() : QString();
        });
        timer.start(10);
        w.command(QStringLiteral("edit.paste"))->trigger();
        return said;
    }
    static int remembered() { return QSettings().value(QStringLiteral("pasteVector/form"), -1).toInt(); }

private slots:
    void init() { QSettings().remove(QStringLiteral("pasteVector")); }
    void cleanup()
    {
        QSettings().remove(QStringLiteral("pasteVector"));
        QApplication::clipboard()->clear();
    }

    // Un dessin copié dans une autre application (PhotoCraft #11158) : en objet dynamique, le choix proposé d'abord
    void vectorAsSmart()
    {
        MainWindow w;
        Session* s = w.newDocument(100, 80, true)->session();
        s->selectMask(img::Mask::rect(100, 80, {40, 30, 40, 20}), QStringLiteral("Rectangle"));
        put(kSquare);
        const int before = s->history().count();
        QCOMPARE(pasteAs(w, "pasteAsSmart"), QString());
        QCOMPARE(s->history().count(), before + 1);
        QCOMPARE(s->doc().layerCount(), 2);
        const img::Layer& l = *s->doc().activeLayer();
        QVERIFY(l.smart && l.smart->contents && !s->doc().hasSelection());
        QCOMPARE(QSize(l.smart->contents->width(), l.smart->contents->height()), QSize(40, 20));
        QCOMPARE(QString::fromStdString(l.name), QStringLiteral("Objet dynamique vectoriel"));
        const QImage shown = s->render();
        QCOMPARE(shown.pixelColor(54, 37), QColor(255, 0, 0)); // le dessin au centre de la sélection
        QCOMPARE(shown.pixelColor(70, 37), QColor(255, 255, 255));
        QCOMPARE(remembered(), int(img::atn::Op::PasteSmart));
        s->setUnsaved(false);
    }

    void vectorAsPixels()
    {
        MainWindow w;
        Session* s = w.newDocument(100, 80, true)->session();
        s->selectMask(img::Mask::rect(100, 80, {40, 30, 40, 20}), QStringLiteral("Rectangle"));
        put(kSquare);
        const int before = s->history().count();
        QCOMPARE(pasteAs(w, "pasteAsPixels"), QString());
        QCOMPARE(s->history().count(), before + 1);
        const img::Layer& l = *s->doc().activeLayer();
        QVERIFY(l.hasPixels() && !l.smart && !l.shape);
        QCOMPARE(toQRect(img::contentBounds(l)), QRect(43, 31, 22, 12));
        QCOMPARE(s->render().pixelColor(54, 37), QColor(255, 0, 0));
        QCOMPARE(remembered(), int(img::atn::Op::PastePixels));
        s->setUnsaved(false);
    }

    void vectorAsPath()
    {
        MainWindow w;
        Session* s = w.newDocument(100, 80, true)->session();
        s->selectMask(img::Mask::rect(100, 80, {40, 30, 40, 20}), QStringLiteral("Rectangle"));
        for (int n = 1; n <= 2; ++n) {
            put(kSquare);
            const int before = s->history().count();
            QCOMPARE(pasteAs(w, "pasteAsPath"), QString());
            QCOMPARE(s->history().count(), before + 1);
            QCOMPARE(s->doc().layerCount(), 1);
            QCOMPARE(s->doc().paths.size(), size_t(n));
            QCOMPARE(s->doc().activePath, n - 1);
            const img::NamedPath& p = s->doc().paths.back();
            QCOMPARE(QString::fromStdString(p.name), QStringLiteral("Tracé collé %1").arg(n));
            QVERIFY(!p.work && p.path.subpaths.size() == 1 && p.path.subpaths[0].closed);
            QCOMPARE(p.path.subpaths[0].knots.size(), size_t(4));
            QVERIFY(p.path.curveBounds() == (std::array<double, 4>{44, 32, 64, 42}));
        }
        QCOMPARE(remembered(), int(img::atn::Op::PastePath));
        s->setUnsaved(false);
    }

    void vectorAsShape()
    {
        MainWindow w;
        Session* s = w.newDocument(100, 80, true)->session();
        s->selectMask(img::Mask::rect(100, 80, {40, 30, 40, 20}), QStringLiteral("Rectangle"));
        put(kSquare);
        const int before = s->history().count();
        QCOMPARE(pasteAs(w, "pasteAsShape"), QString());
        QCOMPARE(s->history().count(), before + 1);
        const img::Layer& l = *s->doc().activeLayer();
        QVERIFY(l.shape && l.fill && l.vmask && l.stroke);
        QVERIFY(l.vmask->path.curveBounds() == (std::array<double, 4>{44, 32, 64, 42}));
        QCOMPARE(l.stroke->width, 2.f);
        QVERIFY(l.stroke->join == img::LineJoin::Round && l.stroke->align == img::StrokeAlign::Center);
        const QImage shown = s->render();
        QCOMPARE(shown.pixelColor(54, 37), QColor(255, 0, 0));
        QCOMPARE(shown.pixelColor(54, 32), QColor(0, 0, 255));
        QCOMPARE(remembered(), int(img::atn::Op::PasteShape));

        // Un dégradé, une transformation et des opacités restent réglables
        put("<svg xmlns='http://www.w3.org/2000/svg' width='40' height='20'><defs><linearGradient id='g'><stop offset='0' stop-color='#ff0000'/>"
            "<stop offset='1' stop-color='#0000ff'/></linearGradient></defs><g transform='translate(4 2) scale(2)'><rect width='10' height='5' fill='url(#g)' fill-opacity='.5'/></g></svg>");
        s->selectMask(img::Mask::rect(100, 80, {40, 30, 40, 20}), QStringLiteral("Rectangle"));
        QCOMPARE(pasteAs(w, "pasteAsShape"), QString());
        const img::Layer& g = *s->doc().activeLayer();
        QVERIFY(g.shape && !g.stroke && g.fill->kind == img::FillContent::Kind::Gradient);
        QCOMPARE(int(g.fillOpacity), 128);
        QVERIFY(g.vmask->path.curveBounds() == (std::array<double, 4>{44, 32, 64, 42}));
        s->doc().layer(1).visible = false;
        const QColor left = s->render().pixelColor(46, 37), right = s->render().pixelColor(62, 37); // à moitié, sur du blanc
        QVERIFY2(left.red() > 235 && left.blue() < 160 && right.blue() > 235 && right.red() < 160, qPrintable(left.name() + right.name()));
        s->setUnsaved(false);
    }

    // Un choix refusé : la raison dans la boîte, qui reste ouverte, rien de collé et rien de retenu
    void vectorRefused()
    {
        MainWindow w;
        Session* s = w.newDocument(100, 80, true)->session();
        const int before = s->history().count();
        const QByteArray head = "<svg xmlns='http://www.w3.org/2000/svg' width='40' height='20'>";
        const QByteArray two = head + "<rect width='9' height='9'/><rect x='20' width='9' height='9'/></svg>";
        const QByteArray masked = head + "<clipPath id='c'><rect width='5' height='5'/></clipPath><rect width='9' height='9' clip-path='url(#c)'/></svg>";
        const QByteArray rules = head + "<path d='M0 0H9V9H0z' fill-rule='evenodd'/><path d='M20 0H29V9H20z'/></svg>";
        for (const auto& [svg, choice, why] : {std::tuple{two, "pasteAsShape", "une seule forme"}, std::tuple{masked, "pasteAsShape", "masques"}, std::tuple{masked, "pasteAsPath", "masques"},
                                               std::tuple{rules, "pasteAsPath", "selon la même règle"}}) {
            put(svg);
            const QString said = pasteAs(w, choice);
            QVERIFY2(said.contains(QLatin1String(why)) || said.contains(QString::fromUtf8(why)), qPrintable(said));
        }
        // Le presse-papiers change pendant que la boîte est ouverte
        put(kSquare);
        const QString said = pasteAs(w, "pasteAsSmart", [&] { put(two); });
        QVERIFY2(said.contains(QStringLiteral("a changé")), qPrintable(said));
        QCOMPARE(s->history().count(), before);
        QCOMPARE(s->doc().layerCount(), 1);
        QVERIFY(s->doc().paths.empty());
        QCOMPARE(remembered(), -1);
        s->setUnsaved(false);
    }

    // Dans un masque, le mode Masque ou une couche, l'image se colle comme avant ; et une copie plus récente d'Imagine gagne
    void vectorNotAsked()
    {
        MainWindow w;
        Session* s = w.newDocument(100, 80, false)->session();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 100, 80}, {200, 200, 200, 255});
        const auto plain = [&] {
            const int layers = s->doc().layerCount(), states = s->history().count();
            put(kSquare);
            const QString said = pasteAs(w, "pasteAsSmart");
            return said == QLatin1String("-") && s->doc().layerCount() == layers && s->history().count() == states + 1;
        };
        w.command(QStringLiteral("layer.layerMask.revealAll"))->trigger();
        s->setEditingMask(true);
        QVERIFY(plain());
        s->setEditingMask(false);
        s->toggleQuickMask();
        QVERIFY(plain());
        s->toggleQuickMask();
        s->selectChannel(0, false);
        QVERIFY(plain());
        s->selectChannel(-1, false);

        put(kSquare);
        s->selectMask(img::Mask::rect(100, 80, {10, 10, 7, 7}), QStringLiteral("Rectangle"));
        w.command(QStringLiteral("edit.copy"))->trigger();
        const int layers = s->doc().layerCount();
        QCOMPARE(pasteAs(w, "pasteAsSmart"), QStringLiteral("-"));
        QCOMPARE(s->doc().layerCount(), layers + 1);
        QVERIFY(!s->doc().activeLayer()->smart);
        s->setUnsaved(false);
    }

    // Donnée non fiable : aucune image du disque, même par un SVG mis dans une image ou une feuille de style, et une taille bornée
    void vectorUntrusted()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("secret.png")), css = dir.filePath(QStringLiteral("secret.css"));
        QImage blue(20, 20, QImage::Format_RGB32);
        blue.fill(Qt::blue);
        QVERIFY(blue.save(file));
        {
            QFile f(css);
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write("rect { fill: #0000ff }") > 0);
        }
        const auto image = [](const QByteArray& href) {
            return QByteArray("<svg xmlns='http://www.w3.org/2000/svg' xmlns:xlink='http://www.w3.org/1999/xlink' width='40' height='20'><rect width='20' height='20' fill='#ff0000'/>"
                              "<image x='20' width='20' height='20' xlink:href='") + href + "'/></svg>";
        };
        const auto drawn = [](const QByteArray& svg, bool* lost) {
            QMimeData data;
            data.setData(QStringLiteral("image/svg+xml"), svg);
            const clipsvg::Drawing d = clipsvg::copied(&data);
            *lost = d.lost;
            return clipsvg::pixels(d.svg);
        };
        const QByteArray outside = image(file.toUtf8());
        QByteArray png;
        {
            QBuffer b(&png);
            QVERIFY(blue.save(&b, "PNG"));
        }
        bool lost = false;
        for (const QByteArray& href : {file.toUtf8(), QUrl::fromLocalFile(file).toEncoded(), "data:image/svg+xml;base64," + outside.toBase64()}) {
            const QImage shown = drawn(image(href), &lost);
            QVERIFY(lost && !shown.isNull());
            QCOMPARE(shown.pixelColor(5, 5), QColor(255, 0, 0));
            QCOMPARE(shown.pixelColor(30, 10).alpha(), 0);
        }
        // Son image à elle reste
        QCOMPARE(drawn(image("data:image/png;base64," + png.toBase64()), &lost).pixelColor(30, 10), QColor(0, 0, 255));
        QVERIFY(!lost);
        QCOMPARE(drawn("<?xml-stylesheet type='text/css' href='" + css.toUtf8() + "'?><svg xmlns='http://www.w3.org/2000/svg' width='9' height='9'><rect width='9' height='9' style='fill:#ff0000'/></svg>", &lost)
                     .pixelColor(4, 4), QColor(255, 0, 0));
        QVERIFY(drawn("<svg xmlns='http://www.w3.org/2000/svg' width='40000' height='9'><rect width='9' height='9'/></svg>", &lost).isNull());
        QByteArray bomb = "<svg xmlns='http://www.w3.org/2000/svg' xmlns:xlink='http://www.w3.org/1999/xlink' width='9' height='9'><g id='a0'><rect width='2' height='2'/></g>";
        for (int i = 1; i <= 9; ++i) {
            bomb += "<g id='a" + QByteArray::number(i) + "'>";
            for (int k = 0; k < 10; ++k) bomb += "<use xlink:href='#a" + QByteArray::number(i - 1) + "'/>";
            bomb += "</g>";
        }
        QVERIFY(drawn(bomb + "</svg>", &lost).isNull()); // un milliard de carrés en vingt lignes
        QByteArray heavy(kSquare);
        heavy.insert(heavy.size() - 6, QByteArray(16 * 1024 * 1024, ' '));
        QVERIFY(drawn(heavy, &lost).isNull());
    }

    // L'étape d'action garde le choix, dans le panneau comme dans un .atn, et se rejoue sans boîte
    void vectorPasteStep()
    {
        MainWindow w;
        Session* s = w.newDocument(100, 80, true)->session();
        auto* actions = w.actionsPanel();
        const auto saved = actions->sets();
        const auto restore = qScopeGuard([&] { actions->stop(); actions->setSets(saved); });
        actions->setSets({img::ActionSet{"Essai", {img::Action{.name = "Coller"}}}});
        actions->select({0, 0, -1});
        actions->startRecording();
        put(kSquare);
        for (const char* choice : {"pasteAsSmart", "pasteAsPixels", "pasteAsPath", "pasteAsShape"}) QCOMPARE(pasteAs(w, choice), QString());
        actions->stop();
        const std::vector<img::ActionStep> steps = actions->sets()[0].actions[0].steps;
        QCOMPARE(steps.size(), size_t(4));
        img::atn::Report out, in;
        const auto back = img::atn::read(img::atn::write(actions->sets(), out), in);
        QVERIFY2(out.own.empty(), out.own.empty() ? "" : out.own.front().c_str());
        QVERIFY(back.size() == 1 && back[0].actions[0].steps.size() == 4);
        for (const auto& played : {steps, back[0].actions[0].steps}) {
            const int layers = s->doc().layerCount();
            const size_t paths = s->doc().paths.size();
            for (const img::ActionStep& step : played) QVERIFY2(actions->playSteps({step}), step.command.c_str());
            QVERIFY(!QApplication::activeModalWidget());
            QCOMPARE(s->doc().layerCount(), layers + 3);
            QCOMPARE(s->doc().paths.size(), paths + 1);
            QVERIFY(s->doc().activeLayer()->shape && s->doc().layer(layers).smart && s->doc().layer(layers + 1).hasPixels());
        }
        QApplication::clipboard()->clear();
        QString said; // sans dessin, l'étape s'arrête et dit pourquoi
        expectBox(w, &said);
        actions->playSteps({steps[0]});
        QVERIFY2(said.contains(QStringLiteral("ne contient plus de dessin vectoriel")), qPrintable(said));
        s->setUnsaved(false);
    }

    // Chaque calque de réglage à pipettes, depuis Propriétés : un clic sur l'image change le réglage. Et « Cliquer et faire glisser dans
    // l'image » de Courbes, Teinte/Saturation et Noir et blanc, un état de l'historique par glisser
    void adjustmentsOnImage()
    {
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        Session* s = canvas->session();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 30, 40}, {180, 60, 40, 255});
        s->doc().activeLayer()->pixels.fillRect({30, 0, 30, 40}, {40, 90, 190, 255});
        s->notifyPixels(s->docRect());
        s->commit(QStringLiteral("Remplir"));
        const auto screenAt = [&](int x, int y) {
            const QPointF c = canvas->fromDoc({x + 0.5, y + 0.5});
            return canvas->mapToGlobal(QPoint(int(std::floor(c.x())), int(std::floor(c.y()))));
        };
        const auto add = [&](const char* kind) {
            s->setActiveLayer(s->doc().layerCount() - 1);
            QTimer::singleShot(20, &w, [] { if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept(); });
            w.command(QStringLiteral("layer.newAdjustmentLayer.") + QLatin1String(kind))->trigger();
            QTest::qWait(60);
            return w.propertiesPanel()->adjustmentEditor();
        };
        const auto value = [&] { return *s->doc().activeLayer()->adjustment; };
        const auto encoded = [&] { return img::encodeAdjustment(value()); };
        for (const auto& [kind, buttons] : std::initializer_list<std::pair<const char*, std::vector<const char*>>>{
                 {"levels", {"pickGray", "pickBlack", "pickWhite"}}, {"curves", {"pickGray", "pickBlack", "pickWhite"}},
                 {"vibrance", {"whiteBalance"}}, {"hueSaturation", {"huePick0", "huePick1", "huePick2"}}}) {
            AdjustDialog* editor = add(kind);
            QVERIFY2(editor, kind);
            for (const char* name : buttons) {
                auto* b = editor->findChild<QToolButton*>(QLatin1String(name));
                QVERIFY2(b && b->isEnabled(), name);
                const auto before = encoded();
                b->click();
                QVERIFY2(imagepick::active(), name);
                imagepick::clickAt(screenAt(QLatin1String(name) == QLatin1String("huePick1") || QLatin1String(name) == QLatin1String("pickWhite") ? 45 : 10, 10));
                QTRY_VERIFY2(encoded() != before, name);
                imagepick::stop();
                QVERIFY(!b->isChecked());
            }
            s->removeLayer(); // le suivant prélève les couleurs d'origine
        }

        const auto drag = [&](AdjustDialog* editor, int x, QPoint by, Qt::KeyboardModifiers mods = {}) {
            auto* b = editor->findChild<QToolButton*>(QStringLiteral("adjustOnImage"));
            QVERIFY(b);
            b->click();
            QVERIFY(imagepick::active() && b->isChecked());
            imagepick::clickAt(screenAt(x, 10), mods, by);
            imagepick::stop();
            QVERIFY(!b->isChecked());
            QTest::qWait(700); // la retouche s'inscrit
        };
        // Courbes : un point au ton cliqué, qui suit le pointeur vers le haut
        AdjustDialog* editor = add("curves");
        int states = s->history().count();
        drag(editor, 10, {0, -30});
        QCOMPARE(s->history().count(), states + 1);
        img::CurvePoints curve = value().curveMaster.empty() ? value().curveChannels[0] : value().curveMaster;
        QCOMPARE(curve.size(), size_t(3));
        QCOMPARE(qRound((curve[1].second - curve[1].first) * 255), 30);
        // Teinte/Saturation : la famille de la couleur, sa saturation, et sa teinte avec Ctrl
        s->removeLayer();
        editor = add("hueSaturation");
        states = s->history().count();
        drag(editor, 45, {-40, 3});
        QCOMPARE(value().ranges[4].saturation, -40.f);
        QCOMPARE(value().saturation, 0.f);
        drag(editor, 10, {25, 0}, Qt::ControlModifier);
        QCOMPARE(value().ranges[0].hue, 25.f);
        QCOMPARE(value().ranges[0].saturation, 0.f);
        QCOMPARE(s->history().count(), states + 2);
        // Noir et blanc : le curseur de la couleur
        s->removeLayer();
        editor = add("blackWhite");
        const auto weights = value().bwWeights;
        drag(editor, 45, {35, 0});
        for (int i = 0; i < 6; ++i) QCOMPARE(value().bwWeights[size_t(i)], weights[size_t(i)] + (i == 4 ? 35.f : 0.f));
        s->setUnsaved(false);
    }

    // Le bouton de Propriétés garde les encres du CMJN et les composantes du Lab, et l'image redevient celle du dessous
    // (PhotoCraft #25709)
    void toneSpaceReset()
    {
        using Kind = img::Adjustment::Kind;
        using Space = img::Adjustment::ToneSpace;
        for (const auto& [mode, space] : {std::pair{"image.mode.cmyk", Space::Cmyk}, std::pair{"image.mode.lab", Space::Lab}})
            for (const Kind kind : {Kind::Curves, Kind::ChannelMixer}) {
                MainWindow w;
                w.resize(1300, 900);
                w.show();
                QVERIFY(QTest::qWaitForWindowExposed(&w));
                Session* s = w.newDocument(60, 40, true)->session();
                w.command(QLatin1String(mode))->trigger();
                s->doc().activeLayer()->pixels.fillRect({0, 0, 60, 40}, {200, 60, 160, 255});
                s->notifyPixels(s->docRect());
                const QImage below = s->render();
                const img::Adjustment fresh{.kind = kind, .toneSpace = space};
                img::Adjustment a = fresh;
                a.curveChannels[1] = {{0, 0}, {128, 200}, {255, 255}};
                a.inkMixer[1][0] = a.mixer[1][0] = .5f;
                s->newAdjustmentLayer(a, QStringLiteral("Réglage 1"), QStringLiteral("Réglage"));
                const int layer = s->doc().active(), before = s->history().count();
                QVERIFY(s->render() != below);
                PropertiesPanel* panel = w.propertiesPanel();
                QTRY_VERIFY(panel->adjustmentEditor() && panel->isVisible());
                auto* reset = panel->findChild<QToolButton*>(QStringLiteral("adjustReset"));
                QVERIFY(reset && reset->isEnabled());
                reset->click();
                QCOMPARE(s->history().count(), before + 1);
                QVERIFY(img::encodeAdjustment(*s->doc().layer(layer).adjustment) == img::encodeAdjustment(fresh));
                QCOMPARE(s->render(), below);
                s->undo();
                QCOMPARE(s->doc().layer(layer).adjustment->toneSpace, space);
                s->setUnsaved(false);
            }
    }
};
static const UiTestsIn<UiTest471Calques> registered;

#include "test_471_calques.moc"

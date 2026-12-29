#include "common.h"

#include "core/base64.h"
#include "core/psd/descriptor.h"
#include "mainwindow_p.h"

#include <QScrollBar>

class UiTest413Peinture : public UiTests {
    Q_OBJECT

    // Ouvre la boîte d'une commande et y agit ; acceptée ensuite, sauf si act l'a déjà fermée
    static bool dialog(MainWindow& w, const char* command, const std::function<void(QDialog*)>& act)
    {
        bool seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->accept(); });
            seen = true;
            act(dlg);
        });
        w.command(QLatin1String(command))->trigger();
        return seen;
    }
    static QStringList names(const Session& s)
    {
        QStringList out;
        for (const img::AlphaChannel& c : s.doc().channels) out << QString::fromStdString(c.name);
        return out;
    }
    static QString target(const Session& s)
    {
        const int k = s.alphaTarget();
        return k < 0 ? QString() : QString::fromStdString(s.doc().channels[static_cast<size_t>(k)].name);
    }
    static int row(const Session& s, const char* name) { return img::alphaBase(s.doc()) + int(names(s).indexOf(QLatin1String(name))); }
    static std::unique_ptr<Session> alpha()
    {
        img::Document doc(20, 20);
        doc.addLayer("Image");
        doc.layer(0).pixels.fillRect({0, 0, 20, 20}, {200, 100, 50, 255});
        auto s = std::make_unique<Session>(std::move(doc), QStringLiteral("Image"));
        s->newChannel(QString());
        s->selectChannel(-1, false);
        return s;
    }
    static std::vector<img::ActionSet> oneStep(const char* event, const char* name, const img::psd::Descriptor& d)
    {
        img::psd::Writer w;
        for (int b : {0, 1, 0, 0}) w.u8(uint8_t(b));
        const auto text = [&](std::string_view s) {
            w.u32(uint32_t(s.size()));
            w.bytes({reinterpret_cast<const uint8_t*>(s.data()), s.size()});
        };
        if (std::string_view(event).size() == 4) w.tag("long"), w.tag(event);
        else w.tag("TEXT"), text(event);
        text(name);
        w.i32(-1);
        img::psd::writeDescriptor(w, d);
        img::ActionStep step;
        step.command = img::kActionPhotoshopStep;
        step.photoshop = img::base64Encode(w.out);
        img::ActionSet set;
        set.name = "Lot";
        set.actions.push_back({});
        set.actions[0].name = "Action";
        set.actions[0].steps.push_back(step);
        img::atn::Report out, in;
        return img::atn::read(img::atn::write({set}, out), in);
    }
    // Le descripteur de la première étape, telle qu'un .atn l'écrit
    static std::optional<img::psd::Descriptor> written(const std::vector<img::ActionSet>& sets, bool* own = nullptr)
    {
        img::atn::Report report, in;
        const auto bytes = img::atn::write(sets, report);
        if (own) *own = !report.own.empty();
        const auto again = img::atn::read(bytes, in);
        if (again.empty()) return {};
        const auto raw = img::base64Decode(again[0].actions[0].steps[0].photoshop);
        if (!raw || raw->size() < 16) return {}; // écrite pour Imagine
        img::psd::Reader r(*raw);
        r.skip(4);
        if (r.tag() == "long") r.tag();
        else r.skip(r.u32());
        r.skip(r.u32());
        if (r.i32() != -1) return {};
        return img::psd::readDescriptor(r);
    }

private slots:
    // Une forme en dégradé à Fond nul laisse passer un dégradé ou un motif déposé (PhotoCraft #31572)
    void dropGoesThroughAnUnfilledGradientShape()
    {
        const auto preset = img::builtinGradients()[0].items[0];
        for (const float fill : {1.f, 0.f}) {
            img::Document doc(60, 60);
            img::FillContent solid;
            solid.kind = img::FillContent::Kind::Solid;
            doc.addLayer("Couleur unie");
            doc.layer(0).fill = std::make_shared<const img::FillContent>(solid);
            doc.addLayer("Forme");
            img::FillContent gradient;
            gradient.kind = img::FillContent::Kind::Gradient;
            img::setFillGradient(gradient, preset, {0, 0, 0}, {1, 1, 1});
            doc.layer(1).fill = std::make_shared<const img::FillContent>(gradient);
            doc.layer(1).shape = true;
            doc.layer(1).vmask.emplace();
            doc.layer(1).vmask->path = img::rectShape(10, 10, 40, 40);
            doc.layer(1).fillOpacity = fill;
            Session s(doc, QStringLiteral("Image"));
            QCOMPARE(s.gradientDropTarget({30, 30}), fill > 0 ? 1 : 0);
            QCOMPARE(s.gradientDropTarget({4, 4}), 0);
            QCOMPARE(s.dropGradient(preset, {30, 30}, {0, 0, 0}, {1, 1, 1}), fill > 0 ? 1 : 0);
        }
    }

    // L'encre ciblée avant le mode Masque revient par elle-même, où qu'elle soit (PhotoCraft #27562)
    void quickMaskKeepsItsInk()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(20, 20, true)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 20, 20}, {200, 100, 50, 255});
        s->newChannel(QString());
        s->selectChannel(-1, false);
        w.command(QStringLiteral("image.mode.multichannel"))->trigger();
        QTRY_COMPARE(names(*s).size(), 4);
        const QString ink = names(*s)[1];
        s->selectChannel(row(*s, qPrintable(ink)), false);
        QCOMPARE(target(*s), ink);
        s->toggleQuickMask();
        QVERIFY(s->quickMaskTargeted());
        const QString first = names(*s)[0]; // une encre devant elle part, puis revient
        QVERIFY(s->deleteChannel(0));
        QVERIFY(!names(*s).contains(first));
        s->undo();
        QCOMPARE(names(*s).indexOf(ink), 1);
        s->toggleQuickMask();
        QCOMPARE(names(*s).size(), 4);
        QCOMPARE(target(*s), ink);
        // Une encre ajoutée pendant le masque ne prend pas sa place
        s->selectChannel(row(*s, qPrintable(names(*s).last())), false);
        const QString last = target(*s);
        s->toggleQuickMask();
        img::AlphaChannel varnish;
        varnish.name = "Vernis";
        QVERIFY(s->newSpotChannel(varnish));
        s->toggleQuickMask();
        QCOMPARE(target(*s), last);
        QVERIFY(names(*s).contains(QStringLiteral("Vernis")));
    }

    // Flamme d'un .atn, réglages changés : seules les valeurs changées de son texte sont récrites (PhotoCraft #30317)
    void flameStepRewritten()
    {
        static const QString kText = QStringLiteral("({mFlameType:2, lines:10,  quality:2, randShape:false, arrange:1, fLength1:100, width:70, interval:30, adjustInterval:true, angle:-90, shape:3, "
                                                    "turbulent:15, customFlameColor:true, jag:0, opacity:25, alignment:30, style:0, randHeight:false, flameColor:[1, 0.43137254901961, 0.10980392156863]})");
        using V = img::psd::Value;
        img::psd::Descriptor d;
        d.with("Usng", V::enumeration("FlCn", "Ptrn")).with("Opct", V::unit("#Prc", 100)).with("Md  ", V::enumeration("BlnM", "normal"));
        d.with("decoScriptFile", V::str("C:\\introuvable\\Flame.jsx")).with("decoScriptParameters", V::str(kText.toStdString()));
        auto sets = oneStep("decoRenderFlame", "Flame", d);
        QVERIFY(!sets.empty());
        const img::ActionStep step = sets[0].actions[0].steps[0];
        QCOMPARE(step.command, std::string("filter.render.flame"));
        const auto edited = [&](const std::function<void(QJsonObject&)>& change) {
            QJsonObject o = QJsonDocument::fromJson(QByteArray::fromStdString(step.values[0].substr(2))).object();
            change(o);
            img::ActionStep s = step;
            s.values = {"l:" + QJsonDocument(o).toJson(QJsonDocument::Compact).toStdString()};
            s.photoshop = img::atn::rewrittenEvent(s);
            return s;
        };
        QCOMPARE(edited([](QJsonObject&) {}).photoshop, step.photoshop); // rien de changé : les mêmes octets
        auto changed = sets;
        changed[0].actions[0].steps[0] = edited([](QJsonObject& o) {
            o["flameType"] = int(img::art::FlameType::CandleLight);
            o["flameLength"] = 250;
            o["flameAngle"] = 45;
            o["flameCustomColor"] = false;
            o["flameColor"] = QStringLiteral("#ff00ff80");
        });
        bool own = true;
        const auto back = written(changed, &own);
        QVERIFY(back && !own);
        QString expected = kText;
        expected.replace("mFlameType:2", "mFlameType:5").replace("fLength1:100", "fLength1:250").replace("angle:-90", "angle:45").replace("customFlameColor:true", "customFlameColor:false");
        expected.replace("[1, 0.43137254901961, 0.10980392156863]", "[0, 1, 0.50196078431373]");
        QCOMPARE(QString::fromStdString(back->text("decoScriptParameters").value_or("")), expected);
        QCOMPARE(QString::fromStdString(back->text("decoScriptFile").value_or("")), QStringLiteral("C:\\introuvable\\Flame.jsx"));
        // Photoshop n'a qu'une disposition ici : l'étape s'écrit pour Imagine
        const img::ActionStep arranged = edited([](QJsonObject& o) { o["flameArrangement"] = 3; });
        QVERIFY(arranged.photoshop.empty());
        changed[0].actions[0].steps[0] = arranged;
        written(changed, &own);
        QVERIFY(own);
    }

    // Enregistrer à nouveau garde l'évènement de Photoshop
    void flameRecordedAgain()
    {
        MainWindow w;
        w.show();
        w.newDocument(40, 40, true);
        using V = img::psd::Value;
        img::psd::Descriptor d;
        d.with("Usng", V::enumeration("FlCn", "Ptrn")).with("Opct", V::unit("#Prc", 100)).with("Md  ", V::enumeration("BlnM", "normal"));
        d.with("decoScriptFile", V::str("Flame.jsx"));
        d.with("decoScriptParameters", V::str("({mFlameType:0, lines:10, quality:0, randShape:false, arrange:1, fLength1:20, width:10, interval:30, adjustInterval:true, angle:0, shape:0, turbulent:15, "
                                              "customFlameColor:false, jag:0, opacity:25, alignment:30, style:0, randHeight:false, flameColor:[1, 1, 1]})"));
        ActionsPanel* panel = w.actionsPanel();
        panel->setSets(oneStep("decoRenderFlame", "Flame", d));
        panel->select({0, 0, -1});
        QMenu menu;
        panel->fillMenu(menu);
        QAction* again = nullptr;
        for (QAction* a : menu.actions())
            if (a->text() == QStringLiteral("Enregistrer à nouveau…")) again = a;
        QVERIFY(again && again->isEnabled());
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { dlg->accept(); });
            auto* width = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("flameWidth"));
            QTRY_COMPARE(width->value(), 10.0); // les réglages de l'étape arrivent d'abord
            width->setValue(33);
        });
        again->trigger();
        bool own = true;
        const auto back = written(panel->sets(), &own);
        QVERIFY(back && !own);
        const QString text = QString::fromStdString(back->text("decoScriptParameters").value_or(""));
        QVERIFY2(text.contains(QStringLiteral("width:33,")) && text.contains(QStringLiteral("fLength1:20,")), qPrintable(text));
    }

    // Supprimer la frange : la bulle du champ dit ses limites (PhotoCraft #30577)
    void defringeRange()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(20, 20, false)->session();
        s->addLayer();
        s->doc().layer(s->doc().active()).pixels.fillRect({4, 4, 8, 8}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Pixels"));
        QTRY_VERIFY(w.command(QStringLiteral("layer.matting.defringe"))->isEnabled());
        QString tip, described;
        QVERIFY(dialog(w, "layer.matting.defringe", [&](QDialog* d) {
            auto* field = d->findChild<QSpinBox*>();
            tip = field->toolTip();
            described = field->accessibleDescription();
            d->reject();
        }));
        QCOMPARE(tip, QStringLiteral("Minimum : 1, Maximum : 200"));
        QCOMPARE(described, tip);
    }

    // Vibrance : son menu, et la Sélection automatique du paramètre (PhotoCraft #19661)
    void vibranceMenu()
    {
        const auto key = QStringLiteral("properties/autoSelectParameter");
        QSettings().remove(key);
        const auto clean = qScopeGuard([&] { QSettings().remove(key); });
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, true)->session();
        img::Adjustment a{.kind = img::Adjustment::Kind::Vibrance};
        a.vibrance = 30;
        s->newAdjustmentLayer(a, QStringLiteral("Vibrance 1"), QStringLiteral("Vibrance"));
        const int layer = s->doc().active();
        PropertiesPanel* panel = w.propertiesPanel();
        QTRY_VERIFY(panel->adjustmentEditor() && panel->isVisible());
        const auto rows = [&](QMenu& menu) {
            w.panelMenuRows(QStringLiteral("properties"), menu);
            return menu.actions();
        };
        {
            QMenu menu;
            const auto actions = rows(menu);
            QVERIFY(actions.size() >= 3);
            QCOMPARE(actions[0]->text(), QStringLiteral("Sélection automatique du paramètre"));
            QVERIFY(actions[1]->isSeparator());
            QCOMPARE(actions[2]->text(), QStringLiteral("Réinitialiser la vibrance"));
            QVERIFY(actions[2]->isEnabled());
        }
        // Droit aux valeurs par défaut, même après une modification
        a.vibrance = 60;
        s->setLayerAdjustment(layer, a);
        s->commit(QStringLiteral("Vibrance"));
        const int before = s->history().count();
        w.command(QStringLiteral("panel.properties.resetVibrance"))->trigger();
        QCOMPARE(s->history().count(), before + 1);
        QCOMPARE(img::encodeAdjustment(*s->doc().layer(layer).adjustment), img::encodeAdjustment({.kind = img::Adjustment::Kind::Vibrance}));
        QMenu menu;
        QVERIFY(!rows(menu)[2]->isEnabled());
        // Choisir le calque donne le clavier à son premier champ, l'option cochée seulement
        const auto focused = [&] {
            auto* first = panel->adjustmentEditor() ? panel->adjustmentEditor()->findChild<QDoubleSpinBox*>(QStringLiteral("adjustTemperature")) : nullptr;
            return first && first->hasFocus();
        };
        w.currentCanvas()->setFocus();
        s->setActiveLayer(0);
        s->setActiveLayer(layer);
        QTRY_VERIFY(panel->adjustmentEditor());
        QVERIFY(!focused());
        PropertiesPanel::setAutoSelectParameter(true);
        s->setActiveLayer(0);
        QTRY_VERIFY(!panel->adjustmentEditor());
        s->setActiveLayer(layer);
        QTRY_VERIFY(focused());
        // Un changement du même calque n'est pas un choix
        w.currentCanvas()->setFocus();
        s->undo();
        QTest::qWait(20);
        QVERIFY(!focused());
    }

    // Balance des couleurs : Réinitialiser suit les neuf valeurs et garde Conserver la luminosité (PhotoCraft #25609)
    void colorBalanceReset()
    {
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        Session* s = w.newDocument(60, 40, true)->session();
        img::Adjustment a{.kind = img::Adjustment::Kind::ColorBalance};
        s->newAdjustmentLayer(a, QStringLiteral("Balance 1"), QStringLiteral("Balance des couleurs"));
        const int layer = s->doc().active();
        PropertiesPanel* panel = w.propertiesPanel();
        const auto button = [&](const char* name) { return panel->findChild<QToolButton*>(QLatin1String(name)); };
        const auto set = [&](const img::Adjustment& now) {
            s->setLayerAdjustment(layer, now);
            s->commit(QStringLiteral("Balance"));
        };
        const auto enabled = [&](bool on) { return QTest::qWaitFor([&] { return button("adjustReset") && button("adjustReset")->isEnabled() == on && button("adjustPrevious")->isEnabled() == on; }, 1000); };
        QVERIFY(enabled(false));
        a.preserveLuminosity = !a.preserveLuminosity;
        set(a);
        QVERIFY(enabled(false)); // seule, cette case ne compte pas
        for (size_t tone = 0; tone < 3; ++tone) {
            img::Adjustment one = a;
            one.balance[tone] = {5, -12, 8};
            set(one);
            QVERIFY(enabled(true));
            set(a);
            QVERIFY(enabled(false));
        }
        for (auto& tone : a.balance) tone = {5, -12, 8};
        set(a);
        s->setActiveLayer(0);
        s->setActiveLayer(layer);
        QVERIFY(enabled(true)); // dès le premier affichage
        const int before = s->history().count();
        button("adjustReset")->click();
        QCOMPARE(s->history().count(), before + 1);
        const img::Adjustment& now = *s->doc().layer(layer).adjustment;
        QVERIFY(now.balance == img::Adjustment{}.balance);
        QCOMPARE(now.preserveLuminosity, a.preserveLuminosity);
        QVERIFY(enabled(false));
        s->undo();
        QVERIFY(s->doc().layer(layer).adjustment->balance == a.balance);
        QVERIFY(enabled(true));
    }

    // Changement de mode conditionnel : RVB vers Niveaux de gris, puis le dernier passage qui a converti (PhotoCraft #13680)
    void conditionalModeIsKept()
    {
        const auto forget = [] {
            QSettings().remove(QStringLiteral("dialogs/conditionalModeFrom"));
            QSettings().remove(QStringLiteral("dialogs/conditionalModeTo"));
        };
        forget();
        const auto clean = qScopeGuard(forget);
        MainWindow w;
        w.show();
        Session* s = w.newDocument(30, 20, true)->session();
        const auto mode = [&] { return s->doc().color.format.mode; };
        QString shown;
        const auto open = [&](int source, img::ColorMode target, bool ok) {
            shown.clear();
            dialog(w, "file.automate.conditionalModeChange", [&](QDialog* d) {
                auto* to = d->findChild<QComboBox*>(QStringLiteral("target"));
                for (int i = 0; i < 8; ++i) shown += d->findChild<QCheckBox*>(QStringLiteral("source%1").arg(i))->isChecked() ? QLatin1Char('1') : QLatin1Char('0');
                shown += QStringLiteral(" %1").arg(to->currentData().toInt());
                for (int i = 0; source >= 0 && i < 8; ++i) d->findChild<QCheckBox*>(QStringLiteral("source%1").arg(i))->setChecked(i == source);
                if (source >= 0) to->setCurrentIndex(to->findData(int(target)));
                if (!ok) d->reject();
            });
            return shown;
        };
        const auto expected = [](int source, img::ColorMode target) {
            QString out;
            for (int i = 0; i < 8; ++i) out += i == source ? QLatin1Char('1') : QLatin1Char('0');
            return out + QStringLiteral(" %1").arg(int(target));
        };
        using enum img::ColorMode;
        QCOMPARE(open(4, Lab, true), expected(4, Grayscale)); // 4 : RVB
        QCOMPARE(mode(), Lab);
        QCOMPARE(open(6, Cmyk, false), expected(4, Lab)); // annulé
        QCOMPARE(open(1, Rgb, true), expected(4, Lab));   // le mode n'est pas une source
        QCOMPARE(open(6, Lab, true), expected(4, Lab));   // déjà dans la cible
        QCOMPARE(mode(), Lab);
        QCOMPARE(open(6, Rgb, true), expected(4, Lab));
        QCOMPARE(mode(), Rgb);
        QCOMPARE(open(-1, Rgb, false), expected(6, Rgb));
    }

    // Étape TSL/TSI d'un .atn (PhotoCraft #30245)
    void hsbHslStep()
    {
        using V = img::psd::Value;
        const auto model = [](const char* code) { return V::enumeration("ClrS", code); };
        const auto play = [&](const img::psd::Descriptor& d, bool* same) {
            MainWindow w;
            w.show();
            Session* s = w.newDocument(8, 8, true)->session();
            s->doc().layer(0).pixels.fillRect({0, 0, 8, 8}, {204, 76, 25, 255});
            s->commit(QStringLiteral("Orange"));
            const auto sets = oneStep("HsbP", "HSB/HSL", d);
            if (sets.empty()) return std::string();
            const img::ActionStep step = sets[0].actions[0].steps[0];
            if (step.command == img::kActionPhotoshopStep) return std::string("autre");
            w.actionsPanel()->setSets(sets);
            if (step.dialog || !w.actionsPanel()->playAction(0, 0)) return std::string("échec");
            *same = s->doc().layer(0).pixelAt(3, 3) == img::Rgba8{204, 76, 25, 255};
            std::string out;
            for (const auto& v : step.values) out += v == "b:1" ? '1' : v == "b:0" ? '0' : '-';
            auto plain = sets; // enregistrée par Imagine : les deux clés
            plain[0].actions[0].steps[0].photoshop.clear();
            const auto back = written(plain);
            return out + " " + (back ? back->enumValue("Inpt") + back->enumValue("Otpt") : std::string());
        };
        bool same = false;
        QCOMPARE(play({}, &same), std::string("-100100 RGBCRGBC"));
        QVERIFY(same);
        QCOMPARE(play(img::psd::Descriptor().with("Inpt", model("HSLC")), &same), std::string("-001010 HSLCHSBl"));
        QVERIFY(!same);
        QCOMPARE(play(img::psd::Descriptor().with("Otpt", model("HSLC")), &same), std::string("-100001 RGBCHSLC"));
        QVERIFY(!same);
        QCOMPARE(play(img::psd::Descriptor().with("Inpt", model("LbCl")), &same), std::string("autre"));
        QCOMPARE(play(img::psd::Descriptor().with("Inpt", V::boolean(true)), &same), std::string("autre"));
        QCOMPARE(play(img::psd::Descriptor().with("Inpt", model("RGBC")).with("Autr", V::integer(1)), &same), std::string("autre"));
    }

    // Un TIFF garde l'échelle de mesure, avec ou sans calques ; les autres images à plat, non (PhotoCraft #17416)
    void tiffKeepsTheMeasurementScale()
    {
        QTemporaryDir dir;
        const img::MeasurementScale scale{100, 2, "cm"};
        const auto through = [&](const img::Document& doc, const char* suffix, bool layers, img::MeasurementScale* back) {
            imageio::WriteOptions o;
            o.tiffLayers = layers;
            QString why;
            const QByteArray bytes = imageio::write(doc, QLatin1String(suffix), o, why);
            const QString path = dir.filePath(QStringLiteral("echelle.") + QLatin1String(suffix));
            QFile f(path);
            if (bytes.isEmpty() || !f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size()) return qint64(-1);
            f.close();
            img::Document read;
            if (!imageio::read(path, {}, read, why)) return qint64(-1);
            *back = read.scale;
            return qint64(bytes.size());
        };
        for (const bool layered : {false, true})
            for (const auto sample : {img::SampleType::U8, img::SampleType::U16, img::SampleType::F32}) {
                Session s(img::Document(6, 4), QStringLiteral("Image"));
                s.addLayer();
                s.doc().layer(0).pixels.fillRect({0, 0, 6, 4}, {10, 20, 30, 255});
                if (layered) s.addLayer();
                if (sample != img::SampleType::U8) QVERIFY(img::convertDepth(s.doc(), sample, false, "Arrière-plan", "Fusion"));
                s.doc().scale = scale;
                img::MeasurementScale back;
                const qint64 with = through(s.doc(), "tif", layered, &back);
                QVERIFY(with > 0);
                QCOMPARE(back, scale);
                s.doc().scale = {};
                const qint64 without = through(s.doc(), "tif", layered, &back);
                QVERIFY(without > 0 && without < with && back.isDefault());
            }
        img::Document plain(6, 4);
        plain.addLayer("Image");
        plain.layer(0).pixels.fillRect({0, 0, 6, 4}, {10, 20, 30, 255});
        img::MeasurementScale back;
        const qint64 size = through(plain, "png", false, &back);
        plain.scale = scale;
        QCOMPARE(through(plain, "png", false, &back), size);
        QVERIFY(back.isDefault());
    }

    // Remplir un document en niveaux de gris : le bleu donne son gris au profil, pas sa luminance simple (PhotoCraft #17469)
    void grayscaleFillOfABlue()
    {
        const auto s = alpha();
        QVERIFY(img::convertMode(s->doc(), img::ColorMode::Grayscale, false, "Arrière-plan"));
        QVERIFY(s->fill(img::Rgba8{0, 0, 255, 255}, {}, QStringLiteral("Remplir")));
        const img::FlatImage flat = img::flatFromDocument(s->doc());
        QVERIFY(!flat.px.empty() && flat.format.colors() == 1);
        QVERIFY2(flat.px[0] >= 69 && flat.px[0] <= 70, qPrintable(QString::number(flat.px[0])));
    }

    // Filtres : un nombre hors plage prend le plus proche, et l'alerte porte le nom du filtre (PhotoCraft #27234, #32364, #30717…)
    void filterRangeAlerts()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, false)->session();
        s->doc().layer(0).pixels.fillRect({10, 10, 20, 20}, {200, 100, 50, 255});
        s->commit(QStringLiteral("Pixels"));
        const struct {
            const char* command;
            int field; // sa place dans la boîte
            const char* title;
            double typed, held;
        } cases[] = {{"filter.blur.boxBlur", 0, "Flou par moyenne", 5000, 2000},
                     {"filter.sharpen.unsharpMask", 2, "Accentuation", 900, 255},
                     {"filter.blur.motionBlur", 1, "Flou directionnel", 5000, 2000},
                     {"filter.distort.twirl", 0, "Tourbillon", 2000, 999},
                     {"filter.distort.pinch", 0, "Contraction", 200, 100},
                     {"filter.distort.spherize", 0, "Sphérisation", -200, -100},
                     {"filter.render.lensFlare", 0, "Halo", 900, 300}};
        for (const auto& k : cases) {
            QString title;
            double held = 0;
            QVERIFY2(dialog(w, k.command, [&](QDialog* d) {
                const auto close = qScopeGuard([d] { d->reject(); });
                const auto fields = d->findChildren<QDoubleSpinBox*>();
                QVERIFY(fields.size() > k.field);
                QDoubleSpinBox* field = fields[k.field];
                d->activateWindow();
                field->setFocus();
                QTRY_VERIFY(field->hasFocus());
                field->selectAll();
                QTest::keyClicks(field, QString::number(k.typed));
                QTest::keyClick(field, Qt::Key_Tab);
                QMessageBox* box = nullptr;
                QTRY_VERIFY((box = d->findChild<QMessageBox*>(QStringLiteral("rangeAlert"))));
                title = box->windowTitle();
                held = field->value();
                QVERIFY(box->text().startsWith(field->property("rangeValue").toBool() ? QStringLiteral("Une valeur comprise entre ") : field->decimals() ? QStringLiteral("Un nombre compris entre ") : QStringLiteral("Un entier compris entre ")));
                box->close();
            }), k.command);
            QCOMPARE(title, QString::fromUtf8(k.title));
            QCOMPARE(held, k.held);
        }
    }

    // Panneau Formes, vue en grille : cases, choix, recherche, dossiers, clavier, dépôt ; elle se garde
    void brushesGridView()
    {
        const auto forget = [] {
            QSettings().remove(QStringLiteral("brushes/gridView"));
            QSettings().remove(QStringLiteral("brushes/gridThumbnail"));
            QSettings().remove(QStringLiteral("brushes/closed/brushesList"));
            BrushLibrary::instance().reset();
        };
        forget();
        const auto clean = qScopeGuard(forget);
        ToolState tools;
        BrushesPanel panel(&tools);
        panel.resize(460, 520);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        QTreeWidget* list = panel.list();
        const auto choose = [&](const char* id) {
            QMenu menu;
            panel.fillMenu(menu);
            menu.findChild<QAction*>(QLatin1String(id))->trigger();
        };
        const auto group = [&](int i) { return list->topLevelItem(i); };
        const auto rect = [&](const QTreeWidgetItem* item) { return list->visualItemRect(item); };
        QTreeWidgetItem* general = group(0);
        general->setExpanded(true);
        QVERIFY(general->childCount() > 4);
        QVERIFY(rect(general->child(1)).top() > rect(general->child(0)).top()); // en liste, l'une sous l'autre
        choose("brushesGridView");
        QCOMPARE(rect(general->child(1)).top(), rect(general->child(0)).top());
        QCOMPARE(rect(general->child(1)).left(), rect(general->child(0)).right() + 1);
        QVERIFY(rect(general).width() > list->viewport()->width() - 4);
        QVERIFY(rect(group(1)).top() > rect(general->child(general->childCount() - 1)).bottom());
        QVERIFY(!list->grab().isNull());
        // Un clic choisit la forme ; la bulle donne le nom
        QCOMPARE(general->child(1)->toolTip(0), general->child(1)->text(0));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, rect(general->child(1)).center());
        QCOMPARE(QString::fromStdString(tools.brushPreset()), general->child(1)->text(0));
        QCOMPARE(list->currentItem(), general->child(1));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::ShiftModifier, rect(general->child(3)).center());
        QCOMPARE(list->selectedItems().size(), 3);
        QTest::mouseDClick(list->viewport(), Qt::LeftButton, {}, rect(general->child(2)).center());
        QVERIFY(!list->findChild<QLineEdit*>()); // le nom ne se voit pas : pas de saisie sur place
        // Le clavier suit les cases
        list->setFocus();
        list->setCurrentItem(general->child(0));
        QTest::keyClick(list, Qt::Key_Right);
        QCOMPARE(list->currentItem(), general->child(1));
        QTest::keyClick(list, Qt::Key_Left);
        QTest::keyClick(list, Qt::Key_Up);
        QCOMPARE(list->currentItem(), general);
        QTest::keyClick(list, Qt::Key_Left);
        QVERIFY(!general->isExpanded());
        QCOMPARE(rect(group(1)).top(), rect(general).bottom() + 1);
        // La flèche de l'en-tête
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, rect(general).topLeft() + QPoint(8, 12));
        QVERIFY(general->isExpanded());
        // La recherche masque les autres cases
        auto* search = panel.findChild<QLineEdit*>(QStringLiteral("brushesSearch"));
        const QString last = general->child(general->childCount() - 1)->text(0);
        search->setText(last);
        QVERIFY(rect(general->child(0)).isEmpty() || !general->child(0)->isHidden());
        QVERIFY(!rect(general->child(general->childCount() - 1)).isEmpty());
        search->clear();
        // Glisser une forme sur la moitié droite d'une autre la range derrière elle
        const QString moved = general->child(0)->text(0), before = general->child(2)->text(0);
        list->setCurrentItem(general->child(0));
        {
            const std::unique_ptr<QMimeData> data(list->model()->mimeData({list->currentIndex()}));
            QVERIFY(data);
            const QPointF at = rect(general->child(2)).center() + QPoint(12, 0);
            QDragEnterEvent enter(at.toPoint(), Qt::CopyAction, data.get(), Qt::LeftButton, {});
            QCoreApplication::sendEvent(list->viewport(), &enter);
            QDragMoveEvent move(at.toPoint(), Qt::CopyAction, data.get(), Qt::LeftButton, {});
            QCoreApplication::sendEvent(list->viewport(), &move);
            QVERIFY(move.isAccepted());
            QDropEvent drop(at, Qt::CopyAction, data.get(), Qt::LeftButton, {});
            QCoreApplication::sendEvent(list->viewport(), &drop);
        }
        QTRY_COMPARE(group(0)->child(2)->text(0), moved);
        QCOMPARE(group(0)->child(1)->text(0), before);
        QVERIFY(!rect(group(0)->child(2)).isEmpty());
        // La taille des cases, puis une autre séance
        auto* size = panel.findChild<QSlider*>(QStringLiteral("brushesThumbnails"));
        QVERIFY(size->isVisible());
        const int narrow = rect(group(0)->child(0)).width();
        size->setValue(80);
        QCOMPARE(rect(group(0)->child(0)).width(), narrow + 32);
        panel.resize(460, 340);
        QTRY_VERIFY(list->verticalScrollBar()->maximum() > 0);
        list->scrollToItem(group(0)->child(group(0)->childCount() - 1));
        QVERIFY(list->viewport()->rect().contains(rect(group(0)->child(group(0)->childCount() - 1)).center()));
        BrushesPanel later(&tools);
        later.resize(460, 520);
        later.show();
        QVERIFY(QTest::qWaitForWindowExposed(&later));
        QTreeWidgetItem* same = later.list()->topLevelItem(0);
        same->setExpanded(true);
        QCOMPARE(later.list()->visualItemRect(same->child(0)).width(), narrow + 32);
        choose("brushesListView");
        QVERIFY(!size->isVisible());
        QVERIFY(rect(group(0)->child(1)).top() > rect(group(0)->child(0)).top());
    }
};

static const UiTestsIn<UiTest413Peinture> registered;

#include "test_413_peinture.moc"

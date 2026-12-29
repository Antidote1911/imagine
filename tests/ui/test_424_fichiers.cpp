#include "common.h"

#include "actionspanel.h"
#include "camerarawdialog.h"
#include "camerarawview.h"
#include "core/psd/atn.h"
#include "core/base64.h"
#include "core/psd/descriptor.h"
#include "core/scancrop.h"
#include "propertiespanel.h"

// Alertes de plage des champs entiers, cadre des Niveaux, étapes d'action de Photoshop, développement RAW à la taille de l'écran :
// seizième passage
class UiTest424Fichiers : public UiTests {
    Q_OBJECT

    // Ouvre la commande id et agit dans sa boîte une fois affichée ; act la ferme, sinon elle est annulée
    static void open(MainWindow& w, const QString& id, const std::function<void(QDialog*)>& act)
    {
        bool seen = false;
        auto* wait = new QTimer(&w);
        QObject::connect(wait, &QTimer::timeout, &w, [&, wait] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg || !dlg->isVisible()) return;
            wait->stop();
            wait->deleteLater();
            const auto close = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            act(dlg);
            seen = true;
        });
        wait->start(20);
        w.command(id)->trigger();
        QVERIFY(seen);
    }
    static void capture(QWidget* d, const char* name)
    {
        QApplication::processEvents();
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) d->grab().save(dir + QLatin1Char('/') + QLatin1String(name));
    }
    using Descriptor = img::psd::Descriptor;
    using Value = img::psd::Value;
    static std::optional<img::ActionStep> through(const img::ActionStep& step, QByteArray* file = nullptr)
    {
        img::atn::Report report, back;
        const auto bytes = img::atn::write({{"Ensemble", {{.name = "Script", .steps = {step}}}}}, report);
        if (!report.own.empty()) return {};
        if (file) *file = QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()));
        const auto sets = img::atn::read(bytes, back);
        if (sets.size() != 1 || sets[0].actions.size() != 1 || sets[0].actions[0].steps.size() != 1) return {};
        return sets[0].actions[0].steps[0];
    }
    // L'étape que donne un évènement de Photoshop, nommé
    static img::ActionStep event(const char* name, const Descriptor& d)
    {
        img::psd::Writer raw;
        for (const int b : {0, 1, 0, 0}) raw.u8(static_cast<uint8_t>(b));
        raw.tag("TEXT");
        for (int i = 0; i < 2; ++i) {
            raw.u32(static_cast<uint32_t>(std::strlen(name)));
            raw.tag(name);
        }
        raw.i32(-1);
        img::psd::writeDescriptor(raw, d);
        img::ActionStep kept{.command = img::kActionPhotoshopStep};
        kept.photoshop = img::base64Encode(raw.out);
        return through(kept).value_or(img::ActionStep{});
    }
    static bool kept(const img::ActionStep& s) { return s.command == img::kActionPhotoshopStep && s.values.empty(); }
    // La boîte reçoit les réglages d'une étape ; ce qu'elle contient alors
    static std::vector<std::string> shown(QDialog* dlg, const std::vector<std::string>& values)
    {
        std::vector<std::string> out, details;
        ActionsPanel::applyDialog(dlg, values);
        ActionsPanel::captureDialog(dlg, out, details);
        return out;
    }
    static QList<double> numbers(const std::vector<std::string>& values)
    {
        QList<double> out;
        for (const auto& v : values)
            if (v.starts_with("s:")) out << QString::fromStdString(v.substr(2)).toDouble();
        return out;
    }

private slots:
    // Un nombre hors plage tapé dans un champ de filtre, entier ou sans curseur, donne le plus proche avec l'alerte, qui écrit
    // l'unité des limites sauf sous le nom d'un filtre (PhotoCraft Alert::range, #29756, #32036)
    void filterRangeAlertWhole_data()
    {
        QTest::addColumn<QString>("id");
        QTest::addColumn<QString>("field"); // objectName, ou le rang parmi les champs
        QTest::addColumn<QString>("typed");
        QTest::addColumn<double>("value");
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("limits");
        const auto row = [](const char* name, const char* id, const char* field, const char* typed, double value, const char* title, const char* limits) {
            QTest::newRow(name) << id << field << typed << value << QString::fromUtf8(title) << QString::fromUtf8(limits);
        };
        row("translation", "filter.other.offset", "0", "40000", 30000, "Imagine", "Un entier compris entre -30000 pixels et 30000 pixels est requis.");
        row("demi-teintes", "filter.pixelate.colorHalftone", "halftoneRadius", "200", 127, "Imagine", "Un entier compris entre 4 pixels et 127 pixels est requis.");
        row("carrelage", "filter.stylize.tiles", "0", "150", 99, "Imagine", "Un entier compris entre 1 et 99 est requis.");
        row("personnalisé", "filter.other.custom", "0", "1500", 999, "Imagine", "Un entier compris entre -999 et 999 est requis.");
        row("onde", "filter.distort.wave", "0", "5000", 999, "Imagine", "Un entier compris entre 1 et 999 est requis.");
        row("bruit", "filter.sharpen.smartSharpen", "2", "150", 100, "Imagine", "Un entier compris entre 0 et 100 est requis.");
        row("tons", "filter.sharpen.smartSharpen", "4", "150", 100, "Imagine", "100");
        row("estampage", "filter.stylize.emboss", "0", "900", 360, "Estampage", "Un entier compris entre -360 et 360 est requis.");
        row("dispersion", "filter.distort.displace", "0", "1500", 999, "Dispersion", "Une valeur comprise entre -999 et 999 est requise.");
    }
    void filterRangeAlertWhole()
    {
        QFETCH(QString, id);
        QFETCH(QString, field);
        QFETCH(QString, typed);
        QFETCH(double, value);
        QFETCH(QString, title);
        QFETCH(QString, limits);
        QSettings().remove(QStringLiteral("filter"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("filter")); });
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(60, 40, true);
        open(w, id, [&](QDialog* dlg) {
            bool rank = false;
            const int at = field.toInt(&rank);
            auto* const number = rank ? dlg->findChildren<QAbstractSpinBox*>().value(at) : dlg->findChild<QAbstractSpinBox*>(field);
            QVERIFY(number);
            for (QWidget* p = number; p != dlg; p = p->parentWidget()) // un onglet replié de Netteté optimisée
                if (!p->isVisibleTo(p->parentWidget())) p->show();
            dlg->activateWindow();
            number->setFocus();
            QTRY_VERIFY(number->hasFocus());
            number->selectAll();
            QTest::keyClicks(number, typed);
            QTest::keyClick(number, Qt::Key_Tab);
            QTRY_VERIFY(dlg->findChild<QMessageBox*>(QStringLiteral("rangeAlert")));
            auto* box = dlg->findChild<QMessageBox*>(QStringLiteral("rangeAlert"));
            QCOMPARE(box->windowTitle(), title);
            QVERIFY2(box->text().contains(limits), qPrintable(box->text()));
            QCOMPARE(number->property("value").toDouble(), value);
            box->close();
        });
    }

    // Boîte Niveaux : les niveaux d'entrée et de sortie dans un cadre, sous Couche (PhotoCraft #25727) ; Propriétés n'en a pas
    void levelsFrame()
    {
        MainWindow w;
        w.show();
        w.newDocument(60, 40, true);
        open(w, QStringLiteral("image.adjustments.levels"), [](QDialog* dlg) {
            auto* frame = dlg->findChild<QGroupBox*>(QStringLiteral("levelsFrame"));
            QVERIFY(frame && frame->title().isEmpty());
            QVERIFY(frame->findChild<QWidget*>(QStringLiteral("levelsInputBar")));
            QCOMPARE(frame->findChildren<QAbstractSpinBox*>().size(), 5);
            QVERIFY(frame->findChildren<QComboBox*>().isEmpty());
            capture(dlg, "niveaux-cadre.png");
        });
        // La commande demande d'abord le nom du calque
        QTimer named;
        connect(&named, &QTimer::timeout, &named, [&named] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                named.stop();
                dlg->accept();
            }
        });
        named.start(10);
        w.command(QStringLiteral("layer.newAdjustmentLayer.levels"))->trigger();
        auto* properties = w.findChild<PropertiesPanel*>();
        QVERIFY(properties);
        QTRY_VERIFY(properties->findChild<QWidget*>(QStringLiteral("levelsInputBar")));
        QVERIFY(!properties->findChild<QGroupBox*>(QStringLiteral("levelsFrame")));
    }

    // Tons foncés/Tons clairs d'un .atn, clés par leur code ou leur nom ; une clé absente garde le réglage par défaut (PhotoCraft #5830)
    void shadowsHighlightsStep()
    {
        Descriptor d("adaptCorrect");
        d.with("shadowMode", Value::obj(std::move(Descriptor("adaptCorrectTones").with("amount", Value::unit("#Prc", 60)).with("radius", Value::integer(12)))));
        d.with("BlcC", Value::dbl(0.5)).with("center", Value::integer(-15));
        const auto step = event("adaptCorrect", d);
        QCOMPARE(QString::fromStdString(step.command), QStringLiteral("image.adjustments.shadowsHighlights"));
        const QList<double> want{60, 50, 12, 0, 50, 30, 20, -15, 0.5, 0.01};
        QCOMPARE(numbers(step.values), want);
        MainWindow w;
        w.show();
        w.newDocument(60, 40, true);
        std::vector<std::string> values;
        open(w, QStringLiteral("image.adjustments.shadowsHighlights"), [&](QDialog* dlg) { values = shown(dlg, step.values); });
        QCOMPARE(numbers(values), want);
        img::ActionStep own{.command = step.command, .values = values};
        const auto back = through(own);
        QVERIFY(back && back->command == step.command);
        QCOMPARE(numbers(back->values), want);
    }

    // Peinture à l'huile d'un .atn : les valeurs de Photoshop pour les clés absentes, bornées à celles de la boîte (PhotoCraft #10610)
    void oilPaintStep()
    {
        const auto bare = event("oilPaint", {});
        QCOMPARE(QString::fromStdString(bare.command), QStringLiteral("filter.stylize.oilPaint"));
        QCOMPARE(numbers(bare.values), (QList<double>{4, 2.3, 0.8, 10, -60, 1.3}));
        const auto step = event("oilPaint", std::move(Descriptor().with("lightingOn", Value::boolean(false)).with("stylization", Value::dbl(20)).with("LghD", Value::integer(45))));
        const QList<double> want{10, 2.3, 0.8, 10, 45, 1.3};
        QCOMPARE(numbers(step.values), want);
        QVERIFY(kept(event("oilPaint", std::move(Descriptor().with("stylization", Value::integer(3))))));
        QVERIFY(kept(event("oilPaint", std::move(Descriptor().with("inconnu", Value::dbl(3))))));
        MainWindow w;
        w.show();
        w.newDocument(60, 40, true);
        std::vector<std::string> values;
        open(w, QStringLiteral("filter.stylize.oilPaint"), [&](QDialog* dlg) { values = shown(dlg, step.values); });
        QCOMPARE(numbers(values), want);
        const auto back = through({.command = step.command, .values = values});
        QVERIFY(back);
        QCOMPARE(numbers(back->values), want);
        QCOMPARE(back->values, step.values); // l'éclairage éteint aussi
    }

    // Correspondance de la couleur sans source ; celle d'une autre image est gardée (PhotoCraft #10609, #25767)
    void matchColorStep()
    {
        const auto step = event("matchColor", std::move(Descriptor().with("Lght", Value::integer(150)).with("Fade", Value::integer(25)).with("noReference", Value::boolean(true))));
        QCOMPARE(QString::fromStdString(step.command), QStringLiteral("image.adjustments.matchColor"));
        const QList<double> want{150, 100, 25};
        QCOMPARE(numbers(step.values), want);
        QVERIFY(kept(event("matchColor", std::move(Descriptor().with("noReference", Value::boolean(false))))));
        QVERIFY(kept(event("matchColor", std::move(Descriptor().with("Lght", Value::integer(400))))));
        MainWindow w;
        w.show();
        Session* s = w.newDocument(60, 40, true)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 60, 40}, {90, 120, 40, 255});
        s->doc().setSelection(img::Mask::rect(60, 40, {0, 0, 30, 40}));
        std::vector<std::string> values;
        bool ignored = false;
        open(w, QStringLiteral("image.adjustments.matchColor"), [&](QDialog* dlg) {
            values = shown(dlg, step.values);
            for (auto* box : dlg->findChildren<QCheckBox*>())
                if (box->text().startsWith(QStringLiteral("Ignorer la sélection"))) ignored = box->isChecked();
            QCOMPARE(dlg->findChild<QComboBox*>(QStringLiteral("source"))->currentIndex(), 0);
            QVERIFY(!dlg->findChild<QCheckBox*>(QStringLiteral("neutralize"))->isChecked());
        });
        QVERIFY(ignored);
        QCOMPARE(numbers(values), want);
        const auto back = through({.command = step.command, .values = values});
        QVERIFY(back);
        QCOMPARE(back->values, step.values);
        for (std::string& v : values)
            if (v.starts_with("c:")) {
                v = "c:1";
                break;
            }
        QVERIFY(!through({.command = step.command, .values = values})); // une source : pas d'évènement de Photoshop
    }

    // Recouvrement, Zone de mise au point et Supprimer l'arrière-plan d'un .atn (PhotoCraft #10609, #10610)
    void trapFocusAndBackgroundSteps()
    {
        const auto trap = event("trap", std::move(Descriptor().with("Wdth", Value::unit("#Pxl", 7))));
        QCOMPARE(QString::fromStdString(trap.command), QStringLiteral("image.trap"));
        QCOMPARE(trap.values, std::vector<std::string>{"s:7"});
        QCOMPARE(event("trap", {}).values, std::vector<std::string>{"s:1"});
        QCOMPARE(event("trap", std::move(Descriptor().with("Wdth", Value::unit("#Pxl", 40000)))).values, std::vector<std::string>{"s:32767"});
        QVERIFY(kept(event("trap", std::move(Descriptor().with("Wdth", Value::unit("#Rlt", 7))))));
        const auto again = through({.command = "image.trap", .values = {"s:7"}});
        QVERIFY(again && again->values == trap.values);

        const auto remove = event("removeBackground", {});
        QCOMPARE(QString::fromStdString(remove.command), QStringLiteral("layer.removeBackground"));
        QVERIFY(kept(event("removeBackground", std::move(Descriptor().with("Wdth", Value::integer(1))))));
        QVERIFY(through({.command = "layer.removeBackground"}));

        const auto focus = event("focusMask", {});
        QCOMPARE(QString::fromStdString(focus.command), QStringLiteral("select.focusArea"));
        QVERIFY(kept(event("focusMask", std::move(Descriptor().with("Wdth", Value::integer(1))))));
        MainWindow w;
        w.show();
        Session* s = w.newDocument(60, 40, true)->session();
        for (int x = 20; x < 40; x += 2) s->doc().layer(0).pixels.fillRect({x, 10, 1, 20}, {0, 0, 0, 255});
        std::vector<std::string> values, changed;
        open(w, QStringLiteral("select.focusArea"), [&](QDialog* dlg) {
            dlg->findChild<QCheckBox*>(QStringLiteral("focusAreaSoften"))->setChecked(true);
            dlg->findChild<QCheckBox*>(QStringLiteral("focusAreaRangeAuto"))->setChecked(false);
            std::vector<std::string> details;
            ActionsPanel::captureDialog(dlg, changed, details);
            values = shown(dlg, focus.values);
            QVERIFY(!dlg->findChild<QCheckBox*>(QStringLiteral("focusAreaSoften"))->isChecked());
            QVERIFY(dlg->findChild<QCheckBox*>(QStringLiteral("focusAreaRangeAuto"))->isChecked());
            QCOMPARE(dlg->findChild<QComboBox*>(QStringLiteral("focusAreaOutput"))->currentIndex(), 0);
        });
        QVERIFY(through({.command = "select.focusArea", .values = values}));
        QVERIFY(!through({.command = "select.focusArea", .values = changed})); // un réglage n'a pas de clé dans l'évènement
    }

    // Ciel d'un .atn : tous les calques si l'étape le dit, sinon le calque actif seul (PhotoCraft #10610)
    void skyStep()
    {
        const auto all = event("selectSky", std::move(Descriptor().with("sampleAllLayers", Value::boolean(true))));
        QCOMPARE(QString::fromStdString(all.command), QStringLiteral("select.sky"));
        QVERIFY(kept(event("selectSky", std::move(Descriptor().with("mode", Value::integer(1))))));
        QVERIFY(through({.command = "select.sky"}));
        const auto alone = event("selectSky", {});
        QVERIFY(!kept(alone));
        MainWindow w;
        w.show();
        Session* s = w.newDocument(120, 80, true)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 120, 40}, {90, 150, 240, 255});
        s->doc().layer(0).pixels.fillRect({0, 40, 120, 40}, {50, 70, 25, 255});
        s->addLayer();
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        QVERIFY(panel->playSteps({alone}));
        QVERIFY(s->doc().selection().empty()); // le calque vide n'a pas de ciel
        QVERIFY(panel->playSteps({all}));
        QCOMPARE(int(s->doc().selection().at(60, 10)), 255);
        QCOMPARE(int(s->doc().selection().at(60, 70)), 0);
        s->deselect();
        s->setActiveLayer(0);
        QVERIFY(panel->playSteps({alone}));
        QCOMPARE(int(s->doc().selection().at(60, 10)), 255);
    }

    // Rotation paramétrée : un point d'échantillonnage reste sur son pixel ; hors de l'image, il disparaît (PhotoCraft #7372)
    void rotationKeepsSamplers()
    {
        MainWindow w;
        Session* s = w.newDocument(60, 40, false)->session();
        s->doc().layer(0).pixels.fillRect({40, 8, 5, 5}, {250, 10, 10, 255});
        s->setSamplers({QPoint(42, 10), QPoint(0, 0)});
        s->rotateImage(90, {255, 255, 255, 255}, img::Resample::Bicubic);
        QCOMPARE(s->doc().width(), 40);
        QCOMPARE(s->samplers(), (std::vector<QPoint>{{29, 42}, {39, 0}}));
        s->undo();
        QCOMPARE(s->samplers(), (std::vector<QPoint>{{42, 10}, {0, 0}}));
        s->rotateImage(30, {255, 255, 255, 255}, img::Resample::Bicubic);
        QCOMPARE(int(s->samplers().size()), 2);
        const QPoint at = s->samplers()[0];
        const img::Rgba8 under = s->doc().layer(0).pixelAt(at.x(), at.y());
        QVERIFY2(under.r > 200 && under.g < 60, qPrintable(QStringLiteral("%1;%2").arg(at.x()).arg(at.y())));
    }

    // Développement RAW vu de loin : l'image d'abord développée à une taille que l'écran montre, puis à sa taille réelle (PhotoCraft #33211)
    void cameraRawScreenSizeFirst()
    {
        MainWindow w;
        Session* s = w.newDocument(2400, 1200, true)->session();
        for (int x = 0; x < 2400; x += 40) s->doc().layer(0).pixels.fillRect({x, 0, 20, 1200}, {40, 90, 160, 255});
        CameraRawDialog d(&w, s);
        d.show();
        QVERIFY(QTest::qWaitForWindowExposed(&d));
        auto* view = d.findChild<CameraRawPreview*>();
        QVERIFY(view);
        auto* zooms = d.findChild<QComboBox*>(QStringLiteral("crZoomLevel"));
        QVERIFY(zooms);
        zooms->setCurrentIndex(zooms->findData(50));
        emit zooms->activated(zooms->currentIndex());
        QCOMPARE(view->zoom(), 0.5);
        const int runs = view->screenRuns();
        img::CameraRaw p;
        p.exposure = 1;
        view->develop(p, false);
        QTRY_COMPARE_WITH_TIMEOUT(view->screenRuns(), runs + 1, 20000);
        QTRY_VERIFY_WITH_TIMEOUT(view->refined(), 20000);
        QCOMPARE(view->screenRuns(), runs + 1); // une seule fois par réglage
        // À 100 %, la taille réelle directement
        d.findChild<QToolButton*>(QStringLiteral("crActual"))->click();
        p.exposure = -1;
        view->develop(p, false);
        QTRY_VERIFY_WITH_TIMEOUT(view->refined(), 20000);
        QCOMPARE(view->screenRuns(), runs + 1);
    }
};

static const UiTestsIn<UiTest424Fichiers> registered;
#include "test_424_fichiers.moc"

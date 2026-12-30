#include "common.h"

#include "actionspanel.h"
#include "core/psd/atn.h"
#include "core/base64.h"
#include "core/video.h"
#include "core/psd/descriptor.h"

// Évènements de Photoshop gardés jusque-là sans être joués : dix-huitième passage
class UiTest427Fichiers : public UiTests {
    Q_OBJECT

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
    static Value reference(const char* form, const char* cls, const std::function<void(img::psd::Writer&)>& rest)
    {
        img::psd::Writer raw;
        raw.u32(1);
        raw.tag(form);
        raw.u32(1);
        raw.u16(0);
        id(raw, cls);
        rest(raw);
        Value v;
        v.type = Value::Type::Reference;
        v.raw = raw.out;
        return v;
    }
    static void id(img::psd::Writer& raw, const char* name)
    {
        const size_t n = std::strlen(name);
        raw.u32(n == 4 ? 0 : static_cast<uint32_t>(n));
        raw.tag(name);
    }
    static Descriptor onTarget()
    {
        return std::move(Descriptor().with("null", reference("Enmr", "Lyr ", [](img::psd::Writer& raw) { id(raw, "Ordn"), id(raw, "Trgt"); })));
    }
    static Descriptor named(const char* cls, const char* name)
    {
        return std::move(Descriptor().with("null", reference("name", cls, [name](img::psd::Writer& raw) {
            raw.u32(static_cast<uint32_t>(std::strlen(name) + 1));
            for (const char* c = name; *c; ++c) raw.u16(static_cast<uint8_t>(*c));
            raw.u16(0);
        })));
    }
    static Value stackClass(const char* id)
    {
        Value v;
        v.type = Value::Type::Class;
        v.id = id;
        return v;
    }
    // Lue d'un .atn, l'étape se réécrit sous le même nom d'évènement et se relit telle quelle
    static bool same(const img::ActionStep& s, const char* name)
    {
        QByteArray file;
        img::ActionStep fresh = s;
        fresh.photoshop.clear(); // écrite d'après ses réglages, non recopiée
        const auto back = through(fresh, &file);
        return back && back->command == s.command && back->values == s.values && file.contains(name);
    }

    static QList<double> numbers(const std::vector<std::string>& values)
    {
        QList<double> out;
        for (const auto& v : values)
            if (v.starts_with("s:")) out << QString::fromStdString(v.substr(2)).toDouble();
        return out;
    }

    // L'étape ne peut pas se jouer : le message d'Imagine est fermé par « Arrêter »
    static bool refused(ActionsPanel* panel, const img::ActionStep& step)
    {
        QTimer stop;
        QObject::connect(&stop, &QTimer::timeout, panel, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->reject();
        });
        stop.start(20);
        return !panel->playSteps({step});
    }

private slots:
    // Diviser les couches ferme le document et en ouvre un par couche ; les documents d'alors ne comptent pas (PhotoCraft #10609)
    void splitChannelsStep()
    {
        const auto step = event("splitChannels", std::move(Descriptor().with("documentIDs", Value::listOf({Value::integer(12), Value::integer(13)}))));
        QVERIFY(!kept(step) && same(step, "SplC"));
        QVERIFY(kept(event("splitChannels", std::move(Descriptor().with("autre", Value::integer(1))))));
        MainWindow w;
        w.newDocument(20, 10, true);
        w.currentSession()->doc().activeLayer()->pixels.fillRect({0, 0, 20, 10}, {200, 40, 20, 255});
        w.command(QStringLiteral("layer.flattenImage"))->trigger();
        QVERIFY(w.findChild<ActionsPanel*>()->playSteps({step}));
        QCOMPARE(w.documentArea()->tabs()->count(), 3);
        QCOMPARE(int(w.currentSession()->doc().color.format.mode), int(img::ColorMode::Grayscale));
    }

    // Fusionner la couche de ton direct : la couche ciblée, sinon la première encre
    void mergeSpotStep()
    {
        const auto step = event("mergeSpotChannel", {});
        QVERIFY(!kept(step) && same(step, "MSpt"));
        MainWindow w;
        w.newDocument(20, 10, true);
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(refused(panel, step)); // aucune encre
        Session* s = w.currentSession();
        img::AlphaChannel ink;
        ink.name = "Encre";
        ink.spot = true;
        ink.opacity = 1;
        ink.color = {0, 0, 1};
        ink.plane = img::LayerMask(255);
        s->doc().channels.push_back(ink);
        QVERIFY(panel->playSteps({step}));
        QVERIFY(s->doc().channels.empty());
        QVERIFY(s->doc().layer(0).pixelAt(3, 3).b > s->doc().layer(0).pixelAt(3, 3).r + 100);
    }

    // Recouvrement : une largeur à virgule est gardée dans le fichier et arrondie quand l'étape se joue
    void fractionalTrapStep()
    {
        const auto step = event("trap", std::move(Descriptor().with("Wdth", Value::unit("#Pxl", 2.4))));
        QCOMPARE(QString::fromStdString(step.command), QStringLiteral("image.trap"));
        QCOMPARE(numbers(step.values), (QList<double>{2.4}));
        QVERIFY(same(step, "Trap"));
        QVERIFY(kept(event("trap", std::move(Descriptor().with("Wdth", Value::unit("#Pxl", .4))))));
        QInputDialog dlg;
        dlg.setInputMode(QInputDialog::IntInput);
        dlg.setIntRange(1, 32767);
        ActionsPanel::applyDialog(&dlg, step.values);
        QCOMPARE(dlg.intValue(), 2);
    }

    // Évènements sans réglage, avec ou sans le calque actif (PhotoCraft 71b98c8134, #219)
    void plainEvents()
    {
        const std::pair<const char*, const char*> plain[] = {
            {"isolateLayers", "select.isolateLayers"}, {"CropPhotosAuto0001", "file.automate.cropAndStraightenPhotos"},
            {"placedLayerUpdateAllModified", "layer.smartObjects.updateAllModifiedContent"}, {"placedLayerConvertToEmbedded", "layer.smartObjects.convertToEmbedded"},
            {"artboardFromLayerGroupEvent", "layer.new.artboardFromGroup"}, {"placedLayerEditContents", "layer.smartObjects.editContents"},
            {"updatePlacedLayer", "layer.smartObjects.updateModifiedContent"}, {"imageStackConvertSmartObject", "layer.smartObjects.stackMode.none"}};
        for (const auto& [name, command] : plain) {
            const auto step = event(name, {});
            QCOMPARE(QString::fromStdString(step.command), QLatin1String(command));
            QVERIFY2(same(step, name), name);
        }
        for (int k = 0; k < 5; ++k) QCOMPARE(QString::fromStdString(event(plain[k].first, onTarget()).command), QLatin1String(plain[k].second));
        QVERIFY(kept(event("isolateLayers", named("Lyr ", "Fond")))); // un autre calque que l'actif
        // Le plan de travail avec ses réglages reste gardé
        QVERIFY(kept(event("artboardFromLayerGroupEvent", std::move(onTarget().with("artboard", Value::obj(Descriptor("artboard")))))));
        const auto mask = event("removeLayerMask", {});
        QCOMPARE(QString::fromStdString(mask.command), QStringLiteral("layer.layerMask.delete"));

        MainWindow w;
        w.newDocument(20, 10, true);
        Session* s = w.currentSession();
        w.command(QStringLiteral("layer.layerMask.hideAll"))->trigger();
        QVERIFY(s->doc().activeLayer()->mask);
        QVERIFY(w.findChild<ActionsPanel*>()->playSteps({mask}));
        QVERIFY(!s->doc().activeLayer()->mask);
    }

    // Rogner d'un .atn : le choix et les côtés ; refusé sur un arrière-plan visible s'il part des pixels transparents
    void trimStep()
    {
        const auto trim = [](const char* basis, bool left) {
            return event("trim", std::move(Descriptor().with("trimBasedOn", Value::enumeration("trimBasedOn", basis)).with("Top ", Value::boolean(true)).with("Btom", Value::boolean(true)).with("Left", Value::boolean(left)).with("Rght", Value::boolean(true))));
        };
        const auto step = trim("Trns", false);
        QCOMPARE(QString::fromStdString(step.command), QStringLiteral("image.trim"));
        QVERIFY(same(step, "trimBasedOn"));
        QCOMPARE(event("trim", {}).values, (std::vector<std::string>{"b:1", "b:0", "b:0", "b:1", "b:1", "b:1", "b:1"}));
        QVERIFY(kept(trim("autre", true)));
        MainWindow w;
        w.show();
        w.newDocument(40, 30, false);
        Session* s = w.currentSession();
        s->doc().activeLayer()->pixels.fillRect({10, 5, 20, 10}, {200, 40, 20, 255});
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel->playSteps({step}));
        QCOMPARE(s->doc().bounds(), (img::Rect{0, 0, 30, 10}));
        w.newDocument(40, 30, true);
        s = w.currentSession();
        s->doc().activeLayer()->pixels.fillRect({10, 5, 20, 10}, {200, 40, 20, 255});
        QVERIFY(s->trimTransparentRefused());
        panel->playSteps({step});
        QCOMPARE(s->doc().bounds(), (img::Rect{0, 0, 40, 30}));
        QVERIFY(panel->playSteps({trim("topLeftPixelColor", true)}));
        QCOMPARE(s->doc().bounds(), (img::Rect{0, 0, 20, 10}));
        // Relevée dans la boîte, l'étape s'écrit aussi pour Photoshop
        QVERIFY(same(trim("bottomRightPixelColor", true), "bottomRightPixelColor"));
    }

    // Supprimer la frange et Mise à l'échelle des effets
    void defringeAndScaleSteps()
    {
        const auto fringe = event("defringe", std::move(Descriptor().with("Wdth", Value::unit("#Pxl", 3))));
        QCOMPARE(QString::fromStdString(fringe.command), QStringLiteral("layer.matting.defringe"));
        QCOMPARE(numbers(fringe.values), (QList<double>{3}));
        QVERIFY(same(fringe, "Dfrg"));
        QVERIFY(kept(event("defringe", std::move(Descriptor().with("Wdth", Value::unit("#Pxl", 400))))));
        const auto scaled = [](double v) { return event("scaleEffectsEvent", std::move(Descriptor().with("Scl ", Value::unit("#Prc", v)))); };
        const auto twice = scaled(200);
        QCOMPARE(QString::fromStdString(twice.command), QStringLiteral("layer.layerStyle.scaleEffects"));
        QVERIFY(same(twice, "scaleEffectsEvent"));
        for (const double v : {0., 1001., 12.5}) QVERIFY(kept(scaled(v)));

        MainWindow w;
        w.show();
        w.newDocument(40, 30, false);
        Session* s = w.currentSession();
        s->doc().activeLayer()->pixels.fillRect({10, 5, 20, 10}, {200, 40, 20, 255});
        img::LayerStyle style;
        style.items.emplace_back().kind = img::FxKind::Stroke;
        style.items.back().size = 4;
        s->setLayerStyle(0, style, QStringLiteral("Style"));
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel->playSteps({twice}));
        QCOMPARE(double(s->doc().layer(0).style->items.front().size), 8.);
        // Relevée dans la boîte : l'aperçu n'en est pas un réglage
        std::vector<std::string> values, details;
        QTimer::singleShot(200, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("effectsScale"))->setValue(200);
            ActionsPanel::captureDialog(dlg, values, details);
            dlg->reject();
        });
        w.command(QStringLiteral("layer.layerStyle.scaleEffects"))->trigger();
        QCOMPARE(values, twice.values);
    }

    // Mode d'empilement : la classe du module le dit, non son nom traduit (PhotoCraft 05d3c0bf27)
    void stackModeSteps()
    {
        const std::pair<const char*, const char*> modes[] = {{"entr", "entropy"}, {"kurt", "kurtosis"}, {"maxx", "maximum"}, {"avrg", "mean"}, {"medn", "median"},
            {"minn", "minimum"}, {"rang", "range"}, {"skew", "skewness"}, {"stdv", "standardDeviation"}, {"summ", "summation"}, {"vari", "variance"}};
        MainWindow w;
        for (const auto& [code, mode] : modes) {
            const auto step = event("applyImageStackPluginRenderer", std::move(Descriptor().with("imageStackPlugin", stackClass(code)).with("Nm  ", Value::str("Peu importe"))));
            QCOMPARE(QString::fromStdString(step.command), QStringLiteral("layer.smartObjects.stackMode.") + QLatin1String(mode));
            QVERIFY(w.command(QString::fromStdString(step.command)));
            QVERIFY(same(step, code));
        }
        QVERIFY(kept(event("applyImageStackPluginRenderer", std::move(Descriptor().with("imageStackPlugin", stackClass("xxxx")).with("Nm  ", Value::str("X"))))));
        w.newDocument(20, 10, true);
        Session* s = w.currentSession();
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        QVERIFY(s->doc().activeLayer()->smart);
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel->playSteps({event("applyImageStackPluginRenderer", std::move(Descriptor().with("imageStackPlugin", stackClass("medn")).with("Nm  ", Value::str("Median"))))}));
        QVERIFY(s->doc().activeLayer()->smart->stackMode == img::StackStat::Median);
        QVERIFY(panel->playSteps({event("imageStackConvertSmartObject", {})}));
        QVERIFY(!s->doc().activeLayer()->smart->stackMode);
    }

    // Lier et Délier disent l'état voulu : rejouée, l'étape ne bascule pas (PhotoCraft 5881923406)
    void linkSteps()
    {
        const auto link = event("linkSelectedLayers", onTarget()), unlink = event("unlinkSelectedLayers", onTarget());
        QVERIFY(!kept(link) && !kept(unlink) && same(link, "linkSelectedLayers") && same(unlink, "unlinkSelectedLayers"));
        MainWindow w;
        w.newDocument(20, 10, true);
        Session* s = w.currentSession();
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(refused(panel, link)); // un seul calque
        s->addLayer();
        s->addLayer();
        s->setLayerSelection({0, 1}, 1);
        QVERIFY(refused(panel, unlink)); // aucun lien
        QVERIFY(panel->playSteps({link}));
        QVERIFY(s->selectedLayersLinked());
        QVERIFY(panel->playSteps({link}));
        QVERIFY(s->selectedLayersLinked());
        s->setLayerSelection({0, 1, 2}, 1); // le troisième n'est pas lié
        QVERIFY(panel->playSteps({unlink}));
        for (int i = 0; i < 3; ++i) QCOMPARE(s->doc().layer(i).link, 0u);
        // Le menu enregistre l'état, non la bascule
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Liens"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        w.command(QStringLiteral("layer.linkLayers"))->trigger();
        w.command(QStringLiteral("layer.linkLayers"))->trigger();
        panel->stop();
        const auto steps = panel->sets().back().actions.back().steps;
        QCOMPARE(steps.size(), size_t(2));
        QCOMPARE(steps[0].values, link.values);
        QCOMPARE(steps[1].values, unlink.values);
    }

    // Un bouton de verrou, et une composition de calques par son nom
    void lockAndCompSteps()
    {
        const auto lock = event("applyLocking", std::move(onTarget().with("layerLocking", Value::obj(std::move(Descriptor("layerLocking").with("protectPosition", Value::boolean(true)))))));
        QVERIFY(!kept(lock));
        QVERIFY(kept(event("applyLocking", onTarget())));
        QVERIFY(kept(event("applyLocking", std::move(onTarget().with("layerLocking", Value::obj(std::move(Descriptor("layerLocking").with("autre", Value::boolean(true)))))))));
        const auto comp = event("applyComp", named("compsClass", "Un"));
        QVERIFY(!kept(comp) && same(comp, "applyComp"));
        QVERIFY(kept(event("applyComp", named("Lyr ", "Un"))));

        MainWindow w;
        w.newDocument(20, 10, true);
        Session* s = w.currentSession();
        s->addLayer();
        auto* panel = w.findChild<ActionsPanel*>();
        s->doc().activeLayer()->locks = img::LockPixels;
        QVERIFY(panel->playSteps({lock}));
        QCOMPARE(int(s->doc().activeLayer()->locks), int(img::LockPixels | img::LockPosition)); // les autres verrous restent
        QVERIFY(refused(panel, comp)); // aucune de ce nom
    }

    // Calques vidéo : images restaurées ou rechargées, vidéo modifiée montrée ou non, métrage par son chemin local seul (PhotoCraft 118b18fbc6)
    void videoSteps()
    {
        for (const char* name : {"restoreFrame", "restoreAllFrames", "reloadFrame"}) {
            const auto step = event(name, {});
            QCOMPARE(QString::fromStdString(step.command), QStringLiteral("layer.videoLayers.") + QLatin1String(name));
            QVERIFY2(same(step, name), name);
        }
        const auto show = event("showAlteredVideo", {}), hide = event("hideAlteredVideo", {});
        QVERIFY(!kept(show) && !kept(hide) && same(show, "showAlteredVideo") && same(hide, "hideAlteredVideo"));
        const auto footage = [](const char* name, const QString& path) {
            Value v;
            v.type = Value::Type::Path;
            v.raw.assign({'t', 'x', 't', 'u'});
            const auto count = static_cast<uint32_t>(path.size() + 1);
            for (const uint32_t n : {12 + 2 * count, count})
                for (int k = 0; k < 4; ++k) v.raw.push_back(static_cast<uint8_t>(n >> 8 * k));
            for (const QChar c : path + QChar(0)) v.raw.push_back(static_cast<uint8_t>(c.unicode())), v.raw.push_back(static_cast<uint8_t>(c.unicode() >> 8));
            return event(name, std::move(Descriptor().with("null", v)));
        };
        for (const QString& path : {QStringLiteral("//serveur/partage/clip.gif"), QStringLiteral("\\\\serveur\\clip.gif"), QStringLiteral("clip.gif"), QStringLiteral("C:\\clip.gif"),
                                    QStringLiteral("/tmp/clip.gif") + QChar(0) + QStringLiteral("suite")})
            QVERIFY2(kept(footage("addVideoLayer", path)) && kept(footage("replaceFootage", path)), qPrintable(path));

        QTemporaryDir dir;
        const auto picture = [&](const char* name, QColor color) {
            QImage image(20, 10, QImage::Format_RGB32);
            image.fill(color);
            const QString path = dir.filePath(QLatin1String(name));
            image.save(path);
            return path;
        };
        const QString red = picture("rouge 1.png", Qt::red), blue = picture("bleu é 1.png", Qt::blue);
        const auto add = footage("addVideoLayer", red), replace = footage("replaceFootage", blue);
        QVERIFY(!kept(add) && !kept(replace) && same(add, "addVideoLayer") && same(replace, "replaceFootage"));
        MainWindow w;
        w.newDocument(20, 10, true);
        Session* s = w.currentSession();
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel->playSteps({add}));
        QVERIFY(img::isVideo(*s->doc().activeLayer()));
        QCOMPARE(int(s->doc().activeLayer()->pixelAt(5, 5).r), 255);
        QVERIFY(panel->playSteps({replace}));
        QCOMPARE(int(s->doc().activeLayer()->pixelAt(5, 5).b), 255);
        QVERIFY(panel->playSteps({hide}));
        QVERIFY(!s->doc().activeLayer()->video->showAltered);
        QVERIFY(panel->playSteps({hide})); // l'état demandé, non une bascule
        QVERIFY(!s->doc().activeLayer()->video->showAltered);
        QVERIFY(panel->playSteps({show}));
        QVERIFY(s->doc().activeLayer()->video->showAltered);
        QVERIFY(refused(panel, footage("addVideoLayer", dir.filePath(QStringLiteral("absent.png")))));
    }
};

static const UiTestsIn<UiTest427Fichiers> registered;
#include "test_427_fichiers.moc"

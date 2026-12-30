#include "common.h"

#include "camerarawdialog.h"
#include "../rawfixture.h"
#include "savewebdialog.h"
#include "spellingdialog.h"
#include "optionsbar.h"
#include "propertiespanel.h"
#include "actionspanel.h"
#include "core/psd/atn.h"
#include "core/base64.h"
#include "core/artboard.h"
#include "core/smartobject.h"
#include "core/psd/descriptor.h"

// Évènements de Photoshop gardés jusque-là sans être joués : vingtième passage
class UiTest431Fichiers : public UiTests {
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
    // Lue d'un .atn, l'étape se réécrit sous le même nom d'évènement et se relit telle quelle
    static bool same(const img::ActionStep& s, const char* name)
    {
        QByteArray file;
        img::ActionStep fresh = s;
        fresh.photoshop.clear(); // écrite d'après ses réglages, non recopiée
        const auto back = through(fresh, &file);
        return back && back->command == s.command && back->values == s.values && file.contains(name);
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

    // Un fichier tel que Photoshop l'écrit
    static Value file(const QString& path)
    {
        Value v;
        v.type = Value::Type::Path;
        v.raw.assign({'t', 'x', 't', 'u'});
        const auto count = static_cast<uint32_t>(path.size() + 1);
        for (const uint32_t n : {12 + 2 * count, count})
            for (int k = 0; k < 4; ++k) v.raw.push_back(static_cast<uint8_t>(n >> 8 * k));
        for (const QChar c : path + QChar(0)) v.raw.push_back(static_cast<uint8_t>(c.unicode())), v.raw.push_back(static_cast<uint8_t>(c.unicode() >> 8));
        return v;
    }
    static QString picture(const QTemporaryDir& dir, const char* name, int w, int h, QColor color)
    {
        QImage image(w, h, QImage::Format_RGB32);
        image.setDotsPerMeterX(2835), image.setDotsPerMeterY(2835); // 72 ppp : posée à sa taille
        image.fill(color);
        const QString path = dir.filePath(QLatin1String(name));
        return image.save(path) ? path : QString();
    }
    // Ce qui ne se lit pas comme un fichier local entier
    static QStringList elsewhere()
    {
        return {QStringLiteral("//serveur/partage/a.png"), QStringLiteral("\\\\serveur\\a.png"), QStringLiteral("a.png"), QStringLiteral("C:\\a.png"), QStringLiteral("/tmp/a.png") + QChar(0) + QStringLiteral("suite")};
    }
    static std::vector<img::ActionStep> recorded(ActionsPanel* panel, const std::function<void()>& work)
    {
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Relevé"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        work();
        panel->stop();
        return panel->sets().back().actions.back().steps;
    }
    static img::atn::Op op(const img::ActionStep& s)
    {
        const auto all = img::atn::ops(s.values);
        return all.size() == 1 ? all.front() : img::atn::Op{};
    }
    static Descriptor board(int type, double r, double g, double b)
    {
        Descriptor color("RGBC");
        color.with("Rd  ", Value::dbl(r)).with("Grn ", Value::dbl(g)).with("Bl  ", Value::dbl(b));
        Descriptor d("artboard");
        d.with("guideIDs", Value::listOf({})).with("artboardPresetName", Value::str("iPhone X")).with("Clr ", Value::obj(std::move(color))).with("artboardBackgroundType", Value::integer(type));
        return d;
    }

    // Une référence à plusieurs éléments : une action, puis son ensemble
    static Value actionRef(const char* action, const char* set = nullptr)
    {
        img::psd::Writer raw;
        raw.u32(set ? 2 : 1);
        for (const auto& [cls, name] : {std::pair{"Actn", action}, std::pair{"ASet", set}}) {
            if (!name) continue;
            raw.tag("name");
            raw.u32(1);
            raw.u16(0);
            id(raw, cls);
            raw.u32(static_cast<uint32_t>(std::strlen(name) + 1));
            for (const char* c = name; *c; ++c) raw.u16(static_cast<uint8_t>(*c));
            raw.u16(0);
        }
        Value v;
        v.type = Value::Type::Reference;
        v.raw = raw.out;
        return v;
    }
    static Descriptor onlyIf(const char* condition) { return std::move(Descriptor().with("null", Value::enumeration("Cndt", condition))); }
    static img::ActionStep command(const char* id)
    {
        img::ActionStep s;
        s.command = id;
        return s;
    }
    static Value web(const char* format, const std::function<void(Descriptor&)>& more = {})
    {
        Descriptor u("SaveForWeb");
        u.with("Op  ", Value::enumeration("SWOp", "OpSa")).with("Fmt ", Value::enumeration("IRFm", format));
        if (more) more(u);
        return Value::obj(std::move(u));
    }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // Insérer une condition : l'action de la branche qui vaut se joue, l'autre non ; sans branche, rien (PhotoCraft actions.conditional)
    void conditionalStep()
    {
        const auto step = event("conditional", std::move(onlyIf("landscape").with("then", actionRef("Paysage", "Ensemble")).with("else", actionRef("Portrait"))));
        QVERIFY(!kept(step) && same(step, "conditional"));
        const auto c = img::atn::conditional(op(step));
        QVERIFY(c);
        QCOMPARE(c->then, img::atn::joined("Paysage", "Ensemble"));
        QCOMPARE(c->otherwise, img::atn::joined("Portrait", ""));
        QVERIFY(kept(event("conditional", std::move(onlyIf("inconnue").with("then", actionRef("Paysage"))))));
        QCOMPARE(recorder::label(op(step)), ActionsPanel::tr("Si"));
        QCOMPARE(recorder::details(op(step)).size(), 3);
        MainWindow w;
        auto* panel = w.findChild<ActionsPanel*>();
        panel->setSets({{"Ensemble", {{.name = "Paysage", .steps = {command("image.adjustments.invert")}}, {.name = "Portrait", .steps = {command("select.all")}}}}});
        w.newDocument(20, 10, true);
        Session* wide = w.currentSession();
        QVERIFY(panel->playSteps({step}));
        QCOMPARE(wide->doc().activeLayer()->pixelAt(5, 5), (img::Rgba8{0, 0, 0, 255}));
        QVERIFY(!wide->doc().hasSelection());
        w.newDocument(10, 20, true);
        QVERIFY(panel->playSteps({step}));
        QVERIFY(w.currentSession()->doc().hasSelection());
        const auto silent = event("conditional", std::move(onlyIf("never").with("then", actionRef("Absente"))));
        QVERIFY(panel->playSteps({silent}));
        QVERIFY(refused(panel, event("conditional", std::move(onlyIf("always").with("then", actionRef("Absente"))))));
    }

    // Une action désignée par son rang dans un ensemble, lui-même dit par son nom ou son rang : elle est cherchée au moment de jouer.
    // Un rang sans ensemble et un identifiant, que Photoshop redonne à chaque séance, restent gardés
    void actionsByRank()
    {
        using namespace img::atn;
        struct Part {
            const char *form, *cls;
            uint32_t number;
            const char* name = "";
        };
        const auto target = [](const std::vector<Part>& parts) {
            img::psd::Writer raw;
            raw.u32(static_cast<uint32_t>(parts.size()));
            for (const Part& p : parts) {
                raw.tag(p.form), raw.u32(1), raw.u16(0), id(raw, p.cls);
                if (std::string_view(p.form) == "name") img::psd::writeUnicode(raw, p.name, true);
                else raw.u32(p.number);
            }
            Value v;
            v.type = Value::Type::Reference;
            v.raw = raw.out;
            return v;
        };
        const auto step = event("conditional", std::move(onlyIf("landscape").with("then", target({{"indx", "Actn", 2}, {"name", "ASet", 0, "Ensemble"}})).with("else", target({{"indx", "Actn", 1}, {"indx", "ASet", 2}}))));
        QVERIFY(!kept(step) && same(step, "conditional"));
        const QString said = recorder::details(img::atn::op(step.values).value()).join(QLatin1Char('|'));
        QVERIFY2(said.contains(QStringLiteral("Alors : n° 2 de l'ensemble « Ensemble »")) && said.contains(QStringLiteral("Sinon : n° 1 de l'ensemble n° 2")), qPrintable(said));
        for (const auto& parts : {std::vector<Part>{{"indx", "Actn", 2}}, std::vector<Part>{{"Idnt", "Actn", 2}, {"name", "ASet", 0, "Ensemble"}}, std::vector<Part>{{"indx", "Actn", 0}, {"name", "ASet", 0, "Ensemble"}}})
            QVERIFY(kept(event("conditional", std::move(onlyIf("always").with("then", target(parts))))));
        std::vector<img::ActionSet> sets{{"Ensemble", {{.name = "Autre"}, {.name = "Large", .steps = {command("image.adjustments.invert")}}, {.name = "Appel", .steps = {step}}}},
                                         {"Second", {{.name = "Haute", .steps = {command("select.all")}}}}};
        MainWindow w;
        auto* panel = w.findChild<ActionsPanel*>();
        panel->setSets(sets);
        w.newDocument(20, 10, true);
        QVERIFY(panel->playSteps({step}));
        QCOMPARE(w.currentSession()->doc().activeLayer()->pixelAt(5, 5), (img::Rgba8{0, 0, 0, 255}));
        w.newDocument(10, 20, true);
        QVERIFY(panel->playSteps({step}));
        QVERIFY(w.currentSession()->doc().hasSelection());
        QVERIFY(refused(panel, event("conditional", std::move(onlyIf("always").with("then", target({{"indx", "Actn", 9}, {"name", "ASet", 0, "Ensemble"}}))))));
        // Renommer l'action laisse le rang ; renommer l'ensemble qu'il nomme le suit ; un droplet emporte les noms
        renameAction(sets, {0, 1}, "Vaste");
        renameSet(sets, 0, "Neuf");
        const auto now = *conditional(*img::atn::op(sets[0].actions[2].steps[0].values));
        QCOMPARE(now.then, joined(std::string(1, kRankMark) + "2", "Neuf"));
        QCOMPARE(now.otherwise, joined(std::string(1, kRankMark) + "1", std::string(1, kRankMark) + "2"));
        const auto taken = *conditional(*img::atn::op(carried(sets, {0, 2}).action.steps[0].values));
        QCOMPARE(taken.then, joined("Vaste", "Neuf"));
        QCOMPARE(taken.otherwise, joined("Haute", "Second"));
    }

    // Le filtre Camera Raw d'une action, tel que Photoshop l'écrit : le vignettage, ses deux clés de plus, et son paramètre prédéfini
    // s'il redit les mêmes réglages (PhotoCraft #6745)
    void cameraRawStep()
    {
        const auto said = [](int amount, const char* more = "", int style = 1) {
            const std::string preset = "<x:xmpmeta><crs:Preset><rdf:Description crs:Name=\"V\" crs:Amount=\"1\"><crs:Parameters\n crs:Version=\"17.1\"\n crs:ProcessVersion=\"15.4\"\n crs:PostCropVignetteAmount=\"" +
                                       std::to_string(amount) + "\"\n crs:PostCropVignetteStyle=\"1\"\n crs:OverrideLookVignette=\"True\"" + more + "/></rdf:Description></crs:Preset></x:xmpmeta>";
            Descriptor d;
            d.with("CrVe", Value::str("17.1")).with("PrVN", Value::integer(6)).with("PrVe", Value::integer(251920384)).with("PCVA", Value::integer(-80)).with("PCVM", Value::integer(10));
            return std::move(d.with("PCVS", Value::integer(style)).with("PCVH", Value::integer(30)).with("Pset", Value::str(preset)));
        };
        const auto step = event("Adobe Camera Raw Filter", said(-80));
        QCOMPARE(step.command, std::string("filter.cameraRaw"));
        QVERIFY(step.hasDialog && !step.dialog && step.values.size() == 1);
        const img::CameraRaw p = CameraRawDialog::decode(QString::fromStdString(step.values[0].substr(2)));
        QCOMPARE(p.vignetteAmount, -80.f);
        QCOMPARE(p.vignetteMidpoint, 10.f);
        QCOMPARE(p.vignetteHighlights, 30.f);
        // Un paramètre prédéfini qui dit autre chose, ou un réglage que l'étape n'a pas : gardée sans être jouée
        QVERIFY(kept(event("Adobe Camera Raw Filter", said(-20))));
        QVERIFY(kept(event("Adobe Camera Raw Filter", said(-80, " crs:Dehaze=\"10\""))));
        QVERIFY(kept(event("Adobe Camera Raw Filter", said(-80, "", 4))));
        MainWindow w;
        w.newDocument(60, 40, true);
        QVERIFY(w.findChild<ActionsPanel*>()->playSteps({step}));
        const img::Layer& l = *w.currentSession()->doc().activeLayer();
        QVERIFY(l.pixelAt(0, 0).r < 150 && l.pixelAt(30, 20).r > l.pixelAt(0, 0).r + 60);
    }

    // Chaque condition, vue du document et du calque actifs ; sans document, « toujours » seulement
    void conditions()
    {
        using img::atn::holds;
        QVERIFY(holds("always", nullptr, false) && !holds("isOpen", nullptr, false) && !holds("isVisible", nullptr, true));
        MainWindow w;
        w.newDocument(20, 10, true);
        Session* s = w.currentSession();
        const auto now = [&](const char* c) { return holds(c, &s->doc(), s->isModified()); };
        for (const char* c : {"always", "isOpen", "landscape", "modeIsRGB", "depth8", "isBackground", "isLocked", "isVisible"}) QVERIFY2(now(c), c);
        for (const char* c : {"never", "square", "portrait", "modeIsLab", "depth16", "depth32", "unsaved", "hasSelection", "hasLayers", "hasAlphaChannels", "isPixelLayer", "isTypeLayer", "hasEffects", "hasPixelMask", "inconnue"})
            QVERIFY2(!now(c), c);
        // Photoshop dit hasLayers « Lyrs »
        const auto step = event("conditional", onlyIf("Lyrs"));
        QCOMPARE(img::atn::conditional(op(step))->condition, std::string("hasLayers"));
        QVERIFY(same(step, "conditional"));
        s->addLayer();
        s->selectAll();
        for (const char* c : {"hasLayers", "isPixelLayer", "unsaved", "hasSelection"}) QVERIFY2(now(c), c);
        QVERIFY(!now("isBackground") && !now("isLocked"));
        w.command(QStringLiteral("layer.layerMask.revealAll"))->trigger();
        QVERIFY(now("hasPixelMask") && !now("hasVectorMask"));
        s->doc().layer(s->doc().active()).visible = false;
        QVERIFY(!now("isVisible"));
    }

    // Renommer une action ou un ensemble : les deux branches suivent, et un droplet les emporte (PhotoCraft replacement.rs)
    void conditionalFollowsRenames()
    {
        using namespace img::atn;
        const auto call = [](const std::string& then, const std::string& otherwise) {
            img::ActionStep s{.command = img::kActionPhotoshopStep};
            s.values = {value(conditionalOp({"always", then, otherwise}))};
            return s;
        };
        std::vector<img::ActionSet> sets{{"E", {{.name = "A", .steps = {}}, {.name = "B", .steps = {call(joined("A", ""), joined("A", "E"))}}}}};
        const auto now = [&] { return *conditional(*img::atn::op(sets[0].actions[1].steps[0].values)); };
        renameAction(sets, {0, 0}, "Neuve");
        QCOMPARE(now().then, joined("Neuve", ""));
        QCOMPARE(now().otherwise, joined("Neuve", "E"));
        renameSet(sets, 0, "F");
        QCOMPARE(now().then, joined("Neuve", ""));
        QCOMPARE(now().otherwise, joined("Neuve", "F"));
        const auto taken = carried(sets, {0, 1});
        QCOMPARE(taken.library.size(), size_t(1));
        QCOMPARE(taken.library[0].actions.size(), size_t(1));
        const auto packed = *conditional(*img::atn::op(taken.action.steps[0].values));
        QCOMPARE(packed.then, joined("Neuve", "F"));
        QCOMPARE(packed.otherwise, joined("Neuve", "F"));
    }

    // Enregistrer les mesures : la commande (PhotoCraft recordMeasurements)
    void recordMeasurementsStep()
    {
        const auto step = event("recordMeasurements", onTarget());
        QCOMPARE(step.command, std::string("image.analysis.recordMeasurements"));
        QVERIFY(same(step, "recordMeasurements"));
        QVERIFY(kept(event("recordMeasurements", std::move(onTarget().with("Nm  ", Value::str("x"))))));
    }

    // Créer des images d'animation d'après les calques : lue éteinte, l'action continue (PhotoCraft)
    void framesFromLayersStep()
    {
        const auto step = event("animationFramesFromLayers", Descriptor());
        QVERIFY(kept(step) && !step.enabled);
        MainWindow w;
        w.newDocument(20, 10, true);
        QVERIFY(w.findChild<ActionsPanel*>()->playSteps({step, command("select.all")}));
        QVERIFY(w.currentSession()->doc().hasSelection());
    }

    // Vérifier l'orthographe : l'étape rouvre sa boîte avec « Vérifier tous les calques », et le relevé la rend (PhotoCraft spellCheck)
    void checkSpellingStep()
    {
        const auto wanted = [](bool all, const char* key = "checkAll") {
            img::psd::Writer raw;
            raw.u32(2);
            raw.tag("prop"), raw.u32(1), raw.u16(0), id(raw, "Prpr"), id(raw, "spellCheck");
            raw.tag("Enmr"), raw.u32(1), raw.u16(0), id(raw, "TxLr"), id(raw, "Ordn"), id(raw, "Al  ");
            Value ref;
            ref.type = Value::Type::Reference;
            ref.raw = raw.out;
            return std::move(Descriptor().with("null", std::move(ref)).with("Usng", Value::obj(std::move(Descriptor("spellCheck").with(key, Value::boolean(all))))));
        };
        const auto step = event("spellCheck", wanted(true));
        QCOMPARE(step.command, std::string("edit.checkSpelling"));
        QVERIFY(same(step, "spellCheck") && same(event("spellCheck", wanted(false)), "spellCheck"));
        QVERIFY(kept(event("spellCheck", wanted(true, "autre"))) && kept(event("spellCheck", std::move(onTarget().with("Usng", Value::obj(Descriptor("spellCheck")))))));
        MainWindow w;
        w.newDocument(200, 60, true);
        Session* s = w.currentSession();
        img::TextContent t;
        t.text = "zzkqx bonjour";
        s->newTextLayer(t);
        auto* panel = w.findChild<ActionsPanel*>();
        std::optional<bool> seen;
        const auto closing = [&](bool click) {
            QTimer::singleShot(0, &w, [&seen, click] {
                auto* box = qobject_cast<SpellingDialog*>(QApplication::activeModalWidget());
                if (!box) return;
                auto* all = box->findChild<QCheckBox*>(QStringLiteral("spellingAllLayers"));
                if (click) all->click();
                seen = all->isChecked();
                box->reject(); // Échap
            });
        };
        img::ActionStep shown = step;
        shown.dialog = true;
        closing(false);
        QVERIFY(panel->playSteps({shown}));
        QVERIFY(seen && *seen);
        seen.reset();
        QVERIFY(panel->playSteps({step})); // sans sa boîte : rien ne s'ouvre
        QVERIFY(!seen);
        const auto steps = recorded(panel, [&] {
            closing(true);
            w.command(QStringLiteral("edit.checkSpelling"))->trigger();
        });
        QCOMPARE(steps.size(), size_t(1));
        QCOMPARE(steps[0].values, (std::vector<std::string>{"x:allLayers=0"}));
        QVERIFY(steps[0].dialog && same(steps[0], "spellCheck"));
    }

    // Enregistrer pour le web : le fichier ou le dossier, le format et les réglages que dit Photoshop (PhotoCraft export_from)
    void saveForWebStep()
    {
        QTemporaryDir dir;
        const QString to = dir.filePath(QStringLiteral("sortie.jpg"));
        const auto jpeg = event("export", std::move(Descriptor().with("Usng", web("JPEG", [](Descriptor& u) {
            u.with("Qlty", Value::integer(80)).with("Prgr", Value::boolean(true)).with("Mtt ", Value::boolean(true)).with("MttR", Value::integer(10)).with("MttG", Value::integer(200)).with("MttB", Value::integer(30));
        })).with("In  ", file(to))));
        QVERIFY(!kept(jpeg) && same(jpeg, "Expr"));
        const auto w1 = img::atn::webExport(op(jpeg));
        QVERIFY(w1 && w1->settings.format == img::web::Format::Jpeg && w1->settings.progressive && !w1->folder);
        QCOMPARE(w1->settings.quality, 80);
        QCOMPARE(w1->settings.matte, std::optional(img::Rgb8{10, 200, 30}));
        QVERIFY(kept(event("export", std::move(Descriptor().with("Usng", web("JPEG"))))));                       // sans destination
        QVERIFY(kept(event("export", std::move(Descriptor().with("Usng", web("XXXX")).with("In  ", file(to))))));  // format inconnu
        for (const QString& bad : elsewhere()) QVERIFY(kept(event("export", std::move(Descriptor().with("Usng", web("PN24")).with("In  ", file(bad))))));

        QSettings().setValue(QStringLiteral("saveForWeb/quality"), 5); // les réglages de la dernière fois ne comptent pas
        MainWindow w;
        w.newDocument(20, 10, false);
        Session* s = w.currentSession();
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel->playSteps({jpeg}));
        QImage out(to);
        QCOMPARE(out.size(), QSize(20, 10));
        const QColor c = out.pixelColor(5, 5); // vide : le cache
        QVERIFY2(std::abs(c.red() - 10) < 6 && std::abs(c.green() - 200) < 6 && std::abs(c.blue() - 30) < 6, qPrintable(c.name()));
        QCOMPARE(QSettings().value(QStringLiteral("saveForWeb/quality")).toInt(), 5);
        // Un dossier : chaque document y garde son nom
        const auto each = event("export", std::move(Descriptor().with("Usng", web("PN8 ", [](Descriptor& u) { u.with("DIDr", Value::boolean(true)); })).with("In  ", file(dir.path()))));
        QVERIFY(!kept(each) && same(each, "Expr"));
        QVERIFY(panel->playSteps({each}));
        QVERIFY(QFileInfo(dir.filePath(QFileInfo(s->title()).completeBaseName() + QStringLiteral(".png"))).isFile());
        QVERIFY(refused(panel, event("export", std::move(Descriptor().with("Usng", web("PN24")).with("In  ", file(dir.filePath(QStringLiteral("absent/a.png"))))))));
    }

    // Une étape ne remplace jamais le fichier du document
    void saveForWebStepKeepsTheDocument()
    {
        QTemporaryDir dir;
        const QString own = picture(dir, "photo.png", 12, 8, Qt::red);
        QFile f(own);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray before = f.readAll();
        MainWindow w;
        QVERIFY(w.openFile(own));
        auto* panel = w.findChild<ActionsPanel*>();
        const auto step = [](const img::atn::WebExport& e) {
            img::ActionStep s{.command = img::kActionPhotoshopStep};
            s.values = {img::atn::value(img::atn::webOp(e))};
            return s;
        };
        QVERIFY(refused(panel, step({.path = own.toStdString()})));
        QVERIFY(refused(panel, step({.path = dir.path().toStdString(), .folder = true})));
        QFile g(own);
        QVERIFY(g.open(QIODevice::ReadOnly));
        QCOMPARE(g.readAll(), before);
    }

    // Le relevé : le nom proposé ne garde que le dossier, un autre garde le fichier ; taille et table suivent (PhotoCraft #5305)
    void recordsSaveForWeb()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.newDocument(20, 10, true);
        Session* s = w.currentSession();
        auto* panel = w.findChild<ActionsPanel*>();
        const auto save = [&](const QString& name, bool half) {
            return recorded(panel, [&, name, half] {
                QTimer::singleShot(0, &w, [&, name, half] {
                    auto* d = qobject_cast<SaveForWebDialog*>(QApplication::activeModalWidget());
                    if (!d) return;
                    img::web::Settings set = d->settings();
                    set.format = img::web::Format::Gif;
                    set.colors = 16;
                    d->setSettings(set);
                    if (half) d->setOutputSize(10, 5);
                    d->save(dir.filePath(name.isEmpty() ? QFileInfo(s->title()).completeBaseName() + QStringLiteral(".gif") : name));
                });
                w.command(QStringLiteral("file.export.saveForWebLegacy"))->trigger();
            });
        };
        auto steps = save({}, false);
        QCOMPARE(steps.size(), size_t(1));
        auto e = img::atn::webExport(op(steps[0]));
        QVERIFY(e && e->folder && e->width == 0 && e->settings.format == img::web::Format::Gif);
        QCOMPARE(e->path, dir.path().toStdString());
        QCOMPARE(e->settings.colors, 16);
        QCOMPARE(steps[0].label, ActionsPanel::tr("Enregistrer pour le web").toStdString());
        steps = save(QStringLiteral("autre.gif"), true);
        e = img::atn::webExport(op(steps.at(0)));
        QVERIFY(e && !e->folder && e->width == 10 && e->height == 5);
        QVERIFY(QFile::remove(dir.filePath(QStringLiteral("autre.gif"))));
        QVERIFY(panel->playSteps(steps));
        QCOMPARE(QImage(dir.filePath(QStringLiteral("autre.gif"))).size(), QSize(10, 5));
    }

    // Le fond d'un plan de travail, par ses Propriétés ou la barre d'options, devient une étape (PhotoCraft layer.artboard.set)
    void recordsArtboardBackground()
    {
        MainWindow w;
        w.newDocument(40, 30, false);
        Session* s = w.currentSession();
        QVERIFY(s->editLayers([](img::Document& doc) { return img::makeArtboard(doc, {0, 0, 40, 30}, img::Artboard{}, "Plan", false) >= 0; }, QStringLiteral("plan")));
        const int at = img::artboardOf(s->doc(), s->doc().active());
        QVERIFY(at >= 0);
        auto* panel = w.findChild<ActionsPanel*>();
        img::Artboard next = *s->doc().layer(at).artboard;
        next.background = img::Artboard::Background::Black;
        auto steps = recorded(panel, [&] { recorder::boardBackground(*s, next, false); });
        QCOMPARE(steps.size(), size_t(1));
        QCOMPARE(op(steps[0]).kind, img::atn::Op::Kind::BoardBackground);
        QVERIFY(same(steps[0], "editArtboardEvent"));
        QVERIFY(recorded(panel, [&] { recorder::boardBackground(*s, next, false); }).empty()); // rien n'a changé
        next.background = img::Artboard::Background::Custom;
        next.color = toToolColor(QColor(51, 102, 153));
        steps = recorded(panel, [&] { recorder::boardBackground(*s, next, true); });
        QCOMPARE(op(steps.at(0)).v, (std::array<double, 6>{double(img::Artboard::Background::Custom), 51, 102, 153, 0, 0}));
        s->undo();
        QVERIFY(s->doc().layer(at).artboard->background != img::Artboard::Background::Custom);
        QVERIFY(panel->playSteps(steps));
        QCOMPARE(s->doc().layer(at).artboard->background, img::Artboard::Background::Custom);
        QCOMPARE(toolColor(s->doc().layer(at).artboard->color).name(), QStringLiteral("#336699"));
    }

    // L'historique plein ne change plus de rang : une étape Importer y réussit quand même
    void placeStepWithFullHistory()
    {
        QTemporaryDir dir;
        const QString path = picture(dir, "a.png", 4, 4, Qt::blue);
        MainWindow w;
        w.newDocument(20, 10, true);
        Session* s = w.currentSession();
        auto* panel = w.findChild<ActionsPanel*>();
        int last = -1;
        for (int k = 0; k < 2000 && s->history().index() != last; ++k) last = s->history().index(), s->addLayer();
        QCOMPARE(s->history().index(), last); // plein
        const auto step = event("Plc ", std::move(Descriptor().with("null", file(path))));
        QVERIFY(!kept(step));
        QVERIFY(panel->playSteps({step}));
        QVERIFY(s->doc().activeLayer()->smart);
    }
};

static const UiTestsIn<UiTest431Fichiers> registered;
#include "test_431_fichiers.moc"

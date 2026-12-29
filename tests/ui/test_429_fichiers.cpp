#include "common.h"

#include "../rawfixture.h"
#include "actionspanel.h"
#include "core/psd/atn.h"
#include "core/base64.h"
#include "core/artboard.h"
#include "core/layercomps.h"
#include "core/smartobject.h"
#include "core/psd/descriptor.h"

// Évènements de Photoshop gardés jusque-là sans être joués : dix-neuvième passage
class UiTest429Fichiers : public UiTests {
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

private slots:
    // Attribuer un profil livré : les nombres restent (PhotoCraft #10603)
    void assignProfileStep()
    {
        const auto step = event("assignProfile", std::move(Descriptor().with("profile", Value::str("Display P3"))));
        QVERIFY(!kept(step) && same(step, "assignProfile"));
        QVERIFY(kept(event("assignProfile", std::move(Descriptor().with("profile", Value::str("/tmp/inconnu.icc"))))));
        MainWindow w;
        w.newDocument(20, 10, true);
        Session* s = w.currentSession();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 20, 10}, {200, 40, 20, 255});
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel->playSteps({step}));
        QCOMPARE(s->doc().color.profile, img::IccProfile::builtin("display-p3"));
        QCOMPARE(s->doc().activeLayer()->pixelAt(5, 5), (img::Rgba8{200, 40, 20, 255}));
    }

    // « GrMp » : la courbe de transfert de dégradé, sous son autre code (PhotoCraft #10603)
    void gradientMapStep()
    {
        const auto step = event("GrMp", std::move(Descriptor().with("Rvrs", Value::boolean(true))));
        const auto usual = event("GdMp", std::move(Descriptor().with("Rvrs", Value::boolean(true))));
        QCOMPARE(QString::fromStdString(step.command), QString::fromStdString(usual.command));
        QVERIFY(step.values == usual.values);
    }

    // Dispersion avec sa carte, un fichier local (PhotoCraft #10603) ; les autres formes que les quatre de la boîte sont gardées
    void displaceStep()
    {
        const auto displace = [](const QString& path, const char* fit = "StrF", const char* edge = "RptE") {
            return event("displace", std::move(Descriptor().with("HrzS", Value::integer(10)).with("VrtS", Value::integer(0)).with("DspM", Value::enumeration("DspM", fit))
                                                   .with("UndA", Value::enumeration("UndA", edge)).with("DspF", file(path))));
        };
        QTemporaryDir dir;
        const QString white = picture(dir, "blanc é.png", 40, 20, Qt::white);
        const auto step = displace(white);
        QCOMPARE(QString::fromStdString(step.command), QStringLiteral("filter.distort.displace"));
        QVERIFY(same(step, "displace"));
        QVERIFY(same(displace(white, "Tile"), "displace") && same(displace(white, "StrF", "WrpA"), "displace"));
        QVERIFY(kept(displace(white, "Autr")) && kept(displace(white, "StrF", "Autr")));
        for (const QString& path : elsewhere()) QVERIFY2(kept(displace(path)), qPrintable(path));
        MainWindow w;
        w.newDocument(40, 20, true);
        Session* s = w.currentSession();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 20, 20}, {255, 0, 0, 255});
        s->doc().activeLayer()->pixels.fillRect({20, 0, 20, 20}, {0, 0, 255, 255});
        QVERIFY(w.findChild<ActionsPanel*>()->playSteps({step}));
        int edge = 0;
        while (edge < 40 && s->doc().activeLayer()->pixelAt(edge, 10).r > 127) ++edge;
        QVERIFY2(std::abs(std::abs(edge - 20) - 10) <= 3, qPrintable(QString::number(edge)));
    }

    // Importer : aux échelles et à l'écart enregistrés, sans boîte de transformation (PhotoCraft #10603)
    void placeSteps()
    {
        const auto place = [](const QString& path, bool linked, bool posed) {
            Descriptor d;
            d.with("null", file(path)).with("FTcs", Value::enumeration("QCSt", "Qcsa"));
            if (posed)
                d.with("Ofst", Value::obj(std::move(Descriptor("Ofst").with("Hrzn", Value::unit("#Pxl", 10)).with("Vrtc", Value::unit("#Pxl", -5)))))
                    .with("Wdth", Value::unit("#Prc", 200)).with("Hght", Value::unit("#Prc", 50));
            if (linked) d.with("Lnkd", Value::boolean(true));
            return event("Plc ", std::move(d.with("Antl", Value::boolean(true))));
        };
        QTemporaryDir dir;
        const QString red = picture(dir, "rouge.png", 10, 10, Qt::red);
        for (const QString& path : elsewhere()) QVERIFY2(kept(place(path, false, false)) && kept(place(path, true, true)), qPrintable(path));
        const auto embedded = place(red, false, true), linked = place(red, true, false);
        QVERIFY(!kept(embedded) && !kept(linked) && same(embedded, "Plc ") && same(linked, "Plc "));
        MainWindow w;
        w.newDocument(60, 40, true);
        Session* s = w.currentSession();
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel->playSteps({embedded}));
        QVERIFY(!s->isTransforming());
        const auto active = [&]() -> const img::Layer& { return s->doc().layer(s->doc().active()); };
        QVERIFY(active().smart && !active().smart->linked());
        const img::Rect r = img::contentBounds(active());
        // 20 × 5 autour de (40, 15)
        QVERIFY2(r.x == 30 && r.w == 20 && std::abs(r.y - 12) <= 1 && std::abs(r.h - 5) <= 1, qPrintable(QStringLiteral("%1 %2 %3 %4").arg(r.x).arg(r.y).arg(r.w).arg(r.h)));
        QVERIFY(panel->playSteps({linked}));
        QVERIFY(active().smart && active().smart->linked());
        QCOMPARE(QString::fromStdString(active().smart->linkedPath), red);
        QCOMPARE(img::contentBounds(active()), (img::Rect{25, 15, 10, 10}));
        const int layers = s->doc().layerCount();
        QVERIFY(refused(panel, place(dir.filePath(QStringLiteral("absent.png")), false, false)));
        QCOMPARE(s->doc().layerCount(), layers);
    }

    // L'importation s'enregistre avec son fichier quand la boîte est validée, et pas si elle est annulée
    void placeRecorded()
    {
        QTemporaryDir dir;
        const QString red = picture(dir, "rouge.png", 10, 10, Qt::red);
        MainWindow w;
        w.resize(900, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(60, 40, true);
        Session* s = w.currentSession();
        auto* canvas = w.findChild<CanvasWidget*>();
        auto* panel = w.findChild<ActionsPanel*>();
        using Kind = img::atn::Op::Kind;
        for (const bool linked : {false, true}) {
            QVERIFY(recorded(panel, [&] {
                w.placeFile(linked, red);
                QVERIFY(canvas->isTransforming());
                canvas->cancelTransform();
            }).empty());
            const auto steps = recorded(panel, [&] {
                w.placeFile(linked, red);
                QVERIFY(canvas->commitTransform());
            });
            QCOMPARE(steps.size(), size_t(1));
            QVERIFY(op(steps[0]).kind == Kind::PlaceFile && op(steps[0]).v[0] == double(linked));
            QCOMPARE(QString::fromStdString(op(steps[0]).text), red);
            const int layers = s->doc().layerCount();
            QVERIFY(panel->playSteps(steps));
            QCOMPARE(s->doc().layerCount(), layers + 1);
            QVERIFY(same(steps[0], "Plc "));
        }
    }

    // Le contenu de l'objet dynamique actif : remplacé, relié, exporté, puis converti en objet lié (PhotoCraft #10603)
    void smartFileSteps()
    {
        const auto step = [](const char* name, const QString& path) {
            Descriptor d;
            const bool links = std::strcmp(name, "placedLayerConvertToLinked") == 0;
            if (links) d = onTarget();
            return event(name, std::move(d.with(links ? "Usng" : "null", file(path))));
        };
        QTemporaryDir dir;
        const QString red = picture(dir, "rouge.png", 10, 10, Qt::red), blue = picture(dir, "bleu.png", 10, 10, Qt::blue);
        const QString out = dir.filePath(QStringLiteral("sortie.png")), link = dir.filePath(QStringLiteral("lien.png"));
        const auto replace = step("placedLayerReplaceContents", blue), relink = step("placedLayerRelinkToFile", red);
        const auto save = step("placedLayerExportContents", out), convert = step("placedLayerConvertToLinked", link);
        for (const auto& [s, name] : {std::pair{replace, "placedLayerReplaceContents"}, std::pair{relink, "placedLayerRelinkToFile"}, std::pair{save, "placedLayerExportContents"},
                                      std::pair{convert, "placedLayerConvertToLinked"}}) {
            QVERIFY2(!kept(s) && same(s, name), name);
            for (const QString& path : elsewhere()) QVERIFY2(kept(step(name, path)), name);
        }
        MainWindow w;
        w.newDocument(40, 20, true);
        Session* s = w.currentSession();
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(refused(panel, replace)); // pas un objet dynamique
        QVERIFY(panel->playSteps({event("Plc ", std::move(Descriptor().with("null", file(red))))}));
        const auto active = [&]() -> const img::Layer& { return s->doc().layer(s->doc().active()); };
        QCOMPARE(int(active().pixelAt(20, 10).r), 255);
        const auto steps = recorded(panel, [&] { QVERIFY(w.replaceSmartContents(blue)); });
        QCOMPARE(steps.size(), size_t(1));
        QVERIFY(steps[0].values == replace.values);
        s->undo();
        QVERIFY(panel->playSteps({replace}));
        QCOMPARE(int(active().pixelAt(20, 10).b), 255);
        QVERIFY(panel->playSteps({save}));
        QCOMPARE(QImage(out).pixelColor(5, 5), QColor(Qt::blue));
        QVERIFY(panel->playSteps({convert}));
        QVERIFY(active().smart->linked());
        QVERIFY(QFileInfo(QString::fromStdString(active().smart->linkedPath)).isFile());
        QVERIFY(panel->playSteps({relink}));
        QCOMPARE(QString::fromStdString(active().smart->linkedPath), red);
        QCOMPARE(int(active().pixelAt(20, 10).r), 255);
    }

    // Exporter le contenu et Convertir en objet lié : une étape ne remplace ni une photo RAW, même nommée .tif ou .png, ni le fichier
    // d'un document ouvert ; elle dit pourquoi. Un autre fichier se remplace
    void smartFilesKept()
    {
        QTemporaryDir dir;
        const auto raw = bayerDng();
        const QByteArray original(reinterpret_cast<const char*>(raw.data()), qsizetype(raw.size()));
        const QString red = picture(dir, "rouge.png", 10, 10, Qt::red), opened = picture(dir, "ouvert.png", 12, 12, Qt::green), other = picture(dir, "autre.png", 12, 12, Qt::green);
        const QByteArray before = readBytes(opened);
        const QString link = dir.filePath(QStringLiteral("alias.png"));
        QVERIFY(QFile::link(opened, link)); // le même fichier sous un autre nom
        MainWindow w;
        QVERIFY(w.openFile(opened));
        w.newDocument(40, 20, true);
        Session* s = w.currentSession();
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel->playSteps({event("Plc ", std::move(Descriptor().with("null", file(red))))}));
        const auto linked = [&] { return s->doc().layer(s->doc().active()).smart->linked(); };
        const int state = s->history().index();
        QString said;
        const auto refusal = [&](const img::ActionStep& step) {
            said.clear();
            QTimer stop;
            connect(&stop, &QTimer::timeout, panel, [&] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) said = box->text() + box->informativeText(), box->reject();
            });
            stop.start(20);
            return !panel->playSteps({step});
        };
        for (const char* name : {"placedLayerExportContents", "placedLayerConvertToLinked"}) {
            const auto to = [&](const QString& path) {
                return event(name, std::move(Descriptor().with(std::strcmp(name, "placedLayerConvertToLinked") == 0 ? "Usng" : "null", file(path))));
            };
            for (const char* photo : {"photo.dng", "photo.tif", "photo.png"}) {
                const QString path = dir.filePath(QLatin1String(photo));
                QVERIFY(writeText(path, original));
                QVERIFY2(refusal(to(path)), photo);
                QVERIFY2(said.contains(QStringLiteral("photo RAW")), qPrintable(said));
                QVERIFY2(readBytes(path) == original, photo);
            }
            for (const QString& path : {opened, link}) {
                QVERIFY(refusal(to(path)));
                QVERIFY2(said.contains(QStringLiteral("document ouvert")), qPrintable(said));
                QVERIFY(readBytes(opened) == before);
            }
            QVERIFY(!linked());
            QCOMPARE(s->history().index(), state);
        }
        // Ni le fichier auquel un objet du document est lié
        const QString source = picture(dir, "source.png", 10, 10, Qt::yellow);
        const QByteArray yellow = readBytes(source);
        QVERIFY(panel->playSteps({event("Plc ", std::move(Descriptor().with("null", file(source)).with("Lnkd", Value::boolean(true))))}));
        s->setActiveLayer(s->doc().active() - 1);
        QVERIFY(s->doc().activeLayer()->smart && !linked());
        QVERIFY(refusal(event("placedLayerExportContents", std::move(Descriptor().with("null", file(source))))));
        QVERIFY2(said.contains(QStringLiteral("fichier source")), qPrintable(said));
        QVERIFY(readBytes(source) == yellow);
        // Par la boîte non plus, une photo RAW ne se remplace pas
        const QString photo = dir.filePath(QStringLiteral("photo.tif"));
        for (const bool convert : {false, true}) {
            QTimer stop;
            connect(&stop, &QTimer::timeout, panel, [] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->reject();
            });
            stop.start(20);
            QVERIFY(!(convert ? w.convertToLinked(photo) : w.exportSmartContents(photo)));
            QVERIFY(readBytes(photo) == original);
        }
        QVERIFY(panel->playSteps({event("placedLayerExportContents", std::move(Descriptor().with("null", file(other))))}));
        QCOMPARE(QImage(other).pixelColor(5, 5), QColor(Qt::red));
    }

    // Plan de travail d'après un groupe, avec son fond ; un calque ordinaire passe l'étape (PhotoCraft #14560). Puis le fond d'un
    // plan, sans toucher à son cadre
    void artboardSteps()
    {
        const auto make = event("artboardFromLayerGroupEvent", std::move(onTarget().with("artboard", Value::obj(board(4, 10, 20, 30))).with("changeBackground", Value::integer(1))));
        QVERIFY(!kept(make) && same(make, "artboardFromLayerGroupEvent"));
        const auto edit = [](int sizes) {
            Descriptor rect("classFloatRect");
            rect.with("Top ", Value::dbl(0)).with("Left", Value::dbl(0)).with("Btom", Value::dbl(500)).with("Rght", Value::dbl(300));
            Descriptor b = board(2, 255, 255, 255);
            b.with("artboardRect", Value::obj(std::move(rect)));
            return event("editArtboardEvent", std::move(onTarget().with("artboard", Value::obj(std::move(b))).with("changeSizes", Value::integer(sizes)).with("changeBackground", Value::integer(1))));
        };
        QVERIFY(!kept(edit(8)) && same(edit(8), "editArtboardEvent"));
        QVERIFY(kept(edit(1))); // le cadre change

        MainWindow w;
        w.newDocument(40, 20, false);
        Session* s = w.currentSession();
        s->doc().activeLayer()->pixels.fillRect({5, 5, 10, 10}, {200, 40, 20, 255});
        auto* panel = w.findChild<ActionsPanel*>();
        const int before = s->history().index();
        QVERIFY(panel->playSteps({make}));
        QCOMPARE(s->history().index(), before);
        QVERIFY(refused(panel, edit(8))); // aucun plan
        w.command(QStringLiteral("layer.groupLayers"))->trigger();
        QVERIFY(s->doc().activeLayer()->group);
        QVERIFY(panel->playSteps({make}));
        const auto plan = [&] { return *s->doc().activeLayer()->artboard; };
        QVERIFY(s->doc().activeLayer()->artboard.has_value());
        QVERIFY(plan().background == img::Artboard::Background::Custom);
        QCOMPARE(QString::fromStdString(plan().preset), QStringLiteral("iPhone X"));
        QCOMPARE(int(std::lround(plan().color.b)), 30);
        const img::Rect rect = plan().rect;
        QVERIFY(panel->playSteps({edit(8)}));
        QVERIFY(int(plan().background) == 1);
        QCOMPARE(plan().rect, rect);
    }

    // Une composition de calques par son rang, son identifiant ou sa place (PhotoCraft #10603)
    void compFormSteps()
    {
        const auto by = [](const char* form, uint32_t n) {
            return event("applyComp", std::move(Descriptor().with("null", reference(form, "compsClass", [n](img::psd::Writer& raw) { raw.u32(n); }))));
        };
        const auto next = [](const char* which) {
            return event("applyComp", std::move(Descriptor().with("null", reference("Enmr", "compsClass", [which](img::psd::Writer& raw) { id(raw, "Ordn"), id(raw, which); }))));
        };
        MainWindow w;
        w.newDocument(20, 10, true);
        Session* s = w.currentSession();
        auto* panel = w.findChild<ActionsPanel*>();
        uint32_t one = 0, two = 0;
        s->editLayers([&](img::Document& d) {
            one = img::newLayerComp(d, "Un", "", true, true, true);
            two = img::newLayerComp(d, "Deux", "", true, true, true);
            return true;
        }, QStringLiteral("Compositions"));
        const auto applied = [&] { return s->doc().comps.lastApplied; };
        for (const auto& step : {by("indx", 1), by("Idnt", two), next("Nxt "), next("Frst")}) QVERIFY(!kept(step) && same(step, "applyComp"));
        QVERIFY(panel->playSteps({by("indx", 1)}));
        QCOMPARE(applied(), one);
        QVERIFY(panel->playSteps({by("Idnt", two)}));
        QCOMPARE(applied(), two);
        QVERIFY(panel->playSteps({next("Nxt ")})); // la dernière appliquée
        QCOMPARE(applied(), two);
        QVERIFY(panel->playSteps({next("Frst")}));
        QCOMPARE(applied(), one);
        QVERIFY(panel->playSteps({by("indx", 9)})); // aucune à ce rang : rien
        QCOMPARE(applied(), one);
        QVERIFY(refused(panel, by("Idnt", 99999)));
    }

    // Réduire tous les groupes, lu et joué
    void collapseGroupsStep()
    {
        const auto step = event("collapseAllGroupsEvent", {});
        QVERIFY(!kept(step) && same(step, "collapseAllGroupsEvent"));
        MainWindow w;
        w.newDocument(20, 10, false);
        Session* s = w.currentSession();
        w.command(QStringLiteral("layer.groupLayers"))->trigger();
        const int g = s->doc().active();
        s->doc().layer(g).expanded = true;
        QVERIFY(w.findChild<ActionsPanel*>()->playSteps({step}));
        QVERIFY(!s->doc().layer(g).expanded);
    }
};

static const UiTestsIn<UiTest429Fichiers> registered;
#include "test_429_fichiers.moc"

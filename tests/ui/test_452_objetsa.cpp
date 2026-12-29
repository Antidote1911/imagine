#include "common.h"

#include "actionspanel.h"
#include "core/base64.h"
#include "core/color.h"
#include "core/lutexport.h"
#include "core/psd/atn.h"
#include "core/psd/csh.h"
#include "core/psd/descriptor.h"
#include "core/psd/psdstyle.h"
#include "core/shapes.h"
#include "core/smartadjustment.h"
#include "preferences.h"
#include "shapepicker.h"

#include <lcms2.h>

class UiTest452ObjetsA : public UiTests {
    Q_OBJECT
    using Descriptor = img::psd::Descriptor;
    using Value = img::psd::Value;

    static bool shown(MainWindow& w)
    {
        w.resize(1600, 900);
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }

    struct Shape {
        std::string name, id;
        img::Path path; // dans un cadre de 200 × 100
    };
    // Un fichier .csh comme Photoshop l'écrit
    static QByteArray csh(const std::vector<Shape>& shapes)
    {
        img::psd::Writer w;
        w.tag("cush");
        w.u32(2);
        w.u32(uint32_t(shapes.size()));
        for (const Shape& s : shapes) {
            const QString name = QString::fromStdString(s.name);
            w.u32(uint32_t(name.size()) + 1);
            for (const QChar c : name) w.u16(c.unicode());
            w.u16(0);
            while (w.out.size() % 4) w.u8(0);
            img::psd::Writer body;
            body.u8(uint8_t(s.id.size()));
            for (const char c : s.id) body.u8(uint8_t(c));
            for (const int v : {10, 20, 110, 220}) body.i32(v); // haut, gauche, bas, droite
            for (const uint8_t b : img::psd::writePath(s.path, 200, 100)) body.u8(b);
            while (body.out.size() % 4) body.u8(0);
            w.u32(1);
            w.u32(uint32_t(body.out.size()));
            for (const uint8_t b : body.out) w.u8(b);
        }
        return {reinterpret_cast<const char*>(w.out.data()), qsizetype(w.out.size())};
    }
    static QString file(const QTemporaryDir& dir, const QString& name, const QByteArray& bytes)
    {
        QFile f(dir.filePath(name));
        return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() ? f.fileName() : QString();
    }

    static std::optional<img::ActionStep> through(const img::ActionStep& step)
    {
        img::atn::Report report, back;
        const auto bytes = img::atn::write({{"Ensemble", {{.name = "Script", .steps = {step}}}}}, report);
        if (!report.own.empty()) return {};
        const auto sets = img::atn::read(bytes, back);
        if (sets.size() != 1 || sets[0].actions.size() != 1 || sets[0].actions[0].steps.size() != 1) return {};
        return sets[0].actions[0].steps[0];
    }
    // L'étape que donne un évènement de Photoshop, nommé
    static img::ActionStep event(const char* name, const Descriptor& d)
    {
        img::psd::Writer raw;
        for (const int b : {0, 1, 0, 0}) raw.u8(uint8_t(b));
        raw.tag("TEXT");
        for (int i = 0; i < 2; ++i) {
            raw.u32(uint32_t(std::strlen(name)));
            raw.tag(name);
        }
        raw.i32(-1);
        img::psd::writeDescriptor(raw, d);
        img::ActionStep kept{.command = img::kActionPhotoshopStep};
        kept.photoshop = img::base64Encode(raw.out);
        return through(kept).value_or(img::ActionStep{});
    }
    static bool kept(const img::ActionStep& s) { return s.command == img::kActionPhotoshopStep && s.values.empty(); }
    static Descriptor blur(const char* name, const char* id)
    {
        Descriptor d;
        d.with("Rds ", Value::unit("#Pxl", 12)).with("customShape", Value::obj(std::move(Descriptor("customShape").with("Nm  ", Value::str(name)).with("Idnt", Value::str(id)))));
        return std::move(d.with("keyOriginType", Value::integer(9)));
    }

private slots:
    // Les formes d'un fichier .csh de Photoshop : leur nom, leur identifiant, leurs proportions ; un fichier abîmé ne change rien
    // (PhotoCraft #5493)
    void customShapeFiles452()
    {
        auto& library = ShapeLibrary::instance();
        library.reset();
        const auto clean = qScopeGuard([&] { library.reset(); });
        img::Path ring = img::rectShape(0, 0, 200, 100);
        img::Path hole = img::rectShape(50, 25, 100, 50);
        hole.subpaths[0].op = img::PathOp::Subtract;
        ring.subpaths.push_back(hole.subpaths[0]);
        const QByteArray good = csh({{"$$$/Shapes/Plaque=Plaque", "id-1", img::rectShape(0, 0, 200, 100)}, {"Cœur", "id-2", ring}});
        const auto bytes = [](const QByteArray& b) { return img::psd::View(reinterpret_cast<const uint8_t*>(b.constData()), size_t(b.size())); };
        const auto read = img::psd::readCsh(bytes(good));
        QVERIFY2(read.error.empty(), read.error.c_str());
        QCOMPARE(read.shapes.size(), size_t(2));
        QCOMPARE(read.shapes[0].name, std::string("Plaque"));
        QCOMPARE(read.shapes[0].id, std::string("id-1"));
        const auto box = read.shapes[0].path.controlBounds();
        QVERIFY(box);
        for (int i = 0; i < 4; ++i) QVERIFY(std::abs((*box)[size_t(i)] - std::array{0., 25., 100., 75.}[size_t(i)]) < 0.01);
        QCOMPARE(read.shapes[1].path.subpaths.size(), size_t(2));
        QCOMPARE(int(read.shapes[1].path.subpaths[1].op), int(img::PathOp::Subtract));

        QTemporaryDir dir;
        const size_t before = library.groups().size();
        QByteArray other = good, loose = good;
        other[7] = 3;           // une autre version
        loose += '\0';          // un octet de trop
        for (const QByteArray& bad : {good.left(good.size() - 5), other, loose, QByteArray("cush"), QByteArray()}) {
            const QString path = file(dir, QStringLiteral("abîmé.csh"), bad);
            QCOMPARE(library.importFile(path), QStringLiteral("ce n'est pas un fichier de formes personnalisées"));
            QCOMPARE(library.groups().size(), before);
        }
        // Fichier › Ouvrir le reconnaît
        MainWindow w;
        QVERIFY(shown(w));
        const QString path = file(dir, QStringLiteral("Plaques.csh"), good);
        QVERIFY(w.openFile(path));
        QCOMPARE(library.groups().size(), before + 1);
        QCOMPARE(library.groups().back().name, std::string("Plaques"));
        QVERIFY(!w.currentSession());
        // Importé de nouveau : un autre groupe, d'autres noms, le même identifiant pour la même forme
        QString group;
        QCOMPARE(library.importFile(path, &group), QString());
        QCOMPARE(group, QStringLiteral("Plaques 2"));
        QCOMPARE(library.groups().back().items[0].name, std::string("Plaque 2"));
        QVERIFY(library.withId("id-1") && library.withId("id-1")->name == "Plaque");
        // Une autre forme au même identifiant : laquelle ne se devine pas
        QCOMPARE(library.importFile(file(dir, QStringLiteral("Autre.csh"), csh({{"Autre", "id-1", ring}}))), QString());
        QVERIFY(!library.withId("id-1") && library.withId("id-2") && !library.withId("") && !library.withId("Cœur"));
        // Gardées d'une séance à l'autre
        library.reload();
        QCOMPARE(library.groups().size(), before + 3);
        QVERIFY(library.withId("id-2"));
        QCOMPARE(library.withId("id-2")->path.subpaths.size(), size_t(2));
    }

    // Flou de forme d'une action de Photoshop : la forme que désigne son identifiant, jamais une autre (steps_shape_blur.rs)
    void shapeBlurShapeStep452()
    {
        auto& library = ShapeLibrary::instance();
        library.reset();
        const auto forget = [] {
            for (const char* key : {"shapeBlurRadius", "shapeBlurPreset", "shapeBlurShape"}) QSettings().remove(QStringLiteral("filter/") + QLatin1String(key));
        };
        forget();
        const auto clean = qScopeGuard([&] {
            library.reset();
            forget();
        });
        const auto step = event("shapeBlur", blur("Plaque", "id-1"));
        QCOMPARE(QString::fromStdString(step.command), QStringLiteral("filter.blur.shapeBlur"));
        const auto back = through({.command = step.command, .values = step.values});
        QVERIFY(back);
        QCOMPARE(back->values, step.values);
        // Une autre origine, un identifiant absent ou un réglage inconnu : l'étape reste gardée
        auto strange = blur("Plaque", "id-1");
        strange.with("Autre", Value::integer(1));
        QVERIFY(kept(event("shapeBlur", strange)) && kept(event("shapeBlur", blur("Plaque", ""))));

        MainWindow w;
        QVERIFY(shown(w));
        auto* panel = w.findChild<ActionsPanel*>();
        const auto quiet = qScopeGuard([&] { panel->askContinue = nullptr; });
        QStringList said;
        panel->askContinue = [&](const QString& why) {
            said << why;
            return false;
        };
        const auto played = [&](const img::ActionStep& s) {
            Session* doc = w.newDocument(80, 60, true)->session();
            doc->doc().activeLayer()->pixels.fillRect({38, 28, 4, 4}, {250, 20, 10, 255});
            const auto start = doc->render();
            panel->playSteps({s});
            const auto after = doc->render();
            doc->setUnsaved(false);
            return std::pair{after == start, after};
        };
        QVERIFY(played(step).first);
        QCOMPARE(said, QStringList{QStringLiteral("La forme « Plaque » de l'étape n'est pas installée : importez son fichier .csh depuis le menu du panneau Formes.")});
        // Une forme du même nom ne la remplace pas
        library.add({"Plaque", img::rectShape(0, 0, 100, 100)});
        QVERIFY(played(step).first);
        QCOMPARE(said.size(), 2);

        QTemporaryDir dir;
        QCOMPARE(library.importFile(file(dir, QStringLiteral("P.csh"), csh({{"Bande", "id-1", img::rectShape(0, 0, 200, 40)}}))), QString());
        const auto shape = played(step);
        QCOMPARE(said.size(), 2);
        QVERIFY(!shape.first);
        // Le même résultat que la forme donnée par son tracé
        const auto raw = img::encodePath(library.withId("id-1")->path);
        const std::string path = QByteArray(reinterpret_cast<const char*>(raw.data()), qsizetype(raw.size())).toBase64().toStdString();
        img::ActionStep own = step;
        own.photoshop.clear();
        for (std::string& v : own.values)
            if (v.starts_with("l:[")) v = "l:[\"Bande\",\"" + path + "\"]";
        QVERIFY(own.values != step.values);
        QVERIFY(played(own).second == shape.second);
        QCOMPARE(said.size(), 2);
        // Imagine garde une étape à lui quand la forme n'a pas d'identifiant
        QVERIFY(!through(own));
    }

    // Correspondance de couleurs d'une action par profil ICC : refaite pour l'espace du document ; une table et son profil
    // de liaison ne font qu'un, un profil qui dit autre chose garde l'étape
    void lookupProfileStep452()
    {
        const auto link = [](bool negative) {
            return img::lutLinkProfile(9, [negative](int r, int g, int b) -> img::LutColor {
                if (negative) return {1 - r / 8.f, 1 - g / 8.f, 1 - b / 8.f};
                return {r / 8.f, g / 8.f, b / 8.f};
            });
        };
        const auto profile = [](const char* type, const std::vector<uint8_t>& bytes) {
            Descriptor d;
            d.with("lookupType", Value::enumeration("colorLookupType", type)).with("Nm  ", Value::str("Profil.icc")).with("Dthr", Value::boolean(false));
            return std::move(d.with("profile", Value::rawData({bytes.begin(), bytes.end()})));
        };
        const auto linked = event("colorLookup", profile("deviceLinkProfile", link(true)));
        QCOMPARE(QString::fromStdString(linked.command), QStringLiteral("image.adjustments.colorLookup"));
        const auto a = img::storedSmartAdjustment(linked.values);
        QVERIFY(a && a->lutFormat == img::LutFormat::DeviceLink && !a->dither);
        const auto back = through({.command = linked.command, .values = linked.values});
        QVERIFY(back);
        QCOMPARE(back->values, linked.values);
        QVERIFY(kept(event("colorLookup", profile("deviceLinkProfile", {1, 2, 3}))));

        // La table de Photoshop range aussi son profil
        const std::string cube = "LUT_3D_SIZE 2\n1 1 1\n0 1 1\n1 0 1\n0 0 1\n1 1 0\n0 1 0\n1 0 0\n0 0 0\n";
        const auto table = [&](bool negative) {
            Descriptor d = profile("3DLUT", link(negative));
            d.with("LUTFormat", Value::enumeration("LUTFormatType", "LUTFormatCUBE")).with("LUT3DFileData", Value::rawData({cube.begin(), cube.end()}));
            return std::move(d.with("LUT3DFileName", Value::str("negatif.cube")));
        };
        const auto both = event("colorLookup", table(true));
        const auto t = img::storedSmartAdjustment(both.values);
        QVERIFY(t && t->lutSize == 2);
        QVERIFY(kept(event("colorLookup", table(false))));

        // Un profil abstrait change les couleurs selon l'espace du document
        auto lab = cmsCreateBCHSWabstractProfile(17, 8, 1.05, 9, 40, 5000, 5000);
        QVERIFY(lab);
        cmsUInt32Number size = 0;
        QVERIFY(cmsSaveProfileToMem(lab, nullptr, &size));
        std::vector<uint8_t> bytes(size);
        QVERIFY(cmsSaveProfileToMem(lab, bytes.data(), &size));
        cmsCloseProfile(lab);
        const auto abstract = event("colorLookup", profile("abstractProfile", bytes));
        QCOMPARE(QString::fromStdString(abstract.command), QStringLiteral("image.adjustments.colorLookup"));
        MainWindow w;
        QVERIFY(shown(w));
        auto* panel = w.findChild<ActionsPanel*>();
        const img::Rgba8 start{60, 190, 90, 255};
        std::vector<img::Rgba8> results;
        for (const bool wide : {false, true}) {
            Session* s = w.newDocument(60, 40, true)->session();
            if (wide) s->doc().color.profile = img::IccProfile::builtin("display-p3");
            s->doc().activeLayer()->pixels.fillRect(s->doc().bounds(), start);
            QVERIFY(panel->playSteps({abstract}));
            const img::Rgba8 got = s->doc().layer(0).pixelAt(10, 10);
            img::Adjustment want{.kind = img::Adjustment::Kind::ColorLookup};
            want.dither = false;
            QVERIFY(img::loadColorLookup(want, "Profil.icc", std::string(bytes.begin(), bytes.end()), nullptr, img::LutFormat::Abstract, s->doc().color.profile.get()));
            const img::Rgba8 expected = img::adjustColor(want, start);
            QVERIFY(std::abs(got.r - expected.r) <= 1 && std::abs(got.g - expected.g) <= 1 && std::abs(got.b - expected.b) <= 1);
            results.push_back(got);
            s->setUnsaved(false);
        }
        QVERIFY(std::abs(results[0].r - results[1].r) + std::abs(results[0].g - results[1].g) + std::abs(results[0].b - results[1].b) > 4);
    }

    // Maximiser la compatibilité : « Ne plus afficher » garde la réponse dans les Préférences, Annuler ne garde rien et la
    // remise à zéro des avertissements fait revenir la question (PhotoCraft #25904)
    void psdQuestionCanBeSilenced452()
    {
        QTemporaryDir dir;
        const auto initial = Preferences::load();
        const auto forget = [] {
            for (const char* key : {"imagePreviews", "maximizePsd"}) QSettings().remove(QStringLiteral("dialogs/%1Skip").arg(QLatin1String(key)));
        };
        const auto restore = qScopeGuard([&] {
            forget();
            initial.stored.clear(); // tout récrire, même ce que cette copie croit déjà enregistré
            initial.save();
        });
        forget();
        auto prefs = initial;
        prefs.imagePreviews = 1;
        prefs.maximizePsd = 2;
        prefs.save();
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(40, 30, true)->session();
        const QString path = dir.filePath(QStringLiteral("calques.psd"));
        const auto merged = [&] {
            QFile f(path);
            const QByteArray data = f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
            return img::readPsdPreview({reinterpret_cast<const uint8_t*>(data.constData()), size_t(data.size())}).has_value();
        };
        // Rend si la question s'est montrée
        const auto save = [&](QMessageBox::StandardButton answer, bool tick) {
            bool asked = false;
            QTimer timer;
            QObject::connect(&timer, &QTimer::timeout, &w, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box || asked) return;
                asked = true;
                if (auto* skip = box->findChild<QCheckBox*>(QStringLiteral("psdCompatibilitySkip"))) {
                    if (skip->isChecked() || skip->text() != QStringLiteral("Ne plus afficher")) asked = false;
                    skip->setChecked(tick);
                }
                box->button(answer)->click();
            });
            timer.start(20);
            w.writeSessionFile(s, path, true);
            return asked;
        };
        QVERIFY(save(QMessageBox::Cancel, true));
        QCOMPARE(Preferences::load().maximizePsd, 2);
        QVERIFY(save(QMessageBox::Yes, false));
        QCOMPARE(Preferences::load().maximizePsd, 2);
        QVERIFY(merged());
        QVERIFY(save(QMessageBox::No, true));
        QCOMPARE(Preferences::load().maximizePsd, 1);
        QVERIFY(!save(QMessageBox::Yes, false));
        QVERIFY(!merged());
        resetWarningDialogs();
        QCOMPARE(Preferences::load().maximizePsd, 2);
        QVERIFY(save(QMessageBox::Yes, true));
        QCOMPARE(Preferences::load().maximizePsd, 0);
        // Un réglage changé depuis n'est pas repris
        prefs = Preferences::load();
        prefs.maximizePsd = 1;
        prefs.save();
        resetWarningDialogs();
        QCOMPARE(Preferences::load().maximizePsd, 1);

        // Les deux questions dans une seule boîte : les deux réponses sont gardées
        prefs.imagePreviews = 2;
        prefs.maximizePsd = 2;
        prefs.save();
        bool asked = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            auto* skip = dlg->findChild<QCheckBox*>(QStringLiteral("psdCompatibilitySkip"));
            auto* thumb = dlg->findChild<QCheckBox*>(QStringLiteral("savePreview"));
            if (skip && thumb) {
                thumb->setChecked(false);
                skip->setChecked(true);
                asked = true;
            }
            dlg->accept();
        });
        QVERIFY(w.writeSessionFile(s, path, true));
        QVERIFY(asked);
        QCOMPARE(Preferences::load().imagePreviews, 1);
        QCOMPARE(Preferences::load().maximizePsd, 0);
        resetWarningDialogs();
        QCOMPARE(Preferences::load().imagePreviews, 2);
        QCOMPARE(Preferences::load().maximizePsd, 2);
        s->setUnsaved(false);
    }

    // Barre des tâches du Pinceau de réglage : la taille porte son nom, et un nombre hors plage prend la plus proche valeur
    // avec l'alerte de la barre d'options (PhotoCraft #17621)
    void adjustmentTaskSize452()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(160, 80, true);
        const auto keep = qScopeGuard([&w, was = w.tools().adjustmentBrush] { w.tools().adjustmentBrush = was; });
        w.setTool(Tool::AdjustmentBrush);
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("adjustmentBrush"));
        auto* name = w.taskBar()->findChild<QLabel*>(QStringLiteral("adjustmentTaskSizeName"));
        auto* size = w.taskBar()->findChild<QSpinBox*>(QStringLiteral("adjustmentTaskSize"));
        QVERIFY(name && size);
        QTRY_VERIFY(size->isVisible());
        QCOMPARE(name->text(), QStringLiteral("Taille :"));
        QCOMPARE(name->buddy(), size);
        QVERIFY(name->isVisible() && name->x() < size->x());
        const auto typed = [&](const QString& text) {
            w.activateWindow();
            size->setFocus();
            size->selectAll();
            QTest::keyClicks(size, text);
            QTest::keyClick(size, Qt::Key_Return);
            QCoreApplication::processEvents();
            QStringList said;
            for (QWidget* top : QApplication::topLevelWidgets())
                if (auto* box = qobject_cast<QMessageBox*>(top); box && box->objectName() == QLatin1String("emptiedFieldAlert") && box->isVisible()) {
                    said << box->text();
                    box->accept();
                }
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            return said;
        };
        QCOMPARE(typed(QStringLiteral("64")), QStringList());
        QCOMPARE(w.tools().adjustmentBrush.brush.size, 64.f);
        const QStringList alert = typed(QString::number(size->maximum() + 1));
        QCOMPARE(alert.size(), 1);
        QVERIFY(alert[0].contains(QString::number(size->maximum())));
        QCOMPARE(w.tools().adjustmentBrush.brush.size, float(size->maximum()));
    }
};

static const UiTestsIn<UiTest452ObjetsA> registered;
#include "test_452_objetsa.moc"

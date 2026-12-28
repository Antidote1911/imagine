#include "common.h"

#include "actionspanel.h"
#include "batchdialog.h"
#include "core/actions.h"
#include "core/colormode.h"
#include "core/gps.h"
#include "core/psd/atn.h"
#include "imageio.h"
#include "psdfiles.h"
#include "rawopen.h"
#include "rawseries.h"

// Fichiers, développement RAW, préférences, scripts : règles de PhotoCraft, neuvième passage
class UiTest414Fichiers : public UiTests {
    Q_OBJECT

    static QByteArray contents(const QString& path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    static bool put(const QString& path, const QByteArray& bytes)
    {
        QFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
    }
    static std::optional<img::ActionStep> throughAtn(const img::ActionStep& step)
    {
        img::atn::Report report, back;
        const auto bytes = img::atn::write({{"Ensemble", {{.name = "Script", .steps = {step}}}}}, report);
        if (!report.own.empty()) return {};
        const auto sets = img::atn::read(bytes, back);
        if (sets.size() != 1 || sets[0].actions.size() != 1 || sets[0].actions[0].steps.size() != 1) return {};
        return sets[0].actions[0].steps[0];
    }
    static QImage flat(const QColor& c, int w = 20, int h = 20)
    {
        QImage image(w, h, QImage::Format_RGB32);
        image.fill(c);
        return image;
    }

private slots:
    // Un objet dynamique est converti du profil de son contenu à celui du document, qui peut changer ensuite (PhotoCraft #23742)
    void smartObjectProfiles()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("rouge.png");
        QVERIFY(flat(QColor(200, 40, 30)).save(path));
        MainWindow w;
        for (const char* profile : {"adobe-rgb-compat", "display-p3", "srgb"}) {
            Session* s = w.newDocument(40, 40, true)->session();
            const auto icc = img::IccProfile::builtin(profile);
            QVERIFY(img::convertToProfile(s->doc(), icc, {}));
            w.placeFile(false, path);
            if (w.currentCanvas()) w.currentCanvas()->commitTransform();
            const img::Layer* l = s->doc().activeLayer();
            QVERIFY(l && l->smart);
            float in[3] = {200 / 255.f, 40 / 255.f, 30 / 255.f}, want[3] = {in[0], in[1], in[2]};
            if (const auto t = img::ColorTransform::make(img::IccProfile::builtin("srgb"), icc); t && std::string_view(profile) != "srgb") t->exact(in, want);
            const auto near = [&](const img::Document& d) {
                const img::Layer& k = *d.activeLayer();
                float px[4];
                img::readRgba(k.pixels, &d.color, {20 - k.x, 20 - k.y, 1, 1}, px);
                return std::abs(px[0] - want[0]) < .012f && std::abs(px[1] - want[1]) < .012f && std::abs(px[2] - want[2]) < .012f && px[3] > .99f;
            };
            QVERIFY2(near(s->doc()), profile);
        }
    }

    // Une valeur hors bornes devient la plus proche, avec une alerte ; Entrée laisse les Préférences ouvertes (PhotoCraft #25960)
    void preferenceAlerts()
    {
        MainWindow w;
        w.show();
        bool ran = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { dlg->reject(); });
            auto* history = dlg->findChild<QSpinBox*>("historyStates");
            QVERIFY(history);
            for (QWidget* page = history->parentWidget(); page; page = page->parentWidget())
                if (auto* stack = qobject_cast<QStackedWidget*>(page->parentWidget())) stack->setCurrentWidget(page);
            dlg->activateWindow();
            history->setFocus();
            QTRY_VERIFY(history->hasFocus());
            history->selectAll();
            QTest::keyClicks(history, "2000");
            QTest::keyClick(history, Qt::Key_Return);
            QTRY_COMPARE(dlg->findChildren<QMessageBox*>("prefsNumberAlert").size(), 1);
            auto* box = dlg->findChild<QMessageBox*>("prefsNumberAlert");
            QVERIFY(dlg->isVisible());
            QVERIFY2(box->text().contains(QStringLiteral("La valeur la plus proche a été insérée")), qPrintable(box->text()));
            QCOMPARE(history->value(), 1000);
            box->button(QMessageBox::Ok)->click();
            ran = true;
        });
        w.command("edit.preferences.performance")->trigger();
        QVERIFY(ran);
    }

    // Recadrage de perspective d'un .atn : les coins, le centre optique, la taille et la résolution ; sa boîte ouvre l'outil
    // sur le cadre, Entrée recadre et l'action continue, Échap l'arrête (PhotoCraft #18088, #18090)
    void perspectiveCropStep()
    {
        using img::atn::Op;
        Op op{.kind = Op::Kind::PerspectiveCrop, .text = "10;10;90;10;90;70;10;70;50;40"};
        op.v[2] = 144;
        img::ActionStep step{.command = img::kActionPhotoshopStep, .label = "Recadrage", .values = {img::atn::value(op)}};
        step.dialog = true;
        const auto read = throughAtn(step);
        QVERIFY(read && read->dialog);
        QCOMPARE(read->values, step.values);
        MainWindow w;
        w.show();
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        const auto play = [&](bool dialog, int key) {
            CanvasWidget* c = w.newDocument(100, 80, true);
            img::ActionStep first = *read, second{.command = "layer.new.layerViaCopy", .label = "Calque"};
            first.dialog = dialog;
            if (dialog) QTimer::singleShot(100, &w, [&] {
                if (c->perspectiveQuad()) QTest::keyClick(c, Qt::Key(key));
                else panel->stop();
            });
            panel->playSteps({first, second});
            return std::array<int, 3>{c->session()->doc().width(), int(std::lround(c->session()->doc().resolution)), c->session()->doc().layerCount()};
        };
        w.tools().perspective.width = {5, 1};
        w.tools().perspective.resolution = 96; // les champs de l'utilisateur : la taille et la résolution de l'étape passent avant
        const auto direct = play(false, 0);
        QCOMPARE(direct[0], 80);
        QCOMPARE(direct[1], 144);
        const auto asked = play(true, Qt::Key_Return);
        QCOMPARE(asked, direct);
        const auto stopped = play(true, Qt::Key_Escape);
        QCOMPARE(stopped[0], 100);
        QCOMPARE(stopped[2], direct[2] - 1); // la suite ne s'est pas jouée
        // Enregistrée, l'étape garde le centre optique et la résolution qui ont servi
        w.setTool(Tool::PerspectiveCrop);
        CanvasWidget* c = w.newDocument(100, 80, true);
        w.tools().perspective.clear();
        w.tools().perspective.resolution = 200;
        const auto before = panel->sets();
        const auto restore = qScopeGuard([&] { panel->setSets(before); });
        panel->setSets({{.name = "E", .actions = {{.name = "A"}}}});
        panel->tree()->setCurrentItem(panel->tree()->topLevelItem(0)->child(0));
        panel->startRecording();
        c->playPerspectiveCrop(img::Quad{{{10, 10}, {90, 10}, {90, 70}, {10, 70}}}, {img::Quad::value_type{45, 35}});
        c->commitCrop();
        panel->stop();
        const auto& steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(int(steps.size()), 1);
        const auto made = img::atn::ops(steps[0].values);
        QCOMPARE(int(made.size()), 1);
        QCOMPARE(made[0].v[2], 200.);
        QCOMPARE(QString::fromStdString(made[0].text), QStringLiteral("10;10;90;10;90;70;10;70;45;35"));
    }

    // Traitement par lots d'un .atn : lu, réécrit et joué ; un lot ne se relance pas lui-même (PhotoCraft #17198)
    void batchStep()
    {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("in") && QDir(dir.path()).mkpath("out"));
        for (const char* n : {"un", "deux"}) QVERIFY(flat(Qt::red).save(dir.filePath(QStringLiteral("in/%1.png").arg(QLatin1String(n)))));
        img::atn::BatchStep b{.input = dir.filePath("in").toStdString(), .output = dir.filePath("out").toStdString(), .action = "Inverser", .set = "Mes actions"};
        b.naming = {{img::BatchName::Text, "lot "}, {img::BatchName::Serial2, {}}, {img::BatchName::Extension, {}}};
        b.startSerial = 5;
        b.quietProfiles = true;
        img::ActionStep step{.command = "file.automate.batch", .label = "Lot", .values = {img::atn::value(img::atn::batchOp(b))}};
        step.dialog = true;
        const auto read = throughAtn(step);
        QVERIFY(read);
        QCOMPARE(QString::fromStdString(read->command), QStringLiteral("file.automate.batch"));
        // Les étapes d'une version publiée (0.46) gardent leur numéro
        const auto kept = img::atn::op({"x:op=104;0;0;0;0;0;0|a"});
        QVERIFY(kept && kept->kind == img::atn::Op::Kind::SelectAndMask);
        const auto o = img::atn::op(read->values);
        QVERIFY(o && img::atn::batch(*o) == b);

        MainWindow w;
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        const auto before = panel->sets();
        const auto restore = qScopeGuard([&] { panel->setSets(before); });
        img::ActionStep plain = step, self = step;
        plain.dialog = self.dialog = false;
        b.action = "Boucle";
        self.values = {img::atn::value(img::atn::batchOp(b))};
        panel->setSets({{"Mes actions", {{.name = "Inverser", .steps = {{.command = "image.adjustments.invert", .label = "Négatif"}}}, {.name = "Boucle", .steps = {self}}}}});
        QVERIFY(panel->playSteps({plain}));
        QCOMPARE(QDir(dir.filePath("out")).entryList(QDir::Files, QDir::Name), (QStringList{"lot 05.png", "lot 06.png"}));
        QCOMPARE(QImage(dir.filePath("out/lot 05.png")).pixelColor(5, 5), QColor(Qt::cyan));
        QString why;
        QTimer watch; // l'alerte de l'étape, puis celle du lot qui l'a lancée
        connect(&watch, &QTimer::timeout, &w, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                why += box->text();
                box->buttons().back()->click();
            }
        });
        watch.start(20);
        QVERIFY(!panel->playSteps({self}));
        QVERIFY2(why.contains(QStringLiteral("se relance lui-même")), qPrintable(why));
    }

    // Le XMP d'un JPEG XL dans une boîte compressée (« brob ») se lit
    void jxlPackedXmp()
    {
        QTemporaryDir dir;
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(20, 10, true);
        img::Document::FileInfo info;
        info.title = "Marée basse";
        canvas->session()->setFileInfo(info);
        QString error;
        const QString path = dir.filePath("a.jxl");
        QVERIFY2(w.writeFile(canvas, path, true, &error), qPrintable(error));
        QByteArray file = contents(path);
        const auto be = [](quint32 v) { return QByteArray(1, char(v >> 24)) + char(v >> 16) + char(v >> 8) + char(v); };
        const qsizetype at = file.indexOf("xml ");
        QVERIFY(at > 4);
        const auto* p = reinterpret_cast<const uchar*>(file.constData()) + at - 4;
        const quint32 size = quint32(p[0]) << 24 | quint32(p[1]) << 16 | quint32(p[2]) << 8 | p[3];
        const QByteArray body = file.mid(at + 4, size - 8);
        QVERIFY(body.size() > 100 && body.size() < 65536);
        // Un flux Brotli sans compression : fenêtre de 64 Kio, un bloc littéral, puis la fin
        const quint32 head = quint32(body.size() - 1) << 4 | 1u << 20;
        const QByteArray brotli = QByteArray(1, char(head)) + char(head >> 8) + char(head >> 16) + body + '\x03';
        file.replace(at - 4, size, be(quint32(brotli.size() + 12)) + "brobxml " + brotli);
        QVERIFY(put(path, file));
        MainWindow other;
        QVERIFY(other.openFile(path));
        QCOMPARE(other.currentSession()->doc().info.title, info.title);
    }

    // Fichier › Informations est une étape de l'historique
    void fileInfoUndo()
    {
        MainWindow w;
        Session* s = w.newDocument(20, 10, true)->session();
        img::Document::FileInfo info;
        info.title = "Un";
        s->setFileInfo(info);
        info.title = "Deux";
        s->setFileInfo(info);
        s->undo();
        QCOMPARE(s->doc().info.title, std::string("Un"));
        s->undo();
        QVERIFY(s->doc().info.title.empty());
        s->redo();
        QCOMPARE(s->doc().info.title, std::string("Un"));
    }

    // Calques vers fichiers : un PNG a des tirets à la place des espaces (PhotoCraft)
    void layerFileDashes()
    {
        QTemporaryDir dir;
        MainWindow w;
        Session* s = w.newDocument(20, 20, true)->session();
        s->doc().activeLayer()->name = "Mon beau calque";
        for (const char* format : {"png", "jpg"}) QVERIFY(w.exportLayers(s, dir.path(), "doc", QLatin1String(format), false, false) > 0);
        QVERIFY(!QDir(dir.path()).entryList({"*Mon-beau-calque.png"}, QDir::Files).isEmpty());
        QVERIFY(!QDir(dir.path()).entryList({"*Mon beau calque.jpg"}, QDir::Files).isEmpty());
    }

    // Convertir en cadre : la taille se tape aussi en pour cent de celle du calque (PhotoCraft #20578)
    void framePercent()
    {
        MainWindow w;
        w.show();
        for (const auto& [typed, value] : {std::pair{"50%", 100.}, {"1 in", 72.}, {"2", 4.}}) {
            double got = 0;
            QTimer::singleShot(0, &w, [&, text = QString::fromLatin1(typed)] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                auto* side = dlg->findChild<QDoubleSpinBox*>("frameWidth");
                side->findChild<QLineEdit*>()->setText(text);
                side->interpretText();
                got = side->value();
                dlg->reject();
            });
            askFrame(&w, "Cadre", QSizeF(200, 60), 72);
            QCOMPARE(got, value);
        }
    }

    // Les morceaux des réglages RAW, et ce qu'une retouche change
    void rawPieces()
    {
        img::CameraRaw a, b;
        a.exposure = 1;
        a.shadows = 20;
        a.temperature = 15;
        a.hslHue[2] = 30;
        a.pointCurve = {{0, 10}, {255, 240}};
        b.contrast = 12;
        b.shadows = -5;
        b.grainAmount = 40;
        const auto light = rawio::withPieces(a, b, rawio::Light);
        QVERIFY(light.exposure == 1 && light.shadows == 20 && light.contrast == 0 && light.grainAmount == 40 && light.temperature == 0);
        const auto one = rawio::withPieces(a, b, rawio::Shadows | rawio::Curve);
        QVERIFY(one.shadows == 20 && one.contrast == 12 && one.exposure == 0 && one.pointCurve == a.pointCurve);
        QCOMPARE(rawio::modifiedPieces(a, {}), unsigned(rawio::Exposure | rawio::Shadows | rawio::Balance | rawio::Mixer | rawio::Curve));
        img::CameraRaw later = a;
        later.exposure = 2;
        later.shadows = 0; // revenu à zéro
        const auto spread = rawio::withEdit(a, later, b);
        QVERIFY(spread.exposure == 2 && spread.shadows == 0 && spread.contrast == 12 && spread.temperature == 0);
        QVERIFY(rawio::labelOf("Approved") == 2 && rawio::labelOf("red") == 0 && rawio::labelOf("Violet") == 4 && rawio::labelOf("x") == -1);
    }

    // Plusieurs photos RAW ensemble : réglages répandus, synchronisés, copiés, notes et étiquettes gardées dans les .xmp, et
    // seules les photos choisies s'ouvrent (PhotoCraft #21760, #21761, #21763)
    void rawSeries()
    {
        struct Restore {
            rawio::Defaults old = rawio::Defaults::load();
            ~Restore() { old.save(); }
        } restore;
        rawio::Defaults().save();
        QTemporaryDir dir;
        const auto dng = bayerDng();
        const QByteArray bytes(reinterpret_cast<const char*>(dng.data()), qsizetype(dng.size()));
        QStringList paths;
        const QString captures = qEnvironmentVariable("IMAGINE_CAPTURES");
        for (const char* n : {"a.nef", "b.nef", "c.dng"}) {
            paths << dir.filePath(QLatin1String(n));
            QVERIFY(put(paths.back(), bytes));
        }
        const auto change = [](RawSeriesDialog& dlg, const std::function<void(img::CameraRaw&)>& how) {
            img::CameraRaw p = dlg.editor()->settings();
            how(p);
            dlg.editor()->setSettings(p);
            QTRY_VERIFY(dlg.shots()[size_t(dlg.shown())].now.settings == p);
        };
        {
            RawSeriesDialog dlg(nullptr, paths);
            QCOMPARE(dlg.shown(), 0);
            QCOMPARE(dlg.selected(), QList<int>{0});
            change(dlg, [](auto& p) { p.contrast = 10; });
            QVERIFY(dlg.show(1));
            QVERIFY(dlg.editor()->settings().isIdentity());
            dlg.select({0, 1});
            change(dlg, [](auto& p) { p.exposure = 1; });
            const auto& shots = dlg.shots();
            QVERIFY(shots[0].now.settings.exposure == 1 && shots[0].now.settings.contrast == 10); // le reste de l'autre photo ne change pas
            QVERIFY(!shots[2].started || shots[2].now.settings.exposure == 0);
            dlg.select({2});
            QCOMPARE(dlg.selected(), (QList<int>{1, 2})); // la photo montrée en est toujours
            change(dlg, [](auto& p) { p.vibrance = 30, p.shadows = 9; });
            dlg.select({0, 1});
            dlg.synchronize(rawio::Vibrance);
            QVERIFY(shots[0].now.settings.vibrance == 30 && shots[0].now.settings.shadows == 0);
            dlg.copy(rawio::Shadows);
            QVERIFY(dlg.show(0));
            dlg.paste();
            QCOMPARE(shots[0].now.settings.shadows, 9.f);
            QCOMPARE(dlg.editor()->settings().shadows, 9.f);
            dlg.resetToOpen();
            QVERIFY(shots[0].now.settings.isIdentity() && dlg.editor()->settings().isIdentity());
            change(dlg, [](auto& p) { p.whites = 5; });
            dlg.rate(4);
            dlg.setLabel(2);
            dlg.sortBy(rawio::Sort::Rating, true);
            dlg.filterBy({.stars = 3});
            QCOMPARE(dlg.findChild<QListWidget*>("rawFilmstrip")->item(1)->isHidden(), true);
            dlg.filterBy({});
            dlg.sortBy(rawio::Sort::Added, false);
            if (!captures.isEmpty()) {
                dlg.resize(1280, 800);
                dlg.show();
                dlg.select({0, 1});
                dlg.setLabel(3);
                dlg.setRejected(true);
                dlg.setTrash(true);
                QTRY_VERIFY(!dlg.shots()[2].picture.isNull() && !dlg.shots()[2].dirty && !dlg.shots()[0].dirty);
                QTest::qWait(300);
                dlg.grab().save(captures + "/raw-serie.png");
                dlg.setLabel(3);
                dlg.setRejected(false);
                dlg.setTrash(false);
                dlg.select({});
                dlg.setLabel(2);
                RawGroupsDialog groups(&dlg, false, dlg.editor()->settings(), {});
                groups.show();
                groups.grab().save(captures + "/raw-synchroniser.png");
                RawSaveDialog save(&dlg, {}, paths[0], {}, 3);
                save.show();
                save.grab().save(captures + "/raw-enregistrer.png");
            }
            dlg.select({2});
            QTimer::singleShot(0, &dlg, [] { // le DNG retouché n'est pas écrit
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->buttons().front()->click();
            });
            dlg.finish();
        }
        const QByteArray xmp = contents(dir.filePath("a.xmp"));
        QVERIFY(xmp.contains("xmp:Rating=\"4\"") && xmp.contains("xmp:Label=\"Approved\"") && xmp.contains("Whites2012=\"+5\""));
        QVERIFY(QFile::exists(dir.filePath("b.xmp")) && !QFile::exists(dir.filePath("c.xmp")));
        {
            RawSeriesDialog again(nullptr, paths);
            QVERIFY(again.shots()[0].rating == 4 && again.shots()[0].label == 2 && again.shots()[0].now.settings.whites == 5);
            QTRY_VERIFY(!again.shots()[0].picture.isNull());
            // Un .xmp d'une autre application n'est pas remplacé
            const QByteArray foreign = QByteArray(xmp).replace("x:xmptk=\"Imagine\"", "x:xmptk=\"Autre\"");
            QVERIFY(put(dir.filePath("a.xmp"), foreign));
            again.rate(1);
            QTimer::singleShot(0, &again, [] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->buttons().front()->click();
            });
            again.finish();
            QCOMPARE(contents(dir.filePath("a.xmp")), foreign);
            again.applyPrevious(); // ceux que Terminé vient de retenir
            QCOMPARE(again.shots()[0].now.settings.whites, 5.f);
        }
        // Ouvrir : les photos choisies, avec leurs réglages, sans autre boîte
        MainWindow w;
        w.show();
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<RawSeriesDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            dlg->select({0, 2});
            dlg->findChild<QPushButton*>("rawOpen")->click();
            if (dlg->isVisible()) dlg->reject();
        });
        QCOMPARE(w.openFiles(paths), (QStringList{paths[0], paths[2]}));
    }

    // Synchroniser : la case Lumière coche ses six curseurs, et le sous-ensemble suit les cases
    void rawGroups()
    {
        img::CameraRaw p;
        p.exposure = 1;
        RawGroupsDialog dlg(nullptr, false, p, {});
        QCOMPARE(dlg.pieces(), unsigned(rawio::Exposure));
        const auto box = [&](unsigned pieces) {
            for (auto* b : dlg.findChildren<QCheckBox*>())
                if (b->property("pieces").toUInt() == pieces) return b;
            return static_cast<QCheckBox*>(nullptr);
        };
        QCOMPARE(box(rawio::Light)->checkState(), Qt::PartiallyChecked);
        box(rawio::Exposure)->click();
        QCOMPARE(dlg.pieces(), 0u);
        QVERIFY(!dlg.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled());
        box(rawio::Light)->click();
        QCOMPARE(dlg.pieces(), unsigned(rawio::Light));
        QCOMPARE(dlg.findChild<QComboBox*>("rawSubset")->currentText(), QStringLiteral("Lumière"));
        box(rawio::Grain)->click();
        QCOMPARE(dlg.findChild<QComboBox*>("rawSubset")->currentText(), QStringLiteral("Personnalisé"));
        QVERIFY(RawGroupsDialog(nullptr, true, p, {}).pieces() == rawio::AllPieces);
    }

    // Enregistrer les images : noms, tailles, formats, limite de taille, et jamais un fichier remplacé (PhotoCraft #21762)
    void rawSaveImages()
    {
        using rawio::SaveImages;
        SaveImages o;
        QCOMPARE(o.fitted({400, 200}), QSize(400, 200));
        o.resize = true;
        o.width = 100, o.height = 300, o.side = 50;
        QCOMPARE(o.fitted({400, 200}), QSize(100, 50));
        o.fit = SaveImages::Fit::Dimensions;
        QCOMPARE(o.fitted({400, 200}), QSize(200, 100));
        o.fit = SaveImages::Fit::LongSide;
        QCOMPARE(o.fitted({400, 200}), QSize(50, 25));
        o.fit = SaveImages::Fit::ShortSide;
        QCOMPARE(o.fitted({400, 200}), QSize(100, 50));
        o.fit = SaveImages::Fit::Percent;
        o.percent = 200;
        QCOMPARE(o.fitted({400, 200}), QSize(400, 200)); // sans agrandir
        o.dontEnlarge = false;
        QCOMPARE(o.fitted({400, 200}), QSize(800, 400));
        o.parts = {{img::BatchName::DocName, {}}, {img::BatchName::Text, "_"}, {img::BatchName::Serial3, {}}, {img::BatchName::LetterLower, {}}};
        o.begin = 7;
        o.upperExtension = true;
        QCOMPARE(o.name("/x/photo.nef", {}, 1), QStringLiteral("photo_008b.JPG"));
        o.parts = {{img::BatchName::YYYYMMDD, {}}};
        QCOMPARE(o.name("/x/photo.nef", "2024-05-06 10:00:00", 0), QStringLiteral("20240506.JPG"));

        QTemporaryDir dir;
        const auto dng = bayerDng();
        const QString path = dir.filePath("a.dng");
        QVERIFY(put(path, QByteArray(reinterpret_cast<const char*>(dng.data()), qsizetype(dng.size()))));
        SaveImages s;
        s.resize = true;
        s.fit = SaveImages::Fit::LongSide;
        s.side = 64;
        const QList<rawio::Photo> photos{{path, {}}, {dir.filePath("absente.dng"), {}}, {path, {}}};
        const auto report = rawio::saveImages(photos, s);
        QCOMPARE(report.files, (QStringList{dir.filePath("a.jpg"), dir.filePath("a_1.jpg")}));
        QCOMPARE(report.errors.size(), 1);
        QCOMPARE(QImage(report.files[0]).size(), QSize(64, 48));
        QVERIFY(rawio::saveImages(photos, s, [](int i) { return i < 1; }).stopped);
        SaveImages tight = s;
        tight.limit = true;
        tight.limitK = 1;
        tight.resize = false;
        const auto small = rawio::saveImages({{path, {}}}, tight);
        QVERIFY(small.files.size() == 1 && QFileInfo(small.files[0]).size() <= QFileInfo(report.files[0]).size() * 16);
        rawio::Recipe dark;
        dark.settings.exposure = -2;
        for (const char* format : {"tif", "png", "psd", "exr", "jxl"}) {
            SaveImages f = s;
            f.format = QLatin1String(format);
            f.depth = 16;
            f.space = "display-p3";
            const auto r = rawio::saveImages({{path, {}}, {path, dark}}, f);
            QVERIFY2(r.errors.isEmpty() && r.files.size() == 2, qPrintable(QLatin1String(format) + r.errors.join(' ')));
            std::array<float, 4> px[2];
            for (int i = 0; i < 2; ++i) {
                img::Document d;
                QString error;
                const bool read = f.format == QLatin1String("psd") ? psdfiles::read(r.files[i], d, error) : imageio::read(r.files[i], {}, d, error);
                QVERIFY2(read, qPrintable(error));
                QCOMPARE(QSize(d.width(), d.height()), QSize(64, 48));
                if (f.format != QLatin1String("exr")) QCOMPARE(d.color.profile->bytes(), img::IccProfile::builtin("display-p3")->bytes());
                if (f.format != QLatin1String("exr")) QCOMPARE(d.color.format.sample, img::SampleType::U16);
                img::readRgba(d.layer(0).pixels, &d.color, {32, 24, 1, 1}, px[i].data());
            }
            QVERIFY(px[1][1] < px[0][1]); // développée plus sombre
        }
    }
};

static const UiTestsIn<UiTest414Fichiers> registered;
#include "test_414_fichiers.moc"

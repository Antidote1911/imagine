#include "common.h"

#include "actionrecorder.h"
#include "batchdialog.h"
#include "colordialogs.h"
#include "core/colormode.h"
#include "core/fileformat.h"
#include "imageio.h"
#include "shortcutsdialog.h"

// Fichiers, boîtes de dialogue, réglages : règles de PhotoCraft, cinquième passage
class UiTest407Fichiers : public UiTests {
    Q_OBJECT

    using Op = img::atn::Op;
    static img::ActionStep play(const Op& op) { return {.command = img::kActionPhotoshopStep, .label = "Étape", .values = {img::atn::value(op)}}; }
    static img::ActionStep open(const QString& path) { return play({.kind = Op::Kind::Open, .text = img::atn::joined(path.toStdString(), "")}); }
    static img::ActionStep save(const QString& path) { return play({.kind = Op::Kind::Save, .v = {0, 0, -1}, .text = img::atn::joined(path.toStdString(), "png")}); }
    static bool put(const QString& path, const QByteArray& bytes)
    {
        QFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
    }
    static img::ActionStep close() { return play({.kind = Op::Kind::Close}); }

private slots:
    // Fichier › Ouvrir pendant un enregistrement : l'étape garde le fichier, et se rejoue sans boîte
    void openStepKeepsItsFile()
    {
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("a.png"));
        QVERIFY(cliImage().save(path));
        MainWindow w;
        ActionsPanel* panel = w.actionsPanel();
        panel->setSets({{.name = "E", .actions = {{.name = "A"}}}});
        panel->tree()->setCurrentItem(panel->tree()->topLevelItem(0)->child(0));
        panel->startRecording();
        QVERIFY(panel->recording());
        const auto choose = [&](bool accept) {
            QTimer::singleShot(0, &w, [&, accept] {
                auto* dlg = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                if (!accept) return dlg->reject();
                dlg->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))->setText(path);
                QMetaObject::invokeMethod(dlg, "accept");
                if (dlg->isVisible()) dlg->reject();
            });
            w.command(QStringLiteral("file.open"))->trigger();
        };
        choose(false);
        choose(true);
        panel->stop();
        const auto& steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(steps.size(), size_t(1));
        const auto op = img::atn::op(steps[0].values);
        QVERIFY(op && op->kind == Op::Kind::Open);
        QCOMPARE(QString::fromStdString(img::atn::parted(op->text).first), path);
        QCOMPARE(w.findChildren<CanvasWidget*>().size(), qsizetype(1));
        w.newDocument(20, 10, false);
        QVERIFY(panel->playAction(0, 0)); // déjà ouvert : son onglet passe devant
        QCOMPARE(w.findChildren<CanvasWidget*>().size(), qsizetype(2));
        QCOMPARE(w.currentSession()->path(), path);
        QVERIFY(w.closeDocumentView(w.currentCanvas()));
        QVERIFY(w.currentSession()->path().isEmpty());
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(w.currentSession()->path(), path);
    }

    // Priorité sur « Ouvrir » : l'étape Ouvrir de l'action, venue d'un .atn ou non, prend le fichier du traitement, et rien ne
    // se joue sur lui, ni sur un document de l'utilisateur, avant elle
    void overrideOpenOpensAtItsStep()
    {
        QTemporaryDir dir;
        const auto at = [&](const char* n) { return dir.filePath(QLatin1String(n)); };
        const QImage image = cliImage();
        QImage inverted = image;
        inverted.invertPixels(QImage::InvertRgb);
        QImage other(5, 5, QImage::Format_RGB32);
        other.fill(Qt::green);
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("in")) && image.save(at("in/a.png")) && other.save(at("autre.png")));
        MainWindow w;
        Session* mine = w.newDocument(20, 20, true)->session();
        const auto before = mine->history().index();
        const img::ActionStep invert{"image.adjustments.invert", "Négatif"};
        BatchSettings st;
        st.source = BatchSettings::Source::Folder;
        st.inputDir = at("in");
        st.overrideOpen = true;
        st.destination = BatchSettings::Destination::Folder;
        st.naming = {{img::BatchName::DocName, {}}};
        st.logErrors = true;
        QStringList errors;
        const auto run = [&](const char* out, std::vector<img::ActionStep> steps) {
            st.outputDir = at(out);
            st.droplet = img::Action{.name = "A", .steps = std::move(steps)};
            return w.runBatch(st, &errors);
        };
        // « autre.png », nommé par l'étape, n'est pas ouvert : le fichier du dossier prend sa place
        QCOMPARE(run("un", {open(at("autre.png")), invert}), 1);
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join(u' ')));
        QVERIFY(samePixels(at("un/a.png"), inverted));
        // Négatif avant Ouvrir : aucun document pour lui
        QCOMPARE(run("deux", {invert, open(at("autre.png"))}), 1);
        QCOMPARE(errors.size(), 1);
        QVERIFY(samePixels(at("deux/a.png"), image));
        QCOMPARE(mine->history().index(), before);
        QCOMPARE(w.currentSession(), mine);
        QVERIFY(w.command(QStringLiteral("image.adjustments.invert"))->isEnabled());

        // imagine-cli droplet lit la même priorité
        st.dropletPath = at("d.imaginedroplet");
        st.outputDir.clear();
        QString launcher, error;
        QVERIFY(writeDroplet(st, {.name = "A", .steps = {open(at("autre.png")), invert}}, QStringLiteral("imagine"), launcher, error));
        CliRun r = imagineCli(dir.path(), {QStringLiteral("droplet"), QStringLiteral("d.imaginedroplet"), at("in/a.png"), QStringLiteral("--out"), QStringLiteral("trois")});
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QVERIFY(samePixels(at("trois/a.png"), inverted));
        QVERIFY(writeDroplet(st, {.name = "A", .steps = {invert}}, QStringLiteral("imagine"), launcher, error));
        r = imagineCli(dir.path(), {QStringLiteral("droplet"), QStringLiteral("d.imaginedroplet"), at("in/a.png"), QStringLiteral("--out"), QStringLiteral("quatre")});
        QVERIFY(r.code == 1 && r.err.contains(QStringLiteral("« Ouvrir »")) && !QFileInfo::exists(at("quatre/a.png")));
    }

    // Une action qui enregistre puis ferme : le lot écrit l'image telle qu'à l'enregistrement ; sans étape d'enregistrement, la
    // priorité sur « Enregistrer sous » n'écrit rien (PhotoCraft #3058, #23111)
    void batchFollowsSaveSteps()
    {
        QTemporaryDir dir;
        const auto at = [&](const char* n) { return dir.filePath(QLatin1String(n)); };
        const QImage image = cliImage();
        QImage inverted = image;
        inverted.invertPixels(QImage::InvertRgb);
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("in")) && image.save(at("in/a.png")) && image.save(at("in/b.png")));
        MainWindow w;
        const img::ActionStep invert{"image.adjustments.invert", "Négatif"};
        BatchSettings st;
        st.source = BatchSettings::Source::Folder;
        st.inputDir = at("in");
        st.destination = BatchSettings::Destination::Folder;
        st.naming = {{img::BatchName::DocName, {}}};
        st.logErrors = true;
        QStringList errors;
        const auto run = [&](const char* out, bool priority, std::vector<img::ActionStep> steps) {
            st.overrideSave = priority;
            st.outputDir = at(out);
            st.droplet = img::Action{.name = "A", .steps = std::move(steps)};
            return w.runBatch(st, &errors);
        };
        const auto left = [&] { return w.findChildren<CanvasWidget*>().size(); };
        QCOMPARE(run("un", true, {invert, save(at("x.png")), invert, close()}), 2);
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join(u' ')));
        QVERIFY(samePixels(at("un/a.png"), inverted) && samePixels(at("un/b.png"), inverted) && !QFileInfo::exists(at("x.png")));
        QCOMPARE(left(), qsizetype(0));
        QCOMPARE(run("deux", true, {invert}), 2);
        QVERIFY(errors.isEmpty() && !QFileInfo::exists(at("deux/a.png")));
        QCOMPARE(left(), qsizetype(0));
        // Fermé sans enregistrement : rien à écrire, et le lot le dit
        QCOMPARE(run("trois", false, {invert, close()}), 0);
        QCOMPARE(errors.size(), 2);
        QVERIFY(errors[0].contains(QStringLiteral("a fermé le document")) && !QFileInfo::exists(at("trois/a.png")));
        // L'action finit sur un autre document : c'est lui qui s'écrit
        const img::ActionStep fresh = play({.kind = Op::Kind::NewDocument, .v = {7, 9, 72, double('w'), double(Op::Pixels)}, .text = "Neuf"});
        QCOMPARE(run("quatre", false, {invert, fresh}), 2);
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join(u' ')));
        QCOMPARE(QImage(at("quatre/a.png")).size(), QSize(7, 9));
        QCOMPARE(left(), qsizetype(0));
    }

    // Une action supprime le tracé de la symétrie de peinture : annuler rend le tracé et la symétrie (PhotoCraft #17580)
    void undoOfAnActionRestoresSymmetry()
    {
        MainWindow w;
        Session* s = w.newDocument(60, 40, true)->session();
        QVERIFY(s->newSymmetryPath(img::Symmetry::forDocument(img::SymmetryMode::Dual, 60, 40)));
        const auto symmetry = s->symmetry();
        const size_t paths = s->paths().size();
        s->setActivePath(static_cast<int>(paths) - 1);
        QVERIFY(symmetry && s->activePath() >= 0);
        ActionsPanel* panel = w.actionsPanel();
        QVERIFY(panel->playSteps({play({.kind = Op::Kind::DeletePath}), {"image.adjustments.invert", "Négatif"}}));
        QVERIFY(!s->symmetry() && s->paths().size() == paths - 1);
        w.command(QStringLiteral("edit.undo"))->trigger();
        QVERIFY(!s->symmetry());
        w.command(QStringLiteral("edit.undo"))->trigger();
        QVERIFY(s->paths().size() == paths && s->symmetry() && s->symmetry()->mode == symmetry->mode && s->symmetry()->cx == symmetry->cx);
        w.command(QStringLiteral("edit.redo"))->trigger();
        QVERIFY(!s->symmetry());
    }

    // La résolution d'un JPEG : celle de Photoshop, puis XMP, EXIF et JFIF ; un PNG sans pHYs lit ses métadonnées
    void metadataGiveTheResolution()
    {
        const img::Document doc = Session::documentFromImage(cliImage());
        QString error;
        const auto opened = [&](const QByteArray& bytes) {
            QTemporaryDir dir;
            const QString path = dir.filePath(QStringLiteral("a"));
            img::Document out;
            return put(path, bytes) && imageio::read(path, {}, out, error) ? out.resolution : -1.0;
        };
        img::Document at = doc;
        at.resolution = 96;
        const QByteArray plain = imageio::write(at, QStringLiteral("jpg"), {}, error);
        QCOMPARE(opened(plain), 96.0);
        const auto with = [](const QByteArray& jpeg, char marker, const QByteArray& body) {
            const qsizetype n = body.size() + 2;
            return QByteArray(jpeg).insert(4 + (uchar(jpeg[4]) << 8 | uchar(jpeg[5])), QByteArray("\xff") + marker + char(n >> 8) + char(n & 255) + body);
        };
        const std::vector<uint8_t> block = img::densityExif(300);
        const QByteArray exif = QByteArray("Exif\0\0", 6) + QByteArray(reinterpret_cast<const char*>(block.data()), qsizetype(block.size()));
        const QByteArray xmp = QByteArray("http://ns.adobe.com/xap/1.0/", 29) +
                               "<rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\"><rdf:Description xmlns:tiff=\"http://ns.adobe.com/tiff/1.0/\" "
                               "tiff:XResolution=\"200/1\" tiff:YResolution=\"200/1\"/></rdf:RDF>";
        const QByteArray photoshop = QByteArray("Photoshop 3.0\0" "8BIM\x03\xed\0\0\0\0\0\x10" "\0\xb4\0\0\0\1\0\1\0\xb4\0\0\0\1\0\1", 14 + 12 + 16);
        QByteArray jpeg = with(plain, '\xe1', exif);
        QCOMPARE(opened(jpeg), 300.0);
        jpeg = with(jpeg, '\xe1', xmp);
        QCOMPARE(opened(jpeg), 200.0);
        jpeg = with(jpeg, '\xed', photoshop);
        QCOMPARE(opened(jpeg), 180.0);

        // Un WebP garde la résolution du document (PhotoCraft #8775) ; à 72 ppp, rien n'est écrit
        for (const double ppi : {300.0, 149.9912, 72.0}) {
            at.resolution = ppi;
            const QByteArray webp = imageio::write(at, QStringLiteral("webp"), {}, error);
            QVERIFY2(!webp.isEmpty(), qPrintable(error));
            QCOMPARE(webp.contains("EXIF"), ppi != 72);
            QVERIFY(std::abs(opened(webp) - ppi) < 1e-3);
        }

        // Un PNG à 300 ppp se rouvre à 300, une résolution à virgule reste ce qu'elle est (PhotoCraft #4857)
        for (const double ppi : {300.0, 72.0, 149.987}) {
            at.resolution = ppi;
            const double back = opened(imageio::write(at, QStringLiteral("png"), {}, error));
            QVERIFY2(ppi == 149.987 ? back != 150 && std::abs(back - ppi) < 1e-2 : back == ppi, qPrintable(QString::number(back, 'g', 12)));
        }
        // Un JPEG CMJN n'a pas de bloc JFIF : sa résolution est dans un bloc EXIF (PhotoCraft #8008)
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        img::Document cmyk = doc;
        QVERIFY(img::convertMode(cmyk, img::ColorMode::Cmyk, false, {}));
        cmyk.resolution = 300;
        jpeg = imageio::write(cmyk, QStringLiteral("jpg"), {}, error);
        QVERIFY(jpeg.contains(QByteArray("Exif\0\0", 6)) && !jpeg.contains("JFIF"));
        QCOMPARE(opened(jpeg), 300.0);
#endif
    }

    // Un gris enregistré en WebP, toujours RVB, passe en sRVB : son profil de gris s'y perdrait (PhotoCraft #5875)
    void grayWebpKeepsItsTones()
    {
        img::FlatImage flat;
        QVERIFY(flat.allocate(8, 8, {img::ColorMode::Grayscale, img::SampleType::U8}));
        for (size_t i = 0; i < flat.pixels(); ++i) flat.at(i)[0] = 100, flat.at(i)[1] = 255;
        flat.icc = img::IccProfile::builtin("gray-gamma-2.2")->bytes();
        const img::Document gray = img::documentFromFlat(flat, "a", "b");
        img::convertFlatToSrgb(flat);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("a.webp"));
        QString error;
        imageio::WriteOptions options;
        options.quality = 100;
        QVERIFY(put(path, imageio::write(gray, QStringLiteral("webp"), options, error)));
        img::Document back;
        QVERIFY2(imageio::read(path, {}, back, error), qPrintable(error));
        const img::Rgba8 p = back.layer(0).pixels.pixel(3, 3);
        QVERIFY2(std::abs(p.r - flat.at(0)[0]) <= 1 && p.r == p.g && p.g == p.b, qPrintable(QString::number(p.r)));
        QVERIFY(back.color.profile && back.color.profile->space() == img::IccSpace::Rgb);
    }

    // Dernier filtre s'enregistre comme le filtre qu'il reprend, avec ses réglages (PhotoCraft #3091)
    void lastFilterRecordsItsFilter()
    {
        MainWindow w;
        w.newDocument(40, 30, false);
        const auto apply = [&](double radius) {
            QTimer::singleShot(0, &w, [&, radius] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                dlg->findChildren<QDoubleSpinBox*>().at(0)->setValue(radius);
                dlg->accept();
            });
            w.command(QStringLiteral("filter.blur.gaussianBlur"))->trigger();
        };
        apply(4);
        ActionsPanel* panel = w.actionsPanel();
        panel->setSets({{.name = "E", .actions = {{.name = "A"}}}});
        panel->tree()->setCurrentItem(panel->tree()->topLevelItem(0)->child(0));
        panel->startRecording();
        QTRY_VERIFY(w.command(QStringLiteral("filter.lastFilter"))->isEnabled());
        w.command(QStringLiteral("filter.lastFilter"))->trigger();
        QTRY_VERIFY(w.command(QStringLiteral("filter.blur.gaussianBlur"))->isEnabled());
        apply(4);
        QTRY_VERIFY(w.command(QStringLiteral("filter.blur.average"))->isEnabled());
        w.command(QStringLiteral("filter.blur.average"))->trigger();
        QTRY_VERIFY(w.command(QStringLiteral("filter.lastFilter"))->isEnabled());
        w.command(QStringLiteral("filter.lastFilter"))->trigger();
        panel->stop();
        const auto& steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(steps.size(), size_t(4));
        QCOMPARE(steps[0].command, std::string("filter.blur.gaussianBlur"));
        QVERIFY(steps[0] == steps[1]); // comme si la boîte avait été validée
        QCOMPARE(steps[2].command, std::string("filter.blur.average"));
        QVERIFY(steps[2] == steps[3]);
    }

    // Une étape Disposition sans effet passe, au lieu d'arrêter l'action (PhotoCraft #8457)
    void arrangeWithNothingToDoPlays()
    {
        MainWindow w;
        Session* s = w.newDocument(20, 20, true)->session();
        s->addLayer();
        s->addLayer();
        const int before = s->history().index();
        QStringList refused;
        w.actionsPanel()->askContinue = [&](const QString& why) {
            refused << why;
            return true;
        };
        QVERIFY(w.actionsPanel()->playSteps({{"layer.arrange.bringToFront", "Premier plan"}, {"layer.arrange.bringForward", "En avant"}}));
        QVERIFY2(refused.isEmpty(), qPrintable(refused.join(u' ')));
        QCOMPARE(s->history().index(), before);
        QVERIFY(w.actionsPanel()->playSteps({{"layer.arrange.sendToBack", "Arrière-plan"}, {"layer.arrange.sendBackward", "En arrière"}}));
        QVERIFY(refused.isEmpty());
        QCOMPARE(s->history().index(), before + 1);
        w.actionsPanel()->askContinue = nullptr;
    }

    // Un lot qui écrit saute les Exportations rapides enregistrées (PhotoCraft #4747)
    void batchSkipsQuickExport()
    {
        QTemporaryDir dir;
        const auto at = [&](const char* n) { return dir.filePath(QLatin1String(n)); };
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("in")) && cliImage().save(at("in/a.png")));
        MainWindow w;
        BatchSettings st;
        st.source = BatchSettings::Source::Folder;
        st.inputDir = at("in");
        st.destination = BatchSettings::Destination::Folder;
        st.outputDir = at("out");
        st.naming = {{img::BatchName::DocName, {}}};
        st.logErrors = true;
        st.droplet = img::Action{.name = "A", .steps = {{"file.export.quickExportAsPng", "Exportation rapide"}, {"view.fitOnScreen", "Taille écran"}, {"image.adjustments.invert", "Négatif"}}};
        QStringList errors;
        const auto modal = [&] { return QApplication::activeModalWidget(); };
        QTimer watch;
        bool asked = false;
        connect(&watch, &QTimer::timeout, &w, [&] {
            if (auto* dlg = qobject_cast<QDialog*>(modal())) asked = true, dlg->reject();
        });
        watch.start(20);
        QCOMPARE(w.runBatch(st, &errors), 1);
        QVERIFY2(errors.isEmpty() && !asked, qPrintable(errors.join(u' ')));
        QCOMPARE(QDir(at("in")).entryList(QDir::AllEntries | QDir::NoDotAndDotDot), QStringList{QStringLiteral("a.png")});
        QVERIFY(QFileInfo::exists(at("out/a.png")));
    }

    // Un sous-menu dont toutes les commandes sont grisées l'est aussi (PhotoCraft #1984)
    void deadSubmenusAreGrey()
    {
        MainWindow w;
        const auto menuOf = [&](const char* id) -> QAction* {
            for (QMenu* m : w.findChildren<QMenu*>())
                if (m->actions().contains(w.command(QLatin1String(id)))) return m->menuAction();
            return nullptr;
        };
        const char* ids[] = {"image.mode.rgb", "filter.blur.gaussianBlur", "layer.arrange.sendToBack", "edit.transform.scale"};
        QTRY_VERIFY(!w.command(QStringLiteral("image.mode.rgb"))->isEnabled());
        for (const char* id : ids) QVERIFY2(menuOf(id) && !menuOf(id)->isEnabled(), id);
        QVERIFY(menuOf("workspace.reset") && menuOf("workspace.reset")->isEnabled());
        Session* s = w.newDocument(20, 20, true)->session();
        s->addLayer();
        s->addLayer(); // un calque seul au-dessus de l'Arrière-plan n'a où aller
        for (const char* id : ids) QTRY_VERIFY2(menuOf(id)->isEnabled(), id);
    }

    // Enregistrer sous « a » : l'extension ajoutée désigne « a.png », déjà là ; la question est posée avant de le remplacer (PhotoCraft #5039)
    void addedExtensionAsksBeforeReplacing()
    {
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
        QTemporaryDir dir;
        MainWindow w;
        w.newDocument(20, 20, true);
        QString made; // le fichier du format proposé
        int asked = 0;
        const auto save = [&](bool replace) {
            QTimer watch;
            connect(&watch, &QTimer::timeout, &w, [&] {
                QWidget* top = QApplication::activeModalWidget();
                if (auto* files = qobject_cast<QFileDialog*>(top)) {
                    files->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))->setText(dir.filePath(QStringLiteral("a")));
                    QMetaObject::invokeMethod(files, "accept");
                } else if (auto* box = qobject_cast<QMessageBox*>(top); box && box->objectName() == QLatin1String("replaceFile")) {
                    ++asked;
                    box->button(replace ? QMessageBox::Yes : QMessageBox::Cancel)->click();
                } else if (auto* dlg = qobject_cast<QDialog*>(top)) dlg->accept();
            });
            watch.start(20);
            w.command(QStringLiteral("file.saveAs"))->trigger();
        };
        save(true);
        const QStringList files = QDir(dir.path()).entryList(QDir::Files);
        QVERIFY(files.size() == 1 && files[0].startsWith(QStringLiteral("a.")));
        QCOMPARE(asked, 0);
        made = dir.filePath(files[0]);
        QVERIFY(put(made, "autre"));
        w.newDocument(20, 20, true);
        save(false);
        QCOMPARE(asked, 1);
        QCOMPARE(QFileInfo(made).size(), qint64(5));
        save(true);
        QCOMPARE(asked, 2);
        QVERIFY(QFileInfo(made).size() > 5);
    }

    // Menus : un ensemble qui ne s'écrit pas le dit, et un fichier illisible ne fait pas oublier l'ensemble en usage (PhotoCraft #25089)
    void menuSetsTellWhenTheyAreNotSaved()
    {
        QTemporaryDir dir;
        QVERIFY(put(dir.filePath(QStringLiteral("bloc")), "x"));
        const auto clean = [] {
            askSetFile = nullptr;
            for (const char* key : {"menus/set", "menus/hidden", "menus/colors"}) QSettings().remove(QLatin1String(key));
            QFile::remove(QDir(menuSetsFolder()).filePath(QStringLiteral("Perdu407.mnu")));
        };
        clean();
        const auto restore = qScopeGuard(clean);
        MainWindow w;
        QString warned;
        const auto dialog = [&](const std::function<void(QDialog*)>& fn) {
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                fn(dlg);
                dlg->accept();
                QTimer::singleShot(0, &w, [&] {
                    if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                        warned = box->text();
                        box->button(QMessageBox::Ok)->click();
                    }
                });
            });
            w.command(QStringLiteral("edit.menus"))->trigger();
        };
        askSetFile = [&](QWidget*, const QString&) { return dir.filePath(QStringLiteral("bloc/Refusé.mnu")); };
        dialog([](QDialog* dlg) { dlg->findChild<QToolButton*>(QStringLiteral("menuSetNew"))->click(); });
        QTRY_VERIFY(!warned.isEmpty());
        QVERIFY(warned.contains(QStringLiteral("Refusé.mnu")));

        QDir().mkpath(menuSetsFolder());
        QVERIFY(put(QDir(menuSetsFolder()).filePath(QStringLiteral("Perdu407.mnu")), "<faux"));
        QSettings().setValue(QStringLiteral("menus/set"), QStringLiteral("Perdu407"));
        warned.clear();
        dialog([](QDialog*) {});
        QCOMPARE(QSettings().value(QStringLiteral("menus/set")).toString(), QStringLiteral("Perdu407"));
        QCoreApplication::processEvents();
        QVERIFY(warned.isEmpty());
    }

    // Options d'action : le nouveau nom suit dans les étapes qui jouent l'action (PhotoCraft #6772) ; un droplet emporte les actions
    // que la sienne appelle (#6804)
    void callsFollowNamesAndDroplets()
    {
        QTemporaryDir dir;
        const auto at = [&](const char* n) { return dir.filePath(QLatin1String(n)); };
        const QImage image = cliImage();
        QImage inverted = image;
        inverted.invertPixels(QImage::InvertRgb);
        QVERIFY(image.save(at("a.png")));
        const img::ActionStep call = play({.kind = Op::Kind::Play, .text = img::atn::joined("Aide", "")});
        const std::vector<img::ActionSet> sets{{"E", {{.name = "A", .steps = {call}}, {.name = "Aide", .steps = {{"image.adjustments.invert", "Négatif"}}}}}};
        MainWindow w;
        ActionsPanel* panel = w.actionsPanel();
        panel->setSets(sets);
        panel->select({0, 1, -1});
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("actionOptionsDialog"));
            dlg->findChild<QLineEdit*>(QStringLiteral("actionName"))->setText(QStringLiteral("Secours"));
            dlg->accept();
        });
        QVERIFY(panel->actionOptions());
        QCOMPARE(panel->sets()[0].actions[1].name, std::string("Secours"));
        QCOMPARE(img::atn::parted(img::atn::op(panel->sets()[0].actions[0].steps[0].values)->text).first, std::string("Secours"));
        Session* s = w.newDocument(8, 8, true)->session();
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(s->doc().layer(0).pixels.pixel(2, 2).r, uint8_t(0));

        BatchSettings st;
        st.destination = BatchSettings::Destination::Folder;
        st.outputDir = at("out");
        st.naming = {{img::BatchName::DocName, {}}};
        st.dropletPath = at("d.imaginedroplet");
        const auto taken = img::atn::carried(sets, {0, 0});
        QString launcher, error;
        QVERIFY(writeDroplet(st, taken.action, QStringLiteral("imagine"), launcher, error, taken.library));
        // Rejoué dans une fenêtre dont le panneau n'a pas l'action appelée
        panel->setSets({{"Vide", {{.name = "X"}}}});
        QCOMPARE(w.runDroplet(at("d.imaginedroplet"), {at("a.png")}), 1);
        QVERIFY(samePixels(at("out/a.png"), inverted));
        QVERIFY(panel->library.empty());
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("in")) && image.save(at("in/a.png")));
        const CliRun r = imagineCli(dir.path(), {QStringLiteral("batch"), QStringLiteral("--actions=d.imaginedroplet"), QStringLiteral("--in=in"), QStringLiteral("--out=cli")});
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QVERIFY(samePixels(at("cli/a.png"), inverted));
    }

    // Couleurs et Format d'épreuve : « Charger… » copie un profil dans le dossier d'Imagine, un identique n'est pas copié deux fois
    // (PhotoCraft #21029, #28211)
    void colorSettingsLoadProfiles()
    {
        QTemporaryDir dir;
        const auto at = [&](const char* n) { return dir.filePath(QLatin1String(n)); };
        const auto store = [&](const char* name, std::vector<uint8_t> bytes, int dated) {
            bytes[24] ^= static_cast<uint8_t>(dated); // la date de création : un autre profil, de même nom
            return put(at(name), QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size())));
        };
        const std::vector<uint8_t> srgb = img::IccProfile::builtin("srgb")->bytes();
        QVERIFY(store("copie.icc", srgb, 0) && store("essai407.icc", srgb, 1) && store("autre407.icc", srgb, 1) && put(at("faux.icc"), QByteArray(400, 'x')));
        QString error;
        QCOMPARE(colorui::loadProfile(at("copie.icc"), error)->path, QStringLiteral("srgb"));
        const auto first = colorui::loadProfile(at("essai407.icc"), error);
        QVERIFY2(first, qPrintable(error));
        const auto clean = qScopeGuard([&] { QFile::remove(first->path); });
        QCOMPARE(QFileInfo(first->path).fileName(), QStringLiteral("essai407.icc"));
        QVERIFY(first->path != at("essai407.icc") && QFileInfo::exists(first->path));
        QCOMPARE(colorui::loadProfile(at("autre407.icc"), error)->path, first->path);
        QVERIFY(!colorui::loadProfile(at("faux.icc"), error) && error.contains(QStringLiteral("faux.icc")));

        // Dans la boîte : la liste montre le profil chargé, un profil d'un autre espace est refusé
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
        QString warned;
        QTimer::singleShot(0, this, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto load = [&](const char* button) {
                QTimer::singleShot(0, dlg, [&] {
                    auto* files = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                    QVERIFY(files);
                    files->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))->setText(at("essai407.icc"));
                    QTimer::singleShot(0, dlg, [&] {
                        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                            warned = box->text();
                            box->button(QMessageBox::Ok)->click();
                        }
                    });
                    QMetaObject::invokeMethod(files, "accept");
                    if (files->isVisible()) files->reject();
                });
                dlg->findChild<QPushButton*>(QLatin1String(button))->click();
            };
            load("workingRgbLoad");
            QCOMPARE(dlg->findChild<QComboBox*>(QStringLiteral("workingRgb"))->currentData().toString(), first->path);
            QVERIFY(warned.isEmpty());
            load("workingCmykLoad");
            QVERIFY(dlg->findChild<QComboBox*>(QStringLiteral("workingCmyk"))->findData(first->path) < 0);
            dlg->accept();
        });
        const auto chosen = colorui::askColorSettings(nullptr);
        QVERIFY(chosen && chosen->rgb == first->path.toStdString());
        QVERIFY(warned.contains(QStringLiteral("espace de couleurs")));
    }
};

static const UiTestsIn<UiTest407Fichiers> registered;
#include "test_407_fichiers.moc"

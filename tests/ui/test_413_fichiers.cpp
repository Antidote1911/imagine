#include "common.h"

#include "batchdialog.h"
#include "colordialogs.h"
#include "core/actions.h"
#include "core/exif.h"
#include "core/heiffile.h"
#include "core/imagefile.h"
#include "core/psd/atn.h"
#include "core/slices.h"
#include "core/variables.h"
#include "core/xmp.h"
#include "documentio.h"
#include "fileinfodialog.h"
#include "imageio.h"
#include "printdialog.h"
#include "rawopen.h"
#include "toolpresets.h"
#include "variablesdialogs.h"

// Fichiers, impression, scripts, préférences : règles de PhotoCraft, huitième passage
class UiTest413Fichiers : public UiTests {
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
    // Les flux d'un PDF, dépliés
    static QByteArray streams(const QByteArray& pdf)
    {
        QByteArray out;
        for (qsizetype at = pdf.indexOf("stream\n"); at >= 0; at = pdf.indexOf("\nstream\n", at + 1)) {
            const qsizetype from = pdf.indexOf("stream\n", at) + 7, to = pdf.indexOf("\nendstream", from);
            if (to < 0) break;
            const QByteArray raw = pdf.mid(from, to - from);
            out += raw.startsWith('\x78') ? qUncompress(QByteArray("\0\x10\0\0", 4) + raw) : raw;
            at = to;
        }
        return out;
    }
    static QByteArray hex(const QString& s)
    {
        QByteArray out;
        for (const QChar c : s) out += QByteArray::number(c.unicode(), 16).rightJustified(4, '0').toUpper();
        return out;
    }
    // Écrite dans un .atn puis relue : les réglages de l'étape ; « refus » si elle ne s'y écrit pas pour Photoshop
    static std::vector<std::string> throughAtn(const std::string& command, std::vector<std::string> values)
    {
        img::ActionStep step{.command = command, .label = "Essai", .values = std::move(values)};
        img::atn::Report report, back;
        const auto bytes = img::atn::write({{"Ensemble", {{.name = "Script", .steps = {step}}}}}, report);
        if (!report.own.empty()) return {"refus"};
        const auto sets = img::atn::read(bytes, back);
        if (sets.size() != 1 || sets[0].actions.size() != 1 || sets[0].actions[0].steps.size() != 1) return {"illisible"};
        const img::ActionStep& read = sets[0].actions[0].steps[0];
        return read.command == command ? read.values : std::vector<std::string>{"commande", read.command};
    }

private slots:
    // Fichier › Informations suit l'image dans un JPEG XL, un JPEG 2000 et un AVIF, et se relit à l'ouverture
    void xmpInOtherFormats()
    {
        QTemporaryDir dir;
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(20, 10, true);
        img::Document::FileInfo info;
        info.title = "Marée basse";
        info.author = "Chloé & Co";
        canvas->session()->setFileInfo(info);
        QString error;
        QStringList names{QStringLiteral("a.jxl"), QStringLiteral("a.jp2")};
        if (img::canEncodeAvif()) names << QStringLiteral("a.avif");
        for (const QString& name : names) {
            const QString path = dir.filePath(name);
            QVERIFY2(w.writeFile(canvas, path, true, &error), qPrintable(name + error));
            QVERIFY2(contents(path).contains("Marée basse"), qPrintable(name));
            MainWindow other;
            QVERIFY2(other.openFile(path), qPrintable(name));
            const img::Document& d = other.currentSession()->doc();
            QCOMPARE(d.width(), 20);
            QCOMPARE(d.info.title, info.title);
            QCOMPARE(d.info.author, info.author);
            QVERIFY(!d.xmp.empty());
        }
    }

    // Le numéro de série d'un appareil se lit aussi dans l'étiquette du DNG, qui passe d'abord (PhotoCraft)
    void dngSerialNumber()
    {
        const auto text = [](uint16_t tag, const char* s) { return img::ExifField{tag, 2, uint32_t(std::strlen(s) + 1), std::vector<uint8_t>(s, s + std::strlen(s) + 1)}; };
        MainWindow w;
        const auto serials = [&](bool own, bool exif) {
            img::ExifFields f;
            f.main = {text(271, "Canon"), text(272, "EOS Essai")};
            if (own) f.main.push_back(text(0xC62F, "DNG-7"));
            f.photo = {{0x8827, 3, 1, {200, 0}}};
            if (exif) f.photo.push_back(text(0xA431, "S-0042"));
            Session* s = w.newDocument(8, 8, true)->session();
            s->doc().exif = std::make_shared<const std::vector<uint8_t>>(img::exifBlock(f));
            s->doc().camera[0] = "Canon";
            s->doc().camera[1] = "EOS Essai";
            s->markSaved(QStringLiteral("/tmp/photo.dng"));
            const auto cameras = rawio::openCameras({s});
            return cameras.size() == 1 ? cameras[0].serials : QStringList{QStringLiteral("?")};
        };
        QCOMPARE(serials(true, false), QStringList{QStringLiteral("DNG-7")});
        QCOMPARE(serials(false, true), QStringList{QStringLiteral("S-0042")});
        QCOMPARE(serials(true, true), QStringList{QStringLiteral("DNG-7")});
        QCOMPARE(serials(false, false), QStringList());
    }

    // Dupliquer les calques fusionnés : la tranche d'un calque part avec lui, celle de l'utilisateur reste (PhotoCraft)
    void mergedCopyDropsLayerSlices()
    {
        MainWindow w;
        Session* s = w.newDocument(60, 40, true)->session();
        s->addLayer();
        s->doc().layer(s->doc().active()).pixels.fillRect({5, 5, 20, 10}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 60, 40));
        QVERIFY(s->layerBasedSlice());
        img::Slice own;
        own.id = 40;
        own.rect = {30, 20, 10, 10};
        s->doc().slices.push_back(own);
        const auto duplicate = [&](bool merged) {
            QTimer::singleShot(0, &w, [merged] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                dlg->findChild<QCheckBox*>(QStringLiteral("duplicateMerged"))->setChecked(merged);
                dlg->accept();
            });
            w.command(QStringLiteral("image.duplicate"))->trigger();
            return w.currentSession()->doc().slices.size();
        };
        QCOMPARE(duplicate(false), size_t(2)); // la copie est affichée : c'est elle que la suite fusionne
        QCOMPARE(duplicate(true), size_t(1));
        QCOMPARE(w.currentSession()->doc().slices[0].id, uint32_t(40));
        QCOMPARE(s->doc().slices.size(), size_t(2)); // l'original n'a pas changé
    }

    // Ensembles de données refusés : les phrases de Photoshop (PhotoCraft #21725)
    void dataImportMessages()
    {
        using K = img::DataImportProblem::Kind;
        const QString start = QStringLiteral("Impossible de lire le contenu du fichier en tant qu'ensemble de données. ");
        QCOMPARE(dataImportProblemText({K::TooManyNames, {}, 0}), start + QStringLiteral("Il y a trop de noms de variables dans la première ligne du fichier texte."));
        QCOMPARE(dataImportProblemText({K::UnknownName, "Prix", 0}), start + QStringLiteral("Le nom « Prix » n'est pas une variable du document actif."));
        QCOMPARE(dataImportProblemText({K::MissingValue, {}, 3}), start + QStringLiteral("L'ensemble de données 3 est incomplet."));
        QCOMPARE(dataImportProblemText({K::ExtraValues, {}, 2}), start + QStringLiteral("Trop de valeurs sont indiquées pour l'ensemble de données 2."));
    }

    // Magnétisme › Sans : grisé quand plus aucune cible n'est cochée (PhotoCraft #19606) ; Nouvelle fenêtre dit le nom du
    // document (PhotoCraft #16888)
    void menuRowsFollowTheDocument()
    {
        MainWindow w;
        QAction *none = w.command(QStringLiteral("view.snapTo.none")), *fresh = w.command(QStringLiteral("window.arrange.newWindowForDocument"));
        Session* s = w.newDocument(20, 20, true)->session();
        s->setUntitledName(QStringLiteral("Sable & sel"));
        QCoreApplication::processEvents();
        w.command(QStringLiteral("view.snapTo.all"))->trigger();
        const auto restore = qScopeGuard([&] { w.command(QStringLiteral("view.snapTo.all"))->trigger(); });
        QTRY_VERIFY(none->isEnabled());
        none->trigger();
        QTRY_VERIFY(!none->isEnabled());
        w.command(QStringLiteral("view.snapTo.grid"))->trigger();
        QTRY_VERIFY(none->isEnabled());
        QTRY_COMPARE(fresh->text(), QStringLiteral("Nouvelle fenêtre pour Sable && sel"));
    }

    // Table des couleurs › Charger : un nuancier ne donne que ses couleurs RVB (PhotoCraft #14372)
    void swatchTableTakesRgbOnly()
    {
        const auto swatches = [](std::initializer_list<std::array<int, 4>> all) {
            QByteArray b;
            const auto u16 = [&](int v) { b += char(v >> 8), b += char(v); };
            u16(1), u16(int(all.size()));
            for (const auto& c : all) {
                for (const int v : c) u16(v);
                u16(0);
            }
            return b;
        };
        const auto mixed = colorui::readTable(swatches({{0, 65535, 0, 0}, {1, 0, 65535, 65535}, {8, 5000, 0, 0}, {0, 0, 0, 65535}}), QStringLiteral("aco"));
        QVERIFY(mixed && mixed->colors.size() == 2);
        QVERIFY((mixed->colors[0] == std::array<uint8_t, 3>{255, 0, 0} && mixed->colors[1] == std::array<uint8_t, 3>{0, 0, 255}));
        QVERIFY(!colorui::readTable(swatches({{8, 5000, 0, 0}}), QStringLiteral("aco")));
    }

    // Ouvrir sous : l'erreur nomme le format demandé (PhotoCraft #14119)
    void openAsNamesTheFormat()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("faux.jpg"));
        QVERIFY(put(path, "ceci n'est pas une image"));
        MainWindow w;
        const auto told = [&](const QString& format) {
            QString text;
            QTimer::singleShot(0, &w, [&text] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    text = box->text();
                    box->button(QMessageBox::Ok)->click();
                }
            });
            w.openFile(path, format);
            return text;
        };
        QVERIFY(told(QStringLiteral("png")).startsWith(QStringLiteral("« faux.jpg » n'a pas pu être ouvert au format PNG :")));
        QVERIFY(told({}).startsWith(QStringLiteral("« faux.jpg » n'a pas pu être ouvert :")));
    }

#if defined(Q_OS_LINUX)
    // Le lanceur d'un droplet : chaque mot de sa ligne Exec protégé selon la norme, et l'AppImage en cours (PhotoCraft #25039)
    void dropletLauncherQuoting()
    {
        QTemporaryDir dir;
        const auto launcher = [&](const QString& name) {
            BatchSettings st;
            st.dropletPath = dir.filePath(name);
            QString path, error;
            const img::Action action{.name = "Négatif", .steps = {{.command = "image.adjustments.invert"}}};
            return writeDroplet(st, action, QStringLiteral("/opt/imagine/imagine"), path, error) ? QString::fromUtf8(contents(path)) : error;
        };
        const QString text = launcher(QStringLiteral("50% $gris.droplet"));
        QVERIFY2(text.contains(QStringLiteral("Exec=\"/opt/imagine/imagine\" --droplet \"%1/50%% \\\\$gris.droplet\" %F\n").arg(QFileInfo(dir.path()).absoluteFilePath())), qPrintable(text));
        const QString image = dir.filePath(QStringLiteral("Imagine.AppImage"));
        QVERIFY(put(image, "x") && QFile::setPermissions(image, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        const auto restore = qScopeGuard([] { qunsetenv("APPIMAGE"), qunsetenv("FLATPAK_ID"); });
        qputenv("APPIMAGE", QFile::encodeName(image));
        QVERIFY(launcher(QStringLiteral("b.droplet")).contains(QStringLiteral("Exec=\"%1\" --droplet ").arg(image)));
        qputenv("FLATPAK_ID", "org.exemple.Imagine");
        QVERIFY(launcher(QStringLiteral("c.droplet")).contains(QStringLiteral("Exec=flatpak run --file-forwarding \"org.exemple.Imagine\" --droplet ")));
    }
#endif

    // L'étiquette imprimée est le titre de l'onglet, et dit un document non enregistré (PhotoCraft #14142)
    void printedLabelIsTheTabTitle()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.show();
        Session* s = w.newDocument(200, 100, true)->session();
        s->setUntitledName(QStringLiteral("Affiche"));
        s->addLayer();
        PrintOptions o;
        o.labels = true;
        o.printer = QString::fromLatin1(kPdfPrinter);
        const QString path = dir.filePath(QStringLiteral("page.pdf"));
        const auto label = [&] {
            QString error;
            if (!printDocument(&w, s, o, path, &error)) return error.toUtf8();
            QByteArray text;
            const QByteArray all = streams(contents(path));
            for (qsizetype at = all.indexOf("/ActualText <FEFF"); at >= 0; at = all.indexOf("/ActualText <FEFF", at + 1)) text += all.mid(at + 17, all.indexOf('>', at) - at - 17);
            return text.toUpper();
        };
        const QString layer = QString::fromStdString(s->doc().activeLayer()->name);
        QVERIFY2(label().contains(hex(QStringLiteral("Affiche (%1, RVB/8) *").arg(layer))), label().constData());
        QString given;
        QTimer::singleShot(0, &w, [&] {
            given = s->property("printTitle").toString();
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->reject();
        });
        w.command(QStringLiteral("file.print"))->trigger();
        QVERIFY2(given.startsWith(QStringLiteral("Affiche @ ")) && given.contains(layer) && given.endsWith(QStringLiteral(") *")), qPrintable(given));
        QVERIFY(!s->property("printTitle").isValid());
    }

    // Paramètres RAW : les espaces dans l'ordre de Photoshop, un mode de rendu pour le CMJN seul, un profil absent remplacé et dit
    // (PhotoCraft #17770, #17772)
    void rawOutputProfile()
    {
        const auto before = rawio::Defaults::load();
        const auto restore = qScopeGuard([&] { before.save(); });
        rawio::Defaults d;
        d.interactive = false;
        d.save();
        QTimer::singleShot(0, qApp, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            auto *profile = dlg->findChild<QComboBox*>("rawProfile"), *intent = dlg->findChild<QComboBox*>("rawIntent");
            QVERIFY(profile && intent);
            QCOMPARE(profile->itemText(0), QStringLiteral("Adobe RGB (1998)"));
            QCOMPARE(profile->itemText(3), QStringLiteral("sRGB"));
            QCOMPARE(profile->currentData().toString(), QStringLiteral("prophoto-compat"));
            QVERIFY(!intent->isEnabled() && intent->currentIndex() == -1);
            const int cmyk = profile->findData(QStringLiteral("coated-cmyk"));
            QVERIFY(cmyk >= 0);
            profile->setCurrentIndex(cmyk);
            QVERIFY(intent->isEnabled() && intent->currentIndex() == 1);
            intent->setCurrentIndex(0);
            dlg->accept();
        });
        rawio::preferences(nullptr);
        QCOMPARE(rawio::Defaults::load().profile, QStringLiteral("coated-cmyk"));
        QVERIFY(rawio::Defaults::load().perceptual);
        QTemporaryDir dir;
        const auto dng = bayerDng();
        const QString path = dir.filePath(QStringLiteral("a.dng"));
        QVERIFY(put(path, QByteArray(reinterpret_cast<const char*>(dng.data()), qsizetype(dng.size()))));
        img::Document doc;
        QString error;
        QStringList notes;
        QVERIFY2(imageio::read(path, {}, doc, error, nullptr, &notes), qPrintable(error));
        QCOMPARE(doc.color.format.mode, img::ColorMode::Cmyk);
        d.profile = dir.filePath(QStringLiteral("absent.icc"));
        d.save();
        notes.clear();
        QVERIFY2(imageio::read(path, {}, doc, error, nullptr, &notes), qPrintable(error));
        QCOMPARE(doc.color.profile->bytes(), img::IccProfile::builtin("display-p3")->bytes());
        QVERIFY(notes.join(QLatin1Char(' ')).contains(QStringLiteral("introuvable")));
    }

    // Outils prédéfinis : le menu montre chaque ensemble du dossier, sans l'avoir enregistré ; un fichier retiré n'y est plus
    // (PhotoCraft #28404, #31884)
    void toolPresetFolderIsListed()
    {
        const auto saved = QSettings().value(QStringLiteral("toolPresets/sets"));
        const QString folder = ToolPresetLibrary::setsFolder();
        QVERIFY(QDir().mkpath(folder));
        const QString path = QDir(folder).filePath(QStringLiteral("Essai 413.PCPRESETS"));
        const auto restore = qScopeGuard([&] {
            QFile::remove(path);
            if (saved.isValid()) QSettings().setValue(QStringLiteral("toolPresets/sets"), saved);
            else QSettings().remove(QStringLiteral("toolPresets/sets"));
        });
        QVERIFY(!ToolPresetLibrary::savedSets().contains(path));
        QVERIFY(put(path, "{}"));
        QVERIFY(ToolPresetLibrary::savedSets().contains(path));
        QVERIFY(QFile::remove(path));
        QVERIFY(!ToolPresetLibrary::savedSets().contains(path));
        QTemporaryDir dir;
        QString error;
        const QString away = dir.filePath(QStringLiteral("Ailleurs.pcpresets"));
        QVERIFY2(ToolPresetLibrary::instance().saveSet(away, error), qPrintable(error));
        QVERIFY(ToolPresetLibrary::savedSets().contains(away));
        QVERIFY(QFile::remove(away));
        QVERIFY(!ToolPresetLibrary::savedSets().contains(away));
    }

    // Générer des images : plus de 4 096 fichiers demandés, rien n'est écrit (PhotoCraft)
    void imageAssetsLimit()
    {
        MainWindow w;
        Session* s = w.newDocument(8, 8, true)->session();
        s->addLayer();
        s->doc().layer(s->doc().active()).pixels.fillRect({0, 0, 4, 4}, {255, 0, 0, 255});
        std::string name;
        for (int i = 0; i <= 4096; ++i) name += (i ? ", a" : "a") + std::to_string(i) + ".png";
        s->doc().layer(s->doc().active()).name = name;
        QTemporaryDir dir;
        QStringList errors;
        QVERIFY(w.generateImageAssets(s, dir.path(), &errors).isEmpty());
        QCOMPARE(errors.size(), qsizetype(1));
        QVERIFY2(errors[0].contains(QStringLiteral("4096")) || errors[0].contains(QStringLiteral("4 096")), qPrintable(errors[0]));
        QVERIFY(QDir(dir.path()).isEmpty());
        s->doc().layer(s->doc().active()).name = "a.png, b.png";
        QCOMPARE(w.generateImageAssets(s, dir.path(), &errors).size(), qsizetype(2));
        QVERIFY(errors.isEmpty());
    }

    // Un côté d'un SVG en pour cent laisse la page à sa taille (PhotoCraft #31734)
    void svgPercentKeepsThePage()
    {
        QVERIFY(imageio::svgPageSize("<svg width=\"50%\" height=\"1in\" viewBox=\"0 0 20 10\"/>", {20, 10}).isEmpty());
        QVERIFY(!imageio::svgPageSize("<svg height=\"1in\" viewBox=\"0 0 20 10\"/>", {20, 10}).isEmpty());
    }

    // PFM : la note sur le profil, pour un document qui n'est pas en sRVB (PhotoCraft #30972)
    void floatMapProfileNote()
    {
        const auto notes = [](const char* profile) {
            img::FlatImage image;
            if (!image.allocate(2, 1, {img::ColorMode::Rgb, img::SampleType::F32})) return QStringLiteral("image");
            for (size_t i = 0; i < 2; ++i)
                for (int c = 0; c < 4; ++c) img::writeSample(image.at(i), img::SampleType::F32, c, c < 3 ? 0.25f : 1.f);
            img::Document d = img::documentFromFlat(image, "Image", "Image");
            d.color.setProfile(img::IccProfile::builtin(profile));
            QString error;
            QStringList told;
            return imageio::write(d, QStringLiteral("pfm"), {}, error, &told).isEmpty() ? error : told.join(QLatin1Char('\n'));
        };
        QVERIFY(notes("display-p3").contains(QStringLiteral("lumière linéaire")));
        QVERIFY(!notes("srgb").contains(QStringLiteral("lumière linéaire")));
    }

    // .atn : Désentrelacement, TSL/TSI et les limites de la zone de travail de Contour progressif et de Lisser ; un angle
    // d'Estampage qui s'arrondirait à 360 ne s'écrit pas (PhotoCraft #29756)
    void actionFileFilters()
    {
        using V = std::vector<std::string>;
        for (const V& v : {V{"-", "b:1", "b:0", "b:1", "b:0"}, V{"-", "b:0", "b:1", "b:0", "b:1"}}) QCOMPARE(throughAtn("filter.video.deInterlace", v), v);
        for (const V& v : {V{"-", "b:1", "b:0", "b:0", "b:0", "b:1", "b:0"}, V{"-", "b:0", "b:0", "b:1", "b:1", "b:0", "b:0"}}) QCOMPARE(throughAtn("filter.other.hsbHsl", v), v);
        for (const char* id : {"select.modify.feather", "select.modify.smooth", "select.modify.contract"})
            for (const V& v : {V{"s:5", "b:1"}, V{"s:5", "b:0"}, V{"s:5"}}) QCOMPARE(throughAtn(id, v), v);
        QCOMPARE(throughAtn("select.modify.border", {"s:5", "b:1"}), V{"refus"});
        const auto emboss = [](const char* angle) { return throughAtn("filter.stylize.emboss", {"-", angle, "r:0", "s:3", "r:3", "s:100", "r:100"}); };
        QCOMPARE(emboss("s:359.6"), V{"refus"});
        QCOMPARE(emboss("s:135").at(1), std::string("s:135"));
    }
};

static const UiTestsIn<UiTest413Fichiers> registered;
#include "test_413_fichiers.moc"

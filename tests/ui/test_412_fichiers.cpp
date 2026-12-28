#include "common.h"

#include "core/exif.h"
#include "core/heiffile.h"
#include "core/imagefile.h"
#include "core/rastercodecs.h"
#include "core/xmp.h"
#include "documentio.h"
#include "fileinfodialog.h"
#include "imageio.h"
#include "rawopen.h"
#include "searchpanel.h"
#include "camerarawdialog.h"

// Fichiers, boîtes de dialogue, réglages : règles de PhotoCraft, septième passage
class UiTest412Fichiers : public UiTests {
    Q_OBJECT

    static bool put(const QString& path, const QByteArray& bytes)
    {
        QFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
    }
    // Un bloc EXIF : la marque et le modèle, la sensibilité et le numéro de série
    static std::vector<uint8_t> photoExif()
    {
        img::ExifFields f;
        const auto text = [](uint16_t tag, const char* s) { return img::ExifField{tag, 2, uint32_t(std::strlen(s) + 1), std::vector<uint8_t>(s, s + std::strlen(s) + 1)}; };
        f.main = {text(271, "Canon"), text(272, "EOS Essai")};
        f.photo = {{0x8827, 3, 1, {200, 0}}, text(0xA431, "S-0042")};
        return img::exifBlock(f);
    }
    static QByteArray dng()
    {
        const auto bytes = bayerDng();
        return QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()));
    }
    static int green(const img::Document& d) { return int(d.layer(0).pixels.pixel(64, 48).g); }

private slots:
    // L'EXIF de la photo va aussi dans un JPEG XL, un JPEG 2000 et un AVIF, et se relit à l'ouverture : par lui, la lecture d'un
    // conteneur HEIF est essayée aussi. Un fichier de capteur donne sa marque et son modèle (PhotoCraft #7436)
    void exifInOtherFormats()
    {
        QTemporaryDir dir;
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(20, 10, true);
        canvas->session()->doc().exif = std::make_shared<const std::vector<uint8_t>>(photoExif());
        QString error;
        QStringList names{QStringLiteral("a.jxl"), QStringLiteral("a.jp2")};
        if (img::canEncodeAvif()) names << QStringLiteral("a.avif");
        for (const QString& name : names) {
            const QString path = dir.filePath(name);
            QVERIFY2(w.writeFile(canvas, path, true, &error), qPrintable(name + error));
            MainWindow other;
            QVERIFY2(other.openFile(path), qPrintable(name));
            const img::Document& d = other.currentSession()->doc();
            QVERIFY(d.exif);
            QCOMPARE(d.camera[0], std::string("Canon"));
            QCOMPARE(d.camera[1], std::string("EOS Essai"));
            QCOMPARE(d.camera[12], std::string("ISO 200"));
        }
        const QString raw = dir.filePath(QStringLiteral("a.dng"));
        QVERIFY(put(raw, dng()));
        img::Document d(1, 1);
        readFileMetadata(raw, {}, d);
        QCOMPARE(d.camera[0], std::string("Imagine"));
        QCOMPARE(d.camera[1], std::string("TestCam"));
    }

    // Un PFM porte la lumière linéaire, sans transparence : elle est posée sur du blanc (PhotoCraft #30972, #30974, #31002)
    void floatMapHoldsLinearLight()
    {
        using img::ColorMode;
        using img::SampleType;
        img::FlatImage image;
        QVERIFY(image.allocate(2, 1, {ColorMode::Rgb, SampleType::F32}));
        for (size_t i = 0; i < 2; ++i) {
            for (int c = 0; c < 3; ++c) img::writeSample(image.at(i), SampleType::F32, c, 0.25f);
            img::writeSample(image.at(i), SampleType::F32, 3, i ? 0.f : 0.5f);
        }
        const img::Document doc = img::documentFromFlat(image, "Image", "Image");
        QString why;
        QStringList notes;
        const auto value = [&](const char* suffix, int pixel) {
            notes.clear();
            const QByteArray b = imageio::write(doc, QLatin1String(suffix), {}, why, &notes);
            img::FlatImage back;
            std::string error;
            return img::decodeRasterFile(img::rasterFormatForSuffix(suffix), {b.begin(), b.end()}, back, error) ? img::readSample(back.at(static_cast<size_t>(pixel)), SampleType::F32, 1) : -1.f;
        };
        QVERIFY(std::abs(value("pfm", 0) - 0.625f) < 0.001f);
        QVERIFY(notes.join(QLatin1Char(' ')).contains(QStringLiteral("blanc")));
        QVERIFY(std::abs(value("pfm", 1) - 1.f) < 0.001f);
    }

    // Filtres que l'application de référence n'offre pas dans certains modes et profondeurs ; un masque ou une couche alpha les
    // prend encore (PhotoCraft #29593, #29824, #30240, #30255, #30719, #30822, #31313)
    void filtersWithoutTheMode()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(20, 20, true);
        Session* s = canvas->session();
        const auto offered = [&] {
            QString on;
            for (const char* id : {"noise.dustAndScratches", "noise.median", "render.lensFlare", "stylize.oilPaint", "video.ntscColors", "other.hsbHsl", "stylize.extrude"})
                on += w.command(QStringLiteral("filter.") + QLatin1String(id))->isEnabled() ? u'1' : u'0';
            return on;
        };
        const auto convert = [&](const char* command) {
            QTimer::singleShot(50, &w, [] { // Niveaux de gris demande s'il faut supprimer les couleurs
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()); box && box->defaultButton()) box->defaultButton()->click();
            });
            w.command(QStringLiteral("image.mode.") + QLatin1String(command))->trigger();
        };
        QTRY_COMPARE(offered(), QStringLiteral("1111111"));
        convert("bits16");
        QTRY_COMPARE(offered(), QStringLiteral("1111110"));
        convert("bits32");
        QTRY_COMPARE(offered(), QStringLiteral("0011100"));
        s->undo();
        s->undo();
        for (const auto& [mode, want] : {std::pair{"lab", "1100000"}, {"cmyk", "1100001"}, {"grayscale", "1100001"}}) {
            QCOMPARE(s->doc().color.format.mode, img::ColorMode::Rgb);
            convert(mode);
            QTRY_COMPARE(offered(), QString::fromLatin1(want));
            if (mode != std::string_view("grayscale")) s->undo();
        }
        s->selectAll();
        QVERIFY(s->saveSelection(-1, QStringLiteral("Ciel"), img::Mask::Op::Replace));
        s->selectChannel(img::alphaBase(s->doc()), false);
        QTRY_COMPARE(offered().left(4), QStringLiteral("1111"));
        s->setUnsaved(false);
    }

    // Supprimer l'espace de travail prend aussi les prédéfinis, que Préférences rétablit ; Non revient à la liste (PhotoCraft #26020, #28119)
    void deleteBuiltinWorkspace()
    {
        QSettings().remove(QStringLiteral("workspace"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("workspace")); });
        MainWindow w;
        w.show();
        QAction* painting = w.command(QStringLiteral("window.workspace.painting"));
        QVERIFY(painting->isVisible() && painting->isEnabled());
        QStringList offered, asked;
        int answers = 0;
        QTimer timer;
        connect(&timer, &QTimer::timeout, &w, [&] {
            QWidget* modal = QApplication::activeModalWidget();
            if (auto* box = qobject_cast<QMessageBox*>(modal)) {
                asked << box->text();
                box->button(++answers == 1 ? QMessageBox::No : QMessageBox::Yes)->click();
            } else if (auto* list = modal ? modal->findChild<QComboBox*>(QStringLiteral("workspaceList")) : nullptr) {
                if (offered.isEmpty()) {
                    for (int i = 0; i < list->count(); ++i) offered << list->itemData(i).toString();
                    list->setCurrentIndex(list->findData(QStringLiteral("painting")));
                }
                modal->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            }
        });
        timer.start(20);
        w.command(QStringLiteral("workspace.delete"))->trigger();
        timer.stop();
        QCOMPARE(offered.size(), 6); // sans l'espace actif
        QVERIFY(!offered.contains(QStringLiteral("essentials")));
        QCOMPARE(asked.size(), 2);
        QVERIFY(asked[0] == asked[1] && asked[0].contains(QStringLiteral("Peinture")) && asked[0].contains(QStringLiteral("Préférences")));
        QVERIFY(!painting->isVisible() && !painting->isEnabled());
        w.selectWorkspace(QStringLiteral("painting"));
        QCOMPARE(w.workspace(), QStringLiteral("essentials"));
        QVERIFY(!w.deleteWorkspace(QStringLiteral("essentials")) && !w.deleteWorkspace(QStringLiteral("painting")));
        // Préférences › Espace de travail
        bool told = false;
        QTimer::singleShot(0, &w, [&] {
            QWidget* dlg = QApplication::activeModalWidget();
            auto* restore = dlg ? dlg->findChild<QPushButton*>(QStringLiteral("prefsRestoreWorkspaces")) : nullptr;
            QTimer::singleShot(0, &w, [&told] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    told = box->text().contains(QStringLiteral("disponibles"));
                    box->button(QMessageBox::Ok)->click();
                }
            });
            if (restore) restore->click();
            if (auto* box = qobject_cast<QDialog*>(dlg)) box->reject();
        });
        w.command(QStringLiteral("edit.preferences.workspace"))->trigger();
        QVERIFY(told);
        QVERIFY(painting->isVisible() && painting->isEnabled());
        painting->trigger();
        QCOMPARE(w.workspace(), QStringLiteral("painting"));
    }

    // Rechercher sans rien de tapé : les huit dernières commandes, la plus récente en tête (PhotoCraft #1824)
    void recentCommandsInSearch()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(30, 30, true);
        const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
        run("edit.search");
        auto* panel = w.findChild<SearchPanel*>();
        auto* list = panel->findChild<QListWidget*>(QStringLiteral("searchResults"));
        QVERIFY(panel->isVisible() && list->isHidden()); // rien de lancé encore
        run("select.all");
        run("view.fitOnScreen");
        run("select.all");
        QCOMPARE(panel->resultCount(), 2); // sans doublon, sans la recherche elle-même
        QVERIFY(list->isVisible() && list->item(0)->text().startsWith(QStringLiteral("Tout ")));
        QCOMPARE(panel->findChild<QLabel*>(QStringLiteral("searchHeading"))->text(), QStringLiteral("Commandes récentes"));
        // Une recherche les remplace, puis elles reviennent ; ce qui se choisit ici compte aussi
        panel->setQuery(QStringLiteral("désélectionner"));
        QVERIFY(panel->findChild<QLabel*>(QStringLiteral("searchHeading"))->text() != QStringLiteral("Commandes récentes"));
        panel->setQuery(QString());
        QCOMPARE(panel->resultCount(), 2);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, list->visualItemRect(list->item(1)).center());
        QVERIFY(!panel->isVisible());
        run("edit.search");
        QVERIFY(list->isVisible() && !list->item(0)->text().startsWith(QStringLiteral("Tout ")));
        for (const char* id : {"select.deselect", "select.reselect", "view.zoomIn", "view.zoomOut", "view.actualPixels", "select.inverse", "select.deselect", "view.rulers", "view.rulers"}) run(id);
        QCOMPARE(panel->resultCount(), 8);
    }

    // Paramètres RAW par défaut : un paramètre prédéfini importé, pour toutes les photos ou pour un modèle (PhotoCraft #17780)
    void rawOpeningDefaults()
    {
        const rawio::Defaults before = rawio::Defaults::load();
        const auto restore = qScopeGuard([&] { before.save(); });
        QTemporaryDir dir;
        const QString raw = dir.filePath(QStringLiteral("photo.dng"));
        QVERIFY(put(raw, dng()));
        img::CameraRaw dark, light;
        dark.exposure = -1;
        light.exposure = 1;
        QVERIFY(put(dir.filePath(QStringLiteral("Sombre.xmp")), saveCameraRawXmp(dark)) && put(dir.filePath(QStringLiteral("Clair.xmp")), saveCameraRawXmp(light)));
        QVERIFY(put(dir.filePath(QStringLiteral("Cadre.xmp")), saveCameraRawXmp(dark, {.1, .1, .9, .9, 0})));
        QVERIFY(put(dir.filePath(QStringLiteral("Vide.xmp")), "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"/>"));
        rawio::Defaults d;
        QCOMPARE(d.importPreset(dir.filePath(QStringLiteral("Sombre.xmp"))), QString());
        QCOMPARE(d.importPreset(dir.filePath(QStringLiteral("Clair.xmp"))), QString());
        QCOMPARE(d.importPreset(dir.filePath(QStringLiteral("Sombre.xmp"))), QString()); // remplacé, non ajouté
        for (const char* bad : {"Cadre.xmp", "Vide.xmp", "absent.xmp"}) QVERIFY(!d.importPreset(dir.filePath(QLatin1String(bad))).isEmpty());
        QCOMPARE(d.presets.size(), qsizetype(2));

        const auto opened = [&](const rawio::Defaults& with, QStringList* notes = nullptr) {
            with.save();
            img::Document doc;
            QString error;
            return imageio::read(raw, {}, doc, error, nullptr, notes) ? green(doc) : -1;
        };
        const int plain = opened(d);
        d.opening = rawio::kPreset + QStringLiteral("Sombre");
        const int darker = opened(d);
        QVERIFY(plain > 0 && darker < plain);
        QCOMPARE(rawio::Defaults::load().presets.size(), qsizetype(2));
        d.autoTone = true; // les tonalités automatiques ne s'ajoutent pas à un paramètre prédéfini
        QCOMPARE(opened(d), darker);
        d.autoTone = false;
        // Le modèle l'emporte, s'il est demandé ; la marque compte
        d.cameras = {{QStringLiteral("Autre"), QStringLiteral("TestCam"), rawio::kFactory}, {QStringLiteral("Imagine"), QStringLiteral("TestCam"), rawio::kPreset + QStringLiteral("Clair")}};
        QCOMPARE(opened(d), darker);
        d.byCamera = true;
        QVERIFY(opened(d) > plain);
        d.cameras.removeLast();
        QCOMPARE(opened(d), darker);
        // Le .xmp associé passe avant tout
        QVERIFY(put(dir.filePath(QStringLiteral("photo.xmp")), saveCameraRawXmp(light)));
        QVERIFY(opened(d) > plain);
        QVERIFY(QFile::remove(dir.filePath(QStringLiteral("photo.xmp"))));
        // Introuvable : les réglages d'usine, et l'utilisateur le sait
        d.opening = rawio::kPreset + QStringLiteral("Perdu");
        QStringList notes;
        QCOMPARE(opened(d, &notes), plain);
        QVERIFY(notes.join(QLatin1Char(' ')).contains(QStringLiteral("introuvable")));
        d.opening = rawio::kPreset + QStringLiteral("Sombre");
        d.cameras = {{QStringLiteral("A"), QStringLiteral("B"), d.opening}, {QStringLiteral("A"), QStringLiteral("C"), rawio::kPreset + QStringLiteral("Clair")}};
        d.removePreset(QStringLiteral("Sombre"));
        QVERIFY(d.opening == rawio::kFactory && d.cameras[0].opening == rawio::kFactory && d.cameras[1].opening != rawio::kFactory && d.presets.size() == 1);
    }

    void rawOpeningDialog()
    {
        const rawio::Defaults before = rawio::Defaults::load();
        const auto restore = qScopeGuard([&] { before.save(); });
        QTemporaryDir dir;
        const QString raw = dir.filePath(QStringLiteral("photo.dng"));
        QVERIFY(put(raw, dng()));
        rawio::Defaults d;
        d.interactive = false;
        d.byCamera = true;
        d.presets = {{QStringLiteral("Studio"), {}}};
        d.presets[0].settings.contrast = 10;
        d.save();
        MainWindow w;
        const auto dialog = [&](auto&& act) {
            bool done = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                act(dlg);
                done = true;
            });
            w.command(QStringLiteral("edit.preferences.rawDefaults"))->trigger();
            QVERIFY(done);
        };
        const auto box = [](QDialog* dlg, const char* name) { return dlg->findChild<QComboBox*>(QLatin1String(name)); };
        dialog([&](QDialog* dlg) { // aucune photo ouverte
            QVERIFY(!box(dlg, "rawCamera")->isEnabled() && box(dlg, "rawCamera")->currentText() == QStringLiteral("Aucune image RAW ouverte"));
            QVERIFY(!dlg->findChild<QPushButton*>(QStringLiteral("rawSetCamera"))->isEnabled() && !dlg->findChild<QPushButton*>(QStringLiteral("rawRemovePreset"))->isEnabled());
            QVERIFY(box(dlg, "rawOpening")->isEnabled() && box(dlg, "rawOpening")->findText(QStringLiteral("Studio")) > 0);
        });
        QVERIFY(w.openFile(raw));
        w.currentSession()->doc().exif = std::make_shared<const std::vector<uint8_t>>(photoExif());
        dialog([&](QDialog* dlg) {
            auto* camera = box(dlg, "rawCamera");
            QVERIFY(camera->isEnabled() && camera->currentText() == QStringLiteral("Imagine TestCam"));
            dlg->findChild<QCheckBox*>(QStringLiteral("rawSerials"))->click();
            QCOMPARE(camera->currentText(), QStringLiteral("Imagine TestCam (S-0042)"));
            auto* choice = box(dlg, "rawCameraDefault");
            QCOMPARE(choice->currentText(), QStringLiteral("Utiliser le réglage global"));
            choice->setCurrentIndex(choice->findText(QStringLiteral("Studio")));
            dlg->findChild<QPushButton*>(QStringLiteral("rawSetCamera"))->click();
            auto* table = dlg->findChild<QTableWidget*>(QStringLiteral("rawCameraTable"));
            QCOMPARE(table->rowCount(), 1);
            QCOMPARE(qobject_cast<QComboBox*>(table->cellWidget(0, 1))->currentText(), QStringLiteral("Studio"));
            dlg->accept();
        });
        d = rawio::Defaults::load();
        QVERIFY(d.cameras.size() == 1 && d.cameras[0].is(QStringLiteral("Imagine"), QStringLiteral("TestCam")) && d.cameras[0].opening == rawio::kPreset + QStringLiteral("Studio"));
        QCOMPARE(d.presets.size(), qsizetype(1));
        QVERIFY(d.presets[0].settings.contrast == 10);
        dialog([&](QDialog* dlg) { // dans le tableau, « réglage global » ôte la ligne ; Annuler n'enregistre rien
            auto* table = dlg->findChild<QTableWidget*>(QStringLiteral("rawCameraTable"));
            auto* row = qobject_cast<QComboBox*>(table->cellWidget(0, 1));
            row->setCurrentIndex(0);
            emit row->activated(0);
            QTRY_COMPARE(table->rowCount(), 0);
            dlg->reject();
        });
        QCOMPARE(rawio::Defaults::load().cameras.size(), qsizetype(1));
    }

    // Informations : les pages audio et vidéo lisent et modifient le paquet, une valeur fausse empêche OK (PhotoCraft)
    void fileInfoMediaPages()
    {
        QSettings().remove(QStringLiteral("fileInfo"));
        const auto forget = qScopeGuard([] { QSettings().remove(QStringLiteral("fileInfo")); });
        MainWindow w;
        w.show();
        Session* s = w.newDocument(20, 10, true)->session();
        s->doc().xmp = "<r:RDF xmlns:r=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\"><r:Description xmlns:dm=\"http://ns.adobe.com/xmp/1.0/DynamicMedia/\" xmlns:k=\"urn:essai\" "
                       "dm:artist=\"Avant\" dm:loop=\"True\" dm:videoFrameRate=\"25\" dm:shotDate=\"2024-05-06T07:08:09\" k:note=\"garde\"/></r:RDF>";
        bool done = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<FileInfoDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            const auto row = [dlg](const char* key) { return dlg->findChild<QLineEdit*>(QStringLiteral("fileInfoMedia.") + QLatin1String(key)); };
            auto* pages = dlg->findChild<QListWidget*>(QStringLiteral("fileInfoCategories"));
            auto* error = dlg->findChild<QLabel*>(QStringLiteral("fileInfoError"));
            auto* raw = dlg->findChild<QPlainTextEdit*>(QStringLiteral("fileInfoRaw"));
            pages->setCurrentRow(6);
            QCOMPARE(row("artist")->text(), QStringLiteral("Avant"));
            QVERIFY(row("sampleRate")->isReadOnly() && !row("artist")->isReadOnly());
            QVERIFY(dlg->findChild<QCheckBox*>(QStringLiteral("fileInfoMedia.loop"))->isChecked());
            row("artist")->setText(QStringLiteral("A & B"));
            // Le titre est celui d'Élémentaire
            auto* title = dlg->findChild<QLineEdit*>(QStringLiteral("fileInfoAudioTitle"));
            title->setFocus();
            QTest::keyClicks(title, QStringLiteral("Film"));
            QCOMPARE(dlg->info().title, std::string("Film"));
            pages->setCurrentRow(7);
            QCOMPARE(row("frameRate")->text(), QStringLiteral("25"));
            QCOMPARE(row("shotDate")->text(), QStringLiteral("2024-05-06 07:08:09"));
            // Une date fausse s'efface, sans effacer celle du paquet
            row("shotDate")->setFocus();
            row("shotDate")->selectAll();
            QTest::keyClicks(row("shotDate"), QStringLiteral("2024-13"));
            QTest::keyClick(row("shotDate"), Qt::Key_Return);
            QVERIFY(dlg->isVisible() && row("shotDate")->text().isEmpty() && error->isVisible());
            QCoreApplication::processEvents();
            pages->setCurrentRow(6);
            row("tempo")->setText(QStringLiteral("vite"));
            pages->setCurrentRow(11); // Données brutes : la raison, sans paquet partiel
            QVERIFY(raw->toPlainText().isEmpty() && error->isVisible() && error->text().startsWith(QStringLiteral("Tempo")));
            dlg->accept();
            QVERIFY(dlg->isVisible());
            row("tempo")->setText(QStringLiteral("120"));
            pages->setCurrentRow(6);
            pages->setCurrentRow(11);
            QVERIFY(raw->toPlainText().contains(QStringLiteral("A &amp; B")) && !error->isVisible());
            dlg->accept();
            QVERIFY(!dlg->isVisible());
            done = true;
        });
        w.command(QStringLiteral("file.fileInfo"))->trigger();
        QVERIFY(done && s->isModified());
        const std::string packet = img::documentXmp(s->doc());
        const img::MediaInfo m = img::readMediaInfo(packet);
        QCOMPARE(m.at("artist"), std::string("A & B"));
        QCOMPARE(m.at("tempo"), std::string("120"));
        QCOMPARE(m.at("shotDate"), std::string("2024-05-06T07:08:09"));
        QVERIFY(packet.find("k:note=\"garde\"") != std::string::npos);
        QCOMPARE(img::readFileInfo(packet).title, std::string("Film"));
    }

    // Image › Dupliquer : le nom vidé, la transparence de l'image fusionnée, ce qui reste ; Alt copie aussitôt (PhotoCraft #14588)
    void duplicateImage()
    {
        MainWindow w;
        w.resize(1000, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(20, 10, false)->session();
        s->addLayer();
        s->doc().layer(1).pixels.fillRect({0, 0, 5, 5}, {255, 0, 0, 255});
        s->setSamplers({QPoint(3, 4)});
        img::newLayerComp(s->doc(), "Essai", "", true, true, true);
        QAction* command = w.command(QStringLiteral("image.duplicate"));
        const auto duplicate = [&](auto&& act) {
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                act(dlg);
                dlg->accept();
            });
            command->trigger();
            return w.currentSession();
        };
        Session* merged = duplicate([](QDialog* dlg) {
            auto* name = dlg->findChild<QLineEdit*>(QStringLiteral("duplicateName"));
            QCOMPARE(name->selectedText(), name->text());
            name->clear();
            dlg->findChild<QCheckBox*>(QStringLiteral("duplicateMerged"))->setChecked(true);
        });
        QVERIFY(merged != s && merged->title().startsWith(QStringLiteral("Sans titre")) && merged->title() != s->title());
        const img::Document& d = merged->doc();
        QCOMPARE(d.layerCount(), 1);
        QVERIFY(!d.layer(0).background && d.layer(0).name == "Calque 1");
        QVERIFY(d.layer(0).pixels.pixel(2, 2).a == 255 && d.layer(0).pixels.pixel(15, 5).a == 0);
        QVERIFY(d.comps.list.empty() && merged->samplers() == std::vector<QPoint>{QPoint(3, 4)});
        QCOMPARE(QString::fromStdString(merged->history().label(0)), QStringLiteral("Dupliquer l'image"));

        // Alt en choisissant la commande dans le menu : pas de boîte, tous les calques et les compositions
        w.findChild<QTabWidget*>(QStringLiteral("documentTabs"))->setCurrentIndex(0);
        QCOMPARE(w.currentSession(), s);
        QMenu menu(&w);
        menu.addAction(command);
        menu.popup(w.mapToGlobal(QPoint(50, 50)));
        QTimer::singleShot(1500, &w, [] { if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->reject(); });
        QTest::mouseClick(&menu, Qt::LeftButton, Qt::AltModifier, menu.actionGeometry(command).center());
        QTest::mouseMove(&w, QPoint(5, 5));
        QVERIFY(w.currentSession() != s && w.currentSession() != merged);
        QCOMPARE(w.currentSession()->doc().layerCount(), 2);
        QCOMPARE(w.currentSession()->doc().comps.list.size(), size_t(1));
        QVERIFY(w.currentSession()->title().endsWith(QStringLiteral(" copie")));
    }
};

static const UiTestsIn<UiTest412Fichiers> registered;

#include "test_412_fichiers.moc"

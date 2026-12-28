#include "common.h"

#include "actionspanel.h"
#include "batchdialog.h"
#include "contourlibrary.h"
#include "core/exif.h"
#include "core/gps.h"
#include "documentio.h"
#include "fileinfodialog.h"
#include "imageio.h"
#include "patternpicker.h"
#include "presetguard.h"
#include "savewebdialog.h"
#include "scriptevents.h"

#include <zlib.h>

// Fichiers, boîtes de dialogue, réglages : règles de PhotoCraft, sixième passage
class UiTest408Fichiers : public UiTests {
    Q_OBJECT

    static bool put(const QString& path, const QByteArray& bytes)
    {
        QFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
    }
    static QByteArray bytesAt(const QString& path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    static QStringList kept() { return QDir(presetguard::folder()).entryList(QDir::Files, QDir::Name); }
    // Le bloc EXIF d'une photo couchée (orientation 6) à 72 ppp, 4000 x 3000, avec sa vignette à la fin
    static QByteArray photoExif()
    {
        QByteArray t;
        QDataStream out(&t, QIODevice::WriteOnly); // gros-boutiste
        const auto entry = [&](quint16 tag, quint16 type, quint32 count, quint32 value) {
            out << tag << type << count;
            if (type == 3) out << quint16(value) << quint16(0);
            else out << value;
        };
        out.writeRawData("MM\0*", 4);
        out << quint32(8) << quint16(6); // le répertoire tient de 8 à 86, puis le nom (6), la résolution (8), le second répertoire
        entry(0x010F, 2, 6, 86);
        entry(0x0112, 3, 1, 6);
        entry(282, 5, 1, 92);
        entry(283, 5, 1, 92);
        entry(296, 3, 1, 2);
        entry(0x8769, 4, 1, 100);
        out << quint32(130);
        out.writeRawData("Canon\0", 6);
        out << quint32(72) << quint32(1);
        out << quint16(2); // 100
        entry(0xA002, 4, 1, 4000);
        entry(0xA003, 4, 1, 3000);
        out << quint32(0);
        out << quint16(2); // 130
        entry(0x0201, 4, 1, 160);
        entry(0x0202, 4, 1, 9);
        out << quint32(0);
        out.writeRawData("VIGNETTE!", 9);
        return t;
    }

private slots:
    // Des actions illisibles restent dans un fichier à part, et l'utilisateur est prévenu une fois (PhotoCraft #3346)
    void unreadableActionsAreKept()
    {
        QDir(presetguard::folder()).removeRecursively(); // les copies d'un passage précédent, qui ne seraient plus annoncées
        const QString key = QStringLiteral("actions/sets");
        const QVariant was = QSettings().value(key);
        QStringList told;
        presetguard::setNotify([&](const QString& text) { told << text; });
        const auto restore = qScopeGuard([&] {
            presetguard::setNotify({});
            was.isValid() ? QSettings().setValue(key, was) : QSettings().remove(key);
        });
        told.clear();
        // Abîmées, puis écrites par une version plus récente
        for (const QByteArray raw : {QByteArray("{\"imagineActions\":1,\"sets\":[{\"name\":\"Mes act"), QByteArray("{\"imagineActions\":2,\"sets\":[]}")}) {
            QSettings().setValue(key, raw);
            const QStringList before = kept();
            told.clear();
            ActionsPanel panel;
            QVERIFY(!panel.sets().empty()); // les actions par défaut
            QCOMPARE(told.size(), 1);
            QVERIFY(told[0].contains(QStringLiteral("Actions")) && told[0].contains(QDir::toNativeSeparators(presetguard::folder())));
            QStringList added = kept();
            for (const QString& name : before) added.removeAll(name);
            QCOMPARE(added.size(), 1);
            QVERIFY(added[0].startsWith(QStringLiteral("actions-sets-")) && added[0].endsWith(QStringLiteral(".json")));
            QCOMPARE(bytesAt(presetguard::folder() + QLatin1Char('/') + added[0]), raw);
            // Au lancement suivant, le même contenu ne se copie ni ne s'annonce plus
            ActionsPanel again;
            QCOMPARE(told.size(), 1);
            panel.setSets({{.name = "Neuf", .actions = {}}});
            const auto now = img::actionsFromJson(QSettings().value(key).toByteArray().toStdString());
            QVERIFY(now && now->size() == 1 && (*now)[0].name == "Neuf");
        }
    }

    // De même pour les autres bibliothèques : ce qui se lit est repris, l'original entier est copié avant tout enregistrement
    void unreadablePresetsAreKept()
    {
        QDir(presetguard::folder()).removeRecursively(); // les copies d'un passage précédent, qui ne seraient plus annoncées
        QStringList told;
        presetguard::setNotify([&](const QString& text) { told << text; });
        const auto quiet = qScopeGuard([] { presetguard::setNotify({}); });
        struct Case {
            QString key;
            QVariant raw;
            std::function<void()> reload;
        };
        const QString square = QStringLiteral("M 0 0 L 100 0 L 100 100 L 0 100 Z");
        const std::vector<Case> cases{
            {QStringLiteral("gradientLibrary"), QByteArray("pas un dégradé").toBase64(), [] { GradientStore::instance().reload(); }},
            {QStringLiteral("swatchLibrary"), QByteArray("pas un nuancier").toBase64(), [] { SwatchStore::instance().reload(); }},
            {QStringLiteral("shapes/library"), QStringList{QStringLiteral("A\tCarré\t") + square, QStringLiteral("A\tAbîmée\tM 0 z")}, [] { ShapeLibrary::instance().reload(); }},
            {QStringLiteral("styles/groups"), QVariantList{QVariantMap{{"name", "S"}, {"items", QStringList{QStringLiteral("AAAA")}}}}, [] { StyleLibrary::instance().reload(); }},
            {QStringLiteral("brushes/library"), QVariantList{QVariantMap{{"name", "Perdue"}, {"w", 3}}}, [] { BrushLibrary::instance().reload(); }},
            {QStringLiteral("toolPresets/list"), QVariantList{QVariantMap{{"name", "Futur"}, {"tool", 9999}}}, [] { ToolPresetLibrary::instance().reload(); }},
        };
        for (const Case& c : cases) {
            const QVariant was = QSettings().value(c.key);
            const auto restore = qScopeGuard([&] {
                was.isValid() ? QSettings().setValue(c.key, was) : QSettings().remove(c.key);
                c.reload();
            });
            QSettings().setValue(c.key, c.raw);
            told.clear();
            const QStringList before = kept();
            c.reload();
            QVERIFY2(told.size() == 1, qPrintable(c.key + QLatin1Char(' ') + told.join(QLatin1Char('|'))));
            QStringList added = kept();
            for (const QString& name : before) added.removeAll(name);
            QVERIFY2(added.size() == 1 && added[0].endsWith(QStringLiteral(".ini")), qPrintable(c.key));
            QCOMPARE(QSettings(presetguard::folder() + QLatin1Char('/') + added[0], QSettings::IniFormat).value(c.key), c.raw);
            c.reload();
            QCOMPARE(told.size(), 1);
        }
        QVERIFY(!SwatchStore::instance().groups().empty() && !GradientStore::instance().groups().empty());

        // Les bibliothèques qui ont leur propre fichier
        const QString data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QVERIFY(QDir().mkpath(data));
        const std::vector<std::pair<QString, std::function<void()>>> files{{QStringLiteral("contours.shc"), [] { ContourLibrary::instance().reload(); }},
                                                                          {QStringLiteral("patterns.bin"), [] { PatternLibrary::instance().reload(); }}};
        for (const auto& [name, reload] : files) {
            const QString path = data + QLatin1Char('/') + name;
            const bool existed = QFile::exists(path);
            const QByteArray was = bytesAt(path), raw = "IMPT9 abîmé " + name.toUtf8();
            const auto restore = qScopeGuard([&] {
                existed ? void(put(path, was)) : void(QFile::remove(path));
                reload();
            });
            QVERIFY(put(path, raw));
            told.clear();
            const QStringList before = kept();
            reload();
            QCOMPARE(told.size(), 1);
            QStringList added = kept();
            for (const QString& old : before) added.removeAll(old);
            QCOMPARE(added.size(), 1);
            QCOMPARE(bytesAt(presetguard::folder() + QLatin1Char('/') + added[0]), raw);
        }
    }

    // Sans copie possible, l'original reste en place : les changements ne sont pas enregistrés
    void uncopiedPresetsAreNotOverwritten()
    {
        QDir(presetguard::folder()).removeRecursively(); // les copies d'un passage précédent, qui ne seraient plus annoncées
        const QString key = QStringLiteral("actions/sets"), folder = presetguard::folder(), aside = folder + QStringLiteral("-essai");
        const QVariant was = QSettings().value(key);
        const bool moved = QDir().exists(folder) && QDir().rename(folder, aside);
        QVERIFY(QDir().mkpath(QFileInfo(folder).path()) && put(folder, "un fichier à la place du dossier"));
        QStringList told;
        presetguard::setNotify([&](const QString& text) { told << text; });
        const QByteArray raw = "{\"imagineActions\":1,\"sets\":[{\"name\":\"À garder";
        QSettings().setValue(key, raw);
        told.clear();
        {
            ActionsPanel panel;
            QCOMPARE(told.size(), 1);
            panel.setSets({{.name = "Neuf", .actions = {}}});
            QCOMPARE(QSettings().value(key).toByteArray(), raw);
            QVERIFY(!presetguard::mayWrite(key));
        }
        QVERIFY(QFile::remove(folder));
        if (moved) QVERIFY(QDir().rename(aside, folder));
        ActionsPanel panel; // la copie redevient possible
        QCOMPARE(told.size(), 2);
        QVERIFY(presetguard::mayWrite(key));
        panel.setSets({{.name = "Neuf", .actions = {}}});
        QVERIFY(QSettings().value(key).toByteArray() != raw);
        presetguard::setNotify({});
        was.isValid() ? QSettings().setValue(key, was) : QSettings().remove(key);
    }

    // Une seule boîte, non modale, pour tous les messages, y compris ceux d'avant la fenêtre
    void unreadablePresetsMessage()
    {
        const QString one = QStringLiteral("essai/un"), two = QStringLiteral("essai/deux");
        const auto restore = qScopeGuard([&] {
            presetguard::setNotify({});
            QSettings().remove(QStringLiteral("essai"));
        });
        presetguard::setNotify({});
        QSettings().setValue(one, QStringLiteral("a") + QString::number(QDateTime::currentMSecsSinceEpoch()));
        QSettings().setValue(two, QStringLiteral("b") + QString::number(QDateTime::currentMSecsSinceEpoch()));
        QVERIFY(presetguard::keep(one, QStringLiteral("Premier")));
        QWidget w;
        w.show();
        presetguard::showWith(&w);
        QVERIFY(presetguard::keep(two, QStringLiteral("Second")));
        const auto boxes = w.findChildren<QMessageBox*>(QStringLiteral("unreadablePresets"));
        QCOMPARE(boxes.size(), 1);
        QVERIFY(!boxes[0]->isModal() && boxes[0]->text().contains(QStringLiteral("Premier")) && boxes[0]->text().contains(QStringLiteral("Second")));
        boxes[0]->button(QMessageBox::Ok)->click();
    }

    // Réinitialiser les préférences garde les préréglages d'éclairage et les styles de texte par défaut
    void resetKeepsUserPresets()
    {
        const QString organization = QCoreApplication::organizationName();
        QCoreApplication::setOrganizationName(QStringLiteral("ImagineTests")); // sans elle, QSettings se dit en erreur
        const auto rename = qScopeGuard([&] { QCoreApplication::setOrganizationName(organization); });
        QHash<QString, QVariant> was;
        for (const QString& key : QSettings().allKeys()) was.insert(key, QSettings().value(key));
        const auto restore = qScopeGuard([&] {
            QSettings().clear();
            for (auto it = was.cbegin(); it != was.cend(); ++it) QSettings().setValue(it.key(), it.value());
        });
        const QStringList mine{QStringLiteral("filter/lightingPresets"), QStringLiteral("type/defaultStyles")};
        for (const QString& key : mine) QSettings().setValue(key, QByteArray("à moi"));
        QSettings().setValue(QStringLiteral("filter/essai"), 1);
        QVERIFY(resetSavedSettings());
        for (const QString& key : mine) QCOMPARE(QSettings().value(key).toByteArray(), QByteArray("à moi"));
        QVERIFY(!QSettings().contains(QStringLiteral("filter/essai")));
    }

    // Préférences › Interface : Apparence, Présentation puis Options (PhotoCraft #15554)
    void interfacePageGroups()
    {
        MainWindow w;
        QStringList titles;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            const QWidget* page = dlg->findChild<QComboBox*>(QStringLiteral("prefsLanguage"));
            while (page && !qobject_cast<QStackedWidget*>(page->parentWidget())) page = page->parentWidget();
            QVERIFY(page);
            auto groups = page->findChildren<QGroupBox*>();
            std::ranges::sort(groups, {}, [&](const QGroupBox* g) { return g->mapTo(page, QPoint()).y(); });
            for (const QGroupBox* g : groups) titles << g->title();
            QVERIFY(groups.size() == 3 && groups[1]->isAncestorOf(dlg->findChild<QWidget*>(QStringLiteral("prefsLanguage"))) &&
                    groups[2]->isAncestorOf(dlg->findChild<QWidget*>(QStringLiteral("prefsShowMenuColors"))));
        });
        w.command(QStringLiteral("edit.preferences.interface"))->trigger();
        QCOMPARE(titles, (QStringList{QStringLiteral("Apparence"), QStringLiteral("Présentation"), QStringLiteral("Options")}));
    }

    // Taille de l'image › Résolution, avec rééchantillonnage : la taille imprimée reste dans une unité physique, les pixels
    // restent en pixels et en pourcentage (PhotoCraft #6979)
    void resolutionKeepsTheUnitsSize()
    {
        for (const auto& [unit, size] : {std::pair(2, QSize(3000, 2400)), std::pair(3, QSize(3000, 2400)), std::pair(1, QSize(720, 576)), std::pair(0, QSize(720, 576))}) {
            MainWindow w;
            Session* s = w.newDocument(720, 576, false)->session();
            s->doc().resolution = 72;
            QTimer::singleShot(0, &w, [&, unit = unit] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                dlg->findChild<QComboBox*>(QStringLiteral("imageUnit"))->setCurrentIndex(unit);
                dlg->findChild<QDoubleSpinBox*>(QStringLiteral("imageResolution"))->setValue(300);
                dlg->accept();
            });
            w.command(QStringLiteral("image.imageSize"))->trigger();
            QCOMPARE(QSize(s->doc().width(), s->doc().height()), size);
            QCOMPARE(s->doc().resolution, 300.0);
        }
    }

    // Un bloc iCCP dont la somme de contrôle est fausse ne donne pas le profil ; un suivant, sain, oui (PhotoCraft #8599)
    void pngSkipsADamagedProfile()
    {
        img::Document doc = Session::documentFromImage(cliImage());
        doc.color.setProfile(img::IccProfile::builtin("adobe-rgb-compat"));
        QVERIFY(doc.color.profile);
        QString error;
        const QByteArray png = imageio::write(doc, QStringLiteral("png"), {}, error);
        const qsizetype at = png.indexOf("iCCP") - 4;
        QVERIFY(at > 0);
        const qsizetype size = 12 + qsizetype(qFromBigEndian<quint32>(png.constData() + at));
        QByteArray broken = png;
        broken[at + size - 1] = char(broken[at + size - 1] ^ 1);
        QTemporaryDir dir;
        const auto profileOf = [&](const QByteArray& bytes) {
            const QString path = dir.filePath(QStringLiteral("a.png"));
            img::Document out;
            return put(path, bytes) && imageio::read(path, {}, out, error) && out.color.profile ? out.color.profile->bytes() : std::vector<uint8_t>();
        };
        QCOMPARE(profileOf(png), doc.color.profile->bytes());
        QVERIFY(profileOf(broken).empty());
        QCOMPARE(profileOf(QByteArray(broken).insert(at + size, png.mid(at, size))), doc.color.profile->bytes());
    }

    // Une image en relief garde son bloc sTER, d'un PNG à l'autre et dans le fichier d'Imagine (PhotoCraft #6063)
    void pngKeepsItsStereoPair()
    {
        QTemporaryDir dir;
        QString error;
        QStringList notes;
        const img::Document plain = Session::documentFromImage(cliImage());
        const QByteArray bytes = imageio::write(plain, QStringLiteral("png"), {}, error);
        const auto open = [&](const QByteArray& png) {
            const QString path = dir.filePath(QStringLiteral("a.png"));
            img::Document out;
            return put(path, png) && documentio::readImage(path, {}, out, error, notes, false) ? out.pngStereo : -2;
        };
        for (const int mode : {0, 1}) {
            const QByteArray marked = pngWithStereo(bytes, mode);
            QCOMPARE(open(marked), mode);
            img::Document doc = plain;
            doc.pngStereo = mode;
            const QByteArray saved = documentio::encodeImage(doc, QStringLiteral("png"), {}, doc, error, &notes);
            QVERIFY(saved.indexOf("sTER") > 0 && saved.indexOf("sTER") < saved.indexOf("IDAT"));
            QCOMPARE(open(saved), mode);
            const std::vector<uint8_t> own = img::encodeDocument(doc);
            img::Document again;
            std::string why;
            QVERIFY(img::decodeDocument(own.data(), own.size(), again, why));
            QCOMPARE(again.pngStereo, mode);
        }
        QByteArray broken = pngWithStereo(bytes, 1);
        const qsizetype at = broken.indexOf("sTER");
        broken[at + 5] = char(broken[at + 5] ^ 1); // somme de contrôle fausse
        QCOMPARE(open(broken), -1);
        QCOMPARE(open(bytes), -1);
        QCOMPARE(documentio::encodeImage(plain, QStringLiteral("png"), {}, plain, error, &notes).indexOf("sTER"), -1);
    }

    // Un lot qui écrit ses fichiers passe l'étape Exporter sous, comme l'Exportation rapide (PhotoCraft #7207)
    void batchSkipsExportAs()
    {
        QTemporaryDir in, out;
        QVERIFY(cliImage().save(in.filePath(QStringLiteral("a.png"))));
        MainWindow w;
        BatchSettings st;
        st.source = BatchSettings::Source::Folder;
        st.inputDir = in.path();
        st.destination = BatchSettings::Destination::Folder;
        st.outputDir = out.path();
        st.droplet = img::Action{.name = "A", .steps = {{"file.export.exportAs", "Exporter sous"}, {"image.adjustments.invert", "Négatif"}}};
        QStringList errors;
        QTimer watch;
        connect(&watch, &QTimer::timeout, &w, [] { if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->reject(); });
        watch.start(50);
        QCOMPARE(w.runBatch(st, &errors), 1);
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char('\n'))));
        QCOMPARE(QDir(in.path()).entryList(QDir::Files).size(), 1);
        QCOMPARE(QDir(out.path()).entryList(QDir::Files).size(), 1);
    }

    // La photo garde ses données EXIF d'un fichier à l'autre, droite et sans sa vignette d'origine (PhotoCraft #7436)
    void photoKeepsItsExif()
    {
        QTemporaryDir dir;
        QString error;
        QStringList notes;
        img::Document doc = Session::documentFromImage(cliImage());
        const QByteArray plain = imageio::write(doc, QStringLiteral("jpg"), {}, error);
        const QByteArray tiff = photoExif();
        const QString photo = dir.filePath(QStringLiteral("photo.jpg"));
        QVERIFY(put(photo, jpegWithExif(plain, tiff)));
        img::Document opened;
        QVERIFY2(documentio::readImage(photo, {}, opened, error, notes, false), qPrintable(error));
        QVERIFY(opened.exif && opened.exif->size() == size_t(tiff.size()));
        QCOMPARE(QString::fromStdString(opened.camera[0]), QStringLiteral("Canon"));
        QCOMPARE(opened.width(), cliImage().height()); // tournée à l'ouverture
        opened.resolution = 240;
        const auto exifOf = [&](const QByteArray& bytes) {
            const img::MetadataBlocks b = img::metadataBlocks({reinterpret_cast<const uint8_t*>(bytes.constData()), size_t(bytes.size())});
            return QByteArray(reinterpret_cast<const char*>(b.exif.data()), qsizetype(b.exif.size()));
        };
        const auto check = [&](const QByteArray& exif) {
            const std::span<const uint8_t> b{reinterpret_cast<const uint8_t*>(exif.constData()), size_t(exif.size())};
            const img::CameraInfo info = img::readCameraInfo(b.data(), b.size());
            const img::CameraRows rows = img::readCamera(b, {});
            return info.make == "Canon" && info.orientation == 1 && std::abs(img::exifDensity(b).x - 240) < 1e-6 && !exif.contains("VIGNETTE") &&
                   rows[6] == std::to_string(opened.width()) + " x " + std::to_string(opened.height());
        };
        for (const char* suffix : {"jpg", "png", "webp", "tif"}) {
            const QByteArray bytes = documentio::encodeImage(opened, QString::fromLatin1(suffix), {}, opened, error, &notes);
            QVERIFY2(check(exifOf(bytes)), suffix);
            const QString path = dir.filePath(QStringLiteral("b.") + QLatin1String(suffix));
            QVERIFY(put(path, bytes));
            img::Document again;
            QVERIFY(documentio::readImage(path, {}, again, error, notes, false));
            QVERIFY2(again.exif && std::abs(again.resolution - 240) < .01 && again.width() == opened.width() && again.height() == opened.height(), suffix);
        }
        // Le fichier d'Imagine et le PSD
        const QString psd = dir.filePath(QStringLiteral("c.psd"));
        QVERIFY2(psdfiles::write(psd, opened, error), qPrintable(error));
        img::Document again;
        QVERIFY(psdfiles::read(psd, again, error));
        QVERIFY(again.exif && check(QByteArray(reinterpret_cast<const char*>(again.exif->data()), qsizetype(again.exif->size()))));
        MainWindow w;
        QVERIFY(w.openFile(photo));
        const QString own = dir.filePath(QStringLiteral("d.imagine"));
        QVERIFY(w.writeFile(w.currentCanvas(), own));
        QVERIFY(w.openFile(own));
        QCOMPARE(*w.currentSession()->doc().exif, *opened.exif);

        // Enregistrer pour le web : seulement avec toutes les métadonnées
        const QImage shown = cliImage();
        for (const auto format : {img::web::Format::Jpeg, img::web::Format::Webp, img::web::Format::Png24, img::web::Format::Png8})
            for (const bool all : {true, false}) {
                img::web::Settings web;
                web.format = format;
                web.metadata = all ? img::web::Metadata::All : img::web::Metadata::Copyright;
                const WebEncoded e = encodeWebImage(shown, web, opened);
                QVERIFY2(e.error.isEmpty(), qPrintable(e.error));
                const QByteArray exif = exifOf(e.bytes);
                QCOMPARE(img::readCameraInfo(reinterpret_cast<const uint8_t*>(exif.constData()), size_t(exif.size())).make == "Canon", all);
            }
    }

    // Extension de fichier : une extension tapée passe en minuscules, sauf d'un fichier qui existe ; en majuscules, le nom
    // proposé l'est aussi (PhotoCraft #1941, #25909)
    void fileExtensionCase()
    {
        QTemporaryDir dir;
        QSettings settings;
        settings.setValue(QStringLiteral("files/lastDir"), dir.path());
        const auto restore = qScopeGuard([] { QSettings().remove(QStringLiteral("prefs/lowercaseExtension")); });
        QString proposed;
        const auto save = [&](bool lower, const QString& typed) {
            Preferences p = Preferences::load();
            p.lowercaseExtension = lower;
            p.save();
            MainWindow w;
            w.newDocument(20, 10, false);
            proposed.clear();
            QTimer timer;
            connect(&timer, &QTimer::timeout, &w, [&] {
                auto* top = QApplication::activeModalWidget();
                if (auto* files = qobject_cast<QFileDialog*>(top)) {
                    auto* edit = files->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"));
                    if (!edit || !proposed.isEmpty()) return;
                    proposed = edit->text();
                    edit->setText(dir.filePath(typed));
                    QMetaObject::invokeMethod(files, "accept", Qt::QueuedConnection);
                } else if (auto* box = qobject_cast<QMessageBox*>(top)) {
                    if (auto* yes = box->button(QMessageBox::Yes)) yes->click();
                }
            });
            timer.start(50);
            w.command(QStringLiteral("file.saveAs"))->trigger();
            return !w.currentSession()->path().isEmpty();
        };
        QVERIFY(save(true, QStringLiteral("CHAT.IMAGINE")));
        QVERIFY(proposed.endsWith(QStringLiteral(".imagine")));
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files), QStringList{QStringLiteral("CHAT.imagine")});
        QVERIFY(save(false, QStringLiteral("CHIEN.IMAGINE")));
        QVERIFY(proposed.endsWith(QStringLiteral(".IMAGINE")));
        QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("CHIEN.IMAGINE"))));
        QVERIFY(save(true, QStringLiteral("CHIEN.IMAGINE")));
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files, QDir::Name), (QStringList{QStringLiteral("CHAT.imagine"), QStringLiteral("CHIEN.IMAGINE")}));
    }

    // Un événement ferme le document que l'étape vient d'enregistrer : l'autre reste ouvert (PhotoCraft #7367)
    void closeStepNeverClosesAnother()
    {
        QTemporaryDir dir;
        const auto image = [&](const char* name) {
            const QString path = dir.filePath(QLatin1String(name));
            QImage im(8, 8, QImage::Format_RGB32);
            im.fill(QColor(200, 10, 10));
            return im.save(path) ? path : QString();
        };
        const QString one = image("un.png"), two = image("deux.png");
        MainWindow w;
        QVERIFY(w.openFile(one));
        QVERIFY(w.openFile(two));
        const QString script = dir.filePath(QStringLiteral("fermer.txt"));
        QFile f(script);
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write("file.close\n") > 0);
        f.close();
        ScriptEvents ev;
        ev.enabled = true;
        ev.bindings = {ScriptBinding{QStringLiteral("saveDocument"), script, {}, {}, QStringLiteral("fermer.txt")}};
        ev.save();
        auto* panel = w.findChild<ActionsPanel*>();
        std::vector<img::ActionSet> sets = ActionsPanel::defaultSets();
        img::ActionStep close{img::kActionPhotoshopStep, "Fermer"};
        close.values = {img::atn::value(img::atn::Op{.kind = img::atn::Op::Kind::Close, .v = {1}})};
        sets[0].actions = {img::Action{"Fermer", 0, false, false, 0, {close}}};
        panel->setSets(sets);
        const auto answer = [&] { // l'arrêt de l'action le dit
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->buttons().last()->click();
        };
        QTimer timer;
        connect(&timer, &QTimer::timeout, &w, answer);
        timer.start(50);
        QVERIFY(!panel->playAction(0, 0));
        QVERIFY(w.currentSession());
        QCOMPARE(w.currentSession()->path(), one);
        // Sans l'événement, l'étape ferme bien le sien
        ev.enabled = false;
        ev.save();
        QVERIFY(w.openFile(two));
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(w.currentSession()->path(), one);
        ScriptEvents{}.save();
    }
};

static const UiTestsIn<UiTest408Fichiers> registered;

#include "test_408_fichiers.moc"

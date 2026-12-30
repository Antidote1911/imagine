#include "common.h"

#include "actionspanel.h"
#include "core/xmp.h"
#include "camerarawdialog.h"
#include "camerarawview.h"
#include "core/exif.h"
#include "core/rawtone.h"
#include "fileinfodialog.h"
#include "imageio.h"
#include "rawopen.h"
#include "rawseries.h"
#include "remote/script.h"
#include "theme.h"

// Fichiers, développement RAW, actions, pilotage : règles de PhotoCraft, dixième passage
class UiTest417Fichiers : public UiTests {
    Q_OBJECT

    static bool put(const QString& path, const QByteArray& bytes)
    {
        QFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
    }
    static QByteArray photo()
    {
        const auto dng = bayerDng();
        return {reinterpret_cast<const char*>(dng.data()), qsizetype(dng.size())};
    }
    // La même, avec un répertoire EXIF : la version et une ouverture de f/4
    static QByteArray photoWithExif()
    {
        QByteArray b = photo();
        const auto put = [&](qsizetype at, unsigned v, int n) {
            for (int i = 0; i < n; ++i) b[at + i] = char(v >> (8 * i));
        };
        const int count = quint8(b[8]);
        const qsizetype tag = 10 + 12 * count, at = b.size();
        put(8, unsigned(count) + 1, 2);
        put(tag, 34665, 2), put(tag + 2, 4, 2), put(tag + 4, 1, 4), put(tag + 8, unsigned(at), 4);
        b.append(QByteArray(2 + 2 * 12 + 4 + 8, 0));
        put(at, 2, 2);
        put(at + 2, 33437, 2), put(at + 4, 5, 2), put(at + 6, 1, 4), put(at + 10, unsigned(at) + 30, 4);
        put(at + 14, 36864, 2), put(at + 16, 7, 2), put(at + 18, 4, 4), put(at + 22, 0x32333230, 4);
        put(at + 30, 4, 4), put(at + 34, 1, 4);
        return b;
    }
    // La même, avec dans un second répertoire le JPEG de l'appareil : la photo, éclaircie et plus chaude
    static QByteArray photoWithJpeg()
    {
        QByteArray b = photo();
        const auto put = [&](qsizetype at, unsigned v, int n) {
            for (int i = 0; i < n; ++i) b[at + i] = char(v >> (8 * i));
        };
        QImage im(256, 192, QImage::Format_RGB32);
        for (int y = 0; y < im.height(); ++y)
            for (int x = 0; x < im.width(); ++x) {
                const double v = std::pow((3000 + 150 * x + 6 * y) / 65535., .6);
                const auto code = [](double linear) { return qRound(255 * std::clamp(double(img::linearToSrgb(float(linear))), 0., 1.)); };
                im.setPixel(x, y, qRgb(code(v * .95), code(v * .8), code(v * .6)));
            }
        QByteArray jpeg;
        QBuffer buffer(&jpeg);
        im.save(&buffer, "JPEG", 95);
        const qsizetype next = 10 + 12 * quint8(b[8]), at = b.size();
        put(next, unsigned(at), 4);
        const std::vector<std::array<unsigned, 4>> tags{{254, 4, 1, 1}, {256, 4, 1, 256}, {257, 4, 1, 192}, {258, 3, 1, 8}, {259, 3, 1, 7}, {262, 3, 1, 6},
                                                        {273, 4, 1, unsigned(at + 2 + 9 * 12 + 4)}, {277, 3, 1, 3}, {279, 4, 1, unsigned(jpeg.size())}};
        b.append(QByteArray(qsizetype(2 + tags.size() * 12 + 4), 0));
        put(at, unsigned(tags.size()), 2);
        for (size_t i = 0; i < tags.size(); ++i) {
            const qsizetype e = at + 2 + qsizetype(i) * 12;
            put(e, tags[i][0], 2), put(e + 2, tags[i][1], 2), put(e + 4, tags[i][2], 4), put(e + 8, tags[i][3], 4);
        }
        return b + jpeg;
    }
    // Les réglages retenus de la fenêtre des photos : oubliés avant et après
    struct Forget {
        Forget() { clear(); }
        ~Forget() { clear(); }
        static void clear()
        {
            QSettings s;
            for (const char* key : {"grid", "gridSize", "sort", "sortReverse", "saveImages", "savePresets"}) s.remove(QLatin1String("cameraRaw/") + QLatin1String(key));
        }
    };
    static void shoot(QWidget& widget, const char* name)
    {
        const QString captures = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (captures.isEmpty()) return;
        widget.show();
        QTest::qWait(200);
        widget.grab().save(captures + '/' + QLatin1String(name) + ".png");
    }

private slots:
    // La grille des photos à la place de l'image, les tris que les données permettent, et le filtre (PhotoCraft #21760)
    void rawGrid()
    {
        const Forget forget;
        QTemporaryDir dir;
        QStringList paths;
        for (const char* n : {"b.dng", "a.nef", "c.nef"}) {
            paths << dir.filePath(QLatin1String(n));
            QVERIFY(put(paths.back(), photo()));
        }
        RawSeriesDialog dlg(nullptr, paths);
        dlg.resize(1280, 800);
        dlg.show();
        auto* film = dlg.findChild<QListWidget*>("rawFilmstrip");
        auto* button = dlg.findChild<QPushButton*>("rawGrid");
        auto* size = dlg.findChild<QSlider*>("rawGridSize");
        QVERIFY(film && button && size && dlg.editor());
        QTRY_VERIFY(!dlg.shots()[2].picture.isNull());
        QVERIFY(dlg.editor()->isVisible() && !size->isVisible());
        shoot(dlg, "raw417-film");
        button->click();
        QVERIFY(!dlg.editor()->isVisible() && size->isVisible() && film->isWrapping());
        QTRY_VERIFY(film->width() > 1200); // toute la largeur
        const int before = film->iconSize().width();
        size->setValue(size->maximum());
        QVERIFY(film->iconSize().width() > before);
        size->setValue(size->minimum());
        QVERIFY(film->iconSize().width() < before);
        const auto order = [&] {
            QStringList out;
            for (int i = 0; i < film->count(); ++i)
                if (!film->item(i)->isHidden()) out << QFileInfo(paths[film->item(i)->data(Qt::UserRole).toInt()]).fileName();
            return out.join(' ');
        };
        dlg.sortBy(rawio::Sort::Name, false);
        QCOMPARE(order(), QStringLiteral("a.nef b.dng c.nef"));
        dlg.sortBy(rawio::Sort::Type, false);
        QCOMPARE(order(), QStringLiteral("b.dng a.nef c.nef"));
        // Le fichier ne dit pas la sensibilité : pas de tri par ISO, et le demander laisse l'ordre d'ajout
        QVERIFY(!dlg.sortable(rawio::Sort::Iso) && dlg.sortable(rawio::Sort::Pixels));
        dlg.sortBy(rawio::Sort::Iso, false);
        QCOMPARE(order(), QStringLiteral("b.dng a.nef c.nef"));
        QVERIFY(dlg.show(1));
        dlg.select({1});
        dlg.rate(2);
        dlg.setLabel(0);
        using F = rawio::Filter;
        dlg.filterBy({.compare = F::AtMost, .stars = 2});
        QCOMPARE(order(), QStringLiteral("b.dng a.nef c.nef")); // sans note : zéro étoile
        dlg.filterBy({.compare = F::Exactly, .stars = 2});
        QCOMPARE(order(), QStringLiteral("a.nef"));
        dlg.filterBy({.labels = {-1}});
        QCOMPARE(order(), QStringLiteral("b.dng c.nef"));
        dlg.filterBy({.labels = {-1}, .type = "nef"});
        QCOMPARE(order(), QStringLiteral("c.nef"));
        dlg.filterBy({});
        // Les commandes de la barre
        dlg.findChild<QPushButton*>("rawFilter")->click();
        QVERIFY(dlg.findChild<QWidget*>("rawFilterBar")->isVisible());
        shoot(dlg, "raw417-grille");
        auto* label = dlg.findChild<QToolButton*>("rawFilterLabel0");
        label->click();
        QCOMPARE(order(), QStringLiteral("a.nef"));
        dlg.setLabel(0); // l'étiquette ôtée : la photo quitte la vue aussitôt
        QCOMPARE(order(), QString());
        label->click();
        QCOMPARE(order(), QStringLiteral("b.dng a.nef c.nef"));
        // La grille est retenue
        QVERIFY(QSettings().value("cameraRaw/grid").toBool());
        dlg.setGrid(false);
        QVERIFY(dlg.editor()->isVisible() && !film->isWrapping());
        dlg.reject();
    }

    // Marquer pour suppression : Terminé met la photo à la corbeille, ici celle d'un dossier de l'essai
    void rawTrash()
    {
        const Forget forget;
        QTemporaryDir dir;
        const QStringList paths{dir.filePath("garde.nef"), dir.filePath("jette.nef")};
        for (const QString& p : paths) QVERIFY(put(p, photo()));
        const QByteArray home = qgetenv("HOME"), data = qgetenv("XDG_DATA_HOME");
        const auto restore = qScopeGuard([&] {
            qputenv("HOME", home);
            data.isNull() ? qunsetenv("XDG_DATA_HOME") : qputenv("XDG_DATA_HOME", data);
        });
        RawSeriesDialog dlg(nullptr, paths);
        QTRY_VERIFY(!dlg.shots()[1].picture.isNull());
        QVERIFY(dlg.show(1));
        dlg.setTrash(true);
        QVERIFY(dlg.shots()[1].trash && !dlg.shots()[0].trash && QFile::exists(paths[1])); // rien avant Terminé
        qputenv("HOME", dir.path().toLocal8Bit());
        qputenv("XDG_DATA_HOME", dir.filePath("donnees").toLocal8Bit());
        const QString place = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
        QVERIFY2(place.startsWith(dir.path()), qPrintable(place));
        QVERIFY(QDir().mkpath(place));
        dlg.finish();
        QVERIFY(QFile::exists(paths[0]) && !QFile::exists(paths[1]));
        QVERIFY(QFile::exists(place + "/Trash/files/jette.nef"));
    }

    // Enregistrer les images : paramètres prédéfinis, et métadonnées gardées dans le JPEG (PhotoCraft #21762)
    void rawSavePresets()
    {
        using rawio::SaveImages;
        const Forget forget;
        QTemporaryDir dir;
        const QString path = dir.filePath("a.dng");
        QVERIFY(put(path, photoWithExif()));
        QVERIFY(SaveImages::presets().isEmpty());
        SaveImages start;
        start.folder = dir.path();
        RawSaveDialog dlg(nullptr, start, path, {}, 1);
        dlg.show();
        auto* presets = dlg.findChild<QComboBox*>("rawSavePreset");
        auto* remove = dlg.findChild<QPushButton*>("rawSavePresetDelete");
        auto* quality = dlg.findChild<QSpinBox*>("rawSaveQuality");
        auto* metadata = dlg.findChild<QComboBox*>("rawSaveMetadata");
        QVERIFY(presets && remove && quality && metadata);
        QCOMPARE(presets->currentIndex(), 0);
        QVERIFY(!remove->isEnabled());
        shoot(dlg, "raw417-enregistrer");
        QVERIFY2(dlg.sizeHint().height() <= 740, qPrintable(QString::number(dlg.sizeHint().height())));
        const auto choose = [&](const QString& data) {
            presets->setCurrentIndex(presets->findData(data));
            emit presets->activated(presets->currentIndex());
        };
        dlg.findChild<QComboBox*>("rawSaveFormat")->setCurrentText("PNG");
        choose("jpeg");
        QCOMPARE(dlg.options().format, QStringLiteral("jpg"));
        QCOMPARE(dlg.options().quality, 10);
        QCOMPARE(presets->currentData().toString(), QStringLiteral("jpeg"));
        quality->setValue(4); // une retouche : personnalisé
        QCOMPARE(presets->currentIndex(), 0);
        metadata->setCurrentIndex(int(img::KeptMetadata::Copyright));
        QTimer::singleShot(0, &dlg, [] {
            auto* ask = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            if (!ask) return;
            ask->setTextValue("Léger / web");
            ask->accept();
        });
        dlg.findChild<QPushButton*>("rawSavePresetAs")->click();
        QCOMPARE(SaveImages::presets(), QStringList{"Léger / web"});
        QCOMPARE(presets->currentText(), QStringLiteral("Léger / web"));
        choose("jpeg");
        choose(":Léger / web");
        QVERIFY(dlg.options().quality == 4 && dlg.options().metadata == img::KeptMetadata::Copyright);
        dlg.options().save();
        QCOMPARE(SaveImages::load().preset, QStringLiteral(":Léger / web"));
        remove->click();
        QVERIFY(SaveImages::presets().isEmpty() && presets->currentIndex() == 0 && !remove->isEnabled());

        const auto model = [&](img::KeptMetadata kept) {
            SaveImages s;
            s.metadata = kept;
            const auto report = rawio::saveImages({{path, {}}}, s);
            img::Document d;
            QString error;
            if (report.files.size() != 1 || !imageio::read(report.files[0], {}, d, error)) return std::string("illisible");
            readFileMetadata(report.files[0], {}, d);
            if (!d.exif) return std::string();
            for (const auto& f : img::exifFields(*d.exif).main)
                if (f.tag == 272) return std::string(f.value.begin(), f.value.end()).substr(0, 7);
            return std::string();
        };
        QCOMPARE(model(img::KeptMetadata::All), std::string("TestCam"));
        QCOMPARE(model(img::KeptMetadata::AllButCameraAndDevelop), std::string());
        QCOMPARE(model(img::KeptMetadata::Copyright), std::string());
    }

    // Paramètres RAW par défaut : le rendu de l'appareil photo, pour toutes les photos ou pour un modèle, gardé dans l'objet
    // dynamique et dans un fichier .imagine (PhotoCraft #17780)
    void rawCameraLook()
    {
        const rawio::Defaults before = rawio::Defaults::load();
        const auto restore = qScopeGuard([&] { before.save(); });
        QTemporaryDir dir;
        const QString with = dir.filePath("avec.dng"), without = dir.filePath("sans.dng");
        QVERIFY(put(with, photoWithJpeg()) && put(without, photo()));
        rawio::Defaults d;
        img::Document doc;
        using Pixel = decltype(doc.layer(0).pixels.pixel(0, 0));
        const auto opened = [&](const QString& path, QStringList* notes = nullptr) {
            d.save();
            QString error;
            doc = img::Document(1, 1);
            return imageio::read(path, {}, doc, error, nullptr, notes) && error.isEmpty() ? doc.layer(0).pixels.pixel(64, 48) : Pixel{};
        };
        const Pixel factory = opened(with);
        QVERIFY(std::abs(factory.r - factory.b) <= 2);
        d.opening = rawio::kCamera;
        QStringList notes;
        const Pixel camera = opened(with, &notes);
        QVERIFY2(camera.g > factory.g + 10 && camera.r > camera.b + 10, qPrintable(QString("%1 %2 %3 / %4").arg(camera.r).arg(camera.g).arg(camera.b).arg(factory.g)));
        QVERIFY(notes.isEmpty());
        QCOMPARE(rawio::Defaults::load().opening, rawio::kCamera);
        // Sans JPEG : réglages d'usine, et une note
        const Pixel plain = opened(without, &notes);
        QVERIFY(plain.g == factory.g && notes.join(' ').contains("appareil"));
        // Par modèle
        d.opening = rawio::kFactory;
        d.byCamera = true;
        d.cameras = {{"Imagine", "TestCam", rawio::kCamera}};
        QCOMPARE(opened(with).r, camera.r);
        d.cameras[0].model = "Autre";
        QCOMPARE(opened(with).r, factory.r);
        d.cameras[0].model = "TestCam";
        d.smart = true;
        opened(with);
        QVERIFY(doc.layer(0).smart && doc.layer(0).smart->raw && doc.layer(0).smart->raw->cameraLook);
        std::string why;
        const auto bytes = img::encodeDocument(doc);
        img::Document back;
        QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), back, why));
        QVERIFY(back.layer(0).smart->raw && back.layer(0).smart->raw->cameraLook);
        // Dans une série aussi
        d.smart = false;
        d.save();
        rawio::SaveImages s;
        s.format = "png";
        const auto report = rawio::saveImages({{with, {}}}, s);
        QCOMPARE(report.files.size(), 1);
        const QColor c = QImage(report.files[0]).pixelColor(64, 48);
        QVERIFY(c.red() > c.blue() + 10);
    }

    // Le rendu de l'appareil photo pose une courbe : à l'ouverture, dans l'aperçu et dans une série, les réglages de ton la défont
    // d'abord et la refont ensuite (PhotoCraft #3815, retone)
    void rawToneUnderTheCameraLook468()
    {
        const rawio::Defaults before = rawio::Defaults::load();
        const auto restore = qScopeGuard([&] { before.save(); });
        QTemporaryDir dir;
        const QString path = dir.filePath("photo.dng");
        const QByteArray data = photoWithJpeg();
        QVERIFY(put(path, data));
        rawio::Defaults d;
        d.opening = rawio::kCamera;
        d.save();
        const rawio::Recipe recipe{{.highlights = -50, .shadows = 100, .dehaze = 30}, {}};
        img::Document base, doc;
        img::RawCurve curve;
        QString error;
        QVERIFY(rawio::decode(std::span(reinterpret_cast<const uint8_t*>(data.constData()), size_t(data.size())), d.method, 300, base, error, curve, true));
        QVERIFY(curve && curve->size() > 2);
        const auto toned = [&](const img::RawCurve& with, const char* profile) {
            img::Document out = base;
            auto& layer = *out.activeLayer();
            const auto area = out.bounds().translated(-layer.x, -layer.y);
            std::vector<float> px(size_t(out.width()) * size_t(out.height()) * 4);
            img::readRgba(layer.pixels, &out.color, area, px.data());
            img::rawTone(px, out.width(), out.height(), recipe.settings, with.get());
            img::writeRgba(layer.pixels, &out.color, area, px.data());
            if (profile) img::convertToProfile(out, img::IccProfile::builtin(profile), {});
            return out;
        };
        const auto apart = [](const img::Document& a, const img::Document& b) {
            int most = 0;
            for (int y = 2; y < a.height(); y += 20)
                for (int x = 2; x < a.width(); x += 20) {
                    const auto p = a.layer(0).pixels.pixel(x, y), q = b.layer(0).pixels.pixel(x, y);
                    most = std::max({most, std::abs(p.r - q.r), std::abs(p.g - q.g), std::abs(p.b - q.b)});
                }
            return most;
        };
        QVERIFY(apart(toned(curve, nullptr), toned({}, nullptr)) > 3);
        // L'ouverture
        std::optional<rawio::Recipe> series = recipe;
        QVERIFY2(rawio::open(path, data, doc, error, nullptr, nullptr, false, &series), qPrintable(error));
        QVERIFY(apart(doc, toned(curve, nullptr)) <= 1); // en ProPhoto, sans conversion
        // L'aperçu : celui d'une image déjà développée, sans réglage
        const auto preview = [&](const img::Document& shown, const img::CameraRaw& settings, const img::RawCurve& with) {
            Session session(shown, "photo");
            CameraRawDialog dlg(nullptr, &session);
            dlg.opening(path, settings, {}, with);
            return dlg.findChild<CameraRawPreview*>()->image();
        };
        const QImage real = preview(base, recipe.settings, curve), wanted = preview(toned(curve, nullptr), {}, {});
        QCOMPARE(real.size(), wanted.size());
        for (int y = 2; y < real.height(); y += 20)
            for (int x = 2; x < real.width(); x += 20) QVERIFY(std::abs(real.pixelColor(x, y).green() - wanted.pixelColor(x, y).green()) <= 1);
        QVERIFY(preview(base, recipe.settings, {}) != real);
        // Enregistrer les images d'une série
        rawio::SaveImages s;
        s.format = "png";
        const auto report = rawio::saveImages({{path, recipe}}, s);
        QCOMPARE(report.files.size(), 1);
        const QImage saved(report.files[0]);
        const img::Document srgb = toned(curve, s.space.toUtf8().constData());
        QCOMPARE(saved.size(), QSize(srgb.width(), srgb.height()));
        for (int y = 2; y < saved.height(); y += 20)
            for (int x = 2; x < saved.width(); x += 20) QVERIFY(std::abs(saved.pixelColor(x, y).green() - srgb.layer(0).pixels.pixel(x, y).g) <= 1);
        // La vignette du film fixe : la courbe de son propre décodage
        const Forget forget;
        RawSeriesDialog film(nullptr, {path});
        const auto& shot = film.shots()[0];
        QTRY_VERIFY_WITH_TIMEOUT(!shot.picture.isNull(), 20000 * kPatience);
        QVERIFY(shot.curve && *shot.curve == *curve);
        img::CameraRaw settings = film.editor()->settings();
        settings.highlights = -50, settings.shadows = 100, settings.dehaze = 30;
        film.editor()->setSettings(settings);
        QTRY_VERIFY_WITH_TIMEOUT(shot.now.settings.dehaze == 30 && !shot.dirty, 20000 * kPatience);
        const img::Document plain = toned({}, "srgb"), right = toned(curve, "srgb");
        QCOMPARE(shot.picture.size(), QSize(right.width(), right.height())); // assez petite pour n'être pas réduite
        int far = 0;
        for (int y = 2; y < right.height(); y += 20)
            for (int x = 2; x < right.width(); x += 20) {
                const int shown = shot.picture.pixelColor(x, y).green();
                QVERIFY(std::abs(shown - right.layer(0).pixels.pixel(x, y).g) <= 1);
                far = std::max(far, std::abs(shown - plain.layer(0).pixels.pixel(x, y).g));
            }
        QVERIFY(far > 3);
    }

    // Raccourcis montrés dans l'ordre Alt, Maj, Ctrl (PhotoCraft #14549)
    void shownShortcutOrder()
    {
        const auto native = [](const char* keys) { return QKeySequence(QLatin1String(keys)).toString(QKeySequence::NativeText); };
#ifndef Q_OS_MACOS
        const QString alt = native("Alt+K").chopped(1), shift = native("Shift+K").chopped(1), ctrl = native("Ctrl+K").chopped(1);
        QCOMPARE(theme::shownKeys(QKeySequence("Ctrl+Alt+Shift+K")), alt + shift + ctrl + 'K');
        QCOMPARE(theme::shownKeys(QKeySequence("Ctrl+Shift++")), shift + ctrl + '+');
#endif
        QCOMPARE(theme::shownKeys(QKeySequence("Ctrl++")), native("Ctrl++"));
        QCOMPARE(theme::shownKeys(QKeySequence("F5")), native("F5"));
        QVERIFY(theme::shownKeys({}).isEmpty());
    }

    // Journal de l'historique détaillé : la commande et les réglages de sa boîte ; le panneau Actions n'enregistre rien
    void historyLogValues()
    {
        const Preferences saved = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(saved); });
        QTemporaryDir dir;
        const QString path = dir.filePath("journal.txt");
        Preferences prefs = saved;
        prefs.historyLog = true;
        prefs.historyLogFile = path;
        prefs.historyLogDetail = 2;
        prefs.save();
        MainWindow w;
        w.show();
        Session* s = w.newDocument(40, 30, true)->session();
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QDoubleSpinBox*>()->setValue(7);
            dlg->accept();
        });
        w.command("filter.blur.gaussianBlur")->trigger();
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString last = QString::fromUtf8(f.readAll()).split('\n', Qt::SkipEmptyParts).last();
        QVERIFY2(last.contains("  filter.blur.gaussianBlur  ") && last.contains('7'), qPrintable(last));
        QVERIFY(w.findChild<ActionsPanel*>()->sets().empty() || !w.findChild<ActionsPanel*>()->recording());
        s->setUnsaved(false);
    }

    // imagine-cli run --control : le fichier de commandes entier est vérifié avant la connexion (PhotoCraft #3669)
    void scriptPreflight()
    {
        const auto why = [](const QByteArray& script) {
            try {
                remote::readScript(script);
            } catch (const cli::Error& e) {
                return e.message;
            }
            return QString();
        };
        const QByteArray good = "{\"command\":\"file.new\",\"saveAs\":\"a\"}\r\n{\"command\":\"x\",\"params\":{\"v\":[\"$a/0/~1k~0\",\"$$a\"]}}";
        const auto steps = remote::readScript(good);
        QCOMPARE(steps.size(), size_t(2));
        QVERIFY(steps[0].saveAs == "a" && steps[0].params.isObject() && steps[1].line == 2);
        const QByteArray ok = "{\"command\":\"x\"}\n";
        for (const auto& [script, line] : std::initializer_list<std::pair<QByteArray, int>>{
                 {"{\"command\":\"x\",\"autre\":1}", 1}, {ok + "\n" + ok, 2}, {ok + "[]", 2}, {ok + "{", 2}, {"{\"params\":{}}", 1}, {"{\"command\":\"  \"}", 1},
                 {"{\"command\":\"x\",\"params\":[]}", 1}, {"{\"command\":\"x\",\"params\":null}", 1}, {"{\"command\":\"x\",\"saveAs\":\"é\"}", 1},
                 {"{\"command\":\"x\",\"saveAs\":\"" + QByteArray(65, 'a') + "\"}", 1}, {"{\"command\":\"x\",\"saveAs\":\"a\"}\n{\"command\":\"x\",\"saveAs\":\"a\"}", 2},
                 {"{\"command\":\"x\",\"saveAs\":\"a\",\"params\":{\"v\":\"$a\"}}", 1}, {"{\"command\":\"x\",\"params\":{\"v\":\"$\"}}", 1},
                 {"{\"command\":\"x\",\"saveAs\":\"a\"}\n{\"command\":\"x\",\"params\":{\"v\":\"$a/~2\"}}", 2}, {QByteArray("{\"command\":\"x\"}\n").repeated(4097), 4097},
                 {"{\"command\":\"x\",\"params\":{\"v\":\"" + QByteArray(256 << 10, 'a') + "\"}}", 1}, {"{\"command\":\"x\",\"params\":{\"v\":" + QByteArray(63, '[') + QByteArray(63, ']') + "}}", 1}}) {
            const QString got = why(script);
            QVERIFY2(got.startsWith(QStringLiteral("ligne %1 du script : ").arg(line)), qPrintable(QString::fromUtf8(script.left(80)) + " -> " + got));
        }
        QVERIFY(!why("").isEmpty() && !why("\xff").isEmpty() && !why(QByteArray((8 << 20) + 1, ' ')).isEmpty());
        QByteArray many;
        for (int i = 0; i <= 256; ++i) many += "{\"command\":\"x\",\"saveAs\":\"a" + QByteArray::number(i) + "\"}\n";
        QVERIFY(why(many).startsWith(QStringLiteral("ligne 257 du script")));

        // Une référence garde le type de sa valeur, et ce qu'elle insère n'est pas relu
        const auto json = [](const char* s) { return *img::json::parse(s); };
        const remote::Captures kept{{"a", json("{\"n\":2.5,\"list\":[true,null,{\"x/y\":\"$b\"}],\"m~\":{}}")}};
        qint64 left = remote::kScriptBytes;
        QCOMPARE(remote::filled(json("{\"$a\":\"$a/n\",\"u\":[\"$a/list/0\",\"$a/list/1\",\"$a/list/2/x~1y\",\"$a/m~0\"],\"d\":\"$$a\",\"t\":\"5 $a\"}"), kept, true, left).dump(),
                 std::string("{\"$a\":2.5,\"u\":[true,null,\"$b\",{}],\"d\":\"$a\",\"t\":\"5 $a\"}"));
        for (const char* missing : {"\"$a/rien\"", "\"$a/list/3\"", "\"$a/list/00\"", "\"$a/list/-\"", "\"$a/n/x\"", "\"$b\""}) QVERIFY_THROWS_EXCEPTION(cli::Error, remote::filled(json(missing), kept, true, left));
        left = 2;
        QVERIFY_THROWS_EXCEPTION(cli::Error, remote::filled(json("\"$a/list\""), kept, true, left));
        remote::Value deep = json("[1]");
        left = remote::kScriptBytes;
        (void)remote::filled(json("\"$a/list\""), kept, true, left, remote::kScriptDepth - 2);
        QVERIFY_THROWS_EXCEPTION(cli::Error, remote::filled(json("\"$a/list\""), kept, true, left, remote::kScriptDepth - 1));
    }

    // Le script joué dans un programme que l'essai lance sur un port libre : les résultats dans l'ordre, l'arrêt à la première
    // erreur, jamais deux envois
    void scriptRemote()
    {
        QTemporaryDir dir;
        const QString tokens = dir.filePath("jeton"), script = dir.filePath("s.jsonl");
        const auto run = [&](const QString& port, const QByteArray& lines, QStringList more = {"--control-token-file", "jeton"}) {
            if (!put(script, lines)) return CliRun();
            return imagineCli(dir.path(), QStringList{"run", "--control", port} + more + QStringList{"s.jsonl"});
        };
        {
            Piloted s({"serve", "--port", "0", "--control-token-file", tokens, "--automation-write-root", dir.path()});
            QVERIFY(s.line(true).contains("control token file"));
            const QByteArray at = s.line(true).trimmed();
            const QString port = QString::fromLatin1(at.mid(at.lastIndexOf(':') + 1));
            QVERIFY(port.toInt() > 0);
            CliRun r = run(port, "{\"command\":\"file.new\",\"params\":{\"width\":64,\"height\":48,\"name\":\"Script\"},\"saveAs\":\"doc\"}\n"
                                 "{\"command\":\"layer.duplicate\"}\n");
            QVERIFY2(r.code == 0, qPrintable(r.err));
            const QStringList out = r.out.split('\n', Qt::SkipEmptyParts);
            QCOMPARE(out.size(), 2);
            QVERIFY(jsonObject(out[0].toUtf8()).value("command") == QStringLiteral("file.new") && out[1].startsWith(QStringLiteral("{\"command\":\"layer.duplicate\",\"result\":")));
            // Un champ du résultat devient un réglage
            const QJsonValue first = jsonObject(out[0].toUtf8()).value("result");
            QString pointer;
            QJsonValue width;
            const std::function<void(const QJsonValue&, const QString&)> look = [&](const QJsonValue& v, const QString& way) {
                if (v.isArray())
                    for (int i = 0; i < v.toArray().size(); ++i) look(v.toArray()[i], way + '/' + QString::number(i));
                else if (v.isObject())
                    for (const QString& k : v.toObject().keys())
                        if (k == "width" && pointer.isEmpty()) pointer = way + "/width", width = v.toObject()[k];
                        else look(v.toObject()[k], way + '/' + k);
            };
            look(first, {});
            QVERIFY2(!pointer.isEmpty() && width.toInt() == 64, qPrintable(out[0]));
            r = run(port, "{\"command\":\"file.new\",\"params\":{\"width\":64,\"height\":48},\"saveAs\":\"doc\"}\n{\"command\":\"file.new\",\"params\":{\"width\":20,\"height\":\"$doc" + pointer.toUtf8() + "\"}}\n");
            QVERIFY2(r.code == 0 && r.out.split('\n')[1].contains(QStringLiteral("\"height\":64")), qPrintable(r.err + r.out));
            // Une commande refusée : la ligne, le code, pas le texte du programme ; la suite ne part pas
            r = run(port, "{\"command\":\"file.new\"}\n{\"command\":\"secret.inconnu\"}\n{\"command\":\"file.new\"}\n");
            QVERIFY2(r.code == 1 && r.out.count('\n') == 1 && r.err.contains(QStringLiteral("ligne 2 du script")) && r.err.contains("unknown_command") && !r.err.contains("secret"), qPrintable(r.err));
            // Un champ absent du résultat arrête avant l'envoi
            r = run(port, "{\"command\":\"file.new\",\"saveAs\":\"d\"}\n{\"command\":\"file.new\",\"params\":{\"width\":\"$d/rien\"}}\n");
            QVERIFY(r.code == 1 && r.out.count('\n') == 1 && r.err.contains(QStringLiteral("ligne 2 du script")));
            // Une ligne fausse, même la dernière : rien n'est envoyé
            r = run(port, "{\"command\":\"file.new\"}\n{\"command\":5}\n");
            QVERIFY(r.code == 1 && r.out.isEmpty() && r.err.contains(QStringLiteral("ligne 2 du script")));
            // Les dossiers accordés restent ceux du programme
            r = run(port, "{\"command\":\"file.open\",\"params\":{\"path\":\"/etc/passwd\"}}\n");
            QVERIFY(r.code == 1 && r.out.isEmpty());
            // Un autre jeton : aucune ligne n'est en cause
            QVERIFY(put(dir.filePath("autre"), remote::newToken().toLatin1()));
            QVERIFY(QFile::setPermissions(dir.filePath("autre"), QFileDevice::ReadOwner | QFileDevice::WriteOwner));
            r = run(port, "{\"command\":\"file.new\"}\n", {"--token-file", "autre"});
            QVERIFY2(r.code == 1 && r.out.isEmpty() && !r.err.contains("ligne") && r.err.contains(QStringLiteral("Aucune commande n'a été envoyée")), qPrintable(r.err));
#ifndef Q_OS_WIN
            QVERIFY(QFile::setPermissions(dir.filePath("autre"), QFileDevice::ReadOwner | QFileDevice::ReadGroup));
            r = run(port, "{\"command\":\"file.new\"}\n", {"--token-file", "autre"});
            QVERIFY(r.code == 1 && r.err.contains("chmod 600"));
#endif
            s.p.kill(); // le programme de l'essai
            QVERIFY(s.p.waitForFinished());
            r = run(port, "{\"command\":\"file.new\"}\n");
            QVERIFY(r.code == 1 && r.err.contains(QStringLiteral("ligne 1 du script")) && r.err.contains(QStringLiteral("n'a pas été envoyée")));
        }
        // Erreurs d'usage
        const QByteArray one = "{\"command\":\"file.new\"}\n";
        for (const QStringList& bad : {QStringList{}, {"--control-token-file", "jeton", "--token-file", "jeton"}, {"--control-token-file", "jeton", "--out", "a.png"}, {"--control-token-file", "jeton", "--cmd", "x"},
                                       {"--control-token-file", "jeton", "--new", "{}"}, {"--control-token-file", "jeton", "--quality", "80"}}) {
            const CliRun r = run("5000", one, bad);
            QVERIFY2(r.code == 2 && r.out.isEmpty(), qPrintable(bad.join(' ') + r.err));
        }
        for (const char* port : {"0", "65536", "x", "127.0.0.1:5000"}) QCOMPARE(run(QLatin1String(port), one).code, 2);
        QCOMPARE(imagineCli(dir.path(), {"run", "--control", "5000", "--control-token-file", "jeton"}).code, 2);
        QCOMPARE(imagineCli(dir.path(), {"run", "s.jsonl", "--control-token-file", "jeton", "--out", "a.png"}).code, 2);
        qputenv("IMAGINE_CONTROL_TOKEN", remote::newToken().toLatin1());
        const auto clear = qScopeGuard([] { qunsetenv("IMAGINE_CONTROL_TOKEN"); });
        QCOMPARE(run("5000", one).code, 2); // un jeton et un fichier de jeton
    }

    // La réponse perdue : la commande a pu se faire, et elle n'est pas renvoyée
    void scriptLostReply()
    {
        const QString token = remote::newToken();
        int calls = 0;
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            QTcpSocket* s = server.nextPendingConnection();
            auto hand = std::make_shared<remote::Handshake>();
            auto in = std::make_shared<bool>(false);
            connect(s, &QTcpSocket::readyRead, s, [&, s, hand, in] {
                while (s->canReadLine()) {
                    const QByteArray line = s->readLine();
                    if (*in) {
                        ++calls;
                        s->abort();
                        return;
                    }
                    remote::Value reply;
                    *in = hand->answer(line, token, reply) == remote::Handshake::Step::Accepted;
                    s->write(remote::encoded(reply));
                }
            });
        });
        remote::Bridge::Fate fate{};
        std::unique_ptr<QThread> t(QThread::create([&, port = server.serverPort()] {
            remote::Bridge bridge(port, token);
            (void)remote::attempt([&] { bridge.call("engine.execute", remote::Value::object()); });
            fate = bridge.fate();
        }));
        t->start();
        QVERIFY(QTest::qWaitFor([&] { return t->isFinished(); }, 20000));
        t->wait();
        QVERIFY(fate == remote::Bridge::Fate::Uncertain);
        QTest::qWait(50);
        QCOMPARE(calls, 1);
    }
};

static const UiTestsIn<UiTest417Fichiers> registered;
#include "test_417_fichiers.moc"

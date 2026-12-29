#include "common.h"

#include "actionspanel.h"
#include "batchdialog.h"
#include "core/autoalign.h"
#include "core/color.h"
#include "core/imagefile.h"
#include "core/jxlfile.h"
#include "core/psd/atn.h"
#include "documentio.h"
#include "imageio.h"
#include "imageprocessor.h"
#include "optionsbar.h"
#include "preferences.h"
#include "printdialog.h"
#include "rawbytes.h"

#ifdef Q_OS_LINUX
#include <sys/xattr.h>
#endif

// Aperçus d'un RAW illisible, Photoshop Raw, étape Alignement automatique d'un .atn, calques vers fichiers, droplet, attributs
// d'un fichier remplacé : douzième passage
class UiTest419Fichiers : public UiTests {
    Q_OBJECT

    static bool put(const QString& path, const QByteArray& bytes)
    {
        QFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
    }
    static QByteArray bytes(const QString& path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    static void set(QByteArray& b, qsizetype at, unsigned v, int n)
    {
        for (int i = 0; i < n; ++i) b[at + i] = char(v >> (8 * i));
    }
    static QByteArray jpeg(QImage::Format format)
    {
        QImage im(64, 48, format);
        im.fill(format == QImage::Format_Grayscale8 ? QColor(90, 90, 90) : QColor(200, 40, 40));
        QByteArray out;
        QBuffer buffer(&out);
        im.save(&buffer, "JPEG", 95);
        return out;
    }
    // Un répertoire TIFF de quatre colonnes : étiquette, type, nombre, valeur
    static QByteArray directory(const std::vector<std::array<unsigned, 4>>& tags)
    {
        QByteArray b(qsizetype(2 + tags.size() * 12 + 4), 0);
        set(b, 0, unsigned(tags.size()), 2);
        for (size_t i = 0; i < tags.size(); ++i) {
            const qsizetype e = 2 + qsizetype(i) * 12;
            set(b, e, tags[i][0], 2), set(b, e + 2, tags[i][1], 2), set(b, e + 4, tags[i][2], 4), set(b, e + 8, tags[i][3], 4);
        }
        return b;
    }
    // Une photo dont les données du capteur ne se lisent pas : compression inconnue, ou places après la fin du fichier (damaged,
    // sans l'étiquette d'un DNG) ; l'image de l'appareil est dans le second répertoire
    static QByteArray photo(const QByteArray& preview, unsigned compression, bool damaged = false, bool adobe = false)
    {
        const auto dng = bayerDng();
        QByteArray b(reinterpret_cast<const char*>(dng.data()), qsizetype(dng.size()));
        const auto entry = [](int i) { return qsizetype(10 + 12 * i); };
        if (damaged) {
            set(b, entry(16), 50000, 2);
            set(b, entry(8) + 8, unsigned(b.size()) + 100000, 4);
        } else set(b, entry(4) + 8, 50000, 2);
        if (adobe) { // à la place de la dernière étiquette, qui n'est pas lue : ColorSpace non calibré, InteropIndex R03
            const unsigned exif = unsigned(b.size()), interop = exif + 2 + 2 * 12 + 4;
            b += directory({{0xA001, 3, 1, 0xFFFF}, {0xA005, 4, 1, interop}});
            b += directory({{1, 2, 4, 0x00333052}});
            const int last = quint8(b[8]) - 1;
            set(b, entry(last), 34665, 2), set(b, entry(last) + 2, 4, 2), set(b, entry(last) + 4, 1, 4), set(b, entry(last) + 8, exif, 4);
        }
        const qsizetype at = b.size();
        set(b, entry(quint8(b[8])), unsigned(at), 4);
        const unsigned place = unsigned(at + 2 + 9 * 12 + 4);
        return b + directory({{254, 4, 1, 1}, {256, 4, 1, 64}, {257, 4, 1, 48}, {258, 3, 1, 8}, {259, 3, 1, compression}, {262, 3, 1, 6}, {273, 4, 1, place}, {277, 3, 1, 3},
                              {279, 4, 1, unsigned(preview.size())}}) +
               preview;
    }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // L'image que l'appareil a mise dans un RAW illisible : données abîmées, JPEG XL, Adobe RVB lu dans l'EXIF, niveaux de gris
    void rawPreviewKinds()
    {
        QTemporaryDir dir;
        const auto open = [&](const char* name, const QByteArray& data, img::Document& doc, QStringList& notes) {
            const QString path = dir.filePath(QLatin1String(name));
            QString error;
            notes.clear();
            return put(path, data) && imageio::read(path, {}, doc, error, nullptr, &notes);
        };
        img::Document doc;
        QStringList notes;
        QVERIFY(open("abimee.nef", photo(jpeg(QImage::Format_RGB32), 7, true), doc, notes));
        QVERIFY(doc.width() == 64 && doc.height() == 48);
        QVERIFY2(notes.size() == 1 && notes[0].contains(QStringLiteral("abîmées")), qPrintable(notes.join(' ')));
        QVERIFY(!doc.color.profile);

        img::FlatImage flat;
        QVERIFY(flat.allocate(64, 48, {img::ColorMode::Rgb, img::SampleType::U8}));
        for (size_t i = 0; i < flat.pixels(); ++i) flat.at(i)[0] = 20, flat.at(i)[1] = 180, flat.at(i)[2] = 60, flat.at(i)[3] = 255;
        std::string why;
        const auto xl = img::encodeJxl(flat, 100, why);
        QVERIFY2(!xl.empty(), why.c_str());
        QVERIFY(open("xl.dng", photo(QByteArray(reinterpret_cast<const char*>(xl.data()), qsizetype(xl.size())), 52546), doc, notes));
        QVERIFY2(notes.size() == 1 && notes[0].contains(QStringLiteral("JPEG XL")) && !notes[0].contains(QStringLiteral("abîmées")), qPrintable(notes.join(' ')));
        const img::Rgba8 green = doc.layer(0).pixels.pixel(10, 10);
        QVERIFY(doc.width() == 64 && green.r == 20 && green.g == 180 && green.b == 60);

        QVERIFY(open("adobe.dng", photo(jpeg(QImage::Format_RGB32), 7, false, true), doc, notes));
        QVERIFY(doc.color.profile && doc.color.profile->bytes() == img::IccProfile::builtin("adobe-rgb-compat")->bytes());

        QVERIFY(open("gris.dng", photo(jpeg(QImage::Format_Grayscale8), 7, false, true), doc, notes));
        QVERIFY(doc.color.format.mode == img::ColorMode::Grayscale && doc.color.format.sample == img::SampleType::U8);
        QVERIFY(std::abs(int(doc.layer(0).pixels.pixel(10, 10).r) - 90) <= 1);
    }

    // Ouvrir sous › Photoshop Raw : la boîte part d'un carré, n'accepte que ce qui remplit le fichier, et l'étape se rejoue sans elle
    void photoshopRaw()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("notes.txt"));
        QByteArray grey;
        for (int i = 0; i < 16; ++i) grey.append(char(i * 16));
        QVERIFY(put(path, grey));
        const auto start = rawbytes::guess(16);
        QVERIFY(start.width == 4 && start.height == 4 && rawbytes::guess(15).width == 0);
        std::optional<rawbytes::Layout> given;
        const auto answer = [&](const std::function<void(QDialog*, QPushButton*)>& fill) {
            QTimer::singleShot(0, qApp, [&, fill] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg && dlg->objectName() == QLatin1String("rawBytesDialog"));
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* ok = dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
                fill(dlg, ok);
                if (ok->isEnabled()) dlg->accept();
            });
            given = rawbytes::ask(nullptr, path);
        };
        const auto spin = [](QDialog* d, const char* name) { return d->findChild<QSpinBox*>(QLatin1String(name)); };
        answer([&](QDialog* d, QPushButton* ok) {
            QVERIFY(ok->isEnabled() && spin(d, "rawWidth")->value() == 4);
            spin(d, "rawHeader")->setValue(4);
            QVERIFY(!ok->isEnabled() && !d->findChild<QLabel*>(QStringLiteral("rawNote"))->text().isEmpty());
            spin(d, "rawHeight")->setValue(3);
            QVERIFY(ok->isEnabled());
            const QString captures = qEnvironmentVariable("IMAGINE_CAPTURES");
            if (!captures.isEmpty()) d->grab().save(captures + QStringLiteral("/photoshop-raw.png"));
        });
        QVERIFY(given && given->width == 4 && given->height == 3 && given->header == 4);
        answer([&](QDialog* d, QPushButton* ok) {
            spin(d, "rawWidth")->setValue(0);
            QVERIFY(!ok->isEnabled());
        });
        QVERIFY(!given);

        MainWindow w;
        QVERIFY(w.openFile(path, rawbytes::Layout{4, 3, 1, 8, false, true, 4}.text()));
        Session* s = w.currentSession();
        QVERIFY(s->doc().color.format.mode == img::ColorMode::Grayscale && s->doc().hasBackground() && s->path().isEmpty());
        QCOMPARE(int(s->doc().layer(0).pixels.pixel(1, 1).r), 9 * 16);
        // Une étape Ouvrir garde les réglages
        auto* actions = w.actionsPanel();
        const std::string format = rawbytes::Layout{2, 8, 1, 8, false, true, 0}.text().toStdString();
        img::ActionStep step{.command = img::kActionPhotoshopStep, .label = "Ouvrir"};
        step.values = {img::atn::value({.kind = img::atn::Op::Kind::Open, .text = img::atn::joined(path.toStdString(), format)})};
        QVERIFY(actions->playSteps({step}));
        QVERIFY(w.currentSession()->doc().width() == 2 && w.currentSession()->doc().height() == 8);

        // 16 bits, trois couches : entrelacées ou non, dans les deux ordres
        img::Document doc;
        QString error;
        for (const bool ibm : {false, true})
            for (const bool interleaved : {false, true}) {
                QByteArray data;
                const std::array<std::array<unsigned, 3>, 2> pixels{{{65535, 0, 32896}, {0, 65535, 257}}};
                const auto sample = [&](unsigned v) {
                    data.append(char(ibm ? v : v >> 8));
                    data.append(char(ibm ? v >> 8 : v));
                };
                for (size_t a = 0; a < (interleaved ? 2u : 3u); ++a)
                    for (size_t b = 0; b < (interleaved ? 3u : 2u); ++b) sample(interleaved ? pixels[a][b] : pixels[b][a]);
                QVERIFY(put(path, data));
                QVERIFY2(rawbytes::read(path, {2, 1, 3, 16, ibm, interleaved, 0}, doc, error), qPrintable(error));
                QVERIFY(doc.color.format.sample == img::SampleType::U16);
                const auto one = doc.layer(0).pixels.pixel(0, 0), two = doc.layer(0).pixels.pixel(1, 0);
                QVERIFY(one.r == 255 && one.g == 0 && one.b == 128 && two.r == 0 && two.g == 255 && two.b == 1);
            }
        QVERIFY(!rawbytes::read(path, {3, 1, 3, 16, false, true, 0}, doc, error) && !error.isEmpty());
        QVERIFY(!rawbytes::layout(QStringLiteral("psraw:0,1,1,8,0,1,0")) && !rawbytes::layout(QStringLiteral("psraw:1,1,2,8,0,1,0")) && !rawbytes::layout(QStringLiteral("psd")));
    }

    // Alignement automatique des calques, enregistré puis relu d'un .atn (PhotoCraft #14201)
    void autoAlignStep()
    {
        namespace atn = img::atn;
        MainWindow w;
        Session* s = w.newDocument(80, 60, true)->session();
        for (int k = 0; k < 2; ++k) {
            s->addLayer();
            for (int i = 0; i < 40; ++i) s->doc().activeLayer()->pixels.fillRect({(i * 37) % 70 + k, (i * 23) % 50, 6, 5}, {uint8_t(i * 6), uint8_t(255 - i * 5), uint8_t(i * 3), 255});
            s->commit(QStringLiteral("Calque"));
        }
        s->selectLayerRange(1, {1, 2});
        auto* actions = w.actionsPanel();
        const auto saved = actions->sets();
        const auto restore = qScopeGuard([&] { actions->stop(); actions->setSets(saved); });
        actions->setSets({img::ActionSet{"Essai", {img::Action{.name = "Aligner"}}}});
        actions->select({0, 0, -1});
        actions->startRecording();
        QTimer closer;
        connect(&closer, &QTimer::timeout, &w, [&] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!d) return;
            if (auto* radio = d->findChild<QRadioButton*>(QStringLiteral("autoAlign_cylindrical"))) {
                radio->setChecked(true);
                d->findChild<QCheckBox*>(QStringLiteral("autoAlignGeometric"))->setChecked(true);
                d->findChild<QCheckBox*>(QStringLiteral("autoAlignVignette"))->setChecked(true);
            }
            d->accept();
        });
        closer.start(20);
        QTRY_VERIFY(w.command(QStringLiteral("edit.autoAlignLayers"))->isEnabled());
        w.command(QStringLiteral("edit.autoAlignLayers"))->trigger();
        closer.stop();
        actions->stop();
        auto sets = actions->sets();
        QCOMPARE(sets[0].actions[0].steps.size(), size_t(1));
        const std::vector<std::string> expected{"b:0", "b:0", "b:0", "b:1", "b:0", "b:0", "b:1", "b:1"};
        QCOMPARE(sets[0].actions[0].steps[0].values, expected);
        // Chaque projection passe par le fichier et en revient
        auto one = sets[0].actions[0].steps[0];
        sets[0].actions[0].steps.clear();
        for (size_t i = 0; i < 6; ++i)
            for (const char* box : {"b:0", "b:1"}) {
                one.values.assign(8, "b:0");
                one.values[i] = "b:1";
                one.values[6] = box;
                sets[0].actions[0].steps.push_back(one);
            }
        atn::Report out, in;
        const auto file = atn::write(sets, out);
        QVERIFY(!file.empty() && out.own.empty());
        QVERIFY(QByteArrayView(reinterpret_cast<const char*>(file.data()), qsizetype(file.size())).contains(QByteArrayView("sceneCollage")));
        const auto back = atn::read(file, in);
        QVERIFY(back.size() == 1 && back[0].actions.size() == 1 && back[0].actions[0].steps.size() == 12);
        for (size_t i = 0; i < 12; ++i) {
            QCOMPARE(back[0].actions[0].steps[i].command, std::string("edit.autoAlignLayers"));
            QCOMPARE(back[0].actions[0].steps[i].values, sets[0].actions[0].steps[i].values);
        }
        // Une projection inconnue : l'étape n'est pas jouée à moitié
        QByteArray strange(reinterpret_cast<const char*>(file.data()), qsizetype(file.size()));
        strange.replace("sceneCollage", "fisheyeCurve");
        const auto odd = atn::read({reinterpret_cast<const uint8_t*>(strange.constData()), size_t(strange.size())}, in);
        QVERIFY(odd.size() == 1);
        QVERIFY(std::ranges::count(odd[0].actions[0].steps, std::string("edit.autoAlignLayers"), &img::ActionStep::command) == 10);
    }

    // Calques vers fichiers : un calque de réglage est un PNG vide, un TIFF est sur du blanc, un nom trop long arrête tout avant le
    // premier fichier, un arrière-plan seul n'a rien à séparer (PhotoCraft #13966, #13967, #13968, #15201)
    void layersToFilesRules()
    {
        QTemporaryDir dir;
        MainWindow w;
        Session* s = w.newDocument(20, 10, true)->session();
        QString told;
        const auto listen = [&](auto&& run) {
            told.clear();
            QTimer closer;
            connect(&closer, &QTimer::timeout, &w, [&] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) told = box->text(), box->accept();
                else if (auto* other = qobject_cast<QDialog*>(QApplication::activeModalWidget())) told = QStringLiteral("boîte"), other->reject();
            });
            closer.start(20);
            run();
        };
        listen([&] { w.command(QStringLiteral("file.export.layersToFiles"))->trigger(); });
        QVERIFY2(told.contains(QStringLiteral("plusieurs calques")), qPrintable(told));

        s->addLayer();
        s->doc().activeLayer()->name = "Rouge";
        s->doc().activeLayer()->pixels.fillRect({2, 2, 5, 5}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Calque"));
        s->editLayers([](img::Document& d) {
            img::Layer l;
            l.name = "Inverser";
            l.adjustment = std::make_shared<const img::Adjustment>(img::Adjustment{.kind = img::Adjustment::Kind::Invert});
            l.mask.emplace();
            std::vector<img::Layer> layers = d.layers();
            layers.push_back(std::move(l));
            d.restore(std::move(layers), 2);
            return true;
        }, QStringLiteral("Réglage"));
        const auto files = [&](const char* sub, const QString& format, bool trim) {
            const QString out = dir.filePath(QLatin1String(sub));
            QDir().mkpath(out);
            w.exportLayers(s, out, QStringLiteral("p"), format, true, trim, false);
            return QDir(out).entryList(QDir::Files, QDir::Name);
        };
        QCOMPARE(files("png", QStringLiteral("png"), true), (QStringList{QStringLiteral("p_0000_Inverser.png"), QStringLiteral("p_0001_Rouge.png"), QStringLiteral("p_0002_Arrière-plan.png")}));
        const QImage blank(dir.filePath(QStringLiteral("png/p_0000_Inverser.png")));
        QVERIFY(blank.size() == QSize(20, 10) && qAlpha(blank.pixel(5, 5)) == 0);
        QCOMPARE(QImage(dir.filePath(QStringLiteral("png/p_0001_Rouge.png"))).size(), QSize(5, 5));
        QCOMPARE(files("tif", QStringLiteral("tif"), false).size(), 2); // les autres formats passent le réglage
        img::FlatImage flat;
        std::string why;
        const QByteArray tiff = bytes(dir.filePath(QStringLiteral("tif/p_0001_Rouge.tif")));
        QVERIFY(img::decodeTiff({tiff.begin(), tiff.end()}, flat, why));
        QVERIFY(!flat.alpha && flat.at(0)[0] == 255 && flat.at(0)[1] == 255 && flat.at(3 * 20 + 3)[0] == 255 && flat.at(3 * 20 + 3)[1] == 0);
        // Un masque qui cache quelque chose : pas de fichier
        s->doc().layer(2).mask.emplace(uint8_t(0));
        QCOMPARE(files("masque", QStringLiteral("png"), false).size(), 2);
        s->doc().layer(1).name = std::string(250, 'a');
        QStringList none;
        listen([&] { none = files("long", QStringLiteral("png"), false); });
        QVERIFY(none.isEmpty());
        QVERIFY2(told.contains(QStringLiteral("255 octets")), qPrintable(told));
    }

    // Un droplet passe ce qui n'est pas une image ; les lots prennent aussi les documents à calques des autres logiciels
    // (PhotoCraft #13717, OPENABLE)
    void dropletSkipsOthers()
    {
        QTemporaryDir dir;
        QImage im(6, 4, QImage::Format_RGB32);
        im.fill(Qt::blue);
        const QString image = dir.filePath(QStringLiteral("a.png")), text = dir.filePath(QStringLiteral("b.txt"));
        QVERIFY(im.save(image) && put(text, "bonjour"));
        QVERIFY(put(dir.filePath(QStringLiteral("c.ora")), "x") && put(dir.filePath(QStringLiteral("d.XCF.GZ")), "x"));
        QCOMPARE(processorFolderFiles(dir.path(), false).size(), 3);
        QVERIFY(processorReadable(image) && !processorReadable(text));
        MainWindow w;
        BatchSettings st;
        st.source = BatchSettings::Source::Files;
        st.files = {text, image};
        st.destination = BatchSettings::Destination::None;
        st.droplet = img::Action{.name = "A", .steps = {img::ActionStep{"image.adjustments.invert", "Inverser"}}};
        QStringList errors;
        QCOMPARE(w.runBatch(st, &errors), 1);
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join(' ')));
    }

    // Exportation rapide : un JPEG progressif (PhotoCraft #13825)
    void quickJpegIsProgressive()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.newDocument(40, 30, true);
        const QString path = dir.filePath(QStringLiteral("rapide.jpg"));
        QVERIFY(w.quickExportPng(w.currentCanvas(), path));
        const QByteArray data = bytes(path);
        QVERIFY(data.contains(QByteArray::fromHex("ffc2")) && !data.contains(QByteArray::fromHex("ffc00011")));
    }

    // Taille de la zone de travail : la sélection part avec l'ancienne taille, et Annuler rend les deux (PhotoCraft #14539)
    void canvasSizeDropsSelection()
    {
        MainWindow w;
        Session* s = w.newDocument(60, 40, true)->session();
        s->selectAll();
        QVERIFY(s->doc().hasSelection());
        s->resizeCanvas(QRect(-5, -5, 80, 60), {255, 255, 255, 255});
        QVERIFY(s->doc().width() == 80 && !s->doc().hasSelection());
        s->undo();
        QVERIFY(s->doc().width() == 60 && s->doc().hasSelection());
    }

    // Enregistrer par-dessus un fichier garde ses attributs étendus : étiquettes, provenance (PhotoCraft #6603)
    void savedFileKeepsAttributes()
    {
#ifdef Q_OS_LINUX
        QTemporaryDir dir;
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(12, 8, true);
        for (const char* name : {"a.imagine", "a.psd", "a.png", "a.ora"}) {
            const QString path = dir.filePath(QLatin1String(name));
            const QByteArray file = QFile::encodeName(path);
            QVERIFY(w.writeFile(canvas, path));
            if (::setxattr(file.constData(), "user.xdg.tags", "vacances", 8, 0) != 0) QSKIP("Ce disque n'a pas d'attributs étendus.");
            QVERIFY(w.writeFile(canvas, path));
            char value[16]{};
            QVERIFY2(::getxattr(file.constData(), "user.xdg.tags", value, sizeof value) == 8 && std::strcmp(value, "vacances") == 0, name);
        }
#else
        QSKIP("Linux seulement.");
#endif
    }

    // Barre d'options étroite : icônes seules, qui commandent les mêmes réglages, et retour au texte (PhotoCraft #26019)
    void narrowOptionsBar()
    {
        Preferences p = Preferences::load();
        QVERIFY(!p.narrowOptions);
        p.narrowOptions = true;
        p.save();
        QVERIFY(Preferences::load().narrowOptions);
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        w.newDocument(40, 30, true);
        auto* bar = w.findChild<OptionsBar*>();
        auto* box = bar->findChild<QCheckBox*>(QStringLiteral("moveAutoSelect"));
        auto* button = bar->findChild<QToolButton*>(QStringLiteral("moveAutoSelectNarrow"));
        QVERIFY(box && button && box->isHidden() && !button->isHidden() && !button->toolTip().isEmpty());
        const bool before = w.tools().move.autoSelect;
        button->click();
        QVERIFY(w.tools().move.autoSelect != before && box->isChecked() != before);
        const auto wide = [&](const char* name) {
            const auto all = bar->findChildren<QPushButton*>(QLatin1String(name));
            return all.isEmpty() ? -1 : int(std::count_if(all.begin(), all.end(), [](QPushButton* b) { return !b->text().isEmpty() || b->icon().isNull(); }));
        };
        for (const char* name : {"selectSubject", "selectAndMask", "notesClearAll", "countClear"}) QVERIFY2(wide(name) == 0, name);
        for (QPushButton* b : bar->findChildren<QPushButton*>(QStringLiteral("selectSubject"))) QVERIFY(!b->toolTip().isEmpty());
        w.setTool(Tool::Move);
        QApplication::processEvents();
        QVERIFY(w.grab().save(qEnvironmentVariable("IMAGINE_CAPTURES", QDir::tempPath()) + QStringLiteral("/barre-etroite.png")));
        bar->setNarrow(false);
        QVERIFY(!box->isHidden() && button->isHidden());
        for (QPushButton* b : bar->findChildren<QPushButton*>(QStringLiteral("selectSubject"))) QVERIFY(!b->text().isEmpty() && b->icon().isNull());
    }

    // Taille de l'image : Alt+1 à Alt+8 choisissent la méthode, la résolution va jusqu'à 30 000 (PhotoCraft #14789, #9260)
    void imageSizeMethodKeys()
    {
        MainWindow w;
        w.show();
        w.newDocument(40, 30, true);
        bool done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { dlg->reject(); });
            QVERIFY(QTest::qWaitForWindowActive(dlg));
            auto* method = dlg->findChild<QComboBox*>(QStringLiteral("imageMethod"));
            const auto press = [&](Qt::Key key) {
                QTest::keyClick(dlg, key, Qt::AltModifier);
                return static_cast<img::Resample>(method->currentData().toInt());
            };
            QVERIFY(press(Qt::Key_2) == img::Resample::PreserveDetails && press(Qt::Key_3) == img::Resample::PreserveDetails);
            QVERIFY(press(Qt::Key_4) == img::Resample::BicubicSmoother && press(Qt::Key_5) == img::Resample::BicubicSharper);
            QVERIFY(press(Qt::Key_6) == img::Resample::Bicubic && press(Qt::Key_7) == img::Resample::Nearest);
            QVERIFY(press(Qt::Key_8) == img::Resample::Bilinear && press(Qt::Key_1) == img::Resample::Automatic);
            dlg->findChild<QCheckBox*>(QStringLiteral("imageResample"))->setChecked(false);
            QVERIFY(press(Qt::Key_7) == img::Resample::Automatic);
            const auto fields = dlg->findChildren<QDoubleSpinBox*>();
            QVERIFY(std::any_of(fields.begin(), fields.end(), [](QDoubleSpinBox* f) { return f->maximum() == 30000; }));
            done = true;
        });
        w.command(QStringLiteral("image.imageSize"))->trigger();
        QVERIFY(done);
    }

    // Imprimer : format Personnalisé, en points dans les réglages et dans l'unité choisie à l'écran (PhotoCraft #3893)
    void customPaper()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(40, 30, true)->session();
        PrintDialog dlg(&w, s);
        dlg.show();
        auto* paper = dlg.findChild<QComboBox*>(QStringLiteral("printPaper"));
        auto* width = dlg.findChild<QDoubleSpinBox*>(QStringLiteral("printPaperWidth"));
        auto* height = dlg.findChild<QDoubleSpinBox*>(QStringLiteral("printPaperHeight"));
        auto* units = dlg.findChild<QComboBox*>(QStringLiteral("printUnits"));
        QVERIFY(paper && width && height && width->isHidden());
        paper->setCurrentIndex(paper->findData(QStringLiteral("5x7")));
        paper->setCurrentIndex(paper->findData(QStringLiteral("custom")));
        units->setCurrentIndex(units->findData(QStringLiteral("in")));
        QVERIFY(!width->isHidden() && width->value() == 5 && height->value() == 7);
        units->setCurrentIndex(units->findData(QStringLiteral("mm")));
        QCOMPARE(width->value(), 127.0);
        width->setValue(200);
        height->setValue(100);
        PrintOptions o = dlg.options();
        QCOMPARE(o.paper, QStringLiteral("custom:566.93x283.46"));
        o.save();
        PrintOptions back;
        back.load();
        QCOMPARE(back.paper, o.paper);
        QApplication::processEvents();
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) dlg.grab().save(shots + QStringLiteral("/papier-perso.png"));
        QTemporaryDir dir;
        o.printer = QStringLiteral("Enregistrer au format PDF");
        for (const auto& [key, box] : {std::pair{o.paper, QByteArray("/MediaBox [0 0 566.9")}, std::pair{QStringLiteral("a6"), QByteArray("/MediaBox [0 0 297.6")}, std::pair{QStringLiteral("custom:1x1"), QByteArray("/MediaBox [0 0 595")}}) {
            o.paper = key; // une taille impossible revient à A4
            QString error;
            const QString path = dir.filePath(QStringLiteral("page.pdf"));
            QVERIFY2(printDocument(&w, s, o, path, &error), qPrintable(error));
            QVERIFY2(bytes(path).contains(box), qPrintable(key));
        }
    }
};

static const UiTestsIn<UiTest419Fichiers> registered;

#include "test_419_fichiers.moc"

#include "common.h"

#include "actionspanel.h"
#include "core/imagefile.h"
#include "core/nativepixels.h"
#include "imagedialogs.h"
#include "imageio.h"
#include "mergehdr.h"

#include <QtEndian>

// OpenEXR qui déclare ses primaires, Alt + Réinitialiser aux valeurs d'usine, réglages d'image et filtres, sources de Fusion HDR Pro,
// images animées dans un traitement par lots : quinzième passage
class UiTest423Fichiers : public UiTests {
    Q_OBJECT

    // Ouvre la commande id et agit dans sa boîte une fois affichée ; act la ferme, sinon elle est annulée
    static void open(MainWindow& w, const QString& id, const std::function<void(QDialog*)>& act)
    {
        bool seen = false;
        auto* wait = new QTimer(&w);
        QObject::connect(wait, &QTimer::timeout, &w, [&, wait] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg || !dlg->isVisible()) return;
            wait->stop();
            wait->deleteLater();
            const auto close = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            act(dlg);
            seen = true;
        });
        wait->start(20);
        w.command(id)->trigger();
        QVERIFY(seen);
    }
    static void capture(QWidget* d, const char* name)
    {
        QApplication::processEvents();
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) d->grab().save(dir + QLatin1Char('/') + QLatin1String(name));
    }
    static QString put(const QString& path, const QByteArray& bytes)
    {
        QFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() ? path : QString();
    }
    // Alt enfoncé, Annuler devient Réinitialiser
    static void reset(QDialog* dlg)
    {
        QPushButton* cancel = nullptr;
        for (auto* b : dlg->findChildren<QPushButton*>())
            if (b->text() == AdjustDialog::tr("Annuler")) cancel = b;
        if (auto* box = dlg->findChild<QDialogButtonBox*>(); box && !cancel) cancel = box->button(QDialogButtonBox::Cancel);
        QVERIFY(cancel);
        QTest::keyPress(dlg, Qt::Key_Alt, Qt::AltModifier);
        cancel->click();
        QTest::keyRelease(dlg, Qt::Key_Alt);
        QVERIFY(dlg->isVisible());
    }
    // Les réglages comme une action les relève ; sans la case Aperçu
    static std::vector<std::string> read(QDialog* dlg)
    {
        std::vector<std::string> values, details;
        ActionsPanel::captureDialog(dlg, values, details);
        return values;
    }
    static void change(QDialog* dlg)
    {
        for (auto* f : dlg->findChildren<QDoubleSpinBox*>())
            if (f->objectName() != QLatin1String("filterPaneZoom")) f->setValue(f->value() + 3 <= f->maximum() ? f->value() + 3 : f->value() - 3);
        for (auto* f : dlg->findChildren<QSpinBox*>()) f->setValue(f->value() + 3 <= f->maximum() ? f->value() + 3 : f->value() - 3);
        for (auto* c : dlg->findChildren<QComboBox*>())
            if (c->count()) c->setCurrentIndex((c->currentIndex() + 1) % c->count());
        for (auto* c : dlg->findChildren<QCheckBox*>())
            if (c->objectName() != QLatin1String("preview")) c->setChecked(!c->isChecked());
        std::vector<QRadioButton*> groups; // le premier bouton éteint de chaque groupe ; la finesse de l'aperçu du Flou de l'objectif n'est pas un réglage
        for (auto* g : dlg->findChildren<QRadioButton*>())
            if (!g->isChecked() && !g->objectName().startsWith(QLatin1String("lens")) && std::none_of(groups.begin(), groups.end(), [g](QRadioButton* o) { return o->parentWidget() == g->parentWidget() && o->group() == g->group(); })) groups.push_back(g);
        for (auto* g : groups) g->click();
        for (const char* place : {"flarePosition", "radialPosition"})
            if (auto* at = dlg->findChild<QLineEdit*>(QLatin1String(place))) at->setText(QStringLiteral("[0.25,0.75]"));
    }

    // Le même fichier OpenEXR avec l'attribut chromaticities ; les positions de ses lignes avancent d'autant
    static QByteArray declaring(QByteArray exr, const std::array<float, 8>& primaries)
    {
        const auto name = [&](qsizetype& at) {
            const qsizetype end = exr.indexOf('\0', at);
            const QByteArray s = exr.mid(at, end - at);
            at = end + 1;
            return s;
        };
        const auto number = [&](qsizetype at) { return qFromLittleEndian<qint32>(exr.constData() + at); };
        qsizetype at = 8, line = 0;
        int height = 0, compression = 0;
        for (QByteArray key = name(at); !key.isEmpty(); key = name(at)) {
            name(at);
            if (key == "dataWindow") height = number(at + 16) - number(at + 8) + 1;
            if (key == "compression") compression = exr[at + 4];
            at += 4 + number(at);
        }
        line = at; // la table des positions
        QByteArray attribute("chromaticities\0chromaticities\0", 30);
        attribute.append("\x20\0\0\0", 4);
        for (const float v : primaries) {
            char b[4];
            qToLittleEndian(v, b);
            attribute.append(b, 4);
        }
        const int rows = compression <= 2 ? 1 : compression == 3 ? 16 : 32;
        for (int i = 0; i < (height + rows - 1) / rows; ++i) {
            char* p = exr.data() + line + i * 8;
            qToLittleEndian(qFromLittleEndian<quint64>(p) + quint64(attribute.size()), p);
        }
        return exr.insert(line - 1, attribute);
    }

private slots:
    // Un OpenEXR qui déclare ses primaires s'ouvre dans leur espace, pixels intacts ; la préférence « en ACEScg » ne vise que les
    // fichiers sans espace déclaré (PhotoCraft #4908, qui prend toute autre déclaration pour du sRVB linéaire)
    void exrDeclaredPrimaries()
    {
        const QString key = QStringLiteral("prefs/exrAcesCg");
        const auto clean = qScopeGuard([key] { QSettings().remove(key); });
        QTemporaryDir dir;
        QImage image(40, 40, QImage::Format_RGB32);
        image.fill(qRgb(180, 90, 30));
        QString error;
        const QByteArray plain = imageio::write(Session::documentFromImage(image), QStringLiteral("exr"), {}, error);
        QVERIFY(!plain.isEmpty() && !plain.contains("chromaticities"));
        const QByteArray rec709 = declaring(plain, {0.64f, 0.33f, 0.3f, 0.6f, 0.15f, 0.06f, 0.3127f, 0.329f});
        const QByteArray ap1 = declaring(plain, {0.713f, 0.293f, 0.165f, 0.83f, 0.128f, 0.044f, 0.32168f, 0.33767f});
        const QByteArray ap0 = declaring(plain, {0.7347f, 0.2653f, 0.f, 1.f, 0.0001f, -0.077f, 0.32168f, 0.33767f});
        const QByteArray rec2020 = declaring(plain, {0.708f, 0.292f, 0.17f, 0.797f, 0.131f, 0.046f, 0.3127f, 0.329f});
        const QByteArray p3 = declaring(plain, {0.68f, 0.32f, 0.265f, 0.69f, 0.15f, 0.06f, 0.3127f, 0.329f});
        const QByteArray flat = declaring(plain, {0.3f, 0.3f, 0.3f, 0.3f, 0.3f, 0.3f, 0.3127f, 0.329f});
        const auto linear = img::IccProfile::builtin("linear-srgb"), aces = img::IccProfile::builtin("aces-cg");
        const auto wide = img::withCurve(img::IccProfile::builtin("rec2020"), true, "x"), display = img::withCurve(img::IccProfile::builtin("display-p3"), true, "x");
        QVERIFY(linear && aces && wide && display);
        const auto open = [&](const char* name, const QByteArray& bytes) {
            img::Document doc(1, 1);
            if (!imageio::read(put(dir.filePath(QLatin1String(name)), bytes), {}, doc, error)) qWarning() << error;
            return doc;
        };
        MainWindow w;
        std::array<float, 4> kept{};
        for (const bool preferred : {true, false}) {
            QSettings().setValue(key, preferred);
            for (const auto& [name, bytes, wanted] : {std::tuple{"sans.exr", plain, preferred ? aces : linear}, {"rec709.exr", rec709, linear}, {"ap1.exr", ap1, aces}, {"rec2020.exr", rec2020, wide},
                                                      {"p3.exr", p3, display}, {"plat.exr", flat, linear}}) {
                const img::Document doc = open(name, bytes);
                QCOMPARE(doc.width(), 40);
                QVERIFY2(img::sameColors(doc.color.profile, wanted), name);
                // Les nombres du fichier ne changent pas
                std::array<float, 4> px;
                img::readNative(doc.layer(0).pixels, doc.color, {20, 20, 1, 1}, px.data());
                if (bytes == plain && preferred) kept = px;
                QVERIFY2(px == kept, name);
            }
        }
        QVERIFY(kept[0] > kept[1] && kept[1] > kept[2]);
        // ACES2065-1, au bleu imaginaire : un espace plus large que le sRVB, et le même profil d'une ouverture à l'autre
        const img::Document archive = open("ap0.exr", ap0), again = open("ap0bis.exr", ap0);
        QVERIFY(archive.color.profile && !img::sameColors(archive.color.profile, linear) && !img::sameColors(archive.color.profile, aces));
        QVERIFY(archive.color.profile->hash() == again.color.profile->hash());
        QCOMPARE(QString::fromStdString(archive.color.profile->description()), QStringLiteral("ACES2065-1 (Linear RGB Profile)"));
        // Enregistré, il redevient du sRVB linéaire non déclaré : les mêmes couleurs relues
        const QByteArray saved = imageio::write(open("p3.exr", p3), QStringLiteral("exr"), {}, error);
        QVERIFY(!saved.isEmpty() && !saved.contains("chromaticities"));
        const img::Document back = open("relu.exr", saved);
        const auto turn = img::ColorTransform::make(display, linear, img::RenderingIntent::RelativeColorimetric, false);
        QVERIFY(turn && img::sameColors(back.color.profile, linear));
        float wantedPx[3];
        turn->exact(kept.data(), wantedPx);
        std::array<float, 4> backPx;
        img::readNative(back.layer(0).pixels, back.color, {20, 20, 1, 1}, backPx.data());
        for (size_t c = 0; c < 3; ++c) QVERIFY(std::abs(backPx[c] - wantedPx[c]) < 2e-3f);
        // Fichier › Ouvrir les parties EXR… suit la même règle
        std::vector<img::NamedFlat> layers;
        std::vector<std::string> warnings;
        std::string why;
        const std::vector<uint8_t> file(rec709.begin(), rec709.end());
        std::vector<img::ExrEntry> entries;
        QVERIFY(img::exrEntries(file, entries, why) && entries.size() == 1);
        img::ExrSelection all;
        all.parts = {entries[0].name};
        QVERIFY(img::importExrParts(file, all, layers, warnings, why));
        QVERIFY(layers.size() == 1 && layers[0].image.ownPrimaries);
        QVERIFY(img::sameColors(img::IccProfile::parse(layers[0].image.icc), linear));
        layers.clear();
        QVERIFY(img::importExrParts({rec2020.begin(), rec2020.end()}, all, layers, warnings, why));
        QVERIFY(layers.size() == 1 && img::sameColors(img::IccProfile::parse(layers[0].image.icc), wide));
    }

    // Alt + Réinitialiser rend les valeurs d'usine d'un filtre, non celles du dernier passage (PhotoCraft reset_values)
    void filterResetsToFactory_data()
    {
        QTest::addColumn<QString>("id");
        for (const char* id : {"filter.blur.boxBlur", "filter.blur.surfaceBlur", "filter.blur.motionBlur", "filter.blur.radialBlur", "filter.blur.smartBlur", "filter.blur.lensBlur",
                               "filter.sharpen.unsharpMask", "filter.sharpen.smartSharpen", "filter.noise.addNoise", "filter.noise.dustAndScratches", "filter.pixelate.mosaic",
                               "filter.pixelate.crystallize", "filter.pixelate.pointillize", "filter.pixelate.colorHalftone", "filter.stylize.emboss", "filter.stylize.diffuse",
                               "filter.stylize.wind", "filter.stylize.oilPaint", "filter.stylize.extrude", "filter.stylize.tiles", "filter.distort.pinch", "filter.distort.wave",
                               "filter.distort.zigZag", "filter.render.lensFlare", "filter.render.relight", "filter.video.deInterlace", "filter.other.custom",
                               "filter.other.colorToAlpha"})
            QTest::newRow(id) << QString::fromLatin1(id);
    }
    void filterResetsToFactory()
    {
        QFETCH(QString, id);
        QSettings().remove(QStringLiteral("filter"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("filter")); });
        MainWindow w;
        Session* s = w.newDocument(60, 40, false)->session();
        s->doc().layer(0).pixels.fillRect({10, 5, 30, 20}, {200, 90, 30, 255});
        s->commit(QStringLiteral("Motif"));
        std::vector<std::string> factory;
        open(w, id, [&](QDialog* dlg) {
            factory = read(dlg);
            change(dlg);
            QVERIFY(read(dlg) != factory);
            dlg->accept();
        });
        open(w, id, [&](QDialog* dlg) {
            if (id != QLatin1String("filter.other.custom")) QVERIFY(read(dlg) != factory); // rouverte avec le dernier passage
            if (read(dlg) == factory) change(dlg);
            QVERIFY(read(dlg) != factory);
            reset(dlg);
            QCOMPARE(read(dlg), factory);
        });
    }

    // Flamme, Cadre et Arbre aussi
    void renderResetsToFactory()
    {
        QSettings().remove(QStringLiteral("render"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("render")); });
        MainWindow w;
        Session* s = w.newDocument(60, 40, false)->session();
        img::NamedPath line; // Flamme suit un tracé
        line.path.subpaths.push_back({.knots = {img::Knot::corner(10, 10), img::Knot::corner(50, 30)}});
        s->doc().paths = {line};
        s->setActivePath(0);
        for (const char* id : {"filter.render.flame", "filter.render.pictureFrame", "filter.render.tree"}) {
            open(w, QLatin1String(id), [&](QDialog* dlg) {
                const auto factory = read(dlg);
                change(dlg);
                QVERIFY2(read(dlg) != factory, id);
                reset(dlg);
                QVERIFY2(read(dlg) == factory, id);
            });
        }
    }

    // Isohélie, Seuil et « Utiliser l'ancienne version » rouvrent aux valeurs neutres (PhotoCraft adjust_dialog.rs)
    void adjustmentsOpenNeutral()
    {
        MainWindow w;
        w.newDocument(20, 20, true);
        for (const auto& [id, neutral] : {std::pair{"image.adjustments.posterize", 4.0}, {"image.adjustments.threshold", 128.0}}) {
            open(w, QLatin1String(id), [](QDialog* dlg) {
                dlg->findChildren<QDoubleSpinBox*>().first()->setValue(90);
                dlg->accept();
            });
            open(w, QLatin1String(id), [&, value = neutral](QDialog* dlg) { QCOMPARE(dlg->findChildren<QDoubleSpinBox*>().first()->value(), value); });
        }
        const auto legacy = [](QDialog* dlg) {
            for (auto* c : dlg->findChildren<QCheckBox*>())
                if (c->text() == QStringLiteral("Utiliser l'ancienne version")) return c;
            return static_cast<QCheckBox*>(nullptr);
        };
        open(w, QStringLiteral("image.adjustments.brightnessContrast"), [&](QDialog* dlg) {
            QVERIFY(legacy(dlg));
            legacy(dlg)->setChecked(true);
            dlg->findChildren<QDoubleSpinBox*>().first()->setValue(20);
            dlg->accept();
        });
        open(w, QStringLiteral("image.adjustments.brightnessContrast"), [&](QDialog* dlg) { QVERIFY(legacy(dlg) && !legacy(dlg)->isChecked()); });
    }

    // Virage HDR : les méthodes dans l'ordre de Photoshop (PhotoCraft #14725) ; une action garde l'ancien rang
    void hdrToningMethodOrder()
    {
        QSettings().remove(QStringLiteral("hdrToning"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("hdrToning")); });
        MainWindow w;
        w.newDocument(40, 40, true);
        open(w, QStringLiteral("image.adjustments.hdrToning"), [](QDialog* dlg) {
            auto* method = dlg->findChild<QComboBox*>(QStringLiteral("method"));
            QVERIFY(method);
            QStringList names;
            for (int i = 0; i < method->count(); ++i) names << method->itemText(i);
            QCOMPARE(names, (QStringList{QStringLiteral("Exposition et gamma"), QStringLiteral("Compression des tons clairs"), QStringLiteral("Égaliser l'histogramme"),
                                         QStringLiteral("Adaptation locale")}));
            QCOMPARE(method->currentText(), QStringLiteral("Adaptation locale"));
            capture(dlg, "423-virage-hdr.png");
            const auto local = read(dlg);
            method->setCurrentIndex(0);
            const auto gamma = read(dlg);
            const auto has = [](const std::vector<std::string>& values, const char* rank) { return std::ranges::find(values, rank) != values.end(); };
            QVERIFY(has(local, "c:0") && has(gamma, "c:2")); // l'ordre de HdrToning::Method
        });
    }

    // Tons foncés/Tons clairs : Couleur et Ton moyen portent leur signe (PhotoCraft #26567)
    void shadowsHighlightsSignedFields()
    {
        MainWindow w;
        w.newDocument(40, 40, true);
        open(w, QStringLiteral("image.adjustments.shadowsHighlights"), [](QDialog* dlg) {
            QStringList signs;
            for (auto* f : dlg->findChildren<QDoubleSpinBox*>())
                if (f->minimum() == -100) {
                    f->setValue(20);
                    signs << f->text();
                }
            QCOMPARE(signs.size(), 2);
            for (const QString& t : signs) QVERIFY2(t.startsWith(QStringLiteral("+20")), qPrintable(t));
            capture(dlg, "423-tons.png");
        });
    }

    // Un filtre sans alerte à son nom ramène aussi le nombre tapé hors plage, avec une alerte au nom d'Imagine
    void filterRangeAlertGeneric()
    {
        QSettings().remove(QStringLiteral("filter"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("filter")); });
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(60, 40, true);
        open(w, QStringLiteral("filter.pixelate.mosaic"), [](QDialog* dlg) {
            auto* cell = dlg->findChildren<QDoubleSpinBox*>().first();
            dlg->activateWindow();
            cell->setFocus();
            QTRY_VERIFY(cell->hasFocus());
            cell->selectAll();
            QTest::keyClicks(cell, QStringLiteral("900"));
            QTest::keyClick(cell, Qt::Key_Tab);
            QMessageBox* box = nullptr;
            QTRY_VERIFY((box = dlg->findChild<QMessageBox*>(QStringLiteral("rangeAlert"))));
            QCOMPARE(box->windowTitle(), QStringLiteral("Imagine"));
            QCOMPARE(cell->value(), 200.0);
            box->close();
        });
    }

    // Rotation de l'image › Paramétrée : une flèche change l'angle d'un centième (PhotoCraft #14462)
    void rotationHundredthStep()
    {
        QTimer::singleShot(0, qApp, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QDoubleSpinBox*>()->stepUp();
            dlg->accept();
        });
        const auto angle = askRotation(nullptr, 12);
        QVERIFY(angle);
        QCOMPARE(*angle, 12.01);
    }

    // Fusion HDR Pro : des sources de tailles différentes, et la boîte des sources revient avec la même liste (PhotoCraft #22453)
    void hdrSourcesComeBack()
    {
        QTemporaryDir dir;
        QStringList paths;
        for (const int side : {20, 30}) {
            QImage image(side, side, QImage::Format_RGB32);
            image.fill(Qt::gray);
            paths << dir.filePath(QStringLiteral("pose-%1.png").arg(side));
            QVERIFY(image.save(paths.last()));
        }
        MainWindow w;
        std::vector<QStringList> lists;
        int alerts = 0;
        auto* watch = new QTimer(&w);
        QObject::connect(watch, &QTimer::timeout, &w, [&] {
            QWidget* top = QApplication::activeModalWidget();
            if (auto* box = qobject_cast<QMessageBox*>(top)) {
                ++alerts;
                box->accept();
            } else if (auto* dlg = qobject_cast<HdrSourcesDialog*>(top)) {
                if (lists.empty()) dlg->addFiles(paths);
                lists.push_back(dlg->files());
                lists.size() == 1 ? dlg->accept() : dlg->reject();
            } else if (auto* other = qobject_cast<QDialog*>(top)) {
                other->reject();
            }
        });
        watch->start(20);
        w.command(QStringLiteral("file.automate.mergeToHdrPro"))->trigger();
        watch->stop();
        QCOMPARE(alerts, 1);
        QCOMPARE(lists.size(), size_t(2));
        QCOMPARE(lists[1], paths);
        QVERIFY(!w.currentCanvas());
    }

    // imagine-cli batch : chaque image animée a son avertissement, avec le nom de son fichier (PhotoCraft #18575)
    void cliBatchAnimationWarnings()
    {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("in")));
        const QByteArray head = QByteArray::fromHex("47494638396101000100800000ff000000ff00"), frame = QByteArray::fromHex("2c000000000100010000020244010000").chopped(1);
        QVERIFY(!put(dir.filePath(QStringLiteral("in/a.gif")), head + frame + frame + ';').isEmpty());
        QVERIFY(!put(dir.filePath(QStringLiteral("in/b.gif")), head + frame + frame + frame + ';').isEmpty());
        QVERIFY(!put(dir.filePath(QStringLiteral("in/c.gif")), head + frame + ';').isEmpty());
        QVERIFY(!put(dir.filePath(QStringLiteral("etapes.json")), "[[\"image.adjustments.invert\",{}]]").isEmpty());
        const CliRun r = imagineCli(dir.path(), {QStringLiteral("batch"), QStringLiteral("--actions=etapes.json"), QStringLiteral("--in=in"), QStringLiteral("--out=out"), QStringLiteral("--format=png")});
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QStringList warned;
        for (const QString& line : r.err.split(QLatin1Char('\n')))
            if (line.contains(QStringLiteral("animation"))) warned << line;
        QVERIFY2(warned.size() == 2, qPrintable(r.err));
        QVERIFY(warned[0].startsWith(QStringLiteral("warning: ")) && warned[0].contains(QStringLiteral("a.gif")) && warned[0].contains(QStringLiteral(" 2 ")));
        QVERIFY(warned[1].startsWith(QStringLiteral("warning: ")) && warned[1].contains(QStringLiteral("b.gif")) && warned[1].contains(QStringLiteral(" 3 ")));
    }
};

static const UiTestsIn<UiTest423Fichiers> registered;
#include "test_423_fichiers.moc"

#include "common.h"

#include "core/colormode.h"
#include "exportdialog.h"
#include "imageio.h"
#include "lensbatch.h"
#include "saveformats.h"
#include "startfolder.h"

// Fichiers, boîtes de dialogue, réglages : règles de PhotoCraft, troisième passage
class UiTest405Fichiers : public UiTests {
    Q_OBJECT

    static void show(MainWindow& w)
    {
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
    }

    // Valide la boîte ouverte : le bouton par défaut d'un message, OK ailleurs
    static void accept()
    {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            if (QPushButton* yes = box->defaultButton() ? box->defaultButton() : qobject_cast<QPushButton*>(box->button(QMessageBox::Ok))) yes->click();
        } else if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget())) d->accept();
    }

    static QToolButton* removes(QWidget* row) { return row->findChild<QToolButton*>(); }

private slots:
    // Enregistrer une copie n'offre que les types du mode et de la profondeur du document (PhotoCraft #14170)
    void copyFormatsByMode()
    {
        using M = img::ColorMode;
        using S = img::SampleType;
        const auto offered = [](M mode, S sample) {
            img::PixelFormat f;
            f.mode = mode;
            f.sample = sample;
            QString suffix = QStringLiteral("exr"), selected;
            const QStringList filters = saveformats::dialogFilters(suffix, &selected, nullptr, &f);
            QStringList out;
            for (const QString& id : saveformats::ids())
                if (filters.contains(saveformats::filter(id))) out << id;
            return std::pair(out, suffix);
        };
        const auto [rgb, first] = offered(M::Rgb, S::U8);
        QCOMPARE(rgb.size(), saveformats::ids().size() - 3);
        for (const char* gone : {"cin", "exr", "hdr"}) QVERIFY(!rgb.contains(QLatin1String(gone)));
        QCOMPARE(first, QStringLiteral("psd")); // le type proposé n'y est pas
        QCOMPARE(offered(M::Rgb, S::F32), std::pair(QStringLiteral("imagine psd psb tif exr hdr fits pnm").split(QLatin1Char(' ')), QStringLiteral("exr")));
        QCOMPARE(offered(M::Cmyk, S::U8).first, QStringLiteral("imagine psd psb jpg tif pdf").split(QLatin1Char(' ')));
        for (const auto& [mode, sample] : {std::pair{M::Rgb, S::U16}, {M::Cmyk, S::U16}, {M::Grayscale, S::U8}, {M::Lab, S::U8}}) QCOMPARE(offered(mode, sample).first, saveformats::ids());
        const img::PixelFormat eight;
        QVERIFY(saveformats::copyTakes(eight, QStringLiteral("jpeg")) && saveformats::copyTakes(eight, QStringLiteral("tiff")) && !saveformats::copyTakes(eight, QStringLiteral("hdr")));

        // Une extension tapée à la main est refusée, et rien n'est écrit ; le dossier d'une copie sert à la suivante (#1826)
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([previous] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
        QTemporaryDir dir, other;
        MainWindow w;
        show(w);
        CanvasWidget* c = w.newDocument(40, 30, true);
        QVERIFY(w.writeFile(c, dir.filePath(QStringLiteral("photo.imagine"))));
        QString warned, start, typed;
        QTimer answers;
        connect(&answers, &QTimer::timeout, this, [&] {
            QWidget* top = QApplication::activeModalWidget();
            if (auto* box = qobject_cast<QMessageBox*>(top)) {
                warned = box->text();
                box->button(QMessageBox::Ok)->click();
            } else if (auto* files = qobject_cast<QFileDialog*>(top)) {
                start = files->directory().canonicalPath();
                if (typed.isEmpty()) return files->reject();
                files->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))->setText(typed);
                QMetaObject::invokeMethod(files, "accept");
            } else if (auto* d = qobject_cast<QDialog*>(top)) d->accept();
        });
        answers.start(30);
        const auto copyTo = [&](const QString& path) {
            typed = path;
            w.command(QStringLiteral("file.saveACopy"))->trigger();
        };
        copyTo(dir.filePath(QStringLiteral("copie.exr")));
        QVERIFY(warned.contains(QStringLiteral("profondeur")));
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("copie.exr"))));
        QCOMPARE(start, QDir(dir.path()).canonicalPath());
        copyTo(other.filePath(QStringLiteral("copie.png")));
        QVERIFY(QFileInfo::exists(other.filePath(QStringLiteral("copie.png"))));
        copyTo({});
        QCOMPARE(start, QDir(other.path()).canonicalPath());
    }

    // Une exportation commence dans le dossier de la dernière réussie, puis dans celui du document (PhotoCraft #10192)
    void exportStartFolder()
    {
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("export")); });
        QSettings().remove(QStringLiteral("export"));
        QTemporaryDir last, saved, own;
        const QString file = own.filePath(QStringLiteral("photo.psd"));
        QCOMPARE(exportFolder({}, file), own.path());
        QCOMPARE(exportFolder(saved.path(), file), saved.path());
        rememberExportFolder(last.path());
        QCOMPARE(exportFolder(saved.path(), file), last.path());
        rememberExportFolder(last.filePath(QStringLiteral("absent")));
        QCOMPARE(exportFolder(saved.path(), file), saved.path());

        // Par la boîte : l'échec garde le dossier d'avant, la réussite le change
        QSettings().remove(QStringLiteral("export"));
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([previous] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
        MainWindow w;
        show(w);
        CanvasWidget* c = w.newDocument(20, 20, true);
        QString typed, start;
        QTimer answers;
        connect(&answers, &QTimer::timeout, this, [&] {
            QWidget* top = QApplication::activeModalWidget();
            if (auto* box = qobject_cast<QMessageBox*>(top)) box->button(QMessageBox::Ok)->click();
            else if (auto* files = qobject_cast<QFileDialog*>(top)) {
                start = files->directory().canonicalPath();
                files->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))->setText(typed);
                QMetaObject::invokeMethod(files, "accept");
            }
        });
        answers.start(30);
        const auto exported = [&](const QString& path) {
            typed = path;
            w.command(QStringLiteral("file.export.quickExportAsPng"))->trigger();
        };
        exported(last.filePath(QStringLiteral("image.bmp"))); // type refusé
        QVERIFY(!start.isEmpty() && c->session()->saveFolder().isEmpty() && !QSettings().contains(QStringLiteral("export/lastFolder")));
        exported(saved.filePath(QStringLiteral("image.png")));
        QVERIFY(QFileInfo::exists(saved.filePath(QStringLiteral("image.png"))));
        QCOMPARE(c->session()->saveFolder(), saved.path());
        exported(saved.filePath(QStringLiteral("autre.png")));
        QCOMPARE(start, QDir(saved.path()).canonicalPath());
    }

    // Tout mettre à l'échelle : dix tailles au plus, retenues ; deux fois le même nom ou un fichier déjà là n'écrivent rien
    // (PhotoCraft #13734, #15028, #19404)
    void scaleAllRows()
    {
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("exportAs")); });
        QSettings().remove(QStringLiteral("exportAs"));
        Session s(img::Document(40, 20), QStringLiteral("Essai"));
        s.setUntitledName(QStringLiteral("Essai"));
        s.addLayer();
        s.doc().layer(0).pixels.fillRect({0, 0, 40, 20}, {200, 60, 40, 255});
        s.commit(QStringLiteral("x"));
        s.setUnsaved(false);
        QTemporaryDir dir, second;
        {
            ExportAsDialog dlg(nullptr, &s);
            auto* add = dlg.findChild<QToolButton*>(QStringLiteral("addScale"));
            for (int i = 0; i < 9; ++i) {
                QVERIFY(add->isEnabled());
                add->click();
            }
            QCOMPARE(dlg.findChildren<QWidget*>(QStringLiteral("scaleRow")).size(), 10);
            QVERIFY(!add->isEnabled());
            QStringList order;
            for (auto* suffix : dlg.findChildren<QLineEdit*>(QStringLiteral("scaleSuffix"))) order << suffix->text();
            QCOMPARE(order.join(QLatin1Char(' ')), QStringLiteral(" @0.5x @0.75x @0.25x @2x @0.33x @1.5x @0.1x @3x @1.25x"));
            while (dlg.findChildren<QWidget*>(QStringLiteral("scaleRow")).size() > 2) removes(dlg.findChildren<QWidget*>(QStringLiteral("scaleRow")).last())->click();
            QVERIFY(add->isEnabled());
            auto* suffix = dlg.findChildren<QLineEdit*>(QStringLiteral("scaleSuffix")).last();
            QString error;
            suffix->clear();
            QVERIFY(!dlg.exportTo(dir.path(), &error) && error.contains(QStringLiteral("suffixe")));
            QVERIFY(QDir(dir.path()).entryList(QDir::Files).isEmpty());
            suffix->setText(QStringLiteral("/a:b"));
            QVERIFY(dlg.exportTo(dir.path(), &error));
            QCOMPARE(QDir(dir.path()).entryList(QDir::Files, QDir::Name), (QStringList{QStringLiteral("Essai.png"), QStringLiteral("Essai_a_b.png")}));
            // Une des deux est là : aucune n'est écrite
            QVERIFY(QFile::remove(dir.filePath(QStringLiteral("Essai.png"))));
            error.clear();
            QVERIFY(!dlg.exportTo(dir.path(), &error) && error.contains(QStringLiteral("existe")));
            QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("Essai.png"))));
        }
        ExportAsDialog dlg(nullptr, &s);
        QCOMPARE(dlg.findChildren<QWidget*>(QStringLiteral("scaleRow")).size(), 2);
        QCOMPARE(dlg.findChildren<QLineEdit*>(QStringLiteral("scaleSuffix")).last()->text(), QStringLiteral("/a:b"));
        QCOMPARE(dlg.findChildren<QComboBox*>(QStringLiteral("scaleSize")).last()->currentData().toDouble(), 0.5);
        // Rééchantillonnage : l'ordre de Photoshop, Bicubique automatique au départ (PhotoCraft #13737)
        auto* resample = dlg.findChild<QComboBox*>(QStringLiteral("exportResample"));
        QCOMPARE(resample->currentData().toInt(), static_cast<int>(img::Resample::BicubicAutomatic));
        QList<int> kinds;
        for (int i = 0; i < resample->count(); ++i) kinds << resample->itemData(i).toInt();
        using R = img::Resample;
        QCOMPARE(kinds, (QList<int>{int(R::Bicubic), int(R::BicubicAutomatic), int(R::BicubicSharper), int(R::BicubicSmoother), int(R::Bilinear), int(R::Nearest), int(R::PreserveDetails)}));
    }

    // Atténuer : l'opacité en pour-cent entiers, sans la virgule, avec l'alerte ; OK, Annuler et Aperçu à droite, de haut en bas
    // (PhotoCraft #13811, #13815)
    void fadeDialog()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(40, 30, true, QColor(200, 60, 20))->session();
        w.command(QStringLiteral("image.adjustments.invert"))->trigger();
        QTRY_VERIFY(w.command(QStringLiteral("edit.fade"))->isEnabled());
        bool seen = false;
        QTimer::singleShot(50, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            auto* opacity = dlg->findChild<QSpinBox*>(QStringLiteral("fadeOpacity"));
            auto* buttons = dlg->findChild<QDialogButtonBox*>();
            auto* preview = dlg->findChild<QCheckBox*>();
            QVERIFY(opacity && buttons && preview);
            const auto at = [dlg](QWidget* x) { return x->mapTo(dlg, x->rect().center()); };
            const QPoint ok = at(buttons->button(QDialogButtonBox::Ok)), cancel = at(buttons->button(QDialogButtonBox::Cancel)), third = at(preview);
            QVERIFY(ok.x() > at(opacity).x() && ok.y() < cancel.y() && cancel.y() < third.y());
            const auto typed = [&](const QString& text, int value, bool alerts) {
                opacity->setFocus();
                opacity->selectAll();
                QTest::keyClicks(opacity, text);
                QTest::keyClick(opacity, Qt::Key_Return);
                QApplication::processEvents();
                auto* box = dlg->findChild<QMessageBox*>(QStringLiteral("opacityWarning"));
                QCOMPARE(box != nullptr, alerts);
                if (box) {
                    QVERIFY(box->text().contains(QStringLiteral("entre 0 et 100")));
                    box->button(QMessageBox::Ok)->click();
                    QTRY_VERIFY(!dlg->findChild<QMessageBox*>(QStringLiteral("opacityWarning")));
                }
                QCOMPARE(opacity->value(), value);
                QVERIFY(dlg->isVisible() || !alerts);
            };
            const QString mark = QLocale().decimalPoint();
            typed(QStringLiteral("12") + mark + QLatin1Char('3'), 100, true); // 123
            typed(QStringLiteral("250"), 100, true);
            typed(QStringLiteral("-5"), 0, true);
            typed(QStringLiteral("0") + mark + QLatin1Char('4'), 4, false); // valide aussi la boîte
            seen = true;
        });
        w.command(QStringLiteral("edit.fade"))->trigger();
        QVERIFY(seen);
        const int faded = s->render().pixelColor(5, 5).red();
        QVERIFY2(faded > 190 && faded < 200, qPrintable(QString::number(faded))); // 4 % du négatif (55)
    }

    // Adapter l'image : un côté à 0 ne contraint pas (PhotoCraft #6766)
    void fitImageZeroSide()
    {
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("fitImage")); });
        MainWindow w;
        Session* s = w.newDocument(80, 60, true)->session();
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QSpinBox*>(QStringLiteral("fitWidth"))->setValue(0);
            dlg->findChild<QSpinBox*>(QStringLiteral("fitHeight"))->setValue(30);
            dlg->accept();
        });
        w.command(QStringLiteral("file.automate.fitImage"))->trigger();
        QCOMPARE(QSize(s->doc().width(), s->doc().height()), QSize(40, 30));
    }

    // Correction de l'objectif par lots : une source en niveaux de gris 8 bits sort en RVB 8 bits (PhotoCraft #13990)
    void lensBatchGray()
    {
        QTemporaryDir in;
        img::Document doc(48, 32);
        img::Layer& l = doc.layer(doc.addLayer("Fond"));
        l.pixels.fillRect({0, 0, 48, 32}, {120, 120, 120, 255});
        l.background = true;
        QVERIFY(img::convertMode(doc, img::ColorMode::Grayscale, false, {}));
        QString error;
        const QByteArray png = imageio::write(doc, QStringLiteral("png"), {}, error);
        QFile file(in.filePath(QStringLiteral("gris.png")));
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(png) == png.size());
        file.close();
        const auto read = [](const QString& path, img::Document& d) {
            QString why;
            return psdfiles::matches(path) ? psdfiles::read(path, d, why) : imageio::read(path, {}, d, why);
        };
        img::Document source;
        QVERIFY(read(file.fileName(), source));
        QCOMPARE(source.color.format.mode, img::ColorMode::Grayscale);
        for (const char* format : {"jpg", "png", "psd", "tif"}) {
            QTemporaryDir out;
            LensBatchSettings st;
            st.input = in.path();
            st.output = out.path();
            st.format = QLatin1String(format);
            QStringList written, errors;
            runLensBatch(st, written, errors);
            QVERIFY2(errors.isEmpty() && written.size() == 1, qPrintable(errors.join(QLatin1Char(' '))));
            img::Document d;
            QVERIFY(read(written.first(), d));
            QVERIFY2(d.color.format.mode == img::ColorMode::Rgb && d.color.format.sample == img::SampleType::U8, format);
        }
    }

    // Convertir en profil vers les mêmes couleurs : aplatir incorpore quand même le profil demandé (PhotoCraft #14261)
    void sameColorsKeepAskedProfile()
    {
        MainWindow w;
        Session* s = w.newDocument(20, 20, true)->session();
        s->addLayer();
        const img::IccProfilePtr srgb = img::IccProfile::builtin("srgb"), twin = img::withCurve(srgb, false, "Mon sRVB");
        QVERIFY(twin && img::sameColors(twin, srgb) && twin->hash() != srgb->hash());
        s->doc().color.setProfile(twin);
        s->commit(QStringLiteral("x"));
        const auto convert = [&](bool flat) {
            QTimer::singleShot(0, &w, [flat] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                auto* p = d->findChild<QComboBox*>(QStringLiteral("profile"));
                p->setCurrentIndex(p->findData(QStringLiteral("srgb"), Qt::UserRole));
                d->findChild<QCheckBox*>(QStringLiteral("flatten"))->setChecked(flat);
                d->accept();
            });
            w.command(QStringLiteral("edit.convertToProfile"))->trigger();
        };
        convert(false);
        QCOMPARE(s->doc().color.profile->description(), std::string("Mon sRVB")); // rien à convertir
        convert(true);
        QCOMPARE(s->doc().layerCount(), 1);
        QCOMPARE(s->doc().color.profile->hash(), srgb->hash());
    }

    // Flou par moyenne en ligne de commande : un rayon hors de la plage prend la borne la plus proche (PhotoCraft #27242)
    void scriptedBoxBlurRadius()
    {
        QTemporaryDir dir;
        QImage image(48, 36, QImage::Format_RGB32);
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) image.setPixelColor(x, y, QColor(x * 5, y * 7, (x / 6 + y / 6) % 2 * 200));
        QVERIFY(image.save(dir.filePath(QStringLiteral("a.png"))));
        const auto played = [&](const char* radius) {
            const CliRun r = imagineCli(dir.path(), {QStringLiteral("run"), QStringLiteral("a.png"), QStringLiteral("--cmd"), QStringLiteral("filter.blur.boxBlur"), QStringLiteral("--params"),
                                                     QStringLiteral("{\"radius\":%1}").arg(QLatin1String(radius)), QStringLiteral("--out"), QStringLiteral("b.png")}, "fr");
            return r.code == 0 ? QImage(dir.filePath(QStringLiteral("b.png"))) : QImage();
        };
        const QImage one = played("1"), most = played("2000");
        QVERIFY(!one.isNull() && !most.isNull() && one != most);
        QCOMPARE(played("-3"), one);
        QCOMPARE(played("2001"), most);
        QVERIFY(played("\"x\"").isNull()); // pas un nombre : refusé
    }

    // Une étape Remplir d'une couleur donne la sienne à la boîte Remplir (PhotoCraft #17471)
    void scriptedFillColor()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(20, 20, true)->session();
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        panel->askContinue = [](const QString&) { return false; };
        using Op = img::atn::Op;
        const QColor mine(51, 102, 204);
        const auto play = [&](char content) {
            img::ActionStep step;
            step.command = "edit.fill";
            step.values = {img::atn::value(Op{.kind = Op::Kind::Fill, .v = {double(content), 100, double(img::BlendMode::Normal), 0}, .text = img::atn::colorText({.2f, .4f, .8f})})};
            panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "A", .steps = {step}}}}});
            panel->playAction(0, 0);
        };
        play('c');
        QCOMPARE(s->render().pixelColor(5, 5), mine);
        play('k');
        QCOMPARE(s->render().pixelColor(5, 5), QColor(Qt::black));
        QColor shown;
        QTimer closer;
        connect(&closer, &QTimer::timeout, this, [&] {
            QWidget* top = QApplication::activeModalWidget();
            if (auto* picker = qobject_cast<ColorPickerDialog*>(top)) {
                shown = picker->color();
                picker->reject();
            } else if (auto* d = qobject_cast<QDialog*>(top)) {
                if (shown.isValid()) return d->reject();
                for (auto* box : d->findChildren<QComboBox*>())
                    if (const int i = box->findText(QStringLiteral("Couleur…")); i >= 0) {
                        box->setCurrentIndex(i);
                        QTimer::singleShot(0, box, [box, i] { emit box->activated(i); }); // hors du minuteur, qui doit répondre au Sélecteur
                        return;
                    }
                d->reject();
            }
        });
        closer.start(30);
        w.command(QStringLiteral("edit.fill"))->trigger();
        QCOMPARE(shown, mine);
    }

    // Arrière-plan d'après un calque : l'état s'appelle « Convertir en arrière-plan » (PhotoCraft #17305)
    void convertToBackgroundState()
    {
        MainWindow w;
        Session* s = w.newDocument(20, 20, false)->session();
        const int before = s->history().index();
        w.command(QStringLiteral("layer.new.backgroundFromLayer"))->trigger();
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Convertir en arrière-plan"));
    }

    // Lumière en Lab et en RVB 32 bits devient Luminosité/Contraste (PhotoCraft #6543)
    void lightInLabAndFloat()
    {
        QTimer closer;
        connect(&closer, &QTimer::timeout, this, [] { accept(); });
        closer.start(20);
        for (const char* mode : {"image.mode.lab", "image.mode.bits32"}) {
            MainWindow w;
            Session* s = w.newDocument(20, 20, true)->session();
            w.command(QLatin1String(mode))->trigger();
            QVERIFY2(s->doc().color.format.mode == img::ColorMode::Lab || s->doc().color.format.sample == img::SampleType::F32, mode);
            QVERIFY(w.command(QStringLiteral("layer.newAdjustmentLayer.light"))->isEnabled());
            w.command(QStringLiteral("layer.newAdjustmentLayer.light"))->trigger();
            const img::Layer* l = s->doc().activeLayer();
            QVERIFY2(l && l->adjustment && l->adjustment->kind == img::Adjustment::Kind::BrightnessContrast, mode);
            QCOMPARE(QString::fromStdString(l->name), QStringLiteral("Luminosité/Contraste 1"));
        }
    }
};

static const UiTestsIn<UiTest405Fichiers> registered;

#include "test_405_fichiers.moc"

#include "common.h"

#include "actionspanel.h"
#include "batchdialog.h"
#include "cli/files.h"
#include "filebands.h"

// La préférence d'enregistrement en arrière-plan, Tout enregistrer et les actions sans fenêtre figée (PhotoCraft #2017, #6207),
// l'avancement d'un WebP et d'un PDF, le refus d'imagine-cli
class UiTest460ObjetsB : public UiTests {
    Q_OBJECT

    // Suit la boîte d'attente ; stopAt : la quantième se ferme par Annuler
    struct Watch {
        QTimer timer;
        QStringList names, labels;
        int stopAt = 0, asked = 0, most = 0, beats = 0;
        bool alive = true;
        Watch()
        {
            timer.callOnTimeout(&timer, [this] { look(); });
            timer.start(5);
        }
        void look()
        {
            QWidget* box = QApplication::activeModalWidget();
            if (!box) return;
            if (!box->objectName().startsWith(QLatin1String("save")) || !box->findChild<QProgressBar*>()) {
                ++asked;
                if (auto* m = qobject_cast<QMessageBox*>(box)) m->done(QMessageBox::Ok);
                else if (auto* d = qobject_cast<QDialog*>(box)) d->accept();
                return;
            }
            ++beats;
            if (const auto* bar = box->findChild<QProgressBar*>(); bar->maximum() > 0) most = std::max(most, bar->value());
            const QString label = box->findChild<QLabel*>()->text();
            if (!labels.isEmpty() && labels.last() == label) return;
            labels << label;
            names << box->objectName();
            if (labels.size() != stopAt) return;
            auto* cancel = box->findChild<QPushButton*>();
            QVERIFY(cancel && cancel->isVisible());
            cancel->click();
        }
    };

    static CanvasWidget* document(MainWindow& w, const QString& path, uint32_t v = 12345)
    {
        CanvasWidget* c = w.newDocument(1000, 800, true);
        Session* s = c->session();
        for (int y = 0; y < 800; ++y)
            for (int x = 0; x < 1000; ++x) {
                v = v * 1664525 + 1013904223;
                s->doc().activeLayer()->pixels.fillRect({x, y, 1, 1}, {uint8_t(v >> 24), uint8_t(x), uint8_t(y), 255});
            }
        s->commit(QStringLiteral("Bruit"));
        if (!path.isEmpty() && !w.writeFile(c, path)) return nullptr;
        return c;
    }
    static void edit(Session* s, int x = 40)
    {
        s->doc().activeLayer()->pixels.fillRect({x, 50, 120, 90}, {250, 10, 20, 255});
        s->commit(QStringLiteral("Retouche"));
    }
    static QImage pixels(const QString& path) { return QImage(path).convertToFormat(QImage::Format_RGBA8888); }

    bool native_ = false;

private slots:
    void init()
    {
        MainWindow::saveWaitMs = 0;
        native_ = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    }
    void cleanup()
    {
        MainWindow::saveWaitMs = 60000;
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native_);
        filebands::beforeReplacing = {};
        QSettings().remove(QStringLiteral("prefs/backgroundSave"));
    }

    // Préférences › Gestion des fichiers : cochée au départ. Décochée, le fichier est écrit quand la commande rend la main
    void backgroundSavePreference()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.png"));
        MainWindow w;
        w.show();
        CanvasWidget* c = document(w, path);
        QVERIFY(c);
        Session* s = c->session();
        const auto set = [&](bool was, bool on) {
            QTimer::singleShot(0, &w, [=] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                auto* box = dlg->findChild<QCheckBox*>(QStringLiteral("prefsBackgroundSave"));
                QVERIFY(box);
                QCOMPARE(box->isChecked(), was);
                box->setChecked(on);
                dlg->accept();
            });
            w.command(QStringLiteral("edit.preferences.fileHandling"))->trigger();
        };
        const auto save = [&](int x) {
            edit(s, x);
            w.command(QStringLiteral("file.save"))->trigger();
            return w.savingLate(s);
        };
        QVERIFY(Preferences().backgroundSave);
        QVERIFY(save(40));
        QTRY_VERIFY(!w.savingLate());
        set(true, false);
        QVERIFY(!Preferences::load().backgroundSave);
        QVERIFY(Preferences::load().autoRecovery); // les copies de secours n'en dépendent pas
        const QByteArray before = readBytes(path);
        QVERIFY(!save(300));
        QVERIFY(!s->isModified() && readBytes(path) != before);
        // Ni boîte ni autre fil pour une action
        Watch watch;
        edit(s, 500);
        QVERIFY(w.findChild<ActionsPanel*>()->playSteps({img::ActionStep{.command = "file.save"}}));
        QVERIFY(!s->isModified() && watch.labels.isEmpty());
        set(false, true);
        QVERIFY(save(700));
        QTRY_VERIFY(!w.savingLate());
    }

    // Tout enregistrer : une boîte par long document, la fenêtre vit, et Annuler s'arrête entre deux documents
    void saveAllStaysAlive()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.show();
        QStringList paths;
        QList<Session*> all;
        for (int i = 0; i < 3; ++i) {
            paths << dir.filePath(QStringLiteral("image%1.png").arg(i + 1));
            CanvasWidget* c = document(w, paths.last(), 100 + i);
            QVERIFY(c);
            all << c->session();
        }
        QList<QByteArray> before;
        for (const QString& p : paths) before << readBytes(p);
        for (Session* s : all) edit(s);
        filebands::beforeReplacing = [](const QString&) { QThread::msleep(250); };
        CanvasWidget* const front = w.currentCanvas();
        {
            Watch watch;
            watch.stopAt = 2;
            w.command(QStringLiteral("file.saveAll"))->trigger();
            QCOMPARE(watch.labels.size(), 2);
            QVERIFY2(watch.labels[0].contains(QStringLiteral("image1.png")) && watch.labels[0].contains(QStringLiteral("Document 1 sur 3")), qPrintable(watch.labels[0]));
            QCOMPARE(watch.names, QStringList(2, QStringLiteral("saveAllProgress")));
            QCOMPARE(watch.asked, 0);
            QVERIFY(watch.beats > 10 && watch.most > 0);
        }
        // Le deuxième, commencé, est fini ; le troisième n'a pas changé
        QVERIFY(!w.savingLate() && !all[0]->isModified() && !all[1]->isModified() && all[2]->isModified());
        QVERIFY(readBytes(paths[0]) != before[0] && readBytes(paths[1]) != before[1] && readBytes(paths[2]) == before[2]);
        QCOMPARE(w.currentCanvas(), front);
        QVERIFY2(w.statusBar()->currentMessage().contains(QStringLiteral("2")), qPrintable(w.statusBar()->currentMessage()));
        Watch watch;
        QVERIFY(w.command(QStringLiteral("file.saveAll"))->isEnabled());
        w.command(QStringLiteral("file.saveAll"))->trigger();
        QCOMPARE(watch.labels.size(), 1);
        QVERIFY(!all[2]->isModified() && !w.command(QStringLiteral("file.saveAll"))->isEnabled());
        for (int i = 0; i < 3; ++i) QCOMPARE(pixels(paths[i]).pixelColor(60, 70), QColor(250, 10, 20));
    }

    // Une étape Enregistrer attend son fichier sans figer la fenêtre ; Annuler garde l'ancien et arrête l'action
    void actionSaveStaysAlive()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.png"));
        MainWindow w;
        w.show();
        CanvasWidget* c = document(w, path);
        QVERIFY(c);
        Session* s = c->session();
        const QByteArray before = readBytes(path);
        const std::vector<img::ActionStep> steps{img::ActionStep{.command = "image.adjustments.invert"}, img::ActionStep{.command = "file.save"}, img::ActionStep{.command = "image.adjustments.invert"}};
        const auto dot = [&] { return s->doc().activeLayer()->pixels.pixel(60, 70); };
        const auto was = dot();
        filebands::beforeReplacing = [](const QString&) { QThread::msleep(400); };
        {
            Watch watch;
            watch.stopAt = 1;
            QVERIFY(!w.findChild<ActionsPanel*>()->playSteps(steps));
            QCOMPARE(watch.names, QStringList(QStringLiteral("saveStepProgress")));
            QCOMPARE(watch.asked, 0); // l'action s'arrête sans question
        }
        QVERIFY(s->isModified() && readBytes(path) == before && !(dot() == was)); // la dernière étape ne s'est pas jouée
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).size(), 1);
        s->undo();
        Watch watch;
        QVERIFY(w.findChild<ActionsPanel*>()->playSteps(steps));
        QVERIFY(watch.labels.size() == 1 && watch.beats > 10 && watch.asked == 0);
        QVERIFY(dot() == was && readBytes(path) != before);
        QCOMPARE(pixels(path).pixelColor(60, 70).red(), 255 - was.r);
    }

    // Un traitement par lots : une boîte par fichier écrit ; Annuler garde ce qui est fait et n'ouvre pas la suite
    void batchSaveStaysAlive()
    {
        QTemporaryDir in, out;
        MainWindow w;
        w.show();
        for (const char* name : {"a.png", "b.png", "c.png"}) {
            QVERIFY(document(w, in.filePath(QLatin1String(name))));
            w.dropDocuments();
        }
        auto* panel = w.findChild<ActionsPanel*>();
        panel->setSets(ActionsPanel::defaultSets());
        img::Action invert;
        invert.name = "Négatif";
        invert.steps.push_back({"image.adjustments.invert", "Négatif", true, false, false, {}, {}});
        panel->sets()[0].actions = {invert};
        BatchSettings st;
        st.set = st.action = 0;
        st.inputDir = in.path();
        st.destination = BatchSettings::Destination::Folder;
        st.outputDir = out.path();
        st.naming = {{img::BatchName::DocName, {}}, {img::BatchName::Extension, {}}};
        filebands::beforeReplacing = [](const QString&) { QThread::msleep(300); };
        QStringList errors;
        {
            Watch watch;
            watch.stopAt = 2;
            QCOMPARE(w.runBatch(st, &errors), 2);
            QCOMPARE(watch.labels.size(), 2);
            QCOMPARE(watch.asked, 0);
        }
        QCOMPARE(errors.size(), 1);
        QVERIFY2(errors[0].contains(QStringLiteral("b.png")), qPrintable(errors[0]));
        QCOMPARE(QDir(out.path()).entryList(QDir::Files | QDir::Hidden), QStringList(QStringLiteral("a.png")));
        w.dropDocuments();
        Watch watch;
        errors.clear();
        QCOMPARE(w.runBatch(st, &errors), 3);
        QVERIFY(errors.isEmpty() && watch.labels.size() == 3 && watch.asked == 0);
        for (const char* name : {"a.png", "b.png", "c.png"}) {
            QImage a = pixels(in.filePath(QLatin1String(name)));
            a.invertPixels();
            QCOMPARE(a, pixels(out.filePath(QLatin1String(name))));
        }
    }

    // WebP et PDF disent où ils en sont. Un WebP s'abandonne en route, et sans perte garde ses pixels
    void webpAndPdfTellTheirProgress_data()
    {
        QTest::addColumn<QString>("suffix");
        for (const char* x : {"webp", "pdf"}) QTest::newRow(x) << QString::fromLatin1(x);
    }
    void webpAndPdfTellTheirProgress()
    {
        QFETCH(QString, suffix);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.") + suffix);
        MainWindow w;
        w.show();
        CanvasWidget* c = document(w, {});
        Session* s = c->session();
        const bool copy = suffix == QLatin1String("pdf");
        QVERIFY(w.writeFile(c, path, copy));
        const QByteArray before = readBytes(path);
        if (!copy) QCOMPARE(pixels(path).pixelColor(60, 70).red(), s->doc().activeLayer()->pixels.pixel(60, 70).r);
        edit(s);
        const auto save = [&](std::atomic<int>& done, std::atomic<bool>* stop) {
            std::atomic<bool> over = false;
            std::set<int> seen;
            QString failure;
            bool ok = false, cancelled = false;
            std::thread writer([&] {
                const img::ProgressScope told(&done);
                const img::CancelScope scope(stop);
                try {
                    if (copy) {
                        const PdfSaveResult r = documentToPdf(s->doc());
                        ok = !r.bytes.isEmpty() && documentio::writeBytes(path, r.bytes, failure);
                    } else ok = documentio::saveImage(path, s->doc(), suffix, {}, s->doc(), failure);
                } catch (const img::Cancelled&) {
                    cancelled = true;
                }
                over = true;
            });
            while (!over) {
                seen.insert(done);
                if (stop && done > (copy ? 400 : 250)) *stop = true;
            }
            writer.join();
            if (stop) return cancelled && !ok;
            return ok && seen.size() > 4 && done >= 900;
        };
        std::atomic<int> done = 0;
        std::atomic<bool> stop = false;
        QVERIFY(save(done, &stop));
        QVERIFY2(done < 1000, qPrintable(QString::number(done)));
        QCOMPARE(readBytes(path), before);
        done = 0;
        QVERIFY(save(done, nullptr));
        QVERIFY(readBytes(path) != before);
    }

    // La bibliothèque de l'AVIF ne s'arrête pas en route : abandonné pendant son calcul, le fichier d'avant reste
    void abandonedAvifKeepsTheFile()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("image.avif");
        img::Document doc(1600, 1200);
        doc.addLayer("Fond");
        for (int y = 0; y < 1200; y += 8)
            for (int x = 0; x < 1600; x += 8) {
                const auto v = [&](int k) { return static_cast<uint8_t>((x * 31 + y * 17 + x * y / 64 * k) % 251); };
                doc.activeLayer()->pixels.fillRect({x, y, 8, 8}, {v(3), v(5), v(7), 255});
            }
        const QByteArray before = "le fichier d'avant";
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(before) == before.size());
        }
        std::atomic<int> done = 0;
        std::atomic<bool> stop = false, over = false;
        bool cancelled = false, ok = false;
        std::thread writer([&] {
            const img::ProgressScope told(&done);
            const img::CancelScope scope(&stop);
            QString failure;
            try {
                ok = documentio::saveImage(path, doc, "avif", {}, doc, failure);
            } catch (const img::Cancelled&) {
                cancelled = true;
            }
            over = true;
        });
        while (!over)
            if (done >= 500) stop = true; // toutes les rangées sont lues
        writer.join();
        QVERIFY(cancelled && !ok);
        QCOMPARE(readBytes(path), before);
    }

    // imagine-cli et le pilotage : un fichier changé depuis sa lecture, ou pendant l'écriture, garde la version de l'autre application
    void commandLineKeepsAChangedFile_data()
    {
        QTest::addColumn<QString>("suffix");
        for (const char* x : {"imagine", "psd", "tif", "png", "webp", "ora", "pdf"}) QTest::newRow(x) << QString::fromLatin1(x);
    }
    void commandLineKeepsAChangedFile()
    {
        QFETCH(QString, suffix);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.") + suffix);
        img::Document doc(40, 30);
        doc.addLayer("Fond");
        doc.activeLayer()->pixels.fillRect({0, 0, 40, 30}, {10, 200, 30, 255});
        const auto put = [&](const QByteArray& bytes) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
        };
        const auto save = [&](const cli::Stamp& known = {}) -> QString {
            try {
                cli::save(doc, path, {}, {}, nullptr, known);
                return {};
            } catch (const cli::Error& e) {
                return e.message;
            }
        };
        QCOMPARE(save(), QString()); // un fichier neuf, puis remplacé
        const cli::Stamp read = Session::fileStampOf(path);
        QCOMPARE(save(read), QString());
        const cli::Stamp old = Session::fileStampOf(path);
        // Avant l'écriture
        QVERIFY(put("la version de l'autre application"));
        QVERIFY(save(old).contains(QStringLiteral("une autre application")));
        QCOMPARE(readBytes(path), QByteArray("la version de l'autre application"));
        // Pendant
        filebands::beforeReplacing = [&](const QString&) { put("encore une autre"); };
        QVERIFY(save().contains(QStringLiteral("une autre application")));
        QCOMPARE(readBytes(path), QByteArray("encore une autre"));
        // Apparu pendant qu'on l'écrivait ; disparu, il n'y a rien à garder
        QVERIFY(QFile::remove(path));
        QVERIFY(save().contains(QStringLiteral("une autre application")));
        filebands::beforeReplacing = [&](const QString&) { QFile::remove(path); };
        QCOMPARE(save(), QString());
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden), QStringList(QFileInfo(path).fileName()));
    }
};

static const UiTestsIn<UiTest460ObjetsB> registered;
#include "test_460_objetsb.moc"

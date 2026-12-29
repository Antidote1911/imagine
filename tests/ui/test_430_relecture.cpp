#include "common.h"

#include "../rawfixture.h"
#include "../../src/ui/batchdialog.h"
#include "../../src/ui/exportdialog.h"
#include "../../src/ui/lensbatch.h"
#include "../../src/ui/rawopen.h"
#include "../../src/ui/recovery.h"
#include "../../src/ui/savewebdialog.h"

// Une photo RAW au suffixe d'une image : rien ne la remplace sans demander, lot 430
class UiTest430Relecture : public UiTests {
    Q_OBJECT

    static QByteArray rawBytes()
    {
        const auto raw = bayerDng();
        return {reinterpret_cast<const char*>(raw.data()), qsizetype(raw.size())};
    }
    static void edit(Session* s)
    {
        s->doc().layer(0).pixels.fillRect({0, 0, 20, 20}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Remplir"));
    }
    static ActionsPanel* actions(MainWindow& w)
    {
        for (QWidget* x : QApplication::allWidgets())
            if (auto* p = qobject_cast<ActionsPanel*>(x); p && (p->window() == &w || w.isAncestorOf(p))) return p;
        return nullptr;
    }
    // Répond aux boîtes : un fichier (choisi, ou aucun), Enregistrer à la fermeture, OK ailleurs ; dit combien de fichiers ont été
    // demandés et ce que les autres boîtes disaient. Un appel différé à chaque passage : accept() d'une boîte de fichier peut ouvrir une question, à laquelle le suivant répond
    struct Answers {
        QTimer timer;
        QString pick, proposed, said;
        int files = 0, others = 0, replaced = 0;
        explicit Answers(QString path = {}) : pick(std::move(path))
        {
            timer.callOnTimeout(&timer, [this] { QTimer::singleShot(0, &timer, [this] { answer(); }); });
            timer.start(5);
        }
        void answer()
        {
            QWidget* box = QApplication::activeModalWidget();
            if (auto* f = qobject_cast<QFileDialog*>(box)) {
                if (f == seen_) return; // déjà répondu
                seen_ = f;
                ++files;
                proposed = f->selectedFiles().value(0);
                if (pick.isEmpty()) return f->reject();
                for (const QString& filter : f->nameFilters())
                    if (filter.contains(QStringLiteral("*.") + QFileInfo(pick).suffix())) f->selectNameFilter(filter);
                // selectFile n'écrit pas le nom quand le champ a le clavier
                f->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))->setText(pick);
                static_cast<QDialog*>(f)->accept();
            } else if (auto* m = qobject_cast<QMessageBox*>(box); m && m->button(QMessageBox::Save)) {
                ++others;
                m->button(QMessageBox::Save)->click();
            } else if (m && m->button(QMessageBox::Yes)) { // remplacer le fichier choisi
                ++replaced;
                m->button(QMessageBox::Yes)->click();
            } else if (auto* d = qobject_cast<QDialog*>(box)) {
                ++others;
                if (m) said += m->text();
                d->accept();
            }
        }

    private:
        QPointer<QFileDialog> seen_;
    };
    bool native_ = false;

private slots:
    void init()
    {
        QSettings().clear();
        rawio::Defaults d = rawio::Defaults::load();
        d.interactive = false;
        d.save();
        native_ = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    }
    void cleanup()
    {
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native_);
        QSettings().clear();
    }

    // Enregistrer demande un autre fichier, l'original reste intact ; un vrai TIFF s'enregistre ensuite sans rien demander
    void rawNamedTiffIsNeverReplaced()
    {
        QTemporaryDir dir;
        const QByteArray original = rawBytes();
        for (const char* name : {"photo.tif", "photo.png"}) {
            const QString path = dir.filePath(QLatin1String(name)), out = dir.filePath(QStringLiteral("rendu.") + QFileInfo(path).suffix());
            QVERIFY(writeText(path, original));
            MainWindow w;
            w.show();
            QVERIFY(w.openFile(path));
            CanvasWidget* canvas = w.currentCanvas();
            Session* s = canvas->session();
            edit(s);
            w.newDocument(20, 20, true); // un autre onglet, puis retour
            w.documentArea()->tabs()->setCurrentIndex(w.documentArea()->indexOf(canvas));
            {
                Answers none;
                w.command(QStringLiteral("file.save"))->trigger();
                QVERIFY2(readBytes(path) == original, name);
                QCOMPARE(none.files, 1);
                QCOMPARE(QFileInfo(none.proposed).fileName(), QStringLiteral("photo.imagine")); // pas le nom de l'original
                QVERIFY(s->isModified());
                // Fermer, Enregistrer, puis Annuler : rien d'écrit, le document reste
                QVERIFY(!w.closeDocumentView(canvas));
                QCOMPARE(none.files, 2);
                QVERIFY(readBytes(path) == original);
            }
            {
                Answers there(out);
                w.command(QStringLiteral("file.save"))->trigger();
                QCOMPARE(there.files, 1);
            }
            QVERIFY(s->path() == out && !s->isModified() && readBytes(path) == original);
            const QByteArray first = readBytes(out);
            s->doc().layer(0).pixels.fillRect({0, 0, 20, 20}, {0, 0, 255, 255});
            s->commit(QStringLiteral("Remplir"));
            Answers after;
            w.command(QStringLiteral("file.save"))->trigger();
            QCOMPARE(after.files, 0);
            QVERIFY(!s->isModified() && readBytes(out) != first);
            w.dropDocuments();
        }
    }

    // Le nom de l'original choisi, et Oui à la question de la boîte de fichier : il reste quand même, avec un message
    void confirmedReplacementKeepsTheRaw()
    {
        for (const char* id : {"file.save", "file.saveAs", "file.saveACopy"}) {
            QTemporaryDir dir;
            const QByteArray original = rawBytes();
            const QString path = dir.filePath(QStringLiteral("photo.png")), other = dir.filePath(QStringLiteral("autre.png"));
            QVERIFY(writeText(path, original) && cliImage().save(other));
            const QByteArray before = readBytes(other);
            MainWindow w;
            w.show();
            QVERIFY(w.openFile(path));
            edit(w.currentSession());
            {
                Answers yes(path);
                w.command(QLatin1String(id))->trigger();
                QVERIFY2(yes.files == 1 && yes.replaced == 1, id);
                QVERIFY2(readBytes(path) == original, id);
                QVERIFY2(yes.said.contains(QStringLiteral("photo RAW")), id);
                QVERIFY(w.currentSession()->isModified());
            }
            Answers yes(other); // une image ordinaire se remplace
            w.command(QLatin1String(id))->trigger();
            QVERIFY2(yes.replaced == 1 && readBytes(other) != before, id);
            w.dropDocuments();
        }
    }

    // De même pour les exportations vers un fichier choisi
    void chosenExportsKeepTheRaw()
    {
        QTemporaryDir dir;
        const QByteArray original = rawBytes();
        const QString path = dir.filePath(QStringLiteral("photo.png")), fine = dir.filePath(QStringLiteral("rendu.png"));
        QVERIFY(writeText(path, original));
        MainWindow w;
        w.show();
        Session* s = w.newDocument(40, 30, true)->session();
        QStringList lost;
        {
            ExportAsDialog dlg(&w, s);
            auto* format = dlg.findChild<QComboBox*>(QStringLiteral("exportFormat"));
            format->setCurrentIndex(format->findData(QStringLiteral("png")));
            QString why;
            if (dlg.exportTo(path, &why) || readBytes(path) != original) lost << QStringLiteral("Exporter sous");
            QVERIFY(writeText(path, original) && dlg.exportTo(fine) && dlg.exportTo(fine));
        }
        {
            SaveForWebDialog dlg(&w, s);
            QString why;
            if (dlg.saveTo(path, &why) || readBytes(path) != original) lost << QStringLiteral("Enregistrer pour le web");
            QVERIFY(writeText(path, original) && dlg.saveTo(fine));
        }
        Answers ok;
        if (w.quickExportPng(w.currentCanvas(), path) || readBytes(path) != original) lost << QStringLiteral("Exportation rapide");
        QVERIFY(w.quickExportPng(w.currentCanvas(), fine));
        QVERIFY2(lost.isEmpty(), qPrintable(lost.join(QStringLiteral(", "))));
        w.dropDocuments();
    }

    // Ce que le contenu ne dit pas, Ouvrir sous le retient jusqu'à l'enregistrement ; Version précédente ne l'oublie pas
    void rawChosenInOpenAsIsKept()
    {
        QTemporaryDir dir;
        const QByteArray original = rawBytes();
        const QString path = dir.filePath(QStringLiteral("photo.tif"));
        QVERIFY(writeText(path, original));
        MainWindow w;
        w.show();
        QVERIFY(w.openFile(path, QStringLiteral("dng")));
        Session* s = w.currentSession();
        QVERIFY(s->rawOriginal());
        edit(s);
        w.command(QStringLiteral("file.revert"))->trigger();
        QVERIFY(s->rawOriginal());
        s->markSaved(dir.filePath(QStringLiteral("rendu.tif")));
        QVERIFY(!s->rawOriginal());
        w.dropDocuments();
    }

    // Un document repris après un arrêt
    void rawOriginalSurvivesRecovery()
    {
        QTemporaryDir dir;
        const QByteArray original = rawBytes();
        const QString path = dir.filePath(QStringLiteral("photo.tif")), place = dir.filePath(QStringLiteral("Recovery"));
        QVERIFY(writeText(path, original));
        {
            MainWindow w;
            w.show();
            w.startRecovery(place);
            QVERIFY(w.openFile(path));
            edit(w.currentSession());
            w.recovery()->saveNow();
            QTRY_VERIFY_WITH_TIMEOUT(!w.recovery()->working(), 20000);
        }
        MainWindow w;
        w.show();
        w.startRecovery(place);
        QTRY_COMPARE_WITH_TIMEOUT(w.documentArea()->count(), 1, 20000);
        QCOMPARE(w.currentSession()->path(), path);
        Answers none;
        w.command(QStringLiteral("file.save"))->trigger();
        QCOMPARE(none.files, 1);
        QVERIFY(readBytes(path) == original);
        w.dropDocuments();
    }

    // Une action et un lot : l'étape échoue en le disant, sans ouvrir de boîte
    void rawOriginalInActionsAndBatches()
    {
        QTemporaryDir dir;
        const QByteArray original = rawBytes();
        const QString path = dir.filePath(QStringLiteral("photo.tif"));
        QVERIFY(writeText(path, original));
        MainWindow w;
        w.show();
        ActionsPanel* panel = actions(w);
        QVERIFY(panel);
        panel->setSets(ActionsPanel::defaultSets());
        const auto photoshop = [](img::atn::Op op) {
            return img::ActionStep{img::kActionPhotoshopStep, "Enregistrer", true, true, false, {img::atn::value(op)}, {}};
        };
        using Kind = img::atn::Op::Kind;
        img::Action invert;
        invert.name = "Négatif";
        invert.steps.push_back({"image.adjustments.invert", "Négatif", true, false, false, {}, {}});
        std::vector<img::Action> list{invert};
        for (const img::ActionStep& last : {img::ActionStep{"file.save", "Enregistrer", true, false, false, {}, {}},
                                            photoshop({.kind = Kind::Save, .v = {0, 0, -1}, .text = img::atn::joined(path.toStdString(), "tif")}),
                                            photoshop({.kind = Kind::Save, .v = {1, 0, -1, 1}, .text = img::atn::joined(path.toStdString(), "tif")}),
                                            photoshop({.kind = Kind::Close, .v = {1}})}) {
            img::Action a = invert;
            a.name = "Enregistre";
            a.steps.push_back(last);
            list.push_back(a);
        }
        panel->sets()[0].actions = list;
        for (int k = 1; k < static_cast<int>(list.size()); ++k) {
            QVERIFY(w.openFile(path));
            QStringList said;
            panel->askContinue = [&](const QString& why) {
                said << why;
                return false;
            };
            Answers none;
            QVERIFY(!panel->playAction(0, k));
            panel->askContinue = nullptr;
            QVERIFY2(readBytes(path) == original, qPrintable(QString::number(k)));
            QVERIFY2(said.size() == 1 && said[0].contains(QStringLiteral("photo RAW")), qPrintable(QString::number(k) + said.join(QLatin1Char('|'))));
            QCOMPARE(none.files + none.others, 0);
            w.dropDocuments();
        }
        BatchSettings st;
        st.set = 0;
        st.action = 0;
        st.source = BatchSettings::Source::Files;
        st.files = {path};
        st.destination = BatchSettings::Destination::SaveAndClose;
        QStringList errors;
        Answers none;
        w.runBatch(st, &errors);
        QVERIFY(readBytes(path) == original);
        QVERIFY2(errors.size() == 1 && errors[0].contains(QStringLiteral("photo RAW")), qPrintable(errors.join(QLatin1Char('|'))));
        w.dropDocuments();
        // Vers un dossier où ce nom est celui d'une autre photo RAW
        QTemporaryDir in;
        QVERIFY(cliImage().save(in.filePath(QStringLiteral("photo.tif")), "PNG"));
        st.files = {in.filePath(QStringLiteral("photo.tif"))};
        st.destination = BatchSettings::Destination::Folder;
        st.outputDir = dir.path();
        st.naming = {{img::BatchName::DocName, {}}, {img::BatchName::Extension, {}}};
        errors.clear();
        w.runBatch(st, &errors);
        QVERIFY(readBytes(path) == original);
        QVERIFY2(errors.size() == 1 && errors[0].contains(QStringLiteral("photo RAW")), qPrintable(errors.join(QLatin1Char('|'))));
        QCOMPARE(none.files + none.others, 0);
        w.dropDocuments();
    }

    // Le contenu d'un objet dynamique lié à une photo RAW : l'objet se met à jour, pas la photo
    void rawOriginalOfALinkedObject()
    {
        QTemporaryDir dir;
        const QByteArray original = rawBytes();
        const QString path = dir.filePath(QStringLiteral("photo.tif"));
        QVERIFY(writeText(path, original));
        MainWindow w;
        w.show();
        Session* parent = w.newDocument(60, 40, true)->session();
        w.placeFile(true, path);
        if (w.currentCanvas()->isTransforming()) QVERIFY(w.currentCanvas()->commitTransform());
        QVERIFY(parent->doc().activeLayer()->smart && parent->doc().activeLayer()->smart->linked());
        w.command(QStringLiteral("layer.smartObjects.editContents"))->trigger();
        Session* child = w.currentSession();
        QVERIFY(child != parent);
        edit(child);
        Answers none;
        w.command(QStringLiteral("file.save"))->trigger();
        QVERIFY(readBytes(path) == original);
        QCOMPARE(none.files, 1);
        w.dropDocuments();
    }

    // imagine-cli, même avec --in-place
    void rawOriginalInCli()
    {
        QTemporaryDir dir;
        const QByteArray original = rawBytes();
        const QString path = dir.filePath(QStringLiteral("photo.tif"));
        QVERIFY(writeText(path, original));
        const QStringList calls[] = {
            {QStringLiteral("convert"), QStringLiteral("photo.tif"), QStringLiteral("photo.tif"), QStringLiteral("--in-place")},
            {QStringLiteral("run"), QStringLiteral("photo.tif"), QStringLiteral("--cmd"), QStringLiteral("image.adjustments.invert"), QStringLiteral("--out"), QStringLiteral("photo.tif"), QStringLiteral("--in-place")},
            {QStringLiteral("run"), QStringLiteral("photo.tif"), QStringLiteral("--cmd"), QStringLiteral("image.adjustments.invert"), QStringLiteral("--cmd"), QStringLiteral("file.save"), QStringLiteral("--in-place")}};
        for (const QStringList& args : calls) {
            const CliRun r = imagineCli(dir.path(), args);
            QVERIFY2(readBytes(path) == original, qPrintable(args.join(QLatin1Char(' '))));
            QVERIFY2(r.code != 0 && r.err.contains(QStringLiteral("photo RAW")), qPrintable(args.join(QLatin1Char(' ')) + r.err));
        }
        const CliRun fine = imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("photo.tif"), QStringLiteral("rendu.tif")});
        QVERIFY2(fine.code == 0 && QFileInfo::exists(dir.filePath(QStringLiteral("rendu.tif"))), qPrintable(fine.err));
    }

    // Enregistrer sous dans une action ou un lot : seule une étape dont la boîte est demandée l'ouvre
    void rawSaveAsStepAsksOnlyWhenTold()
    {
        QTemporaryDir dir;
        const QByteArray original = rawBytes();
        const QString path = dir.filePath(QStringLiteral("photo.tif"));
        QVERIFY(writeText(path, original));
        MainWindow w;
        w.show();
        ActionsPanel* panel = actions(w);
        QVERIFY(panel);
        panel->setSets(ActionsPanel::defaultSets());
        img::Action a;
        a.name = "Enregistre";
        a.steps.push_back({"image.adjustments.invert", "Négatif", true, false, false, {}, {}});
        a.steps.push_back({"file.saveAs", "Enregistrer sous", true, false, false, {}, {}});
        panel->sets()[0].actions = {a};
        QStringList said;
        const auto play = [&] {
            said.clear();
            panel->askContinue = [&](const QString& why) {
                said << why;
                return false;
            };
            const bool done = panel->playAction(0, 0);
            panel->askContinue = nullptr;
            return done;
        };
        QVERIFY(w.openFile(path));
        {
            Answers none;
            QVERIFY(!play());
            QCOMPARE(none.files + none.others, 0);
            QVERIFY(said.size() == 1 && said[0].contains(QStringLiteral("photo RAW")));
        }
        w.dropDocuments();
        BatchSettings st;
        st.set = st.action = 0;
        st.source = BatchSettings::Source::Files;
        st.files = {path};
        st.destination = BatchSettings::Destination::None;
        QStringList errors;
        {
            Answers none;
            w.runBatch(st, &errors);
            QCOMPARE(none.files + none.others, 0);
            QVERIFY2(errors.size() == 1 && errors[0].contains(QStringLiteral("photo RAW")), qPrintable(errors.join(QLatin1Char('|'))));
        }
        w.dropDocuments();
        // Une commande insérée ouvre sa boîte à la lecture
        panel->sets()[0].actions[0].steps[1].hasDialog = panel->sets()[0].actions[0].steps[1].dialog = true;
        QVERIFY(w.openFile(path));
        const QString out = dir.filePath(QStringLiteral("rendu.png"));
        Answers there(out);
        play();
        QVERIFY(there.files == 1 && said.isEmpty() && QFileInfo::exists(out));
        QVERIFY(readBytes(path) == original);
        w.dropDocuments();
    }

    // Un fichier dont le contenu ne dit pas qu'il est RAW, ouvert comme RAW, puis repris après un arrêt
    void rawChosenInOpenAsSurvivesRecovery()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("photo.png")), place = dir.filePath(QStringLiteral("Recovery"));
        QVERIFY(cliImage().save(path));
        const QByteArray original = readBytes(path);
        {
            MainWindow w;
            w.show();
            w.startRecovery(place);
            QVERIFY(w.openFile(path));
            w.currentSession()->setRawOriginal(true); // comme Ouvrir sous
            edit(w.currentSession());
            w.recovery()->saveNow();
            QTRY_VERIFY_WITH_TIMEOUT(!w.recovery()->working(), 20000);
        }
        MainWindow w;
        w.show();
        w.startRecovery(place);
        QTRY_COMPARE_WITH_TIMEOUT(w.documentArea()->count(), 1, 20000);
        QCOMPARE(w.currentSession()->path(), path);
        Answers none;
        w.command(QStringLiteral("file.save"))->trigger();
        QVERIFY(readBytes(path) == original);
        QCOMPARE(none.files, 1);
        w.dropDocuments();
    }

    // Correction de l'objectif par lots : une photo RAW du même nom dans le dossier de destination reste, et le lot continue
    void rawInTheLensBatchFolder()
    {
        QTemporaryDir in, out;
        const QByteArray original = rawBytes();
        QVERIFY(cliImage().save(in.filePath(QStringLiteral("photo.png"))) && cliImage().save(in.filePath(QStringLiteral("vue.png"))));
        QVERIFY(writeText(out.filePath(QStringLiteral("photo.tif")), original));
        LensBatchSettings st;
        st.input = in.path();
        st.output = out.path();
        st.format = QStringLiteral("tif");
        QStringList written, errors;
        runLensBatch(st, written, errors);
        QVERIFY(readBytes(out.filePath(QStringLiteral("photo.tif"))) == original);
        QVERIFY2(errors.size() == 1 && errors[0].contains(QStringLiteral("photo RAW")), qPrintable(errors.join(QLatin1Char('|'))));
        QCOMPARE(written, QStringList{out.filePath(QStringLiteral("vue.tif"))});
    }

    // Exporter sous rejoué vers un dossier, où rien n'a demandé : ni une photo RAW, ni le fichier du document n'y sont remplacés
    void replayedExportKeepsOriginals()
    {
        for (const bool raw : {true, false}) {
            QTemporaryDir dir;
            const QString path = dir.filePath(QStringLiteral("photo.png"));
            if (raw) QVERIFY(writeText(path, rawBytes()));
            else QVERIFY(cliImage().save(path));
            const QByteArray original = readBytes(path);
            MainWindow w;
            w.show();
            QVERIFY(w.openFile(path));
            ExportAsDialog dlg(&w, w.currentSession());
            auto* format = dlg.findChild<QComboBox*>(QStringLiteral("exportFormat"));
            format->setCurrentIndex(format->findData(QStringLiteral("png")));
            dlg.findChild<QToolButton*>(QStringLiteral("addScale"))->click();
            dlg.setProperty("playedValues", true);
            QString why;
            QVERIFY(!dlg.exportTo(dir.path(), &why));
            QVERIFY2(readBytes(path) == original, raw ? "RAW" : "PNG");
            QVERIFY2(why.contains(QStringLiteral("photo.png")), qPrintable(why));
            QCOMPARE(QDir(dir.path()).entryList(QDir::Files).size(), 1); // rien d'écrit avant l'erreur
            QTemporaryDir other;
            QVERIFY2(dlg.exportTo(other.path(), &why), qPrintable(why));
            QCOMPARE(QDir(other.path()).entryList(QDir::Files).size(), 2);
            w.dropDocuments();
        }
    }
};

static const UiTestsIn<UiTest430Relecture> registered;

#include "test_430_relecture.moc"

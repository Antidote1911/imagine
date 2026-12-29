#include "common.h"

#include <QDirIterator>

#include "../rawfixture.h"
#include "../../src/remote/workspace.h"
#include "../../src/ui/artboardexport.h"
#include "../../src/ui/savewebdialog.h"
#include "../../src/ui/variablesdialogs.h"

// Une exportation vers un dossier n'a rien demandé pour chaque fichier : elle ne remplace ni une photo RAW, ni une source de son
// document (lot 430)
class UiTest430Originaux : public UiTests {
    Q_OBJECT

    static QByteArray rawBytes()
    {
        const auto raw = bayerDng();
        return {reinterpret_cast<const char*>(raw.data()), qsizetype(raw.size())};
    }
    static QStringList filesIn(const QString& dir)
    {
        QStringList out;
        for (QDirIterator it(dir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories); it.hasNext();) out << QDir(dir).relativeFilePath(it.next());
        out.sort();
        return out;
    }
    struct Export {
        const char* name;
        std::function<void(const QString& dir)> run;
        Session* source = nullptr; // son fichier essayé aussi ; nullptr : le nom des fichiers dépend du sien
    };

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    void exportsKeepOriginals()
    {
        Preferences p = Preferences::load();
        p.quickAskLocation = false;
        p.save();
        MainWindow w;
        w.show();
        Session* s = w.newDocument(60, 40, true)->session();
        s->addLayer();
        const int layer = s->doc().active();
        s->doc().layer(layer).pixels.fillRect({5, 5, 20, 20}, {255, 0, 0, 255});
        s->renameLayer(layer, QStringLiteral("logo.png"));
        s->editLayers([](img::Document& d) { return img::newLayerComp(d, "Une", "", true, true, true); }, QStringLiteral("Test"));
        s->addSlice(QRect(0, 0, 30, 40), QStringLiteral("Tranche"));
        img::Variables vars;
        vars.defs = {{"vue", s->doc().layer(layer).uid, img::VarKind::Visibility}};
        vars.dataSets.push_back({"E1", {{"vue", img::VarKind::Visibility, true, {}}}});
        s->setVariables(vars);
        img::Document plans(100, 80);
        img::makeArtboard(plans, {0, 0, 60, 40}, {}, "Plan", false);
        Session boards(std::move(plans), QStringLiteral("Plans"));
        Session* film = w.newDocument(8, 4, false)->session();
        w.command(QStringLiteral("layer.videoLayers.newBlankVideoLayer"))->trigger();
        w.documentArea()->tabs()->setCurrentIndex(0);
        QVERIFY(w.currentSession() == s);

        // Les boîtes : l'erreur se ferme, celle des ensembles de données reçoit son dossier
        QString folder;
        QTimer timer;
        timer.callOnTimeout(&timer, [&] {
            QWidget* box = QApplication::activeModalWidget();
            if (auto* d = dynamic_cast<ExportDataSetsDialog*>(box)) {
                d->setFolder(folder);
                d->setNaming(QStringLiteral("{name}"), false, false, false, false);
                d->accept();
            } else if (auto* m = qobject_cast<QMessageBox*>(box)) m->accept();
            else if (auto* other = qobject_cast<QDialog*>(box)) other->reject();
        });
        timer.start(5);

        std::vector<Export> all;
        for (const char* format : {"png", "psd", "pdf", "tif"}) {
            const QString f = QLatin1String(format);
            all.push_back({"calques", [&w, s, f](const QString& dir) { w.exportLayers(s, dir, QStringLiteral("p"), f, false, false); }, s});
            all.push_back({"plans", [&boards, f](const QString& dir) {
                               ArtboardExportOptions o;
                               o.dir = dir;
                               o.prefix = QStringLiteral("p");
                               o.format = f;
                               QString error;
                               exportArtboardsToFiles(&boards, o, &error);
                           }, &boards});
            all.push_back({"compositions", [s, f](const QString& dir) {
                               LayerCompExportOptions o;
                               o.dir = dir;
                               o.prefix = QStringLiteral("p");
                               o.format = f;
                               QString error;
                               exportLayerCompsToFiles(s, o, &error);
                           }, s});
        }
        all.push_back({"plans en pages", [&boards](const QString& dir) {
                           ArtboardExportOptions o;
                           o.dir = dir;
                           o.prefix = QStringLiteral("p");
                           o.perArtboard = true;
                           QString error;
                           exportArtboardsToPdf(&boards, o, &error);
                       }, &boards});
        all.push_back({"compositions en PDF JPEG", [s](const QString& dir) {
                           LayerCompExportOptions o;
                           o.dir = dir;
                           o.prefix = QStringLiteral("p");
                           o.format = QStringLiteral("pdf");
                           o.pdfJpeg = true;
                           QString error;
                           exportLayerCompsToFiles(s, o, &error);
                       }, s});
        all.push_back({"ensembles de données", [&](const QString& dir) {
                           folder = dir;
                           QTRY_VERIFY(w.command(QStringLiteral("file.export.dataSetsAsFiles"))->isEnabled());
                           w.command(QStringLiteral("file.export.dataSetsAsFiles"))->trigger();
                       }, s});
        all.push_back({"générateur", [&w, s](const QString& dir) {
                           QStringList errors;
                           w.generateImageAssets(s, dir, &errors);
                       }, s});
        all.push_back({"tranches", [&w, s](const QString& dir) {
                           SaveForWebDialog d(&w, s);
                           QString error;
                           d.saveTo(QDir(dir).filePath(QStringLiteral("page.png")), &error);
                       }, s});
        all.push_back({"exportation rapide", [&w, s](const QString& dir) {
                           s->markSaved(QDir(dir).filePath(QStringLiteral("doc.imagine")));
                           w.quickExportPng(w.currentCanvas());
                       }});
        all.push_back({"rendu vidéo", [&w, film](const QString& dir) {
                           w.documentArea()->tabs()->setCurrentIndex(1);
                           QVERIFY(w.currentSession() == film);
                           w.renderVideo(dir);
                       }});
        QStringList lost;
        for (const Export& e : all) {
            QTemporaryDir fresh;
            e.run(fresh.path());
            const QStringList made = filesIn(fresh.path());
            QVERIFY2(!made.isEmpty(), e.name);
            for (const QString& name : {made.first(), made.last()}) {
                QTemporaryDir dir;
                const QString path = dir.filePath(name);
                QVERIFY(QDir().mkpath(QFileInfo(path).path()) && writeText(path, rawBytes()));
                e.run(dir.path());
                if (readBytes(path) != rawBytes()) lost << QString::fromUtf8(e.name) + QStringLiteral(" : RAW ") + name;
                if (!e.source) continue;
                // Le fichier du document lui-même
                QTemporaryDir own;
                const QString mine = own.filePath(name);
                const QByteArray original("l'original");
                QVERIFY(QDir().mkpath(QFileInfo(mine).path()) && writeText(mine, original));
                e.source->markSaved(mine);
                e.run(own.path());
                if (readBytes(mine) != original) lost << QString::fromUtf8(e.name) + QStringLiteral(" : source ") + name;
            }
        }
        // Les images d'un métrage, et un fichier lié, sont aussi des sources
        for (const bool folderOf : {true, false}) {
            QTemporaryDir dir;
            w.documentArea()->tabs()->setCurrentIndex(1);
            w.renderVideo(dir.path());
            const QStringList frames = filesIn(dir.path());
            QVERIFY(!frames.isEmpty());
            const QString frame = dir.filePath(frames.first());
            const QByteArray original("l'original");
            QVERIFY(writeText(frame, original));
            film->changeTimeline([&](img::Document& d) {
                for (int i = 0; i < d.layerCount(); ++i)
                    if (d.layer(i).video) {
                        auto v = std::make_shared<img::VideoData>(*d.layer(i).video);
                        v->path = (folderOf ? dir.path() : frame).toStdString();
                        d.layer(i).video = v;
                    }
                return true;
            });
            w.renderVideo(dir.path());
            if (readBytes(frame) != original) lost << (folderOf ? QStringLiteral("dossier du métrage") : QStringLiteral("fichier du métrage"));
        }
        QVERIFY2(lost.isEmpty(), qPrintable(lost.join(QLatin1Char('\n'))));
        w.dropDocuments();
    }

    // Le pilotage externe : le dossier d'écriture accordé ne permet pas de remplacer une photo RAW au suffixe d'une image
    void remoteKeepsRawFiles()
    {
        QTemporaryDir dir;
        QVERIFY(writeText(dir.filePath(QStringLiteral("photo.png")), rawBytes()));
        QVERIFY(cliImage().save(dir.filePath(QStringLiteral("image.png"))));
        remote::Workspace files;
        QString error;
        QVERIFY2(files.setRoots({}, dir.path(), error), qPrintable(error));
        QVERIFY(files.writable(QStringLiteral("image.png")).endsWith(QLatin1String("image.png")));
        QVERIFY(files.writable(QStringLiteral("neuve.png")).endsWith(QLatin1String("neuve.png")));
        QVERIFY_THROWS_EXCEPTION(remote::Refusal, files.writable(QStringLiteral("photo.png")));
    }
};

static const UiTestsIn<UiTest430Originaux> registered;

#include "test_430_originaux.moc"

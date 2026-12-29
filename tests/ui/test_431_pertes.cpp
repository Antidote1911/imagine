#include "common.h"

#include "../../src/ui/documentio.h"
#include "../../src/ui/fileinfodialog.h"
#include "../../src/ui/lensbatch.h"

// Ce qu'un geste ou une exportation pourrait perdre sans le dire, lot 431
class UiTest431Pertes : public UiTests {
    Q_OBJECT

    static void press(QListWidget* list, QPoint at, Qt::KeyboardModifiers mods)
    {
        for (const QEvent::Type type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent e(type, QPointF(at), QPointF(list->viewport()->mapToGlobal(at)), Qt::LeftButton, type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, mods);
            QApplication::sendEvent(list->viewport(), &e);
        }
    }
    static Session* masked(MainWindow& w)
    {
        Session* s = w.newDocument(60, 40, true)->session();
        s->addLayer();
        s->doc().layer(s->doc().active()).pixels.fillRect({10, 10, 20, 20}, {200, 40, 30, 255});
        s->commit(QStringLiteral("Remplir"));
        s->addMask(Session::MaskKind::RevealAll);
        return s;
    }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // Un clic sur une vignette agit après l'appui : si le document a changé entre les deux, l'autre reste tel quel
    void aLayerClickStaysInItsDocument()
    {
        MainWindow w;
        w.show();
        Session* one = masked(w);
        Session* two = masked(w);
        auto* panel = w.findChild<LayersPanel*>();
        auto* list = panel->findChild<QListWidget*>();
        const auto enabled = [](Session* s) { return s->doc().layer(1).mask && s->doc().layer(1).mask->enabled; };
        panel->setSession(one);
        QTRY_COMPARE(list->count(), 2);
        QVERIFY(enabled(one) && enabled(two));
        // La vignette du masque, là où Maj + clic désactive le masque
        const QRect row = list->visualItemRect(list->item(0));
        QPoint thumb;
        for (int x = row.left() + 60; x < row.right() && enabled(one); x += 6) {
            press(list, thumb = {x, row.center().y()}, Qt::ShiftModifier);
            QTest::qWait(5);
        }
        QVERIFY(!enabled(one));
        one->undo();
        QTest::qWait(20);
        const int steps = two->history().index();
        press(list, thumb, Qt::ShiftModifier);
        panel->setSession(two);
        QTest::qWait(20);
        QVERIFY2(enabled(two) && two->history().index() == steps, "le clic a agi sur l'autre document");
    }

    // Une exportation dans un dossier ne remplace pas le fichier d'un autre document ouvert
    void folderExportsKeepOtherOpenDocuments()
    {
        QTemporaryDir dir;
        QImage red(60, 40, QImage::Format_RGB32);
        red.fill(Qt::red);
        MainWindow w;
        Session* s = w.newDocument(60, 40, true)->session();
        s->addLayer();
        s->renameLayer(s->doc().active(), QStringLiteral("logo"));
        QCOMPARE(w.exportLayers(s, dir.path(), QStringLiteral("p"), QStringLiteral("png"), false, false), 2);
        const QString path = dir.filePath(QStringLiteral("p_0000_logo.png"));
        QVERIFY(QFileInfo::exists(path) && red.save(path));
        const QByteArray before = readBytes(path);
        QCOMPARE(documentio::keptOriginal(s, path), QString());
        QVERIFY(w.openFile(path));
        QTimer timer;
        timer.callOnTimeout(&timer, [] { if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept(); });
        timer.start(5);
        QCOMPARE(w.exportLayers(s, dir.path(), QStringLiteral("p"), QStringLiteral("png"), false, false), -1);
        QCOMPARE(readBytes(path), before);
        // La Correction de l'objectif par lots, qui n'a pas de document à elle
        QTemporaryDir sources, out;
        QVERIFY(red.save(sources.filePath(QStringLiteral("a.png"))));
        LensBatchSettings lens;
        lens.input = sources.path(), lens.output = out.path(), lens.format = QStringLiteral("png");
        QStringList written, errors;
        runLensBatch(lens, written, errors);
        QVERIFY2(written.size() == 1 && errors.isEmpty(), qPrintable(errors.join(u'\n')));
        const QString corrected = out.filePath(QStringLiteral("a.png"));
        QVERIFY(red.save(corrected) && w.openFile(corrected));
        const QByteArray opened = readBytes(corrected);
        written.clear();
        runLensBatch(lens, written, errors);
        QVERIFY(written.isEmpty() && errors.size() == 1);
        QCOMPARE(readBytes(corrected), opened);
        // Fermé, il se remplace
        w.dropDocuments();
        QCOMPARE(documentio::keptOriginal(nullptr, corrected), QString());
        errors.clear();
        runLensBatch(lens, written, errors);
        QVERIFY(written.size() == 1 && errors.isEmpty());
    }

    // « a b » et « a-b » ont le même nom en PNG : leur rang les sépare
    void layersWithTheSameFileNameStayApart()
    {
        QTemporaryDir dir;
        MainWindow w;
        Session* s = w.newDocument(20, 10, true)->session();
        for (const char* name : {"a b", "a-b"}) {
            s->addLayer();
            s->renameLayer(s->doc().active(), QLatin1String(name));
        }
        QCOMPARE(w.exportLayers(s, dir.path(), QStringLiteral("p"), QStringLiteral("png"), false, false), 3);
        QCOMPARE(QDir(dir.path()).entryList({QStringLiteral("*.png")}).size(), 3);
    }

    // Les métadonnées d'origine qu'un JPEG ne peut pas garder : un message le dit
    void lostMetadataIsTold()
    {
        img::Document doc(8, 6);
        doc.addLayer("Fond");
        doc.layer(0).pixels.fillRect({0, 0, 8, 6}, {20, 90, 160, 255});
        const std::string open = "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\"><rdf:Description rdf:about=\"\" xmlns:mine=\"urn:a\">";
        const std::string close = "</rdf:Description></rdf:RDF></x:xmpmeta>";
        const auto told = [&](const char* suffix) {
            QString error;
            QStringList notes;
            const QByteArray bytes = documentio::encodeImage(doc, QLatin1String(suffix), {}, doc, error, &notes);
            if (bytes.isEmpty()) qWarning("%s", qPrintable(error));
            return notes.join(u' ');
        };
        doc.xmp = open + "<mine:note>gardé</mine:note>" + close;
        QCOMPARE(told("jpg"), QString());
        doc.info.title = "Titre";
        QCOMPARE(told("jpg"), QString());
        // Trop long pour un segment, même allégé
        doc.xmp = open + "<mine:note>" + std::string(70000, 'x') + "</mine:note>" + close;
        QVERIFY(told("jpg").contains(QStringLiteral("XMP")));
        QCOMPARE(told("png"), QString());
        // Mal formé : il ne se complète pas, et les champs d'Informations le remplacent
        doc.xmp = "<x:xmpmeta><rdf:RDF><mine:note>perdu</mine:note>";
        for (const char* suffix : {"jpg", "png", "webp"}) QVERIFY2(told(suffix).contains(QStringLiteral("XMP")), suffix);
        doc.info = {};
        QCOMPARE(told("jpg"), QString()); // sans champ à écrire, il part tel quel
        // Dans la fenêtre, avec le message de l'enregistrement
        doc.info.title = "Titre";
        QTemporaryDir dir;
        MainWindow w;
        w.addDocument(doc, {}, QStringLiteral("a"));
        QString error;
        QVERIFY2(w.writeFile(w.currentCanvas(), dir.filePath(QStringLiteral("a.jpg")), true, &error), qPrintable(error));
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("XMP")));
        w.dropDocuments();
    }
};

static const UiTestsIn<UiTest431Pertes> registered;
#include "test_431_pertes.moc"

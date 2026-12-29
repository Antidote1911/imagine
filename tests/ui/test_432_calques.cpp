#include "common.h"

// Suppr dans les panneaux, métadonnées signalées en TIFF et PSD, lot 432
class UiTest432Calques : public UiTests {
    Q_OBJECT

    static void showPanel(MainWindow& w, const char* id)
    {
        QAction* a = w.command(QLatin1String(id));
        QVERIFY(a);
        const QString dock = QString::fromLatin1(id).section(u'.', -1);
        for (QWidget* x : QApplication::allWidgets())
            if (auto* d = qobject_cast<ads::CDockWidget*>(x); d && d->objectName() == dock) {
                if (d->isClosed()) a->trigger();
                if (d->isInFloatingContainer()) d->dockManager()->addDockWidget(ads::LeftDockWidgetArea, d); // une fenêtre flottante ne prend pas le clavier ici
                d->setAsCurrentTab();
            }
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
    }
    template <class W> static W* anywhere(const char* name) // un panneau derrière un autre n'est plus un enfant de la fenêtre
    {
        for (QWidget* x : QApplication::allWidgets())
            if (auto* f = qobject_cast<W*>(x); f && f->objectName() == QLatin1String(name)) return f;
        return nullptr;
    }
    static void clickRow(QListWidget* list, int row)
    {
        const QRect r = list->visualItemRect(list->item(row));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, {r.left() + 90, r.center().y()});
        QTest::qWait(20);
        list->setFocus();
    }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // Un paquet XMP mal formé remplacé se dit aussi en TIFF et en PSD, sans faire passer l'enregistrement pour une copie
    void lostMetadataIsToldInLayeredFiles()
    {
        img::Document doc(8, 6);
        doc.addLayer("Fond");
        doc.layer(0).pixels.fillRect({0, 0, 8, 6}, {20, 90, 160, 255});
        QTemporaryDir dir;
        for (const bool broken : {false, true}) {
            doc.info.title = "Titre";
            doc.xmp = broken ? "<x:xmpmeta><rdf:RDF><mine:note>perdu</mine:note>" : "";
            for (const char* suffix : {"tif", "psd", "psb"}) {
                MainWindow w;
                Session* s = w.addDocument(doc, {}, QStringLiteral("a"))->session();
                s->addLayer();
                const QString path = dir.filePath(QStringLiteral("a.") + QLatin1String(suffix));
                QString error;
                QVERIFY2(w.writeFile(w.currentCanvas(), path, false, &error), qPrintable(error));
                QCOMPARE(w.statusBar()->currentMessage().contains(QStringLiteral("XMP")), broken);
                QCOMPARE(s->path(), path); // le document lui-même, pas une copie
                QVERIFY(!s->isModified());
                w.dropDocuments();
            }
        }
    }
};

static const UiTestsIn<UiTest432Calques> registered;
#include "test_432_calques.moc"

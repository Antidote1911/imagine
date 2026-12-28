#include "common.h"

#include "core/document.h"

class UiTest405Divers : public UiTests {
    Q_OBJECT

private slots:
    // Journal des mesures : chaque en-tête dit ce que contient sa colonne
    void measurementHeaderTips()
    {
        img::MeasurementLog log;
        const img::Document doc(20, 20);
        const img::RulerLine ruler{{1, 1}, {11, 1}};
        QVERIFY(log.record(doc, "Image", "08:00", ruler).empty());
        MeasurementLogPanel panel(&log);
        panel.refresh();
        const QTableWidget* table = panel.table();
        QVERIFY(table->columnCount() > 5);
        QSet<QString> tips;
        for (int c = 0; c < table->columnCount(); ++c) {
            const QTableWidgetItem* header = table->horizontalHeaderItem(c);
            QVERIFY2(header->toolTip().startsWith(header->text() + QStringLiteral(" – ")), qPrintable(header->text()));
            tips.insert(header->toolTip());
        }
        QCOMPARE(int(tips.size()), table->columnCount());
    }

    // Convertir en objet lié propose le nom du calque avec l'extension du contenu (PhotoCraft #26920)
    void linkedNameSuggestion()
    {
        const auto name = [](const char* layer, const char* contents) { return MainWindow::linkedFileName(QString::fromUtf8(layer), QString::fromUtf8(contents)); };
        QCOMPARE(name("Logo", "photo.png"), QStringLiteral("Logo.png"));
        QCOMPARE(name("Été 1/2", "a.PSD"), QStringLiteral("Été 1_2.PSD"));
        QCOMPARE(name("Fond", "a.xcf.gz"), QStringLiteral("Fond.xcf.gz"));
        QCOMPARE(name("photo.PNG", "origine.png"), QStringLiteral("origine.png"));
        for (const char* kept : {"dessin.svg", "page.pdf", "brut.dng", "sans extension"}) QCOMPARE(name("Calque", kept), QString::fromUtf8(kept));
        QCOMPARE(name(" . ", "a.png"), QStringLiteral("calque.png"));
        QVERIFY(name(std::string(400, 'x').c_str(), "a.png").size() <= 204);
    }

    // Contour sur un calque vide : la boîte s'ouvre, puis OK dit qu'il n'y a rien à entourer
    void strokeOnEmptyLayer()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(40, 40, false)->session();
        s->addLayer();
        QAction* stroke = w.command(QStringLiteral("edit.stroke"));
        QTRY_VERIFY(stroke->isEnabled());
        const int states = s->history().count();
        QString said;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->findChild<QSpinBox*>(QStringLiteral("strokeWidth")));
            expectBox(w, &said);
            dlg->accept();
        });
        stroke->trigger();
        QCOMPARE(said, QStringLiteral("Il n'y a rien à entourer sur ce calque."));
        QCOMPARE(s->history().count(), states);
        QVERIFY(!s->stroke(2, 0, img::ToolColor{}, {}));
    }

    // Annuler la suppression d'une annotation la choisit ; annuler Tout effacer n'en choisit aucune (PhotoCraft #31274)
    void undoneNoteDeletionReselects()
    {
        MainWindow w;
        Session* s = w.newDocument(40, 40, true)->session();
        for (int i = 0; i < 3; ++i) s->addNote({5. + i, 5.}, QStringLiteral("A"), {255, 255, 0, 255});
        s->deleteNote(0);
        s->selectNote(1);
        s->undo();
        QCOMPARE(int(s->doc().notes.size()), 3);
        QCOMPARE(s->selectedNote(), 0);
        s->selectNote(-1);
        s->clearNotes();
        s->undo();
        QCOMPARE(int(s->doc().notes.size()), 3);
        QCOMPARE(s->selectedNote(), -1);
    }

    // Dernier filtre redonne d'autres cellules à Cristallisation (PhotoCraft #27685)
    void crystallizeDrawsNewCells()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(80, 80, false)->session();
        for (int x = 0; x < 80; x += 2) s->doc().layer(0).pixels.fillRect({x, 0, 1, 80}, {uint8_t(x * 3), 40, uint8_t(255 - x), 255});
        s->commit(QStringLiteral("Rayures")); // l'annulation y revient
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->accept();
        });
        w.command(QStringLiteral("filter.pixelate.crystallize"))->trigger();
        s->finishLate();
        const QImage first = s->render();
        s->undo();
        QAction* last = w.command(QStringLiteral("filter.lastFilter"));
        QTRY_VERIFY(last->isEnabled());
        last->trigger();
        s->finishLate();
        QCOMPARE(s->history().count(), 3);
        QVERIFY(s->render() != first);
    }

    // Un clic de Sélection de tranche sur des tranches verrouillées : l'alerte, et le choix reste (PhotoCraft #26589)
    void lockedSliceClickAlerts()
    {
        MainWindow w;
        w.show();
        CanvasWidget* canvas = w.newDocument(100, 100, false);
        Session* s = canvas->session();
        const uint32_t first = s->addSlice({0, 0, 30, 30}, QStringLiteral("Tranche")), second = s->addSlice({50, 50, 30, 30}, QStringLiteral("Tranche"));
        s->selectSlices({first});
        w.command(QStringLiteral("view.lockSlices"))->trigger();
        w.setTool(Tool::SliceSelect);
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QString said;
        expectBox(w, &said);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({60, 60}).toPoint());
        QTRY_VERIFY(said.contains(QStringLiteral("Les tranches sont verrouillées")));
        QCOMPARE(s->selectedSlices(), std::vector<uint32_t>{first});
        QVERIFY(second != first);
    }
};

static const UiTestsIn<UiTest405Divers> registered;

#include "test_405_divers.moc"

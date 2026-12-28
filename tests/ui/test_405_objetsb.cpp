#include "common.h"

#include <QFileDialog>
#include <QFontComboBox>

// Règles reprises de PhotoCraft : extension telle que tapée, cible au mode Masque, repères avec Ctrl, longueurs dans la barre de
// transformation, outil rendu après la saisie d'un texte
class UiTest405ObjetsB : public UiTests {
    Q_OBJECT

    static MainWindow* shown(MainWindow& w)
    {
        w.show();
        return QTest::qWaitForWindowExposed(&w) ? &w : nullptr;
    }
    static void addText(Session* s)
    {
        img::TextContent t;
        t.text = "Bonjour";
        t.size = 40;
        t.m = {1, 0, 0, 1, 40, 100};
        s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
    }

private slots:
    // Le nom proposé garde l'extension du fichier telle qu'elle est écrite, si le format reste le même (PhotoCraft #29967)
    void typedExtensionStays()
    {
        QTemporaryDir dir;
        QImage red(20, 10, QImage::Format_RGB32);
        red.fill(Qt::red);
        const QString path = dir.filePath(QStringLiteral("Foo.PNG"));
        QVERIFY(red.save(path, "PNG"));
        MainWindow w;
        w.openFile(path);
        QTRY_VERIFY(w.currentCanvas() && w.currentSession()->path() == path);
        QString proposed;
        const auto look = [&](bool copy) {
            proposed.clear();
            QTimer::singleShot(0, &w, [&proposed] {
                auto* dlg = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                if (auto* edit = dlg->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))) proposed = QFileInfo(edit->text()).fileName();
                dlg->reject();
            });
            w.command(copy ? QStringLiteral("file.saveACopy") : QStringLiteral("file.saveAs"))->trigger();
        };
        look(false);
        QCOMPARE(proposed, QStringLiteral("Foo.PNG"));
        look(true);
        QCOMPARE(proposed, QStringLiteral("Foo copie.PNG"));
        w.currentSession()->addLayer(); // un autre format : son extension à lui
        look(false);
        QCOMPARE(proposed, QStringLiteral("Foo.imagine"));
        // Composants d'image : « x.PNG8 » s'écrit « x.PNG »
        Session* s = w.currentSession();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 5, 5}, {0, 0, 255, 255});
        s->renameLayer(s->doc().active(), QStringLiteral("x.PNG8"));
        QTemporaryDir out;
        QStringList errors;
        w.generateImageAssets(s, out.path(), &errors);
        QVERIFY(errors.isEmpty());
        QCOMPARE(QDir(out.path()).entryList(QDir::Files), QStringList{QStringLiteral("x.PNG")});
    }

    // Ouvrir un fichier déjà ouvert montre son onglet (PhotoCraft #6598)
    void openFileShowsItsTab()
    {
        QTemporaryDir dir;
        QImage red(20, 10, QImage::Format_RGB32);
        red.fill(Qt::red);
        const QString a = dir.filePath(QStringLiteral("a.png")), b = dir.filePath(QStringLiteral("b.png"));
        QVERIFY(red.save(a) && red.save(b));
        MainWindow w;
        QVERIFY(w.openFile(a) && w.openFile(b));
        CanvasWidget* second = w.currentCanvas();
        QVERIFY(w.openFile(QDir(dir.path()).filePath(QStringLiteral("./a.png"))));
        QVERIFY(w.currentCanvas() != second);
        QCOMPARE(QFileInfo(w.currentSession()->path()).fileName(), QStringLiteral("a.png"));
        QVERIFY(w.canvasAt(0) && w.canvasAt(1) && !w.canvasAt(2));
        QVERIFY(w.openFile(b));
        QCOMPARE(w.currentCanvas(), second);
    }
};

static const UiTestsIn<UiTest405ObjetsB> registered;

#include "test_405_objetsb.moc"

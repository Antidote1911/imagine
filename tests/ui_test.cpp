// Essai de bout en bout de l'interface (hors écran) : document, trait de pinceau à la souris, calques,
// annulation.
#include "canvaswidget.h"
#include "mainwindow.h"

#include <QAction>
#include <QApplication>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QSettings>
#include <QStandardPaths>
#include <QTest>

class UiTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true); // réglages à part de ceux de l'utilisateur
        QSettings().clear();
    }

    void paintUndoLayers()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));

        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        QCOMPARE(s->doc().layerCount(), 2);
        QCOMPARE(s->history().count(), 1);

        // Menus de Photoshop : les neuf menus et Aide ; une commande faite est active, une autre grisée
        QCOMPARE(w.menuBar()->actions().size(), 10);
        QCOMPARE(w.menuBar()->actions().first()->text(), QStringLiteral("Fichier"));
        QVERIFY(w.command(QStringLiteral("file.new"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("layer.flattenImage"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("image.imageSize")) && !w.command(QStringLiteral("image.imageSize"))->isEnabled());

        // Le panneau Calques montre les deux calques, celui du haut en premier
        auto* layerList = w.findChild<QListWidget*>();
        QVERIFY(layerList);
        QTRY_COMPARE(layerList->count(), 2);
        QCOMPARE(layerList->item(0)->text(), QStringLiteral("Calque 1"));

        w.tools().brush.size = 30;
        w.tools().brush.hardness = 1;
        w.tools().foreground = QColor(255, 0, 0);

        // Trait horizontal au milieu du document
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(100, 150));
        QTest::mouseMove(canvas, at(200, 150));
        QTest::mouseMove(canvas, at(300, 150));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(300, 150));

        QCOMPARE(s->render().pixelColor(200, 150), QColor(255, 0, 0));
        QCOMPARE(s->render().pixelColor(200, 50), QColor(255, 255, 255));
        QCOMPARE(s->history().count(), 2);
        QVERIFY(s->isModified());

        // Le calque masqué ne se voit plus
        s->setLayerVisible(1, false);
        QCOMPARE(s->render().pixelColor(200, 150), QColor(255, 255, 255));
        s->undo();
        QCOMPARE(s->render().pixelColor(200, 150), QColor(255, 0, 0));

        // Gomme, puis annulation du tout
        w.setTool(Tool::Eraser);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(200, 150));
        QCOMPARE(s->render().pixelColor(200, 150), QColor(255, 255, 255));
        s->undo();
        s->undo();
        QCOMPARE(s->render().pixelColor(200, 150), QColor(255, 255, 255));
        QVERIFY(!s->history().canUndo());
        s->redo();
        QCOMPARE(s->render().pixelColor(200, 150), QColor(255, 0, 0));

        // Outil Zoom : un clic double le zoom, Alt + clic le divise par deux
        w.setTool(Tool::Zoom);
        const double before = canvas->zoom();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->rect().center());
        QCOMPARE(canvas->zoom(), before * 2);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, canvas->rect().center());
        QCOMPARE(canvas->zoom(), before);
        w.setTool(Tool::Move); // outil pas encore fait : refusé
        QCOMPARE(w.tools().tool, Tool::Zoom);

        // Raccourcis des outils
        QTest::keyClick(&w, Qt::Key_B);
        QCOMPARE(w.tools().tool, Tool::Brush);
        QTest::keyClick(&w, Qt::Key_E);
        QCOMPARE(w.tools().tool, Tool::Eraser);

        // Pipette
        w.setTool(Tool::Eyedropper);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 20));
        QCOMPARE(w.tools().foreground, QColor(255, 255, 255));

        // Calques : ajout, fusion, aplatissement
        s->addLayer();
        QCOMPARE(s->doc().layerCount(), 3);
        s->flatten();
        QCOMPARE(s->doc().layerCount(), 1);
        QCOMPARE(s->render().pixelColor(200, 150), QColor(255, 0, 0));
        QTest::qWait(50); // laisse les panneaux se reconstruire

        // Captures pour contrôler l'aspect à l'œil : IMAGINE_CAPTURES=dossier ./ui_test
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            s->addLayer();
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/fenetre.png"));
            for (QAction* top : w.menuBar()->actions()) {
                top->menu()->adjustSize();
                top->menu()->grab().save(shots + QStringLiteral("/menu-%1.png").arg(top->text()));
            }
        }

        s->markSaved(QStringLiteral("/tmp/essai.png")); // pas de question à la fermeture
        w.close();
    }
};

int main(int argc, char** argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    UiTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "ui_test.moc"

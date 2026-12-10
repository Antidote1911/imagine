// Essai de bout en bout de l'interface (hors écran) : document, trait de pinceau à la souris, calques,
// annulation, sélections, déplacement d'un calque, format .imagine, presse-papiers, remplissages.
#include "canvaswidget.h"
#include "layerspanel.h"
#include "mainwindow.h"
#include "core/history.h"
#include "optionsbar.h"

#include <QIcon>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDialog>

#include <functional>
#include <QAbstractButton>
#include <QSpinBox>
#include <QRadioButton>
#include <QMessageBox>
#include <QDoubleSpinBox>
#include <QButtonGroup>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QKeySequence>
#include <QLabel>
#include <QWheelEvent>
#include <QFileInfo>
#include <QTreeWidget>
#include <QFile>
#include <QDir>
#include <QLineEdit>
#include <QComboBox>
#include <QCheckBox>
#include <QToolButton>
#include <QTabWidget>

class UiTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true); // réglages à part de ceux de l'utilisateur
        QSettings().clear();
    }

    void appIcon()
    {
        // Icône de l'application (papillon) : présente dans les ressources et lisible
        const QIcon icon(QStringLiteral(":/app/imagine.svg"));
        QVERIFY(!icon.isNull());
        const QImage img = icon.pixmap(64, 64).toImage();
        QVERIFY(!img.isNull() && img.pixelColor(32, 40).alpha() > 0);
    }

    void paintUndoLayers()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));

        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer(); // comme dans Photoshop, un nouveau document n'a que l'arrière-plan
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        QCOMPARE(s->doc().layerCount(), 2);
        QCOMPARE(s->history().count(), 2); // « Nouveau », puis « Nouveau calque »

        // Menus de Photoshop : les neuf menus et Aide ; une commande faite est active, une autre grisée
        QCOMPARE(w.menuBar()->actions().size(), 10);
        QCOMPARE(w.menuBar()->actions().first()->text(), QStringLiteral("Fichier"));
        QVERIFY(w.command(QStringLiteral("file.new"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("layer.flattenImage"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("image.duplicate")) && !w.command(QStringLiteral("image.duplicate"))->isEnabled());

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
        QCOMPARE(s->history().count(), 3);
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
        QCOMPARE(s->history().index(), 1); // il ne reste que la création du calque à annuler
        s->redo();
        QCOMPARE(s->render().pixelColor(200, 150), QColor(255, 0, 0));

        // Outil Zoom : un clic double le zoom, Alt + clic le divise par deux
        w.setTool(Tool::Zoom);
        const double before = canvas->zoom();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->rect().center());
        QCOMPARE(canvas->zoom(), before * 2);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, canvas->rect().center());
        QCOMPARE(canvas->zoom(), before);
        w.setTool(Tool::Slice); // outil pas encore fait : refusé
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

    void selections()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer(); // comme dans Photoshop, un nouveau document n'a que l'arrière-plan
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, to);
        };
        const auto bounds = [&] { return toQRect(s->doc().selection().bounds()); };

        // Sans sélection : Désélectionner et Intervertir sont grisés
        QVERIFY(!w.command(QStringLiteral("select.deselect"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("select.inverse"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("select.all"))->isEnabled());

        // Rectangle de sélection (touche M), accroché aux pixels
        QTest::keyClick(&w, Qt::Key_M);
        QCOMPARE(w.tools().tool, Tool::RectMarquee);
        drag(at(100, 50), at(200, 150));
        QCOMPARE(bounds(), QRect(100, 50, 100, 100));
        QVERIFY(w.command(QStringLiteral("select.deselect"))->isEnabled());
        QCOMPARE(s->history().count(), 3);

        // Maj à l'appui : ajouter ; Alt : soustraire ; Maj + Alt : intersection
        drag(at(150, 50), at(300, 150), Qt::ShiftModifier);
        QCOMPARE(bounds(), QRect(100, 50, 200, 100));
        drag(at(90, 40), at(150, 160), Qt::AltModifier);
        QCOMPARE(bounds(), QRect(150, 50, 150, 100));
        drag(at(0, 0), at(200, 100), Qt::ShiftModifier | Qt::AltModifier);
        QCOMPARE(bounds(), QRect(150, 50, 50, 50));

        // Le pinceau ne peint que dans la sélection
        w.setTool(Tool::Brush);
        w.tools().brush.size = 40;
        w.tools().brush.hardness = 1;
        w.tools().foreground = QColor(0, 0, 255);
        drag(at(120, 75), at(260, 75));
        QCOMPARE(s->render().pixelColor(175, 75), QColor(0, 0, 255));
        QCOMPARE(s->render().pixelColor(140, 75), QColor(255, 255, 255));
        QCOMPARE(s->render().pixelColor(210, 75), QColor(255, 255, 255));

        // Intervertir, tout sélectionner, désélectionner, resélectionner
        w.command(QStringLiteral("select.inverse"))->trigger();
        QCOMPARE(bounds(), QRect(0, 0, 400, 300));
        QCOMPARE(int(s->doc().selection().at(175, 75)), 0);
        w.command(QStringLiteral("select.all"))->trigger();
        QCOMPARE(int(s->doc().selection().at(175, 75)), 255);
        QVERIFY(!w.command(QStringLiteral("select.reselect"))->isEnabled());
        w.command(QStringLiteral("select.deselect"))->trigger();
        QVERIFY(!s->doc().hasSelection());
        QVERIFY(w.command(QStringLiteral("select.reselect"))->isEnabled());
        w.command(QStringLiteral("select.reselect"))->trigger();
        QCOMPARE(bounds(), QRect(0, 0, 400, 300));
        s->undo(); // la sélection suit l'historique
        QVERIFY(!s->doc().hasSelection());

        // Un simple clic avec l'outil désélectionne
        w.setTool(Tool::RectMarquee);
        drag(at(10, 10), at(60, 60));
        QVERIFY(s->doc().hasSelection());
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(300, 200));
        QVERIFY(!s->doc().hasSelection());

        // Ellipse (Maj + M passe à l'outil suivant du groupe)
        QTest::keyClick(&w, Qt::Key_M, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::EllipseMarquee);
        drag(at(100, 100), at(200, 200));
        QCOMPARE(bounds(), QRect(100, 100, 100, 100));
        QCOMPARE(int(s->doc().selection().at(150, 150)), 255);
        QCOMPARE(int(s->doc().selection().at(102, 102)), 0);

        // Rangée et colonne d'un pixel
        w.setTool(Tool::SingleRowMarquee);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 20));
        QCOMPARE(bounds(), QRect(0, 20, 400, 1));
        w.setTool(Tool::SingleColumnMarquee);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 20));
        QCOMPARE(bounds(), QRect(50, 0, 1, 300));

        // Lasso (touche L) : triangle tracé à main levée
        QTest::keyClick(&w, Qt::Key_L);
        QCOMPARE(w.tools().tool, Tool::Lasso);
        w.tools().antialias = false;
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(50, 50));
        QTest::mouseMove(canvas, at(150, 50));
        QTest::mouseMove(canvas, at(50, 150));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(50, 150));
        QCOMPARE(int(s->doc().selection().at(60, 60)), 255);
        QCOMPARE(int(s->doc().selection().at(140, 140)), 0);

        // Lasso polygonal : trois clics, Entrée ferme ; puis Échap abandonne un tracé
        w.setTool(Tool::PolygonLasso);
        const int states = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(200, 200));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(300, 200));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(300, 280));
        QCOMPARE(s->history().count(), states); // rien tant que le polygone est ouvert
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(int(s->doc().selection().at(290, 210)), 255);
        QCOMPARE(int(s->doc().selection().at(210, 270)), 0);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(10, 10));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 10));
        QTest::keyClick(canvas, Qt::Key_Escape);
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(int(s->doc().selection().at(290, 210)), 255);

        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/selection.png"));
        }
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    void moveAndNativeFile()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer(); // comme dans Photoshop, un nouveau document n'a que l'arrière-plan
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };

        // Un point rouge sur le calque 1, déplacé avec l'outil Déplacement (touche V)
        w.tools().brush.size = 20;
        w.tools().brush.hardness = 1;
        w.tools().foreground = QColor(255, 0, 0);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(100, 100));
        QCOMPARE(s->render().pixelColor(100, 100), QColor(255, 0, 0));
        QTest::keyClick(&w, Qt::Key_V);
        QCOMPARE(w.tools().tool, Tool::Move);
        const int states = s->history().count();
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(100, 100));
        QTest::mouseMove(canvas, at(150, 120));
        QTest::mouseMove(canvas, at(200, 150));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(200, 150));
        QCOMPARE(s->doc().layer(1).x, 100);
        QCOMPARE(s->doc().layer(1).y, 50);
        QCOMPARE(s->render().pixelColor(100, 100), QColor(255, 255, 255));
        QCOMPARE(s->render().pixelColor(200, 150), QColor(255, 0, 0));
        QCOMPARE(s->history().count(), states + 1); // un seul état pour tout le déplacement

        // Flèches : un pixel, dix avec Maj ; un clic sans déplacement ne crée pas d'état
        QTest::keyClick(canvas, Qt::Key_Right);
        QTest::keyClick(canvas, Qt::Key_Down, Qt::ShiftModifier);
        QCOMPARE(s->doc().layer(1).x, 101);
        QCOMPARE(s->doc().layer(1).y, 60);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(10, 10));
        QCOMPARE(s->history().count(), states + 3);

        // Le calque sort du document puis revient : rien n'est perdu
        s->moveActiveLayerBy(-300, 0);
        QCOMPARE(s->render().pixelColor(201, 160), QColor(255, 255, 255));
        s->moveActiveLayerBy(300, 0);
        QCOMPARE(s->render().pixelColor(201, 160), QColor(255, 0, 0));
        s->undo();
        s->undo();
        QCOMPARE(s->doc().layer(1).x, 100);

        // Format .imagine : calques, position, opacité et sélection reviennent à l'ouverture
        s->setLayerOpacity(1, 50);
        s->commitLayerOpacity();
        s->selectAll();
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("essai.imagine"));
        QString error;
        QVERIFY2(s->writeNative(path, error), qPrintable(error));
        const QImage before = s->render();
        QVERIFY(w.openFile(path));
        Session* opened = w.currentSession();
        QVERIFY(opened != s);
        QCOMPARE(opened->doc().layerCount(), 2);
        QCOMPARE(opened->doc().layer(1).x, 100);
        QCOMPARE(QString::fromStdString(opened->doc().layer(1).name), QStringLiteral("Calque 1"));
        QVERIFY(opened->doc().hasSelection());
        QCOMPARE(opened->render(), before);
        QVERIFY(!opened->isModified());
        QCOMPARE(opened->title(), QStringLiteral("essai.imagine"));

        // Un fichier qui n'est pas un document Imagine est refusé sans rien ouvrir
        img::Document none;
        QFile junk(dir.filePath(QStringLiteral("faux.imagine")));
        QVERIFY(junk.open(QIODevice::WriteOnly));
        junk.write("pas un document");
        junk.close();
        QVERIFY(!Session::readNative(junk.fileName(), none, error));
        QVERIFY(!error.isEmpty());

        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    void clipboardAndFills()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer(); // comme dans Photoshop, un nouveau document n'a que l'arrière-plan
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, to);
        };
        const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
        const QColor red(255, 0, 0), white(255, 255, 255), blue(0, 0, 255);

        // Sans sélection : couper, copier et effacer sont grisés, comme dans Photoshop
        for (const char* id : {"edit.cut", "edit.copy", "edit.copyMerged", "edit.clear"}) QVERIFY(!w.command(QLatin1String(id))->isEnabled());
        QVERIFY(w.command(QStringLiteral("edit.fill"))->isEnabled());

        // Remplir la sélection avec la couleur de premier plan (Alt + Retour arrière)
        w.setTool(Tool::RectMarquee);
        drag(at(100, 100), at(200, 200));
        w.tools().foreground = red;
        QTest::keyClick(&w, Qt::Key_Backspace, Qt::AltModifier);
        QCOMPARE(s->render().pixelColor(150, 150), red);
        QCOMPARE(s->render().pixelColor(90, 150), white);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Remplir"));
        QVERIFY(w.command(QStringLiteral("edit.copy"))->isEnabled());

        // Copier puis coller : nouveau calque au même endroit (centré sur la sélection), sélection retirée
        run("edit.copy");
        QCOMPARE(QApplication::clipboard()->image().size(), QSize(100, 100));
        QVERIFY(w.command(QStringLiteral("edit.paste"))->isEnabled());
        run("edit.paste");
        QCOMPARE(s->doc().layerCount(), 3);
        QCOMPARE(s->doc().active(), 2);
        QCOMPARE(s->doc().layer(2).x, 100);
        QCOMPARE(s->doc().layer(2).y, 100);
        QVERIFY(!s->doc().hasSelection());
        QCOMPARE(s->doc().layer(2).pixelAt(150, 150).r, uint8_t(255));

        // Sans sélection, le collage est centré sur le document ; « Coller en place » reprend la position d'origine
        run("edit.paste");
        QCOMPARE(s->doc().layer(3).x, 150);
        QCOMPARE(s->doc().layer(3).y, 100);
        run("edit.pasteSpecial.pasteInPlace");
        QCOMPARE(s->doc().layer(4).x, 100);
        s->undo();
        s->undo();
        QCOMPARE(s->doc().layerCount(), 3);

        // Couper : les pixels partent du calque et vont dans le presse-papiers ; Suppr efface
        s->setActiveLayer(1);
        drag(at(100, 100), at(150, 200));
        run("edit.cut");
        QCOMPARE(QApplication::clipboard()->image().size(), QSize(50, 100));
        QCOMPARE(int(s->doc().layer(1).pixelAt(120, 150).a), 0);
        QCOMPARE(int(s->doc().layer(1).pixelAt(160, 150).a), 255);
        drag(at(150, 100), at(200, 150));
        QTest::keyClick(&w, Qt::Key_Delete);
        QCOMPARE(int(s->doc().layer(1).pixelAt(160, 120).a), 0);
        QCOMPARE(int(s->doc().layer(1).pixelAt(160, 180).a), 255);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Effacer"));

        // Copier avec fusion : l'image de tous les calques
        run("select.all");
        run("edit.copyMerged");
        QCOMPARE(QApplication::clipboard()->image().size(), QSize(400, 300));
        QCOMPARE(QApplication::clipboard()->image().pixelColor(5, 5), white);
        run("select.deselect");

        // Boîte Remplir : validée telle quelle, elle remplit tout le calque avec la couleur de premier plan
        s->setLayerVisible(2, false);
        w.tools().foreground = blue;
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (dlg) dlg->accept();
        });
        run("edit.fill");
        QCOMPARE(s->render().pixelColor(5, 5), blue);
        s->undo();
        QCOMPARE(s->render().pixelColor(5, 5), white);

        w.activateWindow(); // la boîte de dialogue avait pris le clavier
        QVERIFY(QTest::qWaitForWindowActive(&w));
        // Pot de peinture (touche G, Maj + G pour passer du dégradé au pot) : la zone transparente autour du reste rouge
        QTest::keyClick(&w, Qt::Key_G);
        if (w.tools().tool != Tool::PaintBucket) QTest::keyClick(&w, Qt::Key_G, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::PaintBucket);
        w.tools().bucket.antialias = false;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 20));
        QCOMPARE(s->render().pixelColor(20, 20), blue);
        QCOMPARE(s->render().pixelColor(120, 150), blue); // la partie coupée, transparente, touche le reste
        QCOMPARE(s->render().pixelColor(160, 180), red);  // le rouge restant n'est pas de la même couleur
        s->undo();
        // « Tous les calques » : la région se cherche dans l'image fusionnée (le blanc de l'arrière-plan)
        w.tools().bucket.allLayers = true;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(160, 180)); // sur le rouge : seul le rouge est rempli
        QCOMPARE(s->render().pixelColor(160, 180), blue);
        QCOMPARE(s->render().pixelColor(20, 20), white);
        // Dans une sélection : limité à la sélection ; un clic en dehors ne fait rien
        w.setTool(Tool::RectMarquee);
        drag(at(300, 0), at(400, 50));
        w.setTool(Tool::PaintBucket);
        const int states = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 20));
        QCOMPARE(s->history().count(), states);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(350, 20));
        QCOMPARE(s->render().pixelColor(350, 20), blue);
        QCOMPARE(s->render().pixelColor(290, 20), white);
        run("select.deselect");

        // Dégradé du premier plan vers l'arrière-plan, tracé de gauche à droite
        w.setTool(Tool::Gradient);
        w.tools().foreground = Qt::black;
        w.tools().background = white;
        drag(at(100, 150), at(300, 150));
        QCOMPARE(s->render().pixelColor(50, 250), QColor(Qt::black));
        QCOMPARE(s->render().pixelColor(350, 250), white);
        const int mid = s->render().pixelColor(200, 250).red();
        QVERIFY(mid > 120 && mid < 136);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Dégradé"));
        // Un clic sans tracé ne fait rien
        const int after = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(10, 10));
        QCOMPARE(s->history().count(), after);

        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/degrade.png"));
            w.setTool(Tool::PaintBucket);
            QTest::qWait(50);
            w.grab().save(shots + QStringLiteral("/pot.png"));
        }
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // La vue ne demande à la pyramide que les tuiles visibles, au niveau qui correspond au zoom.
    void viewTiles()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(4000, 3000, true);
        canvas->session()->addLayer(); // comme dans Photoshop, un nouveau document n'a que l'arrière-plan
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        QVERIFY(!canvas->usesGpu()); // hors écran : affichage logiciel

        // Zoom d'ajustement (moins de 25 %) : niveau réduit, peu de tuiles, interpolation
        QVERIFY(canvas->zoom() < 0.25);
        CanvasWidget::Frame f = canvas->frame(canvas->rect());
        QVERIFY(!f.tiles.empty() && f.tiles.size() <= 12);
        QVERIFY(f.smooth);
        QCOMPARE(int(f.tiles.front().key >> 48), 2); // niveau 2 : quatre fois plus petit
        // Les tuiles couvrent exactement le document dans la vue
        QRectF covered;
        for (const CanvasWidget::TileQuad& q : f.tiles) covered |= q.target;
        QVERIFY(std::abs(covered.width() - f.document.width()) < 0.01 && std::abs(covered.height() - f.document.height()) < 0.01);

        // À 100 % : niveau 0, pixels nets, seulement les tuiles de la zone visible
        canvas->zoomActual();
        f = canvas->frame(canvas->rect());
        QVERIFY(!f.smooth);
        QCOMPARE(int(f.tiles.front().key >> 48), 0);
        QVERIFY(f.tiles.size() < 4000 / 256 * (3000 / 256));

        // Une zone qui ne touche pas le document ne demande rien
        QVERIFY(canvas->frame(QRect(-100000, -100000, 10, 10)).tiles.empty());

        // Après un trait, la tuile touchée change de version ; les autres non
        const auto versionAt = [&](QPointF docPos) -> uint64_t {
            const QPointF v = canvas->fromDoc(docPos);
            for (const CanvasWidget::TileQuad& q : canvas->frame(canvas->rect()).tiles)
                if (q.target.contains(v)) return q.version;
            return 0;
        };
        const QPointF near = canvas->toDoc(canvas->rect().center()), far = near + QPointF(300, 0);
        const uint64_t nearBefore = versionAt(near), farBefore = versionAt(far);
        QVERIFY(nearBefore != 0 && farBefore != 0);
        w.tools().brush.size = 10;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->rect().center());
        QVERIFY(versionAt(near) != nearBefore);
        QCOMPARE(versionAt(far), farBefore);

        // L'image affichée est bien celle du document : la capture montre le point peint
        const QColor shown = canvas->grab().toImage().pixelColor(canvas->rect().center());
        QCOMPARE(shown, w.tools().foreground);

        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    void geometry()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer(); // comme dans Photoshop, un nouveau document n'a que l'arrière-plan
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        };
        const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
        // Accepte la boîte de dialogue qui va s'ouvrir, après avoir laissé le test la régler
        const auto accept = [&](std::function<void(QDialog*)> setup = {}) {
            QTimer::singleShot(0, &w, [setup] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                if (setup) setup(dlg);
                dlg->accept();
            });
        };
        const QColor white(255, 255, 255), red(255, 0, 0);
        const auto size = [&] { return s->docRect().size(); };

        // Repère rouge dans le coin haut gauche : un carré de 40 px (Alt + Retour arrière : couleur de premier plan)
        w.tools().foreground = red;
        w.setTool(Tool::RectMarquee);
        drag(at(0, 0), at(40, 40));
        QTest::keyClick(&w, Qt::Key_Backspace, Qt::AltModifier);
        s->deselect();
        QCOMPARE(s->render().pixelColor(5, 5), red);
        QCOMPARE(s->render().pixelColor(45, 45), white);

        // Rotation de l'image : le document change de taille, l'annulation la lui rend, la vue suit
        run("image.imageRotation.90cw");
        QCOMPARE(size(), QSize(300, 400));
        QCOMPARE(s->render().pixelColor(294, 5), red);
        QCOMPARE(s->render().pixelColor(5, 5), white);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Rotation de l'image"));
        QVERIFY(!canvas->grab().isNull());
        s->undo();
        QCOMPARE(size(), QSize(400, 300));
        QCOMPARE(s->render().pixelColor(5, 5), red);
        run("image.imageRotation.180");
        QCOMPARE(s->render().pixelColor(394, 294), red);
        s->undo();
        run("image.imageRotation.flipCanvasHorizontal");
        QCOMPARE(s->render().pixelColor(394, 5), red);
        s->undo();
        // Edition › Transformation : le calque actif seul, autour du centre de son contenu.
        // Le carré reçoit un bloc de 40 × 20 à sa droite : le contenu fait 80 × 40, centre (40, 20).
        drag(at(40, 0), at(80, 20));
        QTest::keyClick(&w, Qt::Key_Backspace, Qt::AltModifier);
        s->deselect();
        run("edit.transform.flipVertical");
        QCOMPARE(size(), QSize(400, 300));
        QCOMPARE(s->render().pixelColor(60, 30), red);
        QCOMPARE(s->render().pixelColor(60, 10), white);
        QCOMPARE(s->render().pixelColor(5, 5), red);
        s->undo();
        run("edit.transform.rotate90Cw"); // 40 × 80 autour du même centre : le calque dépasse en haut du document
        QCOMPARE(size(), QSize(400, 300));
        QCOMPARE(s->render().pixelColor(50, 40), red);
        QCOMPARE(s->render().pixelColor(30, 40), white);
        QCOMPARE(s->render().pixelColor(5, 5), white);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Rotation"));
        s->undo();
        s->undo(); // le bloc
        s->undo(); // sa sélection
        s->deselect();
        QCOMPARE(s->render().pixelColor(60, 10), white);

        // Taille de l'image : largeur à 200, les proportions suivent
        accept([](QDialog* dlg) { dlg->findChildren<QDoubleSpinBox*>().first()->setValue(200); });
        run("image.imageSize");
        QCOMPARE(size(), QSize(200, 150));
        QCOMPARE(s->render().pixelColor(5, 5), red);
        QCOMPARE(s->render().pixelColor(100, 100), white);
        s->undo();
        QCOMPARE(size(), QSize(400, 300));

        // Taille de la zone de travail : 500 × 400 autour du centre ; la marge du calque Arrière-plan prend la
        // couleur choisie (noir), celle des autres calques reste transparente
        accept([](QDialog* dlg) {
            const auto fields = dlg->findChildren<QSpinBox*>();
            fields[0]->setValue(500);
            fields[1]->setValue(400);
            for (QComboBox* c : dlg->findChildren<QComboBox*>())
                if (c->isEnabled() && c->findText(QStringLiteral("Noir")) >= 0) c->setCurrentText(QStringLiteral("Noir"));
        });
        run("image.canvasSize");
        QCOMPARE(size(), QSize(500, 400));
        QCOMPARE(s->render().pixelColor(10, 10), QColor(0, 0, 0));
        QCOMPARE(s->doc().layers()[1].pixelAt(10, 10).a, uint8_t(0));
        QCOMPARE(s->render().pixelColor(55, 55), red);
        s->undo();
        // Plus petite, ancrée en haut à gauche : Photoshop prévient, on confirme
        accept([&w](QDialog* dlg) {
            const auto fields = dlg->findChildren<QSpinBox*>();
            fields[0]->setValue(100);
            fields[1]->setValue(80);
            dlg->findChild<QButtonGroup*>()->button(0)->click();
            QTimer::singleShot(0, &w, [] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->button(QMessageBox::Ok)->click();
            });
        });
        run("image.canvasSize");
        QCOMPARE(size(), QSize(100, 80));
        QCOMPARE(s->render().pixelColor(5, 5), red);
        s->undo();

        // Rogner d'après le pixel inférieur droit (blanc) : il reste le carré rouge
        accept([](QDialog* dlg) { dlg->findChildren<QRadioButton*>().at(2)->setChecked(true); });
        run("image.trim");
        QCOMPARE(size(), QSize(40, 40));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Rogner"));
        s->undo();
        QCOMPARE(size(), QSize(400, 300));

        // Image › Recadrer : grisée sans sélection, puis le document prend le cadre de la sélection
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        QVERIFY(!w.command(QStringLiteral("image.crop"))->isEnabled());
        drag(at(20, 20), at(220, 120));
        QVERIFY(w.command(QStringLiteral("image.crop"))->isEnabled());
        run("image.crop");
        QCOMPARE(size(), QSize(200, 100));
        QVERIFY(s->doc().hasSelection());
        QCOMPARE(s->render().pixelColor(5, 5), red);
        QCOMPARE(s->render().pixelColor(25, 25), white);
        s->undo();
        s->deselect();

        // Outil Recadrage (touche C) : le cadre couvre d'abord tout le document
        QTest::keyClick(&w, Qt::Key_C);
        QCOMPARE(w.tools().tool, Tool::Crop);
        QCOMPARE(canvas->cropRect(), QRect(0, 0, 400, 300));
        drag(at(400, 300), at(200, 150)); // poignée du coin bas droit
        QCOMPARE(canvas->cropRect(), QRect(0, 0, 200, 150));
        drag(at(100, 75), at(150, 95)); // dans le cadre : il se déplace
        QCOMPARE(canvas->cropRect(), QRect(50, 20, 200, 150));
        drag(at(50, 95), at(30, 95)); // poignée du milieu à gauche
        QCOMPARE(canvas->cropRect(), QRect(30, 20, 220, 150));
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Escape); // Échap : le cadre revient au document, rien n'est fait
        QCOMPARE(canvas->cropRect(), QRect(0, 0, 400, 300));
        QCOMPARE(size(), QSize(400, 300));

        // Sans « Supprimer les pixels rognés », ce qui sort du cadre est gardé
        w.tools().cropDelete = false;
        drag(at(0, 0), at(100, 100)); // poignée du coin haut gauche
        QCOMPARE(canvas->cropRect(), QRect(100, 100, 300, 200));
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/recadrage.png"));
        }
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(size(), QSize(300, 200));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Recadrer"));
        QCOMPARE(s->render().pixelColor(5, 5), white);
        QCOMPARE(canvas->cropRect(), QRect(0, 0, 300, 200));
        run("image.revealAll");
        QCOMPARE(size(), QSize(400, 300));
        QCOMPARE(s->render().pixelColor(5, 5), red);
        s->undo();
        s->undo();
        // Avec la case cochée, les pixels sont supprimés : rien à faire réapparaître
        w.tools().cropDelete = true;
        drag(at(0, 0), at(100, 100));
        QTest::mouseDClick(canvas, Qt::LeftButton, {}, at(200, 200)); // double-clic dans le cadre : valider
        QCOMPARE(size(), QSize(300, 200));
        run("image.revealAll");
        QCOMPARE(size(), QSize(300, 200));

        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }


    void freeTransform()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer(); // comme dans Photoshop, un nouveau document n'a que l'arrière-plan
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, to);
        };
        const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const auto pixel = [&](int x, int y) { return s->render().pixelColor(x, y); };
        const QColor white(255, 255, 255), red(255, 0, 0);
        TransformState& t = w.tools().transform;
        QVERIFY(w.command(QStringLiteral("edit.freeTransform"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("edit.transform.distort"))->isEnabled()); // pas encore fait : grisé

        // Bande rouge de 60 × 20 en (100, 100) sur le calque 1, centre (130, 110)
        w.tools().foreground = red;
        w.setTool(Tool::RectMarquee);
        drag(at(100, 100), at(160, 120));
        QTest::keyClick(&w, Qt::Key_Backspace, Qt::AltModifier);
        s->deselect();
        const int base = s->history().index();
        QCOMPARE(pixel(130, 110), red);

        // Ctrl+T : la boîte entoure le contenu du calque, les panneaux Calques et Historique sont bloqués
        QTest::keyClick(&w, Qt::Key_T, Qt::ControlModifier);
        QVERIFY(canvas->isTransforming() && t.active);
        QCOMPARE(t.box, QRectF(100, 100, 60, 20));
        QCOMPARE(QPointF(t.x, t.y), QPointF(130, 110));
        QVERIFY(!w.findChild<LayersPanel*>()->isEnabled());

        // Poignée du coin bas droit tirée de (160, 120) à (220, 140) : proportions conservées (bouton lien)
        drag(at(160, 120), at(220, 140));
        QVERIFY(std::abs(t.scaleX - 2) < 0.05 && std::abs(t.scaleY - 2) < 0.05);
        QVERIFY(std::abs(t.map({100, 100}).x() - 100) < 0.5); // le coin opposé ne bouge pas
        // Les champs de la barre d'options suivent
        QDoubleSpinBox* width = nullptr;
        for (QDoubleSpinBox* f : w.findChild<OptionsBar*>()->findChildren<QDoubleSpinBox*>())
            if (f->isVisible() && f->suffix() == QStringLiteral(" %") && !width) width = f;
        QVERIFY(width && std::abs(width->value() - t.scaleX * 100) < 0.01);
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            t.angle = 20;
            canvas->update();
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/transformation.png"));
            t.angle = 0;
        }
        // Valeur tapée dans la barre : largeur à 50 %, la hauteur suit
        width->setValue(50);
        QVERIFY(std::abs(t.scaleX - 0.5) < 1e-9 && std::abs(t.scaleY - 0.5) < 1e-9);
        // Échap : rien n'a changé
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isTransforming() && !t.active);
        QVERIFY(w.findChild<LayersPanel*>()->isEnabled());
        QCOMPARE(s->history().index(), base);
        QCOMPARE(pixel(130, 110), red);

        // Agrandissement ×2 validé par Entrée : le coin haut gauche reste en (100, 100)
        run("edit.freeTransform");
        drag(at(160, 120), at(220, 140));
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(label(), QStringLiteral("Transformation manuelle"));
        QCOMPARE(pixel(101, 101), red);
        QCOMPARE(pixel(215, 135), red);
        QCOMPARE(pixel(225, 110), white);
        s->undo();
        QCOMPARE(pixel(215, 135), white);

        // Rotation : glisser hors de la boîte tourne autour du point de référence (Maj : pas de 15°)
        run("edit.freeTransform");
        drag(at(200, 110), at(130, 190), Qt::ShiftModifier); // un quart de tour dans le sens horaire
        QCOMPARE(t.angle, 90.0);
        QCOMPARE(QPointF(t.x, t.y), QPointF(130, 110));
        // Glisser dans la boîte la déplace ; double-clic dedans valide
        drag(at(130, 110), at(150, 110));
        QCOMPARE(QPointF(t.x, t.y), QPointF(150, 110));
        QTest::mouseDClick(canvas, Qt::LeftButton, {}, at(150, 110));
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(pixel(150, 85), red);  // la bande est verticale : x de 140 à 160, y de 80 à 140
        QCOMPARE(pixel(150, 135), red);
        QCOMPARE(pixel(115, 110), white);
        s->undo();

        // Avec une sélection : seuls les pixels sélectionnés bougent, la sélection les suit
        w.setTool(Tool::RectMarquee);
        drag(at(100, 100), at(130, 120));
        run("edit.freeTransform");
        QCOMPARE(t.box, QRectF(100, 100, 30, 20));
        for (int i = 0; i < 10; ++i) QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier); // 100 px
        QTest::keyClick(canvas, Qt::Key_Enter);
        QCOMPARE(pixel(110, 110), white);
        QCOMPARE(pixel(140, 110), red); // la partie non sélectionnée est restée
        QCOMPARE(pixel(210, 110), red);
        QCOMPARE(toQRect(s->doc().selection().bounds()), QRect(200, 100, 30, 20));
        // Edition › Transformation › Répéter : encore 100 px
        run("edit.transform.again");
        QCOMPARE(pixel(310, 110), red);
        QCOMPARE(pixel(210, 110), white);
        s->undo();
        s->undo();
        s->undo(); // la sélection
        QCOMPARE(pixel(110, 110), red);

        // Annuler pendant la transformation l'abandonne ; une autre commande la valide d'abord
        run("edit.freeTransform");
        QTest::keyClick(canvas, Qt::Key_Down);
        run("edit.undo");
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(s->history().index(), base);
        run("edit.freeTransform");
        QTest::keyClick(canvas, Qt::Key_Down);
        run("select.all");
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index() - 1)), QStringLiteral("Transformation manuelle"));
        QCOMPARE(pixel(130, 120), red); // descendue d'un pixel
        QCOMPARE(pixel(130, 100), white);
        s->undo();
        s->undo();
        // Changer d'outil valide aussi
        run("edit.freeTransform");
        QTest::keyClick(canvas, Qt::Key_Down);
        w.setTool(Tool::Brush);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(label(), QStringLiteral("Transformation manuelle"));
        s->undo();

        // Homothétie : glisser hors de la boîte ne tourne pas ; Rotation : les poignées tournent
        run("edit.transform.scale");
        drag(at(200, 110), at(130, 190));
        QCOMPARE(t.angle, 0.0);
        canvas->cancelTransform();
        run("edit.transform.rotate");
        drag(at(160, 110), at(130, 140), Qt::ShiftModifier); // poignée du milieu à droite
        QCOMPARE(t.angle, 90.0);
        canvas->cancelTransform();
        // Inclinaison : le milieu du haut glisse vers la droite, le bas reste en place
        run("edit.transform.skew");
        drag(at(130, 100), at(150, 100));
        QVERIFY(std::abs(std::abs(t.skewX) - 45) < 0.5 && std::abs(t.scaleY - 1) < 1e-6);
        QVERIFY(std::abs(t.map({130, 100}).x() - 150) < 0.5);
        QVERIFY(std::abs(t.map({100, 120}).x() - 100) < 0.01);
        canvas->cancelTransform();
        QCOMPARE(s->history().index(), base);

        // Calque vide : Photoshop refuse, avec un message
        run("layer.new.layer");
        QTimer::singleShot(0, &w, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        run("edit.freeTransform");
        QVERIFY(!canvas->isTransforming());
        s->undo();

        // Image › Rotation de l'image › Paramétrée : 90° horaire, la zone de travail s'adapte
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            dlg->findChild<QDoubleSpinBox*>()->setValue(90);
            dlg->accept();
        });
        run("image.rotation.arbitrary");
        QCOMPARE(s->docRect().size(), QSize(300, 400));
        QCOMPARE(pixel(299 - 110, 130), red);
        s->undo();
        // 30° : l'image entière tient dans la nouvelle zone de travail
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            dlg->findChild<QDoubleSpinBox*>()->setValue(30);
            dlg->accept();
        });
        run("image.rotation.arbitrary");
        QVERIFY(s->docRect().width() >= 496 && s->docRect().width() <= 498); // 400 cos 30° + 300 sin 30°
        QCOMPARE(pixel(0, 0), QColor(Qt::white)); // les coins de l'arrière-plan prennent la couleur d'arrière-plan
        QCOMPARE(s->doc().layers()[1].pixelAt(0, 0).a, uint8_t(0)); // ceux des autres calques restent transparents

        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }


    void layerMasks()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer(); // comme dans Photoshop, un nouveau document n'a que l'arrière-plan
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, to);
        };
        const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
        const auto enabled = [&](const char* id) { return w.command(QLatin1String(id))->isEnabled(); };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const auto pixel = [&](int x, int y) { return s->render().pixelColor(x, y); };
        const auto mask = [&]() -> const img::LayerMask* {
            const img::Layer* l = s->doc().activeLayer();
            return l && l->mask ? &*l->mask : nullptr;
        };
        const QColor white(255, 255, 255), red(255, 0, 0);

        // Calque 1 entièrement rouge
        QVERIFY(s->fill({255, 0, 0, 255}, {}, QStringLiteral("Remplir")));
        QVERIFY(enabled("layer.layerMask.revealAll") && enabled("layer.layerMask.hideAll"));
        QVERIFY(!enabled("layer.layerMask.revealSelection") && !enabled("layer.layerMask.delete") && !enabled("layer.layerMask.apply"));

        // Faire apparaître la sélection : le masque prend la sélection, qui disparaît ; il devient la cible
        w.setTool(Tool::RectMarquee);
        drag(at(0, 0), at(100, 100));
        QVERIFY(enabled("layer.layerMask.revealSelection"));
        run("layer.layerMask.revealSelection");
        QVERIFY(mask() && s->editingMask() && !s->doc().hasSelection());
        QCOMPARE(label(), QStringLiteral("Ajouter un masque de fusion"));
        QCOMPARE(pixel(50, 50), red);
        QCOMPARE(pixel(200, 200), white);
        QVERIFY(!enabled("layer.layerMask.revealAll") && enabled("layer.layerMask.delete"));
        QTabWidget* tabs = w.findChild<QTabWidget*>();
        QVERIFY(tabs->tabText(tabs->currentIndex()).contains(QStringLiteral("(Calque 1, Masque de fusion/8)")));

        // Pinceau noir sur le masque : le calque disparaît sous le trait ; la gomme peint l'arrière-plan (blanc)
        w.tools().foreground = Qt::black;
        w.tools().background = Qt::white;
        w.tools().brush.size = 20;
        w.tools().brush.hardness = 1;
        w.tools().eraser.size = 20;
        w.tools().eraser.hardness = 1;
        w.setTool(Tool::Brush);
        drag(at(50, 50), at(51, 50));
        QCOMPARE(pixel(50, 50), white);
        QCOMPARE(pixel(20, 20), red);
        QVERIFY(s->doc().activeLayer()->pixelAt(50, 50).a == 255); // les pixels du calque sont intacts
        w.setTool(Tool::Eraser);
        drag(at(50, 50), at(51, 50));
        QCOMPARE(pixel(50, 50), red);
        // Dégradé sur le masque : du noir à gauche au blanc à droite
        w.setTool(Tool::Gradient);
        drag(at(0, 200), at(400, 200));
        QCOMPARE(label(), QStringLiteral("Dégradé"));
        QVERIFY(pixel(5, 150).green() >= 240);  // presque caché : le blanc du fond (le dégradé est « simulé »)
        QVERIFY(pixel(395, 150).green() <= 15); // presque visible : le rouge
        s->undo();

        // Vignettes du panneau Calques : clic sur celle du calque, puis sur celle du masque
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 2);
        const QRect row = list->visualItemRect(list->item(0));
        const QPoint layerThumb(row.left() + 58, row.center().y()), maskThumb(layerThumb.x() + 56, row.center().y()), link(layerThumb.x() + 28, row.center().y());
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, layerThumb);
        QTRY_VERIFY(!s->editingMask());
        QVERIFY(tabs->tabText(tabs->currentIndex()).contains(QStringLiteral("(Calque 1, RVB/8)")));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, maskThumb);
        QTRY_VERIFY(s->editingMask());
        // Maj + clic : masque désactivé, le calque s'affiche en entier ; le menu propose de le réactiver
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::ShiftModifier, maskThumb);
        QTRY_VERIFY(!mask()->enabled);
        QCOMPARE(pixel(200, 200), red);
        QCOMPARE(w.command(QStringLiteral("layer.layerMask.enabled"))->text(), QStringLiteral("Activer le masque de fusion"));
        run("layer.layerMask.enabled");
        QVERIFY(mask()->enabled);
        QCOMPARE(pixel(200, 200), white);
        // Clic entre les vignettes : masque délié ; l'outil Déplacement bouge alors la cible seule
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, link);
        QTRY_VERIFY(!mask()->linked);
        QCOMPARE(w.command(QStringLiteral("layer.layerMask.linked"))->text(), QStringLiteral("Lier le masque de fusion"));
        w.setTool(Tool::Move);
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
        QCOMPARE(mask()->x, 10);
        QCOMPARE(s->doc().activeLayer()->x, 0);
        QCOMPARE(pixel(105, 50), red);
        s->undo();
        QCOMPARE(mask()->x, 0);
        run("layer.layerMask.linked");
        QVERIFY(mask()->linked);

        // Ctrl + clic sur la vignette du masque : la sélection devient le masque
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::ControlModifier, maskThumb);
        QTRY_VERIFY(s->doc().hasSelection());
        QCOMPARE(toQRect(s->doc().selection().bounds()), QRect(0, 0, 100, 100));
        s->deselect();

        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/masque.png"));
        }

        // Appliquer : le masque disparaît, les pixels cachés sont supprimés ; Supprimer : tout réapparaît
        run("layer.layerMask.apply");
        QVERIFY(!mask() && !s->editingMask());
        QCOMPARE(pixel(200, 200), white);
        QCOMPARE(s->doc().activeLayer()->pixelAt(200, 200).a, uint8_t(0));
        s->undo();
        QVERIFY(mask());
        run("layer.layerMask.delete");
        QVERIFY(!mask());
        QCOMPARE(pixel(200, 200), red);
        QCOMPARE(label(), QStringLiteral("Supprimer le masque de fusion"));
        s->undo();

        // Bouton du bas du panneau : sans sélection, un masque qui laisse tout voir ; Alt : qui cache tout
        run("layer.layerMask.delete");
        QToolButton* addMask = nullptr;
        for (QToolButton* b : w.findChild<LayersPanel*>()->findChildren<QToolButton*>())
            if (b->toolTip() == QStringLiteral("Ajouter un masque de fusion")) addMask = b;
        QVERIFY(addMask && addMask->isEnabled());
        addMask->click();
        QVERIFY(mask() && mask()->outside() == 255);
        QCOMPARE(pixel(200, 200), red);

        // Calque › Masque de fusion › Masquer la sélection, Tout masquer
        run("layer.layerMask.delete");
        run("layer.layerMask.hideAll");
        QCOMPARE(pixel(200, 200), white);
        run("layer.layerMask.delete");
        w.setTool(Tool::RectMarquee);
        drag(at(0, 0), at(100, 100));
        run("layer.layerMask.hideSelection");
        QCOMPARE(pixel(50, 50), white);
        QCOMPARE(pixel(200, 200), red);

        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }


    void layerLocks()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer(); // comme dans Photoshop, un nouveau document n'a que l'arrière-plan
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        };
        const auto pixel = [&](int x, int y) { return s->render().pixelColor(x, y); };
        const auto layer = [&] { return s->doc().activeLayer(); };
        const auto button = [&](const QString& tip) {
            for (QToolButton* b : w.findChild<LayersPanel*>()->findChildren<QToolButton*>())
                if (b->toolTip() == tip) return b;
            return static_cast<QToolButton*>(nullptr);
        };
        const QColor white(255, 255, 255), red(255, 0, 0), blue(0, 0, 255);

        // Carré rouge de 40 px en (100, 100) sur le calque 1, transparent ailleurs
        w.tools().foreground = red;
        w.setTool(Tool::RectMarquee);
        drag(at(100, 100), at(140, 140));
        QTest::keyClick(&w, Qt::Key_Backspace, Qt::AltModifier);
        s->deselect();

        // Pixels transparents verrouillés : le pinceau ne colore que le carré
        QToolButton* transparency = button(QStringLiteral("Verrouiller les pixels transparents"));
        QTRY_VERIFY(transparency && transparency->isEnabled() && !button(QStringLiteral("Empêcher l'imbrication automatique dans les plans de travail"))->isEnabled());
        transparency->click();
        QCOMPARE(layer()->locks, uint8_t(img::LockTransparency));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Verrouillage du calque"));
        w.tools().foreground = blue;
        w.tools().brush.size = 300;
        w.tools().brush.hardness = 1;
        w.setTool(Tool::Brush);
        drag(at(120, 120), at(121, 120));
        QCOMPARE(pixel(120, 120), blue);
        QCOMPARE(pixel(200, 200), white);
        QCOMPARE(layer()->pixelAt(200, 200).a, uint8_t(0));
        s->undo();
        transparency->click();
        QCOMPARE(layer()->locks, uint8_t(0));

        // Pixels de l'image verrouillés : pas de peinture, Remplir est refusé avec un message
        button(QStringLiteral("Verrouiller les pixels de l'image"))->click();
        const int before = s->history().index();
        drag(at(120, 120), at(121, 120));
        QCOMPARE(pixel(120, 120), red);
        QTimer::singleShot(0, &w, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        w.command(QStringLiteral("edit.fill"))->trigger();
        QCOMPARE(s->history().index(), before);
        // Le masque reste modifiable
        w.command(QStringLiteral("layer.layerMask.revealAll"))->trigger();
        QVERIFY(s->editingMask() && !s->targetLocked());
        s->undo();
        button(QStringLiteral("Verrouiller les pixels de l'image"))->click();

        // Position verrouillée : l'outil Déplacement et les flèches ne bougent rien
        button(QStringLiteral("Verrouiller la position"))->click();
        w.setTool(Tool::Move);
        drag(at(120, 120), at(220, 120));
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Right);
        QCOMPARE(layer()->x, 0);
        QCOMPARE(pixel(120, 120), red);
        button(QStringLiteral("Verrouiller la position"))->click();

        // Tout verrouiller : les autres verrous sont cochés et grisés, le mode et l'opacité aussi
        button(QStringLiteral("Tout verrouiller"))->click();
        QVERIFY(layer()->pixelsLocked() && layer()->positionLocked() && layer()->transparencyLocked());
        QTRY_VERIFY(!button(QStringLiteral("Verrouiller la position"))->isEnabled());
        QVERIFY(button(QStringLiteral("Verrouiller la position"))->isChecked());
        QComboBox* blend = nullptr;
        for (QComboBox* c : w.findChild<LayersPanel*>()->findChildren<QComboBox*>())
            if (c->toolTip() == QStringLiteral("Définir le mode de fusion du calque")) blend = c;
        QVERIFY(blend && !blend->isEnabled());
        s->setLayerOpacity(s->doc().active(), 50);
        QCOMPARE(layer()->opacity, uint8_t(255));

        // Calque › Verrouiller les calques (Ctrl+/) : tout décocher
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            for (QCheckBox* c : dlg->findChildren<QCheckBox*>()) c->setChecked(false);
            dlg->accept();
        });
        w.command(QStringLiteral("layer.lockLayers"))->trigger();
        QCOMPARE(layer()->locks, uint8_t(0));
        QTRY_VERIFY(button(QStringLiteral("Verrouiller la position"))->isEnabled());

        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }


    void layerGroups()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        canvas->session()->addLayer(); // comme dans Photoshop, un nouveau document n'a que l'arrière-plan
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QVERIFY(list);
        const auto names = [&] {
            QStringList out;
            for (const img::Layer& l : d.layers()) out << QString(l.depth, QLatin1Char('-')) + QString::fromStdString(l.name) + (l.group ? QStringLiteral("/") : QString());
            return out.join(QLatin1Char(' '));
        };
        const auto rowOf = [&](const QString& name) {
            for (int r = 0; r < list->count(); ++r)
                if (list->item(r)->text() == name) return r;
            return -1;
        };
        // Clic dans la ligne d'un calque, à droite (sur le nom), avec des touches
        const auto clickRow = [&](const QString& name, Qt::KeyboardModifiers mods = {}, int x = -1) {
            QApplication::processEvents(); // la liste est reconstruite après coup
            QTRY_VERIFY(rowOf(name) >= 0);
            const QRect r = list->visualItemRect(list->item(rowOf(name)));
            QTest::mouseClick(list->viewport(), Qt::LeftButton, mods, {x < 0 ? r.right() - 40 : r.left() + x, r.center().y()});
            QApplication::processEvents();
            QApplication::processEvents();
        };
        const auto pixel = [&](int x, int y) { return s->render().pixelColor(x, y); };
        const auto answer = [&](const QString& button) {
            QTimer::singleShot(0, &w, [button] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                for (QAbstractButton* b : box->buttons())
                    if (b->text() == button) b->click();
            });
        };

        // Deux calques : rouge partout, bleu à droite, au-dessus de l'arrière-plan blanc (« Calque 1 » existe déjà)
        s->fill(img::Rgba8{255, 0, 0, 255}, {}, QStringLiteral("rouge"));
        s->renameLayer(d.active(), QStringLiteral("rouge"));
        s->addLayer();
        s->renameLayer(d.active(), QStringLiteral("bleu"));
        s->combineSelection(img::Mask::rect(200, 100, {100, 0, 100, 100}), img::Mask::Op::Replace, QStringLiteral("sel"));
        s->fill(img::Rgba8{0, 0, 255, 255}, {}, QStringLiteral("bleu"));
        s->deselect();
        QCOMPARE(names(), QStringLiteral("Arrière-plan rouge bleu"));

        // Ctrl + clic sur « rouge » : les deux calques sont sélectionnés, puis Ctrl+G les associe
        clickRow(QStringLiteral("rouge"), Qt::ControlModifier);
        QCOMPARE(d.selectedLayers(), (std::vector<int>{1, 2}));
        QCOMPARE(QString::fromStdString(d.activeLayer()->name), QStringLiteral("rouge"));
        w.command(QStringLiteral("layer.groupLayers"))->trigger();
        QCOMPARE(names(), QStringLiteral("Arrière-plan -rouge -bleu Groupe 1/"));
        QVERIFY(d.activeLayer()->group && d.activeLayer()->blend == img::BlendMode::PassThrough);
        QCOMPARE(w.command(QStringLiteral("layer.groupLayers"))->shortcut(), QKeySequence(QStringLiteral("Ctrl+G")));
        QCOMPARE(pixel(50, 50), QColor(255, 0, 0));
        // Le panneau montre le groupe, avec son contenu en retrait, et le mode Passe-transmission
        QTRY_COMPARE(list->count(), 4);
        QCOMPARE(list->item(0)->text(), QStringLiteral("Groupe 1"));
        QComboBox* blend = nullptr;
        for (QComboBox* c : w.findChild<LayersPanel*>()->findChildren<QComboBox*>())
            if (c->toolTip() == QStringLiteral("Définir le mode de fusion du calque")) blend = c;
        QTRY_COMPARE(blend->currentText(), QStringLiteral("Passe-transmission"));

        // Fermer le groupe par son triangle : ses calques disparaissent de la liste
        clickRow(QStringLiteral("Groupe 1"), {}, 30 + 6 + 4);
        QTRY_COMPARE(list->count(), 2);
        QVERIFY(!d.activeLayer()->expanded);
        clickRow(QStringLiteral("Groupe 1"), {}, 30 + 6 + 4);
        QTRY_COMPARE(list->count(), 4);

        // Masquer le groupe masque son contenu ; on ne peut pas y peindre
        s->setLayerVisible(d.active(), false);
        QCOMPARE(pixel(50, 50), QColor(255, 255, 255));
        s->setLayerVisible(d.active(), true);
        QTimer::singleShot(0, &w, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        const int before = s->history().index();
        w.command(QStringLiteral("edit.fill"))->trigger();
        QCOMPARE(s->history().index(), before);
        QVERIFY(!w.command(QStringLiteral("edit.freeTransform"))->isEnabled());

        // L'outil Déplacement bouge tout le groupe
        w.setTool(Tool::Move);
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
        QCOMPARE(d.layer(1).x, 10);
        QCOMPARE(d.layer(2).x, 10);
        QCOMPARE(pixel(5, 50), QColor(255, 255, 255));
        s->undo();

        // Mode Produit : le groupe est fusionné à part, comme un calque
        s->setLayerBlend(d.active(), img::BlendMode::Multiply);
        QCOMPARE(pixel(50, 50), QColor(255, 0, 0));
        s->undo();

        // « bleu » descend d'un cran dans le groupe, puis en sort par le bas
        clickRow(QStringLiteral("bleu"));
        QCOMPARE(QString::fromStdString(d.activeLayer()->name), QStringLiteral("bleu"));
        w.command(QStringLiteral("layer.arrange.sendBackward"))->trigger();
        QCOMPARE(names(), QStringLiteral("Arrière-plan -bleu -rouge Groupe 1/"));
        w.command(QStringLiteral("layer.arrange.sendBackward"))->trigger();
        QCOMPARE(names(), QStringLiteral("Arrière-plan bleu -rouge Groupe 1/"));
        // Glisser dans la liste : « bleu » posé juste sous la ligne du groupe entre en haut du groupe
        QTRY_COMPARE(list->item(2)->text(), QStringLiteral("bleu")); // la liste a suivi la pile
        QVERIFY(list->model()->moveRow({}, rowOf(QStringLiteral("bleu")), {}, rowOf(QStringLiteral("Groupe 1")) + 1));
        QTRY_COMPARE(names(), QStringLiteral("Arrière-plan -rouge -bleu Groupe 1/"));

        // Dissocier un calque d'un groupe le fait sortir ; dissocier le groupe le dissout
        w.command(QStringLiteral("layer.ungroupLayers"))->trigger();
        QCOMPARE(names(), QStringLiteral("Arrière-plan -rouge Groupe 1/ bleu"));
        s->undo();
        clickRow(QStringLiteral("Groupe 1"));
        w.command(QStringLiteral("layer.ungroupLayers"))->trigger();
        QCOMPARE(names(), QStringLiteral("Arrière-plan rouge bleu"));
        s->undo();

        // Nouveau groupe par le menu (boîte de dialogue) : en haut du groupe actif ouvert
        clickRow(QStringLiteral("Groupe 1"));
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            dlg->findChild<QLineEdit*>()->setText(QStringLiteral("Intérieur"));
            dlg->accept();
        });
        w.command(QStringLiteral("layer.new.group"))->trigger();
        QCOMPARE(names(), QStringLiteral("Arrière-plan -rouge -bleu -Intérieur/ Groupe 1/"));
        s->undo();

        // Fusionner le groupe : un seul calque, même image
        clickRow(QStringLiteral("Groupe 1"));
        QCOMPARE(w.command(QStringLiteral("layer.mergeLayers"))->text(), QStringLiteral("Fusionner le groupe"));
        const QImage image = s->render();
        w.command(QStringLiteral("layer.mergeLayers"))->trigger();
        QCOMPARE(names(), QStringLiteral("Arrière-plan Groupe 1"));
        QCOMPARE(s->render(), image);
        s->undo();

        // Supprimer le groupe seul : son contenu reste ; le groupe et son contenu : tout part
        clickRow(QStringLiteral("Groupe 1"));
        answer(QStringLiteral("Groupe seulement"));
        w.command(QStringLiteral("layer.delete"))->trigger();
        QCOMPARE(names(), QStringLiteral("Arrière-plan rouge bleu"));
        s->undo();
        clickRow(QStringLiteral("Groupe 1"));
        answer(QStringLiteral("Groupe et contenu"));
        w.command(QStringLiteral("layer.delete"))->trigger();
        QCOMPARE(names(), QStringLiteral("Arrière-plan"));
        s->undo();

        // Maj + clic : plage de calques, puis Fusionner les calques
        clickRow(QStringLiteral("rouge"));
        clickRow(QStringLiteral("bleu"), Qt::ShiftModifier);
        QCOMPARE(d.selectedLayers(), (std::vector<int>{1, 2}));
        QCOMPARE(w.command(QStringLiteral("layer.mergeLayers"))->text(), QStringLiteral("Fusionner les calques"));
        w.command(QStringLiteral("layer.mergeLayers"))->trigger();
        QCOMPARE(names(), QStringLiteral("Arrière-plan -bleu Groupe 1/"));
        QCOMPARE(s->render(), image);
        s->undo();
        // Capture : groupe ouvert, calques en retrait, deux calques sélectionnés, cadenas
        clickRow(QStringLiteral("rouge"));
        clickRow(QStringLiteral("bleu"), Qt::ControlModifier);
        s->setLayerLocks(1, img::LockPosition);
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
            QApplication::processEvents();
            w.grab().save(shots + QStringLiteral("/groupes.png"));
        }
        s->undo();
        clickRow(QStringLiteral("rouge"));
        clickRow(QStringLiteral("bleu"), Qt::ShiftModifier);
        w.command(QStringLiteral("layer.mergeLayers"))->trigger();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Fusionner les calques"));

        // Le fichier natif garde les groupes
        s->undo();
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("groupes.imagine"));
        QString error;
        QVERIFY2(s->writeNative(path, error), qPrintable(error));
        QVERIFY(w.openFile(path));
        Session* back = w.currentSession();
        QVERIFY(back != s);
        QCOMPARE(back->doc().layerCount(), 4);
        QVERIFY(back->doc().isGroup(3) && back->doc().depth(1) == 1);
        QCOMPARE(back->render(), image);

        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }


    void recentPreferencesShortcuts()
    {
        QSettings().clear();
        QTemporaryDir dir;
        const auto makeImage = [&](const QString& name) {
            QImage im(20, 10, QImage::Format_RGBA8888);
            im.fill(Qt::red);
            const QString path = dir.filePath(name);
            im.save(path);
            return path;
        };
        const QString a = makeImage(QStringLiteral("a.png")), b = makeImage(QStringLiteral("b.png"));
        {
            MainWindow w;
            w.resize(1200, 800);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));

            // Fichiers récents : le dernier ouvert en tête, dans le sous-menu du menu Fichier
            QAction* clear = w.command(QStringLiteral("file.openRecent.clear"));
            QVERIFY(clear && !clear->isEnabled());
            QVERIFY(w.openFile(a));
            QVERIFY(w.openFile(b));
            QVERIFY(w.openFile(a));
            QMenu* recent = nullptr;
            for (QObject* o : clear->associatedObjects())
                if (auto* m = qobject_cast<QMenu*>(o)) recent = m;
            QVERIFY(recent);
            QCOMPARE(recent->title(), QStringLiteral("Ouvrir les fichiers récents"));
            QMetaObject::invokeMethod(recent, "aboutToShow");
            QStringList shown;
            for (QAction* act : recent->actions())
                if (!act->isSeparator() && act != clear) shown << act->text();
            QCOMPARE(shown, (QStringList{QStringLiteral("a.png"), QStringLiteral("b.png")}));
            QVERIFY(clear->isEnabled());
            // Ouvrir depuis la liste
            const int tabs = w.findChildren<CanvasWidget*>().size();
            recent->actions().at(1)->trigger(); // b.png
            QCOMPARE(w.findChildren<CanvasWidget*>().size(), tabs + 1);
            QCOMPARE(QFileInfo(w.currentSession()->path()).fileName(), QStringLiteral("b.png"));

            // Préférences : un seul fichier récent, 5 états d'historique, zoom à la molette
            QTimer::singleShot(0, &w, [] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                auto* list = dlg->findChild<QListWidget*>();
                QCOMPARE(list->currentItem()->text(), QStringLiteral("Performances"));
                QCOMPARE(list->count(), 17);
                for (QSpinBox* sp : dlg->findChildren<QSpinBox*>()) {
                    if (sp->value() == 20) sp->setValue(1);  // fichiers récents
                    if (sp->value() == 50) sp->setValue(5);  // états d'historique
                }
                for (QCheckBox* c : dlg->findChildren<QCheckBox*>())
                    if (c->text() == QStringLiteral("Zoom avec la molette de défilement")) c->setChecked(true);
                if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty())
                    dlg->grab().save(shots + QStringLiteral("/preferences.png"));
                dlg->accept();
            });
            w.command(QStringLiteral("edit.preferences.performance"))->trigger();
            QVERIFY(w.tools().wheelZooms);
            Session* s = w.currentSession();
            for (int k = 0; k < 10; ++k) s->addLayer();
            QCOMPARE(s->history().count(), 5);
            QMetaObject::invokeMethod(recent, "aboutToShow");
            int files = 0;
            for (QAction* act : recent->actions()) files += !act->isSeparator() && act != clear;
            QCOMPARE(files, 1);
            // La molette zoome
            CanvasWidget* canvas = w.currentCanvas();
            const double zoom = canvas->zoom();
            QWheelEvent wheel(QPointF(100, 100), canvas->mapToGlobal(QPointF(100, 100)), {}, {0, 120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(canvas, &wheel);
            QVERIFY(canvas->zoom() > zoom);

            // Raccourcis clavier : Ctrl+K passe de Préférences › Général à Fusionner les calques ; Général perd
            // son raccourci, avec un avertissement
            QTimer::singleShot(0, &w, [] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                auto* tree = dlg->findChild<QTreeWidget*>();
                QTreeWidgetItem* merge = nullptr;
                for (QTreeWidgetItem* it : tree->findItems(QStringLiteral("Fusionner les calques"), Qt::MatchExactly | Qt::MatchRecursive)) merge = it;
                QVERIFY(merge);
                merge->setText(1, QKeySequence(QStringLiteral("Ctrl+K")).toString(QKeySequence::NativeText));
                QVERIFY(dlg->findChildren<QLabel*>().size() > 0);
                bool warned = false;
                for (QLabel* l : dlg->findChildren<QLabel*>()) warned = warned || l->text().contains(QStringLiteral("Général"));
                QVERIFY(warned);
                tree->scrollToItem(merge);
                tree->setCurrentItem(merge);
                if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty())
                    dlg->grab().save(shots + QStringLiteral("/raccourcis.png"));
                dlg->accept();
            });
            w.command(QStringLiteral("edit.keyboardShortcuts"))->trigger();
            QCOMPARE(w.command(QStringLiteral("layer.mergeLayers"))->shortcut(), QKeySequence(QStringLiteral("Ctrl+K")));
            QVERIFY(w.command(QStringLiteral("edit.preferences.general"))->shortcut().isEmpty());
            // La commande « Raccourcis clavier… » des menus Edition et Fenêtre est une seule action
            QCOMPARE(w.command(QStringLiteral("edit.keyboardShortcuts"))->associatedObjects().size() >= 2, true);
            for (CanvasWidget* c : w.findChildren<CanvasWidget*>()) c->session()->markSaved(QStringLiteral("/tmp/essai.png"));
            w.close();
        }
        // Une nouvelle fenêtre relit les raccourcis et les préférences
        {
            MainWindow w;
            QCOMPARE(w.command(QStringLiteral("layer.mergeLayers"))->shortcut(), QKeySequence(QStringLiteral("Ctrl+K")));
            QVERIFY(w.command(QStringLiteral("edit.preferences.general"))->shortcut().isEmpty());
            QVERIFY(w.tools().wheelZooms);
            QCOMPARE(img::History::defaultLimit, 5);
        }
        QSettings().clear();
        img::History::defaultLimit = 50;
    }


    void backgroundLayer()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto pixel = [&](int x, int y) { return s->render().pixelColor(x, y); };
        const auto button = [&](const QString& tip) {
            for (QToolButton* b : w.findChild<LayersPanel*>()->findChildren<QToolButton*>())
                if (b->toolTip() == tip) return b;
            return static_cast<QToolButton*>(nullptr);
        };
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();

        // Un nouveau document blanc n'a que l'arrière-plan, verrouillé
        QCOMPARE(d.layerCount(), 1);
        QVERIFY(d.hasBackground() && d.layer(0).name == "Arrière-plan");
        QTRY_VERIFY(!button(QStringLiteral("Verrouiller la position"))->isEnabled());
        QVERIFY(button(QStringLiteral("Verrouiller la position"))->isChecked());
        QVERIFY(button(QStringLiteral("Ajouter un masque de fusion"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("layer.layerMask.revealAll"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("layer.new.layerFromBackground"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("layer.new.backgroundFromLayer"))->isEnabled());
        // Opacité ou mode de fusion : comme dans PhotoCraft, il devient d'abord « Calque 0 »
        s->setLayerOpacity(0, 50);
        s->commitLayerOpacity();
        QVERIFY(!d.hasBackground() && d.layer(0).name == "Calque 0" && d.layer(0).opacity == 127);
        s->undo();
        QVERIFY(d.hasBackground() && d.layer(0).opacity == 255);
        s->setLayerBlend(0, img::BlendMode::Multiply);
        QVERIFY(!d.hasBackground() && d.layer(0).blend == img::BlendMode::Multiply);
        s->undo();
        QVERIFY(d.hasBackground());

        // La gomme et Effacer posent la couleur d'arrière-plan ; rien ne devient transparent
        w.tools().background = QColor(0, 255, 0);
        w.tools().eraser.size = 20;
        w.tools().eraser.hardness = 1;
        w.setTool(Tool::Eraser);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 50));
        QCOMPARE(pixel(50, 50), QColor(0, 255, 0));
        s->combineSelection(img::Mask::rect(200, 100, {150, 0, 50, 100}), img::Mask::Op::Replace, QStringLiteral("sel"));
        w.command(QStringLiteral("edit.clear"))->trigger();
        QCOMPARE(pixel(170, 50), QColor(0, 255, 0));
        s->deselect();

        // L'outil Déplacement ne le bouge pas ; un nouveau calque ne peut pas passer dessous
        w.setTool(Tool::Move);
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Right);
        QCOMPARE(d.layer(0).x, 0);
        s->addLayer();
        QCOMPARE(d.active(), 1);
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
            QTest::qWait(50);
            w.grab().save(shots + QStringLiteral("/arriere-plan.png"));
        }
        w.command(QStringLiteral("layer.arrange.sendToBack"))->trigger();
        w.command(QStringLiteral("layer.arrange.sendBackward"))->trigger();
        QCOMPARE(d.active(), 1);
        QVERIFY(d.layer(0).background);
        // Sa copie est un calque ordinaire
        s->setActiveLayer(0);
        s->duplicateLayer();
        QVERIFY(!d.layer(1).background && d.layer(0).background);
        s->undo();

        // Comme dans Photoshop et PhotoCraft : un masque ou une transformation le change d'abord en « Calque 0 »
        s->setActiveLayer(0);
        button(QStringLiteral("Ajouter un masque de fusion"))->click();
        QVERIFY(!d.hasBackground() && d.layer(0).mask && d.layer(0).name == "Calque 0");
        s->undo();
        QVERIFY(d.hasBackground() && !d.layer(0).mask);
        // Transformation annulée : il reste l'arrière-plan ; validée : il devient un calque
        s->combineSelection(img::Mask::rect(200, 100, {20, 20, 40, 40}), img::Mask::Op::Replace, QStringLiteral("sel"));
        s->setActiveLayer(0); // l'annulation a remis le calque actif enregistré
        QTimer::singleShot(0, &w, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(canvas->isTransforming());
        canvas->cancelTransform();
        QVERIFY(d.hasBackground());
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(canvas->isTransforming());
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
        canvas->commitTransform();
        QVERIFY(!d.hasBackground() && d.layer(0).name == "Calque 0");
        QCOMPARE(d.layer(0).pixelAt(25, 30).a, uint8_t(0)); // le trou laissé est transparent, comme dans PhotoCraft
        s->undo();
        s->deselect();
        QVERIFY(d.hasBackground());
        // Rotation du calque
        s->setActiveLayer(0);
        w.command(QStringLiteral("edit.transform.rotate180"))->trigger();
        QVERIFY(!d.hasBackground());
        s->undo();
        QVERIFY(d.hasBackground());
        s->setActiveLayer(1);

        // Clic sur le cadenas de sa ligne : il devient « Calque 0 »
        QApplication::processEvents();
        QTRY_COMPARE(list->count(), 2);
        const QRect row = list->visualItemRect(list->item(1));
        QCOMPARE(list->item(1)->text(), QStringLiteral("Arrière-plan"));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, {row.right() - 10, row.center().y()});
        QTRY_VERIFY(!d.hasBackground());
        QCOMPARE(d.layer(0).name, std::string("Calque 0"));
        QVERIFY(!d.layer(0).positionLocked());
        s->undo();
        QVERIFY(d.hasBackground());

        // Calque › Nouveau › Calque d'après l'arrière-plan… (boîte « Nouveau calque »)
        s->setActiveLayer(0);
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Nouveau calque"));
            dlg->findChild<QLineEdit*>()->setText(QStringLiteral("Fond"));
            dlg->accept();
        });
        w.command(QStringLiteral("layer.new.layerFromBackground"))->trigger();
        QVERIFY(!d.hasBackground() && d.layer(0).name == "Fond");
        // Arrière-plan d'après un calque : le calque du dessus descend, sa transparence prend la couleur d'arrière-plan
        s->setActiveLayer(1);
        w.command(QStringLiteral("layer.new.backgroundFromLayer"))->trigger();
        QVERIFY(d.hasBackground() && d.layer(0).name == "Arrière-plan" && d.layer(1).name == "Fond");
        QCOMPARE(d.layer(0).pixelAt(10, 10), (img::Rgba8{0, 255, 0, 255}));
        s->undo();
        s->undo();

        // Aplatir l'image donne un arrière-plan
        s->addLayer();
        w.command(QStringLiteral("layer.flattenImage"))->trigger();
        QVERIFY(d.layerCount() == 1 && d.hasBackground());

        // Une image opaque s'ouvre en arrière-plan, une image transparente en « Calque 0 »
        QTemporaryDir dir;
        QImage opaque(20, 10, QImage::Format_RGB32);
        opaque.fill(Qt::red);
        QImage clear(20, 10, QImage::Format_ARGB32);
        clear.fill(Qt::transparent);
        QVERIFY(opaque.save(dir.filePath(QStringLiteral("o.png"))) && clear.save(dir.filePath(QStringLiteral("t.png"))));
        QVERIFY(w.openFile(dir.filePath(QStringLiteral("o.png"))));
        QVERIFY(w.currentSession()->doc().hasBackground());
        QVERIFY(w.openFile(dir.filePath(QStringLiteral("t.png"))));
        QVERIFY(!w.currentSession()->doc().hasBackground());
        QCOMPARE(w.currentSession()->doc().layer(0).name, std::string("Calque 0"));
        w.currentSession()->addLayer();
        QCOMPARE(w.currentSession()->doc().layer(1).name, std::string("Calque 1"));

        // Un document transparent n'a que « Calque 1 »
        CanvasWidget* empty = w.newDocument(50, 50, false);
        QCOMPARE(empty->session()->doc().layerCount(), 1);
        QCOMPARE(empty->session()->doc().layer(0).name, std::string("Calque 1"));
        for (CanvasWidget* c : w.findChildren<CanvasWidget*>()) c->session()->markSaved(QStringLiteral("/tmp/essai.png"));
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

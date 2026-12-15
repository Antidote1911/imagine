// Essai de bout en bout de l'interface (hors écran) : document, trait de pinceau à la souris, calques,
// annulation, sélections, déplacement d'un calque, format .imagine, presse-papiers, remplissages.
#include "wasmbuilder.h"
#include "theme.h"
#include "core/plugin.h"
#include "ffbuilder.h"
#include <QStatusBar>
#include <QTemporaryDir>
#include "blendcombo.h"
#include "layercompspanel.h"
#include "textstylespanel.h"
#include "actionspanel.h"
#include "batchdialog.h"
#include "typetaskbar.h"
#include "core/smartobject.h"
#include "exportdialog.h"
#include "lensbatch.h"
#include "lensdialog.h"
#include <numbers>
#include "printdialog.h"
#include "fileinfodialog.h"
#include "findreplace.h"
#include "searchdialog.h"
#include "historypanel.h"
#include "imageprocessor.h"
#include "core/artboard.h"
#include "core/frame.h"
#include "core/shapes.h"
#include "core/gif.h"
#include "newdocdialog.h"
#include "canvaswidget.h"
#include "layerspanel.h"
#include "updater.h"
#include "mainwindow.h"
#include "filterdialogs.h"
#include "pluginpreview.h"
#include "brushsettingspanel.h"
#include "brushespanel.h"
#include "clonesourcepanel.h"
#include "toolsettings.h"
#include "toolpresets.h"
#include "modifierkeyspanel.h"
#include "channelspanel.h"
#include "stylepicker.h"
#include "notespanel.h"
#include "pathspanel.h"
#include "shapepicker.h"
#include <QPlainTextEdit>
#include "infopanel.h"
#include "layerstyledialog.h"
#include "navigatorpanel.h"
#include "histogrampanel.h"
#include "gradientpicker.h"
#include "patternpicker.h"
#include "core/guides.h"
#include "core/fileformat.h"
#include "core/history.h"
#include <QTabBar>
#include <QSplitter>
#include <QToolButton>
#include <DockAreaWidget.h>
#include <DockManager.h>
#include <DockContainerWidget.h>
#include <DockWidgetTab.h>
#include <FloatingDockContainer.h>
#include <AutoHideTab.h>
#include <DockWidget.h>
#include "titlebar.h"
#include "panelicons.h"
#include "preferences.h"
#include "optionsbar.h"

#include <QIcon>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDialog>

#include <functional>
#include <QAbstractButton>
#include <QShortcut>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QRadioButton>
#include <QMessageBox>
#include <QDoubleSpinBox>
#include <QButtonGroup>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QSettings>
#include <QStandardPaths>
#include <QScopeGuard>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QBuffer>
#include <QTest>
#include "colorpicker.h"
#include "colormenu.h"
#include "documentarea.h"
#include "characterpanel.h"
#include "paragraphpanel.h"
#include "glyphspanel.h"
#include "measurementlogpanel.h"
#include "propertiespanel.h"
#include "adjustdialogs.h"
#include "adjusticon.h"
#include "gradienteditor.h"
#include "imagepick.h"
#include "textrender.h"
#include "toolbardialog.h"
#include <QTreeWidget>
#include "contactsheet.h"
#include "i18n.h"
#include "core/translate.h"
#include <QInputDialog>
#include "colorpanel.h"
#include <QContextMenuEvent>
#include <QScrollBar>
#include <QStyle>
#include <QWheelEvent>
#include <QImageReader>
#include <QTimer>
#include <QTranslator>
#include <QKeySequence>
#include <QLabel>
#include <QWheelEvent>
#include <QWidgetAction>
#include <QFileInfo>
#include <QTreeWidget>
#include <QFile>
#include <QDir>
#include <QInputMethodEvent>
#include <QLineEdit>
#include <QComboBox>
#include <QCheckBox>
#include <QTableWidget>
#include <QToolButton>
#include <QFontComboBox>
#include <QAbstractItemView>
#include <QPainter>
#include <QFontDatabase>
#include <QToolTip>
#include <QTabWidget>

class UiTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true); // réglages à part de ceux de l'utilisateur
        MainWindow::keepToolSettings = false;     // chaque fenêtre part des réglages de Photoshop
        QSettings().clear();
    }

    void appIcon()
    {
        // Icône de l'application (papillon) : toutes ses tailles dans les ressources, coins transparents
        for (int size : {16, 32, 48, 64, 128, 256, 512}) {
            const QImage img(QStringLiteral(":/app/imagine-%1.png").arg(size));
            QCOMPARE(img.size(), QSize(size, size));
            QCOMPARE(img.pixelColor(0, 0).alpha(), 0);
            QVERIFY(img.pixelColor(size / 2, size / 2).alpha() > 0);
        }
        // La boîte « A propos d'Imagine » montre l'icône
        MainWindow w;
        bool shown = false;
        QTimer::singleShot(0, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            const auto close = qScopeGuard([box] { if (box->isVisible()) box->reject(); });
            QCOMPARE(box->objectName(), QStringLiteral("aboutBox"));
            QCOMPARE(box->iconPixmap().size(), QSize(96, 96));
            QVERIFY(box->text().contains(QStringLiteral("Accélération vidéo")) && box->text().contains(QStringLiteral("Antidote1911")));
            QVERIFY(box->text().contains(QStringLiteral("https://github.com/Antidote1911/imagine")) &&
                    box->text().contains(QStringLiteral("https://github.com/storytold/photocraft")));
            auto* label = box->findChild<QLabel*>(QStringLiteral("qt_msgbox_label"));
            QVERIFY(label && label->openExternalLinks());
            // Le papillon bat des ailes : l'image change
            auto* wings = box->findChild<QTimer*>(QStringLiteral("aboutWings"));
            QVERIFY(wings && wings->isActive());
            const QImage first = box->iconPixmap().toImage();
            QTest::qWait(150);
            QVERIFY(box->iconPixmap().toImage() != first);
            QCOMPARE(box->iconPixmap().size(), QSize(96, 96));
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) box->grab().save(dir + QStringLiteral("/a-propos.png"));
            shown = true;
        });
        for (QAction* menu : w.menuBar()->actions())
            if (menu->menu() && menu->menu()->title() == QStringLiteral("Aide"))
                for (QAction* a : menu->menu()->actions())
                    if (a->text().startsWith(QStringLiteral("A propos"))) a->trigger();
        QVERIFY(shown);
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

        // Menus de Photoshop : les dix menus (avec Modules externes) et Aide ; une commande faite est active, une autre grisée
        QCOMPARE(w.menuBar()->actions().size(), 11);
        QCOMPARE(w.menuBar()->actions().first()->text(), QStringLiteral("Fichier"));
        QVERIFY(w.command(QStringLiteral("file.new"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("layer.flattenImage"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("image.trap")) && !w.command(QStringLiteral("image.trap"))->isEnabled());

        // Le panneau Calques montre les deux calques, celui du haut en premier
        auto* layerList = w.findChild<QListWidget*>();
        QVERIFY(layerList);
        QTRY_COMPARE(layerList->count(), 2);
        QCOMPARE(layerList->item(0)->text(), QStringLiteral("Calque 1"));

        w.tools().brush.size = 30;
        w.tools().brush.hardness = 1;
        w.tools().brush.smoothing.amount = 0; // trait exact : les événements du test arrivent sans délai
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

        // Outil Zoom : un clic passe au palier suivant, Alt + clic au précédent
        w.setTool(Tool::Zoom);
        canvas->zoomActual();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->rect().center());
        QCOMPARE(canvas->zoom(), 2.0);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, canvas->rect().center());
        QCOMPARE(canvas->zoom(), 1.0);
        // Tous les outils de Photoshop sont faits
        for (int t = 0; t < static_cast<int>(Tool::Count); ++t) QVERIFY2(toolInfo(static_cast<Tool>(t)).done, qPrintable(toolName(static_cast<Tool>(t))));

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
        w.command(QStringLiteral("view.snap"))->trigger(); // tracés au pixel près, sans magnétisme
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
        w.tools().brush.smoothing.amount = 0;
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
        // Glisser : la colonne suit le pointeur et se pose au relâchement
        drag(at(50, 20), at(120, 80));
        QCOMPARE(bounds(), QRect(120, 0, 1, 300));

        // L prend le premier outil du groupe, le Pinceau de sélection (ordre de PhotoCraft) ; Maj + L passe au Lasso
        QTest::keyClick(&w, Qt::Key_L);
        QCOMPARE(w.tools().tool, Tool::SelectionBrush);
        QTest::keyClick(&w, Qt::Key_L, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::Lasso);
        // Lasso : triangle tracé à main levée
        w.tools().selectionSettings().antialias = false;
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
        // Coller dedans et dehors : le calque collé reçoit un masque non lié de la sélection
        QVERIFY(!w.command(QStringLiteral("edit.pasteSpecial.pasteInto"))->isEnabled()); // pas de sélection
        s->combineSelection(img::Mask::rect(s->doc().width(), s->doc().height(), {120, 120, 20, 20}), img::Mask::Op::Replace,
                            QStringLiteral("Rectangle de sélection"));
        run("edit.pasteSpecial.pasteInto");
        QCOMPARE(s->doc().layerCount(), 4);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Coller dedans"));
        QVERIFY(s->doc().layer(3).mask && !s->doc().layer(3).mask->linked);
        QCOMPARE(int(s->doc().layer(3).mask->value(130, 130)), 255);
        QCOMPARE(int(s->doc().layer(3).mask->value(100, 100)), 0);
        s->undo();
        run("edit.pasteSpecial.pasteOutside");
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Coller dehors"));
        QCOMPARE(int(s->doc().layer(3).mask->value(130, 130)), 0);
        QCOMPARE(int(s->doc().layer(3).mask->value(100, 100)), 255);
        s->undo();
        s->deselect();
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

    // Baguette magique (W) : région de couleur proche, modes de sélection, tous les calques, taille d'échantillonnage.
    void magicWand()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        Session* s = canvas->session();
        s->addLayer();
        QTRY_VERIFY(canvas->width() > 100);
        img::Document& d = s->doc();
        // Calque 1 : moitié gauche rouge, un carré bleu à droite, le reste transparent
        d.layer(1).pixels.fillRect({0, 0, 100, 100}, {255, 0, 0, 255});
        d.layer(1).pixels.fillRect({140, 30, 20, 20}, {0, 0, 255, 255});
        s->pixelsChanged(QRect(0, 0, 200, 100));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };

        QTest::keyClick(&w, Qt::Key_W);
        for (int i = 0; i < 3 && w.tools().tool != Tool::MagicWand; ++i) QTest::keyClick(&w, Qt::Key_W, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::MagicWand);
        QVERIFY(w.findChild<QCheckBox*>()); // la page de la barre d'options existe
        w.tools().wand.antialias = false;

        // Clic sur le rouge : la moitié gauche
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(30, 50));
        QCOMPARE(d.selection().bounds(), (img::Rect{0, 0, 100, 100}));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Baguette magique"));
        // Maj : ajoute le carré bleu
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(150, 40));
        QCOMPARE(d.selection().at(150, 40), uint8_t(255));
        QCOMPARE(d.selection().at(30, 50), uint8_t(255));
        QCOMPARE(d.selection().at(120, 50), uint8_t(0));
        // Alt : retire le rouge
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(30, 50));
        QCOMPARE(d.selection().bounds(), (img::Rect{140, 30, 20, 20}));
        // Sans « Pixels contigus » : le transparent des deux côtés du carré
        w.tools().wand.contiguous = false;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(120, 10));
        QCOMPARE(d.selection().at(190, 90), uint8_t(255));
        QCOMPARE(d.selection().at(150, 40), uint8_t(0));
        // « Échantillonner tous les calques » : le transparent du calque devient le blanc de l'arrière-plan
        w.tools().wand.contiguous = true;
        w.tools().wand.allLayers = true;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(120, 10));
        QCOMPARE(d.selection().at(190, 90), uint8_t(255));
        QCOMPARE(d.selection().at(30, 50), uint8_t(0));
        // Taille d'échantillonnage : à la limite rouge/transparent, la moyenne 5 x 5 n'est ni l'un ni l'autre
        w.tools().wand.allLayers = false;
        w.tools().wand.tolerance = 10;
        w.tools().wand.sampleSize = 5;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(99, 50));
        QVERIFY(!d.hasSelection() || d.selection().empty());
        w.tools().wand.sampleSize = 1;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(99, 50));
        QCOMPARE(d.selection().bounds(), (img::Rect{0, 0, 100, 100}));

        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/baguette.png"));
        }
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Sélection › Modifier (boîtes de dialogue), Etendre, Généraliser ; contour progressif de la barre d'options ;
    // les 27 modes de fusion dans le panneau Calques.
    void selectModify()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        Session* s = canvas->session();
        s->addLayer();
        QTRY_VERIFY(canvas->width() > 100);
        img::Document& d = s->doc();
        const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        // Valide la prochaine boîte de dialogue avec la valeur donnée
        const auto answer = [&](double value, bool bounds = false) {
            QTimer::singleShot(0, &w, [value, bounds] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                if (auto* v = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("value"))) v->setValue(value);
                if (auto* c = dlg->findChild<QCheckBox*>()) c->setChecked(bounds);
                dlg->accept();
            });
        };

        // Sans sélection : grisées
        for (const char* id : {"select.modify.border", "select.modify.smooth", "select.modify.expand", "select.modify.contract",
                               "select.modify.feather", "select.grow", "select.similar"})
            QVERIFY(!w.command(QLatin1String(id))->isEnabled());

        s->combineSelection(img::Mask::rect(200, 100, {50, 30, 40, 40}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        QVERIFY(w.command(QStringLiteral("select.modify.expand"))->isEnabled());
        answer(5);
        run("select.modify.expand");
        QCOMPARE(d.selection().bounds(), (img::Rect{45, 25, 50, 50}));
        QCOMPARE(label(), QStringLiteral("Dilater"));
        answer(10);
        run("select.modify.contract");
        QCOMPARE(d.selection().bounds(), (img::Rect{55, 35, 30, 30}));
        QCOMPARE(label(), QStringLiteral("Contracter"));
        answer(3);
        run("select.modify.border");
        QCOMPARE(d.selection().at(70, 50), uint8_t(0)); // l'intérieur n'est plus sélectionné
        QVERIFY(d.selection().at(55, 50) > 200);
        QCOMPARE(label(), QStringLiteral("Cadre"));
        s->undo();
        answer(4);
        run("select.modify.feather");
        QVERIFY(d.selection().at(55, 50) > 64 && d.selection().at(55, 50) < 192);
        QCOMPARE(label(), QStringLiteral("Contour progressif"));
        s->undo();
        answer(2);
        run("select.modify.smooth");
        QCOMPARE(label(), QStringLiteral("Lisser"));
        // Contour progressif qui ne laisse rien à plus de 50 % : avertissement de Photoshop, la sélection reste
        s->combineSelection(img::Mask::rect(200, 100, {100, 50, 2, 2}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        answer(10);
        QString warning;
        QTimer::singleShot(50, &w, [&warning] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                warning = box->text();
                box->accept();
            }
        });
        run("select.modify.feather");
        QVERIFY(warning.contains(QStringLiteral("aucun pixel n'est sélectionné à plus de 50 %")));
        QVERIFY(d.hasSelection() && d.selection().at(101, 51) > 0);
        s->undo();
        // Annuler la boîte ne change rien
        const int states = s->history().count();
        QTimer::singleShot(0, &w, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->reject();
        });
        run("select.modify.expand");
        QCOMPARE(s->history().count(), states);

        // Etendre et Généraliser (tolérance de la baguette) : moitié gauche rouge, un carré rouge à droite
        d.layer(1).pixels.fillRect({0, 0, 100, 100}, {255, 0, 0, 255});
        d.layer(1).pixels.fillRect({150, 40, 20, 20}, {255, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 200, 100));
        s->combineSelection(img::Mask::rect(200, 100, {10, 10, 5, 5}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        run("select.grow");
        QCOMPARE(d.selection().bounds(), (img::Rect{0, 0, 100, 100}));
        QCOMPARE(label(), QStringLiteral("Etendre"));
        run("select.similar");
        QCOMPARE(d.selection().at(160, 50), uint8_t(255));
        QCOMPARE(d.selection().at(120, 50), uint8_t(0));
        QCOMPARE(label(), QStringLiteral("Généraliser"));

        // Contour progressif de la barre d'options : appliqué au rectangle tracé
        w.setTool(Tool::RectMarquee);
        QSpinBox* feather = nullptr;
        for (QSpinBox* b : w.findChildren<QSpinBox*>())
            if (b->suffix() == QStringLiteral(" px") && b->isVisible()) feather = b;
        QVERIFY(feather && feather->isEnabled());
        feather->setValue(5);
        QCOMPARE(w.tools().selectionSettings().feather, 5);
        // Chaque outil garde son contour progressif : l'ellipse a le sien, le rectangle retrouve 5
        w.setTool(Tool::EllipseMarquee);
        QCOMPARE(feather->value(), 0);
        w.setTool(Tool::RectMarquee);
        QCOMPARE(feather->value(), 5);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        s->deselect(); // un appui dans la sélection déplacerait son contour
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(40, 20));
        QTest::mouseMove(canvas, at(80, 50));
        QTest::mouseMove(canvas, at(120, 80));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(120, 80));
        QVERIFY(d.selection().at(40, 50) > 64 && d.selection().at(40, 50) < 192); // bord adouci
        QCOMPARE(d.selection().at(80, 50), uint8_t(255));

        // Les 27 modes de Photoshop dans le panneau Calques (sans « Passe-transmission », réservé aux groupes)
        QComboBox* blend = nullptr;
        for (QComboBox* c : w.findChild<LayersPanel*>()->findChildren<QComboBox*>())
            if (c->toolTip() == QStringLiteral("Définir le mode de fusion du calque")) blend = c;
        QVERIFY(blend);
        int modes = 0;
        for (int i = 0; i < blend->count(); ++i) modes += blend->itemData(i).isValid() ? 1 : 0;
        QCOMPARE(modes, 27);
        const int lum = blend->findText(QStringLiteral("Luminosité"));
        blend->setCurrentIndex(lum);
        emit blend->activated(lum); // comme un choix de l'utilisateur
        QCOMPARE(d.layer(1).blend, img::BlendMode::Luminosity);

        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Modes des outils de peinture (comme Photoshop) : la liste du pinceau et du pot avec « Derrière » et
    // « Effacer », celle du dégradé avec « Derrière » ; grisés là où la cible ne peut pas les prendre.
    void paintModes()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true); // arrière-plan blanc seulement
        Session* s = canvas->session();
        QTRY_VERIFY(canvas->width() > 50);
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        // La liste des modes visible dans la barre d'options
        const auto modes = [&]() -> QComboBox* {
            for (QComboBox* c : w.findChild<OptionsBar*>()->findChildren<QComboBox*>())
                if (c->isVisible() && c->findText(QStringLiteral("Fondu")) >= 0) return c;
            return nullptr;
        };
        const auto enabled = [](QComboBox* c, const QString& text) {
            auto* model = qobject_cast<QStandardItemModel*>(c->model());
            return model->item(c->findText(text))->isEnabled();
        };

        w.setTool(Tool::Brush);
        QComboBox* brush = modes();
        QVERIFY(brush);
        QCOMPARE(brush->itemText(brush->findText(QStringLiteral("Fondu")) + 1), QStringLiteral("Derrière"));
        QCOMPARE(brush->itemText(brush->findText(QStringLiteral("Fondu")) + 2), QStringLiteral("Effacer"));
        // Sur l'arrière-plan : pas de transparence, « Derrière » et « Effacer » grisés
        QVERIFY(!enabled(brush, QStringLiteral("Derrière")) && !enabled(brush, QStringLiteral("Effacer")));
        QVERIFY(enabled(brush, QStringLiteral("Produit")));
        // « Effacer » choisi quand même : sur l'arrière-plan, le pinceau peint en Normal
        w.tools().brush.mode = img::BlendMode::Clear;
        w.tools().brush.size = 10;
        w.tools().foreground = QColor(0, 0, 255);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 20));
        QCOMPARE(s->render().pixelColor(20, 20), QColor(0, 0, 255));

        // Sur un calque : « Effacer » rend transparent, « Produit » multiplie
        s->addLayer();
        QTRY_VERIFY(enabled(brush, QStringLiteral("Effacer")));
        d.layer(1).pixels.fillRect({0, 0, 100, 100}, {128, 128, 128, 255});
        s->pixelsChanged(QRect(0, 0, 100, 100));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(60, 60));
        QCOMPARE(d.layer(1).pixels.pixel(60, 60).a, uint8_t(0));
        brush->setCurrentIndex(brush->findText(QStringLiteral("Produit")));
        QCOMPARE(w.tools().brush.mode, img::BlendMode::Multiply);
        w.tools().foreground = QColor(255, 0, 0);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(40, 80));
        const img::Rgba8 p = d.layer(1).pixels.pixel(40, 80);
        QVERIFY(p.r == 128 && p.g == 0 && p.b == 0);
        // Sur un masque : les modes qui demandent de la couleur ou de la transparence sont grisés
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        QTRY_VERIFY(!enabled(brush, QStringLiteral("Luminosité")));
        QVERIFY(!enabled(brush, QStringLiteral("Derrière")) && enabled(brush, QStringLiteral("Produit")));
        s->undo();
        QTRY_VERIFY(enabled(brush, QStringLiteral("Luminosité")));

        // Pot de peinture : les deux ; dégradé : « Derrière » seulement
        w.setTool(Tool::PaintBucket);
        QComboBox* bucket = modes();
        QVERIFY(bucket && bucket != brush);
        QVERIFY(bucket->findText(QStringLiteral("Derrière")) >= 0 && bucket->findText(QStringLiteral("Effacer")) >= 0);
        w.setTool(Tool::Gradient);
        QComboBox* gradient = modes();
        QVERIFY(gradient && gradient != bucket);
        QVERIFY(gradient->findText(QStringLiteral("Derrière")) >= 0 && gradient->findText(QStringLiteral("Effacer")) < 0);
        // Remplir : les deux, comme dans Photoshop
        QStringList fillModes;
        QTimer::singleShot(0, &w, [&fillModes] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            for (QComboBox* c : dlg->findChildren<QComboBox*>())
                for (int i = 0; i < c->count(); ++i) fillModes << c->itemText(i);
            dlg->reject();
        });
        w.command(QStringLiteral("edit.fill"))->trigger();
        QVERIFY(fillModes.contains(QStringLiteral("Derrière")) && fillModes.contains(QStringLiteral("Effacer")));

        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Image › Réglages : Négatif (Ctrl+I), Désaturation, et les boîtes avec aperçu (Annuler rend les pixels, OK
    // garde un état d'historique).
    // Calques de réglage : menu Calque (boîte « Nouveau calque », puis celle du réglage), bouton du panneau,
    // modification par double-clic, annulation
    void adjustmentLayers()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 40, 30}, {200, 100, 0, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        const auto label = [&](int back = 0) { return QString::fromStdString(s->history().label(s->history().index() - back)); };
        const auto shown = [&](int x, int y) {
            std::vector<uint8_t> px(4);
            d.composite({x, y, 1, 1}, px.data(), 4);
            return img::Rgba8{px[0], px[1], px[2], px[3]};
        };
        // Attend la boîte modale de ce titre, puis agit dessus
        const auto whenDialog = [](const QString& title, std::function<void(QDialog*)> act) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, [timer, title, act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg || dlg->windowTitle() != title) return;
                timer->stop();
                timer->deleteLater();
                act(dlg);
            });
            timer->start(10);
        };

        // Menu Calque › Nouveau calque de réglage › Isohélie… : « Nouveau calque » (nom proposé), puis, comme dans
        // Photoshop, les réglages dans le panneau Propriétés (pas de boîte modale)
        QString proposed;
        whenDialog(QStringLiteral("Nouveau calque"), [&](QDialog* dlg) {
            proposed = dlg->findChild<QLineEdit*>()->text();
            dlg->accept();
        });
        w.command(QStringLiteral("layer.newAdjustmentLayer.posterize"))->trigger();
        QCOMPARE(proposed, QStringLiteral("Isohélie 1"));
        QCOMPARE(d.layerCount(), 2);
        QVERIFY(d.layer(1).adjustment && d.layer(1).adjustment->kind == img::Adjustment::Kind::Posterize && d.layer(1).adjustment->levels == 4);
        QCOMPARE(label(), QStringLiteral("Nouveau calque Isohélie"));
        QVERIFY(s->editingMask()); // la cible des outils est le masque du calque de réglage
        PropertiesPanel* props = w.propertiesPanel();
        QCOMPARE(props->kind(), QStringLiteral("Isohélie 1"));
        AdjustDialog* editor = props->adjustmentEditor();
        QVERIFY(editor);
        QVERIFY(editor->embedded());
        QVERIFY(props->isVisible());
        QTRY_VERIFY(editor->isVisible());
        // Pas d'OK ni d'Annuler dans le panneau ; Entrée ne ferme rien
        for (QPushButton* b : editor->findChildren<QPushButton*>()) QVERIFY(!b->isVisible() || (b->text() != QStringLiteral("OK") && b->text() != QStringLiteral("Annuler")));
        QTest::keyClick(editor, Qt::Key_Escape);
        QTRY_VERIFY(editor->isVisible());
        // Le champ change le calque en direct ; une pause l'inscrit dans l'historique (un seul état)
        auto* levels = editor->findChild<QDoubleSpinBox*>();
        QVERIFY(levels);
        levels->setValue(3);
        levels->setValue(2);
        QTRY_COMPARE(d.layer(1).adjustment->levels, 2);
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{200, 100, 0, 255})); // les pixels du dessous ne changent pas
        QCOMPARE(shown(5, 5), (img::Rgba8{255, 0, 0, 255}));
        QTRY_COMPARE(label(), QStringLiteral("Modifier le calque Isohélie"));
        QCOMPARE(label(1), QStringLiteral("Nouveau calque Isohélie"));
        QCOMPARE(props->adjustmentEditor(), editor); // les commandes restent après leur propre état d'historique
        // Annuler : le réglage d'avant, et les commandes le montrent
        s->undo();
        QCOMPARE(d.layer(1).adjustment->levels, 4);
        QTRY_VERIFY(props->adjustmentEditor() && props->adjustmentEditor() != editor);
        QCOMPARE(props->adjustmentEditor()->findChild<QDoubleSpinBox*>()->value(), 4.0);
        s->redo();
        QCOMPARE(d.layer(1).adjustment->levels, 2);
        QTRY_COMPARE(props->adjustmentEditor()->findChild<QDoubleSpinBox*>()->value(), 2.0);

        // Rangée du bas : état précédent (maintenu), écrêter, visibilité, valeurs par défaut
        auto* previous = props->findChild<QToolButton*>(QStringLiteral("adjustPrevious"));
        QVERIFY(previous && previous->isEnabled()); // 2 niveaux depuis que le panneau montre le calque (4)
        QTest::mousePress(previous, Qt::LeftButton);
        QCOMPARE(d.layer(1).adjustment->levels, 4);
        QTest::mouseRelease(previous, Qt::LeftButton);
        QCOMPARE(d.layer(1).adjustment->levels, 2);
        auto* clip = props->findChild<QToolButton*>(QStringLiteral("adjustClip"));
        QVERIFY(clip && !clip->isChecked());
        clip->click();
        QVERIFY(d.layer(1).clipped);
        QTRY_VERIFY(props->findChild<QToolButton*>(QStringLiteral("adjustClip"))->isChecked());
        s->undo();
        QVERIFY(!d.layer(1).clipped);
        props->findChild<QToolButton*>(QStringLiteral("adjustVisible"))->click();
        QVERIFY(!d.layer(1).visible);
        s->undo();
        QVERIFY(d.layer(1).visible);
        props->findChild<QToolButton*>(QStringLiteral("adjustReset"))->click();
        QCOMPARE(d.layer(1).adjustment->levels, 4);
        QCOMPARE(label(), QStringLiteral("Modifier le calque Isohélie"));
        QTRY_COMPARE(props->adjustmentEditor()->findChild<QDoubleSpinBox*>()->value(), 4.0);
        s->undo();
        QCOMPARE(d.layer(1).adjustment->levels, 2);

        // Double-clic sur la vignette : le panneau Propriétés, sans boîte
        auto* list = w.findChild<QListWidget*>();
        const QRect row = list->visualItemRect(list->item(0));
        {
            const QPointF at(row.left() + 50, row.center().y());
            const QPointF global = list->viewport()->mapToGlobal(at);
            for (QEvent::Type t : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease, QEvent::MouseButtonDblClick, QEvent::MouseButtonRelease}) {
                QMouseEvent e(t, at, global, Qt::LeftButton, t == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(list->viewport(), &e);
            }
        }
        QTest::qWait(20);
        QVERIFY(!QApplication::activeModalWidget());
        QVERIFY(props->adjustmentEditor());
        // Toutes les sortes ont leurs commandes dans le panneau
        for (const char* id : {"brightnessContrast", "levels", "curves", "exposure", "vibrance", "hueSaturation", "colorBalance", "blackWhite", "photoFilter",
                               "channelMixer", "colorLookup", "posterize", "threshold", "gradientMap", "selectiveColor"}) {
            const int before = d.layerCount();
            whenDialog(QStringLiteral("Nouveau calque"), [](QDialog* dlg) { dlg->accept(); });
            w.command(QStringLiteral("layer.newAdjustmentLayer.") + QLatin1String(id))->trigger();
            QCOMPARE(d.layerCount(), before + 1);
            QTRY_VERIFY2(props->adjustmentEditor() && props->adjustmentEditor()->isVisible(), id);
            if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty() && QLatin1String(id) == QLatin1String("levels")) {
                QTest::qWait(50);
                props->parentWidget()->resize(300, 520);
                QTest::qWait(50);
                props->grab().save(shots + QStringLiteral("/proprietes-niveaux.png"));
            }
            s->undo();
            QTest::qWait(1);
        }
        QCOMPARE(d.layerCount(), 2);
        s->setActiveLayer(1);
        // Correspondance de couleurs : le panneau montre le nom du fichier de la table, même hors de la liste
        {
            img::Adjustment lookup{.kind = img::Adjustment::Kind::ColorLookup};
            lookup.lut = std::make_shared<const std::vector<float>>(std::vector<float>{0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0, 0, 0, 1, 1, 0, 1, 0, 1, 1, 1, 1, 1});
            lookup.lutSize = 2;
            lookup.lutName = "Film.cube";
            s->newAdjustmentLayer(lookup, QStringLiteral("Correspondance de couleurs 1"), QStringLiteral("Correspondance de couleurs"));
            QTRY_VERIFY(props->adjustmentEditor());
            auto* luts = props->adjustmentEditor()->findChild<QComboBox*>(QStringLiteral("luts"));
            QVERIFY(luts);
            QCOMPARE(luts->currentText(), QStringLiteral("Film.cube"));
            s->undo();
            s->setActiveLayer(1);
        }
        // Une icône par réglage (panneau Réglages, vignette, en-tête de Propriétés), toutes dans le jeu d'icônes
        QSet<QString> seen;
        using AK = img::Adjustment::Kind;
        for (AK k : {AK::BrightnessContrast, AK::Levels, AK::Curves, AK::Exposure, AK::Vibrance, AK::HueSaturation, AK::ColorBalance, AK::BlackWhite,
                     AK::PhotoFilter, AK::ChannelMixer, AK::ColorLookup, AK::Invert, AK::Posterize, AK::Threshold, AK::GradientMap, AK::SelectiveColor}) {
            const QString name = adjustmentIcon(k);
            QVERIFY2(QFile::exists(QStringLiteral(":/icons/%1.svg").arg(name)), qPrintable(name));
            seen.insert(name);
        }
        QCOMPARE(seen.size(), qsizetype(16));
        // Annuler deux fois : plus de calque de réglage
        s->undo();
        s->undo();
        QCOMPARE(d.layerCount(), 1);
        QCOMPARE(shown(5, 5), (img::Rgba8{200, 100, 0, 255}));

        // « Utiliser le calque précédent pour créer un masque d'écrêtage » dans la boîte « Nouveau calque »
        whenDialog(QStringLiteral("Nouveau calque"), [&](QDialog* dlg) {
            auto* clip = dlg->findChild<QCheckBox*>(QStringLiteral("clipPrevious"));
            QVERIFY(clip && clip->isVisible());
            const auto* neutral = dlg->findChild<QCheckBox*>(QStringLiteral("fillNeutral"));
            QVERIFY(!neutral || !neutral->isVisible()); // pas de couleur neutre pour un calque de réglage
            clip->setChecked(true);
            dlg->accept();
        });
        w.command(QStringLiteral("layer.newAdjustmentLayer.invert"))->trigger();
        QCOMPARE(d.layerCount(), 2);
        QVERIFY(d.layer(1).clipped);
        s->undo();
        QCOMPARE(d.layerCount(), 1);

        // Bouton du panneau : sans boîte « Nouveau calque » ; Négatif n'a pas de réglage
        QToolButton* button = nullptr;
        for (QToolButton* b : w.findChildren<QToolButton*>())
            if (b->toolTip() == QStringLiteral("Créer un calque de remplissage ou de réglage")) button = b;
        QVERIFY(button && button->isEnabled() && button->menu());
        QAction* invert = nullptr;
        for (QAction* a : button->menu()->actions())
            if (a->text() == QStringLiteral("Négatif…")) invert = a;
        QVERIFY(invert);
        invert->trigger();
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(QString::fromStdString(d.layer(1).name), QStringLiteral("Négatif 1"));
        QCOMPARE(shown(5, 5), (img::Rgba8{55, 155, 255, 255}));
        QCOMPARE(label(), QStringLiteral("Nouveau calque Négatif"));
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
            QTest::qWait(50);
            list->parentWidget()->grab().save(shots + QStringLiteral("/calque-reglage.png"));
        }
        // Le calque de réglage se transforme par son masque ; tout blanc, il n'y a rien à transformer
        QVERIFY(w.command(QStringLiteral("edit.freeTransform"))->isEnabled());
        QVERIFY(!s->beginTransform());
        // Fusionner avec le calque inférieur : le réglage entre dans les pixels
        w.command(QStringLiteral("layer.mergeLayers"))->trigger();
        QCOMPARE(d.layerCount(), 1);
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{55, 155, 255, 255}));
    }

    // Calques de remplissage : Couleur unie (sélecteur de couleurs en direct ; Annuler : pas de calque), Dégradé
    void fillLayers()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto shown = [&](int x, int y) {
            std::vector<uint8_t> px(4);
            d.composite({x, y, 1, 1}, px.data(), 4);
            return img::Rgba8{px[0], px[1], px[2], px[3]};
        };
        const auto whenDialog = [](const QString& title, std::function<void(QDialog*)> act) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, [timer, title, act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg || dlg->windowTitle() != title) return;
                timer->stop();
                timer->deleteLater();
                act(dlg);
            });
            timer->start(10);
        };
        const int states = s->history().count();

        // Couleur unie annulée : pas de calque, pas d'état
        whenDialog(QStringLiteral("Nouveau calque"), [&](QDialog* dlg) {
            whenDialog(QStringLiteral("Sélecteur de couleurs (couleur unie)"), [&](QDialog* box) { box->reject(); });
            dlg->accept();
        });
        w.command(QStringLiteral("layer.newFillLayer.solidColor"))->trigger();
        QCOMPARE(d.layerCount(), 1);
        QCOMPARE(s->history().count(), states);

        // Couleur unie validée : le calque suit la couleur
        whenDialog(QStringLiteral("Nouveau calque"), [&](QDialog* dlg) {
            whenDialog(QStringLiteral("Sélecteur de couleurs (couleur unie)"), [&](QDialog* box) {
                static_cast<ColorPickerDialog*>(box)->setColor(QColor(0, 0, 255));
                box->accept();
            });
            dlg->accept();
        });
        w.command(QStringLiteral("layer.newFillLayer.solidColor"))->trigger();
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(QString::fromStdString(d.layer(1).name), QStringLiteral("Couleur unie 1"));
        QCOMPARE(shown(5, 5), (img::Rgba8{0, 0, 255, 255}));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Nouveau calque Couleur unie"));
        QCOMPARE(s->history().count(), states + 1);

        // Dégradé par le bouton du panneau (pas de boîte « Nouveau calque ») : radial, du premier plan (noir) au
        // blanc ; le centre est noir
        QToolButton* button = nullptr;
        for (QToolButton* b : w.findChildren<QToolButton*>())
            if (b->toolTip() == QStringLiteral("Créer un calque de remplissage ou de réglage")) button = b;
        QAction* gradient = nullptr;
        for (QAction* a : button->menu()->actions())
            if (a->text() == QStringLiteral("Dégradé…")) gradient = a;
        QVERIFY(gradient);
        whenDialog(QStringLiteral("Remplissage en dégradé"), [&](QDialog* box) {
            box->findChild<QComboBox*>(QStringLiteral("style"))->setCurrentIndex(1);
            // Méthode : Perceptive, puis retour à Classique
            auto* method = box->findChild<QComboBox*>(QStringLiteral("gradientMethod"));
            QVERIFY(method && method->isEnabled());
            method->setCurrentIndex(0);
            QCOMPARE(d.layer(2).fill->method, img::GradientMethod::Perceptual);
            method->setCurrentIndex(2);
            box->accept();
        });
        gradient->trigger();
        QCOMPARE(d.layerCount(), 3);
        QVERIFY(d.layer(2).fill && d.layer(2).fill->style == img::GradientType::Radial);
        QCOMPARE(d.layer(2).fill->method, img::GradientMethod::Classic);
        QVERIFY(shown(20, 15).r < 20 && shown(0, 0).r > 200);
        QVERIFY(!w.command(QStringLiteral("edit.freeTransform"))->isEnabled());
        // Calque › Pixellisation › Calque : des pixels, même image ; annulé ensuite
        QVERIFY(w.command(QStringLiteral("layer.rasterize.layer"))->isEnabled());
        w.command(QStringLiteral("layer.rasterize.layer"))->trigger();
        QVERIFY(d.layer(2).hasPixels() && shown(20, 15).r < 20);
        QVERIFY(!w.command(QStringLiteral("layer.rasterize.layer"))->isEnabled());
        s->undo();
        // Fusion vers le bas
        w.command(QStringLiteral("layer.mergeLayers"))->trigger();
        QCOMPARE(d.layerCount(), 2);
        QVERIFY(d.layer(1).hasPixels()); // les deux remplissages deviennent des pixels
        QVERIFY(shown(20, 15).r < 20 && shown(0, 0).r > 200);
        // Motif : la boîte « Remplissage de motif » prend le motif choisi (Grille), à 200 % ; enregistré et relu
        w.tools().pattern = img::builtinPatterns()[0].items[3];
        whenDialog(QStringLiteral("Nouveau calque"), [&](QDialog* dlg) {
            whenDialog(QStringLiteral("Remplissage de motif"), [&](QDialog* box) {
                box->findChild<QSpinBox*>(QStringLiteral("scale"))->setValue(200);
                box->accept();
            });
            dlg->accept();
        });
        w.command(QStringLiteral("layer.newFillLayer.pattern"))->trigger();
        QCOMPARE(d.layerCount(), 3);
        QCOMPARE(QString::fromStdString(d.layer(2).name), QStringLiteral("Motif 1"));
        QVERIFY(d.layer(2).fill && d.layer(2).fill->kind == img::FillContent::Kind::Pattern);
        // Grille 16 px à 200 % : lignes de 2 px tous les 32 px (gris 140), blanc ailleurs
        QCOMPARE(int(shown(1, 10).r), 140);
        QCOMPARE(int(shown(10, 10).r), 255);
        QCOMPARE(int(shown(33, 10).r), 140);
        const std::vector<uint8_t> bytes = img::encodeFill(*d.layer(2).fill);
        const auto back = img::decodeFill(bytes.data(), bytes.size());
        QVERIFY(back && back->kind == img::FillContent::Kind::Pattern && back->patternWidth == 16 && back->patternPixels == d.layer(2).fill->patternPixels);
    }

    // Masque d'écrêtage : Ctrl+Alt+G sur le calque actif, libellé qui change, Alt + clic dans le panneau
    // Menu Filtre : filtres sans réglage (un état d'historique, sélection respectée), boîtes avec aperçu
    // (Annuler rend les pixels), Dernier filtre
    void retouchTools()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        // Arrière-plan : moitié gauche noire, moitié droite grise
        s->addLayer();
        d.layer(1).pixels.fillRect({0, 0, 100, 100}, {0, 0, 0, 255});
        d.layer(1).pixels.fillRect({100, 0, 100, 100}, {128, 128, 128, 255});
        s->notifyPixels(QRect(0, 0, 200, 100));
        s->commit(QStringLiteral("Pinceau"));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto stroke = [&](Qt::KeyboardModifiers mods, QPointF from, QPointF to) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(from.x(), from.y()));
            QTest::mouseMove(canvas, at((from.x() + to.x()) / 2, (from.y() + to.y()) / 2));
            QTest::mouseMove(canvas, at(to.x(), to.y()));
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(to.x(), to.y()));
        };
        const auto label = [&] { return s->history().label(s->history().index()); };
        const struct {
            Tool tool;
            const char* name;
        } tools[] = {{Tool::Blur, "Goutte d'eau"}, {Tool::Sharpen, "Netteté"}, {Tool::Smudge, "Doigt"},
                     {Tool::Dodge, "Densité -"},   {Tool::Burn, "Densité +"}, {Tool::Sponge, "Eponge"}};
        for (const auto& t : tools) {
            w.setTool(t.tool);
            QCOMPARE(w.tools().tool, t.tool);
            w.tools().retouchSettings(t.tool).brush.size = 20;
            const img::TileBuffer before = d.layer(1).pixels;
            stroke({}, {90, 50}, {110, 50});
            QCOMPARE(label(), QString::fromUtf8(t.name));
            if (t.tool != Tool::Sponge) { // l'Eponge ne change pas un gris
                bool changed = false;
                for (int x = 85; x < 115 && !changed; ++x) changed = before.pixel(x, 50) != d.layer(1).pixels.pixel(x, 50);
                QVERIFY2(changed, t.name);
            }
            s->undo();
            QVERIFY(before.pixel(100, 50) == d.layer(1).pixels.pixel(100, 50));
        }
        // Remplacement de couleur : le gris prend la teinte rouge du premier plan, le noir (hors tolérance) reste
        w.setTool(Tool::ColorReplacement);
        w.tools().foreground = QColor(255, 0, 0);
        w.tools().retouchSettings(Tool::ColorReplacement).brush.size = 20;
        stroke({}, {150, 40}, {150, 60});
        QCOMPARE(label(), QStringLiteral("Remplacement de couleur"));
        QVERIFY(d.layer(1).pixels.pixel(150, 50).r > d.layer(1).pixels.pixel(150, 50).g + 20);
        s->undo();
        // Echantillonnage « Une fois » depuis le noir : le gris voisin est hors tolérance
        w.tools().retouchSettings(Tool::ColorReplacement).retouch.sampling = img::ReplaceSampling::Once;
        stroke({}, {95, 50}, {104, 50});
        QVERIFY(d.layer(1).pixels.pixel(102, 50).r == 128);
        s->undo();
        // Gomme d'arrière-plan : efface le gris sous le pinceau, pas le noir voisin
        w.setTool(Tool::BackgroundEraser);
        w.tools().retouchSettings(Tool::BackgroundEraser).brush.size = 20;
        stroke({}, {150, 40}, {150, 60});
        QCOMPARE(label(), QStringLiteral("Gomme d'arrière-plan"));
        QCOMPARE(d.layer(1).pixels.pixel(150, 50).a, 0);
        s->undo();
        // Densité − : le gris s'éclaircit ; avec Alt, c'est Densité +
        w.setTool(Tool::Dodge);
        stroke({}, {150, 30}, {150, 70});
        QVERIFY(d.layer(1).pixels.pixel(150, 50).r > 128);
        s->undo();
        stroke(Qt::AltModifier, {150, 30}, {150, 70});
        QCOMPARE(label(), QStringLiteral("Densité +"));
        QVERIFY(d.layer(1).pixels.pixel(150, 50).r < 128);
        // Eponge sur une couleur : désature
        d.layer(1).pixels.fillRect({0, 0, 50, 100}, {200, 40, 40, 255});
        s->notifyPixels(QRect(0, 0, 50, 100));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::Sponge);
        stroke({}, {25, 30}, {25, 70});
        QVERIFY(d.layer(1).pixels.pixel(25, 50).r < 200);
    }

    void magicEraser()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true); // arrière-plan blanc
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({50, 0, 50, 60}, {200, 40, 40, 255});
        s->notifyPixels(QRect(0, 0, 100, 60));
        s->commit(QStringLiteral("Pinceau"));
        QVERIFY(d.layer(0).background);
        w.setTool(Tool::MagicEraser);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        // Un clic dans le blanc : l'arrière-plan devient « Calque 0 » et le blanc s'efface, le rouge reste
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 30));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Gomme magique"));
        QVERIFY(!d.layer(0).background);
        QCOMPARE(QString::fromStdString(d.layer(0).name), QStringLiteral("Calque 0"));
        QCOMPARE(d.layer(0).pixels.pixel(20, 30).a, uint8_t(0));
        QCOMPARE(d.layer(0).pixels.pixel(70, 30).a, uint8_t(255));
        s->undo();
        QVERIFY(d.layer(0).background);
        // Opacité 50 % : l'alpha passe à 127 (255 pas : 50 % donne 128 de retrait)
        w.tools().magicEraser.opacity = 50;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(70, 30));
        QCOMPARE(d.layer(0).pixels.pixel(70, 30).a, uint8_t(127));
        QCOMPARE(d.layer(0).pixels.pixel(20, 30).a, uint8_t(255));
        s->undo();
        // Pixels transparents verrouillés : la couleur d'arrière-plan remplace la zone
        w.tools().magicEraser.opacity = 100;
        s->addLayer();
        d.layer(1).pixels.fillRect({0, 0, 30, 60}, {0, 0, 255, 255});
        d.layer(1).locks = img::LockTransparency;
        w.tools().background = QColor(0, 255, 0);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(10, 30));
        QVERIFY(d.layer(1).pixels.pixel(10, 30) == (img::Rgba8{0, 255, 0, 255}));
    }

    void healingBrush()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        // Une tache sombre à droite, une zone claire à gauche
        d.layer(0).pixels.fillRect({0, 0, 100, 60}, {180, 180, 180, 255});
        d.layer(0).pixels.fillRect({70, 25, 6, 6}, {20, 20, 20, 255});
        s->notifyPixels(QRect(0, 0, 100, 60));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::Healing);
        w.tools().heal.brush.size = 16;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        // Sans point source : refusé
        const int states = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(73, 28));
        QCOMPARE(s->history().count(), states);
        // Alt + clic dans le clair, puis un clic sur la tache : elle disparaît
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(20, 28));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(73, 28));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Correcteur"));
        QVERIFY(std::abs(d.layer(0).pixels.pixel(73, 28).r - 180) <= 8);
        // Source « Motif » : pas de point source à poser ; le motif (Lignes diagonales) est corrigé d'après le fond,
        // dont il garde la teinte : ses lignes sombres restent visibles
        w.tools().heal.usePattern = true;
        w.tools().pattern = img::builtinPatterns()[0].items[1];
        w.tools().clone.slot().source.reset();
        const int before = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(30, 30));
        QCOMPARE(s->history().count(), before + 1);
        int darker = 0;
        for (int x = 25; x < 35; ++x) darker += d.layer(0).pixels.pixel(x, 30).r < 150;
        QVERIFY(darker > 0);
    }

    void spotHealing()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(160, 120, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 160, 120}, {120, 160, 200, 255});
        d.layer(0).pixels.fillRect({78, 58, 5, 5}, {0, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 160, 120));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::SpotHealing);
        w.tools().spotHeal.brush.size = 14;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({80, 60}).toPoint());
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Correcteur localisé"));
        const img::Rgba8 p = d.layer(0).pixels.pixel(80, 60);
        QVERIFY(std::abs(p.r - 120) <= 6 && std::abs(p.b - 200) <= 6);
        s->undo();
        QCOMPARE(d.layer(0).pixels.pixel(80, 60).r, 0);
    }

    void fileAndHistoryCommands()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const QString dir = QDir::tempPath() + QStringLiteral("/imagine-revert-test");
        QDir().mkpath(dir);
        const QString path = dir + QStringLiteral("/a.png");
        QImage red(40, 30, QImage::Format_RGBA8888);
        red.fill(Qt::red);
        QVERIFY(red.save(path));
        QVERIFY(w.openFile(path));
        Session* s = w.currentSession();
        QVERIFY(!w.command(QStringLiteral("file.revert"))->isEnabled()); // rien à reprendre
        s->doc().layer(0).pixels.fillRect({0, 0, 40, 30}, {0, 0, 255, 255});
        s->notifyPixels(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        QCOMPARE(s->render().pixelColor(5, 5), QColor(Qt::blue));
        // Basculer vers le dernier état : aller, retour
        w.command(QStringLiteral("edit.toggleLastState"))->trigger();
        QCOMPARE(s->render().pixelColor(5, 5), QColor(Qt::red));
        w.command(QStringLiteral("edit.toggleLastState"))->trigger();
        QCOMPARE(s->render().pixelColor(5, 5), QColor(Qt::blue));
        // Version précédente : le fichier est relu, en un état d'historique qu'on peut annuler
        QVERIFY(w.command(QStringLiteral("file.revert"))->isEnabled());
        w.command(QStringLiteral("file.revert"))->trigger();
        QCOMPARE(s->render().pixelColor(5, 5), QColor(Qt::red));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Version précédente"));
        QVERIFY(!s->isModified());
        s->undo();
        QCOMPARE(s->render().pixelColor(5, 5), QColor(Qt::blue));
        // Enregistrer une copie : le document garde son fichier et reste modifié
        QVERIFY(w.writeFile(w.currentCanvas(), dir + QStringLiteral("/copie.png"), true));
        QVERIFY(QFile::exists(dir + QStringLiteral("/copie.png")));
        QCOMPARE(s->path(), path);
        QVERIFY(s->isModified());
        // Exportation rapide au format PNG : le document garde son fichier
        QVERIFY(w.quickExportPng(w.currentCanvas(), dir + QStringLiteral("/export.png")));
        QCOMPARE(QImage(dir + QStringLiteral("/export.png")).pixelColor(5, 5), QColor(Qt::blue));
        QCOMPARE(s->path(), path);
        // Calque › Exportation rapide au format PNG : le calque seul, rogné à ses pixels ; un calque vide refusé
        {
            s->addLayer();
            s->combineSelection(img::Mask::rect(s->doc().width(), s->doc().height(), {2, 3, 4, 5}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
            QVERIFY(s->fill({255, 0, 0, 255}, {}, QStringLiteral("Remplir")));
            s->deselect();
            QVERIFY(w.quickExportPng(w.currentCanvas(), dir + QStringLiteral("/calque.png"), true));
            const QImage layer(dir + QStringLiteral("/calque.png"));
            QCOMPARE(layer.size(), QSize(4, 5));
            QCOMPARE(layer.pixelColor(0, 0), QColor(Qt::red));
            s->removeLayer();
        }
        // Fichier › Exportation › Calques vers fichiers : un fichier par calque, du haut vers le bas, les groupes
        // numérotés à part (« _0000s_ ») ; les calques masqués sautés en gardant leur numéro
        {
            const int before = s->doc().layerCount();
            s->addLayer();
            s->renameLayer(s->doc().active(), QStringLiteral("Haut/1"));
            const QString out = dir + QStringLiteral("/calques");
            QDir().mkpath(out);
            const auto names = s->layerFileNames(QStringLiteral("doc"), true);
            QVERIFY(!names.empty());
            QCOMPARE(names.front().name, QStringLiteral("doc_0000_Haut_1"));
            QCOMPARE(w.exportLayers(s, out, QStringLiteral("doc"), QStringLiteral("png"), true, false), int(names.size())); // sans rognage, même un calque vide
            s->doc().layer(s->doc().active()).visible = false;
            const auto shown = s->layerFileNames(QStringLiteral("doc"), true);
            QCOMPARE(shown.size(), names.size() - 1);
            QVERIFY(shown.front().name.startsWith(QStringLiteral("doc_0001_")));
            QVERIFY(QFile::exists(out + QLatin1Char('/') + shown.front().name + QStringLiteral(".png")));
            QCOMPARE(QImage(out + QLatin1Char('/') + shown.front().name + QStringLiteral(".png")).size(), s->docRect().size());
            s->removeLayer();
            QCOMPARE(s->doc().layerCount(), before);
        }
        // Fichier › Scripts : Supprimer tous les calques vides
        s->addLayer();
        const int layers = s->doc().layerCount();
        w.command(QStringLiteral("file.scripts.deleteAllEmptyLayers"))->trigger();
        QCOMPARE(s->doc().layerCount(), layers - 1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Supprimer tous les calques vides"));
        // Calque par Copier, par Couper : les pixels sélectionnés sur un nouveau calque, la sélection désactivée
        s->combineSelection(img::Mask::rect(40, 30, {0, 0, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        const int base = s->doc().active();
        w.command(QStringLiteral("layer.new.layerViaCut"))->trigger();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Calque par Couper"));
        QVERIFY(!s->doc().hasSelection());
        QCOMPARE(s->doc().active(), base + 1);
        QCOMPARE(s->doc().layer(base + 1).pixels.pixel(5, 5).a, 255);
        QCOMPARE(s->doc().layer(base + 1).pixels.pixel(15, 5).a, 0);
        QVERIFY(s->doc().layer(base).pixels.pixel(5, 5) != s->doc().layer(base + 1).pixels.pixel(5, 5)); // coupé
        w.command(QStringLiteral("layer.new.layerViaCopy"))->trigger(); // sans sélection : le calque est dupliqué
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Calque par Copier"));
        QCOMPARE(s->doc().active(), base + 2);
        // Image › Analyse › Outil Règle
        w.command(QStringLiteral("image.analysis.rulerTool"))->trigger();
        QCOMPARE(w.tools().tool, Tool::Ruler);
        // Fermer les autres : seul le document actif reste
        auto* tabs = w.findChild<QTabWidget*>();
        QVERIFY(w.newDocument(20, 20, true));
        QCOMPARE(tabs->count(), 2);
        tabs->setCurrentIndex(0);
        QVERIFY(w.command(QStringLiteral("file.closeOthers"))->isEnabled());
        w.command(QStringLiteral("file.closeOthers"))->trigger();
        QCOMPARE(tabs->count(), 1);
        QCOMPARE(w.currentSession(), s);
        QDir(dir).removeRecursively();
    }

    void infoPanelAndColorSampler()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 50, 80}, {255, 0, 0, 255});
        d.layer(0).pixels.fillRect({50, 0, 50, 80}, {0, 0, 255, 255});
        s->notifyPixels(QRect(0, 0, 100, 80));
        s->commit(QStringLiteral("Pinceau"));
        // Moyenne de la taille d'échantillonnage : à cheval sur la frontière, moitié rouge, moitié bleu
        QCOMPARE(*s->sampleColor({10, 10}, 1), QColor(255, 0, 0));
        const QColor mixed = *s->sampleColor({50, 10}, 2); // carré 3 × 3 : un tiers rouge
        QCOMPARE(mixed.red(), 85);
        QCOMPARE(mixed.blue(), 170);
        QVERIFY(!s->sampleColor({200, 10}, 1));
        // CMJN du panneau : le rouge pur
        QCOMPARE(InfoPanel::cmyk(QColor(255, 0, 0)), (std::array<int, 4>{0, 100, 100, 0}));
        // Le pointeur sur l'image remplit le panneau
        auto* info = w.findChild<InfoPanel*>();
        QVERIFY(info);
        QTest::mouseMove(canvas, canvas->fromDoc({20.25, 30.25}).toPoint());
        QVERIFY(info->text().contains(QStringLiteral("255")));
        QVERIFY(info->text().contains(QStringLiteral("X : 20")) && info->text().contains(QStringLiteral("Y : 30")));
        // Mode de la seconde lecture (sa pipette) : Couleurs Lab ; gardé dans les réglages
        QCOMPARE(info->readoutMode(1), int(InfoPanel::Cmyk));
        info->setReadoutMode(1, InfoPanel::Lab);
        QVERIFY(info->text().contains(QStringLiteral("a :")));
        QCOMPARE(QSettings().value(QStringLiteral("info/readout2")).toInt(), int(InfoPanel::Lab));
        info->setReadoutMode(1, InfoPanel::Cmyk);
        QSettings().remove(QStringLiteral("info"));
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            s->setSamplers({QPoint(5, 5), QPoint(20, 20)});
            QApplication::processEvents();
            info->resize(260, 330);
            info->grab().save(dir + QStringLiteral("/informations.png"));
            s->setSamplers({});
        }
        // Échantillonnage de couleur : deux points, l'un déplacé hors de l'image disparaît, Alt + clic en supprime un
        w.setTool(Tool::ColorSampler);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({10.25, 10.25}).toPoint());
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({70.25, 10.25}).toPoint());
        QCOMPARE(s->samplers().size(), size_t(2));
        QCOMPARE(s->samplers()[1], QPoint(70, 10));
        QVERIFY(info->text().contains(QStringLiteral("#2")));
        if (!qEnvironmentVariableIsEmpty("IMAGINE_CAPTURES")) {
            info->resize(260, 360);
            info->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/infos.png"));
        }
        QTest::mousePress(canvas, Qt::LeftButton, {}, canvas->fromDoc({70.25, 10.25}).toPoint());
        QTest::mouseMove(canvas, canvas->fromDoc({80.25, 40.25}).toPoint());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->fromDoc({80.25, 40.25}).toPoint());
        QCOMPARE(s->samplers()[1], QPoint(80, 40));
        QTest::mousePress(canvas, Qt::LeftButton, {}, canvas->fromDoc({80.25, 40.25}).toPoint());
        QTest::mouseMove(canvas, canvas->fromDoc({150.25, 40.25}).toPoint());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->fromDoc({150.25, 40.25}).toPoint());
        QCOMPARE(s->samplers().size(), size_t(1));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, canvas->fromDoc({10.25, 10.25}).toPoint());
        QVERIFY(s->samplers().empty());
        QCOMPARE(s->history().count(), 2); // les échantillons ne sont pas dans l'historique
        // Gardés dans le fichier (comme dans les PSD) ; ils suivent le recadrage et les rotations
        s->setSamplers({QPoint(10, 20), QPoint(90, 70)});
        {
            const std::vector<uint8_t> bytes = img::encodeDocument(s->doc());
            img::Document back(1, 1);
            std::string error;
            QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), back, error));
            QCOMPARE(back.samplers.size(), size_t(2));
            Session reopened(std::move(back), QStringLiteral("Ouvrir"));
            QCOMPARE(reopened.samplers()[1], QPoint(90, 70));
        }
        s->crop(QRect(5, 5, 60, 60), true, QStringLiteral("Recadrage"));
        QCOMPARE(s->samplers().size(), size_t(1)); // (90, 70) sort du cadre
        QCOMPARE(s->samplers()[0], QPoint(5, 15));
        s->turn(img::Turn::Rotate90Cw);
        QCOMPARE(s->samplers()[0], QPoint(60 - 1 - 15, 5));
        // Clic droit sur « #1 » du panneau Informations : son mode (Couleurs Web : hexadécimal), gardé dans le fichier
        QApplication::processEvents();
        auto* head = info->findChild<QLabel*>(QStringLiteral("sampler1"));
        QVERIFY(head);
        info->samplerChoice_ = InfoPanel::Web;
        emit head->customContextMenuRequested(QPoint(1, 1));
        QCOMPARE(s->samplerModes()[0], int(InfoPanel::Web));
        QCOMPARE(s->doc().samplers[0][2], int(InfoPanel::Web));
        QApplication::processEvents();
        QCOMPARE(InfoPanel::readout(QColor(255, 128, 0), InfoPanel::Web)[1].second, QStringLiteral("80"));
        QCOMPARE(InfoPanel::readout(QColor(255, 255, 255), InfoPanel::Gray)[0].second, QStringLiteral("0%"));
        QCOMPARE(InfoPanel::readout(QColor(0, 0, 0), InfoPanel::TotalInk)[0].second, QStringLiteral("100%"));
        QCOMPARE(InfoPanel::readout(QColor(255, 255, 255), InfoPanel::Lab)[0].second, QStringLiteral("100"));
        // Un recadrage garde le mode ; Supprimer (dernière entrée du menu) retire le point
        s->crop(QRect(0, 0, 50, 50), true, QStringLiteral("Recadrage"));
        QCOMPARE(s->samplerModes()[0], int(InfoPanel::Web));
        head = info->findChild<QLabel*>(QStringLiteral("sampler1"));
        QVERIFY(head);
        // Clic droit sur le point dans la vue : Supprimer, puis les modes
        {
            const QPointF at = QPointF(s->samplers()[0]) + QPointF(0.5, 0.5);
            const auto items = w.canvasContextItems(at);
            QVERIFY(items.size() > 3);
            QCOMPARE(items[0].label, QStringLiteral("Supprimer"));
            for (const auto& it : items)
                if (it.label == InfoPanel::readoutName(InfoPanel::Lab)) it.run();
            QCOMPARE(s->samplerModes()[0], int(InfoPanel::Lab));
            QApplication::processEvents();
            head = info->findChild<QLabel*>(QStringLiteral("sampler1"));
        }
        info->samplerChoice_ = InfoPanel::ReadoutCount;
        emit head->customContextMenuRequested(QPoint(1, 1));
        QVERIFY(s->samplers().empty());
        s->setSamplers({});
        // Doc : taille aplatie (50 × 50 après les recadrages)
        QCOMPARE(s->documentSizes().first, qint64(50 * 50 * 3));
    }

    void zoomTool()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* other = w.newDocument(300, 200, true);
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 100);
        const QPoint c = canvas->rect().center();

        // Paliers de Photoshop
        QCOMPARE(CanvasWidget::nextZoomStop(1, true), 2.0);
        QCOMPARE(CanvasWidget::nextZoomStop(1, false), 2.0 / 3);
        QCOMPARE(CanvasWidget::nextZoomStop(0.9, true), 1.0);
        QCOMPARE(CanvasWidget::nextZoomStop(8, true), 12.0);
        QCOMPARE(CanvasWidget::nextZoomStop(0.25, false), 1.0 / 6);
        canvas->zoomTo(0.9, QPointF(c));
        w.command(QStringLiteral("view.zoomIn"))->trigger();
        QCOMPARE(canvas->zoom(), 1.0);
        w.command(QStringLiteral("view.zoomOut"))->trigger();
        QCOMPARE(canvas->zoom(), 2.0 / 3);

        // Zoom dynamique (par défaut) : glisser vers la droite zoome, vers la gauche dézoome, autour du point appuyé
        w.setTool(Tool::Zoom);
        QVERIFY(w.tools().zoomScrubby);
        canvas->zoomActual();
        QTest::mousePress(canvas, Qt::LeftButton, {}, c);
        QTest::mouseMove(canvas, c + QPoint(20, 0));
        QTest::mouseMove(canvas, c + QPoint(170, 0));
        QVERIFY(canvas->zoom() > 1.9 && canvas->zoom() < 2.1);
        QTest::mouseMove(canvas, c + QPoint(-130, 0));
        QVERIFY(canvas->zoom() > 0.45 && canvas->zoom() < 0.55);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, c + QPoint(-130, 0));
        // Le point appuyé reste sous le pointeur (image plus grande que la vue)
        canvas->zoomTo(4, QPointF(c));
        const QPoint p = c + QPoint(100, 50);
        const QPointF pressed = canvas->toDoc(QPointF(p));
        QTest::mousePress(canvas, Qt::LeftButton, {}, p);
        QTest::mouseMove(canvas, p + QPoint(20, 0));
        QTest::mouseMove(canvas, p + QPoint(170, 0));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, p + QPoint(170, 0));
        QVERIFY(canvas->zoom() > 7.5);
        QVERIFY(QLineF(canvas->toDoc(QPointF(p)), pressed).length() < 0.5);

        // Bouton maintenu sans bouger (« Zoom animé ») : zoom continu, et pas de palier au relâcher
        canvas->zoomActual();
        QTest::mousePress(canvas, Qt::LeftButton, {}, c);
        QTest::qWait(700);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, c);
        QVERIFY(canvas->zoom() > 1.05);
        QVERIFY(canvas->zoom() != 2.0);

        // Sans zoom dynamique : le rectangle tracé remplit la vue ; Maj fait de même avec le zoom dynamique
        for (bool shift : {false, true}) {
            w.tools().zoomScrubby = shift;
            canvas->zoomActual();
            const QPoint a = canvas->fromDoc({100, 100}).toPoint(), b = canvas->fromDoc({200, 150}).toPoint();
            const Qt::KeyboardModifiers mods = shift ? Qt::ShiftModifier : Qt::NoModifier;
            QTest::mousePress(canvas, Qt::LeftButton, mods, a);
            QTest::mouseMove(canvas, (a + b) / 2);
            QTest::mouseMove(canvas, b);
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, b);
            QVERIFY(std::abs(canvas->zoom() - std::min(canvas->width() / 100.0, canvas->height() / 50.0)) < 0.05);
            QVERIFY(QLineF(canvas->toDoc(QRectF(canvas->rect()).center()), QPointF(150, 125)).length() < 1);
        }
        w.tools().zoomScrubby = true;

        // « Zoomer sur le point cliqué » : le point cliqué vient au centre
        w.tools().zoomClickedToCenter = true;
        canvas->zoomTo(4, QPointF(c));
        const QPoint aside = canvas->fromDoc({170, 130}).toPoint();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, aside);
        QCOMPARE(canvas->zoom(), 5.0);
        QVERIFY(QLineF(canvas->toDoc(QRectF(canvas->rect()).center()), QPointF(170, 130)).length() < 1);
        w.tools().zoomClickedToCenter = false;

        // « Zoom toutes fenêtres » : l'autre document prend le même zoom
        w.tools().zoomAllWindows = true;
        canvas->zoomActual();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, c);
        QCOMPARE(other->zoom(), 2.0);
        w.tools().zoomAllWindows = false;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, c);
        QCOMPARE(canvas->zoom(), 3.0);
        QCOMPARE(other->zoom(), 2.0);

        // Outil Zoom momentané : Ctrl + Espace zoome, Alt + Espace dézoome, sans changer d'outil
        w.setTool(Tool::Brush);
        canvas->zoomActual();
        QTest::keyPress(canvas, Qt::Key_Space);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ControlModifier, c);
        QCOMPARE(canvas->zoom(), 2.0);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, c);
        QCOMPARE(canvas->zoom(), 1.0);
        QTest::keyRelease(canvas, Qt::Key_Space);
        QCOMPARE(w.tools().tool, Tool::Brush);

        // Plein écran : l'image couvre toute la vue
        w.setTool(Tool::Zoom);
        auto* fill = [&] {
            for (auto* b : w.findChildren<QPushButton*>())
                if (b->text() == QStringLiteral("Plein écran") && b->isVisible()) return b;
            return static_cast<QPushButton*>(nullptr);
        }();
        QVERIFY(fill && fill->isEnabled());
        fill->click();
        QCOMPARE(canvas->zoom(), std::max(canvas->width() / 400.0, canvas->height() / 300.0));
        const QPolygonF area = canvas->visibleDocArea();
        QVERIFY(area.boundingRect().width() <= 400.5 && area.boundingRect().height() <= 300.5);

        // Main avec « Défilement de toutes les fenêtres » (ou Maj) : l'autre document défile d'autant
        auto* scrollAll = w.findChild<QCheckBox*>(QStringLiteral("handScrollAll"));
        QVERIFY(scrollAll);
        w.setTool(Tool::Hand);
        other->zoomTo(8, QRectF(other->rect()).center()); // plus grande que sa vue : elle peut défiler
        for (bool shift : {false, true}) {
            w.tools().handScrollAll = !shift;
            const QPointF before = other->toDoc(QPointF(other->rect().center()));
            const Qt::KeyboardModifiers mods = shift ? Qt::ShiftModifier : Qt::NoModifier;
            QTest::mousePress(canvas, Qt::LeftButton, mods, c);
            QMouseEvent move(QEvent::MouseMove, QPointF(c + QPoint(40, 0)), canvas->mapToGlobal(QPointF(c + QPoint(40, 0))), Qt::NoButton,
                             Qt::LeftButton, mods); // QTest::mouseMove n'a pas de touches de modification
            QCoreApplication::sendEvent(canvas, &move);
            QTest::mouseRelease(canvas, Qt::LeftButton, shift ? Qt::ShiftModifier : Qt::NoModifier, c + QPoint(40, 0));
            const QPointF after = other->toDoc(QPointF(other->rect().center()));
            QVERIFY(std::abs((before.x() - after.x()) * other->zoom() - 40) < 1);
        }
        w.tools().handScrollAll = false;
        const QPointF still = other->toDoc(QPointF(other->rect().center()));
        QTest::mousePress(canvas, Qt::LeftButton, {}, c);
        QTest::mouseMove(canvas, c + QPoint(40, 0));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, c + QPoint(40, 0));
        QCOMPARE(other->toDoc(QPointF(other->rect().center())), still);

        // Les cases de la barre d'options suivent les réglages et les règlent
        auto* scrubby = w.findChild<QCheckBox*>(QStringLiteral("zoomScrubby"));
        QVERIFY(scrubby && scrubby->isEnabled() && scrubby->isChecked());
        scrubby->setChecked(false);
        QVERIFY(!w.tools().zoomScrubby);
        scrubby->setChecked(true);

        // Double-clic sur l'outil Zoom : 100 % ; sur la Main : taille écran
        canvas->zoomTo(3, QPointF(c));
        emit w.toolBox()->toolDoubleClicked(Tool::Zoom);
        QCOMPARE(canvas->zoom(), 1.0);
        emit w.toolBox()->toolDoubleClicked(Tool::Hand);
        QVERIFY(canvas->zoom() <= 1.0 && canvas->zoom() * 400 <= canvas->width());
    }

    void navigatorPanel()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 50);
        auto* nav = w.findChild<NavigatorPanel*>();
        QVERIFY(nav);
        nav->resize(260, 260);
        // Le curseur suit le zoom de la vue, et le règle
        canvas->zoomTo(4, QRectF(canvas->rect()).center());
        QVERIFY(std::abs(nav->sliderZoom() - 4) < 0.05);
        QCOMPARE(NavigatorPanel::sliderFromZoom(NavigatorPanel::zoomFromSlider(500)), 500);
        // Un clic dans la vignette centre la vue sur ce point du document
        const QRectF t = nav->thumbnailRect();
        QVERIFY(!t.isEmpty());
        nav->clickThumbnail(t.topLeft() + QPointF(t.width() * 0.25, t.height() * 0.5));
        const QPolygonF area = canvas->visibleDocArea();
        const QPointF centre = (area[0] + area[2]) / 2;
        QVERIFY(std::abs(centre.x() - 100) < 2 && std::abs(centre.y() - 150) < 2);
        if (!qEnvironmentVariableIsEmpty("IMAGINE_CAPTURES")) {
            canvas->session()->doc().layer(0).pixels.fillRect({0, 0, 200, 300}, {200, 60, 60, 255});
            canvas->session()->notifyPixels(QRect(0, 0, 400, 300));
            QTest::qWait(300);
            nav->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/navigation.png"));
        }
        // La vignette suit l'image
        canvas->session()->doc().layer(0).pixels.fillRect({0, 0, 400, 300}, {0, 0, 255, 255});
        canvas->session()->notifyPixels(QRect(0, 0, 400, 300));
        QTRY_COMPARE(canvas->session()->thumbnail(64).pixelColor(10, 10), QColor(0, 0, 255));
    }

    void histogramPanel()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 50, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 25, 50}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 100, 50));
        s->commit(QStringLiteral("Pinceau"));
        auto* panel = w.findChild<HistogramPanel*>();
        QVERIFY(panel);
        panel->refreshNow();
        QCOMPARE(panel->histogram().pixels, uint64_t(5000));
        QCOMPARE(panel->histogram().channel(img::HistChannel::Red)[255], uint32_t(5000));
        QCOMPARE(panel->histogram().channel(img::HistChannel::Green)[0], uint32_t(1250));
        // Rouge, niveau 255 survolé : tous les pixels, 100 %
        panel->setChannel(1);
        panel->inspect(255, 255);
        QVERIFY(panel->statsText().contains(QLocale().toString(5000)));
        QVERIFY(panel->statsText().contains(QLocale().toString(100.0, 'f', 2)));
        if (!qEnvironmentVariableIsEmpty("IMAGINE_CAPTURES")) {
            panel->setChannel(5);
            panel->resize(280, 320);
            panel->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/histogramme.png"));
            panel->setChannel(1);
        }
        // La sélection limite les pixels comptés
        s->combineSelection(img::Mask::rect(100, 50, {0, 0, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        panel->refreshNow();
        QCOMPARE(panel->histogram().pixels, uint64_t(100));
        QCOMPARE(panel->histogram().channel(img::HistChannel::Green)[0], uint32_t(100));
    }

    void adjustmentsPanel()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        // Seize boutons, un par calque de réglage ; Niveaux crée « Niveaux 1 » au-dessus du calque actif
        int buttons = 0;
        QToolButton* levels = nullptr;
        const QString levelsName = QStringLiteral("adjust-%1").arg(static_cast<int>(img::Adjustment::Kind::Levels));
        for (QToolButton* b : w.panel(QStringLiteral("adjustments"))->findChildren<QToolButton*>()) {
            if (!b->objectName().startsWith(QStringLiteral("adjust-"))) continue;
            ++buttons;
            if (b->objectName() == levelsName) levels = b;
        }
        QCOMPARE(buttons, 16);
        QVERIFY(levels);
        // La boîte du réglage s'ouvre (à la place du panneau Propriétés) : validée telle quelle
        QTimer::singleShot(0, &w, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
        });
        levels->click();
        QCOMPARE(s->doc().layerCount(), 2);
        QVERIFY(s->doc().layer(1).isAdjustment());
        QCOMPARE(QString::fromStdString(s->doc().layer(1).name), QStringLiteral("Niveaux 1"));
    }

    void gradientPresets()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 20, false);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        // Le panneau Dégradés choisit le dégradé de l'outil : « Noir, Blanc » (Basiques, 3e)
        auto* panel = qobject_cast<GradientPicker*>(w.panel(QStringLiteral("gradients")));
        QVERIFY(panel);
        QCOMPARE(panel->groups().size(), size_t(12));
        if (!qEnvironmentVariableIsEmpty("IMAGINE_CAPTURES")) {
            GradientPicker shot;
            shot.topLevelItem(1)->setExpanded(true);
            shot.resize(300, 420);
            shot.show();
            QCoreApplication::processEvents();
            shot.grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/degrades.png"));
        }
        panel->choose(0, 2);
        QCOMPARE(QString::fromStdString(w.tools().gradient.preset.name), QStringLiteral("Noir, Blanc"));
        // Le dégradé tracé suit ces arrêts, quelles que soient les couleurs de premier plan et d'arrière-plan
        w.tools().foreground = Qt::red;
        w.tools().background = Qt::green;
        img::GradientOptions o;
        o.stops = w.tools().gradientStops();
        o.dither = false;
        QVERIFY(s->gradient(QPointF(0, 10), QPointF(100, 10), o));
        const img::Rgba8 left = s->doc().layer(0).pixelAt(0, 10), right = s->doc().layer(0).pixelAt(99, 10);
        QVERIFY(left.r < 5 && left.g < 5 && left.a == 255);
        QVERIFY(right.r > 245 && right.g > 245 && right.b > 245);
        // « Premier plan vers transparent » : Transparence décochée, le dégradé reste opaque
        panel->choose(0, 1);
        w.tools().gradient.transparency = false;
        const img::GradientStops opaque = w.tools().gradientStops();
        QVERIFY(std::all_of(opaque.begin(), opaque.end(), [](const auto& st) { return st.second[3] == 1.0f; }));
        w.tools().gradient.transparency = true;
        QCOMPARE(w.tools().gradientStops().back().second[3], 0.0f);
    }

    void patterns()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 20, false);
        QTRY_VERIFY(canvas->width() > 30);
        Session* s = canvas->session();
        // Le panneau Motifs choisit le motif (Géométriques › Grille)
        auto* panel = qobject_cast<PatternPicker*>(w.panel(QStringLiteral("patterns")));
        QVERIFY(panel);
        panel->choose(0, 3);
        QCOMPARE(QString::fromStdString(w.tools().pattern.name), QStringLiteral("Grille"));
        // Remplir avec le motif : la grille (0,55 sur ses lignes x = 0 et y = 0, blanc ailleurs)
        QVERIFY(s->fill({}, {}, QStringLiteral("Remplir"), &w.tools().pattern));
        QCOMPARE(int(s->doc().layer(0).pixelAt(0, 5).r), 140);
        QCOMPARE(int(s->doc().layer(0).pixelAt(5, 5).r), 255);
        QCOMPARE(int(s->doc().layer(0).pixelAt(16, 5).r), 140);
        // Utiliser comme motif : la sélection rectangulaire devient un motif de « Mes motifs », choisi
        s->doc().layer(0).pixels.fillRect({0, 0, 4, 4}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 4, 4));
        s->combineSelection(img::Mask::rect(40, 20, {0, 0, 4, 4}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        const size_t groups = PatternLibrary::instance().groups().size();
        w.definePatternName_ = QStringLiteral("Rouge");
        QVERIFY(w.command(QStringLiteral("edit.definePattern"))->isEnabled());
        w.command(QStringLiteral("edit.definePattern"))->trigger();
        QCOMPARE(QString::fromStdString(w.tools().pattern.name), QStringLiteral("Rouge"));
        QCOMPARE(w.tools().pattern.width, 4);
        QVERIFY(PatternLibrary::instance().groups().size() >= groups);
        QCOMPARE(QString::fromStdString(PatternLibrary::instance().groups().back().items.back().name), QStringLiteral("Rouge"));
        // Pot de peinture en mode Motif, hors sélection
        s->deselect();
        w.tools().bucket.usePattern = true;
        QVERIFY(s->bucketFill(QPoint(30, 10), {}, 32, true, true, false, {}, &w.tools().pattern));
        QCOMPARE(int(s->doc().layer(0).pixelAt(24, 8).r), 255);
        QCOMPARE(int(s->doc().layer(0).pixelAt(24, 8).g), 0);
        // Pièce, « Utiliser le motif » : la sélection prend la texture du motif (Lignes diagonales), raccordée au fond
        w.setTool(Tool::Patch);
        w.tools().pattern = img::builtinPatterns()[0].items[1];
        s->doc().layer(0).pixels.fillRect({0, 0, 40, 20}, {128, 128, 128, 255});
        s->combineSelection(img::Mask::rect(40, 20, {10, 4, 16, 12}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        auto* use = w.findChild<QPushButton*>(QStringLiteral("usePattern"));
        QVERIFY(use && use->isVisible()); // la page de la Pièce est affichée dans la barre d'options
        QVERIFY(use);
        use->click();
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Pièce"));
        int low = 255, high = 0;
        for (int x = 12; x < 24; ++x) {
            low = std::min(low, int(s->doc().layer(0).pixelAt(x, 10).r));
            high = std::max(high, int(s->doc().layer(0).pixelAt(x, 10).r));
        }
        QVERIFY(high - low > 40); // les lignes du motif sont visibles
        QCOMPARE(int(s->doc().layer(0).pixelAt(2, 2).r), 128); // hors sélection : rien ne change
        // Une sélection adoucie ne peut pas devenir un motif
        s->combineSelection(img::Mask::ellipse(40, 20, 2, 2, 22, 14, true), img::Mask::Op::Replace, QStringLiteral("Ellipse de sélection"));
        QVERIFY(!s->patternFromImage());
    }

    void patternStamp()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(80, 40, false);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::PatternStamp);
        QCOMPARE(w.tools().tool, Tool::PatternStamp);
        w.tools().pattern = img::builtinPatterns()[0].items[0]; // Damier 16 px : 204 et 255
        w.tools().patternStamp.size = 30;
        w.tools().patternStamp.hardness = 1;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20.25, 20.25));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Tampon de motif"));
        // Aligné : le damier part de l'origine du document (cases de 8 px, 204 sur les cases paires)
        QCOMPARE(int(s->doc().layer(0).pixelAt(12, 12).r), 204);
        QCOMPARE(int(s->doc().layer(0).pixelAt(12, 20).r), 255);
        QCOMPARE(int(s->doc().layer(0).pixelAt(20, 20).r), 204);
        QCOMPARE(int(s->doc().layer(0).pixelAt(20, 20).a), 255);
        // Non aligné : le damier part du point cliqué
        w.tools().patternAligned = false;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(60.25, 20.25));
        QCOMPARE(int(s->doc().layer(0).pixelAt(60, 20).r), 204);
        QCOMPARE(int(s->doc().layer(0).pixelAt(68, 20).r), 255);
    }

    void quickSelection()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 300, 200}, {0, 0, 255, 255});
        d.layer(0).pixels.fillRect({100, 60, 80, 80}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 300, 200));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::QuickSelection);
        QCOMPARE(w.tools().tool, Tool::QuickSelection);
        QCOMPARE(int(w.tools().quick.brush.size), 30);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        // Un clic dans le carré le prend entier ; le mode passe ensuite à « Ajouter »
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(140.25, 100.25));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Sélection rapide"));
        QCOMPARE(d.selection().bounds(), (img::Rect{100, 60, 80, 80}));
        QCOMPARE(w.tools().quick.op, img::Mask::Op::Add);
        // Alt + clic dans le carré : retiré
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(140.25, 100.25));
        QVERIFY(!d.hasSelection() || d.selection().at(140, 100) == 0);
    }

    void selectionBrush()
    {
        MainWindow w;
        w.resize(1300, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(800, 600, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF from, QPointF to, Qt::KeyboardModifiers mods) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(from.x(), from.y()));
            for (int k = 1; k <= 10; ++k) {
                const QPointF p = from + (to - from) * k / 10.0;
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(to.x(), to.y()));
        };
        w.setTool(Tool::SelectionBrush);
        QCOMPARE(w.tools().tool, Tool::SelectionBrush);
        QCOMPARE(w.tools().selectionBrush.brush.size, 200.0f);
        auto* opacity = w.findChild<QSpinBox*>(QStringLiteral("selectionBrushOpacity"));
        QVERIFY(opacity && opacity->isVisible() && opacity->value() == 100);
        // Un trait : la sélection suit la forme, un seul état d'historique
        const int states = s->history().count();
        drag({200, 300}, {600, 300}, {});
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Pinceau de sélection"));
        QCOMPARE(d.selection().at(400, 300), uint8_t(255));
        QCOMPARE(d.selection().at(400, 450), uint8_t(0));
        // Alt à l'appui soustrait
        drag({200, 300}, {600, 300}, Qt::AltModifier);
        QCOMPARE(d.selection().at(400, 300), uint8_t(0));
        // ] agrandit la forme
        QTest::keyClick(&w, Qt::Key_BracketRight);
        QVERIFY(w.tools().selectionBrush.brush.size > 200);
    }

    void magneticLasso()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        Session* s = canvas->session();
        s->addLayer();
        QTRY_VERIFY(canvas->width() > 100);
        img::Document& d = s->doc();
        d.layer(1).pixels.fillRect({50, 50, 100, 100}, {0, 0, 0, 255}); // carré noir sur fond transparent
        s->pixelsChanged(QRect(0, 0, 200, 200));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        w.setTool(Tool::MagneticLasso);
        QCOMPARE(w.tools().tool, Tool::MagneticLasso);
        auto* width = w.findChild<QSpinBox*>(QStringLiteral("magneticWidth"));
        QVERIFY(width && width->isVisible() && width->value() == 10);
        QCOMPARE(w.findChild<QSpinBox*>(QStringLiteral("magneticFrequency"))->value(), 57);
        // ] et [ changent la largeur de détection d'un pixel
        QTest::keyClick(&w, Qt::Key_BracketRight);
        QCOMPARE(w.tools().magnetic.width, 11);
        QCOMPARE(width->value(), 11);
        QTest::keyClick(&w, Qt::Key_BracketLeft);
        QCOMPARE(w.tools().magnetic.width, 10);
        // Premier clic à 4 px du coin, puis le pointeur fait le tour du carré à 4 px de ses bords
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(46, 46));
        const std::vector<QPointF> corners{{46, 46}, {154, 46}, {154, 154}, {46, 154}, {46, 70}};
        for (size_t c = 1; c < corners.size(); ++c) {
            const QPointF a = corners[c - 1], b = corners[c];
            const int steps = static_cast<int>(QLineF(a, b).length() / 4);
            for (int k = 1; k <= steps; ++k) QTest::mouseMove(canvas, at(a.x() + (b.x() - a.x()) * k / steps, a.y() + (b.y() - a.y()) * k / steps));
        }
        // Le contour suit les bords du carré, avec des points d'ancrage posés d'eux-mêmes
        QVERIFY(canvas->magneticAnchors() > 3);
        std::vector<QPointF> outline = canvas->magneticOutline();
        outline.pop_back(); // le contour vivant finit sur le pointeur lui-même
        for (const QPointF& p : outline) {
            const double dx = std::min(std::abs(p.x() - 50), std::abs(p.x() - 150)), dy = std::min(std::abs(p.y() - 50), std::abs(p.y() - 150));
            QVERIFY2(std::min(dx, dy) <= 1.5, qPrintable(QStringLiteral("%1, %2").arg(p.x()).arg(p.y())));
        }
        // Retour arrière retire le dernier point d'ancrage
        const size_t anchors = canvas->magneticAnchors();
        QTest::keyClick(canvas, Qt::Key_Backspace);
        QCOMPARE(canvas->magneticAnchors(), anchors - 1);
        QTest::mouseMove(canvas, at(46, 72));
        // Entrée ferme le contour : la sélection est le carré
        QTest::keyClick(canvas, Qt::Key_Return);
        const img::Rect b = d.selection().bounds();
        QVERIFY2(std::abs(b.x - 50) <= 1 && std::abs(b.y - 50) <= 1 && std::abs(b.right() - 150) <= 1 && std::abs(b.bottom() - 150) <= 1,
                 qPrintable(QStringLiteral("%1 %2 %3 %4").arg(b.x).arg(b.y).arg(b.w).arg(b.h)));
        QVERIFY(d.selection().at(100, 100) == 255 && d.selection().at(30, 30) == 0);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Lasso magnétique"));
        // Échap abandonne un contour ouvert
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 20));
        QVERIFY(!canvas->magneticOutline().empty());
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(canvas->magneticOutline().empty());
    }

    void noteTool()
    {
        MainWindow w;
        w.confirmNotes_ = true;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::Note);
        w.tools().noteAuthor = QStringLiteral("Alice");
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        // Un clic pose une note jaune pâle, la choisit et ouvre le panneau Annotations
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(40, 40));
        QCOMPARE(s->doc().notes.size(), size_t(1));
        QCOMPARE(s->doc().notes[0].color, (img::Rgba8{255, 255, 130, 255}));
        QCOMPARE(QString::fromStdString(s->doc().notes[0].author), QStringLiteral("Alice"));
        QCOMPARE(s->selectedNote(), 0);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Nouvelle annotation"));
        auto* panel = qobject_cast<NotesPanel*>(w.panel(QStringLiteral("notes")));
        QVERIFY(panel);
        QTRY_VERIFY(panel->isVisible());
        // Le texte tapé va à la note (un état d'historique)
        panel->editor()->setPlainText(QStringLiteral("Retoucher le ciel"));
        panel->flush();
        QCOMPARE(QString::fromStdString(s->doc().notes[0].text), QStringLiteral("Retoucher le ciel"));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Modifier l'annotation"));
        // Deuxième note ; le panneau passe de l'une à l'autre
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(150, 100));
        QCOMPARE(s->doc().notes.size(), size_t(2));
        QCOMPARE(panel->counter(), QStringLiteral("2 / 2"));
        QVERIFY(panel->editor()->toPlainText().isEmpty());
        // Un clic sur l'icône de la première la choisit ; un glisser la déplace
        const QPoint icon = at(40, 40) + QPoint(6, 8);
        QTest::mousePress(canvas, Qt::LeftButton, {}, icon);
        QCOMPARE(s->selectedNote(), 0);
        QCOMPARE(panel->editor()->toPlainText(), QStringLiteral("Retoucher le ciel"));
        const QPoint to = icon + QPoint(30, 20);
        QMouseEvent move(QEvent::MouseMove, QPointF(to), canvas->mapToGlobal(QPointF(to)), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(canvas, &move);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        QVERIFY(s->doc().notes[0].position.x > 45);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Déplacer l'annotation"));
        // Annuler rend la position ; le fichier natif garde les notes
        s->undo();
        QVERIFY(std::abs(s->doc().notes[0].position.x - 40) < 1);
        img::Document back;
        std::string error;
        const std::vector<uint8_t> bytes = img::encodeDocument(s->doc());
        QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), back, error));
        QCOMPARE(back.notes.size(), size_t(2));
        QCOMPARE(QString::fromStdString(back.notes[0].text), QStringLiteral("Retoucher le ciel"));
        // Menu du clic droit sur une note : Ouvrir, Fermer, Supprimer l'annotation, Supprimer toutes les annotations
        {
            const auto items = w.canvasContextItems({45, 47});
            QStringList labels;
            for (const auto& it : items) labels << it.label;
            QCOMPARE(labels, (QStringList{QStringLiteral("Ouvrir l'annotation"), QStringLiteral("Fermer l'annotation"),
                                          QStringLiteral("Supprimer l'annotation"), QStringLiteral("Supprimer toutes les annotations")}));
            QVERIFY(items[0].enabled && items[2].enabled);
            // Hors d'une note : seulement « Supprimer toutes les annotations »
            const auto away = w.canvasContextItems({250, 20});
            QVERIFY(!away[0].enabled && !away[2].enabled && away[3].enabled);
        }
        // Suppr sur la note choisie (outil Annotation) : la question de Photoshop, Non garde la note, Oui la supprime ;
        // les pixels ne bougent pas, même avec une sélection
        w.confirmNotes_ = false;
        QSettings().remove(QStringLiteral("dialogs/deleteNoteSkip"));
        s->selectAll();
        s->selectNote(1);
        QTimer::singleShot(0, [] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box && box->objectName() == QStringLiteral("deleteNoteBox"));
            box->button(QMessageBox::No)->click();
        });
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Backspace);
        QCOMPARE(s->doc().notes.size(), size_t(2));
        QTimer::singleShot(0, [] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            box->checkBox()->setChecked(true); // Ne plus afficher
            box->button(QMessageBox::Yes)->click();
        });
        w.command(QStringLiteral("edit.clear"))->trigger(); // Suppr passe par Edition › Effacer
        QCOMPARE(s->doc().notes.size(), size_t(1));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Supprimer l'annotation"));
        QCOMPARE(s->selectedNote(), -1);
        QVERIFY(QSettings().value(QStringLiteral("dialogs/deleteNoteSkip")).toBool());
        s->undo();
        QCOMPARE(s->doc().notes.size(), size_t(2));
        QSettings().remove(QStringLiteral("dialogs/deleteNoteSkip"));
        w.confirmNotes_ = true;
        s->deselect();
        // Effacer tout (confirmé) ; Affichage › Afficher › Annotations et Fenêtre › Annotations sont actifs
        auto* clear = w.findChild<QPushButton*>(QStringLiteral("notesClearAll"));
        QVERIFY(clear && clear->isVisible());
        clear->click();
        QVERIFY(s->doc().notes.empty());
        QVERIFY(w.command(QStringLiteral("view.show.notes"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("window.panel.notes"))->isEnabled());
    }

    void countTool()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::Count);
        QCOMPARE(w.tools().tool, Tool::Count);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        // Deux clics : deux repères dans « Groupe de comptage 1 », chacun un état d'historique
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 20));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(60, 40));
        QCOMPARE(s->countTotal(), 2);
        QCOMPARE(QString::fromStdString(s->doc().countGroups[0].name), QStringLiteral("Groupe de comptage 1"));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Ajouter un objet de comptage"));
        auto* total = w.findChild<QLabel*>(QStringLiteral("countTotal"));
        QVERIFY(total && total->text() == QStringLiteral("Nombre : 2"));
        // Glisser un repère le déplace ; Alt + clic le supprime ; annuler le rend
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(60, 40));
        QMouseEvent move(QEvent::MouseMove, QPointF(at(80, 50)), canvas->mapToGlobal(QPointF(at(80, 50))), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(canvas, &move);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(80, 50));
        QVERIFY(std::abs(s->doc().countGroups[0].points[1].x - 80) < 1);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Déplacer un objet de comptage"));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(20, 20));
        QCOMPARE(s->countTotal(), 1);
        s->undo();
        QCOMPARE(s->countTotal(), 2);
        // Nouveau groupe : couleur suivante de Photoshop ; Effacer ne vide que le groupe actif
        s->newCountGroup(QStringLiteral("Arbres"));
        QCOMPARE(s->doc().activeCountGroup, 1);
        QCOMPARE(s->doc().countGroups[1].color, (img::Rgba8{0, 153, 255, 255}));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(100, 60));
        QCOMPARE(s->countTotal(), 3);
        s->clearCount();
        QCOMPARE(s->countTotal(), 2);
        // Enregistré dans le fichier natif
        img::Document back;
        std::string error;
        const std::vector<uint8_t> bytes = img::encodeDocument(s->doc());
        QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), back, error));
        QCOMPARE(back.countGroups.size(), size_t(2));
        QCOMPARE(QString::fromStdString(back.countGroups[1].name), QStringLiteral("Arbres"));
        QCOMPARE(back.countGroups[0].points.size(), size_t(2));
        // « Renommer… » au bout de la liste des groupes : un état d'historique, la liste garde le groupe choisi
        auto* groups = w.findChild<QComboBox*>(QStringLiteral("countGroup"));
        QVERIFY(groups && groups->itemText(groups->count() - 1) == QStringLiteral("Renommer..."));
        QTimer::singleShot(0, [] {
            auto* d = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            d->setTextValue(QStringLiteral("Forêt"));
            d->accept();
        });
        emit groups->activated(groups->count() - 1);
        QCOMPARE(QString::fromStdString(s->doc().countGroups[1].name), QStringLiteral("Forêt"));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Renommer le groupe de comptage"));
        QCOMPARE(groups->currentIndex(), 1);
        // Enregistrer les mesures sans sélection ni règle : le comptage
        QVERIFY(w.recordMeasurements());
        QCOMPARE(std::get<std::string>(w.measurementLog().rows.back().values.at(img::DataPoint::Label)).rfind("Comptage ", 0), size_t(0));
        QCOMPARE(std::get<double>(w.measurementLog().rows.back().values.at(img::DataPoint::Count)), 2.0);
        // Affichage › Afficher › Comptage est une commande à cocher, active
        QAction* show = w.command(QStringLiteral("view.show.count"));
        QVERIFY(show && show->isEnabled() && show->isCheckable() && show->isChecked());
        show->trigger();
        QVERIFY(!show->isChecked());
        show->trigger();
    }

    // Affichage › Symétrie axe horizontal : la vue en miroir, coché par document ; un clic peint au point vu sous le
    // pointeur ; les pixels ne bougent pas
    // Réglages des outils gardés d'un lancement à l'autre : formes (avec dynamiques et pointe échantillonnée),
    // couleurs, outil actif
    void toolSettingsKept()
    {
        ToolState t;
        t.tool = Tool::Eraser;
        t.foreground = QColor(12, 34, 56);
        t.background = QColor(200, 100, 50);
        t.brush.size = 77;
        t.brush.hardness = 0.25f;
        t.brush.mode = img::BlendMode::Multiply;
        t.brush.smoothing.amount = 0.4f;
        t.brush.shapeDynamics.enabled = true;
        t.brush.shapeDynamics.size.control = img::BrushControl::Fade;
        t.brush.shapeDynamics.size.fadeSteps = 40;
        t.brush.scattering.count = 3;
        std::vector<float> amount(9, 0.0f);
        amount[4] = 1;
        t.brush.tip = img::makeBrushTip(amount, 3, 3);
        t.pencil.size = 5;
        t.eraserMode = EraserMode::Block;
        t.clone.aligned = false;
        t.wand.tolerance = 77;
        QSettings settings;
        saveToolSettings(settings, t);
        ToolState back;
        loadToolSettings(settings, back);
        QCOMPARE(back.tool, Tool::Eraser);
        QCOMPARE(back.foreground, QColor(12, 34, 56));
        QCOMPARE(back.background, QColor(200, 100, 50));
        QCOMPARE(back.brush.size, 77.0f);
        QCOMPARE(back.brush.hardness, 0.25f);
        QCOMPARE(back.brush.mode, img::BlendMode::Multiply);
        QCOMPARE(back.brush.smoothing.amount, 0.4f);
        QVERIFY(back.brush.shapeDynamics.enabled && back.brush.shapeDynamics.size.control == img::BrushControl::Fade &&
                back.brush.shapeDynamics.size.fadeSteps == 40);
        QCOMPARE(back.brush.scattering.count, 3);
        QVERIFY(back.brush.tip && back.brush.tip->width == 1 && back.brush.tip->data == std::vector<uint8_t>{255});
        QCOMPARE(back.pencil.size, 5.0f);
        QCOMPARE(back.eraserMode, EraserMode::Block);
        QVERIFY(!back.clone.aligned);
        QCOMPARE(back.wand.tolerance, 77);
        // Par la fenêtre : fermée avec un pinceau de 61 px, la suivante le retrouve
        MainWindow::keepToolSettings = true;
        {
            MainWindow w;
            w.tools().brush.size = 61;
            w.close();
        }
        {
            MainWindow w;
            QCOMPARE(w.tools().brush.size, 61.0f);
            w.close();
        }
        MainWindow::keepToolSettings = false;
        settings.remove(QStringLiteral("tools"));
    }

    // Outils prédéfinis : créer (nom, « Inclure la couleur »), choisir depuis un autre outil (outil, forme et couleur
    // reviennent), « Outil actif seulement », renommer, supprimer ; le sélecteur de la barre d'options
    void toolPresets()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto& lib = ToolPresetLibrary::instance();
        while (!lib.presets().empty()) lib.remove(0);
        w.setTool(Tool::Brush);
        w.tools().brush.size = 33;
        w.tools().brush.hardness = 0.2f;
        w.tools().foreground = QColor(10, 200, 30);
        w.toolPresetName_ = QStringLiteral("Vert doux");
        w.toolPresetColor_ = true;
        w.createToolPreset();
        QCOMPARE(lib.presets().size(), size_t(1));
        QCOMPARE(lib.presets()[0].tool, Tool::Brush);
        QVERIFY(lib.presets()[0].color && *lib.presets()[0].color == QColor(10, 200, 30));
        // Un outil prédéfini de la baguette, sans couleur (la baguette ne peint pas)
        w.setTool(Tool::MagicWand);
        w.tools().wand.tolerance = 90;
        w.toolPresetName_ = QStringLiteral("Baguette large");
        w.createToolPreset();
        QVERIFY(!lib.presets()[1].color);
        // Changer les réglages puis choisir « Vert doux » : outil, forme et couleur reviennent
        w.tools().brush.size = 5;
        w.tools().foreground = Qt::black;
        w.chooseToolPreset(0);
        QCOMPARE(w.tools().tool, Tool::Brush);
        QCOMPARE(w.tools().brush.size, 33.0f);
        QCOMPARE(w.tools().brush.hardness, 0.2f);
        QCOMPARE(w.tools().foreground, QColor(10, 200, 30));
        w.tools().wand.tolerance = 10;
        w.chooseToolPreset(1);
        QCOMPARE(w.tools().tool, Tool::MagicWand);
        QCOMPARE(w.tools().wand.tolerance, 90);
        // Le panneau : tous les outils prédéfinis ; « Outil actif seulement » ne garde que ceux de la baguette
        ToolPresetList* panel = nullptr;
        for (QWidget* widget : QApplication::allWidgets())
            if (auto* l = qobject_cast<ToolPresetList*>(widget); l && widget->objectName() == QStringLiteral("toolPresetsPanel")) panel = l;
        QVERIFY(panel);
        QCOMPARE(panel->list()->count(), 2);
        panel->currentOnly()->setChecked(true);
        QCOMPARE(panel->list()->count(), 1);
        QCOMPARE(panel->list()->item(0)->text(), QStringLiteral("Baguette large"));
        panel->currentOnly()->setChecked(false);
        // Renommer dans la liste
        panel->list()->item(1)->setText(QStringLiteral("Baguette 90"));
        QCOMPARE(lib.presets()[1].name, QStringLiteral("Baguette 90"));
        // Un clic dans le panneau choisit l'outil prédéfini
        QListWidgetItem* first = panel->list()->item(0);
        emit panel->list()->itemClicked(first);
        QCOMPARE(w.tools().tool, Tool::Brush);
        // Le sélecteur de la barre d'options : actif, avec sa liste
        auto* picker = w.findChild<QToolButton*>(QStringLiteral("toolPresetPicker"));
        QVERIFY(picker && picker->isEnabled() && picker->menu());
        // Son bouton Supprimer, caché, a un parent (sans quoi il n'était jamais détruit)
        auto* pickerList = qobject_cast<QWidgetAction*>(picker->menu()->actions().value(0));
        QVERIFY(pickerList && pickerList->defaultWidget());
        auto* hiddenDelete = pickerList->defaultWidget()->findChild<QToolButton*>(QStringLiteral("toolPresetDelete"));
        QVERIFY(hiddenDelete && hiddenDelete->isHidden());
        // Gardés d'une séance à l'autre
        QCOMPARE(QSettings().value(QStringLiteral("toolPresets/list")).toList().size(), 2);
        // Supprimer
        panel->list()->setCurrentRow(0);
        panel->findChild<QToolButton*>(QStringLiteral("toolPresetDelete"))->click();
        QCOMPARE(lib.presets().size(), size_t(1));
        QCOMPARE(panel->list()->count(), 1);
        while (!lib.presets().empty()) lib.remove(0);
        w.close();
    }

    // Panneau Touches de modification : Alt coché, un clic du Tampon de duplication pose le point source
    void modifierKeysPanel()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        QAction* open = w.command(QStringLiteral("window.panel.modifierKeys"));
        QVERIFY(open && open->isEnabled());
        open->trigger();
        ModifierKeysPanel* panel = nullptr;
        for (QWidget* widget : QApplication::allWidgets())
            if (auto* p = qobject_cast<ModifierKeysPanel*>(widget)) panel = p;
        QVERIFY(panel);
        QTRY_VERIFY(panel->isVisible());
        w.setTool(Tool::CloneStamp);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        panel->findChild<QToolButton*>(QStringLiteral("modifierAlt"))->click();
        QCOMPARE(panel->latched(), Qt::KeyboardModifiers(Qt::AltModifier));
        const int states = canvas->session()->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 30));
        QVERIFY(w.tools().clone.slot().source && std::abs(w.tools().clone.slot().source->x() - 20) < 1);
        QCOMPARE(canvas->session()->history().count(), states); // rien n'est peint
        // Relâché : le clic suivant duplique
        panel->findChild<QToolButton*>(QStringLiteral("modifierAlt"))->click();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(60, 30));
        QCOMPARE(canvas->session()->history().count(), states + 1);
        canvas->session()->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Barre d'options : « Toujours utiliser la pression pour l'opacité » est actif et règle la forme de l'outil
    void pressureOpacityButton()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        for (const Tool tool : {Tool::Brush, Tool::Pencil, Tool::CloneStamp}) {
            w.setTool(tool);
            QToolButton* b = nullptr;
            for (auto* x : w.findChildren<QToolButton*>(QStringLiteral("pressureOpacity")))
                if (x->isVisible()) b = x;
            QVERIFY(b && b->isEnabled() && b->isCheckable() && !b->isChecked());
            b->click();
            QVERIFY(w.tools().activeBrush().pressureOpacity);
            b->click();
            QVERIFY(!w.tools().activeBrush().pressureOpacity);
        }
        w.close();
    }

    void flipView()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 50, 100}, {200, 0, 0, 255}); // rouge à gauche
        s->notifyPixels(QRect(0, 0, 200, 100));
        QAction* flip = w.command(QStringLiteral("view.flipHorizontal"));
        QVERIFY(flip && flip->isEnabled() && flip->isCheckable() && !flip->isChecked());
        // Avant : le rouge est à gauche de l'écran ; après : à droite
        const auto shown = [&](double x) { return canvas->grab().toImage().pixelColor(canvas->fromDoc({x, 50}).toPoint()); };
        QCOMPARE(shown(10).red(), 200);
        flip->trigger();
        QVERIFY(flip->isChecked() && canvas->viewFlipped());
        const QPointF left = canvas->fromDoc({10, 50}); // sans la symétrie
        const QPointF mirrored(canvas->width() - left.x(), left.y());
        QCOMPARE(canvas->grab().toImage().pixelColor(mirrored.toPoint()).red(), 200);
        QCOMPARE(d.layer(0).pixels.pixel(10, 50), (img::Rgba8{200, 0, 0, 255})); // les pixels ne changent pas
        // Un clic à l'écran à l'endroit miroir peint le point (190, 50) du document
        s->addLayer();
        w.setTool(Tool::Brush);
        w.tools().brush.smoothing.amount = 0;
        w.tools().brush.size = 4;
        w.tools().foreground = QColor(0, 0, 255);
        const QPointF right = canvas->fromDoc({190, 50});
        QTest::mouseClick(canvas, Qt::LeftButton, {}, QPoint(int(canvas->width() - right.x()), int(right.y())));
        QVERIFY(d.layer(1).pixels.pixel(190, 50).a > 200);
        QCOMPARE(d.layer(1).pixels.pixel(10, 50).a, 0);
        // Une vue par document : un autre document n'est pas en miroir
        CanvasWidget* other = w.newDocument(50, 50, true);
        QVERIFY(!other->viewFlipped() && !flip->isChecked());
        for (CanvasWidget* c : {canvas, other}) c->session()->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    void rotateView()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::RotateView);
        // Glisser d'un quart de tour autour du centre (sens horaire)
        const QPointF c = QRectF(canvas->rect()).center();
        QTest::mousePress(canvas, Qt::LeftButton, {}, (c + QPointF(100, 0)).toPoint());
        QTest::mouseMove(canvas, (c + QPointF(70, 70)).toPoint());
        QTest::mouseMove(canvas, (c + QPointF(0, 100)).toPoint());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, (c + QPointF(0, 100)).toPoint());
        QVERIFY(std::abs(canvas->viewAngle() - 90) < 1.5);
        // Maj : par pas de 15°
        QTest::mousePress(canvas, Qt::LeftButton, {}, (c + QPointF(100, 0)).toPoint());
        {
            // QTest::mouseMove ne transmet pas les touches de modification
            const QPointF at = c + QPointF(100, 18);
            QMouseEvent move(QEvent::MouseMove, at, canvas->mapToGlobal(at), Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
            QApplication::sendEvent(canvas, &move);
        }
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::ShiftModifier, (c + QPointF(100, 18)).toPoint());
        QCOMPARE(canvas->viewAngle(), 105.0);
        // Le champ de la barre d'options suit, et le règle
        auto* angle = w.findChild<QDoubleSpinBox*>(QStringLiteral("viewAngle"));
        QVERIFY(angle);
        QCOMPARE(angle->value(), 105.0);
        angle->setValue(90);
        QCOMPARE(canvas->viewAngle(), 90.0);
        // Un clic à l'écran touche le bon pixel du document malgré la rotation
        w.setTool(Tool::Pencil);
        w.tools().foreground = Qt::red;

        const QPoint screen = canvas->viewRotation().map(canvas->fromDoc({30.5, 20.5})).toPoint();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, screen);
        // (la position de l'écran est arrondie au pixel : à un pixel près)
        const QImage painted = s->render();
        bool near = false;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) near = near || painted.pixelColor(30 + dx, 20 + dy) == QColor(Qt::red);
        QVERIFY(near);
        QCOMPARE(painted.pixelColor(170, 80), QColor(Qt::white));
        // Échap avec l'outil : retour à l'affichage droit
        w.setTool(Tool::RotateView);
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Escape);
        QCOMPARE(canvas->viewAngle(), 0.0);
    }

    void contentAwareFill()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(160, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 160, 100}, {60, 90, 200, 255});
        d.layer(0).pixels.fillRect({70, 40, 10, 10}, {255, 255, 0, 255});
        s->notifyPixels(QRect(0, 0, 160, 100));
        s->commit(QStringLiteral("Pinceau"));
        s->combineSelection(img::Mask::rect(160, 100, {68, 38, 14, 14}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        // Remplir › Contenu pris en compte
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* contents = dlg->findChild<QComboBox*>();
            contents->setCurrentIndex(contents->findText(QStringLiteral("Contenu pris en compte")));
            dlg->accept();
        });
        w.command(QStringLiteral("edit.fill"))->trigger();
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Remplir"));
        const img::Rgba8 p = d.layer(0).pixels.pixel(75, 45);
        QVERIFY(std::abs(p.r - 60) <= 4 && std::abs(p.b - 200) <= 4);
    }

    void removeTool()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 140, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 200, 140}, {200, 180, 120, 255});
        d.layer(0).pixels.fillRect({96, 40, 6, 60}, {20, 20, 20, 255}); // un poteau
        s->notifyPixels(QRect(0, 0, 200, 140));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::Remove);
        w.tools().remove.brush.size = 14;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(99, 38));
        for (int y = 45; y <= 102; y += 5) QTest::mouseMove(canvas, at(99, y));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(99, 102));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Outil Supprimer"));
        const img::Rgba8 p = d.layer(0).pixels.pixel(99, 70);
        QVERIFY(std::abs(p.r - 200) <= 6 && std::abs(p.b - 120) <= 6);
        // Hors du trait, rien n'a changé
        QVERIFY(d.layer(0).pixels.pixel(10, 10) == (img::Rgba8{200, 180, 120, 255}));
    }

    void contentAwareMove()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 120, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 200, 120}, {90, 140, 90, 255});
        d.layer(0).pixels.fillRect({40, 50, 10, 10}, {250, 20, 20, 255});
        s->notifyPixels(QRect(0, 0, 200, 120));
        s->commit(QStringLiteral("Pinceau"));
        s->combineSelection(img::Mask::rect(200, 120, {36, 46, 18, 18}), img::Mask::Op::Replace, QStringLiteral("Lasso"));
        w.setTool(Tool::ContentAwareMove);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(45, 55));
        QTest::mouseMove(canvas, at(95, 55));
        QTest::mouseMove(canvas, at(145, 55));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(145, 55));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Déplacement basé sur le contenu"));
        // La tache est partie de sa place, elle est à l'endroit visé, la sélection l'a suivie
        QVERIFY(std::abs(d.layer(0).pixels.pixel(45, 55).r - 90) <= 6);
        QVERIFY(d.layer(0).pixels.pixel(145, 55).r > 200);
        QVERIFY(d.selection().at(145, 55) > 0 && d.selection().at(45, 55) == 0);
        s->undo();
        // Etendre : la tache reste aussi à sa place
        w.tools().patch.extend = true;
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(45, 55));
        QTest::mouseMove(canvas, at(145, 55));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(145, 55));
        QVERIFY(d.layer(0).pixels.pixel(45, 55).r > 200 && d.layer(0).pixels.pixel(145, 55).r > 200);
    }

    void patchTool()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(160, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 160, 100}, {90, 140, 90, 255});
        d.layer(0).pixels.fillRect({30, 40, 8, 8}, {250, 20, 20, 255});
        s->notifyPixels(QRect(0, 0, 160, 100));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::Patch);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        // Hors sélection : un tracé au lasso
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(24, 34));
        QTest::mouseMove(canvas, at(44, 34));
        QTest::mouseMove(canvas, at(44, 54));
        QTest::mouseMove(canvas, at(24, 54));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(24, 54));
        QVERIFY(d.hasSelection() && d.selection().at(34, 44) > 0);
        // Glisser la sélection vers le fond : la tache disparaît
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(34, 44));
        QTest::mouseMove(canvas, at(64, 44));
        QTest::mouseMove(canvas, at(94, 44));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(94, 44));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Sélection de la pièce"));
        QVERIFY(std::abs(d.layer(0).pixels.pixel(34, 44).r - 90) <= 6);
    }

    // Panneau Source de duplication : cinq sources, décalage montré, largeur, symétrie, incrustation, et « Ignorer
    // les calques de réglage »
    void cloneSourcePanel()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        // Bandes : rouge (0-20), bleu (20-30), vert (30-40), blanc ensuite
        d.layer(0).pixels.fillRect({0, 0, 20, 60}, {200, 0, 0, 255});
        d.layer(0).pixels.fillRect({20, 0, 10, 60}, {0, 0, 200, 255});
        d.layer(0).pixels.fillRect({30, 0, 10, 60}, {0, 200, 0, 255});
        s->notifyPixels(QRect(0, 0, 100, 60));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::CloneStamp);
        CloneSettings& c = w.tools().clone;
        c.brush.size = 4;
        c.brush.hardness = 1;
        c.brush.smoothing.amount = 0;
        c.aligned = false;
        // Le panneau s'ouvre par le bouton de la barre d'options
        CloneSourcePanel* panel = nullptr; // panneau flottant : hors des enfants de la fenêtre
        for (QWidget* widget : QApplication::allWidgets())
            if (auto* p = qobject_cast<CloneSourcePanel*>(widget)) panel = p;
        QVERIFY(panel);
        QToolButton* toggle = nullptr;
        for (auto* b : w.findChildren<QToolButton*>(QStringLiteral("cloneSourceToggle")))
            if (b->isVisible()) toggle = b;
        QVERIFY(toggle);
        toggle->click();
        QTRY_VERIFY(panel->isVisible());
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto px = [&](int x) { return d.layer(0).pixels.pixel(x, 30); };
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) panel->window()->grab().save(shots + QStringLiteral("/source-duplication.png"));
        // Source 1 au bord rouge-bleu ; le panneau montre le document et le calque
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(20, 30));
        auto* name = panel->findChild<QLabel*>(QStringLiteral("cloneSourceName"));
        QVERIFY(name->text().contains(QStringLiteral("Arrière-plan")));
        // Sans transformation : un trait de 70 à 84 lit la source 14 pixels plus loin, en 34 (vert)
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(70, 30));
        QTest::mouseMove(canvas, at(84, 30));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(84, 30));
        QCOMPARE(px(84), (img::Rgba8{0, 200, 0, 255}));
        // Le décalage montré est source − destination
        QCOMPARE(panel->findChild<QDoubleSpinBox*>(QStringLiteral("cloneOffsetX"))->value(), -50.0);
        s->undo();
        // L à 200 % : la source est lue deux fois moins loin ; en +14, on lit 27 (bleu)
        panel->findChild<QDoubleSpinBox*>(QStringLiteral("cloneWidth"))->setValue(200);
        QCOMPARE(c.slot().width, 200.0);
        c.slot().source = QPointF(20, 30);
        img::Rgba8 got{};
        {
            // Le trait part de 70 et va jusqu'à 84 : le pixel 84 est lu en 20 + (84,5 − 70) / 2
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(70, 30));
            QTest::mouseMove(canvas, at(84, 30));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(84, 30));
            got = px(84);
        }
        QCOMPARE(got, (img::Rgba8{0, 0, 200, 255}));
        s->undo();
        // Réinitialiser la transformation, puis Retourner horizontalement : à gauche du départ, on lit à droite de la source
        panel->findChild<QToolButton*>(QStringLiteral("cloneReset"))->click();
        QCOMPARE(c.slot().width, 100.0);
        panel->findChild<QToolButton*>(QStringLiteral("cloneFlipH"))->click();
        QVERIFY(c.slot().flipH);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(70, 30));
        QTest::mouseMove(canvas, at(64, 30));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(64, 30));
        QCOMPARE(px(64), (img::Rgba8{0, 0, 200, 255})); // 20 + (70 − 63,5) = 26,5 : bleu
        s->undo();
        panel->findChild<QToolButton*>(QStringLiteral("cloneReset"))->click();
        // Source 2 : pas de point source, le trait est refusé ; retour à la source 1
        panel->findChild<QToolButton*>(QStringLiteral("cloneSource2"))->click();
        QCOMPARE(c.active, 1);
        const int states = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(84, 30));
        QCOMPARE(s->history().count(), states);
        panel->findChild<QToolButton*>(QStringLiteral("cloneSource1"))->click();
        QCOMPARE(c.active, 0);
        // Incrustation sur toute la vue (non écrêtée) : la vue change sous le pointeur
        c.overlay.clipped = false;
        QTest::mouseMove(canvas, at(84, 30));
        QEnterEvent enter(QPointF(at(84, 30)), QPointF(at(84, 30)), QPointF(canvas->mapToGlobal(at(84, 30))));
        QApplication::sendEvent(canvas, &enter);
        const QImage withOverlay = canvas->grab().toImage();
        c.overlay.show = false;
        canvas->update();
        const QImage without = canvas->grab().toImage();
        QVERIFY(withOverlay != without);
        c.overlay.show = true;
        c.overlay.clipped = true;
        // Ignorer les calques de réglage : sous un Négatif, avec « Tous les calques », le rouge reste rouge
        {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, [timer] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                timer->stop();
                timer->deleteLater();
                dlg->accept();
            });
            timer->start(10);
        }
        w.command(QStringLiteral("layer.newAdjustmentLayer.invert"))->trigger();
        QCOMPARE(d.layerCount(), 2);
        s->setActiveLayer(0);
        c.sample = CloneSample::All;
        c.ignoreAdjustments = true;
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(10, 30));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(90, 30));
        QCOMPARE(px(90), (img::Rgba8{200, 0, 0, 255}));
        c.ignoreAdjustments = false;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(90, 50));
        QCOMPARE(d.layer(0).pixels.pixel(90, 50), (img::Rgba8{55, 255, 255, 255}));
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    void cloneStamp()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 20, 60}, {200, 40, 40, 255}); // bande rouge à gauche
        s->notifyPixels(QRect(0, 0, 100, 60));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::CloneStamp);
        w.tools().clone.brush.size = 10;
        w.tools().clone.brush.hardness = 1;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        // Sans point source : refusé
        const int states = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(60, 30));
        QCOMPARE(s->history().count(), states);
        // Alt + clic dans le rouge, puis un trait dans le blanc : le rouge y est dupliqué
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(10, 30));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(60, 30));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Tampon de duplication"));
        QVERIFY(d.layer(0).pixels.pixel(60, 30) == (img::Rgba8{200, 40, 40, 255}));
        // Aligné : le décalage est gardé ; à 70, la source est en 20 (blanc)
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(70, 30));
        QVERIFY(d.layer(0).pixels.pixel(70, 30) == (img::Rgba8{255, 255, 255, 255}));
        s->undo();
        // Non aligné : chaque trait repart du point source
        w.tools().clone.aligned = false;
        w.tools().clone.slot().offset.reset();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(80, 30));
        QVERIFY(d.layer(0).pixels.pixel(80, 30) == (img::Rgba8{200, 40, 40, 255}));
        // Tous les calques : un calque vide au-dessus duplique l'image fusionnée
        s->addLayer();
        w.tools().clone.sample = CloneSample::All;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 10));
        QVERIFY(d.layer(1).pixels.pixel(50, 10) == (img::Rgba8{200, 40, 40, 255}));
        // Calque actif : rien à dupliquer depuis le calque vide
        w.tools().clone.sample = CloneSample::Current;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 50));
        QCOMPARE(d.layer(1).pixels.pixel(50, 50).a, uint8_t(0));
    }

    void historyBrush()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true); // arrière-plan blanc : l'instantané d'ouverture
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 100, 60}, {0, 0, 255, 255});
        s->notifyPixels(QRect(0, 0, 100, 60));
        s->commit(QStringLiteral("Pinceau"));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        w.setTool(Tool::HistoryBrush);
        w.tools().historyBrush.size = 10;
        w.tools().historyBrush.hardness = 1;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 30));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Forme d'historique"));
        QVERIFY(d.layer(0).pixels.pixel(50, 30) == (img::Rgba8{255, 255, 255, 255}));
        QVERIFY(d.layer(0).pixels.pixel(10, 30) == (img::Rgba8{0, 0, 255, 255}));
        // Un calque ajouté depuis n'existe pas dans l'instantané : refusé
        s->addLayer();
        const int states = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 30));
        QCOMPARE(s->history().count(), states);
        s->undo();
        // Gomme avec « Effacer de l'historique »
        w.setTool(Tool::Eraser);
        w.tools().eraser.size = 10;
        w.tools().eraser.hardness = 1;
        w.tools().eraseToHistory = true;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 30));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Gomme"));
        QVERIFY(d.layer(0).pixels.pixel(20, 30) == (img::Rgba8{255, 255, 255, 255}));
        w.tools().eraseToHistory = false;
    }

    void pathTools()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(a.x(), a.y()));
            for (int i = 1; i <= 6; ++i) {
                const QPointF p = a + (b - a) * i / 6;
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton,
                                 mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(b.x(), b.y()));
        };
        const auto click = [&](double x, double y, Qt::KeyboardModifiers mods = {}) { QTest::mouseClick(canvas, Qt::LeftButton, mods, at(x, y)); };
        // P donne la Plume ; quatre points (le troisième tiré : lisse), puis un clic sur le premier ferme le tracé
        QTest::keyClick(&w, Qt::Key_P);
        QCOMPARE(w.tools().tool, Tool::Pen);
        click(40, 40);
        QCOMPARE(s->paths().size(), size_t(1));
        QVERIFY(s->paths()[0].work);
        QCOMPARE(QString::fromStdString(s->paths()[0].name), QStringLiteral("Tracé de travail"));
        click(160, 40);
        drag({160, 160}, {180, 160});
        click(40, 160);
        click(40, 40);
        const img::Subpath& sub = s->paths()[0].path.subpaths.at(0);
        QVERIFY(sub.closed);
        QCOMPARE(sub.knots.size(), size_t(4));
        QVERIFY(sub.knots[2].smooth && std::abs(sub.knots[2].out.x - 180) < 1 && std::abs(sub.knots[2].in.x - 140) < 1);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Fermer le tracé"));
        QCOMPARE(canvas->penSubpath(), -1);
        // Le panneau Tracés montre le tracé de travail, en italique
        auto* panel = qobject_cast<PathsPanel*>(w.panel(QStringLiteral("paths")));
        QVERIFY(panel);
        QCOMPARE(panel->list()->count(), 1);
        QVERIFY(panel->list()->item(0)->font().italic());
        // Récupérer le tracé comme sélection, Remplir, Contour du tracé
        panel->findChild<QToolButton*>(QStringLiteral("pathSelection"))->click();
        QVERIFY(d.hasSelection() && d.selection().at(100, 100) == 255 && d.selection().at(10, 10) == 0);
        s->deselect(); // pas de sélection pour remplir tout le tracé
        w.tools().foreground = Qt::red;
        panel->findChild<QToolButton*>(QStringLiteral("pathFill"))->click();
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Remplir le tracé"));
        QVERIFY(d.layer(0).pixels.pixel(100, 100) == (img::Rgba8{255, 0, 0, 255}));
        QVERIFY(d.layer(0).pixels.pixel(10, 10) == (img::Rgba8{255, 255, 255, 255}));
        w.tools().foreground = Qt::blue;
        w.tools().brush.size = 5;
        panel->findChild<QToolButton*>(QStringLiteral("pathStroke"))->click();
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Contour du tracé"));
        QVERIFY(d.layer(0).pixels.pixel(100, 40).b > 200 && d.layer(0).pixels.pixel(100, 40).r < 60);
        // Enregistrer le tracé : il n'est plus en italique
        s->savePath(0, QStringLiteral("Tracé 1"));
        QVERIFY(!s->paths()[0].work);
        QVERIFY(!panel->list()->item(0)->font().italic());
        // Sélection directe : un ancrage tiré
        QTest::keyClick(&w, Qt::Key_A);
        w.setTool(Tool::DirectSelection);
        drag({40, 160}, {20, 180});
        const auto& k3 = s->paths()[0].path.subpaths[0].knots[3].anchor;
        QVERIFY(std::abs(k3.x - 20) < 1 && std::abs(k3.y - 180) < 1);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Faire glisser le point d'ancrage"));
        // Sélection de tracé : tout le sous-tracé se déplace ; Suppr l'efface
        w.setTool(Tool::PathSelection);
        drag({100, 40}, {110, 40});
        QVERIFY(std::abs(s->paths()[0].path.subpaths[0].knots[0].anchor.x - 50) < 1);
        QCOMPARE(canvas->pathSelection().size(), size_t(4));
        // Suppression puis ajout de point d'ancrage
        w.setTool(Tool::DeleteAnchorPoint);
        click(50, 40);
        QCOMPARE(s->paths()[0].path.subpaths[0].knots.size(), size_t(3));
        s->undo();
        QCOMPARE(s->paths()[0].path.subpaths[0].knots.size(), size_t(4));
        w.setTool(Tool::AddAnchorPoint);
        click(110, 40);
        QCOMPARE(s->paths()[0].path.subpaths[0].knots.size(), size_t(5));
        // Conversion de point : le point lisse devient un sommet
        w.setTool(Tool::ConvertPoint);
        const img::PathPoint smooth = s->paths()[0].path.subpaths[0].knots[3].anchor;
        click(smooth.x, smooth.y);
        QVERIFY(!s->paths()[0].path.subpaths[0].knots[3].smooth && s->paths()[0].path.subpaths[0].knots[3].in == smooth);
        // Plume libre : un nouveau sous-tracé
        w.setTool(Tool::FreeformPen);
        drag({60, 80}, {150, 120});
        QCOMPARE(s->paths()[0].path.subpaths.size(), size_t(2));
        // Sélection de tracé, Suppr : le sous-tracé choisi disparaît
        w.setTool(Tool::PathSelection);
        click(110, 40);
        QTest::keyClick(canvas, Qt::Key_Delete);
        QCOMPARE(s->paths()[0].path.subpaths.size(), size_t(1));
        // Un clic dans le vide du panneau : plus de tracé choisi ; la Plume fait alors un nouveau tracé de travail
        QTest::mouseClick(panel->list()->viewport(), Qt::LeftButton, {}, QPoint(20, panel->list()->viewport()->height() - 5));
        QCOMPARE(s->activePath(), -1);
        w.setTool(Tool::Pen);
        click(10, 10);
        QCOMPARE(s->paths().size(), size_t(2));
        QVERIFY(s->paths()[1].work);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QCOMPARE(canvas->penSubpath(), -1);
        // Créer un tracé de travail à partir de la sélection (il remplace l'ancien tracé de travail)
        s->combineSelection(img::Mask::rect(200, 200, {20, 20, 60, 60}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        panel->findChild<QToolButton*>(QStringLiteral("pathFromSelection"))->click();
        QCOMPARE(s->paths().size(), size_t(2));
        QVERIFY(s->paths()[1].work && s->paths()[1].path.subpaths.size() == 1);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Créer un tracé de travail"));
        // Ctrl + Entrée avec un outil de tracé : le tracé devient la sélection
        s->deselect();
        QTest::keyClick(canvas, Qt::Key_Return, Qt::ControlModifier);
        QVERIFY(d.hasSelection() && d.selection().at(50, 50) == 255);
        // Nouveau tracé (bouton) puis suppression
        panel->findChild<QToolButton*>(QStringLiteral("pathNew"))->click();
        QCOMPARE(QString::fromStdString(s->paths()[1].name), QStringLiteral("Tracé 2"));
        panel->findChild<QToolButton*>(QStringLiteral("pathDelete"))->click();
        QCOMPARE(s->paths().size(), size_t(2));
    }

    void contextMenus()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 150, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        s->addLayer();
        const int layer = d.active();
        s->combineSelection(img::Mask::rect(d.width(), d.height(), {20, 20, 40, 30}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(s->fill({255, 0, 0, 255}, img::FillOptions{}, QStringLiteral("Remplir")));
        s->deselect();
        using P = LayersPanel::MenuPart;
        const auto labels = [&](const std::vector<MainWindow::ContextItem>& items) {
            w.contextChoice_ = QStringLiteral("\x01"); // aucune entrée de ce nom : le menu n'est pas ouvert
            w.execContextMenu(items, QPoint());
            return w.lastContextLabels_;
        };
        const auto run = [&](const std::vector<MainWindow::ContextItem>& items, const QString& label) {
            w.contextChoice_ = label;
            return w.execContextMenu(items, QPoint());
        };
        // Ligne d'un calque : le menu de Photoshop, avec les couleurs en bas
        {
            const QStringList l = labels(w.layerContextItems(layer, int(P::Layer)));
            for (const QString& e : {QStringLiteral("Options de fusion…"), QStringLiteral("Dupliquer le calque…"), QStringLiteral("Supprimer le calque"),
                                     QStringLiteral("Fusionner avec le calque inférieur"), QStringLiteral("Aplatir l'image"),
                                     QStringLiteral("Ajouter un masque de fusion"), QStringLiteral("Copier le style de calque")})
                QVERIFY2(l.contains(e), qPrintable(e));
            QVERIFY(!l.contains(QStringLiteral("Calque d'après l'arrière-plan…")));
            QVERIFY(l.first() == QStringLiteral("Options de fusion…"));
            QVERIFY(!l.endsWith(QStringLiteral("---")));
        }
        QVERIFY(run(w.layerContextItems(layer, int(P::Layer)), QStringLiteral("Ajouter un masque de fusion")));
        QVERIFY(d.layer(layer).mask);
        // Vignette : Sélectionner les pixels
        QVERIFY(run(w.layerContextItems(layer, int(P::Thumbnail)), QStringLiteral("Sélectionner les pixels")));
        QCOMPARE(d.selection().bounds(), (img::Rect{20, 20, 40, 30}));
        // Masque : désactiver
        QVERIFY(labels(w.layerContextItems(layer, int(P::Mask))).contains(QStringLiteral("Appliquer le masque de fusion")));
        QVERIFY(run(w.layerContextItems(layer, int(P::Mask)), QStringLiteral("Désactiver le masque de fusion")));
        QVERIFY(!d.layer(layer).mask->enabled);
        // Arrière-plan : « Calque d'après l'arrière-plan… » en tête
        QCOMPARE(labels(w.layerContextItems(0, int(P::Layer))).first(), QStringLiteral("Calque d'après l'arrière-plan…"));
        // Effets : l'ombre portée est cochée quand le calque en a une
        img::LayerStyle style;
        img::Effect shadow;
        shadow.kind = img::FxKind::DropShadow;
        style.items.push_back(shadow);
        s->setActiveLayer(layer);
        s->setLayerStyle(layer, style, QStringLiteral("Style de calque"));
        {
            const auto items = w.layerContextItems(layer, int(P::Effects));
            int shadowChecked = -1, strokeChecked = -1;
            for (const auto& it : items) {
                if (it.id == QStringLiteral("layer.layerStyle.dropShadow")) shadowChecked = it.checked;
                if (it.id == QStringLiteral("layer.layerStyle.stroke")) strokeChecked = it.checked;
            }
            QCOMPARE(shadowChecked, 1);
            QCOMPARE(strokeChecked, 0);
            QVERIFY(run(items, QStringLiteral("Désactiver les effets de calque")));
            QVERIFY(!d.layer(layer).style->enabled);
            QVERIFY(labels(w.layerContextItems(layer, int(P::Effects))).contains(QStringLiteral("Activer les effets de calque")));
        }
        // Le clic droit dans la liste choisit le calque et ouvre le menu de sa ligne
        s->setActiveLayer(0);
        {
            auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
            QVERIFY(list);
            QTRY_VERIFY(list->count() >= 2);
            const QRect r = list->visualItemRect(list->item(0)); // la première ligne : le calque du haut
            const QPoint at(r.right() - 60, r.center().y());
            w.contextChoice_ = QStringLiteral("\x01");
            QContextMenuEvent ev(QContextMenuEvent::Mouse, at, list->viewport()->mapToGlobal(at));
            QApplication::sendEvent(list->viewport(), &ev);
            QCOMPARE(d.active(), layer);
            QVERIFY(w.lastContextLabels_.contains(QStringLiteral("Supprimer le calque")));
            QVERIFY(w.lastContextLabels_.contains(QStringLiteral("Rouge")));
        }
        // Image, outil Rectangle de sélection, avec une sélection : Désélectionner
        w.setTool(Tool::RectMarquee);
        s->selectAll();
        {
            const auto items = w.canvasContextItems({10, 10});
            const QStringList l = labels(items);
            QVERIFY(l.contains(QStringLiteral("Sélectionner l'inverse")));
            QVERIFY(l.contains(QStringLiteral("Calque par Copier")));
            QVERIFY(run(w.canvasContextItems({10, 10}), QStringLiteral("Désélectionner")));
            QVERIFY(d.selection().empty());
        }
        // Outil Déplacement : les calques sous le pointeur, celui choisi devient actif
        w.setTool(Tool::Move);
        {
            const QStringList l = labels(w.canvasContextItems({30, 30}));
            QCOMPARE(l.size(), 2); // le calque rouge, puis l'arrière-plan
            QVERIFY(run(w.canvasContextItems({30, 30}), QStringLiteral("Arrière-plan")));
            QCOMPARE(d.active(), 0);
            QCOMPARE(labels(w.canvasContextItems({150, 120})).size(), 1);
        }
        // Onglet du document
        QVERIFY(labels(w.tabContextItems()).contains(QStringLiteral("Fermer")));
    }

    void canvasScrollBars()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 100);
        QScrollBar* h = canvas->horizontalScrollBar();
        QScrollBar* v = canvas->verticalScrollBar();
        QVERIFY(h && v && h->isVisible() && v->isVisible());
        // L'image tient dans la vue : barres grisées
        canvas->fitToWindow();
        QVERIFY(!h->isEnabled());
        QVERIFY(!v->isEnabled());
        // Zoom 800 % : l'image dépasse, les barres font défiler la vue
        canvas->zoomTo(8.0, QPointF(canvas->rect().center()));
        QVERIFY(h->isEnabled());
        QVERIFY(v->isEnabled());
        QVERIFY(h->maximum() > h->minimum());
        const QPointF before = canvas->toDoc({100, 100});
        h->setValue(h->value() + 400);
        QCOMPARE(canvas->toDoc({100, 100}).x(), before.x() + 400 / 8.0);
        v->setValue(v->maximum());
        // En bas de la barre, le bas de l'image est au bas de la vue
        const int t = canvas->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, canvas);
        QCOMPARE(qRound(canvas->fromDoc({0, 300}).y()), canvas->height() - t);
        // La molette fait suivre la barre
        const int hv = v->value();
        QWheelEvent wheel(QPointF(100, 100), canvas->mapToGlobal(QPointF(100, 100)), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(canvas, &wheel);
        QCOMPARE(v->value(), hv - 120);
    }

    void smartGuides()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(w.newDocument(400, 300, true));
        Session* s = w.currentSession();
        CanvasWidget* c = w.currentCanvas();
        // Deux carrés : A (50,50 40×40) et B (200,120 40×40)
        const auto square = [&](int x, int y) {
            QImage im(40, 40, QImage::Format_RGBA8888_Premultiplied);
            im.fill(Qt::blue);
            s->pasteImage(im, QPoint(x, y));
            return s->doc().active();
        };
        square(50, 50);
        const int b = square(200, 120);
        QVERIFY(w.command(QStringLiteral("view.show.smartGuides"))->isChecked());
        w.setTool(Tool::Move);
        QApplication::processEvents();
        // B glissé de 4 px vers le haut et sa gauche jusqu'à 50 : bords gauches alignés (trait vertical en x = 50)
        s->setActiveLayer(b);
        QTest::mousePress(c, Qt::LeftButton, Qt::NoModifier, c->fromDoc(QPointF(220, 140)).toPoint());
        QTest::mouseMove(c, c->fromDoc(QPointF(220 - 150, 140 - 4)).toPoint());
        bool vertical50 = false;
        for (const QLineF& l : c->smartGuides()) vertical50 = vertical50 || (l.x1() == 50 && l.x2() == 50);
        QVERIFY(vertical50);
        // Repères commentés désactivés : aucun trait
        QTest::mouseRelease(c, Qt::LeftButton, Qt::NoModifier, c->fromDoc(QPointF(220 - 150, 140 - 4)).toPoint());
        QVERIFY(c->smartGuides().empty());
        w.command(QStringLiteral("view.show.smartGuides"))->trigger();
        QTest::mousePress(c, Qt::LeftButton, Qt::NoModifier, c->fromDoc(QPointF(90, 156)).toPoint());
        QTest::mouseMove(c, c->fromDoc(QPointF(90, 150)).toPoint());
        QVERIFY(c->smartGuides().empty());
        QTest::mouseRelease(c, Qt::LeftButton, Qt::NoModifier, c->fromDoc(QPointF(90, 150)).toPoint());
        w.command(QStringLiteral("view.show.smartGuides"))->trigger();
    }

    void pixelAspectRatio()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(w.newDocument(200, 100, true));
        CanvasWidget* c = w.currentCanvas();
        QApplication::processEvents();
        QAction* correction = w.command(QStringLiteral("view.pixelAspectRatioCorrection"));
        QVERIFY(w.command(QStringLiteral("view.pixelAspectRatio.square"))->isChecked());
        QVERIFY(!correction->isEnabled()); // pixels carrés : rien à corriger
        const QPointF center = QRectF(c->rect()).center();
        const auto docAt = [&](QPointF widget) { return c->toDoc(c->unrotate(widget)); };
        const QPointF mid = docAt(center);
        const double zoom = c->zoom();
        // Anamorphosé 2:1 : un pixel du document fait deux pixels d'écran en largeur, autant en hauteur qu'avant
        w.command(QStringLiteral("view.pixelAspectRatio.anamorphic2To1"))->trigger();
        QVERIFY(w.command(QStringLiteral("view.pixelAspectRatio.anamorphic2To1"))->isChecked());
        QVERIFY(correction->isEnabled() && correction->isChecked());
        QCOMPARE(c->viewStretch(), 2.0);
        QVERIFY(QLineF(docAt(center), mid).length() < 1e-6);
        QVERIFY(std::abs(docAt(center + QPointF(80, 0)).x() - (mid.x() + 40 / zoom)) < 1e-6);
        QVERIFY(std::abs(docAt(center + QPointF(0, 80)).y() - (mid.y() + 80 / zoom)) < 1e-6);
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) c->grab().save(out + QStringLiteral("/format-pixels.png"));
        // Sans correction : pixels carrés à l'écran, le format reste choisi
        correction->trigger();
        QCOMPARE(c->viewStretch(), 1.0);
        QCOMPARE(c->pixelAspect(), 2.0);
        correction->trigger();
        // Personnalisé
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("pixelAspectDialog"));
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("pixelAspectFactor"))->setValue(1.25);
            dlg->accept();
        });
        w.command(QStringLiteral("view.pixelAspectRatio.custom"))->trigger();
        QCOMPARE(c->viewStretch(), 1.25);
        QVERIFY(!w.command(QStringLiteral("view.pixelAspectRatio.anamorphic2To1"))->isChecked());
    }

    void textAntialiasModes()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(400, 200, true));
        Session* s = w.currentSession();
        img::TextContent t;
        t.text = "Lissage";
        t.size = 30;
        t.m = {1, 0, 0, 1, 20, 100};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        s->setActiveLayer(layer);
        // Encre totale (somme des alphas) selon le lissage : Fort > Léger > Précis > Net
        const auto ink = [&](const char* id) {
            w.command(QLatin1String(id))->trigger();
            const img::Layer& l = s->doc().layer(layer);
            const img::Rect b = img::contentBounds(l);
            std::vector<uint8_t> v(size_t(b.w) * b.h * 4);
            l.pixels.readRect(b.translated(-l.x, -l.y), v.data(), std::ptrdiff_t(b.w) * 4);
            long long sum = 0;
            for (size_t i = 3; i < v.size(); i += 4) sum += v[i];
            return sum;
        };
        const long long strong = ink("type.antiAlias.strong"), smooth = ink("type.antiAlias.smooth"), crisp = ink("type.antiAlias.crisp"),
                        sharp = ink("type.antiAlias.sharp");
        QVERIFY(strong > smooth && smooth > crisp && crisp > sharp);
        // Windows et Windows LCD : la courbe de Net (PhotoCraft), cochés dans le menu
        const long long windows = ink("type.antiAlias.windows");
        QVERIFY(windows < smooth);
        QVERIFY(s->doc().layer(layer).text->antialias == img::TextContent::AntiAlias::Windows);
        ink("type.antiAlias.windowsLcd");
        QApplication::processEvents();
        QVERIFY(w.command(QStringLiteral("type.antiAlias.windowsLcd"))->isChecked());
        QVERIFY(!w.command(QStringLiteral("type.antiAlias.windows"))->isChecked());
    }

    // Panneau Propriétés d'un calque de forme : section Aspect (fond, contour, épaisseur, type, alignement, extrémités,
    // angles), chaque changement en un état d'historique
    void propertiesShapeAppearance()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true);
        Session* s = canvas->session();
        img::Path sq;
        sq.subpaths.push_back({true, {img::Knot::corner(20, 20), img::Knot::corner(60, 20), img::Knot::corner(60, 60), img::Knot::corner(20, 60)}});
        const int i = s->newShapeLayer(sq, {255, 0, 0, 255}, QStringLiteral("Rectangle"));
        PropertiesPanel* p = w.propertiesPanel();
        QTRY_COMPARE(p->kind(), QStringLiteral("Calque de forme"));
        const auto find = [&](const char* name) { return p->findChild<QWidget*>(QLatin1String(name)); };
        QVERIFY(find("shapeFillColor") && find("shapeStrokeColor"));
        auto* width = qobject_cast<QDoubleSpinBox*>(find("shapeStrokeWidth"));
        QVERIFY(width && !width->isEnabled()); // pas de contour
        // Un contour noir de 1 px (Couleur… ouvre le sélecteur ; ici, directement)
        s->setShapeStroke(i, img::ShapeStroke{});
        QTRY_VERIFY((width = qobject_cast<QDoubleSpinBox*>(find("shapeStrokeWidth"))) && width->isEnabled());
        width->setValue(3);
        QCOMPARE(s->doc().layer(i).stroke->width, 3.0f);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Modifier le calque de forme"));
        QComboBox* align = nullptr;
        QTRY_VERIFY((align = qobject_cast<QComboBox*>(find("shapeStrokeAlign"))) && align->isEnabled());
        align->setCurrentIndex(1);
        QCOMPARE(s->doc().layer(i).stroke->align, img::StrokeAlign::Center);
        QComboBox* dash = nullptr;
        QTRY_VERIFY((dash = qobject_cast<QComboBox*>(find("shapeStrokeDash"))));
        dash->setCurrentIndex(2);
        QCOMPARE(s->doc().layer(i).stroke->dashes, img::strokeDashes(2));
        QCOMPARE(s->doc().layer(i).stroke->cap, img::LineCap::Round);
        QComboBox* join = nullptr;
        QTRY_VERIFY((join = qobject_cast<QComboBox*>(find("shapeStrokeJoin"))));
        join->setCurrentIndex(2);
        QCOMPARE(s->doc().layer(i).stroke->join, img::LineJoin::Bevel);
        // Aucune couleur : plus de contour
        QAction* none = nullptr;
        QTRY_VERIFY((none = p->findChild<QAction*>(QStringLiteral("shapeStrokeNone"))));
        none->trigger();
        QVERIFY(!s->doc().layer(i).stroke);
        s->undo();
        QVERIFY(s->doc().layer(i).stroke);
        if (qEnvironmentVariableIsSet("IMAGINE_CAPTURES")) {
            QTest::qWait(50);
            p->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/proprietes-forme.png"));
        }
    }

    void propertiesPanel()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(400, 300, true)); // fond blanc : l'arrière-plan
        Session* s = w.currentSession();
        PropertiesPanel* p = w.propertiesPanel();
        QVERIFY(p);
        // Arrière-plan : les propriétés du document
        QCOMPARE(p->kind(), QStringLiteral("Document"));
        QCOMPARE(p->field(QStringLiteral("canvasWidth"))->value(), 400.0);
        QVERIFY(!p->field(QStringLiteral("canvasX"))->isEnabled());
        // Taille de la zone de travail, ancrée au centre ; un état d'historique
        p->field(QStringLiteral("canvasWidth"))->setValue(600);
        emit p->field(QStringLiteral("canvasWidth"))->editingFinished();
        QCOMPARE(s->doc().width(), 600);
        QCOMPARE(s->doc().height(), 300);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Taille de la zone de travail"));
        // Portrait : largeur et hauteur échangées
        p->findChild<QToolButton*>(QStringLiteral("canvasPortrait"))->click();
        QCOMPARE(s->doc().width(), 300);
        QCOMPARE(s->doc().height(), 600);
        // Les commandes Règles, Grille, Repères suivent celles du menu
        QVERIFY(p->findChild<QToolButton*>(QStringLiteral("view.rulers")));
        // Calque de pixels : Transformer, Aligner et répartir, Actions rapides
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({20, 30, 40, 20}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Peindre"));
        QCOMPARE(p->kind(), QStringLiteral("Calque de pixels"));
        QCOMPARE(p->field(QStringLiteral("width"))->value(), 40.0);
        QCOMPARE(p->field(QStringLiteral("x"))->value(), 20.0);
        // L liée : H suit, depuis le coin haut gauche ; un état « Transformation »
        p->field(QStringLiteral("width"))->setValue(80);
        emit p->field(QStringLiteral("width"))->editingFinished();
        img::Rect b = img::contentBounds(*s->doc().activeLayer());
        QCOMPARE(b, (img::Rect{20, 30, 80, 40}));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Transformation"));
        QCOMPARE(p->field(QStringLiteral("height"))->value(), double(b.h));
        // X : le calque se déplace
        p->field(QStringLiteral("x"))->setValue(100);
        emit p->field(QStringLiteral("x"))->editingFinished();
        b = img::contentBounds(*s->doc().activeLayer());
        QCOMPARE(b.x, 100);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Déplacer"));
        // Sans lien, la hauteur seule
        p->findChild<QToolButton*>(QStringLiteral("transformLink"))->setChecked(false);
        p->field(QStringLiteral("height"))->setValue(10);
        emit p->field(QStringLiteral("height"))->editingFinished();
        b = img::contentBounds(*s->doc().activeLayer());
        QCOMPARE(b.w, 80);
        QCOMPARE(b.h, 10);
        QVERIFY(p->findChild<QToolButton*>(QStringLiteral("layer.align.topEdges")));
        // Masque choisi : la section Masque de fusion
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        QTRY_COMPARE(p->kind(), QStringLiteral("Masques"));
        QVERIFY(p->findChild<QToolButton*>(QStringLiteral("maskLoadSelection")));
        // Densité dans son champ : un état d'historique ; contour progressif au curseur : l'aspect suit le glisser, un
        // seul état au lâcher
        {
            const int states = s->history().count();
            auto* density = p->findChild<QDoubleSpinBox*>(QStringLiteral("maskDensityField"));
            QVERIFY(density && density->isEnabled());
            density->setValue(50);
            QCOMPARE(s->doc().activeLayer()->mask->density, 0.5f);
            QCOMPARE(s->history().count(), states + 1);
            QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Modifier le masque de fusion"));
            QApplication::processEvents();
            auto* feather = p->findChild<QSlider*>(QStringLiteral("maskFeather"));
            QVERIFY(feather);
            QCOMPARE(feather->isEnabled(), true);
            feather->setSliderDown(true);
            feather->setValue(40);
            feather->setValue(80);
            QCOMPARE(s->doc().activeLayer()->mask->feather, 8.f);
            QCOMPARE(s->history().count(), states + 1);
            feather->setSliderDown(false);
            emit feather->sliderReleased();
            QCOMPARE(s->history().count(), states + 2);
            QApplication::processEvents();
            QCOMPARE(p->findChild<QDoubleSpinBox*>(QStringLiteral("maskFeatherField"))->value(), 8.0);
            s->undo();
            QCOMPARE(s->doc().activeLayer()->mask->feather, 0.f);
            QCOMPARE(s->doc().activeLayer()->mask->density, 0.5f);
            s->redo();
        }
        // Masque vectoriel : sa propre section, même réglages
        {
            s->setEditingMask(false);
            QVERIFY(s->addVectorMask(0));
            QApplication::processEvents();
            auto* vd = p->findChild<QDoubleSpinBox*>(QStringLiteral("vectorMaskDensityField"));
            QVERIFY(vd && vd->isEnabled());
            vd->setValue(30);
            QCOMPARE(s->doc().activeLayer()->vmask->density, 0.3f);
            QApplication::processEvents();
            auto* vf = p->findChild<QDoubleSpinBox*>(QStringLiteral("vectorMaskFeatherField"));
            QVERIFY(vf);
            vf->setValue(2.5);
            QCOMPARE(s->doc().activeLayer()->vmask->feather, 2.5f);
            QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Modifier le masque vectoriel"));
        }
        // Calque de texte
        img::TextContent t;
        t.text = "Bonjour";
        t.size = 30;
        t.m = {1, 0, 0, 1, 20, 100};
        s->newTextLayer(t);
        s->commit(QStringLiteral("Texte"));
        QTRY_COMPARE(p->kind(), QStringLiteral("Calque de texte"));
        QVERIFY(p->findChild<QPushButton*>(QStringLiteral("type.warpText")));
        QApplication::processEvents();
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            s->doc().setActive(1);
            p->refresh();
            QApplication::processEvents();
            p->resize(300, 420);
            p->grab().save(dir + QStringLiteral("/proprietes.png"));
        }
    }

    void analysisCommands()
    {
        QSettings().remove(QStringLiteral("analysis/dataPoints"));
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(500, 300, true));
        Session* s = w.currentSession();
        // Échelle personnalisée : un état d'historique, affichée dans la barre d'état ; Par défaut la remet
        QTimer::singleShot(0, [] {
            auto* d = QApplication::activeModalWidget();
            QVERIFY(d && d->objectName() == QStringLiteral("measurementScaleDialog"));
            d->findChild<QDoubleSpinBox*>(QStringLiteral("measurementScalePixels"))->setValue(50);
            d->findChild<QDoubleSpinBox*>(QStringLiteral("measurementScaleLogical"))->setValue(2);
            d->findChild<QLineEdit*>(QStringLiteral("measurementScaleUnits"))->setText(QStringLiteral("cm"));
            QCOMPARE(d->findChild<QComboBox*>(QStringLiteral("measurementScalePreset"))->currentIndex(), 1);
            qobject_cast<QDialog*>(d)->accept();
        });
        const int states = s->history().count();
        w.command(QStringLiteral("image.analysis.setMeasurementScale.custom"))->trigger();
        QCOMPARE(s->doc().scale, (img::MeasurementScale{50, 2, "cm"}));
        QCOMPARE(s->history().count(), states + 1);
        // Enregistrer les mesures sur une sélection : le panneau s'ouvre avec le résumé et les éléments
        img::Mask sel = img::Mask::rect(500, 300, {0, 0, 100, 50});
        sel.combine(img::Mask::rect(500, 300, {200, 200, 50, 50}), img::Mask::Op::Add);
        s->doc().setSelection(sel);
        QVERIFY(w.recordMeasurements());
        MeasurementLogPanel* panel = w.measurementLogPanel();
        QVERIFY(panel && panel->isVisible());
        QCOMPARE(panel->table()->rowCount(), 3);
        const auto& log = w.measurementLog();
        QCOMPARE(std::get<double>(log.rows[0].values.at(img::DataPoint::Area)), (5000.0 + 2500.0) * 0.04 * 0.04);
        QCOMPARE(std::get<std::string>(log.rows[0].values.at(img::DataPoint::ScaleUnits)), std::string("cm"));
        // Points de données : décocher Surface dans un groupe la décoche partout et la retire des mesures suivantes
        QTimer::singleShot(0, [] {
            auto* d = QApplication::activeModalWidget();
            QVERIFY(d && d->objectName() == QStringLiteral("dataPointsDialog"));
            d->findChild<QCheckBox*>(QStringLiteral("dataPoint_area"))->setChecked(false);
            // « Nombre » est dans trois groupes : les cases restent d'accord
            const auto counts = d->findChildren<QCheckBox*>(QStringLiteral("dataPoint_count"));
            QCOMPARE(counts.size(), 3);
            counts[0]->setChecked(false);
            for (QCheckBox* c : counts) QVERIFY(!c->isChecked());
            qobject_cast<QDialog*>(d)->accept();
        });
        w.command(QStringLiteral("image.analysis.selectDataPoints"))->trigger();
        QVERIFY(!w.measurementLog().enabled(img::DataPoint::Area));
        QVERIFY(QSettings().value(QStringLiteral("analysis/dataPoints")).toStringList().contains(QStringLiteral("perimeter")));
        QVERIFY(w.recordMeasurements());
        QVERIFY(!log.rows.back().values.contains(img::DataPoint::Area));
        // Supprimer les mesures sélectionnées, puis exporter en CSV
        panel->table()->selectRow(0);
        panel->findChild<QToolButton*>(QStringLiteral("measurementLogDelete"))->click();
        QCOMPARE(panel->table()->rowCount(), static_cast<int>(log.rows.size()));
        QTemporaryDir dir;
        const QString csv = dir.filePath(QStringLiteral("m.csv"));
        QVERIFY(w.exportMeasurements(csv, {}));
        QFile f(csv);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(f.readLine().startsWith("Étiquette,Date et heure"));
        QVERIFY(f.readLine().contains(",50 pixels = 2.0000 cm,cm,0.04,")); // point décimal, quelle que soit la langue
        // Marqueur d'échelle : un groupe avec la barre et le texte, en un état d'historique
        s->doc().setSelection(img::Mask{});
        QTimer::singleShot(0, [] {
            auto* d = QApplication::activeModalWidget();
            QVERIFY(d && d->objectName() == QStringLiteral("scaleMarkerDialog"));
            // Longueur proposée : 2 cm, proche du cinquième de la largeur (500 px × 0,04 / 5 = 4 → 2)
            QCOMPARE(d->findChild<QDoubleSpinBox*>(QStringLiteral("scaleMarkerLength"))->value(), 2.0);
            qobject_cast<QDialog*>(d)->accept();
        });
        const int before = s->history().count(), layers = s->doc().layerCount();
        w.command(QStringLiteral("image.analysis.placeScaleMarker"))->trigger();
        QCOMPARE(s->history().count(), before + 1);
        QCOMPARE(s->doc().layerCount(), layers + 3);
        const img::Layer& group = s->doc().layer(s->doc().layerCount() - 1);
        QVERIFY(group.group && group.name == "Marqueur d'échelle de mesure");
        QVERIFY(s->doc().layer(s->doc().layerCount() - 2).text);
        const img::Layer& bar = s->doc().layer(s->doc().layerCount() - 3);
        QCOMPARE(bar.name, std::string("Barre d'échelle"));
        const img::Rect b = img::contentBounds(bar);
        QCOMPARE(b.w, 50); // 2 cm à 50 px pour 2 cm
        // Échelle par défaut
        w.command(QStringLiteral("image.analysis.setMeasurementScale.default"))->trigger();
        QVERIFY(s->doc().scale.isDefault());
        s->undo();
        QCOMPARE(s->doc().scale.units, std::string("cm"));
        if (const QString dir2 = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir2.isEmpty()) panel->grab().save(dir2 + QStringLiteral("/journal-mesures.png"));
    }

    void glyphsPanel()
    {
        QSettings().remove(QStringLiteral("glyphs/recent"));
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(400, 200, true));
        Session* s = w.currentSession();
        w.command(QStringLiteral("window.panel.glyphs"))->trigger();
        GlyphsPanel* panel = w.glyphsPanel();
        QVERIFY(panel && panel->isVisible());
        panel->family()->setCurrentFont(QFont(QStringLiteral("DejaVu Sans")));
        // Police entière : des centaines de caractères ; Flèches : seulement des flèches
        QVERIFY(panel->grid()->count() > 500);
        panel->category()->setCurrentIndex(13);
        QVERIFY(panel->grid()->count() > 100);
        for (int i = 0; i < panel->grid()->count(); ++i) {
            const char32_t u = panel->grid()->item(i)->data(Qt::UserRole).toString().toUcs4().front();
            QVERIFY((u >= 0x2190 && u <= 0x21FF) || (u >= 0x27F0 && u <= 0x27FF) || (u >= 0x2900 && u <= 0x297F) || (u >= 0x2B00 && u <= 0x2BFF));
        }
        // Sans calque de texte, le double-clic n'insère rien
        QListWidgetItem* arrow = panel->grid()->item(0);
        const QString glyph = arrow->data(Qt::UserRole).toString();
        emit panel->grid()->itemDoubleClicked(arrow);
        QApplication::processEvents();
        QCOMPARE(panel->recent()->count(), 0);
        // Calque de texte actif : le glyphe va à la fin, en un état d'historique, et rejoint les récents
        img::TextContent t;
        t.text = "Suite ";
        t.size = 30;
        t.m = {1, 0, 0, 1, 20, 100};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        s->setActiveLayer(layer);
        const int states = s->history().count();
        emit panel->grid()->itemDoubleClicked(arrow);
        QCOMPARE(QString::fromStdString(s->doc().layer(layer).text->text), QStringLiteral("Suite ") + glyph);
        QCOMPARE(s->history().count(), states + 1);
        QTRY_COMPARE(panel->recent()->count(), 1);
        // Double-clic sur un récent : inséré à nouveau ; la liste des récents se refait sans plantage
        emit panel->recent()->itemDoubleClicked(panel->recent()->item(0));
        QCOMPARE(QString::fromStdString(s->doc().layer(layer).text->text), QStringLiteral("Suite ") + glyph + glyph);
        QTRY_COMPARE(panel->recent()->count(), 1);
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) panel->grab().save(out + QStringLiteral("/glyphes.png"));
        QSettings().remove(QStringLiteral("glyphs/recent"));
    }

    void missingFontsAndDefaults()
    {
        QSettings().remove(QStringLiteral("type/defaultTextStyles"));
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(400, 300, true));
        Session* s = w.currentSession();
        img::TextContent t;
        t.text = "Absente";
        t.family = "Police Absente Imagine";
        t.size = 30;
        t.m = {1, 0, 0, 1, 20, 60};
        const int a = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        t.family = "Autre Police Absente";
        t.m = {1, 0, 0, 1, 20, 160};
        const int b = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        QApplication::processEvents();
        QAction* all = w.command(QStringLiteral("type.replaceAllMissingFonts"));
        QAction* resolve = w.command(QStringLiteral("type.resolveMissingFonts"));
        QVERIFY(all->isEnabled() && resolve->isEnabled());
        QCOMPARE(MainWindow::missingFonts(s), (QStringList{QStringLiteral("Police Absente Imagine"), QStringLiteral("Autre Police Absente")}));
        // Panneau Calques : triangle d'alerte sur les deux calques de texte
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        const auto alerts = [&] {
            int n = 0;
            for (int r = 0; r < list->count(); ++r) n += list->item(r)->data(Qt::UserRole + 40).toBool();
            return n;
        };
        QTRY_COMPARE(alerts(), 2);
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) w.findChild<LayersPanel*>()->grab().save(out + QStringLiteral("/police-manquante.png"));
        // Résoudre : une police choisie pour chacune, en un état d'historique
        const int states = s->history().count();
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("resolveFontsDialog"));
            dlg->findChild<QFontComboBox*>(QStringLiteral("resolveFont0"))->setCurrentFont(QFont(QStringLiteral("DejaVu Serif")));
            dlg->accept();
        });
        resolve->trigger();
        QCOMPARE(QString::fromStdString(s->doc().layer(a).text->family), QStringLiteral("DejaVu Serif"));
        QCOMPARE(s->history().count(), states + 1);
        // Les deux remplacées : plus de police manquante, les commandes se grisent
        QVERIFY(MainWindow::missingFonts(s).isEmpty());
        QApplication::processEvents();
        QVERIFY(!all->isEnabled());
        QTRY_COMPARE(alerts(), 0);
        s->undo();
        QApplication::processEvents();
        QVERIFY(all->isEnabled());
        all->trigger();
        QVERIFY(MainWindow::missingFonts(s).isEmpty());
        QCOMPARE(QString::fromStdString(s->doc().layer(b).text->family), defaultFontFamily());
        // Styles de texte par défaut : enregistrés depuis un calque, chargés sur un autre
        s->setActiveLayer(a);
        s->changeActiveText(
            [](img::TextContent x) {
                x.size = 48;
                x.tracking = 120;
                x.align = img::TextContent::Align::Center;
                return x;
            },
            QStringLiteral("Réglages"));
        QApplication::processEvents();
        // Enregistrer les styles de texte par défaut : les styles du document (Photoshop) ; un nouveau document les
        // reçoit, Charger les ajoute au document actif
        QAction* load = w.command(QStringLiteral("type.loadDefaultTypeStyles"));
        QVERIFY(!load->isEnabled());
        s->editTextStyles([&](img::Document& d) { return img::createTextStyle(d, false, "Grand", *d.layer(a).text); }, QStringLiteral("Style"));
        w.command(QStringLiteral("type.saveDefaultTypeStyles"))->trigger();
        QApplication::processEvents();
        QVERIFY(load->isEnabled());
        CanvasWidget* other = w.newDocument(100, 100, true);
        QVERIFY(img::findTextStyle(other->session()->doc().textStyles, false, "Grand"));
        QCOMPARE(img::findTextStyle(other->session()->doc().textStyles, false, "Grand")->settings.size, 48.f);
        Session* os = other->session();
        os->editTextStyles([&](img::Document& d) { return img::deleteTextStyle(d, false, "Grand"); }, QStringLiteral("Supprimer"));
        QVERIFY(!img::findTextStyle(os->doc().textStyles, false, "Grand"));
        QApplication::processEvents();
        load->trigger();
        QVERIFY(img::findTextStyle(os->doc().textStyles, false, "Grand"));
        QSettings().remove(QStringLiteral("type/defaultTextStyles"));
    }

    void warpText()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(500, 300, true));
        Session* s = w.currentSession();
        img::TextContent t;
        t.text = "IMAGINE";
        t.size = 60;
        t.m = {1, 0, 0, 1, 40, 150};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        s->setActiveLayer(layer);
        QApplication::processEvents();
        QAction* warp = w.command(QStringLiteral("type.warpText"));
        QVERIFY(warp->isEnabled());
        const img::Rect flat = img::contentBounds(s->doc().layer(layer));
        const int states = s->history().count();
        // Arc +50 : l'aperçu courbe le texte (plus haut) pendant la boîte ; OK le garde en un état d'historique
        img::Rect during;
        bool seen = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("warpTextDialog"));
            auto* style = dlg->findChild<QComboBox*>(QStringLiteral("warpTextStyle"));
            QVERIFY(!dlg->findChild<QSpinBox*>(QStringLiteral("warpTextBend"))->isEnabled()); // Aucun : grisé
            style->setCurrentIndex(1); // Arc
            QCOMPARE(dlg->findChild<QSpinBox*>(QStringLiteral("warpTextBend"))->value(), 50);
            during = img::contentBounds(s->doc().layer(layer));
            seen = true;
            if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) dlg->grab().save(out + QStringLiteral("/deformer-texte.png"));
            dlg->accept();
        });
        warp->trigger();
        QVERIFY(seen);
        QVERIFY(during.h > flat.h + 10);
        const img::TextContent& done = *s->doc().layer(layer).text;
        QCOMPARE(int(done.warpStyle), int(img::WarpStyle::Arc));
        QCOMPARE(done.warpBend, 50.f);
        QCOMPARE(s->history().count(), states + 1);
        const img::Rect arc = img::contentBounds(s->doc().layer(layer));
        QVERIFY(std::abs(arc.x - during.x) <= 1 && std::abs(arc.w - during.w) <= 1 && std::abs(arc.h - during.h) <= 1); // l'aperçu est le résultat
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            const img::Layer& l = s->doc().layer(layer);
            const img::Rect b = img::contentBounds(l);
            QImage im(b.w, b.h, QImage::Format_RGBA8888_Premultiplied);
            l.pixels.readRect(b.translated(-l.x, -l.y), im.bits(), im.bytesPerLine());
            QImage bg(im.size(), QImage::Format_RGB32);
            bg.fill(Qt::white);
            QPainter(&bg).drawImage(0, 0, im);
            bg.save(out + QStringLiteral("/texte-arc.png"));
        }
        // Le tracé de travail suit la déformation : même hauteur que les pixels, à un pixel près
        QVERIFY(!textOutline(done).empty());
        // Annuler la boîte : rien ne change, pas d'état d'historique
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QComboBox*>(QStringLiteral("warpTextStyle"))->setCurrentIndex(9); // Onde
            dlg->findChild<QRadioButton*>(QStringLiteral("warpTextVertical"))->setChecked(true);
            dlg->reject();
        });
        warp->trigger();
        QCOMPARE(int(s->doc().layer(layer).text->warpStyle), int(img::WarpStyle::Arc));
        QVERIFY(img::contentBounds(s->doc().layer(layer)) == arc);
        QCOMPARE(s->history().count(), states + 1);
        // « Aucun » rend le texte droit
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QComboBox*>(QStringLiteral("warpTextStyle"))->setCurrentIndex(0);
            dlg->accept();
        });
        warp->trigger();
        QVERIFY(!s->doc().layer(layer).text->warped());
        QVERIFY(img::contentBounds(s->doc().layer(layer)) == flat);
        s->undo();
        QVERIFY(img::contentBounds(s->doc().layer(layer)) == arc);
        // Faux gras : refusé, comme dans Photoshop
        s->changeActiveText(
            [](img::TextContent x) {
                x.styles |= img::TextContent::FauxBold;
                return x;
            },
            QStringLiteral("Faux gras"));
        bool warned = false;
        QTimer::singleShot(0, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                warned = true;
                box->accept();
            } else if (QWidget* m = QApplication::activeModalWidget()) {
                m->close();
            }
        });
        warp->trigger();
        QVERIFY(warned);
    }

    void openTypeMenu()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(400, 200, true));
        Session* s = w.currentSession();
        img::TextContent t;
        t.text = "fifl ffi 1/2";
        t.family = "DejaVu Serif";
        t.size = 40;
        t.m = {1, 0, 0, 1, 20, 100};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        s->setActiveLayer(layer);
        const auto pixels = [&] {
            const img::Layer& l = s->doc().layer(layer);
            const img::Rect b = img::contentBounds(l);
            std::vector<uint8_t> v(size_t(b.w) * b.h * 4);
            l.pixels.readRect(b.translated(-l.x, -l.y), v.data(), std::ptrdiff_t(b.w) * 4);
            return std::pair{b, v};
        };
        const auto withLigatures = pixels();
        // Ligatures standard : actives par défaut, cochées ; les couper change le dessin (fi, fl, ffi séparés)
        QAction* liga = w.command(QStringLiteral("type.openType.standardLigatures"));
        QApplication::processEvents();
        QVERIFY(liga->isEnabled() && liga->isChecked());
        const int states = s->history().count();
        liga->trigger();
        QVERIFY(!s->doc().layer(layer).text->hasFeature(img::TextContent::Liga));
        QCOMPARE(s->history().count(), states + 1);
        QVERIFY(pixels() != withLigatures);
        liga->trigger();
        QVERIFY(pixels() == withLigatures);
        // Chiffres : un choix parmi neuf, qui remplace le précédent
        w.command(QStringLiteral("type.openType.numerals.tabularOldstyle"))->trigger();
        QCOMPARE(s->doc().layer(layer).text->openType & ~uint32_t(img::TextContent::Liga), uint32_t(img::TextContent::Tnum | img::TextContent::Onum));
        w.command(QStringLiteral("type.openType.numerals.lining"))->trigger();
        QCOMPARE(s->doc().layer(layer).text->openType, uint32_t(img::TextContent::Liga | img::TextContent::Lnum));
        // « Style ancien » du menu OpenType est la même fonction que les chiffres elzéviriens
        w.command(QStringLiteral("type.openType.oldstyle"))->trigger();
        QVERIFY(s->doc().layer(layer).text->hasFeature(img::TextContent::Onum));
        // Jeux stylistiques et boutons du panneau Caractère
        w.command(QStringLiteral("type.openType.stylisticSets.set3"))->trigger();
        QCOMPARE(s->doc().layer(layer).text->stylisticSets, 4u);
        w.command(QStringLiteral("window.panel.character"))->trigger();
        CharacterPanel* panel = w.characterPanel();
        QVERIFY(panel->openTypeButton(0)->isChecked());
        panel->openTypeButton(7)->click(); // Fractions
        QVERIFY(s->doc().layer(layer).text->hasFeature(img::TextContent::Frac));
        QApplication::processEvents();
        QVERIFY(w.command(QStringLiteral("type.openType.fractions"))->isChecked());
        // Sans calque de texte, le menu est grisé
        s->setActiveLayer(0);
        QApplication::processEvents();
        QVERIFY(!liga->isEnabled());
    }

    void paragraphPanel()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(600, 400, true));
        Session* s = w.currentSession();
        // Texte de paragraphe de trois lignes au moins, dans un cadre de 300 px
        img::TextContent t;
        t.text = "Un texte assez long pour revenir plusieurs fois a la ligne dans son cadre\nDeux";
        t.size = 24;
        t.box = true;
        t.boxW = 300;
        t.boxH = 300;
        t.m = {1, 0, 0, 1, 50, 50};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        s->setActiveLayer(layer);
        const auto lines = [&] { return layoutText(*s->doc().layer(layer).text); };
        // Aligné à gauche : la première ligne n'atteint pas le bord droit
        auto info = lines();
        QVERIFY(info->lines.size() >= 3);
        const double natural = info->lines[0].carets.back();
        QVERIFY(natural < 290);
        w.command(QStringLiteral("window.panel.paragraph"))->trigger();
        ParagraphPanel* panel = w.paragraphPanel();
        QVERIFY(panel && panel->isVisible());
        QVERIFY(panel->alignButton(0)->isChecked());
        // Justifier, dernière ligne au centre : les lignes pleines vont jusqu'au bord, la dernière est centrée
        panel->alignButton(4)->click();
        QCOMPARE(s->doc().layer(layer).text->justify, img::TextContent::Justify::LastCenter);
        info = lines();
        QVERIFY(info->lines[0].carets.back() > 295);
        const auto& last = info->lines.back();
        QVERIFY(last.origin > 100); // « Deux », centré
        // Retrait de gauche et de première ligne, espace avant
        const double secondParagraph = info->lines.back().base;
        panel->field(0)->setValue(20);
        panel->field(2)->setValue(15);
        panel->field(3)->setValue(30);
        const img::TextContent& p = *s->doc().layer(layer).text;
        QCOMPARE(p.indentLeft, 20.f);
        QCOMPARE(p.indentFirst, 15.f);
        info = lines();
        QVERIFY(std::abs(info->lines[0].origin - 35) < 0.5);  // 20 + 15
        QVERIFY(std::abs(info->lines[1].origin - 20) < 0.5);
        QVERIFY(info->lines.back().base > secondParagraph + 25); // espace avant le 2e paragraphe
        // La barre d'options : un alignement simple retire la justification
        w.setTool(Tool::Type);
        auto* left = w.findChild<QToolButton*>(QStringLiteral("textAlign0")); // même effet sur les deux pages Texte
        QVERIFY(left);
        left->click();
        QCOMPARE(s->doc().layer(layer).text->justify, img::TextContent::Justify::None);
        QVERIFY(panel->alignButton(0)->isChecked());
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) panel->grab().save(out + QStringLiteral("/paragraphe.png"));
    }

    void characterPanel()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(600, 300, true));
        Session* s = w.currentSession();
        img::TextContent t;
        t.text = "Imagine";
        t.size = 40;
        t.m = {1, 0, 0, 1, 50, 150};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        s->setActiveLayer(layer);
        const img::Rect before = img::contentBounds(s->doc().layer(layer));
        QVERIFY(before.w > 50);
        // Fenêtre › Caractère ouvre le panneau ; il montre le corps du calque de texte actif
        w.command(QStringLiteral("window.panel.character"))->trigger();
        CharacterPanel* panel = w.characterPanel();
        QVERIFY(panel && panel->isVisible());
        QCOMPARE(panel->sizeBox()->currentText(), QStringLiteral("40 pt"));
        // Approche +200 : le texte s'élargit, sans outil Texte actif, en un état d'historique
        const int states = s->history().count();
        panel->trackingBox()->setEditText(QStringLiteral("200"));
        emit panel->trackingBox()->lineEdit()->editingFinished();
        QCOMPARE(s->doc().layer(layer).text->tracking, 200);
        QCOMPARE(s->history().count(), states + 1);
        const img::Rect wide = img::contentBounds(s->doc().layer(layer));
        QVERIFY(wide.w > before.w + 40); // 200 millièmes de 40 pt : 8 px de plus par caractère
        // Échelle horizontale 50 % : plus étroit qu'avant ; décalage de la ligne de base : le texte monte
        panel->trackingBox()->setEditText(QStringLiteral("0"));
        emit panel->trackingBox()->lineEdit()->editingFinished();
        panel->horizontalScale()->setValue(50);
        const img::Rect narrow = img::contentBounds(s->doc().layer(layer));
        QVERIFY(narrow.w < before.w * 0.75);
        panel->horizontalScale()->setValue(100);
        panel->baselineShift()->setValue(20);
        QVERIFY(img::contentBounds(s->doc().layer(layer)).y < before.y - 15);
        panel->baselineShift()->setValue(0);
        // Capitales puis petites capitales : l'un remplace l'autre ; exposant : plus petit et plus haut
        panel->styleButton(2)->click();
        QVERIFY(s->doc().layer(layer).text->has(img::TextContent::AllCaps));
        panel->styleButton(3)->click();
        QVERIFY(!s->doc().layer(layer).text->has(img::TextContent::AllCaps));
        QVERIFY(s->doc().layer(layer).text->has(img::TextContent::SmallCaps));
        panel->styleButton(3)->click();
        panel->styleButton(4)->click();
        const img::Rect sup = img::contentBounds(s->doc().layer(layer));
        QVERIFY(sup.h < before.h && sup.y < before.y);
        panel->styleButton(4)->click();
        // Interlignage : un nombre, ou (Auto) ; un texte non numérique revient à (Auto)
        panel->leadingBox()->setEditText(QStringLiteral("60"));
        emit panel->leadingBox()->lineEdit()->editingFinished();
        QCOMPARE(s->doc().layer(layer).text->leading, 60.f);
        panel->leadingBox()->setEditText(QStringLiteral("auto"));
        emit panel->leadingBox()->lineEdit()->editingFinished();
        QCOMPARE(s->doc().layer(layer).text->leading, 0.f);
        QCOMPARE(panel->leadingBox()->currentText(), QStringLiteral("(Auto)"));
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) panel->grab().save(out + QStringLiteral("/caractere.png"));
        // Annuler rend l'approche d'avant
        s->undo();
        QCOMPARE(s->doc().layer(layer).text->leading, 60.f);
    }

    void fontPreviewSize()
    {
        QSettings().remove(QStringLiteral("type/fontPreview"));
        MainWindow w;
        w.show();
        // Moyenne par défaut ; Enorme agrandit les lignes de la liste des polices, et reste choisie à la prochaine fenêtre
        QVERIFY(w.command(QStringLiteral("type.fontPreviewSize.medium"))->isChecked());
        w.setTool(Tool::Type);
        auto* family = w.findChild<QFontComboBox*>(QStringLiteral("textFamily"));
        QVERIFY(family && family->count() > 0);
        QAbstractItemView* view = family->view();
        const int medium = view->itemDelegate()->sizeHint(QStyleOptionViewItem(), family->model()->index(0, 0)).height();
        w.command(QStringLiteral("type.fontPreviewSize.huge"))->trigger();
        QVERIFY(w.command(QStringLiteral("type.fontPreviewSize.huge"))->isChecked());
        QVERIFY(!w.command(QStringLiteral("type.fontPreviewSize.medium"))->isChecked());
        const int huge = view->itemDelegate()->sizeHint(QStyleOptionViewItem(), family->model()->index(0, 0)).height();
        QVERIFY(huge > medium);
        QVERIFY(huge >= OptionsBar::fontPreviewPixels(4));
        {
            MainWindow other;
            QVERIFY(other.command(QStringLiteral("type.fontPreviewSize.huge"))->isChecked());
        }
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            w.command(QStringLiteral("type.fontPreviewSize.large"))->trigger();
            family->showPopup();
            QApplication::processEvents();
            view->window()->grab().save(out + QStringLiteral("/apercu-polices.png"));
            family->hidePopup();
        }
        w.command(QStringLiteral("type.fontPreviewSize.medium"))->trigger();
        QVERIFY(!QSettings().contains(QStringLiteral("type/fontPreview")));
    }

    void layerFilter()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(100, 100, false));
        Session* s = w.currentSession();
        s->addLayer();
        s->renameLayer(s->doc().active(), QStringLiteral("Ciel bleu"));
        s->addLayer();
        s->renameLayer(s->doc().active(), QStringLiteral("Mer"));
        s->setLayerBlend(s->doc().active(), img::BlendMode::Multiply);
        s->setLayerColor(2); // orange
        s->addLayer();
        s->renameLayer(s->doc().active(), QStringLiteral("ciel gris"));
        auto* panel = w.findChild<LayersPanel*>();
        QTRY_COMPARE(panel->rowCount(), 4);
        const int all = 4;
        // Sélection › Rechercher les calques : filtre Nom, sans tenir compte de la casse
        w.command(QStringLiteral("select.findLayers"))->trigger();
        QCOMPARE(panel->filter(), LayersPanel::Filter::Name);
        panel->nameFilter()->setText(QStringLiteral("CIEL"));
        QCOMPARE(panel->rowCount(), 2);
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) panel->grab().save(out + QStringLiteral("/filtre-calques.png"));
        // L'interrupteur coupe le filtrage
        panel->findChild<QToolButton*>(QStringLiteral("layerFilterSwitch"))->click();
        QCOMPARE(panel->rowCount(), all);
        panel->setFilterOn(true);
        QCOMPARE(panel->rowCount(), 2);
        // Mode : Produit
        panel->setFilter(LayersPanel::Filter::Mode);
        QComboBox* mode = panel->filterValue(LayersPanel::Filter::Mode);
        mode->setCurrentIndex(mode->findData(int(img::BlendMode::Multiply)));
        QCOMPARE(panel->rowCount(), 1);
        // Couleur : orange
        panel->setFilter(LayersPanel::Filter::Color);
        panel->filterValue(LayersPanel::Filter::Color)->setCurrentIndex(2);
        QCOMPARE(panel->rowCount(), 1);
        // Attribut : verrouillé (aucun, le document est transparent), vide (tous)
        panel->setFilter(LayersPanel::Filter::Attribute);
        panel->filterValue(LayersPanel::Filter::Attribute)->setCurrentIndex(2);
        QCOMPARE(panel->rowCount(), 0);
        panel->filterValue(LayersPanel::Filter::Attribute)->setCurrentIndex(4);
        QCOMPARE(panel->rowCount(), all);
        // Type : calques de pixels (tous ici) ; texte : aucun ; sans bouton coché, pas de filtrage
        panel->setFilter(LayersPanel::Filter::Kind);
        QCOMPARE(panel->rowCount(), all);
        panel->kindButton(2)->setChecked(true);
        QCOMPARE(panel->rowCount(), 0);
        panel->kindButton(0)->setChecked(true);
        QCOMPARE(panel->rowCount(), all);
        panel->kindButton(0)->setChecked(false);
        panel->kindButton(2)->setChecked(false);
        // Sélection › Isoler les calques : les calques sélectionnés, puis retour au filtre d'avant
        s->setActiveLayer(1);
        QApplication::processEvents();
        w.command(QStringLiteral("select.isolateLayers"))->trigger();
        QVERIFY(panel->isolating());
        QVERIFY(w.command(QStringLiteral("select.isolateLayers"))->isChecked());
        QCOMPARE(panel->rowCount(), 1);
        w.command(QStringLiteral("select.isolateLayers"))->trigger();
        QVERIFY(!panel->isolating());
        QCOMPARE(panel->filter(), LayersPanel::Filter::Kind);
        QCOMPARE(panel->rowCount(), all);
    }

    void arrangeDocuments()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        DocumentArea* area = w.documentArea();
        QTabWidget* tabs = w.findChild<QTabWidget*>(QStringLiteral("documentTabs"));
        // Fermer un document modifié : « Ne pas enregistrer »
        QTimer discard;
        QObject::connect(&discard, &QTimer::timeout, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->button(QMessageBox::Discard)->click();
        });
        discard.start(20);
        QVERIFY(w.newDocument(200, 100, true));
        // Un seul document : 2 vignettes demandent deux documents
        QVERIFY(!w.command(QStringLiteral("window.arrange.twoUpVertical"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("window.arrange.tile"))->isEnabled());
        QVERIFY(w.newDocument(120, 80, true));
        QVERIFY(w.newDocument(80, 60, true));
        CanvasWidget* third = w.currentCanvas();
        QVERIFY(w.command(QStringLiteral("window.arrange.threeUpStacked"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("window.arrange.fourUp"))->isEnabled());

        // 3 vignettes empilées : trois cadres, le document actif dans le premier, la commande cochée
        w.command(QStringLiteral("window.arrange.threeUpStacked"))->trigger();
        QCOMPARE(area->frameCount(), 3);
        QVERIFY(w.command(QStringLiteral("window.arrange.threeUpStacked"))->isChecked());
        QCOMPARE(w.currentCanvas(), third);
        QVERIFY(third->isVisible());
        QList<QTabWidget*> frames = area->findChildren<QTabWidget*>(QStringLiteral("documentFrame"));
        QCOMPARE(frames.size(), 3);
        for (QTabWidget* f : frames) QCOMPARE(f->count(), 1);
        for (int i = 0; i < 3; ++i) QVERIFY(w.canvasAt(i)->isVisible()); // les trois documents se voient en même temps
        // Le grand cadre à gauche : le document actif est plus haut que les deux autres
        QVERIFY(third->height() > w.canvasAt(0)->height() + 100);
        // Un clic dans une autre vue la rend active
        CanvasWidget* first = w.canvasAt(0);
        QTest::mouseClick(first, Qt::LeftButton, Qt::NoModifier, QPoint(5, 5));
        QCOMPARE(w.currentCanvas(), first);
        // Un titre suit le document dans son cadre
        QTabWidget* frameOfFirst = nullptr;
        for (QTabWidget* f : frames)
            if (f->indexOf(first) >= 0) frameOfFirst = f;
        QVERIFY(frameOfFirst && frameOfFirst->tabText(0).startsWith(first->session()->title()));
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) w.grab().save(out + QStringLiteral("/disposition-3.png"));

        // Un nouveau document rejoint le cadre du document actif ; Tout en mosaïque verticale : un cadre par document
        QVERIFY(w.newDocument(50, 50, true));
        QCOMPARE(frameOfFirst->count(), 2);
        w.command(QStringLiteral("window.arrange.tileAllVertically"))->trigger();
        QCOMPARE(area->frameCount(), 4);
        // Fermer un document : la mosaïque se refait sans cadre vide
        w.command(QStringLiteral("file.close"))->trigger();
        QCOMPARE(tabs->count(), 3);
        QCOMPARE(area->frameCount(), 3);
        for (QTabWidget* f : area->findChildren<QTabWidget*>(QStringLiteral("documentFrame"))) QVERIFY(f->count() > 0);

        // Fenêtre flottante : le document quitte la mosaïque, reste actif, et son onglet disparaît
        w.command(QStringLiteral("window.arrange.floatInWindow"))->trigger();
        CanvasWidget* floating = w.currentCanvas();
        QVERIFY(area->isFloating(floating));
        QVERIFY(floating->isVisible());
        QCOMPARE(area->frameCount(), 2);
        QVERIFY(!w.command(QStringLiteral("window.arrange.floatInWindow"))->isEnabled());
        // Cascade : toutes flottantes, en escalier
        w.command(QStringLiteral("window.arrange.cascade"))->trigger();
        QCOMPARE(area->frameCount(), 0);
        QList<QPoint> corners;
        for (int i = 0; i < tabs->count(); ++i) {
            QVERIFY(area->isFloating(w.canvasAt(i)));
            QVERIFY(!tabs->isTabVisible(i));
            corners << area->floatingFrame(w.canvasAt(i))->pos();
        }
        QVERIFY(corners[0] != corners[1] && corners[1] != corners[2]);
        QVERIFY(corners[1].x() > corners[0].x() && corners[1].y() > corners[0].y());
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) w.grab().save(out + QStringLiteral("/disposition-cascade.png"));
        // Le bouton de fermeture d'une fenêtre flottante ferme le document
        auto* close = area->floatingFrame(w.canvasAt(0))->findChild<QToolButton*>(QStringLiteral("floatingClose"));
        close->click();
        QCOMPARE(tabs->count(), 2);

        QVERIFY(w.currentSession()); // un document reste actif
        // Tout regrouper dans des onglets : tout revient en onglets visibles
        w.command(QStringLiteral("window.arrange.consolidateAllToTabs"))->trigger();
        for (int i = 0; i < tabs->count(); ++i) {
            QVERIFY(!area->isFloating(w.canvasAt(i)));
            QVERIFY(tabs->isTabVisible(i));
        }
        QCOMPARE(area->frameCount(), 0);
        QVERIFY(w.currentCanvas()->isVisible());
        // Mosaïque : une grille ; Toutes les fenêtres flottantes
        QVERIFY(w.newDocument(40, 40, true));
        QVERIFY(w.newDocument(40, 40, true));
        w.command(QStringLiteral("window.arrange.tile"))->trigger();
        QCOMPARE(area->frameCount(), 4);
        w.command(QStringLiteral("window.arrange.floatAllInWindows"))->trigger();
        for (int i = 0; i < tabs->count(); ++i) QVERIFY(area->isFloating(w.canvasAt(i)));
        // Fermer tous les documents : l'accueil revient
        while (tabs->count() > 0) w.command(QStringLiteral("file.close"))->trigger();
        QApplication::processEvents();
        QVERIFY(area->findChildren<QWidget*>(QStringLiteral("floatingDocument")).isEmpty() ||
                std::ranges::none_of(area->findChildren<QWidget*>(QStringLiteral("floatingDocument")), [](QWidget* f) { return f->isVisible(); }));
    }

    void customizeMenus()
    {
        QSettings().remove(QStringLiteral("menus"));
        MainWindow w;
        w.show();
        // Edition › Menus… : la boîte sur l'onglet Menus ; Image › Duplication masquée, Fichier › Ouvrir… en rouge
        QTimer::singleShot(0, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* tabs = dlg->findChild<QTabWidget*>();
            QCOMPARE(tabs->currentIndex(), 1);
            auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("menusTree"));
            QVERIFY(tree);
            const auto find = [&](const QString& menu, const QString& label) -> QTreeWidgetItem* {
                for (int i = 0; i < tree->topLevelItemCount(); ++i) {
                    QTreeWidgetItem* m = tree->topLevelItem(i);
                    if (m->text(0) != menu) continue;
                    for (int k = 0; k < m->childCount(); ++k)
                        if (m->child(k)->text(0) == label) return m->child(k);
                }
                return nullptr;
            };
            QTreeWidgetItem* duplicate = find(QStringLiteral("Image"), QStringLiteral("Dupliquer…"));
            QVERIFY(duplicate);
            QCOMPARE(duplicate->checkState(1), Qt::Checked);
            duplicate->setCheckState(1, Qt::Unchecked);
            QTreeWidgetItem* open = find(QStringLiteral("Fichier"), QStringLiteral("Ouvrir…"));
            QVERIFY(open);
            open->setText(2, QStringLiteral("Rouge"));
            dlg->accept();
        });
        w.command(QStringLiteral("edit.menus"))->trigger();
        QAction* duplicate = w.command(QStringLiteral("image.duplicate"));
        QVERIFY(!duplicate->isVisible());
        QCOMPARE(w.command(QStringLiteral("file.open"))->property(ColorMenu::kColor).toInt(), 1);
        // « Afficher tous les éléments de menu » au bas du menu Image, qui fait revenir la commande
        ColorMenu* image = nullptr;
        for (QObject* o : duplicate->associatedObjects())
            if (auto* m = qobject_cast<ColorMenu*>(o)) image = m;
        QVERIFY(image);
        emit image->aboutToShow();
        QVERIFY(image->showAllAction() && image->showAllAction()->isVisible());
        image->revealAll();
        QVERIFY(duplicate->isVisible());
        emit image->aboutToHide();
        QVERIFY(!duplicate->isVisible());
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            QMenu* file = nullptr;
            for (QObject* o : w.command(QStringLiteral("file.open"))->associatedObjects())
                if (auto* m = qobject_cast<QMenu*>(o)) file = m;
            file->popup(QPoint(0, 0));
            QApplication::processEvents();
            file->grab().save(out + QStringLiteral("/menu-couleur.png"));
            file->hide();
            image->popup(QPoint(0, 0));
            QApplication::processEvents();
            image->grab().save(out + QStringLiteral("/menu-masque.png"));
            image->hide();
        }
        // Enregistré : une nouvelle fenêtre le reprend
        {
            MainWindow other;
            QVERIFY(!other.command(QStringLiteral("image.duplicate"))->isVisible());
            QCOMPARE(other.command(QStringLiteral("file.open"))->property(ColorMenu::kColor).toInt(), 1);
        }
        QSettings().remove(QStringLiteral("menus"));
        w.applyMenuCustomization();
        QVERIFY(duplicate->isVisible());
    }

    void customizeToolbar()
    {
        QSettings().remove(QStringLiteral("toolbar"));
        MainWindow w;
        w.show();
        QCOMPARE(w.toolBox()->groupCount(), int(toolGroups().size()));
        // Cadre mis de côté, Main rangée dans le groupe du Zoom
        ToolbarLayout l = ToolbarLayout::defaults();
        l.groups.erase(std::find(l.groups.begin(), l.groups.end(), std::vector<Tool>{Tool::Frame}));
        l.extras.push_back(Tool::Frame);
        auto hand = std::find_if(l.groups.begin(), l.groups.end(), [](const auto& g) { return g.front() == Tool::Hand; });
        hand->erase(hand->begin());
        std::find(l.groups.begin(), l.groups.end(), std::vector<Tool>{Tool::Zoom})->push_back(Tool::Hand);
        w.setToolbarLayout(l);
        QCOMPARE(w.toolBox()->groupCount(), int(toolGroups().size()) - 1);
        // Le bouton « … » : Modifier la barre d'outils…, puis les outils supplémentaires
        QStringList entries;
        for (QAction* a : w.toolBox()->extrasButton()->menu()->actions())
            if (!a->isSeparator()) entries << a->text();
        QCOMPARE(entries, (QStringList{QStringLiteral("Modifier la barre d'outils…"), toolName(Tool::Frame)}));
        // Enregistrée : une nouvelle fenêtre la reprend
        {
            MainWindow other;
            QCOMPARE(other.toolBox()->toolbarLayout(), l);
        }
        // La boîte : Effacer les outils, Restaurer les valeurs par défaut, et la remise en forme après un dépôt
        ToolbarDialog dlg(l, nullptr);
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            dlg.show();
            dlg.grab().save(out + QStringLiteral("/barre-outils.png"));
            w.resize(900, 900);
            QApplication::processEvents();
            w.toolBox()->grab().save(out + QStringLiteral("/barre-outils-fenetre.png"));
        }
        QCOMPARE(dlg.toolbarLayout(), l);
        QCOMPARE(dlg.extrasList()->topLevelItemCount(), 1);
        dlg.findChild<QPushButton*>(QStringLiteral("toolbarClear"))->click();
        QVERIFY(dlg.toolbarLayout().groups.empty());
        QCOMPARE(dlg.extrasList()->topLevelItemCount(), 71); // tous les outils
        dlg.findChild<QPushButton*>(QStringLiteral("toolbarRestore"))->click();
        QCOMPARE(dlg.toolbarLayout(), ToolbarLayout::defaults());
        // Un outil déposé sur un autre dans les outils supplémentaires : la liste reste plate
        QTreeWidgetItem* move = dlg.toolsList()->takeTopLevelItem(0); // Déplacement et Plan de travail
        dlg.extrasList()->addTopLevelItem(move);
        QVERIFY(QMetaObject::invokeMethod(&dlg, [&] { dlg.setToolbarLayout(dlg.toolbarLayout()); }));
        QCOMPARE(dlg.toolbarLayout().extras, (std::vector<Tool>{Tool::Move, Tool::Artboard}));
        QCOMPARE(dlg.extrasList()->topLevelItemCount(), 2);
        // La commande ouvre la boîte ; Annuler ne change rien
        QTimer::singleShot(0, [] {
            auto* d = qobject_cast<ToolbarDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            d->reject();
        });
        w.command(QStringLiteral("edit.toolbar"))->trigger();
        QCOMPARE(w.toolBox()->toolbarLayout(), l);
        w.setToolbarLayout(ToolbarLayout::defaults());
        QVERIFY(!QSettings().contains(QStringLiteral("toolbar/groups"))); // par défaut : rien d'enregistré
    }

    void colorLookupExport()
    {
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(20, 20, true);
        QVERIFY(!w.command(QStringLiteral("file.export.colorLookupTables"))->isEnabled()); // sans calque de réglage
        c->session()->newAdjustmentLayer(img::Adjustment{}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
        QVERIFY(w.command(QStringLiteral("file.export.colorLookupTables"))->isEnabled());
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("negatif.CUBE"));
        QVERIFY(w.exportColorLookup(file, 2, QStringLiteral("Négatif"), QString()));
        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(f.readAll());
        QVERIFY(text.startsWith(QStringLiteral("TITLE \"Négatif\"\n")));
        QVERIFY(text.contains(QStringLiteral("LUT_3D_SIZE 2\n")));
        QVERIFY(text.contains(QStringLiteral("DOMAIN_MAX 1.0 1.0 1.0\n1.000000 1.000000 1.000000\n0.000000 1.000000 1.000000\n")));
        QVERIFY(text.endsWith(QStringLiteral("0.000000 0.000000 0.000000\n")));
    }

    void pathsToIllustrator()
    {
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(100, 50, true);
        Session* s = c->session();
        QCOMPARE(w.illustratorPathChoices(), (QStringList{QStringLiteral("Limites du document"), QStringLiteral("Tous les tracés")}));
        QVERIFY(w.command(QStringLiteral("file.export.pathsToIllustrator"))->isEnabled()); // sans tracé : les limites du document
        img::Path rect;
        img::Subpath sp;
        sp.closed = true;
        sp.knots = {img::Knot::corner(10, 10), img::Knot::corner(20, 10), img::Knot::corner(20, 20)};
        rect.subpaths.push_back(sp);
        QVERIFY(s->workPathFromPath(rect, QStringLiteral("Plume")));
        QCOMPARE(w.illustratorPathChoices().value(2), QStringLiteral("Tracé de travail"));
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("t.ai"));
        QVERIFY(w.exportPathsToIllustrator(1, file));
        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray text = f.readAll();
        QVERIFY(text.startsWith("%!PS-Adobe-2.0 EPSF-1.2"));
        QVERIFY(text.contains("%%BoundingBox: 0 0 100 50")); // 72 ppp : un pixel, un point
        QVERIFY(text.contains("10.0000 40.0000 m"));
        QVERIFY(w.exportPathsToIllustrator(0, file)); // Limites du document : sans tracé
        f.seek(0);
        f.close();
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(!f.readAll().contains("Path_Begin"));
    }

    void imageStatistics()
    {
        QTemporaryDir dir;
        QStringList paths;
        // Trois images : la médiane retire l'intrus (un pixel rouge sur une seule d'entre elles)
        for (int k = 0; k < 3; ++k) {
            QImage im(k == 2 ? 6 : 4, 4, QImage::Format_RGB32);
            im.fill(QColor(100 + 10 * k, 100, 100));
            if (k == 1) im.setPixel(0, 0, qRgb(255, 0, 0));
            paths << dir.filePath(QStringLiteral("%1.png").arg(k));
            QVERIFY(im.save(paths.last()));
        }
        MainWindow w;
        w.show();
        CanvasWidget* c = w.imageStatistics(paths, MainWindow::stackModeNames().indexOf(QStringLiteral("Médiane")));
        QVERIFY(c);
        const img::Document& d = c->session()->doc();
        QCOMPARE(d.width(), 6); // la plus grande image
        QCOMPARE(d.layerCount(), 1);
        // Un objet dynamique (nommé d'après le calque du haut, le premier fichier) en mode d'empilement Médiane
        QCOMPARE(QString::fromStdString(d.layer(0).name), QStringLiteral("0.png"));
        QVERIFY(d.layer(0).smart && d.layer(0).smart->stackMode == img::StackStat::Median && d.layer(0).smart->contents->layerCount() == 3);
        QCOMPARE(d.layer(0).pixelAt(0, 0), (img::Rgba8{120, 100, 100, 255})); // par couche : rouge 100, 255, 120 → 120 ; vert 100, 0, 100 → 100
        QCOMPARE(d.layer(0).pixelAt(1, 1), (img::Rgba8{110, 100, 100, 255}));
        QCOMPARE(d.layer(0).pixelAt(5, 0), (img::Rgba8{120, 100, 100, 255})); // seule la plus grande image couvre ce pixel
        c = w.imageStatistics(paths, MainWindow::stackModeNames().indexOf(QStringLiteral("Maximum")));
        QCOMPARE(c->session()->doc().layer(0).pixelAt(0, 0), (img::Rgba8{255, 100, 100, 255}));
        c = w.imageStatistics(paths, MainWindow::stackModeNames().indexOf(QStringLiteral("Moyenne")));
        QCOMPARE(c->session()->doc().layer(0).pixelAt(1, 1), (img::Rgba8{110, 100, 100, 255}));
        QVERIFY(w.command(QStringLiteral("file.scripts.statistics"))->isEnabled());
        // La boîte : le mode d'empilement en tête, Médiane par défaut
        QSettings().remove(QStringLiteral("statistics"));
        QTimer::singleShot(0, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Statistiques de l'image"));
            QCOMPARE(dlg->findChild<QComboBox*>(QStringLiteral("stackMode"))->currentText(), QStringLiteral("Médiane"));
            dlg->reject();
        });
        w.command(QStringLiteral("file.scripts.statistics"))->trigger();
    }

    void contactSheet()
    {
        // Mise en page de PhotoCraft : 8 × 10 pouces à 300 ppp, 5 colonnes, 6 rangées, marges de 1,4 % du petit côté
        ContactSheetSettings st;
        ContactSheetLayout l = contactSheetLayout(st);
        QCOMPARE(l.width, 2400);
        QCOMPARE(l.height, 3000);
        QCOMPARE(l.hs, 2400 * 0.014);
        QCOMPARE(l.cellW, (2400 - 6 * l.hs) / 5);
        QCOMPARE(l.captionH, 12 * 300 / 72.0 * 1.5); // 1,5 fois la taille de police
        QCOMPARE(l.perPage, 30);
        QCOMPARE(l.cell(6).first, l.hs + (l.cellW + l.hs)); // d'abord horizontalement : 2e colonne, 2e rangée
        QCOMPARE(l.cell(6).second, l.vs + (l.cellH + l.vs));
        st.acrossFirst = false;
        QCOMPARE(contactSheetLayout(st).cell(6).first, l.hs + (l.cellW + l.hs)); // d'abord verticalement : 6 = colonne 1, rangée 0
        QCOMPARE(contactSheetLayout(st).cell(6).second, l.vs);
        st.units = 3; // pixels
        st.width = 300;
        st.height = 200;
        st.columns = 2;
        st.rows = 1;
        st.caption = false;
        st.acrossFirst = true;
        l = contactSheetLayout(st);
        QCOMPARE(l.width, 300);
        QCOMPARE(l.hs, 2.8); // 200 × 1,4 %
        // Trois images : deux pages, vignettes centrées dans leur case, proportions gardées
        QTemporaryDir dir;
        for (const auto& [name, w, h, color] : {std::tuple{"a", 100, 50, Qt::red}, std::tuple{"b", 50, 100, Qt::green}, std::tuple{"c", 80, 80, Qt::blue}}) {
            QImage im(w, h, QImage::Format_RGB32);
            im.fill(color);
            QVERIFY(im.save(dir.filePath(QLatin1String(name) + QStringLiteral(".png"))));
        }
        st.source = 1;
        st.folder = dir.path();
        st.flatten = false;
        MainWindow w;
        w.show();
        QCOMPARE(w.contactSheet(st), 2);
        Session* page = w.currentSession();
        QCOMPARE(page->title(), QStringLiteral("ContactSheet-002"));
        QCOMPARE(page->doc().layerCount(), 2); // Arrière-plan et c
        QCOMPARE(QString::fromStdString(page->doc().layer(1).name), QStringLiteral("c"));
        const double cellW = (300 - 3 * 2.8) / 2, cellH = 200 - 2 * 2.8;
        const int side = static_cast<int>(std::lround(std::min(cellW, cellH))); // 80 × 80 agrandi à la case
        const img::Rect b = img::contentBounds(page->doc().layer(1));
        QCOMPARE(b.w, side);
        QCOMPARE(b.h, side);
        QCOMPARE(b.x, static_cast<int>(std::lround(2.8 + (cellW - side) / 2)));
        // Aplatie, avec les légendes : un seul calque « Planche contact II », légende en noir sous la vignette
        st.flatten = true;
        st.caption = true;
        st.fontSize = 10;
        st.resolution = 72;
        st.columns = 3;
        QCOMPARE(w.contactSheet(st), 1);
        page = w.currentSession();
        QCOMPARE(page->doc().layerCount(), 1);
        QCOMPARE(QString::fromStdString(page->doc().layer(0).name), QStringLiteral("Planche contact II"));
        QVERIFY(!page->doc().layer(0).background);
        // Calques non aplatis : la légende est un calque de texte
        st.flatten = false;
        w.contactSheet(st);
        page = w.currentSession();
        QCOMPARE(page->doc().layerCount(), 7);
        QVERIFY(page->doc().layer(2).text);
        QCOMPARE(QString::fromStdString(page->doc().layer(2).text->text), QStringLiteral("a"));
        // Grouper les images par dossier : un dossier commence une page
        QDir(dir.path()).mkdir(QStringLiteral("sous"));
        QImage im(10, 10, QImage::Format_RGB32);
        im.fill(Qt::white);
        QVERIFY(im.save(dir.filePath(QStringLiteral("sous/d.png"))));
        st.groupByFolder = true;
        QCOMPARE(w.contactSheet(st), 2);
        st.groupByFolder = false;
        QCOMPARE(w.contactSheet(st), 2); // 4 images, 3 par page
        // La boîte rend les réglages choisis
        ContactSheetDialog dlg(ContactSheetSettings(), true, nullptr);
        dlg.show();
        dlg.findChild<QSpinBox*>(QStringLiteral("sheetColumns"))->setValue(4);
        dlg.findChild<QCheckBox*>(QStringLiteral("sheetFlatten"))->setChecked(false);
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) dlg.grab().save(out + QStringLiteral("/planche-contact.png"));
        for (QPushButton* b : dlg.findChildren<QPushButton*>())
            if (b->text() == QStringLiteral("OK")) b->click();
        QCOMPARE(dlg.result(), int(QDialog::Accepted));
        QCOMPARE(dlg.settings().columns, 4);
        QVERIFY(!dlg.settings().flatten);
    }

    void openAs()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.dat")); // une image PNG sous une extension inconnue
        QImage im(30, 20, QImage::Format_RGB32);
        im.fill(QColor(10, 200, 30));
        QVERIFY(im.save(path, "PNG"));
        MainWindow w;
        w.show();
        // Le mauvais format : refusé
        QTimer::singleShot(0, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        QVERIFY(!w.openFile(path, QStringLiteral("jpg")));
        // Le format choisi (PNG) : ouvert, quelle que soit l'extension
        QVERIFY(w.openFile(path, QStringLiteral("png")));
        QVERIFY(w.currentSession());
        QCOMPARE(w.currentSession()->doc().width(), 30);
        QVERIFY(w.command(QStringLiteral("file.openAs"))->isEnabled()); // sans document
        QCOMPARE(w.currentSession()->path(), path);
    }

    void fitImage()
    {
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(400, 200, true);
        QSettings().remove(QStringLiteral("fitImage"));
        const auto run = [&](int bw, int bh, bool noEnlarge) {
            QTimer::singleShot(0, [=] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                dlg->findChild<QSpinBox*>(QStringLiteral("fitWidth"))->setValue(bw);
                dlg->findChild<QSpinBox*>(QStringLiteral("fitHeight"))->setValue(bh);
                dlg->findChild<QCheckBox*>(QStringLiteral("fitNoEnlarge"))->setChecked(noEnlarge);
                dlg->accept();
            });
            w.command(QStringLiteral("file.automate.fitImage"))->trigger();
        };
        run(100, 100, false); // 400 × 200 dans 100 × 100 : 100 × 50
        QCOMPARE(c->session()->doc().width(), 100);
        QCOMPARE(c->session()->doc().height(), 50);
        run(1000, 1000, true); // Ne pas agrandir
        QCOMPARE(c->session()->doc().width(), 100);
        run(1000, 300, false); // agrandie jusqu'à la hauteur
        QCOMPARE(c->session()->doc().width(), 600);
        QCOMPARE(c->session()->doc().height(), 300);
        QSettings().remove(QStringLiteral("fitImage"));
    }

    void matchViews()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* a = w.newDocument(2000, 1000, true);
        QVERIFY(!w.command(QStringLiteral("window.arrange.matchZoom"))->isEnabled()); // un seul document
        CanvasWidget* b = w.newDocument(4000, 500, true);
        QTRY_VERIFY(b->width() > 100);
        QVERIFY(w.command(QStringLiteral("window.arrange.matchAll"))->isEnabled());
        // Le document actif (b) : zoom 200 %, centre en (1000, 100), rotation 30°
        b->zoomTo(2.0, QPointF(b->rect().center()));
        b->centerOn({1000, 100});
        b->setViewAngle(30);
        w.command(QStringLiteral("window.arrange.matchZoom"))->trigger();
        QCOMPARE(a->zoom(), 2.0);
        QCOMPARE(a->viewAngle(), 0.0);
        const QPointF from = b->toDoc(QPointF(b->rect().center())); // (1000, 100), ramené dans l'image par les bords
        w.command(QStringLiteral("window.arrange.matchLocation"))->trigger();
        const QPointF center = a->toDoc(QPointF(a->rect().center()));
        QVERIFY(std::abs(center.x() - from.x() / 4000 * 2000) < 1); // la même position relative
        QVERIFY(std::abs(center.y() - from.y() / 500 * 1000) < 1);
        w.command(QStringLiteral("window.arrange.matchRotation"))->trigger();
        QCOMPARE(a->viewAngle(), 30.0);
        // Tout faire correspondre
        b->zoomTo(0.5, QPointF(b->rect().center()));
        b->setViewAngle(0);
        w.command(QStringLiteral("window.arrange.matchAll"))->trigger();
        QCOMPARE(a->zoom(), 0.5);
        QCOMPARE(a->viewAngle(), 0.0);
    }

    void workspaces()
    {
        QSettings().remove(QStringLiteral("workspace"));
        QSettings().remove(QStringLiteral("window/docks")); // la disposition par défaut, pas celle d'un autre test
        QSettings().remove(QStringLiteral("window/icons"));
        MainWindow w;
        w.resize(1300, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto open = [&](const char* id) {
            if (QLatin1String(id) == QLatin1String("panelIcons")) {
                for (auto* d : w.findChildren<ads::CDockWidget*>())
                    if (d->objectName() == QLatin1String(id)) return !d->isClosed();
                return false;
            }
            return w.command(QStringLiteral("window.panel.") + QLatin1String(id))->isChecked(); // ouvert, même en onglet caché
        };
        QCOMPARE(w.workspace(), QStringLiteral("essentials"));
        QVERIFY(w.command(QStringLiteral("window.workspace.essentials"))->isChecked());
        QCOMPARE(w.command(QStringLiteral("workspace.reset"))->text(), QStringLiteral("Réinitialiser Les indispensables"));
        QVERIFY(!w.command(QStringLiteral("workspace.delete"))->isEnabled()); // aucun espace de l'utilisateur
        // Peinture : Couleur et Calques, ni Propriétés ni colonne d'icônes (règle de PhotoCraft)
        w.command(QStringLiteral("window.workspace.painting"))->trigger();
        QCOMPARE(w.workspace(), QStringLiteral("painting"));
        QVERIFY(open("color") && open("swatches") && open("layers") && open("channels"));
        QVERIFY(!open("properties") && !open("adjustments"));
        QVERIFY(w.shownIconPanels().isEmpty());
        QVERIFY(!open("panelIcons"));
        QCOMPARE(w.command(QStringLiteral("workspace.reset"))->text(), QStringLiteral("Réinitialiser Peinture"));
        // Photographie : Navigation et Historique en icônes, Propriétés, Calques
        w.command(QStringLiteral("window.workspace.photography"))->trigger();
        QVERIFY(open("properties") && open("layers") && !open("color"));
        QCOMPARE(w.shownIconPanels(), (QStringList{QStringLiteral("navigator"), QStringLiteral("histogram"), QStringLiteral("info"), QStringLiteral("history"),
                                                   QStringLiteral("actions"), QStringLiteral("layerComps")}));
        // Une modification est gardée par l'espace jusqu'à Réinitialiser
        w.command(QStringLiteral("window.panel.layers"))->trigger(); // ferme Calques
        QVERIFY(!open("layers"));
        w.command(QStringLiteral("window.workspace.essentials"))->trigger();
        QVERIFY(open("layers") && open("color") && open("properties"));
        QCOMPARE(w.shownIconPanels().size(), 8); // avec Formes et Paramètres de forme
        w.command(QStringLiteral("window.workspace.photography"))->trigger();
        QVERIFY(!open("layers"));
        w.command(QStringLiteral("workspace.reset"))->trigger();
        QVERIFY(open("layers"));
        // Nouvel espace : la disposition actuelle, sous son nom, coché après les prédéfinis
        w.command(QStringLiteral("window.panel.properties"))->trigger();
        QTimer::singleShot(0, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* name = dlg->findChild<QLineEdit*>(QStringLiteral("workspaceName"));
            QCOMPARE(name->text(), QStringLiteral("Espace de travail 1"));
            name->setText(QStringLiteral("Retouche"));
            dlg->accept();
        });
        w.command(QStringLiteral("workspace.new"))->trigger();
        QCOMPARE(w.workspace(), QStringLiteral("custom:Retouche"));
        QCOMPARE(w.customWorkspaces(), QStringList{QStringLiteral("Retouche")});
        QCOMPARE(w.command(QStringLiteral("workspace.reset"))->text(), QStringLiteral("Réinitialiser Retouche"));
        QVERIFY(!w.command(QStringLiteral("workspace.delete"))->isEnabled()); // l'espace actif ne se supprime pas
        QVERIFY(!w.deleteWorkspace(QStringLiteral("Retouche")));
        QMenu* menu = nullptr;
        for (QObject* o : w.command(QStringLiteral("window.workspace.motion"))->associatedObjects())
            if (auto* m = qobject_cast<QMenu*>(o)) menu = m;
        QVERIFY(menu);
        const QList<QAction*> items = menu->actions();
        const qsizetype at = items.indexOf(w.command(QStringLiteral("window.workspace.motion")));
        QCOMPARE(items.value(at + 1)->text(), QStringLiteral("Retouche"));
        QVERIFY(items.value(at + 1)->isChecked());
        QVERIFY(!w.command(QStringLiteral("window.workspace.photography"))->isChecked());
        // L'espace de l'utilisateur revient tel qu'enregistré
        w.command(QStringLiteral("window.workspace.essentials"))->trigger();
        QVERIFY(open("properties"));
        menu->actions().value(at + 1)->trigger();
        QCOMPARE(w.workspace(), QStringLiteral("custom:Retouche"));
        QVERIFY(!open("properties") && open("layers"));
        // Supprimer : la boîte liste les espaces qui ne sont pas actifs
        w.command(QStringLiteral("window.workspace.essentials"))->trigger();
        QVERIFY(w.command(QStringLiteral("workspace.delete"))->isEnabled());
        QVERIFY(w.deleteWorkspace(QStringLiteral("Retouche")));
        QVERIFY(w.customWorkspaces().isEmpty());
        QCOMPARE(menu->actions().value(at + 1)->text(), QString()); // le séparateur suit de nouveau Animation
        // Verrouiller
        w.command(QStringLiteral("workspace.lock"))->trigger();
        QVERIFY(w.workspaceLocked());
        for (auto* d : w.findChildren<ads::CDockWidget*>())
            if (d->objectName() == QLatin1String("layers")) QVERIFY(!d->features().testFlag(ads::CDockWidget::DockWidgetMovable));
        QSettings().remove(QStringLiteral("window/docks"));
        QSettings().remove(QStringLiteral("window/icons"));
        w.setWorkspaceLocked(false);
        QVERIFY(!w.command(QStringLiteral("workspace.lock"))->isChecked());
        QSettings().remove(QStringLiteral("workspace"));
    }

    void statusBarInfo()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(1000, 800, true);
        QTRY_VERIFY(canvas->width() > 100);
        // Champ du zoom : une valeur tapée puis Entrée
        QLineEdit* zoom = w.zoomField();
        zoom->setText(QStringLiteral("50"));
        emit zoom->editingFinished();
        QCOMPARE(canvas->zoom(), 0.5);
        zoom->setText(QStringLiteral("33,3 %"));
        emit zoom->editingFinished();
        QVERIFY(std::abs(canvas->zoom() - 0.333) < 1e-9);
        QCOMPARE(zoom->text(), QStringLiteral("33,30 %"));
        // Informations du document, au choix
        w.setStatusInfo(MainWindow::StatusInfo::DocumentSizes);
        QCOMPARE(w.statusInfoText(), QStringLiteral("Doc : 2,3M/2,3M")); // l'arrière-plan seul : 1000 × 800 × 3 des deux côtés
        w.setStatusInfo(MainWindow::StatusInfo::DocumentDimensions);
        QCOMPARE(w.statusInfoText(), QStringLiteral("1000 px x 800 px (72 ppp)"));
        w.setStatusInfo(MainWindow::StatusInfo::LayerCount);
        QCOMPARE(w.statusInfoText(), QStringLiteral("Calques : 1"));
        canvas->session()->addLayer();
        QCOMPARE(w.findChild<QLabel*>(QStringLiteral("statusInfo"))->text(), QStringLiteral("Calques : 2"));
        w.setStatusInfo(MainWindow::StatusInfo::CurrentTool);
        w.setTool(Tool::Brush);
        QCOMPARE(w.findChild<QLabel*>(QStringLiteral("statusInfo"))->text(), toolName(Tool::Brush));
        // Le choix est gardé
        QCOMPARE(QSettings().value(QStringLiteral("status/info")).toInt(), int(MainWindow::StatusInfo::CurrentTool));
        w.setStatusInfo(MainWindow::StatusInfo::DocumentSizes);
    }

    void colorPicker()
    {
        ColorPickerDialog dlg(QColor(255, 0, 0), nullptr, QStringLiteral("Sélecteur de couleurs (couleur de premier plan)"));
        dlg.show();
        const auto spin = [&](const char* name) { return dlg.findChild<QSpinBox*>(QLatin1String(name))->value(); };
        // Champs de Photoshop pour le rouge pur
        QCOMPARE(spin("pickerH"), 0);
        QCOMPARE(spin("pickerS"), 100);
        QCOMPARE(spin("pickerB"), 100);
        QCOMPARE(spin("pickerR"), 255);
        QCOMPARE(spin("pickerG"), 0);
        QCOMPARE(dlg.findChild<QLineEdit*>(QStringLiteral("pickerHex"))->text(), QStringLiteral("FF0000"));
        QCOMPARE(spin("pickerLabL"), 54); // Lab D50 de Photoshop : 54, 81, 70 à un près
        QVERIFY(std::abs(spin("pickerLabA") - 81) <= 1);
        QVERIFY(std::abs(spin("pickerLabB") - 70) <= 1);
        QCOMPARE(spin("pickerM"), 100);
        QCOMPARE(spin("pickerY"), 100);
        // Teinte choisie : le carré va du blanc (en haut à gauche) à la teinte pure (en haut à droite), noir en bas
        QCOMPARE(dlg.colorAtField(0, 0), QColor(255, 255, 255));
        QCOMPARE(dlg.colorAtField(1, 0), QColor(255, 0, 0));
        QCOMPARE(dlg.colorAtField(0.5, 1), QColor(0, 0, 0));
        // Un clic dans le carré : saturation et luminosité ; la bande : la teinte
        dlg.pickField(0.5, 0.5);
        QCOMPARE(spin("pickerS"), 50);
        QCOMPARE(spin("pickerB"), 50);
        dlg.pickStrip(2.0 / 3.0); // 120° : vert
        QCOMPARE(spin("pickerH"), 120);
        QCOMPARE(dlg.color().green(), 128);
        // Un gris garde sa teinte
        dlg.findChild<QSpinBox*>(QStringLiteral("pickerS"))->setValue(0);
        QCOMPARE(spin("pickerH"), 120);
        // Saisie RVB et hexadécimale
        dlg.findChild<QSpinBox*>(QStringLiteral("pickerR"))->setValue(10);
        QCOMPARE(dlg.color().red(), 10);
        auto* hex = dlg.findChild<QLineEdit*>(QStringLiteral("pickerHex"));
        hex->setText(QStringLiteral("3366CC"));
        emit hex->editingFinished();
        QCOMPARE(dlg.color(), QColor(0x33, 0x66, 0xcc));
        // CMJN saisi
        dlg.findChild<QSpinBox*>(QStringLiteral("pickerK"))->setValue(100);
        QCOMPARE(dlg.color(), QColor(0, 0, 0));
        // Bande du rouge : le carré montre bleu (x) et vert (y)
        dlg.setColor(QColor(200, 10, 20));
        dlg.setChannel(ColorPickerDialog::Channel::Red);
        QCOMPARE(dlg.colorAtField(1, 0), QColor(200, 255, 255));
        dlg.pickStrip(1); // rouge à 0
        QCOMPARE(dlg.color().red(), 0);
        // Couleurs Web uniquement : multiples de 51
        dlg.setColor(QColor(100, 30, 240));
        dlg.findChild<QCheckBox*>(QStringLiteral("pickerWeb"))->setChecked(true);
        QCOMPARE(dlg.color(), QColor(102, 51, 255));
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            dlg.setColor(QColor(40, 120, 200));
            dlg.setChannel(ColorPickerDialog::Channel::Hue);
            dlg.findChild<QCheckBox*>(QStringLiteral("pickerWeb"))->setChecked(false);
            dlg.adjustSize();
            dlg.grab().save(dir + QStringLiteral("/selecteur-couleurs.png"));
        }
        // Ajouter au nuancier : la boîte « Nom du nuancier », puis la nuance au bout du nuancier
        {
            QSettings().remove(QStringLiteral("swatches"));
            SwatchesPanel panel(nullptr);
            const int before = panel.swatchCount();
            dlg.findChild<QCheckBox*>(QStringLiteral("pickerWeb"))->setChecked(false);
            dlg.setColor(QColor(12, 34, 56));
            QTimer::singleShot(0, [] {
                auto* name = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
                QVERIFY(name);
                QCOMPARE(name->textValue(), QStringLiteral("Nuancier 1"));
                name->accept();
            });
            dlg.findChild<QPushButton*>(QStringLiteral("pickerAddSwatch"))->click();
            QCOMPARE(panel.swatchCount(), before + 1);
            QCOMPARE(panel.swatch(before), QColor(12, 34, 56));
            QSettings().remove(QStringLiteral("swatches"));
        }
        // Annuler rend une couleur invalide, OK la couleur choisie
        QTimer::singleShot(0, [] {
            auto* d = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            d->setColor(QColor(1, 2, 3));
            d->accept();
        });
        QCOMPARE(ColorPickerDialog::getColor(Qt::white, nullptr, QString()), QColor(1, 2, 3));
        QTimer::singleShot(0, [] {
            if (auto* d = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget())) d->reject();
        });
        QVERIFY(!ColorPickerDialog::getColor(Qt::white, nullptr, QString()).isValid());
    }

    void panelContextMenus()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        Session* s = canvas->session();
        s->addLayer();
        s->addLayer();
        QCOMPARE(s->history().count(), 3);
        // Historique : Supprimer l'état 1 retire aussi le suivant, le document revient à l'ouverture
        auto* history = w.findChild<HistoryPanel*>();
        QVERIFY(history);
        auto* hlist = history->findChild<QListWidget*>();
        QTRY_COMPARE(hlist->count(), 3);
        const auto rightClick = [](QListWidget* list, int row) {
            const QPoint at = list->visualItemRect(list->item(row)).center();
            QContextMenuEvent ev(QContextMenuEvent::Mouse, at, list->viewport()->mapToGlobal(at));
            QApplication::sendEvent(list->viewport(), &ev);
        };
        history->contextChoice_ = 5; // Avancer, Reculer, ---, Nouveau document, Nouvel instantané, Supprimer
        rightClick(hlist, 1);
        QCOMPARE(s->history().count(), 1);
        QCOMPARE(s->doc().layerCount(), 1);
        // Couches : Nouvelle couche, puis Supprimer la couche
        ChannelsPanel* channels = nullptr; // le panneau peut flotter hors de la fenêtre
        for (QWidget* x : QApplication::allWidgets())
            if (x->objectName() == QStringLiteral("channelsPanel")) channels = qobject_cast<ChannelsPanel*>(x);
        QVERIFY(channels);
        auto* clist = channels->findChild<QListWidget*>(QStringLiteral("channelList"));
        QTRY_VERIFY(clist->count() >= 4);
        channels->contextChoice_ = 3; // Dupliquer, Supprimer, ---, Nouvelle couche
        rightClick(clist, 0);
        QCOMPARE(s->doc().channels.size(), size_t(1));
        QTRY_VERIFY(clist->count() >= 5);
        channels->contextChoice_ = 1; // Supprimer la couche
        rightClick(clist, clist->count() - 1);
        QCOMPARE(s->doc().channels.size(), size_t(0));
    }

    void editTextByDoubleClick()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        Session* s = canvas->session();
        img::TextContent t;
        t.text = "Bonjour";
        t.size = 48;
        t.m = {1, 0, 0, 1, 40, 100};
        const int layer = s->newTextLayer(t);
        s->commit(QStringLiteral("Texte"));
        s->setActiveLayer(0);
        // Vignette du panneau : outil Texte, tout le texte sélectionné
        w.setTool(Tool::Move);
        QVERIFY(canvas->editTextLayer(layer));
        QVERIFY(canvas->isEditingText());
        canvas->commitText();
        // Outil Déplacement : double-clic sur le texte dans l'image
        w.setTool(Tool::Move);
        QVERIFY(!canvas->isEditingText());
        QPointF on;
        for (int y = 60; y < 110 && on.isNull(); ++y)
            for (int x = 40; x < 200 && on.isNull(); ++x)
                if (canvas->textLayerUnder({x + 0.5, y + 0.5}) == layer) on = {x + 0.5, y + 0.5};
        QVERIFY(!on.isNull());
        QTest::mouseDClick(canvas, Qt::LeftButton, {}, canvas->fromDoc(on).toPoint());
        QTRY_VERIFY(canvas->isEditingText());
        QCOMPARE(w.tools().tool, Tool::Type);
        QCOMPARE(s->doc().active(), layer);
    }

    void layerStyleCheckboxClick()
    {
        // Cocher un effet dans la liste de la boîte Style de calque, à la souris (plantait : la ligne cliquée était
        // détruite pendant le clic)
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(120, 80, true);
        Session* s = canvas->session();
        s->addLayer();
        const int layer = s->doc().active();
        bool done = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            auto* list = dlg->findChild<QTreeWidget*>(QStringLiteral("styleList"));
            QVERIFY(list);
            QTRY_VERIFY(list->isVisible());
            for (const QString& name : {QStringLiteral("Ombre portée"), QStringLiteral("Contour"), QStringLiteral("Lueur externe")}) {
                const auto items = list->findItems(name, Qt::MatchExactly | Qt::MatchRecursive);
                QVERIFY(!items.isEmpty());
                QTreeWidgetItem* it = items.first();
                QStyleOptionViewItem opt;
                opt.initFrom(list->viewport());
                opt.rect = list->visualItemRect(it);
                opt.features |= QStyleOptionViewItem::HasCheckIndicator;
                const QRect box = list->style()->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &opt, list);
                QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, box.center());
                QApplication::processEvents();
                const auto again = list->findItems(name, Qt::MatchExactly | Qt::MatchRecursive);
                QVERIFY(!again.isEmpty());
                QCOMPARE(again.first()->checkState(0), Qt::Checked);
            }
            dlg->accept();
            done = true;
        });
        w.command(QStringLiteral("layer.layerStyle.blendingOptions"))->trigger();
        QVERIFY(done);
        QVERIFY(s->doc().layer(layer).style);
        QCOMPARE(s->doc().layer(layer).style->items.size(), size_t(3));
    }

    void advancedBlending()
    {
        // Style de calque › Options de fusion : couches, Fusion si (curseur du calque sous-jacent), calques écrêtés
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 20, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 20, 20}, {100, 100, 100, 255});
        s->addLayer();
        const int layer = d.active();
        d.layer(layer).pixels.fillRect({0, 0, 40, 20}, {255, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 40, 20));
        s->commit(QStringLiteral("Remplir"));
        bool done = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* green = dlg->findChild<QCheckBox*>(QStringLiteral("styleChannel1"));
            QVERIFY(green && green->isEnabled() && green->isChecked());
            green->setChecked(false); // le vert de dessous est gardé
            auto* knock = dlg->findChild<QComboBox*>(QStringLiteral("styleKnockout"));
            QVERIFY(knock && knock->isEnabled());
            knock->setCurrentIndex(2);
            knock->setCurrentIndex(0);
            auto* clipped = dlg->findChild<QCheckBox*>(QStringLiteral("styleAdvanced1"));
            QVERIFY(clipped && clipped->isEnabled() && clipped->isChecked());
            for (int k = 0; k < 5; ++k) QVERIFY(dlg->findChild<QCheckBox*>(QStringLiteral("styleAdvanced%1").arg(k))->isEnabled());
            auto* under = dynamic_cast<BlendIfSlider*>(dlg->findChild<QWidget*>(QStringLiteral("styleBlendIfUnder")));
            QVERIFY(under);
            under->dragHalf(0, 150, false); // point noir à 150 : caché sur le gris 100
            QCOMPARE(int(under->range().black[0]), 150);
            QCOMPARE(int(under->range().black[1]), 150);
            under->dragHalf(1, 170, true); // Alt : la moitié haute seule
            QCOMPARE(int(under->range().black[0]), 150);
            QCOMPARE(int(under->range().black[1]), 170);
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) dlg->grab().save(dir + QStringLiteral("/options-fusion.png"));
            dlg->accept();
            done = true;
        });
        w.command(QStringLiteral("layer.layerStyle.blendingOptions"))->trigger();
        QVERIFY(done);
        const img::AdvancedBlending& a = d.layer(layer).advanced;
        QCOMPARE(int(a.excluded), 2);
        QCOMPARE(int(a.blendIf[0][1].black[1]), 170);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Style de calque"));
        const QImage shown = s->render();
        QCOMPARE(shown.pixelColor(5, 5), QColor(100, 100, 100)); // gris 100 sous le point noir : calque caché
        QCOMPARE(shown.pixelColor(30, 5), QColor(255, 255, 0));  // sur du blanc : rouge, vert de dessous
    }

    void layerStyleDialogFreesWidgets()
    {
        // Construire puis détruire la boîte ne laisse aucun widget orphelin (la page des lueurs en laissait un)
        const qsizetype before = QApplication::allWidgets().size();
        {
            LayerStyleDialog dlg(nullptr, LayerStyleDialog::State{}, img::FxKind::OuterGlow, [](const LayerStyleDialog::State&) {});
        }
        QCOMPARE(QApplication::allWidgets().size(), before);
    }

    void layerStyles()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(120, 80, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        // Un carré rouge sur un calque, au-dessus de l'arrière-plan blanc
        s->addLayer();
        const int layer = d.active();
        s->combineSelection(img::Mask::rect(d.width(), d.height(), {40, 20, 30, 30}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        img::FillOptions fo;
        QVERIFY(s->fill({255, 0, 0, 255}, fo, QStringLiteral("Remplir")));
        s->deselect();
        const QColor white(255, 255, 255);
        QCOMPARE(s->render().pixelColor(55, 60), white);
        // Calque › Style de calque › Ombre portée… : la boîte s'ouvre sur l'ombre, cochée ; OK l'applique
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* distance = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("shadowDistance"));
            QVERIFY(distance);
            distance->setValue(8);
            dlg->accept();
        });
        w.command(QStringLiteral("layer.layerStyle.dropShadow"))->trigger();
        QVERIFY(d.layer(layer).style);
        QCOMPARE(d.layer(layer).style->items.size(), size_t(1));
        QCOMPARE(d.layer(layer).style->items[0].kind, img::FxKind::DropShadow);
        QCOMPARE(d.layer(layer).style->items[0].distance, 8.f);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Style de calque"));
        // L'ombre (angle 120° : vers le bas à droite) assombrit le blanc sous le carré
        QVERIFY(s->render().pixelColor(55, 54).red() < 200);
        QCOMPARE(s->render().pixelColor(5, 5), white);
        // Annuler la boîte rend le style d'avant
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("strokeSize"))->setValue(4);
            dlg->reject();
        });
        w.command(QStringLiteral("layer.layerStyle.stroke"))->trigger();
        QCOMPARE(d.layer(layer).style->items.size(), size_t(1));
        // Contour en plus : deux effets
        QTimer::singleShot(0, &w, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
        });
        w.command(QStringLiteral("layer.layerStyle.stroke"))->trigger();
        QCOMPARE(d.layer(layer).style->items.size(), size_t(2));
        QCOMPARE(s->render().pixelColor(38, 35), QColor(0, 0, 0)); // contour noir de 3 px à l'extérieur
        // Copier, coller sur un autre calque (avec les Options de fusion : mode, opacité, fusion avancée), effacer
        d.layer(layer).blend = img::BlendMode::Multiply;
        d.layer(layer).advanced.knockout = 1;
        w.command(QStringLiteral("layer.layerStyle.copyLayerStyle"))->trigger();
        d.layer(layer).blend = img::BlendMode::Normal;
        d.layer(layer).advanced = {};
        s->addLayer();
        const int other = d.active();
        QVERIFY(w.command(QStringLiteral("layer.layerStyle.pasteLayerStyle"))->isEnabled());
        w.command(QStringLiteral("layer.layerStyle.pasteLayerStyle"))->trigger();
        QVERIFY(d.layer(other).style);
        QCOMPARE(d.layer(other).style->items.size(), size_t(2));
        QCOMPARE(d.layer(other).blend, img::BlendMode::Multiply);
        QCOMPARE(int(d.layer(other).advanced.knockout), 1);
        w.command(QStringLiteral("layer.layerStyle.clear"))->trigger();
        QVERIFY(!d.layer(other).style);
        s->undo();
        QVERIFY(d.layer(other).style);
        s->undo();
        QVERIFY(!d.layer(other).style);
        // Masquer tous les effets : le blanc sous le carré revient ; l'annuler les rend
        s->setActiveLayer(layer);
        w.command(QStringLiteral("layer.layerStyle.hideAllEffects"))->trigger();
        QCOMPARE(s->render().pixelColor(55, 54), white);
        QCOMPARE(w.command(QStringLiteral("layer.layerStyle.hideAllEffects"))->text(), QStringLiteral("Afficher tous les effets"));
        s->undo();
        QVERIFY(s->render().pixelColor(55, 54).red() < 200);
        s->setActiveLayer(layer);
        // Éclairage global : l'ombre suit l'angle (0° : à gauche du carré)
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("lightAngle"))->setValue(0);
            dlg->accept();
        });
        w.command(QStringLiteral("layer.layerStyle.globalLight"))->trigger();
        QCOMPARE(d.light.angle, 0.f);
        QVERIFY(s->render().pixelColor(34, 35).red() < 200);
        QCOMPARE(s->render().pixelColor(55, 54), white);
        // Pixelliser le style : les effets passent dans les pixels, le style disparaît, l'image ne change pas
        const QImage before = s->render();
        s->setActiveLayer(layer); // l'annulation a rendu le calque actif d'avant
        QVERIFY(w.command(QStringLiteral("layer.rasterize.layerStyle"))->isEnabled());
        w.command(QStringLiteral("layer.rasterize.layerStyle"))->trigger();
        QVERIFY(!d.layer(layer).style);
        {
            const QImage after = s->render();
            int worst = 0;
            for (int y = 0; y < after.height(); ++y)
                for (int x = 0; x < after.width(); ++x) {
                    const QColor a = after.pixelColor(x, y), b = before.pixelColor(x, y);
                    worst = std::max({worst, std::abs(a.red() - b.red()), std::abs(a.green() - b.green()), std::abs(a.blue() - b.blue())});
                }
            QVERIFY(worst <= 1); // arrondis du passage par des pixels prémultipliés
        }
        s->undo();
        QVERIFY(d.layer(layer).style);
        // Fichier › Scripts › Aplatir tous les effets de calque : même résultat, en un état d'historique
        w.command(QStringLiteral("file.scripts.flattenAllLayerEffects"))->trigger();
        QVERIFY(!d.layer(layer).style);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Aplatir tous les effets de calque"));
        {
            const QImage after = s->render();
            int worst = 0;
            for (int y = 0; y < after.height(); ++y)
                for (int x = 0; x < after.width(); ++x) {
                    const QColor a = after.pixelColor(x, y), b = before.pixelColor(x, y);
                    worst = std::max({worst, std::abs(a.red() - b.red()), std::abs(a.green() - b.green()), std::abs(a.blue() - b.blue())});
                }
            QVERIFY(worst <= 1);
        }
        s->undo();
        QVERIFY(d.layer(layer).style);
        // Créer un calque : l'ombre portée sous le calque, le contour (extérieur) aussi ; le calque n'a plus de style
        {
            const int count = d.layerCount();
            const QImage ref = s->render();
            w.command(QStringLiteral("layer.layerStyle.createLayer"))->trigger();
            QCOMPARE(d.layerCount(), count + 2);
            QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Créer des calques"));
            QVERIFY(!d.activeLayer()->style);
            QCOMPARE(QString::fromStdString(d.layer(d.active() - 1).name), QStringLiteral("Contour de Calque 1"));
            QCOMPARE(s->render().pixelColor(38, 35), ref.pixelColor(38, 35));
            s->undo();
            QCOMPARE(d.layerCount(), count);
            QVERIFY(d.layer(layer).style);
        }
        // L'arrière-plan devient « Calque 0 » quand il reçoit un style
        s->setActiveLayer(0);
        QVERIFY(d.layer(0).background);
        QTimer::singleShot(0, &w, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
        });
        w.command(QStringLiteral("layer.layerStyle.colorOverlay"))->trigger();
        QVERIFY(!d.layer(0).background);
        QCOMPARE(QString::fromStdString(d.layer(0).name), QStringLiteral("Calque 0"));
        QCOMPARE(s->render().pixelColor(5, 5), QColor(255, 0, 0));
        // Panneau Calques : « fx » et les lignes des effets ; l'œil d'un effet le masque
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QTRY_VERIFY(list->count() > 4);
        int effectRow = -1;
        for (int r = 0; r < list->count(); ++r)
            if (list->item(r)->text() == QStringLiteral("Incrustation couleur")) effectRow = r;
        QVERIFY(effectRow >= 0);
        list->item(effectRow)->setData(Qt::UserRole + 1, false);
        QCOMPARE(s->render().pixelColor(5, 5), white);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Masquer l'effet de calque"));
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            w.grab().save(dir + QStringLiteral("/styles.png"));
            QTimer::singleShot(0, &w, [dir] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                QTest::qWait(50);
                dlg->grab().save(dir + QStringLiteral("/style-dialog.png"));
                dlg->reject();
            });
            w.command(QStringLiteral("layer.layerStyle.bevelEmboss"))->trigger();
        }
    }

    void stylesPanel()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(80, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        StylePicker* panel = nullptr; // panneau flottant : hors de la fenêtre
        for (QWidget* x : QApplication::allWidgets())
            if (x->objectName() == QStringLiteral("stylesPanel")) panel = qobject_cast<StylePicker*>(x);
        QVERIFY(panel);
        // Fenêtre › Styles : le panneau, fermé par défaut, s'ouvre
        QAction* show = w.command(QStringLiteral("window.panel.styles"));
        QVERIFY(show && !show->isChecked());
        show->trigger();
        QVERIFY(show->isChecked());
        // Sur l'arrière-plan : il devient « Calque 0 » et prend le style (Bases › Ombre portée)
        panel->choose(0, 1, false);
        QVERIFY(!d.layer(0).background);
        QVERIFY(d.layer(0).style && d.layer(0).style->items.size() == 1);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Appliquer le style"));
        // Maj + clic : ajouté (Contour noir) ; clic : remplacé (Évidé, fond à 0)
        panel->choose(0, 3, true);
        QCOMPARE(d.layer(0).style->items.size(), size_t(2));
        panel->choose(1, 6, false);
        QCOMPARE(d.layer(0).style->items.size(), size_t(1));
        QCOMPARE(int(d.layer(0).fillOpacity), 0);
        // Effacer le style
        panel->findChild<QToolButton*>(QStringLiteral("clearStyle"))->click();
        QVERIFY(!d.layer(0).style);
        s->undo();
        QVERIFY(d.layer(0).style);
        // Créer un style : la boîte « Nouveau style », puis le style dans « Mes styles »
        const size_t before = StyleLibrary::instance().groups().size();
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QLineEdit*>(QStringLiteral("styleName"))->setText(QStringLiteral("Mon évidé"));
            dlg->accept();
        });
        panel->findChild<QToolButton*>(QStringLiteral("newStyle"))->click();
        const auto& groups = StyleLibrary::instance().groups();
        QCOMPARE(groups.size(), before + (before == 3 ? 1 : 0));
        QCOMPARE(QString::fromStdString(groups.back().items.back().name), QStringLiteral("Mon évidé"));
        QCOMPARE(int(groups.back().items.back().fill.value_or(255)), 0);
        // Le nouveau style s'applique à un autre calque
        s->addLayer();
        panel->choose(static_cast<int>(groups.size()) - 1, static_cast<int>(groups.back().items.size()) - 1, false);
        QVERIFY(d.activeLayer()->style);
        QCOMPARE(int(d.activeLayer()->fillOpacity), 0);
        StyleLibrary::instance().remove(static_cast<int>(groups.size()) - 1, static_cast<int>(groups.back().items.size()) - 1);
        // Boîte Style de calque, ligne « Styles » : un style de la liste remplace les effets en cours
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* picker = dlg->findChild<StylePicker*>(QStringLiteral("dialogStyles"));
            QVERIFY(picker);
            picker->choose(0, 6, false); // Lueur externe
            dlg->accept();
        });
        w.command(QStringLiteral("layer.layerStyle.blendingOptions"))->trigger();
        QCOMPARE(d.activeLayer()->style->items.size(), size_t(1));
        QCOMPARE(d.activeLayer()->style->items[0].kind, img::FxKind::OuterGlow);
        QCOMPARE(int(d.activeLayer()->fillOpacity), 255);
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            panel->window()->resize(260, 520);
            panel->window()->grab().save(dir + QStringLiteral("/styles-panel.png"));
        }
    }

    void channels()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        // Ce que montre la vue (couches montrées dans le panneau Couches)
        const auto view = [&](int x, int y) {
            uint8_t p[4];
            img::compositeView(d, {x, y, 1, 1}, p, 4);
            return QColor(p[0], p[1], p[2]);
        };
        ChannelsPanel* panel = nullptr; // le panneau peut flotter hors de la fenêtre
        for (QWidget* x : QApplication::allWidgets())
            if (x->objectName() == QStringLiteral("channelsPanel")) panel = qobject_cast<ChannelsPanel*>(x);
        QVERIFY(panel);
        auto* list = panel->findChild<QListWidget*>(QStringLiteral("channelList"));
        QTRY_COMPARE(list->count(), 4); // RVB, Rouge, Vert, Bleu
        QCOMPARE(list->item(1)->text(), QStringLiteral("Rouge"));
        // Sans sélection, Mémoriser la sélection est grisé
        QVERIFY(!w.command(QStringLiteral("select.saveSelection"))->isEnabled());
        s->combineSelection(img::Mask::rect(60, 40, {10, 10, 20, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(w.command(QStringLiteral("select.saveSelection"))->isEnabled());
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            QCOMPARE(dlg->findChild<QLineEdit*>(QStringLiteral("channelName"))->text(), QStringLiteral("Alpha 1"));
            dlg->accept();
        });
        w.command(QStringLiteral("select.saveSelection"))->trigger();
        QCOMPARE(d.channels.size(), size_t(1));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Mémoriser la sélection"));
        QTRY_COMPARE(list->count(), 5);
        QCOMPARE(list->item(4)->text(), QStringLiteral("Alpha 1"));
        // Récupérer la sélection, inversée
        s->deselect();
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QCheckBox*>(QStringLiteral("invert"))->setChecked(true);
            dlg->accept();
        });
        w.command(QStringLiteral("select.loadSelection"))->trigger();
        QCOMPARE(int(d.selection().at(15, 15)), 0);
        QCOMPARE(int(d.selection().at(2, 2)), 255);
        s->deselect();
        // Clic sur Alpha 1 : la couche seule, en gris ; l'onglet le dit
        panel->click(4, {});
        QCOMPARE(s->alphaTarget(), 0);
        QCOMPARE(view(15, 15), QColor(255, 255, 255));
        QCOMPARE(view(2, 2), QColor(0, 0, 0));
        // Peinture sur la couche : Remplir avec du noir, dans un carré
        s->combineSelection(img::Mask::rect(60, 40, {12, 12, 4, 4}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        img::FillOptions fo;
        QVERIFY(s->fill({0, 0, 0, 255}, fo, QStringLiteral("Remplir")));
        s->deselect();
        QCOMPARE(view(13, 13), QColor(0, 0, 0));
        QCOMPARE(view(20, 15), QColor(255, 255, 255));
        QCOMPARE(d.layer(0).pixelAt(13, 13).r, uint8_t(255)); // le calque n'a pas bougé
        // Ctrl+2 : l'image ; la couche est cachée
        w.activateWindow(); // les boîtes de dialogue avaient pris le clavier
        QVERIFY(QTest::qWaitForWindowActive(&w));
        QTest::keyClick(&w, Qt::Key_2, Qt::ControlModifier);
        QCOMPARE(s->alphaTarget(), -1);
        QCOMPARE(view(13, 13), QColor(255, 255, 255));
        // L'œil d'Alpha 1 avec l'image : surimpression rouge sur les zones masquées
        s->setChannelVisible(3, true);
        QCOMPARE(view(2, 2), QColor(255, 127, 127));
        QCOMPARE(view(20, 15), QColor(255, 255, 255));
        s->setChannelVisible(3, false);
        // Ctrl+3 : Rouge seul ; remplir en bleu ne change que le rouge (le blanc devient cyan)
        QTest::keyClick(&w, Qt::Key_3, Qt::ControlModifier);
        QCOMPARE(int(s->colorTarget()), 1);
        QVERIFY(s->fill({0, 0, 255, 255}, fo, QStringLiteral("Remplir")));
        QCOMPARE(view(5, 5), QColor(0, 0, 0)); // la couche Rouge en gris
        QTest::keyClick(&w, Qt::Key_2, Qt::ControlModifier);
        QCOMPARE(view(5, 5), QColor(0, 255, 255));
        s->undo();
        QCOMPARE(view(5, 5), QColor(255, 255, 255));
        // Options de couche, enregistrement, suppression
        img::AlphaChannel o = d.channels[0];
        o.name = "Masque";
        o.opacity = 0.8f;
        QVERIFY(s->setChannelOptions(0, o, QStringLiteral("Options de couche")));
        QTRY_COMPARE(list->item(4)->text(), QStringLiteral("Masque"));
        const std::vector<uint8_t> bytes = img::encodeDocument(d);
        img::Document e(1, 1);
        std::string error;
        QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), e, error));
        QCOMPARE(e.channels.size(), size_t(1));
        QCOMPARE(QString::fromStdString(e.channels[0].name), QStringLiteral("Masque"));
        panel->click(4, {});
        QTRY_VERIFY(panel->findChild<QToolButton*>(QStringLiteral("deleteChannel"))->isEnabled());
        panel->findChild<QToolButton*>(QStringLiteral("deleteChannel"))->click();
        QVERIFY(d.channels.empty());
        QCOMPARE(s->alphaTarget(), -1);
        s->undo();
        QCOMPARE(d.channels.size(), size_t(1));
        // Ctrl + clic sur la couche : sélection d'après elle
        panel->click(4, Qt::ControlModifier);
        QCOMPARE(int(d.selection().at(20, 15)), 255);
        QCOMPARE(int(d.selection().at(13, 13)), 0);
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            s->setChannelVisible(3, true);
            if (auto* dock = w.findChild<ads::CDockWidget*>(QStringLiteral("channels"))) dock->setAsCurrentTab();
            QTest::qWait(50);
            w.grab().save(dir + QStringLiteral("/couches.png"));
            ChannelsPanel alone; // le panneau seul, à sa taille habituelle
            alone.setSession(s);
            alone.resize(330, 300);
            alone.show();
            QVERIFY(QTest::qWaitForWindowExposed(&alone));
            QTest::qWait(50);
            alone.grab().save(dir + QStringLiteral("/couches-panneau.png"));
        }
    }

    void moveSelectedPixels()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        w.command(QStringLiteral("view.snap"))->trigger(); // sans magnétisme
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint a, QPoint b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, a);
            for (int i = 1; i <= 6; ++i) {
                const QPointF p = QPointF(a) + QPointF(b - a) * i / 6;
                QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, b);
        };
        // Un calque avec un carré rouge ; la sélection autour du carré
        s->addLayer();
        s->combineSelection(img::Mask::rect(100, 60, {10, 10, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        img::FillOptions fo;
        QVERIFY(s->fill({255, 0, 0, 255}, fo, QStringLiteral("Remplir")));
        w.setTool(Tool::Move);
        // Glisser : le carré part de 30 px à droite, le trou est transparent, la sélection suit
        drag(at(20, 20), at(50, 20));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Déplacement"));
        QCOMPARE(d.layer(1).pixelAt(45, 20).r, uint8_t(255));
        QCOMPARE(d.layer(1).pixelAt(15, 20).a, uint8_t(0));
        QCOMPARE(int(d.selection().at(45, 20)), 255);
        QCOMPARE(int(d.selection().at(15, 20)), 0);
        // Alt : dupliqués ; l'original reste
        drag(at(45, 20), at(45, 45), Qt::AltModifier);
        QCOMPARE(d.layer(1).pixelAt(45, 20).r, uint8_t(255));
        QCOMPARE(d.layer(1).pixelAt(45, 45).r, uint8_t(255));
        s->undo();
        QCOMPARE(d.layer(1).pixelAt(45, 45).a, uint8_t(0));
        // Flèches : un pixel
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Right);
        QCOMPARE(d.layer(1).pixelAt(60, 20).r, uint8_t(255));
        QCOMPARE(d.layer(1).pixelAt(40, 20).a, uint8_t(0));
        QCOMPARE(int(d.selection().at(60, 20)), 255);
        // Un simple clic ne change rien
        const int states = s->history().count();
        drag(at(50, 20), at(50, 20));
        QCOMPARE(s->history().count(), states);
        // Sans sélection, Alt + glisser duplique le calque ; un seul état « Déplacement »
        s->deselect();
        const int layers = d.layerCount(), before = s->history().count();
        drag(at(60, 20), at(60, 40), Qt::AltModifier);
        QCOMPARE(d.layerCount(), layers + 1);
        QCOMPARE(s->history().count(), before + 1);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Déplacement"));
        QCOMPARE(d.layer(d.active()).pixelAt(60, 40).r, uint8_t(255));
        QCOMPARE(d.layer(d.active() - 1).pixelAt(60, 20).r, uint8_t(255));
        s->undo();
        QCOMPARE(d.layerCount(), layers);
        // Sélection automatique : Maj + clic ajoute le calque touché à la sélection de calques
        s->addLayer();
        s->combineSelection(img::Mask::rect(100, 60, {80, 5, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(s->fill({0, 255, 0, 255}, fo, QStringLiteral("Remplir")));
        s->deselect();
        const int green = d.active();
        s->setActiveLayer(1);
        w.tools().move.autoSelect = true;
        drag(at(85, 10), at(85, 10), Qt::ShiftModifier);
        QVERIFY(d.isSelected(1));
        QVERIFY(d.isSelected(green));
        w.tools().move.autoSelect = false;
        // Sur l'arrière-plan : le trou prend la couleur d'arrière-plan
        s->setActiveLayer(0);
        s->combineSelection(img::Mask::rect(100, 60, {70, 40, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(s->fill({0, 0, 255, 255}, fo, QStringLiteral("Remplir")));
        w.tools().background = QColor(0, 255, 0);
        drag(at(75, 45), at(85, 45));
        QCOMPARE(d.layer(0).pixelAt(72, 45), (img::Rgba8{0, 255, 0, 255}));
        QCOMPARE(d.layer(0).pixelAt(85, 45), (img::Rgba8{0, 0, 255, 255}));
        QVERIFY(d.layer(0).background);
    }

    void moveSelectionOutline()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        w.command(QStringLiteral("view.snap"))->trigger();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint a, QPoint b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, a);
            for (int i = 1; i <= 6; ++i) {
                const QPointF p = QPointF(a) + QPointF(b - a) * i / 6;
                QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, b);
        };
        w.setTool(Tool::RectMarquee);
        drag(at(10, 10), at(30, 30));
        QVERIFY(d.selection().at(20, 20) > 0);
        // Glisser à l'intérieur : seul le contour bouge, les pixels restent
        const img::Rgba8 before = d.layer(0).pixelAt(20, 20);
        drag(at(20, 20), at(50, 20));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Déplacer la sélection"));
        QCOMPARE(int(d.selection().at(15, 20)), 0);
        QCOMPARE(int(d.selection().at(45, 20)), 255);
        QCOMPARE(d.layer(0).pixelAt(20, 20), before);
        // Flèches : un pixel
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Down);
        QCOMPARE(int(d.selection().at(45, 10)), 0);
        QCOMPARE(int(d.selection().at(45, 30)), 255);
        // Maj (ajouter) à l'intérieur : une nouvelle forme, pas de déplacement
        drag(at(45, 20), at(60, 50), Qt::ShiftModifier);
        QCOMPARE(int(d.selection().at(45, 15)), 255);
        QCOMPARE(int(d.selection().at(58, 48)), 255);
        // Dehors : une nouvelle sélection
        drag(at(80, 5), at(90, 15));
        QCOMPARE(int(d.selection().at(45, 20)), 0);
        QCOMPARE(int(d.selection().at(85, 10)), 255);
        s->undo();
        s->undo();
        s->undo();
        QCOMPARE(int(d.selection().at(45, 20)), 255);
        QCOMPARE(int(d.selection().at(45, 10)), 255);
        // Barre d'espace pendant le tracé : le rectangle se déplace
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(5, 40));
        const auto moveTo = [&](QPoint p) {
            QMouseEvent move(QEvent::MouseMove, QPointF(p), canvas->mapToGlobal(QPointF(p)), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(canvas, &move);
        };
        moveTo(at(10, 45));
        moveTo(at(15, 50));
        QTest::keyPress(canvas, Qt::Key_Space);
        moveTo(at(40, 50));
        QTest::keyRelease(canvas, Qt::Key_Space);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(40, 50));
        QCOMPARE(int(d.selection().at(7, 45)), 0);
        QCOMPARE(int(d.selection().at(35, 45)), 255);
        // Lasso : Alt au relâchement passe au lasso polygonal ; relâcher Alt ferme la sélection
        s->deselect();
        w.setTool(Tool::Lasso);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(10, 10));
        moveTo(at(30, 10));
        moveTo(at(50, 10));
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::AltModifier, at(50, 10));
        QVERIFY(!d.hasSelection());
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(50, 50));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(10, 50));
        QVERIFY(!d.hasSelection());
        QTest::keyRelease(canvas, Qt::Key_Alt);
        QCOMPARE(int(d.selection().at(30, 30)), 255);
        QCOMPARE(int(d.selection().at(70, 30)), 0);
    }

    void newLayerDialogAndColors()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        s->addLayer(); // Calque 1, le calque à écrêter
        const auto whenDialog = [](const QString& title, std::function<void(QDialog*)> act) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, [timer, title, act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg || dlg->windowTitle() != title) return;
                timer->stop();
                timer->deleteLater();
                act(dlg);
            });
            timer->start(10);
        };
        // Calque › Nouveau › Calque… : nom proposé, écrêtage, couleur, mode Incrustation, gris neutre ; un seul état
        QString proposed, neutralText;
        bool neutralEnabledNormal = true;
        const int states = s->history().count();
        whenDialog(QStringLiteral("Nouveau calque"), [&](QDialog* dlg) {
            proposed = dlg->findChild<QLineEdit*>(QStringLiteral("layerName"))->text();
            auto* neutral = dlg->findChild<QCheckBox*>(QStringLiteral("fillNeutral"));
            neutralEnabledNormal = neutral->isEnabled(); // mode Normal : pas de couleur neutre
            dlg->findChild<QCheckBox*>(QStringLiteral("clipPrevious"))->setChecked(true);
            dlg->findChild<QComboBox*>(QStringLiteral("layerColor"))->setCurrentIndex(6); // Bleu
            selectBlendMode(dlg->findChild<QComboBox*>(QStringLiteral("layerMode")), img::BlendMode::Overlay);
            dlg->findChild<QSpinBox*>(QStringLiteral("layerOpacity"))->setValue(60);
            neutral->setChecked(true);
            neutralText = neutral->text();
            dlg->accept();
        });
        w.command(QStringLiteral("layer.new.layer"))->trigger();
        QCOMPARE(proposed, QStringLiteral("Calque 2"));
        QVERIFY(!neutralEnabledNormal);
        QVERIFY(neutralText.contains(QStringLiteral("gris à 50 %")));
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Nouveau calque"));
        const img::Layer& l = d.layer(d.active());
        QCOMPARE(QString::fromStdString(l.name), QStringLiteral("Calque 2"));
        QVERIFY(l.clipped);
        QCOMPARE(int(l.color), 6);
        QCOMPARE(l.blend, img::BlendMode::Overlay);
        QCOMPARE(int(l.opacity), 153);
        QCOMPARE(l.pixelAt(20, 15), (img::Rgba8{128, 128, 128, 255}));
        // Le prochain calque ordinaire prend le numéro suivant
        s->addLayer();
        QCOMPARE(QString::fromStdString(d.layer(d.active()).name), QStringLiteral("Calque 3"));
        // Couleur des calques sélectionnés (clic droit sur l'œil) : « Propriétés du calque »
        s->toggleLayerSelected(1);
        s->setLayerColor(2);
        QCOMPARE(int(d.layer(1).color), 2);
        QCOMPARE(int(d.layer(d.active()).color), 2);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Propriétés du calque"));
        s->undo();
        QCOMPARE(int(d.layer(1).color), 0);
        // Image › Ton automatique : un état « Ton automatique »
        {
            const int at = s->history().index();
            s->setActiveLayer(0);
            w.command(QStringLiteral("image.autoTone"))->trigger();
            w.command(QStringLiteral("image.autoContrast"))->trigger();
            w.command(QStringLiteral("image.autoColor"))->trigger();
            QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Couleur automatique"));
            QCOMPARE(QString::fromStdString(s->history().label(at + 1)), QStringLiteral("Ton automatique"));
            s->jumpTo(at);
        }
        // Sélection › Tous les calques : tous sauf l'arrière-plan
        w.command(QStringLiteral("select.allLayers"))->trigger();
        QVERIFY(!d.isSelected(0));
        for (int i = 1; i < d.layerCount(); ++i) QVERIFY(d.isSelected(i));
        // Calque › Lier les calques : les calques liés se déplacent ensemble, Délier les sépare
        {
            QAction* link = w.command(QStringLiteral("layer.linkLayers"));
            s->selectAllLayers();
            const int top = d.layerCount() - 1;
            const int x0 = d.layer(top).x, y0 = d.layer(1).y;
            QTRY_VERIFY(link->isEnabled());
            link->trigger();
            QVERIFY(d.layer(1).link != 0 && d.layer(1).link == d.layer(top).link);
            QTRY_COMPARE(link->text(), QStringLiteral("Délier les calques"));
            s->setActiveLayer(top);
            s->moveActiveLayerBy(3, 2);
            s->commit(QStringLiteral("Déplacement"));
            QCOMPARE(d.layer(top).x, x0 + 3);
            QCOMPARE(d.layer(1).y, y0 + 2); // le calque lié suit
            s->setActiveLayer(top);
            w.command(QStringLiteral("layer.selectLinkedLayers"))->trigger();
            QVERIFY(d.isSelected(1));
            link->trigger();
            QCOMPARE(d.layer(1).link, 0u);
            s->undo();
            s->undo();
            s->undo();
            s->selectAllLayers();
        }
        // Calque › Disposition › Inverser : les calques sélectionnés échangent leurs places
        {
            s->selectAllLayers();
            const int top = d.layerCount() - 1;
            const std::string topName = d.layer(top).name, lowName = d.layer(1).name;
            QTRY_VERIFY(w.command(QStringLiteral("layer.arrange.reverse"))->isEnabled());
            w.command(QStringLiteral("layer.arrange.reverse"))->trigger();
            QCOMPARE(d.layer(1).name, topName);
            QCOMPARE(d.layer(top).name, lowName);
            QVERIFY(d.layer(0).background);
            s->undo();
            s->selectAllLayers();
        }
        // Calque › Supprimer › Calques masqués (après confirmation)
        {
            const int n = d.layerCount(), at = s->history().index();
            s->addLayer();
            s->setLayerVisible(d.active(), false);
            QTRY_VERIFY(w.command(QStringLiteral("layer.delete.hiddenLayers"))->isEnabled());
            QTimer::singleShot(50, &w, [] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->button(QMessageBox::Yes)->click();
            });
            w.command(QStringLiteral("layer.delete.hiddenLayers"))->trigger();
            QCOMPARE(d.layerCount(), n);
            QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Supprimer les calques masqués"));
            s->jumpTo(at);
            QCOMPARE(d.layerCount(), n);
            s->selectAllLayers();
        }
        // Calque › Masquer les calques, puis Afficher les calques
        {
            QAction* hide = w.command(QStringLiteral("layer.hideLayers"));
            hide->trigger();
            for (int i = 1; i < d.layerCount(); ++i) QVERIFY(!d.layer(i).visible);
            QVERIFY(d.layer(0).visible);
            QTRY_COMPARE(hide->text(), QStringLiteral("Afficher les calques"));
            hide->trigger();
            for (int i = 1; i < d.layerCount(); ++i) QVERIFY(d.layer(i).visible);
            s->undo();
            s->undo();
        }
        // Calque › Fusionner les calques visibles : un état, un calque de moins par calque visible
        s->setActiveLayer(d.layerCount() - 1);
        s->setLayerVisible(1, false);
        const int count = d.layerCount();
        w.command(QStringLiteral("layer.mergeVisible"))->trigger();
        QCOMPARE(d.layerCount(), 2); // l'arrière-plan fusionné et le calque masqué
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Fusionner les calques visibles"));
        s->undo();
        QCOMPARE(d.layerCount(), count);
        s->undo(); // la visibilité
        // Nouveau groupe : la couleur choisie, sans état de plus
        const int before = s->history().index();
        whenDialog(QStringLiteral("Nouveau groupe"), [&](QDialog* dlg) {
            dlg->findChild<QComboBox*>(QStringLiteral("layerColor"))->setCurrentIndex(4);
            dlg->accept();
        });
        w.command(QStringLiteral("layer.new.group"))->trigger();
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(s->history().count(), before + 2);
        QVERIFY(d.layer(d.active()).group);
        QCOMPARE(int(d.layer(d.active()).color), 4);
        s->undo();
        s->redo();
        QCOMPARE(int(d.layer(d.active()).color), 4);
    }

    void newDocumentDialog()
    {
        // Conversions des unités : A4 à 300 ppp, 2480 px = 209,97 mm ; 8,5 pouces à 300 ppp = 2550 px
        QVERIFY(std::abs(pixelsToUnit(2480, 3, 300) - 209.97) < 0.01);
        QCOMPARE(unitToPixels(8.5, 1, 300), 2550);
        QCOMPARE(unitToPixels(72, 4, 144), 144); // 72 points = 1 pouce
        QSettings().remove(QStringLiteral("new"));
        QApplication::clipboard()->clear();
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        // Film et vidéo › UHD 4K, contenu Noir, un nom
        QTimer::singleShot(50, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->windowTitle() == QStringLiteral("Nouveau document"));
            auto* tabs = dlg->findChild<QTabBar*>(QStringLiteral("newDocCategories"));
            QCOMPARE(tabs->tabText(7), QStringLiteral("Film et vidéo"));
            QVERIFY(!tabs->isTabEnabled(1)); // Enregistrés : grisé
            tabs->setCurrentIndex(7);
            auto* list = dlg->findChild<QListWidget*>(QStringLiteral("newDocPresets"));
            list->setCurrentRow(2);
            QVERIFY(list->currentItem()->text().startsWith(QStringLiteral("UHD 4K")));
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("newDocWidth"))->value(), 3840.0);
            // Orientation portrait : la largeur et la hauteur s'échangent
            dlg->findChild<QToolButton*>(QStringLiteral("newDocPortrait"))->click();
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("newDocWidth"))->value(), 2160.0);
            dlg->findChild<QToolButton*>(QStringLiteral("newDocLandscape"))->click();
            // En pouces à 72 ppp : 3840 px = 53,33 pouces
            auto* unit = dlg->findChild<QComboBox*>(QStringLiteral("newDocUnit"));
            unit->setCurrentIndex(1);
            QVERIFY(std::abs(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("newDocWidth"))->value() - 53.33) < 0.01);
            unit->setCurrentIndex(0);
            dlg->findChild<QComboBox*>(QStringLiteral("newDocBackground"))->setCurrentIndex(1);
            dlg->findChild<QLineEdit*>(QStringLiteral("newDocName"))->setText(QStringLiteral("Affiche"));
            if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) dlg->grab().save(dir + QStringLiteral("/nouveau-document.png"));
            dlg->findChild<QPushButton*>(QStringLiteral("newDocCreate"))->click();
        });
        w.command(QStringLiteral("file.new"))->trigger();
        CanvasWidget* canvas = w.currentCanvas();
        QVERIFY(canvas);
        const img::Document& d = canvas->session()->doc();
        QCOMPARE(d.width(), 3840);
        QCOMPARE(d.height(), 2160);
        QCOMPARE(d.resolution, 72.0);
        QCOMPARE(d.layerCount(), 1);
        QVERIFY(d.layer(0).background);
        QCOMPARE(d.layer(0).pixelAt(100, 100), (img::Rgba8{0, 0, 0, 255}));
        QVERIFY(canvas->session()->title().startsWith(QStringLiteral("Affiche")));
        // La taille rejoint les récents, ouverts d'office la fois suivante ; Transparent donne « Calque 1 »
        QTimer::singleShot(50, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            QCOMPARE(dlg->findChild<QTabBar*>(QStringLiteral("newDocCategories"))->currentIndex(), 0);
            QVERIFY(dlg->findChild<QListWidget*>(QStringLiteral("newDocPresets"))->item(0)->text().startsWith(QStringLiteral("3840 x 2160")));
            dlg->findChild<QComboBox*>(QStringLiteral("newDocBackground"))->setCurrentIndex(3);
            dlg->findChild<QPushButton*>(QStringLiteral("newDocCreate"))->click();
        });
        w.command(QStringLiteral("file.new"))->trigger();
        QCOMPARE(w.currentCanvas()->session()->doc().layer(0).background, false);
        QCOMPARE(QString::fromStdString(w.currentCanvas()->session()->doc().layer(0).name), QStringLiteral("Calque 1"));
        // La résolution est enregistrée dans le fichier et suit l'historique
        img::Document doc(4, 4);
        doc.addLayer("Calque");
        doc.resolution = 300;
        const auto bytes = img::encodeDocument(doc);
        img::Document back(1, 1);
        std::string error;
        QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), back, error));
        QCOMPARE(back.resolution, 300.0);
        QSettings().remove(QStringLiteral("new"));
    }

    void quickMask()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        QAction* q = w.command(QStringLiteral("select.editInQuickMaskMode"));
        QVERIFY(q->isEnabled());
        // Avec une sélection : elle devient la couche « Masque », cible des outils ; en sortant, elle revient
        s->combineSelection(img::Mask::rect(100, 60, {10, 10, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        q->trigger();
        QVERIFY(s->inQuickMask() && q->isChecked());
        QVERIFY(!d.hasSelection());
        QCOMPARE(d.channels.size(), size_t(1));
        QCOMPARE(QString::fromStdString(d.channels[0].name), QStringLiteral("Masque"));
        QCOMPARE(s->alphaTarget(), 0);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Mode Masque"));
        // Le voile rouge sur ce qui n'est pas sélectionné ; l'image reste visible dessous
        std::array<uint8_t, 4> px{};
        img::compositeView(d, {50, 50, 1, 1}, px.data(), 4);
        QVERIFY(px[0] > 200 && px[1] < 200);
        img::compositeView(d, {15, 15, 1, 1}, px.data(), 4);
        QCOMPARE(int(px[1]), 255);
        q->trigger();
        QVERIFY(!s->inQuickMask() && !q->isChecked());
        QVERIFY(d.channels.empty());
        QCOMPARE(int(d.selection().at(15, 15)), 255);
        QCOMPARE(int(d.selection().at(50, 50)), 0);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Quitter le mode Masque"));
        QCOMPARE(s->alphaTarget(), -1);
        // Sans sélection : la couche est blanche ; sortir sans rien peindre ne sélectionne rien
        s->deselect();
        q->trigger();
        q->trigger();
        QVERIFY(!d.hasSelection());
        // Peindre en noir masque : en sortant, tout sauf la zone peinte
        q->trigger();
        s->combineSelection(img::Mask::rect(100, 60, {0, 0, 50, 60}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(s->fill({0, 0, 0, 255}, {}, QStringLiteral("Remplir")));
        s->deselect();
        q->trigger();
        QCOMPARE(int(d.selection().at(20, 20)), 0);
        QCOMPARE(int(d.selection().at(80, 20)), 255);
        // Annuler la sortie : le mode Masque revient, sa couche est de nouveau la cible
        s->undo();
        QVERIFY(s->inQuickMask());
        QCOMPARE(s->alphaTarget(), 0);
        // La barre d'outils suit
        QTRY_VERIFY(w.findChild<QToolButton*>(QStringLiteral("quickMask"))->isChecked());
    }

    void fade()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(20, 20, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        QAction* fade = w.command(QStringLiteral("edit.fade"));
        s->addLayer();
        QTRY_VERIFY(!fade->isEnabled()); // un nouveau calque ne s'atténue pas
        QVERIFY(s->fill({255, 0, 0, 255}, {}, QStringLiteral("Remplir")));
        QTRY_VERIFY(fade->isEnabled());
        QCOMPARE(fade->text(), QStringLiteral("Atténuer Remplir…"));
        // Annuler : rien ne change
        QTimer::singleShot(50, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->windowTitle() == QStringLiteral("Atténuer"));
            dlg->findChild<QSpinBox*>(QStringLiteral("fadeOpacity"))->setValue(20);
            dlg->reject();
        });
        fade->trigger();
        QCOMPARE(d.layer(1).pixelAt(5, 5), (img::Rgba8{255, 0, 0, 255}));
        // 50 % en Normal : le remplissage à moitié sur le calque vide d'avant
        QTimer::singleShot(50, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QSpinBox*>(QStringLiteral("fadeOpacity"))->setValue(50);
            dlg->accept();
        });
        fade->trigger();
        const img::Rgba8 half = d.layer(1).pixelAt(5, 5);
        QVERIFY(half.r >= 127 && half.r <= 128 && half.a >= 127 && half.a <= 128);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Atténuer Remplir"));
        QTRY_VERIFY(!fade->isEnabled()); // on n'atténue pas une atténuation
        s->undo();
        QCOMPARE(d.layer(1).pixelAt(5, 5), (img::Rgba8{255, 0, 0, 255}));
    }

    void strokeDialog()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 40, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto whenDialog = [](const QString& title, std::function<void(QDialog*)> act) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, [timer, title, act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg || dlg->windowTitle() != title) return;
                timer->stop();
                timer->deleteLater();
                act(dlg);
            });
            timer->start(10);
        };
        QAction* stroke = w.command(QStringLiteral("edit.stroke"));
        s->addLayer();
        QTRY_VERIFY(!stroke->isEnabled()); // ni sélection ni pixels
        s->combineSelection(img::Mask::rect(40, 40, {10, 10, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QTRY_VERIFY(stroke->isEnabled());
        whenDialog(QStringLiteral("Contour"), [](QDialog* dlg) {
            dlg->findChild<QSpinBox*>(QStringLiteral("strokeWidth"))->setValue(2);
            dlg->findChild<QRadioButton*>(QStringLiteral("strokePosition0"))->setChecked(true);
            dlg->accept();
        });
        stroke->trigger();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Contour"));
        QCOMPARE(int(d.layer(1).pixelAt(10, 20).a), 255);
        QCOMPARE(int(d.layer(1).pixelAt(11, 20).a), 255);
        QCOMPARE(int(d.layer(1).pixelAt(12, 20).a), 0);
        QCOMPARE(int(d.layer(1).pixelAt(9, 20).a), 0);
        // Sans sélection : le bord opaque du calque, à l'extérieur
        s->deselect();
        whenDialog(QStringLiteral("Contour"), [](QDialog* dlg) {
            dlg->findChild<QSpinBox*>(QStringLiteral("strokeWidth"))->setValue(1);
            dlg->findChild<QRadioButton*>(QStringLiteral("strokePosition2"))->setChecked(true);
            dlg->accept();
        });
        stroke->trigger();
        QCOMPARE(int(d.layer(1).pixelAt(9, 20).a), 255);
        QCOMPARE(int(d.layer(1).pixelAt(8, 20).a), 0);
        // Calque › Cache : un état par commande ; grisées sur l'arrière-plan
        QTRY_VERIFY(w.command(QStringLiteral("layer.matting.removeBlackMatte"))->isEnabled());
        w.command(QStringLiteral("layer.matting.removeBlackMatte"))->trigger();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Retirer le cache noir"));
        whenDialog(QStringLiteral("Supprimer la frange"), [](QDialog* dlg) { dlg->accept(); });
        w.command(QStringLiteral("layer.matting.defringe"))->trigger();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Supprimer la frange"));
        s->setActiveLayer(0);
        QTRY_VERIFY(!w.command(QStringLiteral("layer.matting.removeWhiteMatte"))->isEnabled());
        // Image › Dupliquer… : un nouvel onglet « … copie », calques fusionnés sur demande
        {
            const int layers = d.layerCount();
            whenDialog(QStringLiteral("Dupliquer l'image"), [](QDialog* dlg) { dlg->accept(); });
            w.command(QStringLiteral("image.duplicate"))->trigger();
            QTRY_VERIFY(w.currentSession() != s);
            QCOMPARE(w.currentSession()->doc().layerCount(), layers);
            QVERIFY(w.currentSession()->title().endsWith(QStringLiteral(" copie")));
            whenDialog(QStringLiteral("Dupliquer l'image"), [](QDialog* dlg) {
                dlg->findChild<QCheckBox*>(QStringLiteral("duplicateMerged"))->setChecked(true);
                dlg->accept();
            });
            Session* first = w.currentSession();
            w.command(QStringLiteral("image.duplicate"))->trigger();
            QTRY_VERIFY(w.currentSession() != first);
            QCOMPARE(w.currentSession()->doc().layerCount(), 1);
            QTabWidget* tabs = w.findChild<QTabWidget*>(QStringLiteral("documentTabs"));
            QVERIFY(tabs);
            tabs->setCurrentIndex(w.documentArea()->indexOf(canvas));
            QTRY_COMPARE(w.currentSession(), s);
        }
        // Image › Appliquer une image… : le calque d'arrière-plan sur lui-même en Produit, avec aperçu
        {
            s->setActiveLayer(1);
            const int at = s->history().index();
            whenDialog(QStringLiteral("Appliquer une image"), [](QDialog* dlg) {
                dlg->findChild<QComboBox*>(QStringLiteral("applyLayer"))->setCurrentIndex(0); // Fusionné
                dlg->accept();
            });
            QTRY_VERIFY(w.command(QStringLiteral("image.applyImage"))->isEnabled());
            w.command(QStringLiteral("image.applyImage"))->trigger();
            QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Appliquer une image"));
            QCOMPARE(s->history().index(), at + 1);
            s->undo();
        }
        // Image › Opérations… : Gris en Produit sur lui-même, en nouvelle couche puis en sélection
        {
            const size_t channels = d.channels.size();
            whenDialog(QStringLiteral("Opérations"), [](QDialog* dlg) { dlg->accept(); });
            w.command(QStringLiteral("image.calculations"))->trigger();
            QCOMPARE(d.channels.size(), channels + 1);
            QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Opérations"));
            whenDialog(QStringLiteral("Opérations"), [](QDialog* dlg) {
                dlg->findChild<QComboBox*>(QStringLiteral("calcResult"))->setCurrentIndex(2);
                dlg->accept();
            });
            w.command(QStringLiteral("image.calculations"))->trigger();
            QVERIFY(d.hasSelection());
            s->undo();
            s->undo();
            QCOMPARE(d.channels.size(), channels);
        }
        // Sélection › Plage de couleurs… : Tons clairs sur un document blanc → tout est sélectionné
        {
            s->deselect();
            s->setActiveLayer(0);
            whenDialog(QStringLiteral("Plage de couleurs"), [](QDialog* dlg) {
                auto* select = dlg->findChild<QComboBox*>(QStringLiteral("rangeSelect"));
                if (qEnvironmentVariableIsSet("IMAGINE_CAPTURES"))
                    dlg->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/plage-de-couleurs.png"));
                select->setCurrentIndex(select->findText(QStringLiteral("Tons clairs")));
                dlg->accept();
            });
            w.command(QStringLiteral("select.colorRange"))->trigger();
            QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Plage de couleurs"));
            QCOMPARE(int(d.selection().at(39, 39)), 255);
            s->deselect();
        }
        // Calque › Renommer le calque… : le nom passe en édition dans le panneau Calques
        s->setActiveLayer(1);
        w.command(QStringLiteral("layer.renameLayer"))->trigger();
        QListWidget* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QTRY_VERIFY(list->isPersistentEditorOpen(list->currentItem()) || list->findChild<QLineEdit*>());
    }

    void viewCommands()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        Session* s = canvas->session();
        // Taille d'impression : 72 ppp à l'écran pour un document à 144 ppp → 50 %
        s->doc().resolution = 144;
        w.command(QStringLiteral("view.printSize"))->trigger();
        QCOMPARE(canvas->zoom(), 0.5);
        w.command(QStringLiteral("view.actualSize"))->trigger();
        QVERIFY(canvas->zoom() > 0);
        // Ajuster le ou les calques à l'écran : un calque de 10 × 10 remplit la vue
        s->addLayer();
        s->combineSelection(img::Mask::rect(200, 100, {20, 20, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(s->fill({255, 0, 0, 255}, {}, QStringLiteral("Remplir")));
        s->deselect();
        w.command(QStringLiteral("view.fitLayersOnScreen"))->trigger();
        QVERIFY(canvas->zoom() > 10);
        // Afficher › Grille de pixels, Contours de la sélection, Contours du calque : des cases à cocher
        for (const char* id : {"view.show.pixelGrid", "view.show.selectionEdges", "view.show.layerEdges"}) {
            QAction* a = w.command(QLatin1String(id));
            QVERIFY(a->isEnabled() && a->isCheckable());
        }
        QVERIFY(w.command(QStringLiteral("view.show.pixelGrid"))->isChecked());
        QVERIFY(!w.command(QStringLiteral("view.show.layerEdges"))->isChecked());
        w.command(QStringLiteral("view.show.layerEdges"))->trigger();
        canvas->repaint(); // dessine le contour du calque et la grille de pixels sans erreur
    }

    void patternPreview()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, false);
        Session* s = canvas->session();
        s->addLayer();
        img::Layer& l = *s->doc().activeLayer();
        l.pixels.fillRect({-l.x, -l.y, 10, 10}, {255, 0, 0, 255});
        emit s->pixelsChanged(QRect(0, 0, 100, 60));
        QAction* pattern = w.command(QStringLiteral("view.patternPreview"));
        QVERIFY(pattern->isEnabled() && !pattern->isChecked());
        // Point de la vue d'un point du document
        const auto toView = [&](QPointF doc) {
            const QPointF o = canvas->toDoc(QPointF(0, 0)), one = canvas->toDoc(QPointF(1, 0));
            const double zoom = 1 / (one.x() - o.x());
            return ((doc - o) * zoom).toPoint();
        };
        const auto colourAt = [&](QPointF doc) {
            QApplication::processEvents();
            const QImage img = canvas->grab().toImage();
            const QPoint p = toView(doc);
            return QRect(QPoint(0, 0), img.size()).contains(p) ? img.pixelColor(p) : QColor();
        };
        QVERIFY(colourAt({105, 5}) != QColor(255, 0, 0)); // hors du document : le fond
        pattern->trigger();
        QVERIFY(pattern->isChecked());
        QCOMPARE(colourAt({105, 5}), QColor(255, 0, 0)); // la copie de droite montre le coin rouge
        QCOMPARE(colourAt({5, 65}), QColor(255, 0, 0));  // et celle du dessous
        // Un déplacement fait revenir les pixels par le bord opposé ; le calque garde sa position
        QVERIFY(s->wrapMoves());
        s->moveActiveLayerBy(-5, 0);
        QCOMPARE(s->doc().activeLayer()->pixelAt(97, 5).r, uint8_t(255));
        QCOMPARE(s->doc().activeLayer()->pixelAt(2, 5).r, uint8_t(255));
        QCOMPARE(s->doc().activeLayer()->x, l.x);
        // Un nouveau document hérite du réglage ; le décocher arrête la répétition
        CanvasWidget* other = w.newDocument(40, 40, true);
        QVERIFY(other->patternPreview() && other->session()->wrapMoves());
        pattern->trigger();
        QVERIFY(!other->patternPreview() && !canvas->patternPreview() && !s->wrapMoves());
    }

    void pixelArtPreview()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(64, 64, true);
        Session* s = canvas->session();
        // Damier d'un pixel : à 150 %, l'interpolation mélange les cases ; l'aperçu pixel art les garde nettes
        img::Layer& l = *s->doc().activeLayer();
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x)
                if ((x + y) & 1) l.pixels.fillRect({x - l.x, y - l.y, 1, 1}, {0, 0, 0, 255});
        emit s->pixelsChanged(QRect(0, 0, 64, 64));
        canvas->zoomTo(1.5, QPointF(canvas->width() / 2.0, canvas->height() / 2.0));
        const auto greys = [&] {
            QApplication::processEvents();
            const QImage img = canvas->grab().toImage();
            const QPoint c = canvas->fromDoc(QPointF(32, 32)).toPoint();
            int mid = 0;
            for (int y = c.y() - 10; y < c.y() + 10; ++y)
                for (int x = c.x() - 10; x < c.x() + 10; ++x) {
                    const int v = qGray(img.pixel(x, y));
                    if (v > 40 && v < 215) ++mid;
                }
            return mid;
        };
        QVERIFY(greys() > 0);
        QAction* a = w.command(QStringLiteral("view.pixelArtPreview"));
        a->trigger();
        QVERIFY(a->isChecked() && canvas->pixelArtPreview());
        QCOMPARE(greys(), 0);
        a->trigger();
        QVERIFY(!canvas->pixelArtPreview());
    }

    void newWindowForDocument()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* first = w.newDocument(80, 50, true);
        Session* s = first->session();
        QAction* cmd = w.command(QStringLiteral("window.arrange.newWindowForDocument"));
        QVERIFY(cmd->isEnabled());
        cmd->trigger();
        CanvasWidget* second = w.currentCanvas();
        QVERIFY(second && second != first);
        QCOMPARE(second->session(), s); // le même document
        QVERIFY(w.canvasAt(0) == first && w.canvasAt(1) == second);
        // Une modification se voit dans les deux vues
        s->addLayer();
        img::Layer& l = *s->doc().activeLayer();
        l.pixels.fillRect({-l.x, -l.y, 80, 50}, {0, 0, 255, 255});
        emit s->pixelsChanged(QRect(0, 0, 80, 50));
        QVERIFY(s->isModified());
        for (CanvasWidget* c : {first, second}) {
            QApplication::processEvents();
            const QImage img = c->grab().toImage();
            QCOMPARE(img.pixelColor(c->fromDoc(QPointF(40, 25)).toPoint()), QColor(0, 0, 255));
        }
        // Fermer la première vue : pas de question, le document reste ouvert dans l'autre
        QPointer<Session> alive(s);
        QVERIFY(w.closeDocumentView(first));
        QVERIFY(alive);
        QCOMPARE(w.currentCanvas(), second);
        QCOMPARE(second->session(), s);
        s->addLayer(); // la session vit toujours
        QVERIFY(alive);
    }

    void proofSetup()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        Session* s = canvas->session();
        img::Layer& l = *s->doc().activeLayer();
        l.pixels.fillRect({-l.x, -l.y, 100, 60}, {255, 0, 0, 255});
        emit s->pixelsChanged(QRect(0, 0, 100, 60));
        const auto centre = [&] {
            QApplication::processEvents();
            const QImage img = canvas->grab().toImage();
            return img.pixelColor(img.width() / 2, img.height() / 2);
        };
        QCOMPARE(centre(), QColor(255, 0, 0));
        QAction* on = w.command(QStringLiteral("view.proofColors"));
        QCOMPARE(on->shortcut(), QKeySequence(QStringLiteral("Ctrl+Y")));
        QVERIFY(!on->isChecked());
        // Plaque magenta : le rouge est plein de magenta, la plaque s'imprime en noir
        w.command(QStringLiteral("view.proofSetup.workingMagentaPlate"))->trigger();
        QVERIFY(on->isChecked() && w.command(QStringLiteral("view.proofSetup.workingMagentaPlate"))->isChecked());
        QCOMPARE(centre(), QColor(0, 0, 0));
        // Ctrl+Y éteint l'épreuve, le choix reste
        on->trigger();
        QVERIFY(!on->isChecked() && w.command(QStringLiteral("view.proofSetup.workingMagentaPlate"))->isChecked());
        QCOMPARE(centre(), QColor(255, 0, 0));
        // Protanopie : le rouge vire au brun-jaune
        w.command(QStringLiteral("view.proofSetup.colorBlindnessProtanopia"))->trigger();
        const QColor p = centre();
        QVERIFY(std::abs(p.red() - p.green()) < 60);
        QVERIFY(!w.command(QStringLiteral("view.proofSetup.custom"))->isEnabled()); // pas de profils : grisé
        // L'épreuve est propre à la fenêtre
        CanvasWidget* other = w.newDocument(50, 50, true);
        QVERIFY(!other->proofColors());
        QTRY_VERIFY(!on->isChecked());
    }

    void selectionToShape()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(120, 80, true);
        Session* s = canvas->session();
        QAction* convert = w.command(QStringLiteral("select.convertToShape"));
        QVERIFY(!convert->isEnabled()); // sans sélection
        w.command(QStringLiteral("select.all"))->trigger();
        s->deselect();
        s->doc().setSelection(img::Mask::rect(120, 80, {20, 10, 40, 30}));
        emit s->selectionChanged();
        QTRY_VERIFY(convert->isEnabled());
        const int layers = s->doc().layerCount();
        convert->trigger();
        QCOMPARE(s->doc().layerCount(), layers + 1);
        const img::Layer& l = *s->doc().activeLayer();
        QVERIFY(l.shape && l.vmask);
        QCOMPARE(QString::fromStdString(l.name), QStringLiteral("Forme 1"));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Convertir en forme"));
        // La forme couvre le rectangle sélectionné
        std::vector<uint8_t> px(120 * 80 * 4);
        s->doc().composite({0, 0, 120, 80}, px.data(), 120 * 4);
        const auto rgb = [&](int x, int y) { return std::array<int, 3>{px[(y * 120 + x) * 4], px[(y * 120 + x) * 4 + 1], px[(y * 120 + x) * 4 + 2]}; };
        QVERIFY(rgb(40, 25) == (std::array<int, 3>{0, 0, 0})); // premier plan noir par défaut
        QVERIFY(rgb(5, 5) == (std::array<int, 3>{255, 255, 255}));
    }

    void selectSky()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(120, 80, true);
        Session* s = canvas->session();
        // Ciel bleu en haut, sol sombre en bas
        img::Layer& l = *s->doc().activeLayer();
        l.pixels.fillRect({-l.x, -l.y, 120, 40}, {90, 150, 240, 255});
        l.pixels.fillRect({-l.x, 40 - l.y, 120, 40}, {50, 70, 25, 255});
        QVERIFY(w.command(QStringLiteral("select.sky"))->isEnabled());
        w.command(QStringLiteral("select.sky"))->trigger();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Ciel"));
        QCOMPARE(int(s->doc().selection().at(60, 10)), 255);
        QCOMPARE(int(s->doc().selection().at(60, 70)), 0);
        // Sans ciel : rien ne change, un message dans la barre d'état
        s->deselect();
        l.pixels.fillRect({-l.x, -l.y, 120, 40}, {50, 70, 25, 255});
        const int states = s->history().index();
        w.command(QStringLiteral("select.sky"))->trigger();
        QCOMPARE(s->history().index(), states);
        QVERIFY(s->doc().selection().empty());
    }

    void focusArea()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(160, 100, true);
        Session* s = canvas->session();
        s->addLayer();
        // Moitié gauche nette (damier fin), moitié droite lisse
        img::Layer& l = *s->doc().activeLayer();
        for (int y = 0; y < 100; ++y)
            for (int x = 0; x < 160; ++x) {
                const uint8_t v = x < 80 ? (((x / 2) + (y / 2)) % 2 ? 230 : 25) : static_cast<uint8_t>(80 + y);
                l.pixels.fillRect({x - l.x, y - l.y, 1, 1}, {v, v, v, 255});
            }
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        QVERIFY(w.command(QStringLiteral("select.focusArea"))->isEnabled());
        const auto run = [&](int output, bool accept) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, timer, [timer, output, accept, s] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!d || d->objectName() != QLatin1String("focusAreaDialog")) return;
                timer->stop();
                timer->deleteLater();
                // Aperçu : la zone est déjà montrée en sélection
                QVERIFY(s->doc().selection().at(30, 50) == 255);
                QVERIFY(s->doc().selection().at(130, 50) == 0);
                d->findChild<QComboBox*>(QStringLiteral("focusAreaOutput"))->setCurrentIndex(output);
                if (const char* dir = std::getenv("IMAGINE_CAPTURES"); dir && output == 0) d->grab().save(QStringLiteral("%1/zone-mise-au-point.png").arg(QLatin1String(dir)));
                accept ? d->accept() : d->reject();
            });
            timer->start(10);
            w.command(QStringLiteral("select.focusArea"))->trigger();
        };
        const int states = s->history().index();
        run(0, false); // Annuler : ni sélection ni état
        QVERIFY(s->doc().selection().empty());
        QCOMPARE(s->history().index(), states);
        run(0, true);
        QCOMPARE(label(), QStringLiteral("Zone de mise au point"));
        QCOMPARE(int(s->doc().selection().at(30, 50)), 255);
        QCOMPARE(int(s->doc().selection().at(130, 50)), 0);
        s->deselect();
        // Masque de fusion : le calque reçoit un masque qui laisse voir la zone, sans sélection
        run(1, true);
        QVERIFY(s->doc().activeLayer()->mask.has_value());
        QCOMPARE(int(s->doc().activeLayer()->mask->value(30, 50)), 255);
        QCOMPARE(int(s->doc().activeLayer()->mask->value(130, 50)), 0);
        QVERIFY(s->doc().selection().empty());
        s->deleteMask();
        // Nouveau calque : la zone copiée dans un calque au-dessus
        const int layers = s->doc().layerCount();
        run(2, true);
        QCOMPARE(s->doc().layerCount(), layers + 1);
        QVERIFY(s->doc().activeLayer()->pixelAt(30, 50).a == 255 && s->doc().activeLayer()->pixelAt(130, 50).a == 0);
        // Nouveau document
        const int docs = w.findChildren<CanvasWidget*>().size();
        run(4, true);
        QTRY_COMPARE(w.findChildren<CanvasWidget*>().size(), docs + 1);
    }

    void extrasOptions()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(100, 60, true);
        QAction* pixelGrid = w.command(QStringLiteral("view.show.pixelGrid"));
        QAction* layerEdges = w.command(QStringLiteral("view.show.layerEdges"));
        const bool gridBefore = pixelGrid->isChecked(), edgesBefore = layerEdges->isChecked();
        bool seen = false;
        const auto answer = [&](bool accept) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, timer, [&, timer, accept] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!d || d->objectName() != QLatin1String("extrasOptionsDialog")) return;
                timer->stop();
                timer->deleteLater();
                auto* grid = d->findChild<QCheckBox*>(QStringLiteral("extras_pixelGrid"));
                auto* edges = d->findChild<QCheckBox*>(QStringLiteral("extras_layerEdges"));
                QVERIFY(grid && edges);
                QCOMPARE(grid->isChecked(), gridBefore);
                QVERIFY(d->findChild<QCheckBox*>(QStringLiteral("extras_mesh"))->isEnabled()); // Filet : fait
                QVERIFY(!d->findChild<QCheckBox*>(QStringLiteral("extras_brushPreview"))->isEnabled()); // pas encore fait
                grid->setChecked(!gridBefore);
                edges->setChecked(!edgesBefore);
                seen = true;
                accept ? d->accept() : d->reject();
            });
            timer->start(20);
            w.command(QStringLiteral("view.show.showExtrasOptions"))->trigger();
        };
        answer(false);
        QVERIFY(seen);
        QCOMPARE(pixelGrid->isChecked(), gridBefore); // Annuler ne change rien
        seen = false;
        answer(true);
        QVERIFY(seen);
        QCOMPARE(pixelGrid->isChecked(), !gridBefore);
        QCOMPARE(layerEdges->isChecked(), !edgesBefore);
    }

    void lensCorrectionBatch()
    {
        QTemporaryDir in, out;
        QVERIFY(in.isValid() && out.isValid());
        // Une grille ; « plain » sans EXIF, « wide » avec une focale de 16 mm dans un segment APP1
        QImage grid(120, 80, QImage::Format_RGB32);
        grid.fill(QColor(70, 70, 70));
        for (int y = 0; y < 80; ++y)
            for (int x = 0; x < 120; ++x)
                if (x % 12 < 2 || y % 12 < 2) grid.setPixel(x, y, qRgb(230, 230, 230));
        QVERIFY(grid.save(in.filePath(QStringLiteral("plain.png"))));
        QByteArray jpeg;
        {
            QBuffer b(&jpeg);
            b.open(QIODevice::WriteOnly);
            QVERIFY(grid.save(&b, "JPEG", 100));
        }
        QByteArray tiff("II*\0\x08\0\0\0", 8);
        const auto le16 = [&](int v) { tiff.append(char(v & 255)).append(char((v >> 8) & 255)); };
        const auto le32 = [&](quint32 v) { for (int k = 0; k < 4; ++k) tiff.append(char((v >> (8 * k)) & 255)); };
        le16(1);
        le16(0x8769); le16(4); le32(1); le32(26); // IFD0 : pointeur EXIF → 26
        le32(0);
        le16(1);
        le16(0xA405); le16(3); le32(1); le16(16); le16(0); // FocalLengthIn35mmFilm = 16
        le32(0);
        QByteArray app1("\xFF\xE1", 2);
        const int len = tiff.size() + 8;
        app1.append(char(len >> 8)).append(char(len & 255)).append("Exif\0\0", 6).append(tiff);
        jpeg.insert(2, app1);
        {
            QFile f(in.filePath(QStringLiteral("wide.jpg")));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(jpeg);
        }
        QSettings st;
        st.setValue(QStringLiteral("lensBatch/input"), in.path());
        st.setValue(QStringLiteral("lensBatch/output"), out.path());
        st.setValue(QStringLiteral("lensBatch/format"), QStringLiteral("png"));
        st.setValue(QStringLiteral("lensBatch/matchBest"), true);
        st.setValue(QStringLiteral("lensBatch/autoScale"), false);
        st.setValue(QStringLiteral("lensBatch/edge"), 1);
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QAction* cmd = w.command(QStringLiteral("file.automate.lensCorrection"));
        QVERIFY(cmd->isEnabled());
        bool seen = false;
        auto* timer = new QTimer;
        QObject::connect(timer, &QTimer::timeout, timer, [&, timer] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!d || d->objectName() != QLatin1String("lensBatchDialog")) return;
            timer->stop();
            timer->deleteLater();
            // Une vérification qui échoue ferme quand même la boîte
            struct Close {
                QDialog* d;
                ~Close() { if (d->isVisible()) d->reject(); }
            } close{d};
            auto* type = d->findChild<QComboBox*>(QStringLiteral("lensBatchFormat"));
            QCOMPARE(type->currentText(), QStringLiteral("PNG"));
            // PSD : présent, grisé (pas encore d'écriture PSD)
            const int psd = type->findText(QStringLiteral("PSD"));
            QVERIFY(psd >= 0 && !qobject_cast<QStandardItemModel*>(type->model())->item(psd)->isEnabled());
            QVERIFY(d->findChild<QCheckBox*>(QStringLiteral("lensBatchMatchBest"))->isChecked());
            QCOMPARE(d->findChild<QLabel*>(QStringLiteral("lensBatchInputPath"))->text(), QDir::toNativeSeparators(in.path()));
            seen = true;
            d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        timer->start(20);
        cmd->trigger();
        QVERIFY(seen);
        const QImage plain(out.filePath(QStringLiteral("plain.png"))), wide(out.filePath(QStringLiteral("wide.png")));
        QVERIFY(!plain.isNull() && !wide.isNull());
        QCOMPARE(plain.convertToFormat(QImage::Format_RGB32), grid); // sans focale : aucun profil, l'image est gardée
        // Avec la focale de 16 mm : le profil générique déplace la grille
        const QImage source = QImage(in.filePath(QStringLiteral("wide.jpg"))).convertToFormat(QImage::Format_RGB32);
        int moved = 0;
        for (int y = 0; y < 80; y += 4)
            for (int x = 0; x < 120; x += 4)
                if (std::abs(qGray(source.pixel(x, y)) - qGray(wide.convertToFormat(QImage::Format_RGB32).pixel(x, y))) > 60) ++moved;
        QVERIFY(moved > 10);
    }

    void lensCorrection()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 120, true);
        Session* s = canvas->session();
        s->addLayer();
        img::Layer& l = *s->doc().activeLayer();
        l.pixels.fillRect({-l.x, -l.y, 200, 120}, {200, 40, 40, 255});
        QAction* cmd = w.command(QStringLiteral("filter.lensCorrection"));
        QVERIFY(cmd->isEnabled());
        QCOMPARE(cmd->shortcut(), QKeySequence(QStringLiteral("Ctrl+Shift+R")));
        bool checked = false;
        auto* timer = new QTimer;
        QObject::connect(timer, &QTimer::timeout, timer, [&, timer] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!d || d->objectName() != QLatin1String("lensDialog")) return;
            timer->stop();
            timer->deleteLater();
            QCOMPARE(currentLensDialog(), d);
            auto* view = d->findChild<QWidget*>(QStringLiteral("lensView"));
            QVERIFY(view);
            QVERIFY(d->findChild<QToolButton*>(QStringLiteral("lensRemoveDistortionTool"))->isChecked());
            QCOMPARE(d->findChild<QComboBox*>(QStringLiteral("lensEdge"))->currentText(), QStringLiteral("Transparence"));
            QVERIFY(currentLensSettings().identity());
            const double scale = std::min({(view->width() - 20) / 200.0, (view->height() - 20) / 120.0, 1.0});
            const QPointF origin((view->width() - 200 * scale) / 2, (view->height() - 120 * scale) / 2);
            const auto at = [&](double x, double y) { return (origin + QPointF(x, y) * scale).toPoint(); };
            // Outil Suppression de la déformation : tirer vers l'extérieur augmente la valeur
            QTest::mousePress(view, Qt::LeftButton, {}, at(150, 60));
            QTest::mouseMove(view, at(170, 60));
            QTest::mouseRelease(view, Qt::LeftButton, {}, at(170, 60));
            const double expected = 20 / (std::hypot(200.0, 120.0) / 2) * 100;
            QVERIFY(std::abs(currentLensSettings().distortion - expected) < 2);
            QCOMPARE(d->findChild<QComboBox*>(QStringLiteral("lensSettings"))->currentIndex(), 2); // Personnalisé
            // Outil Redressement : la ligne tracée devient horizontale
            d->findChild<QToolButton*>(QStringLiteral("lensStraightenTool"))->click();
            QTest::mousePress(view, Qt::LeftButton, {}, at(20, 50));
            QTest::mouseMove(view, at(100, 55));
            QTest::mouseRelease(view, Qt::LeftButton, {}, at(180, 60));
            const double want = -std::atan2((at(180, 60).y() - at(20, 50).y()) / scale, (at(180, 60).x() - at(20, 50).x()) / scale) * 180 / std::numbers::pi;
            QVERIFY(std::abs(d->findChild<QDoubleSpinBox*>(QStringLiteral("lensAngle"))->value() - want) < 0.05);
            // Par défaut remet tout à zéro ; puis un barillet sans mise à l'échelle auto laisse les coins transparents
            auto* settings = d->findChild<QComboBox*>(QStringLiteral("lensSettings"));
            settings->setCurrentIndex(0);
            emit settings->activated(0);
            QVERIFY(currentLensSettings().identity());
            d->findChild<QCheckBox*>(QStringLiteral("lensAutoScale"))->setChecked(false);
            d->findChild<QDoubleSpinBox*>(QStringLiteral("lensDistortion"))->setValue(-60);
            QCOMPARE(currentLensSettings().scale, 100.0);
            if (const char* dir = std::getenv("IMAGINE_CAPTURES")) {
                d->findChild<QCheckBox*>(QStringLiteral("lensShowGrid"))->setChecked(true);
                d->grab().save(QStringLiteral("%1/correction-objectif.png").arg(QLatin1String(dir)));
                d->findChild<QCheckBox*>(QStringLiteral("lensShowGrid"))->setChecked(false);
            }
            // Avec la mise à l'échelle auto, l'image s'agrandit pour cacher les coins
            d->findChild<QCheckBox*>(QStringLiteral("lensAutoScale"))->setChecked(true);
            QVERIFY(currentLensSettings().scale > 100);
            d->findChild<QCheckBox*>(QStringLiteral("lensAutoScale"))->setChecked(false);
            // Un profil générique s'ajoute aux réglages
            d->findChild<QListWidget*>(QStringLiteral("lensProfiles"))->setCurrentRow(2);
            QVERIFY(currentLensSettings().profile.has_value());
            d->findChild<QListWidget*>(QStringLiteral("lensProfiles"))->setCurrentRow(0);
            checked = true;
            d->accept();
        });
        timer->start(20);
        cmd->trigger();
        QVERIFY(checked);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Correction de l'objectif"));
        QVERIFY(s->doc().activeLayer()->pixelAt(0, 0).a < 10);
        QCOMPARE(s->doc().activeLayer()->pixelAt(100, 60).a, 255);
        QVERIFY(w.command(QStringLiteral("filter.lastFilter"))->isEnabled());
    }

    void liquify()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 120, true);
        Session* s = canvas->session();
        s->addLayer();
        // Des bandes verticales noires et blanches : une déformation horizontale les change
        img::Layer& l = *s->doc().activeLayer();
        for (int x = 0; x < 200; x += 10) l.pixels.fillRect({x - l.x, -l.y, 5, 120}, {255, 255, 255, 255});
        for (int x = 5; x < 200; x += 10) l.pixels.fillRect({x - l.x, -l.y, 5, 120}, {0, 0, 0, 255});
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const auto signature = [&] {
            long long sum = 0;
            for (int y = 0; y < 120; y += 3)
                for (int x = 0; x < 200; ++x) sum += (x + 1) * s->doc().activeLayer()->pixelAt(x, y).r;
            return sum;
        };
        QVERIFY(w.command(QStringLiteral("filter.liquify"))->isEnabled());
        QCOMPARE(w.command(QStringLiteral("filter.liquify"))->shortcut(), QKeySequence(QStringLiteral("Ctrl+Shift+X")));
        // Un glisser de la Déformation avant au milieu de l'image, puis action (accepter, annuler, tout restaurer)
        const auto run = [&](const std::function<void(QDialog*)>& finish) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, timer, [timer, finish] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!d || d->objectName() != QLatin1String("liquifyDialog")) return;
                timer->stop();
                timer->deleteLater();
                auto* view = d->findChild<QWidget*>(QStringLiteral("liquifyView"));
                QVERIFY(view);
                QVERIFY(d->findChild<QToolButton*>(QStringLiteral("liquifyForwardWarp"))->isChecked());
                QVERIFY(!d->findChild<QToolButton*>(QStringLiteral("liquifyFace"))->isEnabled()); // Fluidité de visage : grisée
                // La vue montre le document en entier, centré
                const double scale = std::min({(view->width() - 20) / 200.0, (view->height() - 20) / 120.0, 1.0});
                const QPointF origin((view->width() - 200 * scale) / 2, (view->height() - 120 * scale) / 2);
                const auto at = [&](double x, double y) { return (origin + QPointF(x, y) * scale).toPoint(); };
                d->findChild<QDoubleSpinBox*>(QStringLiteral("liquifySize"))->setValue(60);
                QTest::mousePress(view, Qt::LeftButton, {}, at(80, 60));
                for (int k = 1; k <= 10; ++k) QTest::mouseMove(view, at(80 + 3 * k, 60));
                QTest::mouseRelease(view, Qt::LeftButton, {}, at(110, 60));
                if (const char* dir = std::getenv("IMAGINE_CAPTURES")) {
                    d->findChild<QCheckBox*>(QStringLiteral("liquifyShowMesh"))->setChecked(true);
                    d->grab().save(QStringLiteral("%1/fluidite.png").arg(QLatin1String(dir)));
                    d->findChild<QCheckBox*>(QStringLiteral("liquifyShowMesh"))->setChecked(false);
                }
                finish(d);
            });
            timer->start(10);
            w.command(QStringLiteral("filter.liquify"))->trigger();
        };
        const long long before = signature();
        const int states = s->history().index();
        // Annuler : rien ne change
        run([](QDialog* d) { d->reject(); });
        QCOMPARE(signature(), before);
        QCOMPARE(s->history().index(), states);
        // Restaurer tout puis OK : rien à appliquer
        run([](QDialog* d) {
            d->findChild<QPushButton*>(QStringLiteral("liquifyRestoreAll"))->click();
            d->accept();
        });
        QCOMPARE(signature(), before);
        QCOMPARE(s->history().index(), states);
        // Ctrl+Z dans la boîte reprend le trait
        run([](QDialog* d) {
            QTest::keyClick(d, Qt::Key_Z, Qt::ControlModifier);
            d->accept();
        });
        QCOMPARE(s->history().index(), states);
        // OK : le calque est déformé, un état d'historique « Fluidité »
        run([](QDialog* d) { d->accept(); });
        QCOMPARE(label(), QStringLiteral("Fluidité"));
        const long long after = signature();
        QVERIFY(after != before);
        // Dernier filtre (Ctrl+Alt+F) : le même maillage encore une fois
        QVERIFY(w.command(QStringLiteral("filter.lastFilter"))->isEnabled());
        w.command(QStringLiteral("filter.lastFilter"))->trigger();
        QCOMPARE(label(), QStringLiteral("Fluidité"));
        QVERIFY(signature() != after);
        // Le dernier maillage est proposé à la prochaine ouverture
        run([](QDialog* d) {
            QVERIFY(d->findChild<QPushButton*>(QStringLiteral("liquifyLoadLastMesh"))->isEnabled());
            d->reject();
        });
    }

    void renderArt()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        Session* s = canvas->session();
        s->addLayer();
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const auto opaque = [&] {
            int n = 0;
            const img::Layer& l = *s->doc().activeLayer();
            for (int y = 0; y < 200; y += 2)
                for (int x = 0; x < 300; x += 2) n += l.pixelAt(x, y).a > 0;
            return n;
        };
        struct Case {
            const char* id;
            const char* title;
            const char* label;
        };
        for (const Case& c : {Case{"filter.render.tree", "Arbre", "Arbre"}, Case{"filter.render.pictureFrame", "Cadre", "Cadre photo"},
                              Case{"filter.render.flame", "Flamme", "Flamme"}}) {
            QTRY_VERIFY(w.command(QLatin1String(c.id))->isEnabled());
            const int before = opaque();
            const int layers = s->doc().layerCount();
            const QString title = QString::fromUtf8(c.title);
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, timer, [timer, title] {
                if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget()); d && d->windowTitle() == title) {
                    timer->stop();
                    timer->deleteLater();
                    QVERIFY(d->findChild<QLabel*>(QStringLiteral("renderPreview")));
                    if (const char* dir = std::getenv("IMAGINE_CAPTURES")) d->grab().save(QStringLiteral("%1/rendu-%2.png").arg(QLatin1String(dir), title));
                    d->accept();
                }
            });
            timer->start(10);
            w.command(QLatin1String(c.id))->trigger();
            QCOMPARE(label(), QString::fromUtf8(c.label));
            QCOMPARE(s->doc().layerCount(), layers); // le calque de pixels actif reçoit le dessin
            QVERIFY(opaque() > before);
        }
        // Sur un calque sans pixels (un groupe), le rendu va dans un nouveau calque
        s->doc().addLayer("Groupe");
        s->doc().activeLayer()->group = true;
        const int layers = s->doc().layerCount();
        auto* timer = new QTimer;
        QObject::connect(timer, &QTimer::timeout, timer, [timer] {
            if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget()); d && d->windowTitle() == QStringLiteral("Arbre")) {
                timer->stop();
                timer->deleteLater();
                d->accept();
            }
        });
        timer->start(10);
        w.command(QStringLiteral("filter.render.tree"))->trigger();
        QCOMPARE(s->doc().layerCount(), layers + 1);
        QCOMPARE(QString::fromStdString(s->doc().activeLayer()->name), QStringLiteral("Arbre"));
    }

    // Fusionner les composants de forme de la barre d'options, sur un tracé du panneau Tracés : ses opérations
    // fondues en contours simples, en un état d'historique
    void mergePathComponents()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true);
        Session* s = canvas->session();
        const int index = s->newPath(QStringLiteral("Tracé 1"));
        s->setActivePath(index);
        img::Path* path = s->pathAt(index);
        QVERIFY(path);
        img::Subpath a, b;
        a.closed = b.closed = true;
        a.knots = {img::Knot::corner(10, 10), img::Knot::corner(50, 10), img::Knot::corner(50, 50), img::Knot::corner(10, 50)};
        b.knots = {img::Knot::corner(30, 30), img::Knot::corner(70, 30), img::Knot::corner(70, 70), img::Knot::corner(30, 70)};
        b.op = img::PathOp::Combine;
        path->subpaths = {a, b};
        s->pathEdited(QStringLiteral("test"));
        w.setTool(Tool::Pen);
        QAction* merge = nullptr;
        for (QAction* m : w.findChild<OptionsBar*>()->findChildren<QAction*>(QStringLiteral("mergeComponents")))
            merge = m;
        QVERIFY(merge);
        merge->trigger();
        path = s->pathAt(index);
        QCOMPARE(path->subpaths.size(), size_t(1)); // les deux carrés réunis en un contour
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Fusionner les composants de forme"));
        const auto cb = path->controlBounds();
        QVERIFY(cb && std::abs((*cb)[0] - 10) < 0.6 && std::abs((*cb)[2] - 70) < 0.6);
        s->undo();
        QCOMPARE(s->pathAt(index)->subpaths.size(), size_t(2));
    }

    // « Créer : Masque » et « Forme » de la barre des plumes : masque vectoriel, puis calque de forme d'après le
    // tracé de travail (qui devient la forme)
    void penMakeMaskAndShape()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true);
        Session* s = canvas->session();
        s->addLayer();
        w.setTool(Tool::Pen);
        const int work = s->drawingPath();
        img::Path* path = s->pathAt(work);
        QVERIFY(path);
        path->subpaths.push_back({true, {img::Knot::corner(10, 10), img::Knot::corner(60, 10), img::Knot::corner(60, 60), img::Knot::corner(10, 60)}});
        s->pathEdited(QStringLiteral("test"));
        s->setActivePath(work);
        QWidget* page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
        auto* mask = page->findChild<QPushButton*>(QStringLiteral("pathMakeMask"));
        auto* shape = page->findChild<QPushButton*>(QStringLiteral("pathMakeShape"));
        QVERIFY(mask && mask->isEnabled() && shape && shape->isEnabled());
        mask->click();
        QVERIFY(s->doc().activeLayer()->vmask);
        s->undo();
        QVERIFY(!s->doc().activeLayer()->vmask);
        // Forme : un calque « Forme 1 » de la couleur de premier plan ; le tracé de travail quitte le panneau
        w.tools().foreground = QColor(0, 128, 255);
        w.tools().shape.fill = QColor();
        const size_t paths = s->paths().size();
        s->setActivePath(work);
        shape->click();
        const img::Layer* l = s->doc().activeLayer();
        QVERIFY(l && l->shape && l->vmask);
        QCOMPARE(QString::fromStdString(l->name), QStringLiteral("Forme 1"));
        QCOMPARE(l->vmask->path.subpaths.size(), size_t(1));
        QCOMPARE(s->paths().size(), paths - 1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Créer une forme à partir du tracé"));
        uint8_t px[4];
        s->doc().composite({30, 30, 1, 1}, px, 4);
        QVERIFY(px[0] == 0 && px[1] == 128 && px[2] == 255);
        s->undo();
        QCOMPARE(s->paths().size(), paths);
    }

    // Options de tracé de l'engrenage : épaisseur et couleur d'affichage des tracés, partagées par les plumes et les formes
    void pathDisplayOptions()
    {
        MainWindow w;
        w.resize(900, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::Pen);
        const int work = s->drawingPath();
        s->pathAt(work)->subpaths.push_back({false, {img::Knot::corner(20, 100), img::Knot::corner(180, 100)}});
        s->pathEdited(QStringLiteral("test"));
        s->setActivePath(work);
        QWidget* page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
        auto* thickness = page->findChild<QSpinBox*>(QStringLiteral("pathThickness"));
        auto* color = page->findChild<QComboBox*>(QStringLiteral("pathColor"));
        QVERIFY(thickness && thickness->isEnabled() && color && color->isEnabled());
        QCOMPARE(color->currentText(), QStringLiteral("Par défaut"));
        thickness->setValue(5);
        const int red = color->findText(QStringLiteral("Rouge"));
        QVERIFY(red > 0);
        emit color->activated(red);
        QCOMPARE(w.tools().pathThickness, 5);
        QCOMPARE(w.tools().pathColor, QColor(Qt::red));
        // L'écran : une ligne rouge d'au moins 4 px d'épaisseur au milieu du tracé
        const QImage shot = canvas->grab().toImage();
        const QPoint mid = canvas->fromDoc({100, 100}).toPoint();
        int reds = 0;
        for (int dy = -4; dy <= 4; ++dy) {
            const QColor c = shot.pixelColor(mid.x(), mid.y() + dy);
            if (c.red() > 200 && c.green() < 60 && c.blue() < 60) ++reds;
        }
        QVERIFY2(reds >= 4, qPrintable(QString::number(reds)));
        // La page des formes montre les mêmes réglages
        w.setTool(Tool::Rectangle);
        page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
        QCOMPARE(page->findChild<QSpinBox*>(QStringLiteral("pathThickness"))->value(), 5);
        // Plume › Élastique : après un clic, le segment suivant suit le pointeur (rien sans l'option)
        {
            w.tools().pathThickness = 3;
            w.setTool(Tool::Pen);
            QWidget* penPage = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
            auto* rubber = penPage->findChild<QCheckBox*>(QStringLiteral("rubberBand"));
            QVERIFY(rubber && rubber->isEnabled() && !rubber->isChecked());
            s->setActivePath(-1);
            const QPoint a = canvas->fromDoc({30, 40}).toPoint(), b = canvas->fromDoc({170, 40}).toPoint();
            QTest::mouseClick(canvas, Qt::LeftButton, {}, a);
            QVERIFY(canvas->penSubpath() >= 0);
            const auto redAt = [&](QPointF d) {
                const QImage shot = canvas->grab().toImage();
                const QPoint q = canvas->fromDoc(d).toPoint();
                const QColor c = shot.pixelColor(q);
                return c.red() > 200 && c.green() < 60;
            };
            QTest::mouseMove(canvas, b);
            QVERIFY(!redAt({100, 40}));
            rubber->setChecked(true);
            QTest::mouseMove(canvas, b + QPoint(0, 1));
            QTest::mouseMove(canvas, b);
            QVERIFY(redAt({100, 40}));
            canvas->endPath();
        }
        QCOMPARE(page->findChild<QComboBox*>(QStringLiteral("pathColor"))->currentText(), QStringLiteral("Rouge"));
    }

    // Alignement et Disposition des tracés : Sélection de tracé sur trois composants, Maj + clic pour en ajouter
    void pathAlignArrange()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::Pen);
        const int work = s->drawingPath();
        const auto sq = [](double x, double y, double ww) {
            img::Subpath sp;
            sp.closed = true;
            sp.knots = {img::Knot::corner(x, y), img::Knot::corner(x + ww, y), img::Knot::corner(x + ww, y + ww), img::Knot::corner(x, y + ww)};
            return sp;
        };
        s->pathAt(work)->subpaths = {sq(10, 10, 20), sq(80, 40, 30), sq(150, 70, 25)};
        s->pathEdited(QStringLiteral("test"));
        s->setActivePath(work);
        w.setTool(Tool::PathSelection);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 10));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(95, 40));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(160, 70));
        QCOMPARE(canvas->pathSelection().size(), size_t(12));
        QWidget* page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
        auto* align = page->findChild<QToolButton*>(QStringLiteral("pathAlign"));
        auto* arrange = page->findChild<QToolButton*>(QStringLiteral("pathArrange"));
        QVERIFY(align && align->isEnabled() && arrange && arrange->isEnabled());
        // Aligner les bords supérieurs : tous à 10, un état d'historique
        align->menu()->findChild<QAction*>(QStringLiteral("pathAlign0_3"))->trigger();
        const img::Path& path = *s->pathAt(work);
        for (const img::Subpath& sp : path.subpaths) QCOMPARE(img::subpathBounds(sp)[1], 10.0);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Aligner les composants"));
        // Répartir les centres horizontaux : 20, 95, 162,5 → 20, 91,25, 162,5
        align->menu()->findChild<QAction*>(QStringLiteral("pathAlign1_1"))->trigger();
        QCOMPARE(img::subpathBounds(s->pathAt(work)->subpaths[1])[0], 76.25);
        // Aligner sur la zone de travail : bords droits à 200
        align->menu()->findChild<QAction*>(QStringLiteral("pathAlignToCanvas"))->trigger();
        QVERIFY(w.tools().pathAlignToCanvas);
        align->menu()->findChild<QAction*>(QStringLiteral("pathAlign0_2"))->trigger();
        for (const img::Subpath& sp : s->pathAt(work)->subpaths) QCOMPARE(img::subpathBounds(sp)[2], 200.0);
        w.tools().pathAlignToCanvas = false;
        // Disposition : seul le premier composant choisi, mis au premier plan (en fin de liste)
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({100, 150}).toPoint()); // dans le vide
        QVERIFY(canvas->pathSelection().empty());
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({180, 30}).toPoint()); // coin du premier carré
        const img::Subpath first = s->pathAt(work)->subpaths[0];
        QCOMPARE(canvas->pathSelection().size(), size_t(4));
        arrange->menu()->findChild<QAction*>(QStringLiteral("pathArrange0"))->trigger();
        QCOMPARE(s->pathAt(work)->subpaths.back(), first);
        QCOMPARE(canvas->pathSelection().begin()->first, 2);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Mettre la forme au premier plan"));
        s->undo();
        QCOMPARE(s->pathAt(work)->subpaths.front(), first);
    }

    // Plume en mode Forme : le premier clic crée un calque de forme « Forme 1 », les clics suivants ajoutent ses points ;
    // la Plume libre aussi
    void penShapeMode()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        w.tools().foreground = QColor(255, 0, 0);
        w.setTool(Tool::Pen);
        QWidget* page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
        auto* mode = page->findChild<QComboBox*>(QStringLiteral("penMode"));
        QVERIFY(mode);
        auto* model = qobject_cast<QStandardItemModel*>(mode->model());
        QVERIFY(model->item(0)->isEnabled() && !model->item(2)->isEnabled());
        QVERIFY(!page->findChild<QToolButton*>(QStringLiteral("shapeFill"))->isVisibleTo(page));
        mode->setCurrentIndex(0);
        QVERIFY(w.tools().penShape);
        // Mode Forme : Fond, Contour, L et H dans la barre, comme Photoshop
        QVERIFY(page->findChild<QToolButton*>(QStringLiteral("shapeFill"))->isVisibleTo(page));
        QVERIFY(page->findChild<QToolButton*>(QStringLiteral("shapeStroke"))->isVisibleTo(page));
        const int layers = d.layerCount();
        const int states = s->history().count();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 20));
        QCOMPARE(d.layerCount(), layers + 1);
        QVERIFY(d.activeLayer()->shape);
        QCOMPARE(QString::fromStdString(d.activeLayer()->name), QStringLiteral("Forme 1"));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Nouveau calque de forme"));
        QCOMPARE(s->history().count(), states + 1);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(120, 20));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(120, 120));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 20)); // fermé sur le premier point
        QCOMPARE(d.activeLayer()->vmask->path.subpaths.size(), size_t(1));
        QVERIFY(d.activeLayer()->vmask->path.subpaths[0].closed);
        uint8_t px[4];
        d.composite({90, 40, 1, 1}, px, 4); // dans le triangle : rouge
        QVERIFY(px[0] == 255 && px[1] == 0);
        canvas->endPath();
        // Annuler jusqu'avant le calque de forme
        while (s->history().index() > states - 1) s->undo();
        QCOMPARE(d.layerCount(), layers);
        // Plume libre : un calque de forme d'après le trait
        w.setTool(Tool::FreeformPen);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(30, 150));
        for (int i = 1; i <= 10; ++i) QTest::mouseMove(canvas, at(30 + i * 10, 150 + (i % 2) * 5));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(130, 150));
        QCOMPARE(d.layerCount(), layers + 1);
        QVERIFY(d.activeLayer()->shape);
        w.tools().penShape = false;
    }

    // Tab : panneaux, outils et barre d'options masqués puis rendus ; Maj + Tab : les panneaux seuls ; dans un champ,
    // Tab garde son rôle
    void tabHidesPanels()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true);
        canvas->setFocus();
        QWidget* layers = w.panel(QStringLiteral("layers"));
        auto* bar = w.findChild<OptionsBar*>();
        QTRY_VERIFY(layers->isVisible() && bar->isVisible());
        QTest::keyClick(canvas, Qt::Key_Tab);
        QCOMPARE(w.panelsHidden(), 1);
        QTRY_VERIFY(!layers->isVisible());
        QVERIFY(!bar->isVisible());
        QTest::keyClick(canvas, Qt::Key_Tab);
        QCOMPARE(w.panelsHidden(), 0);
        QTRY_VERIFY(layers->isVisible());
        QVERIFY(bar->isVisible());
        QVERIFY(canvas->hasFocus());
        QTest::keyClick(canvas, Qt::Key_Backtab, Qt::ShiftModifier);
        QCOMPARE(w.panelsHidden(), 2);
        QTRY_VERIFY(!layers->isVisible());
        QVERIFY(bar->isVisible());
        QTest::keyClick(canvas, Qt::Key_Backtab, Qt::ShiftModifier);
        QCOMPARE(w.panelsHidden(), 0);
        QTRY_VERIFY(layers->isVisible());
        // Dans un champ de la barre d'options : pas de masquage
        w.setTool(Tool::Brush);
        QAbstractSpinBox* field = nullptr;
        for (QAbstractSpinBox* f : bar->findChildren<QAbstractSpinBox*>())
            if (f->isVisible() && f->isEnabled()) field = f;
        QVERIFY(field);
        field->setFocus();
        QTRY_VERIFY(field->hasFocus());
        QTest::keyClick(field, Qt::Key_Tab);
        QCOMPARE(w.panelsHidden(), 0);
    }

    void combineShapes()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true);
        Session* s = canvas->session();
        const auto rect = [](double x, double y, double ww, double hh) {
            img::Path p;
            img::Subpath sp;
            sp.closed = true;
            sp.knots = {img::Knot::corner(x, y), img::Knot::corner(x + ww, y), img::Knot::corner(x + ww, y + hh), img::Knot::corner(x, y + hh)};
            p.subpaths.push_back(sp);
            return p;
        };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const auto alpha = [&](int x, int y) { return s->render().pixelColor(x, y); };
        const int a = s->newShapeLayer(rect(10, 10, 40, 40), {255, 0, 0, 255}, QStringLiteral("Rectangle"));
        const int b = s->newShapeLayer(rect(40, 20, 20, 20), {0, 0, 255, 255}, QStringLiteral("Rectangle"));
        QVERIFY(a >= 0 && b > a);
        const int layers = s->doc().layerCount();
        // Les deux calques sélectionnés : fusionnés dans le plus haut, qui garde son remplissage
        s->doc().setActive(b);
        s->doc().setLayerSelected(a, true);
        s->layersChanged();
        QTRY_VERIFY(w.command(QStringLiteral("layer.combineShapes.subtractFrontShape"))->isEnabled());
        w.command(QStringLiteral("layer.combineShapes.subtractFrontShape"))->trigger();
        QCOMPARE(s->doc().layerCount(), layers - 1);
        QCOMPARE(label(), QStringLiteral("Soustraire la forme du premier plan"));
        const img::Layer& top = *s->doc().activeLayer();
        QVERIFY(top.shape);
        QCOMPARE(QString::fromStdString(top.name), QStringLiteral("Rectangle 2"));
        QCOMPARE(int(top.vmask->path.subpaths.size()), 2);
        QCOMPARE(int(top.vmask->path.subpaths[1].op), int(img::PathOp::Subtract));
        QCOMPARE(alpha(20, 20), QColor(0, 0, 255)); // remplissage du calque du haut
        QCOMPARE(alpha(45, 30), QColor(255, 255, 255)); // zone soustraite
        // Un seul calque : ses composants changent d'opération
        w.command(QStringLiteral("layer.combineShapes.unite"))->trigger();
        QCOMPARE(int(s->doc().activeLayer()->vmask->path.subpaths[1].op), int(img::PathOp::Combine));
        QCOMPARE(alpha(45, 30), QColor(0, 0, 255));
        // Fusionner les composants : un seul contour, même surface
        w.command(QStringLiteral("layer.combineShapes.mergeShapeComponents"))->trigger();
        QCOMPARE(label(), QStringLiteral("Fusionner les composants de forme"));
        QCOMPARE(int(s->doc().activeLayer()->vmask->path.subpaths.size()), 1);
        QCOMPARE(alpha(55, 30), QColor(0, 0, 255));
        QCOMPARE(alpha(55, 45), QColor(255, 255, 255));
        s->undo();
        s->undo();
        s->undo();
        QCOMPARE(s->doc().layerCount(), layers);
    }

    void screenModes()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        const auto* layers = w.findChild<LayersPanel*>();
        QVERIFY(layers);
        QTRY_VERIFY(layers->isVisible());
        QCOMPARE(w.screenMode(), 0);
        // Plein écran : ni menus, ni panneaux, ni barres, fond noir
        w.command(QStringLiteral("view.screenMode.fullScreen"))->trigger();
        QCOMPARE(w.screenMode(), 2);
        QVERIFY(w.command(QStringLiteral("view.screenMode.fullScreen"))->isChecked());
        QVERIFY(!w.command(QStringLiteral("view.screenMode.standard"))->isChecked());
        QTRY_VERIFY(!layers->isVisible());
        QVERIFY(!w.titleBar()->isVisible());
        QCOMPARE(canvas->pasteboard(), QColor(Qt::black));
        // F : le suivant (retour au mode standard), qui rend les panneaux
        QTest::keyClick(&w, Qt::Key_F);
        QCOMPARE(w.screenMode(), 0);
        QTRY_VERIFY(layers->isVisible());
        QVERIFY(w.titleBar()->isVisible());
        QCOMPARE(canvas->pasteboard(), QColor(0x28, 0x28, 0x28));
        // Avec barre de menus : panneaux et menus restent, les onglets des documents disparaissent
        QTest::keyClick(&w, Qt::Key_F);
        QCOMPARE(w.screenMode(), 1);
        QVERIFY(w.titleBar()->isVisible() && layers->isVisible());
        // Maj+F : le précédent
        QTest::keyClick(&w, Qt::Key_F, Qt::ShiftModifier);
        QCOMPARE(w.screenMode(), 0);
    }

    void purge()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto whenDialog = [](const QString& title, std::function<void(QDialog*)> act) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, timer, [timer, title, act] {
                if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget()); d && d->windowTitle() == title) {
                    timer->stop();
                    timer->deleteLater();
                    act(d);
                }
            });
            timer->start(10);
        };
        CanvasWidget* canvas = w.newDocument(40, 30, true);
        Session* s = canvas->session();
        for (int i = 0; i < 3; ++i) {
            s->doc().addLayer("Calque");
            s->layersChanged();
            s->commit(QStringLiteral("Nouveau calque"));
        }
        QCOMPARE(s->history().count(), 4);
        QTRY_VERIFY(w.command(QStringLiteral("edit.purge.undo"))->isEnabled());
        // Annuler : l'état d'avant disparaît ; la confirmation refusée ne change rien
        whenDialog(QStringLiteral("Imagine"), [](QDialog* box) { box->reject(); });
        w.command(QStringLiteral("edit.purge.undo"))->trigger();
        QCOMPARE(s->history().count(), 4);
        whenDialog(QStringLiteral("Imagine"), [](QDialog* box) { qobject_cast<QMessageBox*>(box)->button(QMessageBox::Ok)->click(); });
        w.command(QStringLiteral("edit.purge.undo"))->trigger();
        QCOMPARE(s->history().count(), 3);
        QCOMPARE(s->history().index(), 2);
        QCOMPARE(int(s->doc().layers().size()), 4);
        QVERIFY(!s->fadeable());
        // Historiques : seul l'état courant reste, Annuler est grisé
        whenDialog(QStringLiteral("Imagine"), [](QDialog* box) { qobject_cast<QMessageBox*>(box)->button(QMessageBox::Ok)->click(); });
        w.command(QStringLiteral("edit.purge.histories"))->trigger();
        QCOMPARE(s->history().count(), 1);
        QCOMPARE(int(s->doc().layers().size()), 4);
        QTRY_VERIFY(!w.command(QStringLiteral("edit.purge.undo"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("edit.purge.histories"))->isEnabled());
        // Presse-papiers : une image copiée est oubliée
        QApplication::clipboard()->setImage(QImage(4, 4, QImage::Format_RGB32));
        QTRY_VERIFY(w.command(QStringLiteral("edit.purge.clipboard"))->isEnabled());
        whenDialog(QStringLiteral("Imagine"), [](QDialog* box) { qobject_cast<QMessageBox*>(box)->button(QMessageBox::Ok)->click(); });
        w.command(QStringLiteral("edit.purge.clipboard"))->trigger();
        QTRY_VERIFY(!w.command(QStringLiteral("edit.purge.clipboard"))->isEnabled());
    }

    // Groupe : la transformation manuelle, les rotations et les symétries emportent tout son contenu, comme Photoshop
    void transformGroup()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        // Rouge en (10..30, 10..30) sur « Calque 1 », bleu en (40..60, 10..30) sur un autre calque, dans un groupe
        d.layer(0).pixels.fillRect({10, 10, 20, 20}, {255, 0, 0, 255});
        s->addLayer();
        d.activeLayer()->pixels.fillRect({40, 10, 20, 20}, {0, 0, 255, 255});
        s->pixelsChanged(QRect(0, 0, 200, 100));
        s->commit(QStringLiteral("Remplir"));
        d.setLayerSelected(0, true);
        s->groupSelected(QStringLiteral("Groupe 1"));
        QVERIFY(d.activeLayer()->group);
        const auto px = [&](int x, int y) { return s->render().pixelColor(x, y); };
        for (const char* id : {"edit.freeTransform", "edit.transform.flipHorizontal", "edit.transform.rotate180", "edit.transform.warp"})
            QTRY_VERIFY2(w.command(QLatin1String(id))->isEnabled(), id);
        QVERIFY(!w.command(QStringLiteral("edit.fill"))->isEnabled());
        // Symétrie horizontale du groupe : autour du centre du cadre commun (10..60), le rouge passe à droite
        w.command(QStringLiteral("edit.transform.flipHorizontal"))->trigger();
        QCOMPARE(px(50, 20), QColor(255, 0, 0));
        QCOMPARE(px(20, 20), QColor(0, 0, 255));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Symétrie"));
        s->undo();
        QCOMPARE(px(20, 20), QColor(255, 0, 0));
        // Transformation manuelle : le cadre est celui des deux calques ; échelle 2 autour du centre (35, 20)
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(canvas->isTransforming() && s->transformingMany());
        TransformState& t = w.tools().transform;
        QCOMPARE(t.box, QRectF(10, 10, 50, 20));
        t.scaleX = t.scaleY = 2; // rouge : -15..25, bleu : 45..85
        canvas->commitTransform();
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Transformation manuelle"));
        QCOMPARE(px(5, 10), QColor(255, 0, 0));
        QCOMPARE(px(80, 25), QColor(0, 0, 255));
        QCOMPARE(px(35, 20).alpha(), 0);
        QVERIFY(d.layer(0).visible && d.layer(1).visible); // remis visibles
        // Annuler la transformation (Échap) : rien ne change
        s->undo();
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(px(20, 20), QColor(255, 0, 0));
        QCOMPARE(px(50, 20), QColor(0, 0, 255));
        // Un calque verrouillé dans le groupe empêche la transformation (avec un message)
        d.layer(0).locks = img::LockPosition;
        QTimer::singleShot(0, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(!canvas->isTransforming());
    }

    // Edition › Transformation › Rotation avec une sélection : seuls les pixels sélectionnés tournent, et la sélection
    // les suit (Photoshop)
    void turnSelectedPixels()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({10, 10, 20, 10}, {255, 0, 0, 255}); // sélectionné : rouge 20 × 10
        d.layer(0).pixels.fillRect({60, 10, 10, 10}, {0, 0, 255, 255}); // hors sélection
        s->pixelsChanged(QRect(0, 0, 100, 60));
        s->commit(QStringLiteral("Remplir"));
        s->combineSelection(img::Mask::rect(100, 60, {5, 5, 30, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        w.command(QStringLiteral("edit.transform.rotate90Cw"))->trigger();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Rotation"));
        // Le cadre (10..30, 10..20) tourne autour de son centre (20, 15) : (15..25, 5..25)
        QCOMPARE(d.layer(0).pixelAt(15, 5), (img::Rgba8{255, 0, 0, 255}));
        QCOMPARE(d.layer(0).pixelAt(24, 24), (img::Rgba8{255, 0, 0, 255}));
        QCOMPARE(int(d.layer(0).pixelAt(11, 12).a), 0);
        QCOMPARE(int(d.layer(0).pixelAt(26, 12).a), 0);
        QCOMPARE(d.layer(0).pixelAt(65, 15), (img::Rgba8{0, 0, 255, 255})); // le reste ne bouge pas
        QVERIFY(d.hasSelection());
        QCOMPARE(int(d.selection().at(20, 3)), 255); // la sélection tourne aussi
        // Symétrie verticale : même chose, la sélection reste en place autour de son centre
        s->undo();
        w.command(QStringLiteral("edit.transform.flipHorizontal"))->trigger();
        QCOMPARE(d.layer(0).pixelAt(10, 10), (img::Rgba8{255, 0, 0, 255}));
        QCOMPARE(d.layer(0).pixelAt(65, 15), (img::Rgba8{0, 0, 255, 255}));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Symétrie"));
    }

    void transformSelection()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        QAction* cmd = w.command(QStringLiteral("select.transformSelection"));
        QTRY_VERIFY(!cmd->isEnabled());
        s->combineSelection(img::Mask::rect(200, 100, {10, 10, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QTRY_VERIFY(cmd->isEnabled());
        const img::Rgba8 before = d.layer(0).pixelAt(15, 15);
        cmd->trigger();
        QVERIFY(canvas->isTransforming() && s->transformingOutline());
        TransformState& t = w.tools().transform;
        QCOMPARE(t.box, QRectF(10, 10, 20, 20));
        t.scaleX = t.scaleY = 2; // autour du centre (20, 20) : 0..40
        canvas->commitTransform();
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Transformer la sélection"));
        QCOMPARE(int(d.selection().at(2, 2)), 255);
        QCOMPARE(int(d.selection().at(38, 38)), 255);
        QCOMPARE(int(d.selection().at(45, 20)), 0);
        QCOMPARE(d.layer(0).pixelAt(15, 15), before); // les pixels n'ont pas bougé
    }

    void guidesAndSnap()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint a, QPoint b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, a);
            for (int i = 1; i <= 6; ++i) {
                const QPointF p = QPointF(a) + QPointF(b - a) * i / 6;
                QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, b);
        };
        // Ctrl+R : règles ; tirer de la règle de gauche donne un repère vertical
        w.command(QStringLiteral("view.rulers"))->trigger();
        QVERIFY(canvas->extras().rulers);
        drag(QPoint(8, at(0, 50).y()), at(50, 50));
        QCOMPARE(d.guides.size(), size_t(1));
        QVERIFY(d.guides[0].vertical);
        QCOMPARE(d.guides[0].position, 50.0);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Nouveau repère"));
        // Règle du haut, Alt : orientation changée (vertical)
        drag(QPoint(at(120, 0).x(), 8), at(120, 40), Qt::AltModifier);
        QCOMPARE(d.guides.size(), size_t(2));
        QVERIFY(d.guides[1].vertical);
        QCOMPARE(d.guides[1].position, 120.0);
        // Outil Déplacement : glisser un repère le déplace ; le ramener sur la règle le supprime
        w.setTool(Tool::Move);
        drag(at(50, 80), at(70, 80));
        QCOMPARE(d.guides[0].position, 70.0);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Déplacer le repère"));
        drag(at(120, 80), QPoint(at(0, 80).x() < 16 ? 8 : 8, 8));
        QCOMPARE(d.guides.size(), size_t(1));
        // Magnétisme : le rectangle de sélection s'aimante au repère x = 70 (portée de 8 pixels d'écran)
        w.setTool(Tool::RectMarquee);
        drag(at(20, 20), at(68, 60));
        QCOMPARE(d.selection().bounds().x + d.selection().bounds().w, 70);
        // Sans magnétisme : la souris décide
        w.command(QStringLiteral("view.snap"))->trigger();
        QVERIFY(!w.command(QStringLiteral("view.snapTo.guides"))->isEnabled());
        s->deselect(); // un appui dans la sélection déplacerait son contour
        drag(at(20, 20), at(68, 60));
        QCOMPARE(d.selection().bounds().x + d.selection().bounds().w, 68);
        w.command(QStringLiteral("view.snap"))->trigger();
        // Nouvelle disposition de repères (calcul) puis Effacer les repères ; l'annulation les rend
        img::GuideLayout l;
        l.columns = 4;
        l.clear = true;
        std::string why;
        s->setGuides(*img::layoutGuides(l, d.bounds(), d.guides, why), QStringLiteral("Nouvelle disposition de repères"));
        QCOMPARE(d.guides.size(), size_t(5)); // 0, 50, 100, 150, 200 (colonnes sans gouttière)
        QVERIFY(w.command(QStringLiteral("view.clearGuides"))->isEnabled());
        w.command(QStringLiteral("view.clearGuides"))->trigger();
        QVERIFY(d.guides.empty());
        s->undo();
        QCOMPARE(d.guides.size(), size_t(5));
        // Choisir un repère (outil Déplacement) puis Effacer les repères sélectionnés
        w.setTool(Tool::Move);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 70));
        QCOMPARE(canvas->selectedGuides().size(), size_t(1));
        QVERIFY(w.command(QStringLiteral("view.clearSelectedGuides"))->isEnabled());
        w.command(QStringLiteral("view.clearSelectedGuides"))->trigger();
        QCOMPARE(d.guides.size(), size_t(4));
        // Verrouiller les repères : plus de déplacement
        w.command(QStringLiteral("view.lockGuides"))->trigger();
        const double before = d.guides[1].position;
        drag(at(before, 70), at(before + 20, 70));
        QCOMPARE(d.guides[1].position, before);
        w.command(QStringLiteral("view.lockGuides"))->trigger();
        // Grille : affichée, et le magnétisme s'y aimante (pas de 25 mm à 72 ppi ÷ 4 subdivisions ≈ 17,7 px)
        w.command(QStringLiteral("view.show.grid"))->trigger();
        QVERIFY(canvas->extras().grid);
        w.command(QStringLiteral("view.clearGuides"))->trigger();
        const QPointF snapped = canvas->snapPoint({36, 36});
        QVERIFY2(std::abs(snapped.x() - 25.4 / 25.4 * 72 * 25 / 25.4 / 4 * 2) < 0.01, qPrintable(QString::number(snapped.x())));
        // Tranches d'après les repères : 1 repère vertical et 1 horizontal → 4 tranches
        s->setGuides({{true, 80, std::nullopt}, {false, 30, std::nullopt}}, QStringLiteral("Repères"));
        w.setTool(Tool::Slice);
        QPushButton* fromGuides = nullptr;
        for (QPushButton* b : w.findChildren<QPushButton*>(QStringLiteral("slicesFromGuides")))
            if (b->isVisible()) fromGuides = b;
        QVERIFY(fromGuides && fromGuides->isEnabled());
        fromGuides->click();
        QCOMPARE(d.slices.size(), size_t(4));
        QCOMPARE(d.slices[3].rect, (img::Rect{80, 30, 120, 70}));
        // Extras (Ctrl+H) cache la grille
        w.command(QStringLiteral("view.extras"))->trigger();
        QVERIFY(!canvas->extras().grid);
        w.command(QStringLiteral("view.extras"))->trigger();
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            s->setGuides(*img::layoutGuides(l, d.bounds(), {}, why), QString());
            QApplication::processEvents();
            w.grab().save(dir + QStringLiteral("/reperes.png"));
        }
    }

    void moveAlign()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, false);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        // Trois carrés sur trois calques
        const auto square = [&](int x, int y) {
            s->addLayer();
            std::vector<uint8_t> px(10 * 10 * 4, 255);
            d.activeLayer()->pixels.writeRect({x, y, 10, 10}, px.data(), 40);
            s->commit(QStringLiteral("Carré"));
            return d.active();
        };
        const int a = square(0, 0), b = square(40, 30), c = square(100, 60);
        // Un seul calque : aligné sur la zone de travail ; la répartition demande trois calques
        QVERIFY(w.command(QStringLiteral("layer.align.rightEdges"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("layer.distribute.leftEdges"))->isEnabled());
        w.command(QStringLiteral("layer.align.rightEdges"))->trigger();
        QCOMPARE(img::contentBounds(d.layer(c)).x, 190);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Aligner les bords droits"));
        // Trois calques choisis : bouton « Aligner les bords supérieurs » de la barre de l'outil Déplacement
        s->setActiveLayer(a);
        s->selectLayerRange(c, {a, b, c});
        w.setTool(Tool::Move);
        QToolButton* top = nullptr;
        for (QToolButton* t : w.findChildren<QToolButton*>(QStringLiteral("moveAlign0")))
            if (t->isVisible()) top = t;
        QVERIFY(top && top->isEnabled());
        top->click();
        QCOMPARE(img::contentBounds(d.layer(b)).y, 0);
        QCOMPARE(img::contentBounds(d.layer(c)).y, 0);
        // Répartir les centres horizontaux : centres 5, 45, 195 → 5, 100, 195
        w.command(QStringLiteral("layer.distribute.horizontalCenters"))->trigger();
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Répartir"));
        QCOMPARE(img::contentBounds(d.layer(b)).x, 95);
        // Sélection automatique : un clic sur le carré a rend son calque actif et le glisse
        s->setActiveLayer(c);
        QCheckBox* autoSel = nullptr;
        for (QCheckBox* t : w.findChildren<QCheckBox*>(QStringLiteral("moveAutoSelect")))
            if (t->isVisible()) autoSel = t;
        QVERIFY(autoSel);
        autoSel->setChecked(true);
        QVERIFY(w.tools().move.autoSelect);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(5, 5));
        QCOMPARE(d.active(), a);
        // Ailleurs que sur un pixel : rien ne change
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(60, 80));
        QCOMPARE(d.active(), a);
        autoSel->setChecked(false);
        // Ctrl + clic : sélection automatique le temps du clic
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ControlModifier, at(195, 5));
        QCOMPARE(d.active(), c);
        // Options de transf. : une poignée lance la transformation manuelle
        QCheckBox* controls = nullptr;
        for (QCheckBox* t : w.findChildren<QCheckBox*>(QStringLiteral("moveTransformControls")))
            if (t->isVisible()) controls = t;
        QVERIFY(controls);
        controls->setChecked(true);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(200, 10));
        QVERIFY(canvas->isTransforming());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(200, 10));
        canvas->cancelTransform();
        // Position verrouillée : refus avec un message, rien ne bouge
        d.layer(b).locks = img::LockPosition;
        s->setActiveLayer(a);
        s->selectLayerRange(c, {a, b, c});
        QString why;
        QVERIFY(!s->alignLayers(0, &why));
        QVERIFY(why.contains(QStringLiteral("verrouillé")));
    }

    void sliceTools()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        w.command(QStringLiteral("view.snap"))->trigger(); // tracés au pixel près, sans magnétisme
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(a.x(), a.y()));
            for (int i = 1; i <= 6; ++i) {
                const QPointF p = a + (b - a) * i / 6;
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(b.x(), b.y()));
        };
        // Outil Tranche : une tranche utilisateur, et quatre tranches automatiques autour
        w.setTool(Tool::Slice);
        drag({50, 50}, {100, 120});
        QCOMPARE(d.slices.size(), size_t(1));
        QCOMPARE(d.slices[0].rect, (img::Rect{50, 50, 50, 70}));
        QCOMPARE(s->resolvedSlices().size(), size_t(5));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Tranche"));
        // Maj : un carré ; style Taille fixe : un clic suffit
        drag({120, 10}, {150, 30}, Qt::ShiftModifier);
        QCOMPARE(d.slices.back().rect, (img::Rect{120, 10, 30, 30}));
        w.tools().slice.style = {RectStyle::FixedSize, 1, 1, 20, 10};
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(10, 150));
        QCOMPARE(d.slices.back().rect, (img::Rect{10, 150, 20, 10}));
        w.tools().slice.style = {};
        QCOMPARE(d.slices.size(), size_t(3));
        // Sélection de tranche : un clic choisit, un glisser déplace, Suppr supprime
        w.setTool(Tool::SliceSelect);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(60, 60));
        QCOMPARE(s->selectedSlices(), std::vector<uint32_t>{1});
        drag({60, 60}, {70, 65});
        QCOMPARE(d.slices[0].rect, (img::Rect{60, 55, 50, 70}));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Déplacer la tranche"));
        // Poignée du coin bas droit : redimensionner
        drag({110, 125}, {130, 140});
        QCOMPARE(d.slices[0].rect, (img::Rect{60, 55, 70, 85}));
        // Flèches : 1 px
        QTest::keyClick(canvas, Qt::Key_Left);
        QCOMPARE(d.slices[0].rect.x, 59);
        // Maj + clic : deux tranches choisies, alignement des bords supérieurs
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(130, 20));
        QCOMPARE(s->selectedSlices().size(), size_t(2));
        QToolButton* alignTop = nullptr;
        for (QToolButton* b : w.findChildren<QToolButton*>(QStringLiteral("sliceAlign0")))
            if (b->isVisible()) alignTop = b;
        QVERIFY(alignTop && alignTop->isEnabled());
        alignTop->click();
        QCOMPARE(d.slices[0].rect.y, 10);
        // Tranche automatique : un clic la choisit ; Promouvoir en fait une tranche utilisateur
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(190, 190));
        QVERIFY(s->selectedAutoSlice());
        QPushButton* promote = nullptr;
        for (QPushButton* b : w.findChildren<QPushButton*>(QStringLiteral("slicePromote")))
            if (b->isVisible()) promote = b;
        QVERIFY(promote && promote->isEnabled());
        promote->click();
        QCOMPARE(d.slices.size(), size_t(4));
        QCOMPARE(s->selectedSlices().size(), size_t(1));
        // Diviser la tranche : deux rangées égales
        const uint32_t promoted = s->selectedSlices()[0];
        const img::Rect pr = s->slice(promoted)->rect;
        QVERIFY(s->divideSlice(promoted, {}, img::evenCuts(pr.h, 2)));
        QCOMPARE(d.slices.size(), size_t(5));
        // Options de tranche
        img::Slice o = *s->slice(1);
        o.name = "bouton";
        o.url = "https://exemple.fr";
        QVERIFY(s->setSliceOptions(1, o));
        QCOMPARE(s->slice(1)->name, std::string("bouton"));
        // Suppr
        s->selectSlices({1});
        QTest::keyClick(canvas, Qt::Key_Delete);
        QCOMPARE(d.slices.size(), size_t(4));
        // Verrouiller les tranches : plus de nouvelle tranche
        w.command(QStringLiteral("view.lockSlices"))->trigger();
        QVERIFY(s->slicesLocked());
        w.setTool(Tool::Slice);
        drag({5, 5}, {20, 20});
        QCOMPARE(d.slices.size(), size_t(4));
        w.command(QStringLiteral("view.lockSlices"))->trigger();
        // Calque › Nouvelle tranche d'après un calque : elle suit le contenu du calque
        s->addLayer();
        {
            std::vector<uint8_t> px(10 * 10 * 4, 255);
            d.activeLayer()->pixels.writeRect({30, 40, 10, 10}, px.data(), 40);
            s->commit(QStringLiteral("Peinture"));
        }
        QVERIFY(w.command(QStringLiteral("layer.newLayerBasedSlice"))->isEnabled());
        w.command(QStringLiteral("layer.newLayerBasedSlice"))->trigger();
        QCOMPARE(d.slices.back().origin, img::Slice::Origin::Layer);
        QCOMPARE(d.slices.back().rect, (img::Rect{30, 40, 10, 10}));
        d.moveLayerBy(d.active(), 5, 0);
        s->commit(QStringLiteral("Déplacement"));
        QCOMPARE(d.slices.back().rect.x, 35);
        // Effacer les tranches, et l'annulation les rend
        w.command(QStringLiteral("view.clearSlices"))->trigger();
        QVERIFY(d.slices.empty());
        s->undo();
        QCOMPARE(d.slices.size(), size_t(5));
        // Rectangle de sélection, style Proportions fixes 2 : 1 et Taille fixe
        w.setTool(Tool::RectMarquee);
        w.tools().selectionSettings().style = {RectStyle::FixedRatio, 2, 1, 64, 64};
        drag({10, 10}, {50, 15});
        QCOMPARE(d.selection().bounds(), (img::Rect{10, 10, 40, 20}));
        // Taille fixe choisie dans la barre d'options : 64 × 64 px par défaut
        QComboBox* style = nullptr;
        for (QComboBox* c : w.findChildren<QComboBox*>(QStringLiteral("marqueeStyle")))
            if (c->isVisible()) style = c;
        QVERIFY(style && style->isEnabled());
        style->setCurrentIndex(RectStyle::FixedSize);
        QCOMPARE(w.tools().selectionSettings().style.kind, int(RectStyle::FixedSize));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(100, 100));
        QCOMPARE(d.selection().bounds(), (img::Rect{100, 100, 64, 64}));
        w.tools().selectionSettings().style = {};
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            w.setTool(Tool::SliceSelect);
            s->selectSlices({d.slices[0].id});
            QApplication::processEvents();
            w.grab().save(dir + QStringLiteral("/tranches.png"));
        }
    }

    void objectSelectionTool()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        // Un disque bleu de rayon 30, centré en (100, 100), sur l'arrière-plan blanc
        {
            std::vector<uint8_t> px(200 * 200 * 4);
            for (int y = 0; y < 200; ++y)
                for (int x = 0; x < 200; ++x) {
                    const bool in = (x - 100) * (x - 100) + (y - 100) * (y - 100) < 900;
                    uint8_t* q = &px[static_cast<size_t>(y * 200 + x) * 4];
                    q[0] = in ? 20 : 255;
                    q[1] = in ? 40 : 255;
                    q[2] = in ? 200 : 255;
                    q[3] = 255;
                }
            d.layer(0).pixels.writeRect({0, 0, 200, 200}, px.data(), 800);
            s->pixelsChanged(s->docRect());
        }
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(a.x(), a.y()));
            for (int i = 1; i <= 6; ++i) {
                const QPointF p = a + (b - a) * i / 6;
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(b.x(), b.y()));
        };
        const auto covered = [&] {
            double a = 0;
            for (int y = 0; y < 200; ++y)
                for (int x = 0; x < 200; ++x) a += d.selection().at(x, y) / 255.0;
            return a;
        };
        const double disc = std::numbers::pi * 900;
        // W : Sélection d'objet (premier outil du groupe)
        QTest::keyClick(&w, Qt::Key_W);
        QCOMPARE(w.tools().tool, Tool::ObjectSelection);
        // Rectangle autour du disque : le disque seul
        drag({55, 55}, {145, 145});
        QVERIFY(d.hasSelection());
        QVERIFY2(std::abs(covered() - disc) < disc * 0.06, qPrintable(QString::number(covered())));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Sélection d'objet"));
        // Alt sans « Soustraction d'objet » : la forme tracée est retirée
        w.tools().object.subtract = false;
        drag({100, 40}, {170, 170}, Qt::AltModifier);
        QVERIFY(d.selection().at(80, 100) == 255 && d.selection().at(120, 100) == 0);
        s->deselect();
        // Clic : l'objet sous le pointeur
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(100, 100));
        QVERIFY(std::abs(covered() - disc) < disc * 0.06);
        // Mode Lasso
        s->deselect();
        w.tools().object.lasso = true;
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(60, 60));
        for (const QPointF q : {QPointF(140, 60), QPointF(140, 140), QPointF(60, 140), QPointF(60, 62)}) {
            QMouseEvent move(QEvent::MouseMove, QPointF(at(q.x(), q.y())), canvas->mapToGlobal(QPointF(at(q.x(), q.y()))), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(canvas, &move);
        }
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(60, 62));
        QVERIFY2(std::abs(covered() - disc) < disc * 0.06, qPrintable(QString::number(covered())));
        // Un clic sur le fond : rien
        s->deselect();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(10, 10));
        QVERIFY(!d.hasSelection());
        // Sélection › Sujet, et le bouton « Sélectionner le sujet » de la barre d'options
        w.command(QStringLiteral("select.subject"))->trigger();
        QVERIFY2(std::abs(covered() - disc) < disc * 0.1, qPrintable(QString::number(covered())));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Sujet"));
        s->deselect();
        QPushButton* subject = nullptr;
        for (QPushButton* b : w.findChildren<QPushButton*>(QStringLiteral("selectSubject")))
            if (b->isVisible()) subject = b;
        QVERIFY(subject && subject->isEnabled());
        subject->click();
        QVERIFY(d.hasSelection());
    }

    void maskAllObjects()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        // Un disque bleu de rayon 30 sur l'arrière-plan blanc
        {
            std::vector<uint8_t> px(200 * 200 * 4);
            for (int y = 0; y < 200; ++y)
                for (int x = 0; x < 200; ++x) {
                    const bool in = (x - 100) * (x - 100) + (y - 100) * (y - 100) < 900;
                    uint8_t* q = &px[static_cast<size_t>(y * 200 + x) * 4];
                    q[0] = in ? 20 : 255;
                    q[1] = in ? 40 : 255;
                    q[2] = in ? 200 : 255;
                    q[3] = 255;
                }
            d.layer(0).pixels.writeRect({0, 0, 200, 200}, px.data(), 800);
            s->notifyPixels(QRect(0, 0, 200, 200));
            s->commit(QStringLiteral("Remplir"));
        }
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        QCoreApplication::processEvents();
        // Masquer tous les objets : l'arrière-plan devient un calque, masqué hors du disque ; la sélection ne change pas
        QVERIFY(cmd("layer.maskAllObjects")->isEnabled());
        cmd("layer.maskAllObjects")->trigger();
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Masquer tous les objets"));
        const img::Layer& l = *d.activeLayer();
        QVERIFY(!l.background && l.mask && s->editingMask() && !d.hasSelection());
        QCOMPARE(l.mask->value(100, 100), uint8_t(255));
        QCOMPARE(l.mask->value(10, 10), uint8_t(0));
        int shown = 0;
        for (int y = 0; y < 200; ++y)
            for (int x = 0; x < 200; ++x) shown += l.mask->value(x, y) > 127;
        QVERIFY2(std::abs(shown - 2827) < 2827 / 10, qPrintable(QString::number(shown)));
        s->undo();
        QVERIFY(d.activeLayer()->background && !d.activeLayer()->mask);
        // Tout verrouillé : grisé
        s->editLayers([](img::Document& doc) { return doc.addLayer("Vide") >= 0; }, QStringLiteral("Nouveau calque"));
        s->setSelectedLock(img::LockAll, true);
        QCoreApplication::processEvents();
        QVERIFY(!cmd("layer.maskAllObjects")->isEnabled());

        // Options de contenu de calque… : seulement sur un calque de réglage ou de remplissage, sa boîte
        QVERIFY(!cmd("layer.layerContentOptions")->isEnabled());
        img::Adjustment adj;
        adj.kind = img::Adjustment::Kind::BrightnessContrast;
        s->newAdjustmentLayer(adj, QStringLiteral("Luminosité/Contraste 1"), QStringLiteral("Luminosité/Contraste"));
        QCoreApplication::processEvents();
        QVERIFY(cmd("layer.layerContentOptions")->isEnabled());
        // Calque de réglage : ses réglages dans le panneau Propriétés, rouvert au premier plan (Photoshop)
        ads::CDockWidget* properties = nullptr;
        for (auto* dock : w.findChildren<ads::CDockWidget*>())
            if (dock->objectName() == QLatin1String("properties")) properties = dock;
        QVERIFY(properties);
        properties->toggleView(false);
        QVERIFY(properties->isClosed());
        cmd("layer.layerContentOptions")->trigger();
        QVERIFY(!properties->isClosed());
        // Calque de remplissage : sa boîte
        {
            img::FillContent f;
            f.kind = img::FillContent::Kind::Solid;
            s->newFillLayer(f, QStringLiteral("Couleur 1"), QStringLiteral("Couleur"));
        }
        bool opened = false;
        QTimer::singleShot(0, &w, [&opened] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                opened = true;
                dlg->reject();
            }
        });
        cmd("layer.layerContentOptions")->trigger();
        QVERIFY(opened);
    }

    void windowsUpdates()
    {
        // Mise à jour de la version Windows (logique commune, testée partout) : versions, lecture de la release,
        // remplacement des fichiers avec retour en arrière
        QVERIFY(updater::isNewer(QStringLiteral("v0.5.10"), QStringLiteral("0.5.9")));
        QVERIFY(!updater::isNewer(QStringLiteral("v0.5.9"), QStringLiteral("0.5.9")));
        QVERIFY(!updater::isNewer(QStringLiteral("0.4"), QStringLiteral("0.5.9")));
        QVERIFY(!updater::isNewer(QStringLiteral("nightly"), QStringLiteral("0.5.9")));
        QString error;
        const auto r = updater::parseRelease(QByteArray(
            "{\"tag_name\":\"v1.2.3\",\"html_url\":\"https://example.org/r\",\"body\":\"notes\",\"assets\":["
            "{\"name\":\"Imagine-1.2.3-linux-x86_64.AppImage\",\"browser_download_url\":\"https://example.org/a\",\"size\":1,\"digest\":\"sha256:00\"},"
            "{\"name\":\"Imagine-1.2.3-windows-x64.zip\",\"browser_download_url\":\"https://example.org/w\",\"size\":42,\"digest\":\"sha256:ABCD\"},"
            "{\"name\":\"Imagine-1.2.3-windows-x64-setup.exe\",\"browser_download_url\":\"https://example.org/s\",\"size\":7},"
            "{\"name\":\"beauty-retouch.wasm\",\"browser_download_url\":\"https://example.org/p\",\"size\":3}]}"),
                                             &error);
        QVERIFY(r);
        QCOMPARE(r->version, QStringLiteral("1.2.3"));
        QCOMPARE(r->zip.url, QStringLiteral("https://example.org/w"));
        QCOMPARE(r->zip.size, 42);
        QCOMPARE(r->zip.sha256, QStringLiteral("abcd"));
        QCOMPARE(r->setup.url, QStringLiteral("https://example.org/s"));
        QVERIFY(r->setup.sha256.isEmpty());
        QCOMPARE(r->pageUrl, QStringLiteral("https://example.org/r"));
        QCOMPARE(r->notes, QStringLiteral("notes"));
        QVERIFY(!updater::installedBySetup());
        QVERIFY(!updater::parseRelease("{}", &error) && !error.isEmpty());
        // Sans empreinte SHA-256, le téléchargement est refusé avant tout accès au réseau
        QVERIFY(!updater::download(*r, r->setup, nullptr, &error) && error.contains(QStringLiteral("empreinte")));

        QTemporaryDir from, to;
        QVERIFY(from.isValid() && to.isValid());
        const auto write = [](const QString& path, const QByteArray& data) {
            QDir().mkpath(QFileInfo(path).absolutePath());
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
        };
        const auto read = [](const QString& path) {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<absent>");
        };
        const QDir src(from.path()), dst(to.path());
        QVERIFY(write(src.filePath("imagine.exe"), "new") && write(src.filePath("tls/p.dll"), "new p") &&
                write(dst.filePath("imagine.exe"), "old") && write(dst.filePath("keep.txt"), "keep"));
        QVERIFY(updater::replaceInstallation(from.path(), to.path(), &error));
        QCOMPARE(read(dst.filePath("imagine.exe")), QByteArray("new"));
        QCOMPARE(read(dst.filePath("tls/p.dll")), QByteArray("new p"));
        QCOMPARE(read(dst.filePath("keep.txt")), QByteArray("keep"));
        QCOMPARE(read(dst.filePath(QStringLiteral("imagine.exe") + updater::OldSuffix)), QByteArray("old"));
        updater::removeReplacedFiles(to.path());
        QVERIFY(!QFileInfo::exists(dst.filePath(QStringLiteral("imagine.exe") + updater::OldSuffix)));
        // Échec en cours de route (un fichier occupe la place d'un dossier) : tout est remis comme avant
        QVERIFY(write(src.filePath("imagine.exe"), "newer") && write(src.filePath("keep.txt/inside"), "x"));
        QVERIFY(!updater::replaceInstallation(from.path(), to.path(), &error) && !error.isEmpty());
        QCOMPARE(read(dst.filePath("imagine.exe")), QByteArray("new"));
        QCOMPARE(read(dst.filePath("keep.txt")), QByteArray("keep"));
        QVERIFY(!QFileInfo::exists(dst.filePath(QStringLiteral("imagine.exe") + updater::OldSuffix)));
    }

    void tooltipColors()
    {
        // Bulles d'aide : texte clair sur fond sombre, même quand le thème du bureau (GTK) impose les siennes
        const QString sheet = qApp->styleSheet();
        const QPalette palette = qApp->palette(), tipPalette = QToolTip::palette();
        const auto restore = qScopeGuard([&] {
            qApp->setStyleSheet(sheet);
            qApp->setPalette(palette);
            QToolTip::setPalette(tipPalette);
        });
        theme::apply(*qApp);
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QToolTip::showText(w.mapToGlobal(QPoint(100, 100)), QStringLiteral("Essai de bulle"), &w);
        QWidget* tip = nullptr;
        QTRY_VERIFY((tip = QApplication::topLevelAt(w.mapToGlobal(QPoint(100, 100)) + QPoint(10, 10)), true));
        for (QWidget* t : QApplication::topLevelWidgets())
            if (t->inherits("QTipLabel") && t->isVisible()) tip = t;
        QVERIFY(tip && tip->inherits("QTipLabel"));
        const QImage im = tip->grab().toImage();
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) im.save(shots + QStringLiteral("/bulle.png"));
        // Le fond est sombre ; le pixel le plus clair (le texte) est clair
        QVERIFY(qGray(im.pixel(im.width() / 2, im.height() - 3)) < 80);
        int light = 0;
        for (int y = 0; y < im.height(); ++y)
            for (int x = 0; x < im.width(); ++x) light = std::max(light, qGray(im.pixel(x, y)));
        QVERIFY(light > 170);
        QToolTip::hideText();
    }

    void typeTaskBar()
    {
        QSettings().remove(QStringLiteral("taskBar"));
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto click = [&](double x, double y) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(x, y));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(x, y));
        };
        QAction* toggle = w.command(QStringLiteral("window.panel.contextualTaskBar"));
        QVERIFY(toggle && toggle->isEnabled() && toggle->isCheckable() && toggle->isChecked());
        w.setTool(Tool::Type);
        w.tools().text.size = 40;
        QVERIFY(!w.typeTaskBar() || !w.typeTaskBar()->isVisible()); // pas de saisie : pas de barre
        // Saisie : la barre flotte sous le texte, centrée, dans la vue
        click(60, 80);
        QTest::keyClicks(canvas, QStringLiteral("Lorem"));
        TypeTaskBar* bar = w.typeTaskBar();
        QVERIFY(bar && bar->isVisible() && bar->parentWidget() == canvas);
        const QRectF text = canvas->textEditRect();
        QVERIFY(!text.isEmpty());
        QVERIFY(bar->geometry().top() >= text.bottom() + 8);
        QVERIFY(std::abs(bar->geometry().center().x() - text.center().x()) <= 2);
        QVERIFY(canvas->rect().contains(bar->geometry()));
        // Les réglages : corps, alignement (au texte saisi et à la barre d'options)
        auto* size = bar->findChild<QDoubleSpinBox*>(QStringLiteral("typeTaskBarSize"));
        QVERIFY(size && size->value() == 40 && size->suffix() == QStringLiteral(" pt"));
        size->setValue(60);
        QCOMPARE(w.tools().text.size, 60.f);
        QCOMPARE(s->doc().activeLayer()->text->size, 60.f);
        bool sized = false;
        for (QComboBox* c : w.findChildren<QComboBox*>(QStringLiteral("textSize"))) sized = sized || c->currentText() == QStringLiteral("60 pt");
        QVERIFY(sized);
        bar->findChild<QToolButton*>(QStringLiteral("typeTaskBarAlign1"))->click();
        QCOMPARE(s->doc().activeLayer()->text->align, img::TextContent::Align::Center);
        QVERIFY(bar->findChild<QToolButton*>(QStringLiteral("typeTaskBarAlign1"))->isChecked());
        auto* family = bar->findChild<QFontComboBox*>(QStringLiteral("typeTaskBarFamily"));
        QVERIFY(family);
        for (const QString& f : QFontDatabase::families())
            if (f != family->currentFont().family() && !QFontDatabase::isPrivateFamily(f)) {
                family->setCurrentFont(QFont(f));
                QCOMPARE(QString::fromStdString(s->doc().activeLayer()->text->family), family->currentFont().family());
                break;
            }
        // La barre suit le texte qui s'allonge
        bar->findChild<QToolButton*>(QStringLiteral("typeTaskBarAlign0"))->click(); // à gauche : le texte s'allonge vers la droite
        const int before = bar->geometry().center().x();
        QTest::keyClicks(canvas, QStringLiteral(" ipsum dolor"));
        QTRY_VERIFY(bar->geometry().center().x() > before);
        QVERIFY(std::abs(bar->geometry().center().x() - canvas->textEditRect().center().x()) <= 2);
        // Menu ⋯ : Masquer la barre décoche Fenêtre › Barre des tâches contextuelle ; la recocher la remontre
        auto* menu = bar->findChild<QMenu*>(QStringLiteral("typeTaskBarMenu"));
        QVERIFY(menu && menu->actions().size() == 3);
        QCOMPARE(menu->actions()[0]->text(), QStringLiteral("Masquer la barre"));
        menu->actions()[0]->trigger();
        QVERIFY(!toggle->isChecked() && !bar->isVisible());
        toggle->setChecked(true);
        QVERIFY(bar->isVisible());
        // Déplacée par la poignée : gardée pendant la saisie, replacée pour un autre texte
        bar->dragTo(QPoint(20, 20));
        QTest::keyClicks(canvas, QStringLiteral(" sit"));
        QCOMPARE(bar->pos(), QPoint(20, 20));
        canvas->commitText();
        QVERIFY(!bar->isVisible());
        click(60, 170);
        QVERIFY(canvas->isEditingText() && bar->isVisible());
        QVERIFY(!bar->moved() && bar->pos() != QPoint(20, 20));
        // En bas de la vue : la barre passe au-dessus du texte
        QVERIFY(bar->geometry().bottom() <= canvas->textEditRect().top() || bar->geometry().top() >= canvas->textEditRect().bottom());
        // Épinglée : la position reste d'un texte à l'autre
        menu->actions()[2]->trigger();
        QVERIFY(bar->pinned());
        bar->dragTo(QPoint(30, 25));
        canvas->cancelText();
        click(200, 60);
        QVERIFY(canvas->isEditingText() && bar->isVisible() && bar->pos() == QPoint(30, 25));
        // Réinitialiser la position : de nouveau sous le texte, plus épinglée
        menu->actions()[1]->trigger();
        QVERIFY(!bar->pinned() && !bar->moved());
        QTRY_VERIFY(bar->pos() != QPoint(30, 25));
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
            QTest::keyClicks(canvas, QStringLiteral("Lorem ipsum"));
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/barre-texte.png"));
        }
        // Créer un texte déformé ouvre sa boîte
        bool warpOpened = false;
        QTimer::singleShot(0, [&] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                warpOpened = true;
                dlg->reject();
            }
        });
        bar->findChild<QToolButton*>(QStringLiteral("typeTaskBarWarp"))->click();
        QVERIFY(warpOpened);
        // Un autre outil : plus de barre
        if (canvas->isEditingText()) canvas->cancelText();
        w.setTool(Tool::Brush);
        QVERIFY(!bar->isVisible());
        QSettings().remove(QStringLiteral("taskBar"));
        s->markSaved({});
    }

    void typeTools()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto click = [&](double x, double y) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(x, y));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(x, y));
        };
        const auto label = [&] { return s->history().label(s->history().index()); };
        // Bouton ✓ de la page affichée (chaque outil Texte a sa page)
        const auto commitButton = [&]() -> QToolButton* {
            for (QToolButton* b : w.findChildren<QToolButton*>(QStringLiteral("textCommit")))
                if (b->parentWidget()->isVisible()) return b;
            return nullptr;
        };
        // T : Texte horizontal ; Maj + T : vertical, puis les masques de texte
        QTest::keyClick(&w, Qt::Key_T);
        QCOMPARE(w.tools().tool, Tool::Type);
        QTest::keyClick(&w, Qt::Key_T, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::VerticalType);
        w.tools().foreground = Qt::red;
        w.setTool(Tool::Type); // la couleur du texte suit celle de premier plan
        w.tools().text.size = 40;
        // Un clic pose un texte de point : un calque de texte, la saisie commence
        const int layers = d.layerCount();
        click(40, 100);
        QVERIFY(canvas->isEditingText());
        QCOMPARE(d.layerCount(), layers + 1);
        QVERIFY(commitButton() && commitButton()->isVisible());
        QTest::keyClicks(canvas, QStringLiteral("Bonjour"));
        QCOMPARE(canvas->editedText(), QStringLiteral("Bonjour"));
        // Texte › Coller le texte Lorem Ipsum : au curseur, pendant la saisie seulement ; Annuler le retire
        QVERIFY(w.command(QStringLiteral("type.pasteLoremIpsum"))->isEnabled());
        QTest::keyClick(canvas, Qt::Key_Space);
        w.command(QStringLiteral("type.pasteLoremIpsum"))->trigger();
        QVERIFY(canvas->isEditingText());
        QVERIFY(canvas->editedText().startsWith(QStringLiteral("Bonjour Lorem ipsum dolor sit amet")));
        QVERIFY(canvas->editedText().endsWith(QStringLiteral("dum verba suo ordine manent.")));
        for (int k = 0; k < 1000 && canvas->editedText() != QStringLiteral("Bonjour"); ++k) QTest::keyClick(canvas, Qt::Key_Backspace);
        QCOMPARE(canvas->editedText(), QStringLiteral("Bonjour"));
        // Touche morte : la méthode de saisie envoie « é »
        QInputMethodEvent ime(QString(), {});
        ime.setCommitString(QStringLiteral("é"));
        QApplication::sendEvent(canvas, &ime);
        QTest::keyClick(canvas, Qt::Key_Backspace);
        QCOMPARE(canvas->editedText(), QStringLiteral("Bonjour"));
        const img::Layer* text = d.activeLayer();
        QVERIFY(text->text && text->text->text == "Bonjour" && text->hasPixels());
        QCOMPARE(QString::fromStdString(text->name), QStringLiteral("Bonjour"));
        // Les pixels sont rouges, au-dessus de la ligne de base
        const img::Rect ink = img::contentBounds(*text);
        QVERIFY(ink.x >= 38 && ink.y + ink.h <= 112 && ink.y < 90 && ink.w > 60);
        // Ctrl + Entrée valide : « Calque de texte »
        QTest::keyClick(canvas, Qt::Key_Return, Qt::ControlModifier);
        QVERIFY(!canvas->isEditingText());
        QCOMPARE(label(), QStringLiteral("Calque de texte"));
        QVERIFY(commitButton() && !commitButton()->isVisible());
        // Un clic sur le texte le reprend ; Échap annule la modification
        click(60, 90);
        QVERIFY(canvas->isEditingText());
        QTest::keyClick(canvas, Qt::Key_End);
        QTest::keyClicks(canvas, QStringLiteral(" !"));
        QCOMPARE(d.activeLayer()->text->text, std::string("Bonjour !"));
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isEditingText());
        QCOMPARE(d.activeLayer()->text->text, std::string("Bonjour"));
        // Reprise, Ctrl + A puis frappe : remplace tout ; Entrée : nouvelle ligne ; le bouton ✓ valide
        click(60, 90);
        QTest::keyClick(canvas, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClicks(canvas, QStringLiteral("Un"));
        QTest::keyClick(canvas, Qt::Key_Return);
        QTest::keyClicks(canvas, QStringLiteral("Deux"));
        commitButton()->click();
        QCOMPARE(d.activeLayer()->text->text, std::string("Un\nDeux"));
        QCOMPARE(label(), QStringLiteral("Modifier le calque de texte"));
        QCOMPARE(QString::fromStdString(d.activeLayer()->name), QStringLiteral("Un"));
        QVERIFY(img::contentBounds(*d.activeLayer()).h > 50); // deux lignes
        // Taille dans la barre d'options : appliquée au calque de texte actif
        QComboBox* size = nullptr;
        for (QComboBox* c : w.findChildren<QComboBox*>(QStringLiteral("textSize")))
            if (c->isVisible()) size = c;
        QVERIFY(size);
        size->setEditText(QStringLiteral("20 pt"));
        emit size->lineEdit()->editingFinished();
        QCOMPARE(d.activeLayer()->text->size, 20.f);
        // Menu Texte : lissage, texte de paragraphe et retour, tracé de travail
        w.command(QStringLiteral("type.antiAlias.none"))->trigger();
        QVERIFY(d.activeLayer()->text->antialias == img::TextContent::AntiAlias::None);
        QVERIFY(w.command(QStringLiteral("type.antiAlias.none"))->isChecked());
        w.command(QStringLiteral("type.convertToParagraphText"))->trigger();
        QVERIFY(d.activeLayer()->text->box);
        w.command(QStringLiteral("type.convertToPointText"))->trigger();
        QVERIFY(!d.activeLayer()->text->box);
        QCOMPARE(d.activeLayer()->text->text, std::string("Un\nDeux"));
        w.command(QStringLiteral("type.createWorkPath"))->trigger();
        QVERIFY(s->pathAt(s->activePath()) && s->pathAt(s->activePath())->subpaths.size() >= 6);
        // La taille de l'image redessine le texte, qui reste modifiable
        const int h1 = img::contentBounds(*d.activeLayer()).h;
        s->resizeImage(600, 400, img::Resample::Bilinear);
        QVERIFY(d.activeLayer()->text && std::abs(d.activeLayer()->text->m[0] - 2) < 1e-9);
        const int h2 = img::contentBounds(*d.activeLayer()).h;
        QVERIFY2(h2 > h1 * 1.8 && h2 < h1 * 2.2, qPrintable(QStringLiteral("%1 %2").arg(h1).arg(h2)));
        s->undo();
        // Un glisser pose un cadre de texte : les lignes reviennent à la ligne dans le cadre
        click(5, 5); // un clic ailleurs : pas de texte, pas de calque
        QVERIFY(canvas->isEditingText());
        QTest::keyClick(canvas, Qt::Key_Escape);
        const int count = d.layerCount();
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(10, 120));
        for (int i = 1; i <= 4; ++i) {
            const QPoint p = at(10 + 25 * i, 120 + 15 * i);
            QMouseEvent move(QEvent::MouseMove, QPointF(p), canvas->mapToGlobal(QPointF(p)), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(canvas, &move);
        }
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(110, 180));
        QVERIFY(canvas->isEditingText());
        QTest::keyClicks(canvas, QStringLiteral("un deux trois quatre"));
        QTest::keyClick(canvas, Qt::Key_Left, Qt::ShiftModifier);
        QTest::keyClick(canvas, Qt::Key_Left, Qt::ShiftModifier);
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/texte.png"));
        }
        QTest::keyClick(canvas, Qt::Key_Return, Qt::ControlModifier);
        QCOMPARE(d.layerCount(), count + 1);
        QVERIFY(d.activeLayer()->text->box && std::abs(d.activeLayer()->text->boxW - 100) < 1);
        const img::Rect para = img::contentBounds(*d.activeLayer());
        QVERIFY(para.x >= 8 && para.x + para.w <= 115 && para.h > 30); // plusieurs lignes dans le cadre
        // Convertir en forme : un calque de forme de la couleur du texte
        w.command(QStringLiteral("type.convertToShape"))->trigger();
        QVERIFY(d.activeLayer()->shape && !d.activeLayer()->text);
        s->undo();
        QVERIFY(d.activeLayer()->text);
        // Pixelliser : le texte n'est plus modifiable
        w.command(QStringLiteral("layer.rasterize.type"))->trigger();
        QVERIFY(!d.activeLayer()->text && d.activeLayer()->hasPixels());
        // Masque de texte : la sélection prend la forme du texte, sans calque
        w.setTool(Tool::HorizontalTypeMask);
        const int count2 = d.layerCount();
        click(150, 60);
        QVERIFY(canvas->isEditingText());
        QTest::keyClicks(canvas, QStringLiteral("I"));
        QTest::keyClick(canvas, Qt::Key_Return, Qt::ControlModifier);
        QCOMPARE(d.layerCount(), count2);
        QVERIFY(d.hasSelection());
        QCOMPARE(label(), QStringLiteral("Masque de texte"));
        // Enregistrement : le texte se relit
        w.setTool(Tool::Type);
        click(200, 150);
        QTest::keyClicks(canvas, QStringLiteral("Fichier"));
        QTest::keyClick(canvas, Qt::Key_Enter); // Entrée du pavé numérique : valider
        QVERIFY(!canvas->isEditingText());
        const std::vector<uint8_t> bytes = img::encodeDocument(d);
        img::Document e(1, 1);
        std::string error;
        QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), e, error));
        QVERIFY(e.layer(e.layerCount() - 1).text && e.layer(e.layerCount() - 1).text->text == "Fichier");
    }

    // Contour des calques de forme : couleur, épaisseur et type dans la barre d'options ; la forme suivante le prend,
    // et le calque de forme actif suit les changements
    void shapeStroke()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        w.setTool(Tool::Rectangle);
        w.tools().foreground = Qt::red;
        auto* bar = w.findChild<OptionsBar*>();
        QWidget* page = bar->findChild<QStackedWidget*>()->currentWidget();
        auto* strokeButton = page->findChild<QToolButton*>(QStringLiteral("shapeStroke"));
        auto* width = page->findChild<QDoubleSpinBox*>(QStringLiteral("shapeStrokeWidth"));
        auto* type = page->findChild<QToolButton*>(QStringLiteral("shapeStrokeType"));
        QVERIFY(strokeButton && strokeButton->isEnabled() && width && width->isEnabled() && type && type->isEnabled());
        // Pas de contour par défaut, comme Photoshop
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(20, 20));
        QTest::mouseMove(canvas, at(50, 40));
        QTest::mouseMove(canvas, at(80, 60));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(80, 60));
        QVERIFY(d.activeLayer()->shape && !d.activeLayer()->stroke);
        // Contour bleu de 4 px : le calque actif le prend (un état d'historique)
        w.tools().shape.stroke = QColor(0, 0, 255);
        width->setValue(4);
        QVERIFY(d.activeLayer()->stroke);
        QCOMPARE(d.activeLayer()->stroke->width, 4.0f);
        QCOMPARE(d.activeLayer()->stroke->align, img::StrokeAlign::Inside);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Modifier le calque de forme"));
        uint8_t px[4];
        d.composite({21, 40, 1, 1}, px, 4); // à l'intérieur du bord gauche
        QVERIFY(px[2] == 255 && px[0] == 0);
        d.composite({50, 40, 1, 1}, px, 4); // le fond rouge
        QVERIFY(px[0] == 255 && px[2] == 0);
        d.composite({18, 40, 1, 1}, px, 4); // dehors : le blanc
        QVERIFY(px[0] == 255 && px[1] == 255);
        // Options de contour : Extérieur
        type->menu()->popup(type->mapToGlobal(QPoint(0, type->height())));
        QComboBox* align = nullptr;
        QTRY_VERIFY((align = type->menu()->findChild<QComboBox*>(QStringLiteral("strokeAlign"))) && align->isVisible());
        align->setCurrentIndex(2);
        type->menu()->close();
        QCOMPARE(d.activeLayer()->stroke->align, img::StrokeAlign::Outside);
        d.composite({18, 40, 1, 1}, px, 4);
        QVERIFY(px[2] == 255 && px[0] == 0);
        // « Aucune couleur » : plus de contour
        QAction* none = strokeButton->menu()->actions().at(0);
        QCOMPARE(none->text(), QStringLiteral("Aucune couleur"));
        none->trigger();
        QVERIFY(!d.activeLayer()->stroke);
        // La forme suivante prend le contour réglé
        w.tools().shape.stroke = QColor(0, 255, 0);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(120, 120));
        QTest::mouseMove(canvas, at(140, 140));
        QTest::mouseMove(canvas, at(160, 160));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(160, 160));
        QVERIFY(d.activeLayer()->stroke && d.activeLayer()->stroke->color[1] == 1.0f);
        // Choisir le premier rectangle (sans contour) : la barre le montre ; puis revenir au second
        s->setActiveLayer(d.layerCount() - 2);
        QVERIFY(!w.tools().shape.stroke.isValid());
        s->setActiveLayer(d.layerCount() - 1);
        QCOMPARE(w.tools().shape.stroke, QColor(0, 255, 0));
        QCOMPARE(w.tools().shape.strokeWidth, 4.0);
        // L et H : la taille du rectangle (40 × 40) ; avec le lien, L à 80 donne 80 × 80 depuis le coin haut gauche
        auto* wField = page->findChild<QDoubleSpinBox*>(QStringLiteral("shapeWidth"));
        auto* hField = page->findChild<QDoubleSpinBox*>(QStringLiteral("shapeHeight"));
        QVERIFY(wField->isEnabled() && hField->isEnabled());
        QCOMPARE(wField->value(), 40.0);
        QCOMPARE(hField->value(), 40.0);
        page->findChild<QToolButton*>(QStringLiteral("shapeKeepRatio"))->setChecked(true);
        wField->setValue(80);
        auto cb = d.activeLayer()->vmask->path.controlBounds();
        QVERIFY(cb && std::abs((*cb)[0] - 120) < 0.01 && std::abs((*cb)[2] - 200) < 0.01 && std::abs((*cb)[3] - 200) < 0.01);
        QCOMPARE(hField->value(), 80.0);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Modifier le calque de forme"));
        s->undo();
        // L'aperçu d'une transformation montre le contour vert
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(canvas->isTransforming());
        const QImage preview = s->floatingImage();
        bool green = false;
        for (int y = 0; y < preview.height() && !green; ++y)
            for (int x = 0; x < preview.width() && !green; ++x) green = preview.pixelColor(x, y) == QColor(0, 255, 0);
        QVERIFY(green);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isTransforming());
        if (qEnvironmentVariableIsSet("IMAGINE_CAPTURES")) {
            type->menu()->popup(type->mapToGlobal(QPoint(0, type->height())));
            QTest::qWait(50);
            type->menu()->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/options-contour.png"));
            type->menu()->close();
            bar->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/barre-forme.png"));
        }
    }

    void shapeTools()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}, bool atPress = true) {
            QTest::mousePress(canvas, Qt::LeftButton, atPress ? mods : Qt::KeyboardModifiers(), at(a.x(), a.y()));
            for (int i = 1; i <= 6; ++i) {
                const QPointF p = a + (b - a) * i / 6;
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton,
                                 mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(b.x(), b.y()));
        };
        // U donne le Rectangle ; Maj + U passe par l'Ellipse, le Triangle, le Polygone, le Trait
        QTest::keyClick(&w, Qt::Key_U);
        QCOMPARE(w.tools().tool, Tool::Rectangle);
        QTest::keyClick(&w, Qt::Key_U, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::EllipseShape);
        // Mode Forme : un calque de forme rouge « Rectangle 1 », de 20,20 à 80,60
        w.setTool(Tool::Rectangle);
        w.tools().foreground = Qt::red;
        const int before = d.layerCount();
        drag({20, 20}, {80, 60});
        QCOMPARE(d.layerCount(), before + 1);
        const img::Layer& shape = *d.activeLayer();
        QVERIFY(shape.shape && shape.fill && shape.vmask);
        QCOMPARE(QString::fromStdString(shape.name), QStringLiteral("Rectangle 1"));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Nouveau calque de forme"));
        uint8_t px[4];
        d.composite({50, 40, 1, 1}, px, 4);
        QVERIFY(px[0] == 255 && px[1] == 0 && px[3] == 255);
        d.composite({10, 10, 1, 1}, px, 4);
        QVERIFY(px[0] == 255 && px[1] == 255); // fond blanc
        // La forme est le tracé choisi, en dernière ligne du panneau Tracés
        QCOMPARE(s->activePath(), Session::kLayerPath);
        auto* paths = qobject_cast<PathsPanel*>(w.panel(QStringLiteral("paths")));
        QCOMPARE(paths->list()->count(), 1);
        QCOMPARE(paths->list()->item(0)->text(), QStringLiteral("Rectangle 1 Tracé de forme"));
        // Le Fond de la barre d'options change le calque de forme actif
        s->setShapeColor(d.active(), {0, 0, 255, 255});
        d.composite({50, 40, 1, 1}, px, 4);
        QVERIFY(px[2] == 255 && px[0] == 0);
        // Sélection directe : un coin tiré change la forme
        w.setTool(Tool::DirectSelection);
        drag({80, 60}, {100, 90});
        d.composite({95, 85, 1, 1}, px, 4);
        QVERIFY(px[2] > 200 && px[0] < 50);
        // Un deuxième rectangle : un nouveau calque « Rectangle 2 »
        w.setTool(Tool::Rectangle);
        drag({120, 120}, {150, 150});
        QCOMPARE(QString::fromStdString(d.activeLayer()->name), QStringLiteral("Rectangle 2"));
        // Opération Combiner : la forme s'ajoute au calque de forme actif
        w.tools().shape.newLayer = false;
        w.tools().pathOp = img::PathOp::Combine;
        drag({160, 20}, {190, 50});
        QCOMPARE(QString::fromStdString(d.activeLayer()->name), QStringLiteral("Rectangle 2"));
        QCOMPARE(d.activeLayer()->vmask->path.subpaths.size(), size_t(2));
        w.tools().shape.newLayer = true;
        // Comme Photoshop : Maj, Alt, Maj + Alt tenus au début du glisser ajoutent la forme au calque de forme choisi
        // (Combiner, Soustraire, Intersection), en un état d'historique
        {
            const int layers = d.layerCount();
            const size_t parts = d.activeLayer()->vmask->path.subpaths.size();
            const int states = s->history().count();
            drag({160, 60}, {180, 80}, Qt::ShiftModifier);
            QCOMPARE(d.layerCount(), layers);
            QCOMPARE(d.activeLayer()->vmask->path.subpaths.size(), parts + 1);
            QCOMPARE(d.activeLayer()->vmask->path.subpaths.back().op, img::PathOp::Combine);
            QCOMPARE(s->history().count(), states + 1);
            drag({125, 125}, {135, 135}, Qt::AltModifier);
            QCOMPARE(d.activeLayer()->vmask->path.subpaths.back().op, img::PathOp::Subtract);
            d.composite({130, 130, 1, 1}, px, 4); // le trou laissé dans Rectangle 2
            QVERIFY(px[0] == 255 && px[1] == 255 && px[2] == 255);
            drag({140, 140}, {170, 170}, Qt::ShiftModifier | Qt::AltModifier);
            QCOMPARE(d.activeLayer()->vmask->path.subpaths.back().op, img::PathOp::Intersect);
            QCOMPARE(d.layerCount(), layers);
            for (int k = 0; k < 3; ++k) s->undo();
            QCOMPARE(d.activeLayer()->vmask->path.subpaths.size(), parts);
        }
        // Maj après le début du glisser : un carré, sur un nouveau calque ; Alt : depuis le centre
        w.setTool(Tool::EllipseShape);
        drag({100, 100}, {130, 110}, Qt::ShiftModifier, false);
        const auto cb = d.activeLayer()->vmask->path.controlBounds();
        QVERIFY(cb && std::abs(((*cb)[2] - (*cb)[0]) - ((*cb)[3] - (*cb)[1])) < 0.5 && std::abs((*cb)[2] - (*cb)[0] - 30) < 0.5);
        QCOMPARE(QString::fromStdString(d.activeLayer()->name), QStringLiteral("Ellipse 1"));
        drag({100, 100}, {110, 110}, Qt::AltModifier, false);
        const auto cc = d.activeLayer()->vmask->path.controlBounds();
        QVERIFY(cc && std::abs((*cc)[0] - 90) < 0.5 && std::abs((*cc)[2] - 110) < 0.5);
        // Étoile : cinq branches, dix sommets, « Etoile 1 »
        w.setTool(Tool::Star);
        drag({100, 20}, {160, 80});
        QCOMPARE(QString::fromStdString(d.activeLayer()->name), QStringLiteral("Etoile 1"));
        QCOMPARE(d.activeLayer()->vmask->path.subpaths[0].knots.size(), size_t(10));
        // Forme personnalisée : la forme choisie dans le panneau Formes, posée dans le cadre du glisser
        {
            auto* picker = qobject_cast<ShapePicker*>(w.panel(QStringLiteral("shapes")));
            QVERIFY(picker);
            picker->choose(1, 0); // Flèches › Flèche droite
            QCOMPARE(w.tools().tool, Tool::CustomShape);
            drag({20, 100}, {120, 140});
            QCOMPARE(QString::fromStdString(d.activeLayer()->name), QStringLiteral("Forme 1"));
            const auto fb = d.activeLayer()->vmask->path.controlBounds();
            QVERIFY(fb && std::abs((*fb)[0] - 20) < 0.5 && std::abs((*fb)[2] - 120) < 0.5 && std::abs((*fb)[3] - 140) < 0.5);
            // Créer une forme personnalisée d'après la forme du calque actif : elle rejoint « Mes formes »
            const size_t groups = ShapeLibrary::instance().groups().size();
            QTimer::singleShot(0, [] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
            });
            w.command(QStringLiteral("edit.defineCustomShape"))->trigger();
            QVERIFY(ShapeLibrary::instance().groups().size() >= groups);
            QCOMPARE(QString::fromStdString(ShapeLibrary::instance().groups().back().name), QStringLiteral("Mes formes"));
        }
        // Mode Tracé : un tracé de travail, pas de calque
        const int layers = d.layerCount();
        s->setActiveLayer(0);
        QCOMPARE(s->activePath(), -1);
        w.tools().shape.mode = ToolState::ShapeMode::Path;
        w.setTool(Tool::Polygon);
        drag({20, 120}, {80, 180});
        QCOMPARE(d.layerCount(), layers);
        QVERIFY(s->paths().size() == 1 && s->paths()[0].work && s->paths()[0].path.subpaths[0].knots.size() == 5);
        // Mode Pixels : la forme peinte sur le calque actif, en couleur de premier plan
        w.tools().shape.mode = ToolState::ShapeMode::Pixels;
        w.tools().foreground = Qt::green;
        w.setTool(Tool::Line);
        w.tools().shape.weight = 6;
        drag({10, 190}, {190, 190});
        QVERIFY(d.layer(0).pixels.pixel(100, 190).g == 255 && d.layer(0).pixels.pixel(100, 190).r == 0);
        QVERIFY(d.layer(0).pixels.pixel(100, 180).r == 255); // hors du trait : blanc
        w.tools().shape.mode = ToolState::ShapeMode::Shape;
        // Transformation manuelle d'un calque de forme : son tracé se transforme (×2 depuis le coin haut gauche)
        s->setActiveLayer(layers - 1);
        {
            const auto b0 = d.activeLayer()->vmask->path.controlBounds();
            QVERIFY(w.command(QStringLiteral("edit.freeTransform"))->isEnabled());
            w.command(QStringLiteral("edit.freeTransform"))->trigger();
            QVERIFY(canvas->isTransforming());
            drag({(*b0)[2], (*b0)[3]}, {(*b0)[2] + 20, (*b0)[3] + 20});
            QTest::keyClick(canvas, Qt::Key_Return);
            QVERIFY(!canvas->isTransforming());
            const auto b1 = d.activeLayer()->vmask->path.controlBounds();
            // Coin tiré : agrandie depuis le coin opposé (proportions gardées, comme dans Photoshop)
            QVERIFY(d.activeLayer()->shape && (*b1)[2] > (*b0)[2] + 10 && std::abs((*b1)[0] - (*b0)[0]) < 1);
            // Symétrie du calque : le tracé suit
            w.command(QStringLiteral("edit.transform.flipHorizontal"))->trigger();
            QVERIFY(d.activeLayer()->shape);
        }
        // Pixellisation de la forme : un calque de pixels
        QVERIFY(d.activeLayer()->shape);
        QVERIFY(s->rasterizePart(Session::RasterizePart::Shape));
        QVERIFY(!d.activeLayer()->shape && !d.activeLayer()->vmask && !d.activeLayer()->fill);
        // Masque vectoriel d'un calque ordinaire d'après le tracé choisi, puis en masque de fusion
        s->setActiveLayer(0);
        s->setActivePath(0);
        QVERIFY(s->addVectorMask(2));
        QVERIFY(d.layer(0).vmask && !d.layer(0).shape);
        d.composite({10, 10, 1, 1}, px, 4);
        QCOMPARE(int(px[3]), 0); // hors du polygone : transparent
        QVERIFY(s->rasterizePart(Session::RasterizePart::VectorMask));
        QVERIFY(!d.layer(0).vmask && d.layer(0).mask && d.layer(0).mask->value(10, 10) == 0 && d.layer(0).mask->value(50, 150) == 255);
        s->undo();
        QVERIFY(d.layer(0).vmask);
    }

    void perspectiveCrop()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 100, 200}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 200, 200));
        s->commit(QStringLiteral("Pinceau"));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(a.x(), a.y()));
            for (int i = 1; i <= 4; ++i) {
                const QPointF p = a + (b - a) * i / 4;
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton,
                                 Qt::LeftButton, {});
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(b.x(), b.y()));
        };
        // C donne le Recadrage, Maj + C la Correction de perspective
        QTest::keyClick(&w, Qt::Key_C);
        QTest::keyClick(&w, Qt::Key_C, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::PerspectiveCrop);
        auto* width = w.findChild<QSpinBox*>(QStringLiteral("perspectiveWidth"));
        QVERIFY(width && width->isVisible());
        // Un cadre tracé, puis son coin bas droit tiré : un trapèze
        drag({40, 40}, {160, 160});
        QVERIFY(canvas->perspectiveQuad().has_value());
        drag({160, 160}, {180, 180});
        const img::Quad q = *canvas->perspectiveQuad();
        QVERIFY(std::abs(q[2][0] - 180) < 1 && std::abs(q[0][0] - 40) < 1);
        // Taille imposée par la barre d'options ; Entrée applique
        width->setValue(80);
        w.findChild<QSpinBox*>(QStringLiteral("perspectiveHeight"))->setValue(50);
        QCOMPARE(canvas->perspectiveSize(), QSize(80, 50));
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(d.width(), 80);
        QCOMPARE(d.height(), 50);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Correction de perspective par recadrage"));
        QVERIFY(!canvas->perspectiveQuad());
        s->undo();
        QCOMPARE(d.width(), 200);
        // Effacer vide les champs ; Image de premier plan y met la taille du document
        w.findChild<QPushButton*>(QStringLiteral("perspectiveClear"))->click();
        QCOMPARE(w.tools().perspectiveWidth, 0);
        w.findChild<QPushButton*>(QStringLiteral("perspectiveFront"))->click();
        QCOMPARE(w.tools().perspectiveWidth, 200);
        QCOMPARE(w.tools().perspectiveHeight, 200);
        w.findChild<QPushButton*>(QStringLiteral("perspectiveClear"))->click();
        // Quatre clics posent les coins ; vides, L et H viennent du quadrilatère (ici un rectangle de 100 × 60)
        for (const QPointF c : {QPointF(50, 50), QPointF(150, 50), QPointF(150, 110), QPointF(50, 110)}) QTest::mouseClick(canvas, Qt::LeftButton, {}, at(c.x(), c.y()));
        QVERIFY(canvas->perspectiveQuad().has_value());
        QCOMPARE(canvas->perspectiveSize(), QSize(100, 60));
        // Échap abandonne
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->perspectiveQuad());
        QCOMPARE(d.width(), 200);
    }

    void mixerBrush()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 100, 60}, {0, 0, 255, 255});
        d.layer(0).pixels.fillRect({100, 0, 100, 60}, {255, 255, 255, 255});
        s->notifyPixels(QRect(0, 0, 200, 60));
        s->commit(QStringLiteral("Pinceau"));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto stroke = [&](double x0, double x1, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(x0, 30));
            for (double x = x0 + 4; x <= x1; x += 4) {
                QMouseEvent move(QEvent::MouseMove, QPointF(at(x, 30)), canvas->mapToGlobal(QPointF(at(x, 30))), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(x1, 30));
        };
        w.setTool(Tool::MixerBrush);
        QCOMPARE(w.tools().tool, Tool::MixerBrush);
        auto* wet = w.findChild<QSpinBox*>(QStringLiteral("mixerWet"));
        QVERIFY(wet && wet->isVisible() && wet->value() == 50);
        w.tools().foreground = Qt::red;
        w.tools().mixerBrush.size = 8;
        w.tools().mixerBrush.smoothing.amount = 0;
        w.tools().mixer = {.wet = 1, .load = 0.3f, .mix = 0.9f, .flow = 1};
        // Humide : le bleu ramassé est étalé dans le blanc
        stroke(4, 196);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Pinceau mélangeur"));
        const img::Rgba8 c = d.layer(0).pixels.pixel(115, 30);
        QVERIFY2(c.b > c.g + 12 && c.g < 242, qPrintable(QStringLiteral("%1 %2 %3").arg(c.r).arg(c.g).arg(c.b)));
        // Alt + clic charge la forme du bleu ; à sec, elle peint ce bleu sur le blanc
        s->undo();
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(40, 30));
        QVERIFY(w.tools().mixerState.reservoir && (*w.tools().mixerState.reservoir)[2] > 0.99f);
        w.tools().mixer = {.wet = 0, .load = 1, .mix = 0, .flow = 1};
        stroke(120, 180);
        QVERIFY(d.layer(0).pixels.pixel(150, 30) == (img::Rgba8{0, 0, 255, 255}));
        // Après le trait, la forme est nettoyée puis rechargée du premier plan (rouge)
        QVERIFY(w.tools().mixerState.reservoir && (*w.tools().mixerState.reservoir)[0] > 0.99f);
        stroke(120, 180);
        QVERIFY(d.layer(0).pixels.pixel(150, 30) == (img::Rgba8{255, 0, 0, 255}));
    }

    void adjustmentBrush()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(160, 80, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 160, 80}, {100, 100, 100, 255});
        d.layer(0).pixels.fillRect({110, 20, 30, 30}, {220, 30, 30, 255}); // un objet rouge pour « Choisir un objet »
        s->notifyPixels(QRect(0, 0, 160, 80));
        s->commit(QStringLiteral("Remplir"));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto stroke = [&](double x0, double x1, double y) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(x0, y));
            for (double x = x0 + 3; x <= x1; x += 3) {
                QMouseEvent move(QEvent::MouseMove, QPointF(at(x, y)), canvas->mapToGlobal(QPointF(at(x, y))), Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(x1, y));
        };
        const auto label = [&] { return s->history().label(s->history().index()); };
        const auto maskAt = [&](int layer, int x, int y) { return d.layer(layer).mask->value(x, y); };

        // L'outil est fait, dans le groupe du pinceau ; sa barre d'options : la liste des réglages de Photoshop (Lumière,
        // Clarté et Grain grisés), Niveaux au départ, Ajouter coché
        QVERIFY(toolInfo(Tool::AdjustmentBrush).done);
        w.setTool(Tool::AdjustmentBrush);
        auto* kind = w.findChild<QComboBox*>(QStringLiteral("adjustmentBrushKind"));
        QVERIFY(kind && kind->isVisible());
        QCOMPARE(kind->count(), 18 + 3);
        auto* model = qobject_cast<QStandardItemModel*>(kind->model());
        QVERIFY(model && !model->item(0)->isEnabled() && model->item(1)->isEnabled() && !model->item(2)->isEnabled());
        QCOMPARE(kind->currentText(), QStringLiteral("Niveaux"));
        auto* add = w.findChild<QToolButton*>(QStringLiteral("adjustmentBrushAdd"));
        auto* subtract = w.findChild<QToolButton*>(QStringLiteral("adjustmentBrushSubtract"));
        QVERIFY(add && subtract && add->isChecked() && !subtract->isChecked());
        QCOMPARE(w.tools().adjustmentBrush.brush.size, 100.0f);
        w.tools().adjustmentBrush.brush = {.size = 10, .hardness = 1};
        w.tools().adjustmentBrush.brush.smoothing.amount = 0;

        // Premier trait : un calque « Niveaux 1 » au-dessus, son masque noir sauf le trait (blanc), masque ciblé
        stroke(10, 60, 20);
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(d.layer(1).name, std::string("Niveaux 1"));
        QVERIFY(d.layer(1).adjustment && d.layer(1).adjustment->kind == img::Adjustment::Kind::Levels && d.layer(1).mask);
        QCOMPARE(d.active(), 1);
        QVERIFY(s->editingMask());
        QCOMPARE(label(), QStringLiteral("Nouveau calque de réglage"));
        QCOMPARE(maskAt(1, 30, 20), uint8_t(255));
        QCOMPARE(maskAt(1, 30, 60), uint8_t(0));
        QCOMPARE(w.tools().foreground, QColor(Qt::white));
        std::vector<uint8_t> px(4);
        d.composite({30, 20, 1, 1}, px.data(), 4);
        QVERIFY(px[0] != 100); // le réglage de départ se voit sous le trait
        d.composite({30, 60, 1, 1}, px.data(), 4);
        QCOMPARE(px[0], uint8_t(100));
        // Deuxième trait : le même calque, état « Pinceau de réglage »
        stroke(10, 60, 50);
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(label(), QStringLiteral("Pinceau de réglage"));
        QCOMPARE(maskAt(1, 30, 50), uint8_t(255));
        // Soustraire : noir sur blanc, le trait retire le réglage
        subtract->click();
        QCOMPARE(w.tools().foreground, QColor(Qt::black));
        stroke(10, 60, 20);
        QCOMPARE(maskAt(1, 30, 20), uint8_t(0));
        add->click();
        QVERIFY(s->history().index() > 0);
        s->undo();
        QCOMPARE(maskAt(1, 30, 20), uint8_t(255));

        // Un autre réglage : un nouveau calque « Courbes 1 » ; la liste suit ensuite le calque actif
        kind->setCurrentIndex(kind->findText(QStringLiteral("Courbes")));
        QCOMPARE(w.tools().adjustmentBrush.entry, 5);
        stroke(10, 40, 70);
        QCOMPARE(d.layerCount(), 3);
        QCOMPARE(d.layer(2).name, std::string("Courbes 1"));
        QVERIFY(d.layer(2).adjustment->kind == img::Adjustment::Kind::Curves);
        s->setActiveLayer(1);
        QCOMPARE(kind->currentText(), QStringLiteral("Niveaux"));
        // Incrustation : les zones révélées du masque actif teintées (affichage seulement)
        auto* overlay = w.findChild<QCheckBox*>(QStringLiteral("adjustmentBrushOverlay"));
        QVERIFY(overlay);
        overlay->setChecked(true);
        QVERIFY(d.maskTint && !img::viewIsPlain(d));
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            QApplication::processEvents();
            w.grab().save(out + QStringLiteral("/pinceau-de-reglage.png"));
        }
        overlay->setChecked(false);
        QVERIFY(!d.maskTint);

        // Avec une sélection : elle devient le masque du nouveau calque et disparaît
        kind->setCurrentIndex(kind->findText(QStringLiteral("Négatif")));
        s->combineSelection(img::Mask::rect(160, 80, {0, 0, 20, 80}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        stroke(70, 90, 70);
        const int neg = d.active();
        QVERIFY(d.layer(neg).adjustment->kind == img::Adjustment::Kind::Invert);
        QVERIFY(!d.hasSelection());
        QCOMPARE(maskAt(neg, 5, 40), uint8_t(255));  // la sélection
        QCOMPARE(maskAt(neg, 80, 70), uint8_t(255)); // le trait
        QCOMPARE(maskAt(neg, 50, 40), uint8_t(0));

        // Choisir un objet : un clic sur l'objet rouge le met dans le masque d'un nouveau calque, à bord net ; le bouton
        // revient ensuite
        kind->setCurrentIndex(kind->findText(QStringLiteral("Exposition")));
        auto* choose = w.findChild<QToolButton*>(QStringLiteral("adjustmentBrushChooseObject"));
        QVERIFY(choose);
        choose->click();
        QVERIFY(w.tools().adjustmentBrush.chooseObject);
        const int before = d.layerCount();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(125, 35));
        QCOMPARE(d.layerCount(), before + 1);
        const int obj = d.active();
        QVERIFY(d.layer(obj).adjustment->kind == img::Adjustment::Kind::Exposure);
        QCOMPARE(maskAt(obj, 125, 35), uint8_t(255));
        QCOMPARE(maskAt(obj, 20, 10), uint8_t(0));
        QCOMPARE(label(), QStringLiteral("Nouveau calque de réglage"));
        QVERIFY(!w.tools().adjustmentBrush.chooseObject && !choose->isChecked());
    }

    void puppetWarp()
    {
        QSettings().remove(QStringLiteral("puppet"));
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true); // un arrière-plan blanc
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        const auto label = [&] { return s->history().label(s->history().index()); };
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(a.x(), a.y()));
            for (int k = 1; k <= 4; ++k) {
                const QPointF p = a + (b - a) * (k / 4.0);
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(b.x(), b.y()));
        };
        const auto click = [&](double x, double y, Qt::KeyboardModifiers mods = {}) { QTest::mouseClick(canvas, Qt::LeftButton, mods, at(x, y)); };
        // Sur l'arrière-plan : grisée (PhotoCraft) ; sur un calque de pixels : active
        QVERIFY(s->activeIsBackground());
        QVERIFY(!cmd("edit.puppetWarp")->isEnabled());
        s->editLayers(
            [](img::Document& d) {
                const int i = d.addLayer("Barre");
                d.layer(i).pixels.fillRect({50, 80, 200, 40}, {200, 60, 30, 255});
                return true;
            },
            QStringLiteral("Test"));
        const int layer = s->doc().active();
        QVERIFY(cmd("edit.puppetWarp")->isEnabled());
        const QImage before = s->render();

        // La barre d'options de Photoshop : Mode, Densité, Extension, Afficher le maillage, profondeur, rotation
        cmd("edit.puppetWarp")->trigger();
        QVERIFY(canvas->isPuppetWarping());
        QVERIFY(!canvas->puppetMesh().tris.empty());
        auto* mode = w.findChild<QComboBox*>(QStringLiteral("puppetMode"));
        auto* density = w.findChild<QComboBox*>(QStringLiteral("puppetDensity"));
        auto* expansion = w.findChild<QSpinBox*>(QStringLiteral("puppetExpansion"));
        auto* mesh = w.findChild<QCheckBox*>(QStringLiteral("puppetShowMesh"));
        auto* rotation = w.findChild<QComboBox*>(QStringLiteral("puppetRotation"));
        QVERIFY(mode && density && expansion && mesh && rotation);
        QTRY_VERIFY(mode->isVisible());
        QCOMPARE(mode->currentText(), QStringLiteral("Normal"));
        QCOMPARE(density->currentText(), QStringLiteral("Normal"));
        QCOMPARE(expansion->value(), 2);
        QVERIFY(mesh->isChecked());
        QVERIFY(!rotation->isEnabled()); // aucune épingle choisie

        // Deux épingles aux bouts ; un clic hors du maillage n'en pose pas
        const auto& pins = [&]() -> const std::vector<img::PuppetPin>& { return w.tools().transform.puppet->warp.pins; };
        click(60, 100);
        click(240, 100);
        click(150, 20);
        QCOMPARE(pins().size(), size_t(2));
        QCOMPARE(w.tools().transform.puppet->selected, std::vector<int>{});
        // Glisser l'épingle de droite vers le bas : le bout droit suit ; elle reste choisie
        drag({240, 100}, {240, 160});
        QCOMPARE(pins()[1].dst[1], 160.0);
        QCOMPARE(w.tools().transform.puppet->selected, std::vector<int>{1});
        QVERIFY(rotation->isEnabled());
        // Ctrl+Z reprend le glissement, Ctrl+Maj+Z le refait ; l'historique du document ne bouge pas
        cmd("edit.undo")->trigger();
        QVERIFY(canvas->isPuppetWarping());
        QCOMPARE(pins()[1].dst[1], 100.0);
        cmd("edit.redo")->trigger();
        QCOMPARE(pins()[1].dst[1], 160.0);
        // Rotation fixe de l'épingle choisie, puis de nouveau automatique
        rotation->setCurrentIndex(1);
        QVERIFY(pins()[1].rotate.has_value());
        rotation->setCurrentIndex(0);
        QVERIFY(!pins()[1].rotate.has_value());
        // Profondeur : au premier plan
        w.findChild<QToolButton*>(QStringLiteral("puppetDepthUp"))->click();
        QCOMPARE(pins()[1].depth, 1);
        // Densité : un autre maillage
        const size_t normalVerts = canvas->puppetMesh().verts.size();
        density->setCurrentIndex(2);
        QVERIFY(canvas->puppetMesh().verts.size() > normalVerts);
        density->setCurrentIndex(1);
        // Affichage › Afficher › Filet et la case « Afficher le maillage » vont ensemble
        QAction* meshCmd = cmd("view.show.mesh");
        QVERIFY(meshCmd->isEnabled() && meshCmd->isChecked());
        meshCmd->trigger();
        QVERIFY(!w.tools().transform.puppet->showMesh);
        QTRY_VERIFY(!mesh->isChecked());
        mesh->setChecked(true);
        QVERIFY(meshCmd->isChecked() && w.tools().transform.puppet->showMesh);
        // Une épingle de plus, supprimée par Alt + clic ; Maj + clic en choisit plusieurs ; Suppr les retire
        click(90, 100);
        QCOMPARE(pins().size(), size_t(3));
        click(90, 100, Qt::AltModifier);
        QCOMPARE(pins().size(), size_t(2));
        click(60, 100);
        QTest::keyClick(canvas, Qt::Key_Right);
        QCOMPARE(pins()[0].dst[0], 61.0);
        QTest::keyClick(canvas, Qt::Key_Left);
        if (const QString dirPath = qEnvironmentVariable("IMAGINE_CAPTURES"); !dirPath.isEmpty()) w.grab().save(dirPath + QStringLiteral("/marionnette.png"));

        // Entrée : un seul état « Déformation de la marionnette » ; le bout droit est descendu
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!canvas->isPuppetWarping());
        QCOMPARE(label(), QStringLiteral("Déformation de la marionnette"));
        const img::Layer& bar = s->doc().layer(layer);
        QCOMPARE(bar.pixelAt(240, 160).a, uint8_t(255));
        QCOMPARE(bar.pixelAt(240, 100).a, uint8_t(0));
        QCOMPARE(bar.pixelAt(60, 100).a, uint8_t(255));
        // Les options restent pour la fois suivante
        QCOMPARE(QSettings().value(QStringLiteral("puppet/density")).toInt(), 1);
        s->undo();
        QCOMPARE(s->render(), before);

        // Échap : rien ne change ; Supprimer toutes les épingles vide la liste
        cmd("edit.puppetWarp")->trigger();
        click(60, 100);
        drag({60, 100}, {60, 40});
        w.findChild<QToolButton*>(QStringLiteral("puppetRemoveAll"))->click();
        QVERIFY(pins().empty());
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isPuppetWarping());
        QCOMPARE(s->render(), before);
        QCOMPARE(label(), QStringLiteral("Test"));
        QSettings().remove(QStringLiteral("puppet"));
    }

    void perspectiveWarp()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        const auto label = [&] { return s->history().label(s->history().index()); };
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(a.x(), a.y()));
            for (int k = 1; k <= 4; ++k) {
                const QPointF p = a + (b - a) * (k / 4.0);
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(b.x(), b.y()));
        };
        // Grisée sur l'arrière-plan, comme la marionnette ; active sur un calque de pixels
        QVERIFY(!cmd("edit.perspectiveWarp")->isEnabled());
        s->editLayers(
            [](img::Document& d) {
                const int i = d.addLayer("Bloc");
                d.layer(i).pixels.fillRect({0, 0, 200, 100}, {40, 90, 200, 255});
                return true;
            },
            QStringLiteral("Test"));
        const int layer = s->doc().active();
        QVERIFY(cmd("edit.perspectiveWarp")->isEnabled());
        const QImage before = s->render();

        // Disposition : la barre d'options montre Disposition enfoncé, Déformation grisé tant qu'il n'y a pas de plan
        cmd("edit.perspectiveWarp")->trigger();
        QVERIFY(canvas->isPerspectiveWarping());
        auto* layout = w.findChild<QToolButton*>(QStringLiteral("perspectiveLayout"));
        auto* warp = w.findChild<QToolButton*>(QStringLiteral("perspectiveWarp"));
        auto* straightV = w.findChild<QToolButton*>(QStringLiteral("perspectiveStraighten0"));
        auto* reset = w.findChild<QToolButton*>(QStringLiteral("perspectiveReset"));
        QVERIFY(layout && warp && straightV && reset);
        QTRY_VERIFY(layout->isVisible());
        QVERIFY(layout->isChecked() && !warp->isChecked() && !warp->isEnabled() && !straightV->isVisible());
        const auto& planes = [&]() -> const std::vector<img::PerspectivePlane>& { return w.tools().transform.perspective->planes; };

        // Deux plans : le second tracé contre le premier, son coin s'aimante ; un simple clic ne trace rien
        drag({0, 0}, {100, 100});
        QCOMPARE(planes().size(), size_t(1));
        drag({130, 0}, {200, 100});
        QCOMPARE(planes().size(), size_t(2));
        QCOMPARE(img::linkedCorners(planes()).size(), size_t(8));
        // Ses coins de gauche glissés près de ceux du premier plan s'y aimantent : les plans sont liés
        drag({130, 0}, {102, 1});
        drag({130, 100}, {101, 102});
        QCOMPARE(planes()[1].src[0], (std::array<double, 2>{100, 0}));
        QCOMPARE(planes()[1].src[3], (std::array<double, 2>{100, 100}));
        QCOMPARE(img::linkedCorners(planes()).size(), size_t(6));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(250, 150));
        QCOMPARE(planes().size(), size_t(2));
        // Ctrl+Z reprend les plans, Ctrl+Maj+Z les rend, sans toucher à l'historique du document
        QVERIFY(cmd("edit.undo")->isEnabled());
        cmd("edit.undo")->trigger();
        QVERIFY(canvas->isPerspectiveWarping());
        QCOMPARE(planes()[1].src[3], (std::array<double, 2>{130, 100}));
        cmd("edit.redo")->trigger();
        QCOMPARE(planes()[1].src[3], (std::array<double, 2>{100, 100}));
        QCOMPARE(label(), QStringLiteral("Test"));
        // Un clic dans un plan le choisit ; Suppr le retire, Ctrl+Z le rend
        QCOMPARE(w.tools().transform.perspective->selected, -1); // le clic hors des plans a vidé le choix
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(150, 50));
        QCOMPARE(w.tools().transform.perspective->selected, 1);
        QTest::keyClick(canvas, Qt::Key_Delete);
        QCOMPARE(planes().size(), size_t(1));
        cmd("edit.undo")->trigger();
        QCOMPARE(planes().size(), size_t(2));

        // Déformation : le coin commun descend, les deux plans le suivent ; l'aperçu suit
        warp->click();
        QVERIFY(w.tools().transform.perspective->warping && warp->isChecked() && straightV->isVisible());
        QVERIFY(!reset->isEnabled());
        drag({100, 100}, {120, 140});
        QCOMPARE(planes()[0].dst[2], (std::array<double, 2>{120, 140}));
        QCOMPARE(planes()[1].dst[3], (std::array<double, 2>{120, 140}));
        QCOMPARE(planes()[0].src[2], (std::array<double, 2>{100, 100})); // la disposition ne bouge pas
        QVERIFY(reset->isEnabled());
        // Redresser les verticales : l'arête commune redevient verticale
        straightV->click();
        QCOMPARE(planes()[0].dst[1][0], planes()[0].dst[2][0]);
        // Maj + clic sur l'arête du bas du premier plan : elle devient horizontale
        const auto bottom = [&] { return QPointF((planes()[0].dst[2][0] + planes()[0].dst[3][0]) / 2, (planes()[0].dst[2][1] + planes()[0].dst[3][1]) / 2); };
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(bottom().x(), bottom().y()));
        QCOMPARE(planes()[0].dst[2][1], planes()[0].dst[3][1]);
        // Supprimer la déformation : les plans reprennent leur disposition ; Ctrl+Z revient
        reset->click();
        QVERIFY(img::perspectiveIdentity(planes()));
        cmd("edit.undo")->trigger();
        QVERIFY(!img::perspectiveIdentity(planes()));
        if (const QString dirPath = qEnvironmentVariable("IMAGINE_CAPTURES"); !dirPath.isEmpty()) w.grab().save(dirPath + QStringLiteral("/perspective.png"));

        // Entrée : un seul état « Déformation de perspective » ; le bas du bloc est descendu
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!canvas->isPerspectiveWarping());
        QCOMPARE(label(), QStringLiteral("Déformation de perspective"));
        // Le bas du premier plan est passé de y = 100 à y = 120 (coin commun descendu, puis arête redressée)
        QCOMPARE(s->doc().layer(layer).pixelAt(50, 115).a, uint8_t(255));
        QCOMPARE(s->doc().layer(layer).pixelAt(50, 125).a, uint8_t(0));
        QVERIFY(s->render() != before);
        cmd("edit.undo")->trigger();
        QCOMPARE(s->render(), before);

        // Echap : rien ne change ; un plan sans déformation ne crée pas d'état
        cmd("edit.perspectiveWarp")->trigger();
        drag({0, 0}, {200, 100});
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isPerspectiveWarping());
        QCOMPARE(label(), QStringLiteral("Test"));
        cmd("edit.perspectiveWarp")->trigger();
        drag({0, 0}, {200, 100});
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(label(), QStringLiteral("Test"));
        QCOMPARE(s->render(), before);
    }

    void frameTool()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(160, 80, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(a.x(), a.y()));
            for (int k = 1; k <= 4; ++k) {
                const QPointF p = a + (b - a) * (k / 4.0);
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(b.x(), b.y()));
        };
        const auto label = [&] { return s->history().label(s->history().index()); };

        QVERIFY(toolInfo(Tool::Frame).done);
        w.setTool(Tool::Frame);
        // Barre d'options : Rectangle choisi ; côtés et rapport d'étoile pour le seul Polygone
        auto* rect = w.findChild<QToolButton*>(QStringLiteral("frameShape0"));
        auto* poly = w.findChild<QToolButton*>(QStringLiteral("frameShape3"));
        auto* sides = w.findChild<QSpinBox*>(QStringLiteral("frameSides"));
        auto* radius = w.findChild<QDoubleSpinBox*>(QStringLiteral("frameRadius"));
        QVERIFY(rect && poly && sides && radius && rect->isVisible() && rect->isChecked());
        QVERIFY(!sides->isVisible() && radius->isVisible());
        poly->click();
        QCOMPARE(w.tools().frame.shape, 3);
        QVERIFY(sides->isVisible());
        w.findChild<QToolButton*>(QStringLiteral("frameShape1"))->click();
        QVERIFY(!radius->isVisible());
        rect->click();

        // Sur l'Arrière-plan : un cadre vide « Cadre 1 », au-dessus
        drag({10, 10}, {50, 40});
        QCOMPARE(d.layerCount(), 2);
        QVERIFY(d.layer(1).frame && d.layer(1).group);
        QCOMPARE(d.layer(1).name, std::string("Cadre 1"));
        QCOMPARE(img::frameContent(d, 1), -1);
        QCOMPARE(label(), QStringLiteral("Nouveau cadre"));
        // Glisser dans un cadre vide : le cadre se déplace
        drag({30, 25}, {40, 25});
        QCOMPARE(label(), QStringLiteral("Déplacement"));
        QVERIFY(img::frameAt(d, 55, 25) == 1 && img::frameAt(d, 15, 25) == -1);

        // Sur un calque de pixels : il devient l'image du cadre, découpée par sa forme
        s->setActiveLayer(0);
        const int px = d.addLayer("Rouge");
        d.layer(px).pixels.fillRect({0, 0, 160, 80}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 160, 80));
        s->commit(QStringLiteral("Calque"));
        s->setActiveLayer(px);
        drag({100, 20}, {140, 60});
        const int f = d.active();
        QVERIFY(d.layer(f).frame);
        QCOMPARE(d.layer(f).name, std::string("Cadre Rouge"));
        QCOMPARE(img::frameContent(d, f), px);
        std::vector<uint8_t> c(4);
        d.composite({120, 40, 1, 1}, c.data(), 4);
        QCOMPARE(c[1], uint8_t(0)); // l'image rouge dans le cadre
        d.composite({80, 70, 1, 1}, c.data(), 4);
        QCOMPARE(c[1], uint8_t(255)); // hors du cadre : le blanc du fond
        // Glisser dans un cadre plein : l'image seule se déplace et devient active
        const int x0 = d.layer(px).x;
        drag({120, 40}, {130, 40});
        QCOMPARE(d.layer(px).x, x0 + 10);
        QCOMPARE(d.active(), px);
        QVERIFY(img::frameAt(d, 120, 40) == f);
        // Un clic dans le cadre le choisit
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(110, 30));
        QCOMPARE(d.active(), f);
        // Le contour de la barre d'options va aux nouveaux cadres
        w.tools().frame.s.stroke = Qt::blue;
        w.tools().frame.s.strokeWidth = 4;
        s->setActiveLayer(0);
        drag({60, 50}, {90, 75});
        QVERIFY(d.activeLayer()->frame && d.activeLayer()->stroke);
        QCOMPARE(d.activeLayer()->stroke->width, 4.0f);
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            QApplication::processEvents();
            w.grab().save(out + QStringLiteral("/outil-image.png"));
        }
        // Annuler retire le cadre
        const int n = d.layerCount();
        s->undo();
        QCOMPARE(d.layerCount(), n - 1);
    }

    void artboardTool()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        canvas->zoomTo(1.0, QPointF(canvas->rect().center()));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(a.x(), a.y()));
            for (int k = 1; k <= 4; ++k) {
                const QPointF p = a + (b - a) * (k / 4.0);
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(b.x(), b.y()));
        };
        const auto label = [&] { return s->history().label(s->history().index()); };

        QVERIFY(toolInfo(Tool::Artboard).done);
        w.setTool(Tool::Artboard);
        auto* preset = w.findChild<QComboBox*>(QStringLiteral("artboardPreset"));
        auto* width = w.findChild<QSpinBox*>(QStringLiteral("artboardWidth"));
        auto* height = w.findChild<QSpinBox*>(QStringLiteral("artboardHeight"));
        auto* add = w.findChild<QToolButton*>(QStringLiteral("artboardAdd"));
        QVERIFY(preset && width && height && add && preset->isVisible());
        QCOMPARE(preset->currentText(), QStringLiteral("iPhone 8/7/6")); // la taille du prochain plan
        QCOMPARE(width->value(), 750);

        // Tracer un plan : il prend l'Arrière-plan, devenu « Calque 0 »
        drag({20, 10}, {120, 70});
        QCOMPARE(d.layerCount(), 2);
        const int b = d.active();
        QVERIFY(d.layer(b).artboard);
        QCOMPARE(d.layer(b).name, std::string("Plan de travail 1"));
        QCOMPARE(d.layer(b).artboard->rect, (img::Rect{20, 10, 100, 60}));
        QVERIFY(!d.layer(0).background && img::artboardOf(d, 0) == b);
        QCOMPARE(label(), QStringLiteral("Nouveau plan de travail"));
        // La barre montre la taille du plan choisi ; la changer le redimensionne
        QCOMPARE(width->value(), 100);
        QCOMPARE(preset->currentText(), QStringLiteral("Personnalisé"));
        height->setValue(80);
        emit height->editingFinished();
        QCOMPARE(d.layer(b).artboard->rect, (img::Rect{20, 10, 100, 80}));
        QCOMPARE(label(), QStringLiteral("Modifier le plan de travail"));
        w.findChild<QToolButton*>(QStringLiteral("artboardLandscape"))->click();
        QCOMPARE(d.layer(b).artboard->rect, (img::Rect{20, 10, 100, 80})); // déjà en paysage
        w.findChild<QToolButton*>(QStringLiteral("artboardPortrait"))->click();
        QCOMPARE(d.layer(b).artboard->rect, (img::Rect{20, 10, 80, 100}));
        // Plus haut que le canevas : le canevas s'agrandit
        QCOMPARE(d.height(), 110);

        // Glisser dans un plan le déplace avec son contenu ; au-delà du bord, le canevas suit
        const int x0 = d.layer(0).x;
        drag({50, 50}, {150, 50});
        QCOMPARE(d.layer(b).artboard->rect.x, 120);
        QCOMPARE(d.layer(0).x, x0 + 100);
        QCOMPARE(d.width(), 200);
        QCOMPARE(label(), QStringLiteral("Déplacement"));
        drag({150, 50}, {190, 50});
        QCOMPARE(d.width(), 240);

        // « Ajouter un nouveau plan de travail » : un clic pose un plan de la taille de la barre (sans plan choisi)
        s->undo();
        s->undo();
        s->undo();
        s->undo();
        s->undo();
        s->undo();
        QCOMPARE(d.layerCount(), 1); // tout annulé
        QVERIFY(d.layer(0).background);
        preset->setCurrentIndex(preset->findText(QStringLiteral("Android 1080p")));
        QCOMPARE(w.tools().artboard.width, 360);
        add->click();
        QVERIFY(w.tools().artboard.adding);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(10, 10));
        const int p = d.active();
        QVERIFY(d.layer(p).artboard);
        QCOMPARE(d.layer(p).artboard->rect, (img::Rect{10, 10, 360, 640}));
        QCOMPARE(d.width(), 370);
        QCOMPARE(d.height(), 650);
        add->click();
        // Les options de l'engrenage sont là, grisées
        auto* gear = w.findChild<QToolButton*>(QStringLiteral("artboardOptions"));
        QVERIFY(gear && gear->menu() && gear->menu()->actions().size() == 4 && !gear->menu()->actions().front()->isEnabled());
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            canvas->fitToWindow();
            QApplication::processEvents();
            w.grab().save(out + QStringLiteral("/outil-plan-de-travail.png"));
        }
    }

    void textStylesPanels()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QVERIFY(w.newDocument(400, 300, true));
        Session* s = w.currentSession();
        img::TextContent t;
        t.text = "Titre";
        t.size = 40;
        t.styles = img::TextContent::Underline;
        t.m = {1, 0, 0, 1, 20, 60};
        const int a = s->newTextLayer(t);
        t.text = "Corps";
        t.size = 12;
        t.styles = 0;
        t.m = {1, 0, 0, 1, 20, 160};
        const int b = s->newTextLayer(t);
        // Texte › Panneaux › Panneau Styles de caractères : ouvert
        w.command(QStringLiteral("type.panels.characterStyles"))->trigger();
        QTRY_VERIFY(w.command(QStringLiteral("window.panel.characterStyles"))->isChecked());
        TextStylesPanel* chars = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (auto* p = qobject_cast<TextStylesPanel*>(x); p && p->list()->objectName() == QStringLiteral("characterStylesList")) chars = p;
        QVERIFY(chars);
        QCOMPARE(chars->list()->count(), 1); // Aucun
        // Créer un style d'après le titre
        s->setActiveLayer(a);
        chars->findChild<QToolButton*>(QStringLiteral("styleNew"))->click();
        QCOMPARE(s->doc().textStyles.character.size(), size_t(1));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Nouveau style de caractère"));
        QCOMPARE(chars->list()->count(), 2);
        QCOMPARE(chars->list()->item(1)->text(), QStringLiteral("Style de caractère 1"));
        // Un clic l'applique au calque de texte actif : le corps prend la taille et le soulignement
        s->setActiveLayer(b);
        QApplication::processEvents();
        emit chars->list()->itemClicked(chars->list()->item(1));
        QCOMPARE(s->doc().layer(b).text->size, 40.f);
        QVERIFY(s->doc().layer(b).text->has(img::TextContent::Underline));
        QCOMPARE(s->doc().layer(b).text->charStyle, std::string("Style de caractère 1"));
        QCOMPARE(s->doc().layer(b).text->text, std::string("Corps"));
        // Un remplacement : « + », puis Effacer le remplacement
        s->changeActiveText(
            [](img::TextContent x) {
                x.size = 20;
                return x;
            },
            QStringLiteral("Taille"));
        QApplication::processEvents();
        QCOMPARE(chars->list()->currentItem()->text(), QStringLiteral("Style de caractère 1+"));
        chars->findChild<QToolButton*>(QStringLiteral("styleClearOverride"))->click();
        QCOMPARE(s->doc().layer(b).text->size, 40.f);
        QCOMPARE(chars->list()->currentItem()->text(), QStringLiteral("Style de caractère 1"));
        // Options du style (double clic) : renommer, changer la taille ; les calques suivent
        QTimer::singleShot(0, &w, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                dlg->findChild<QLineEdit*>(QStringLiteral("styleName"))->setText(QStringLiteral("Grand"));
                dlg->findChild<QDoubleSpinBox*>(QStringLiteral("styleSize"))->setValue(50);
                dlg->accept();
            }
        });
        emit chars->list()->itemDoubleClicked(chars->list()->item(1));
        QCOMPARE(s->doc().layer(b).text->charStyle, std::string("Grand"));
        QCOMPARE(s->doc().layer(b).text->size, 50.f);
        QCOMPARE(s->doc().layer(a).text->size, 40.f); // le titre n'utilisait pas le style
        // Annuler : le nom et la taille reviennent
        s->undo();
        QCOMPARE(s->doc().layer(b).text->charStyle, std::string("Style de caractère 1"));
        // Styles de paragraphes : le style de base en tête, un nouveau style centré
        TextStylesPanel* paras = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (auto* p = qobject_cast<TextStylesPanel*>(x); p && p->list()->objectName() == QStringLiteral("paragraphStylesList")) paras = p;
        QVERIFY(paras);
        paras->setSession(s);
        QCOMPARE(paras->list()->item(0)->text(), QStringLiteral("Style de paragraphe de base"));
        s->changeActiveText(
            [](img::TextContent x) {
                x.align = img::TextContent::Align::Center;
                return x;
            },
            QStringLiteral("Centrer"));
        QApplication::processEvents();
        QCOMPARE(paras->list()->currentItem()->text(), QStringLiteral("Style de paragraphe de base+"));
        paras->findChild<QToolButton*>(QStringLiteral("styleNew"))->click();
        s->setActiveLayer(a);
        QApplication::processEvents();
        emit paras->list()->itemClicked(paras->list()->item(1));
        QVERIFY(s->doc().layer(a).text->align == img::TextContent::Align::Center);
        // Supprimer le style : le calque garde ses réglages
        paras->list()->setCurrentRow(1);
        paras->findChild<QToolButton*>(QStringLiteral("styleDelete"))->click();
        QVERIFY(s->doc().textStyles.paragraph.empty());
        QVERIFY(s->doc().layer(a).text->align == img::TextContent::Align::Center && s->doc().layer(a).text->paraStyle.empty());
    }

    void actionsPanel()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(64, 64, true);
        QTRY_VERIFY(canvas->width() > 30);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({16, 16, 32, 32}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 64, 64));
        s->commit(QStringLiteral("Remplir"));
        ActionsPanel* panel = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (auto* p = qobject_cast<ActionsPanel*>(x); p && p->window() == &w) panel = p;
        if (!panel) panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        QVERIFY(w.command(QStringLiteral("window.panel.actions"))->isEnabled());
        panel->resetActions(false);
        QCOMPARE(panel->sets().size(), size_t(1));
        QCOMPARE(QString::fromStdString(panel->sets()[0].name), QStringLiteral("Actions par défaut"));
        const auto modal = [&](std::function<void(QDialog*)> set, bool ok = true) {
            QTimer::singleShot(0, &w, [set, ok] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    if (set) set(dlg);
                    if (ok) dlg->accept();
                    else dlg->reject();
                }
            });
        };
        const auto pixels = [&] {
            std::vector<img::Rgba8> v;
            for (int y = 0; y < 64; y += 3)
                for (int x = 0; x < 64; x += 3) v.push_back(d.layer(0).pixelAt(x, y));
            return v;
        };
        const auto original = pixels();

        // Nouvelle action : la boîte (nom proposé, touche F3), puis l'enregistrement commence
        panel->select({0, -1, -1});
        modal([](QDialog* dlg) {
            QCOMPARE(dlg->objectName(), QStringLiteral("newActionDialog"));
            QCOMPARE(dlg->findChild<QLineEdit*>(QStringLiteral("actionName"))->text(), QStringLiteral("Action 1"));
            dlg->findChild<QLineEdit*>(QStringLiteral("actionName"))->setText(QStringLiteral("Négatif flou"));
            auto* key = dlg->findChild<QComboBox*>(QStringLiteral("actionKey"));
            key->setCurrentIndex(key->findText(QStringLiteral("F3")));
            dlg->findChild<QComboBox*>(QStringLiteral("actionColor"))->setCurrentIndex(1);
        });
        QVERIFY(panel->newAction());
        QVERIFY(panel->recording());
        const img::Action& action = panel->sets()[0].actions.at(0);
        QCOMPARE(QString::fromStdString(action.name), QStringLiteral("Négatif flou"));
        QCOMPARE(action.functionKey, 3);
        // Une commande sans boîte, une avec (Rayon 3), une annulée, une d'affichage : deux étapes
        w.command(QStringLiteral("image.adjustments.invert"))->trigger();
        modal([](QDialog* dlg) { dlg->findChild<QDoubleSpinBox*>()->setValue(3); });
        w.command(QStringLiteral("filter.blur.gaussianBlur"))->trigger();
        modal({}, false);
        w.command(QStringLiteral("filter.blur.gaussianBlur"))->trigger();
        w.command(QStringLiteral("view.zoomIn"))->trigger();
        panel->findChild<QToolButton*>(QStringLiteral("actionStop"))->click();
        QVERIFY(!panel->recording());
        QCOMPARE(action.steps.size(), size_t(2));
        QCOMPARE(QString::fromStdString(action.steps[0].command), QStringLiteral("image.adjustments.invert"));
        QVERIFY(!action.steps[0].hasDialog);
        QCOMPARE(QString::fromStdString(action.steps[1].command), QStringLiteral("filter.blur.gaussianBlur"));
        QVERIFY(action.steps[1].hasDialog && !action.steps[1].dialog);
        QVERIFY(!action.steps[1].values.empty());
        QVERIFY(!action.steps[1].details.empty() && QString::fromStdString(action.steps[1].details[0]).startsWith(QStringLiteral("Rayon : 3")));
        const auto expected = pixels();
        QVERIFY(expected != original);

        // Lecture : le flou reprend son rayon enregistré, sans ouvrir de boîte à valider
        const auto back = [&] {
            while (s->history().index() > 0 && s->history().label(s->history().index()) != QStringLiteral("Remplir")) s->undo();
            QCOMPARE(pixels(), original);
        };
        back();
        modal([](QDialog* dlg) { dlg->findChild<QDoubleSpinBox*>()->setValue(12); }); // un autre rayon retenu
        w.command(QStringLiteral("filter.blur.gaussianBlur"))->trigger();
        back();
        panel->select({0, 0, -1});
        panel->play();
        QCOMPARE(pixels(), expected);
        // Lecture par la touche de fonction
        back();
        w.activateWindow();
        if (QTest::qWaitForWindowActive(&w)) {
            QTest::keyClick(canvas, Qt::Key_F3);
            QTRY_COMPARE(pixels(), expected);
            back();
        }
        // Commande de boîte de dialogue activée : la boîte s'ouvre avec le rayon enregistré, et attend
        panel->toggleDialog({0, 0, 1});
        QVERIFY(panel->sets()[0].actions[0].steps[1].dialog);
        double shown = 0;
        modal([&](QDialog* dlg) { shown = dlg->findChild<QDoubleSpinBox*>()->value(); });
        panel->playAction(0, 0);
        QCOMPARE(shown, 3.0);
        QCOMPARE(pixels(), expected);
        back();
        panel->toggleDialog({0, 0, 1});
        // Étape désactivée : sautée
        panel->toggleEnabled({0, 0, 1});
        panel->playAction(0, 0);
        QVERIFY(pixels() != expected);
        back();
        panel->toggleEnabled({0, 0, 1});

        // Point d'arrêt après le négatif : sans poursuite, la suite n'est pas jouée
        panel->select({0, 0, 0});
        modal([](QDialog* dlg) {
            QCOMPARE(dlg->objectName(), QStringLiteral("insertStopDialog"));
            dlg->findChild<QPlainTextEdit*>(QStringLiteral("stopMessage"))->setPlainText(QStringLiteral("Vérifier"));
        });
        QVERIFY(panel->insertStop());
        QCOMPARE(panel->sets()[0].actions[0].steps.size(), size_t(3));
        QString message;
        panel->stopMessage = [&](const QString& m, bool allow) {
            message = m;
            return allow;
        };
        panel->playAction(0, 0);
        QCOMPARE(message, QStringLiteral("Vérifier"));
        QVERIFY(pixels() != expected && pixels() != original); // le négatif seul
        back();
        panel->select({0, 0, 1});
        panel->deleteSelected();
        QCOMPARE(panel->sets()[0].actions[0].steps.size(), size_t(2));

        // Commande indisponible : la question Continuer / Arrêter
        panel->sets()[0].actions[0].steps.insert(panel->sets()[0].actions[0].steps.begin(), img::ActionStep{"commande.inconnue", "Inconnue", true, false, false, {}, {}});
        QString error;
        panel->askContinue = [&](const QString& m) {
            error = m;
            return false;
        };
        panel->playAction(0, 0);
        QVERIFY(error.contains(QStringLiteral("Inconnue")));
        QCOMPARE(pixels(), original);
        panel->askContinue = [](const QString&) { return true; };
        panel->playAction(0, 0);
        QCOMPARE(pixels(), expected);
        back();
        panel->sets()[0].actions[0].steps.erase(panel->sets()[0].actions[0].steps.begin());

        // Insérer une commande de menu : la commande choisie est relevée, pas exécutée
        panel->select({0, 0, -1});
        panel->insertMenuItem();
        auto* insert = panel->findChild<QDialog*>(QStringLiteral("insertMenuItemDialog"));
        QVERIFY(insert);
        w.command(QStringLiteral("image.adjustments.invert"))->trigger();
        QCOMPARE(pixels(), original);
        QVERIFY(insert->findChild<QLabel*>(QStringLiteral("insertMenuItemLabel"))->text().contains(QStringLiteral("Négatif")));
        insert->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        QCOMPARE(panel->sets()[0].actions[0].steps.size(), size_t(3));
        QVERIFY(panel->sets()[0].actions[0].steps[2].dialog);
        panel->select({0, 0, 2});
        panel->deleteSelected();

        // Mode Bouton : un bouton par action, qui la joue
        panel->setButtonMode(true);
        QPushButton* b = nullptr;
        for (QPushButton* x : panel->findChildren<QPushButton*>(QStringLiteral("actionButton")))
            if (x->text().startsWith(QStringLiteral("Négatif flou"))) b = x;
        QVERIFY(b);
        b->click();
        QCOMPARE(pixels(), expected);
        back();
        panel->setButtonMode(false);

        // Capture du panneau pour l'œil : action ouverte, étape avec son détail
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
            w.command(QStringLiteral("window.panel.actions"))->trigger();
            panel->select({0, 0, 1});
            panel->tree()->expandAll();
            QTest::qWait(100);
            panel->grab().save(shots + QStringLiteral("/actions.png"));
        }
        // Dupliquer, enregistrer et charger, puis relire les réglages gardés
        panel->select({0, 0, -1});
        panel->duplicateSelected();
        QCOMPARE(panel->sets()[0].actions.size(), size_t(2));
        QCOMPARE(panel->sets()[0].actions[1].functionKey, 0);
        const QString file = QDir::temp().filePath(QStringLiteral("imagine_actions_test.json"));
        QVERIFY(panel->saveActions(file, 0));
        QVERIFY(panel->loadActions(file, false));
        QCOMPARE(panel->sets().size(), size_t(2));
        QCOMPARE(panel->sets()[1], panel->sets()[0]);
        QFile::remove(file);
        {
            ActionsPanel again;
            QCOMPARE(again.sets(), panel->sets());
        }
        panel->clearAll();
        QVERIFY(panel->sets().empty());
        panel->resetActions(false);
    }

    void batchProcessing()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        ActionsPanel* panel = w.findChild<ActionsPanel*>();
        if (!panel)
            for (QWidget* x : QApplication::allWidgets())
                if (auto* p = qobject_cast<ActionsPanel*>(x); p && p->window() == &w) panel = p;
        QVERIFY(panel);
        panel->resetActions(false);
        img::Action invert;
        invert.name = "Négatif";
        invert.steps.push_back({"image.adjustments.invert", "Négatif", true, false, false, {}, {}});
        img::Action broken = invert;
        broken.name = "Cassée";
        broken.steps.insert(broken.steps.begin(), img::ActionStep{"commande.inconnue", "Inconnue", true, false, false, {}, {}});
        panel->sets()[0].actions = {invert, broken};

        QTemporaryDir in, out;
        QVERIFY(in.isValid() && out.isValid());
        QImage red(8, 8, QImage::Format_RGB32);
        red.fill(Qt::red);
        QVERIFY(red.save(in.filePath(QStringLiteral("b.png"))));
        QVERIFY(red.save(in.filePath(QStringLiteral("a.png"))));
        QVERIFY(QFile(in.filePath(QStringLiteral("notes.txt"))).open(QIODevice::WriteOnly));

        // La boîte : Exécuter, Source, Destination, Dénomination ; OK attend un dossier source
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            QCOMPARE(dlg->objectName(), QStringLiteral("batchDialog"));
            QCOMPARE(dlg->findChild<QComboBox*>(QStringLiteral("batchAction"))->count(), 2);
            QCOMPARE(dlg->findChild<QComboBox*>(QStringLiteral("batchSource"))->currentText(), QStringLiteral("Dossier"));
            QCOMPARE(dlg->findChild<QLabel*>(QStringLiteral("batchExample"))->text(), QStringLiteral("Exemple : MonFichier.gif"));
            QVERIFY(!dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled());
            dlg->reject();
        });
        w.command(QStringLiteral("file.automate.batch"))->trigger();

        // Dossier vers dossier, avec la dénomination : chaque fichier inversé, nommé, fermé
        BatchSettings st;
        st.set = 0;
        st.action = 0;
        st.inputDir = in.path();
        st.destination = BatchSettings::Destination::Folder;
        st.outputDir = out.path();
        st.naming = {{img::BatchName::DocNameUpper, {}}, {img::BatchName::Text, "_"}, {img::BatchName::Serial2, {}}, {img::BatchName::Extension, {}}};
        st.startSerial = 4;
        QStringList errors;
        QCOMPARE(w.runBatch(st, &errors), 2);
        QVERIFY(errors.isEmpty());
        QCOMPARE(w.findChildren<CanvasWidget*>().size(), qsizetype(0));
        const QImage a(out.filePath(QStringLiteral("A_04.png"))), b(out.filePath(QStringLiteral("B_05.png")));
        QVERIFY(!a.isNull() && !b.isNull());
        QCOMPARE(a.pixelColor(3, 3), QColor(0, 255, 255));
        QCOMPARE(QImage(in.filePath(QStringLiteral("a.png"))).pixelColor(3, 3), QColor(255, 0, 0)); // la source n'est pas touchée

        // Sans destination : les documents restent ouverts, inversés
        st.destination = BatchSettings::Destination::None;
        QCOMPARE(w.runBatch(st, &errors), 2);
        QCOMPARE(w.findChildren<CanvasWidget*>().size(), qsizetype(2));
        // Fichiers ouverts, Enregistrer et fermer : les fichiers eux-mêmes sont réécrits
        st.source = BatchSettings::Source::OpenFiles;
        st.destination = BatchSettings::Destination::SaveAndClose;
        QCOMPARE(w.runBatch(st, &errors), 2);
        QCOMPARE(w.findChildren<CanvasWidget*>().size(), qsizetype(0));
        QCOMPARE(QImage(in.filePath(QStringLiteral("a.png"))).pixelColor(3, 3), QColor(255, 0, 0)); // inversé deux fois

        // Erreurs : arrêter au premier document, ou tout consigner dans un fichier
        st.source = BatchSettings::Source::Folder;
        st.destination = BatchSettings::Destination::None;
        st.action = 1;
        QCOMPARE(w.runBatch(st, &errors), 0);
        QCOMPARE(errors.size(), 1);
        QVERIFY(errors[0].startsWith(QStringLiteral("a.png : ")) && errors[0].contains(QStringLiteral("Inconnue")));
        for (CanvasWidget* c : w.findChildren<CanvasWidget*>()) c->session()->markSaved(in.filePath(QStringLiteral("a.png")));
        w.command(QStringLiteral("file.closeAll"))->trigger();
        st.logErrors = true;
        st.logFile = out.filePath(QStringLiteral("erreurs.txt"));
        QCOMPARE(w.runBatch(st, &errors), 2);
        QCOMPARE(errors.size(), 2);
        QFile log(st.logFile);
        QVERIFY(log.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(log.readAll()).count(QLatin1Char('\n')), 2);
        for (CanvasWidget* c : w.findChildren<CanvasWidget*>()) c->session()->markSaved(in.filePath(QStringLiteral("a.png")));
        w.command(QStringLiteral("file.closeAll"))->trigger();
        panel->resetActions(false);
    }

    void filterGallery()
    {
        QSettings().remove(QStringLiteral("filter/gallery"));
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        CanvasWidget* canvas = w.newDocument(120, 80, true);
        Session* s = canvas->session();
        s->editLayers(
            [](img::Document& d) {
                const int i = d.addLayer("Motif");
                d.layer(i).pixels.fillRect({0, 0, 120, 80}, {40, 60, 200, 255});
                d.layer(i).pixels.fillRect({20, 15, 50, 40}, {250, 210, 40, 255});
                return true;
            },
            QStringLiteral("Test"));
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        const auto label = [](Session* x) { return x->history().label(x->history().index()); };
        QVERIFY(cmd("filter.filterGallery")->isEnabled());
        const QImage before = s->render();
        const auto modal = [&](std::function<void(QDialog*)> set, bool ok = true) {
            QTimer::singleShot(0, &w, [set, ok] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    if (set) set(dlg);
                    if (ok) dlg->accept();
                    else dlg->reject();
                }
            });
        };
        const auto state = [](QDialog* dlg) { return dlg->findChild<QLineEdit*>(QStringLiteral("galleryState"))->text(); };
        const auto choose = [](QDialog* dlg, const QString& name) {
            auto* box = dlg->findChild<QComboBox*>(QStringLiteral("galleryFilter"));
            const int i = box->findText(name);
            QVERIFY(i >= 0);
            box->setCurrentIndex(i);
            emit box->activated(i);
        };

        // La fenêtre de Photoshop : six dossiers, tous les filtres par ordre alphabétique, le Crayon de couleur la
        // première fois, ses réglages ; un seul calque d'effet, qu'on ne peut pas supprimer
        modal([&](QDialog* dlg) {
            QTest::qWait(50); // la vue passe à 100 %, comme dans Photoshop
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Crayon de couleur (100 %)"));
            QCOMPARE(dlg->findChild<QComboBox*>(QStringLiteral("galleryZoom"))->currentText(), QStringLiteral("100 %"));
            QStringList folders;
            for (int c = 0; c < 6; ++c) folders << dlg->findChild<QToolButton*>(QStringLiteral("galleryFolder%1").arg(c))->text();
            QCOMPARE(folders, (QStringList{QStringLiteral("Artistiques"), QStringLiteral("Contours"), QStringLiteral("Distorsion"),
                                            QStringLiteral("Esquisse"), QStringLiteral("Esthétiques"), QStringLiteral("Textures")}));
            QCOMPARE(dlg->findChild<QListWidget*>(QStringLiteral("galleryList0"))->count(), 15);
            QCOMPARE(dlg->findChild<QListWidget*>(QStringLiteral("galleryList3"))->count(), 14);
            QVERIFY(dlg->findChild<QToolButton*>(QStringLiteral("galleryFolder0"))->isChecked()); // le dossier du filtre
            auto* box = dlg->findChild<QComboBox*>(QStringLiteral("galleryFilter"));
            QCOMPARE(box->count(), 47);
            QCOMPARE(box->itemText(0), QStringLiteral("Aérographe"));
            QCOMPARE(box->currentText(), QStringLiteral("Crayon de couleur"));
            QCOMPARE(dlg->findChild<QSpinBox*>(QStringLiteral("gallery_pencilWidth"))->value(), 4);
            QVERIFY(!dlg->findChild<QToolButton*>(QStringLiteral("galleryDeleteEffect"))->isEnabled());
            QVERIFY(!dlg->findChild<QCheckBox*>(QStringLiteral("preview"))->isVisible());
        }, false);
        cmd("filter.filterGallery")->trigger();
        QCOMPARE(s->render(), before); // annulé

        // Tampon, puis un nouveau calque d'effet changé en Grain (vignette du dossier Textures), masqué puis montré
        modal([&](QDialog* dlg) {
            choose(dlg, QStringLiteral("Tampon"));
            QVERIFY(dlg->windowTitle().startsWith(QStringLiteral("Tampon (")));
            QVERIFY(dlg->findChild<QSpinBox*>(QStringLiteral("gallery_lightDarkBalance")));
            dlg->findChild<QToolButton*>(QStringLiteral("galleryNewEffect"))->click();
            auto* effects = dlg->findChild<QListWidget*>(QStringLiteral("galleryEffects"));
            QCOMPARE(effects->count(), 2);
            QCOMPARE(effects->currentRow(), 0); // le nouveau, en haut
            QVERIFY(dlg->findChild<QToolButton*>(QStringLiteral("galleryDeleteEffect"))->isEnabled());
            auto* textures = dlg->findChild<QListWidget*>(QStringLiteral("galleryList5"));
            QListWidgetItem* grain = textures->findItems(QStringLiteral("Grain"), Qt::MatchExactly).value(0);
            QVERIFY(grain);
            emit textures->itemClicked(grain);
            QCOMPARE(effects->item(0)->text(), QStringLiteral("Grain"));
            QCOMPARE(effects->item(1)->text(), QStringLiteral("Tampon"));
            QVERIFY(dlg->findChild<QToolButton*>(QStringLiteral("galleryFolder5"))->isChecked());
            dlg->findChild<QSpinBox*>(QStringLiteral("gallery_intensity"))->setValue(70);
            QVERIFY(state(dlg).contains(QStringLiteral("grain;intensity=70")));
            // L'œil : un clic à gauche de la ligne masque l'effet, un second le montre
            const QRect r = effects->visualItemRect(effects->item(1));
            QTest::mouseClick(effects->viewport(), Qt::LeftButton, {}, QPoint(r.left() + 4, r.center().y()));
            QVERIFY(state(dlg).contains(QStringLiteral("visible=0")));
            QTest::mouseClick(effects->viewport(), Qt::LeftButton, {}, QPoint(r.left() + 4, r.center().y()));
            QVERIFY(!state(dlg).contains(QStringLiteral("visible=0")));
            // Ordre de la pile : Tampon puis Grain
            QVERIFY(state(dlg).indexOf(QStringLiteral("stamp")) < state(dlg).indexOf(QStringLiteral("grain")));
        });
        cmd("filter.filterGallery")->trigger();
        QCOMPARE(label(s), QStringLiteral("Galerie de filtres"));
        const QImage filtered = s->render();
        QVERIFY(filtered != before);
        // Les réglages sont gardés pour la fois suivante
        QVERIFY(QSettings().value(QStringLiteral("filter/gallery")).toString().contains(QStringLiteral("grain;intensity=70")));
        modal([&](QDialog* dlg) {
            QCOMPARE(dlg->findChild<QListWidget*>(QStringLiteral("galleryEffects"))->count(), 2);
            QCOMPARE(dlg->findChild<QComboBox*>(QStringLiteral("galleryFilter"))->currentText(), QStringLiteral("Grain"));
            // Supprimer le calque d'effet choisi
            dlg->findChild<QToolButton*>(QStringLiteral("galleryDeleteEffect"))->click();
            QCOMPARE(dlg->findChild<QListWidget*>(QStringLiteral("galleryEffects"))->count(), 1);
        }, false);
        cmd("filter.filterGallery")->trigger();
        QCOMPARE(s->render(), filtered);

        // Dernier filtre : la même pile
        QVERIFY(cmd("filter.lastFilter")->isEnabled());
        cmd("filter.lastFilter")->trigger();
        QVERIFY(s->render() != filtered);
        s->undo();
        QCOMPARE(s->render(), filtered);
        s->undo();
        QCOMPARE(s->render(), before);

        // Filtre dynamique : la pile est gardée avec lui et refaite à l'ouverture du fichier
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        const int layer = s->doc().active();
        QVERIFY(s->doc().layer(layer).smart);
        modal([&](QDialog* dlg) { choose(dlg, QStringLiteral("Contour lumineux")); });
        cmd("filter.filterGallery")->trigger();
        const img::Layer& smart = s->doc().layer(layer);
        QCOMPARE(smart.smart->filters.size(), size_t(1));
        QCOMPARE(QString::fromStdString(smart.smart->filters[0].name), QStringLiteral("Galerie de filtres"));
        const auto& values = smart.smart->filters[0].values;
        QVERIFY(std::any_of(values.begin(), values.end(), [](const std::string& v) { return v.starts_with("l:") && v.find("glowingEdges") != std::string::npos; }));
        const QImage glowing = s->render();
        QVERIFY(glowing != before);
        const QString saved = dir.filePath(QStringLiteral("galerie.imagine"));
        QVERIFY(w.writeFile(canvas, saved));
        QVERIFY(w.openFile(saved));
        Session* reopened = w.currentSession();
        QVERIFY(reopened != s);
        QCOMPARE(reopened->render(), glowing);
        reopened->markSaved(saved);
        QSettings().remove(QStringLiteral("filter/gallery"));
        if (const QString dirPath = qEnvironmentVariable("IMAGINE_CAPTURES"); !dirPath.isEmpty()) {
            modal([&](QDialog* dlg) {
                QTest::qWait(400);
                dlg->grab().save(dirPath + QStringLiteral("/galerie-de-filtres.png"));
            }, false);
            cmd("filter.filterGallery")->trigger();
        }
    }

    void smartFilters()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        Session* s = canvas->session();
        const auto label = [](Session* x) { return x->history().label(x->history().index()); };
        s->editLayers(
            [](img::Document& d) {
                const int i = d.addLayer("Rouge");
                d.layer(i).pixels.fillRect({10, 10, 20, 12}, {255, 0, 0, 255});
                return true;
            },
            QStringLiteral("Test"));
        const auto active = [&]() -> const img::Layer& { return *s->doc().activeLayer(); };
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        const auto modal = [&](std::function<void(QDialog*)> set, bool ok = true) {
            QTimer::singleShot(0, &w, [set, ok] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    if (set) set(dlg);
                    if (ok) dlg->accept();
                    else dlg->reject();
                }
            });
        };
        const auto radius = [](double r) { return [r](QDialog* dlg) { dlg->findChild<QDoubleSpinBox*>()->setValue(r); }; };
        QVERIFY(!cmd("layer.smartFilter.clearSmartFilters")->isEnabled());
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        QVERIFY(active().smart);
        const QImage plain = s->render();
        const int layer = s->doc().active();

        // Sur un objet dynamique, les filtres du menu Filtre sont actifs (des filtres dynamiques) ; les réglages non
        QVERIFY(cmd("filter.blur.gaussianBlur")->isEnabled() && cmd("filter.render.clouds")->isEnabled());
        QVERIFY(!cmd("filter.blur.lensBlur")->isEnabled() && !cmd("image.adjustments.invert")->isEnabled());

        // Annulé : rien ne change
        modal(radius(3), false);
        cmd("filter.blur.gaussianBlur")->trigger();
        QVERIFY(active().smart->filters.empty());
        QCOMPARE(s->render(), plain);

        // Flou gaussien : un filtre dynamique avec ses réglages et un masque filtrant blanc
        QSettings().setValue(QStringLiteral("filter/gaussianRadius"), 1.0);
        modal(radius(3));
        cmd("filter.blur.gaussianBlur")->trigger();
        QCOMPARE(label(s), QStringLiteral("Flou gaussien"));
        QCOMPARE(active().smart->filters.size(), size_t(1));
        const img::SmartFilter first = active().smart->filters[0];
        QCOMPARE(QString::fromStdString(first.name), QStringLiteral("Flou gaussien"));
        QCOMPARE(QString::fromStdString(first.command), QStringLiteral("filter.blur.gaussianBlur"));
        const auto hasValue = [](const std::vector<std::string>& values, const char* v) { return std::find(values.begin(), values.end(), v) != values.end(); };
        QVERIFY(hasValue(first.values, "s:3"));
        QVERIFY(active().smart->filterMask && active().smart->filterMask->value(0, 0) == 255);
        QVERIFY(active().pixelAt(9, 15).a > 0 && active().pixelAt(9, 15).a < 255); // le bord flou
        const QImage blurred = s->render();
        QVERIFY(blurred != plain);
        QVERIFY(cmd("layer.smartFilter.clearSmartFilters")->isEnabled() && cmd("layer.smartFilter.deleteFilterMask")->isEnabled());

        // Panneau Calques : « Filtres dynamiques » puis le filtre, sous le calque
        auto* panel = w.findChild<LayersPanel*>();
        QVERIFY(panel);
        auto* list = panel->findChild<QListWidget*>();
        QVERIFY(list);
        QCoreApplication::processEvents(); // la liste est refaite après l'événement
        QStringList rows;
        for (int r = 0; r < list->count(); ++r) rows << list->item(r)->text();
        const qsizetype head = rows.indexOf(QStringLiteral("Filtres dynamiques"));
        QVERIFY(head > 0 && rows.value(head - 1) == QStringLiteral("Rouge") && rows.value(head + 1) == QStringLiteral("Flou gaussien"));

        // Filtre › Dernier filtre : un deuxième filtre, avec les mêmes réglages
        QVERIFY(cmd("filter.lastFilter")->isEnabled());
        cmd("filter.lastFilter")->trigger();
        QCOMPARE(active().smart->filters.size(), size_t(2));
        QVERIFY(active().smart->filters[1].values == first.values);
        s->undo();
        QCOMPARE(active().smart->filters.size(), size_t(1));
        QCOMPARE(s->render(), blurred);

        // Options de fusion : 50 %, l'image entre les deux
        modal([](QDialog* dlg) {
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Options de fusion (Flou gaussien)"));
            dlg->findChild<QSpinBox*>(QStringLiteral("smartFilterOpacity"))->setValue(50);
        });
        cmd("layer.smartFilter.blendingOptions")->trigger();
        QCOMPARE(active().smart->filters[0].opacity, uint8_t(128));
        const QImage half = s->render();
        QVERIFY(half != blurred && half != plain);
        s->undo();
        QCOMPARE(s->render(), blurred);

        // Désactiver les filtres dynamiques, puis les activer
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QVERIFY(!active().smart->filtersEnabled);
        QCOMPARE(s->render(), plain);
        QCOMPARE(cmd("layer.smartFilter.disableSmartFilters")->text(), QStringLiteral("Activer les filtres dynamiques"));
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(s->render(), blurred);

        // Masque filtrant : peint en noir, le filtre ne s'applique plus ; désactivé, il revient
        s->setEditingFilterMask(true);
        QVERIFY(s->editingFilterMask() && s->editingMask() && !s->smartFilterTarget());
        s->paintTarget()->pixels.fillRect({0, 0, 60, 40}, {0, 0, 0, 255});
        s->commit(QStringLiteral("Pinceau"));
        QCOMPARE(active().smart->filterMask->value(9, 15), uint8_t(0));
        QCOMPARE(s->render(), plain);
        s->setEditingFilterMask(false);
        cmd("layer.smartFilter.disableFilterMask")->trigger();
        QVERIFY(!active().smart->filterMask->enabled);
        QCOMPARE(s->render(), blurred);
        QCOMPARE(cmd("layer.smartFilter.disableFilterMask")->text(), QStringLiteral("Activer le masque filtrant"));
        cmd("layer.smartFilter.deleteFilterMask")->trigger();
        QVERIFY(!active().smart->filterMask && !cmd("layer.smartFilter.deleteFilterMask")->isEnabled());
        QCOMPARE(s->render(), blurred);

        // Le filtre suit une transformation de l'objet
        {
            TransformState t;
            t.box = QRectF(10, 10, 20, 12);
            t.x = 10;
            t.y = 10;
            t.scaleX = t.scaleY = 1;
            t.x = 15; // déplacé de 5 px
            QVERIFY(canvas->repeatTransform(t));
            QVERIFY(active().smart->filters.size() == 1 && active().pixelAt(14, 15).a > 0 && active().pixelAt(14, 15).a < 255);
            s->undo();
            QCOMPARE(s->render(), blurred);
        }

        // Enregistrement : le filtre est relu, son calcul reconstruit sans toucher aux réglages retenus
        QSettings().setValue(QStringLiteral("filter/gaussianRadius"), 7.0);
        const QString saved = dir.filePath(QStringLiteral("filtres.imagine"));
        QVERIFY(w.writeFile(canvas, saved));
        QVERIFY(w.openFile(saved));
        Session* reopened = w.currentSession();
        QVERIFY(reopened != s);
        const img::Layer& back = reopened->doc().layer(layer);
        QVERIFY(back.smart && back.smart->filters.size() == 1 && back.smart->filters[0].fn);
        QCOMPARE(back.smart->filters[0].values, first.values);
        QCOMPARE(QSettings().value(QStringLiteral("filter/gaussianRadius")).toDouble(), 7.0);
        QCOMPARE(reopened->render(), blurred);
        // Rendu refait par le calcul reconstruit : même image
        reopened->setActiveLayer(layer);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QVERIFY(reopened->render() != blurred);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(reopened->render(), blurred);
        reopened->markSaved(saved);
        cmd("file.close")->trigger();
        QCOMPARE(w.currentSession(), s);

        // Modifier le filtre dynamique (double-clic) : la boîte reprend son rayon, un autre remplace le filtre
        modal([](QDialog* dlg) {
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>()->value(), 3.0);
            dlg->findChild<QDoubleSpinBox*>()->setValue(1);
        });
        w.editSmartFilter(layer, 0);
        QCOMPARE(label(s), QStringLiteral("Modifier le filtre dynamique"));
        QCOMPARE(active().smart->filters.size(), size_t(1));
        QVERIFY(hasValue(active().smart->filters[0].values, "s:1"));
        QVERIFY(s->render() != blurred);
        s->undo();
        QCOMPARE(s->render(), blurred);

        // Nuages : sans boîte, sa graine est gardée ; la relecture donne la même image
        cmd("filter.render.clouds")->trigger();
        QCOMPARE(active().smart->filters.size(), size_t(2));
        QVERIFY(std::any_of(active().smart->filters[1].values.begin(), active().smart->filters[1].values.end(),
                            [](const std::string& v) { return v.starts_with("x:seed="); }));
        const QImage clouds = s->render();
        const QString saved2 = dir.filePath(QStringLiteral("nuages.imagine"));
        QVERIFY(w.writeFile(canvas, saved2));
        QVERIFY(w.openFile(saved2));
        Session* again = w.currentSession();
        again->setActiveLayer(layer);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(again->render(), clouds);
        again->markSaved(saved2);
        cmd("file.close")->trigger();
        QCOMPARE(w.currentSession(), s);

        // Menu du filtre (clic droit) : Supprimer le filtre dynamique ; Effacer les filtres dynamiques
        panel->menuChoice_ = 3;
        panel->openSmartFilterMenu(layer, -11);
        QCOMPARE(label(s), QStringLiteral("Supprimer le filtre dynamique"));
        QCOMPARE(active().smart->filters.size(), size_t(1));
        QCOMPARE(s->render(), blurred);
        cmd("layer.smartFilter.clearSmartFilters")->trigger();
        QVERIFY(active().smart->filters.empty() && !active().smart->filterMask);
        QCOMPARE(s->render(), plain);
        QVERIFY(!cmd("layer.smartFilter.clearSmartFilters")->isEnabled());

        // Une sélection devient le masque filtrant du premier filtre
        s->combineSelection(img::Mask::rect(60, 40, {0, 0, 20, 40}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        modal(radius(3));
        cmd("filter.blur.gaussianBlur")->trigger();
        QCOMPARE(active().smart->filterMask->value(5, 5), uint8_t(255));
        QCOMPARE(active().smart->filterMask->value(40, 5), uint8_t(0));
        QCOMPARE(active().pixelAt(30, 15), (img::Rgba8{0, 0, 0, 0})); // à droite, hors du masque : bord net
        QVERIFY(active().pixelAt(9, 15).a > 0);
        QCoreApplication::processEvents();
        if (const QString dirPath = qEnvironmentVariable("IMAGINE_CAPTURES"); !dirPath.isEmpty())
            w.grab().save(dirPath + QStringLiteral("/filtres-dynamiques.png"));
    }

    void smartObjects()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        Session* s = canvas->session();
        const auto label = [](Session* x) { return x->history().label(x->history().index()); };
        s->editLayers(
            [](img::Document& d) {
                const int i = d.addLayer("Rouge");
                d.layer(i).pixels.fillRect({10, 10, 8, 6}, {255, 0, 0, 255});
                return true;
            },
            QStringLiteral("Test"));
        const auto active = [&]() -> const img::Layer& { return *s->doc().activeLayer(); };
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        QVERIFY(cmd("layer.smartObjects.convertToSmartObject")->isEnabled() && cmd("filter.convertForSmartFilters")->isEnabled());
        QVERIFY(!cmd("layer.smartObjects.editContents")->isEnabled() && !cmd("layer.smartObjects.stackMode.mean")->isEnabled());

        // Convertir en objet dynamique : même image, le calque n'est plus modifiable directement
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        QVERIFY(active().smart);
        QCOMPARE(label(s), QStringLiteral("Convertir en objet dynamique"));
        QCOMPARE(active().pixelAt(12, 12), (img::Rgba8{255, 0, 0, 255}));
        QVERIFY(cmd("layer.smartObjects.editContents")->isEnabled() && !cmd("filter.convertForSmartFilters")->isEnabled());
        QVERIFY(!cmd("image.adjustments.invert")->isEnabled());
        QVERIFY(cmd("layer.smartObjects.stackMode.none")->isChecked());
        QVERIFY(!cmd("layer.smartObjects.updateModifiedContent")->isEnabled() && cmd("layer.smartObjects.convertToLinked")->isEnabled());
        auto* file = w.findChild<QLabel*>(QStringLiteral("propertiesSmartFile"));
        QVERIFY(file && file->text() == QStringLiteral("Rouge.imagine"));

        // Transformation manuelle sans perte : doublé puis réduit de moitié, l'objet revient au pixel près
        const QImage before = s->render();
        {
            TransformState t;
            t.box = QRectF(0, 0, 10, 10);
            t.x = t.y = 5;
            t.scaleX = t.scaleY = 2;
            QVERIFY(canvas->repeatTransform(t));
            QCOMPARE(img::contentBounds(active()).w, 16);
            t.scaleX = t.scaleY = 0.5;
            QVERIFY(canvas->repeatTransform(t));
            QVERIFY(img::smartTransformIsIdentity(active()));
            QCOMPARE(s->render(), before);
        }

        // Modifier le contenu : le contenu s'ouvre dans un onglet ; l'enregistrer met l'objet à jour
        const qsizetype views = w.findChildren<CanvasWidget*>().size();
        cmd("layer.smartObjects.editContents")->trigger();
        QCOMPARE(w.findChildren<CanvasWidget*>().size(), views + 1);
        Session* child = w.currentSession();
        QVERIFY(child != s && child->smartParent() == s && child->title() == QStringLiteral("Rouge.imagine"));
        cmd("image.adjustments.invert")->trigger();
        QVERIFY(child->isModified());
        cmd("file.save")->trigger();
        QVERIFY(!child->isModified());
        QCOMPARE(label(s), QStringLiteral("Mettre à jour les objets dynamiques"));
        QCOMPARE(active().pixelAt(12, 12), (img::Rgba8{0, 255, 255, 255}));
        cmd("file.close")->trigger();
        QCOMPARE(w.currentSession(), s);

        // Mode d'empilement : coché selon l'objet
        cmd("layer.smartObjects.stackMode.maximum")->trigger();
        QVERIFY(active().smart->stackMode == img::StackStat::Maximum && cmd("layer.smartObjects.stackMode.maximum")->isChecked());
        QCOMPARE(label(s), QStringLiteral("Mode d'empilement"));
        cmd("layer.smartObjects.stackMode.none")->trigger();
        QVERIFY(!active().smart->stackMode && cmd("layer.smartObjects.stackMode.none")->isChecked());

        // Nouvel objet dynamique par Copier : un contenu à lui
        const uint64_t id = active().smart->contentsId;
        cmd("layer.smartObjects.newSmartObjectViaCopy")->trigger();
        QVERIFY(active().smart && active().smart->contentsId != id && active().name == "Rouge copie");

        // Exporter le contenu, puis Remplacer le contenu par une image verte : même centre
        const QString exported = dir.filePath(QStringLiteral("contenu.png"));
        w.exportSmartContents(exported);
        QCOMPARE(QImage(exported).size(), QSize(8, 6));
        QImage green(4, 4, QImage::Format_RGB32);
        green.fill(Qt::green);
        QVERIFY(green.save(dir.filePath(QStringLiteral("vert.png"))));
        w.replaceSmartContents(dir.filePath(QStringLiteral("vert.png")));
        QCOMPARE(label(s), QStringLiteral("Remplacer le contenu"));
        QCOMPARE(img::contentBounds(active()), (img::Rect{12, 11, 4, 4}));
        QCOMPARE(active().pixelAt(13, 12).g, uint8_t(255));

        // Convertir en objet lié, puis le fichier change : Mettre à jour le contenu modifié le relit
        const QString linkPath = dir.filePath(QStringLiteral("lien.png"));
        w.convertToLinked(linkPath);
        QVERIFY(!active().smart->linkedPath.empty() && QFileInfo::exists(linkPath));
        QVERIFY(cmd("layer.smartObjects.updateModifiedContent")->isEnabled() && cmd("layer.smartObjects.embedAllLinked")->isEnabled());
        QImage blue(4, 4, QImage::Format_RGB32);
        blue.fill(Qt::blue);
        QVERIFY(blue.save(linkPath));
        cmd("layer.smartObjects.updateModifiedContent")->trigger();
        QCOMPARE(active().pixelAt(13, 12).b, uint8_t(255));
        QCOMPARE(file->isVisible() ? w.findChild<QLabel*>(QStringLiteral("propertiesSmartFile"))->text() : linkPath, linkPath);
        // Etat du lien : à jour, modifié (le retour dans l'application le met à jour), manquant ; filtre du panneau Calques
        auto* panel = w.findChild<LayersPanel*>();
        QVERIFY(panel);
        QCOMPARE(linkState(*active().smart), LinkState::UpToDate);
        panel->setFilterOn(true);
        panel->setFilter(LayersPanel::Filter::SmartObject);
        QVERIFY(panel->smartButton(0)->isEnabled() && !panel->smartButton(4)->isEnabled());
        panel->smartButton(0)->setChecked(true);
        auto* list = panel->findChild<QListWidget*>();
        QVERIFY(list);
        QCOMPARE(list->count(), 1);
        panel->smartButton(0)->setChecked(false);
        panel->smartButton(3)->setChecked(true);
        QCOMPARE(list->count(), 1); // l'objet incorporé « Rouge »
        panel->smartButton(3)->setChecked(false);
        panel->setFilterOn(false);
        QTest::qWait(20);
        QImage white(4, 4, QImage::Format_RGB32);
        white.fill(Qt::white);
        QVERIFY(white.save(linkPath));
        {
            QFile f(linkPath);
            QVERIFY(f.open(QIODevice::ReadWrite) && f.setFileTime(QDateTime::currentDateTime().addSecs(5), QFileDevice::FileModificationTime));
        }
        QCOMPARE(linkState(*active().smart), LinkState::Modified);
        w.updateModifiedLinks();
        QCOMPARE(linkState(*active().smart), LinkState::UpToDate);
        QCOMPARE(active().pixelAt(13, 12), (img::Rgba8{255, 255, 255, 255}));
        QCOMPARE(label(s), QStringLiteral("Mettre à jour le contenu modifié"));
        QVERIFY(QFile::rename(linkPath, linkPath + QStringLiteral(".bak")));
        QCOMPARE(linkState(*active().smart), LinkState::Missing);
        w.setStatusInfo(MainWindow::StatusInfo::SmartObjects);
        QCOMPARE(w.statusInfoText(), QStringLiteral("Objets dynamiques : 1 manquant(s), 0 modifié(s)"));
        QVERIFY(QFile::rename(linkPath + QStringLiteral(".bak"), linkPath));
        cmd("layer.smartObjects.convertToEmbedded")->trigger();
        QVERIFY(active().smart->linkedPath.empty() && !cmd("layer.smartObjects.embedAllLinked")->isEnabled());

        // Convertir en calques : un calque de pixels à la place de l'objet
        cmd("layer.smartObjects.convertToLayers")->trigger();
        QVERIFY(!active().smart && active().name == "Rouge copie" && active().pixelAt(13, 12).b == 255);
        s->undo();
        // Pixelliser
        cmd("layer.rasterize.smartObject")->trigger();
        QVERIFY(!active().smart);
        s->undo();
        QVERIFY(active().smart);

        // Enregistrement : l'objet est relu avec son contenu
        const QString saved = dir.filePath(QStringLiteral("objets.imagine"));
        QVERIFY(w.writeFile(canvas, saved));
        QVERIFY(w.openFile(saved));
        Session* reopened = w.currentSession();
        QVERIFY(reopened != s && reopened->doc().activeLayer()->smart && reopened->doc().activeLayer()->smart->contents->width() == 4);
        cmd("file.close")->trigger();
        QCOMPARE(w.currentSession(), s);

        // Importer et incorporer : centré, réduit pour tenir ; Echap retire l'objet, Entrée le garde
        QImage big(200, 100, QImage::Format_RGB32);
        big.fill(Qt::yellow);
        const QString bigPath = dir.filePath(QStringLiteral("grand.png"));
        QVERIFY(big.save(bigPath));
        const int count = s->doc().layerCount();
        w.placeFile(false, bigPath);
        QVERIFY(canvas->isTransforming() && s->doc().layerCount() == count + 1);
        canvas->cancelTransform();
        QCOMPARE(s->doc().layerCount(), count);
        w.placeFile(false, bigPath);
        canvas->commitTransform();
        QCOMPARE(s->doc().layerCount(), count + 1);
        QVERIFY(active().smart && active().name == "grand");
        // 200 × 100 réduit à 30 % : 60 × 30, centré (le bord adouci peut déborder d'un pixel)
        QVERIFY(img::contentBounds(active()).x == 0 && std::abs(img::contentBounds(active()).w - 60) <= 1);
        QVERIFY(std::abs(img::contentBounds(active()).y - 5) <= 1 && std::abs(img::contentBounds(active()).h - 30) <= 1);
        // Importer et lier : l'objet est lié au fichier
        w.placeFile(true, bigPath);
        canvas->commitTransform();
        QVERIFY(active().smart && active().smart->linkedPath == QFileInfo(bigPath).absoluteFilePath().toStdString());
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/objets-dynamiques.png"));
        }
        // Enregistrer le fichier lié met à jour l'objet dans les documents ouverts
        w.openFile(bigPath);
        cmd("image.adjustments.invert")->trigger();
        cmd("file.save")->trigger();
        QVERIFY(w.currentSession() != s);
        QCOMPARE(active().pixelAt(30, 20).b, uint8_t(255)); // le jaune inversé : bleu
        cmd("file.close")->trigger();

        // Ouvrir en tant qu'objet dynamique : un document de la taille du fichier, un seul calque, l'objet
        w.openAsSmartObject(bigPath);
        Session* opened = w.currentSession();
        QVERIFY(opened != s && opened->doc().width() == 200 && opened->doc().layerCount() == 1);
        QVERIFY(opened->doc().layer(0).smart && opened->doc().layer(0).name == "grand" && opened->title() == QStringLiteral("grand-1"));
        opened->markSaved({});
        cmd("file.close")->trigger();
        s->markSaved({});
    }

    void layerComps()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        auto* panel = w.findChild<LayerCompsPanel*>();
        QVERIFY(panel);
        QCOMPARE(panel->list()->count(), 1); // Dernier état du document
        QVERIFY(!w.command(QStringLiteral("file.export.layerCompsToFiles"))->isEnabled());
        s->newLayer(QStringLiteral("Rouge"), 0, img::BlendMode::Normal, 100, false, std::nullopt);
        const int red = d.active();
        d.layer(red).pixels.fillRect({10, 10, 20, 20}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 200, 100));
        s->commit(QStringLiteral("Remplir"));
        const auto accept = [&](std::function<void(QDialog*)> set = {}) {
            QTimer::singleShot(0, &w, [set] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    if (set) set(dlg);
                    dlg->accept();
                }
            });
        };
        // Créer une composition de calques : la boîte, le nom proposé
        accept([](QDialog* dlg) {
            QCOMPARE(dlg->objectName(), QStringLiteral("layerCompOptionsDialog"));
            QCOMPARE(dlg->findChild<QLineEdit*>(QStringLiteral("compName"))->text(), QStringLiteral("Composition de calques 1"));
            dlg->findChild<QPlainTextEdit*>(QStringLiteral("compComment"))->setPlainText(QStringLiteral("visible"));
        });
        panel->findChild<QToolButton*>(QStringLiteral("compNew"))->click();
        QCOMPARE(d.comps.list.size(), size_t(1));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Nouvelle composition de calques"));
        QCOMPARE(panel->list()->count(), 2);
        QVERIFY(w.command(QStringLiteral("file.export.layerCompsToFiles"))->isEnabled());
        // Deuxième disposition : le calque caché et déplacé
        s->setLayerVisible(red, false);
        d.moveLayerBy(red, 50, 0);
        s->commit(QStringLiteral("Déplacer"));
        accept();
        panel->newComp();
        QCOMPARE(d.comps.list.size(), size_t(2));
        // Appliquer la précédente (boucle), puis la suivante
        panel->findChild<QToolButton*>(QStringLiteral("compPrevious"))->click();
        QVERIFY(d.layer(red).visible);
        QCOMPARE(img::contentBounds(d.layer(red)).x, 10);
        QCOMPARE(d.comps.lastApplied, d.comps.list[0].id);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Appliquer la composition de calques"));
        panel->findChild<QToolButton*>(QStringLiteral("compNext"))->click();
        QVERIFY(!d.layer(red).visible);
        QCOMPARE(img::contentBounds(d.layer(red)).x, 60);
        // La case de gauche d'une ligne applique sa composition
        QListWidget* list = panel->list();
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualItemRect(list->item(1)).center() - QPoint(list->visualItemRect(list->item(1)).width() / 2 - 8, 0));
        QVERIFY(d.layer(red).visible);
        QCOMPARE(d.comps.lastApplied, d.comps.list[0].id);
        // Annuler : la composition suivante revient
        s->undo();
        QVERIFY(!d.layer(red).visible);
        // Mettre à jour la visibilité de la composition choisie
        list->setCurrentRow(1);
        s->setLayerVisible(red, true);
        panel->findChild<QToolButton*>(QStringLiteral("compUpdateVisibility"))->click();
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Mettre à jour la visibilité"));

        // Compositions de calques vers fichiers : un PNG par composition, rang et commentaire dans le nom
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const uint32_t applied = d.comps.lastApplied;
        const bool shown = d.layer(red).visible;
        QTimer closer;
        connect(&closer, &QTimer::timeout, &w, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        closer.start(20);
        accept([&](QDialog* dlg) {
            QCOMPARE(dlg->objectName(), QStringLiteral("layerCompsToFilesDialog"));
            dlg->findChild<QLineEdit*>(QStringLiteral("compsDir"))->setText(dir.path());
            dlg->findChild<QLineEdit*>(QStringLiteral("compsPrefix"))->setText(QStringLiteral("doc"));
            auto* type = dlg->findChild<QComboBox*>(QStringLiteral("compsType"));
            type->setCurrentIndex(type->findData(QStringLiteral("png")));
        });
        w.command(QStringLiteral("file.export.layerCompsToFiles"))->trigger();
        closer.stop();
        const QImage first(dir.filePath(QStringLiteral("doc_0000_Composition-de-calques-1_visible.png")));
        const QImage second(dir.filePath(QStringLiteral("doc_0001_Composition-de-calques-2.png")));
        QCOMPARE(first.size(), QSize(200, 100));
        QCOMPARE(first.pixelColor(15, 15), QColor(Qt::red));
        QCOMPARE(second.pixelColor(15, 15), QColor(Qt::white)); // calque caché dans la deuxième
        // Le document ouvert n'a pas changé
        QCOMPARE(d.comps.lastApplied, applied);
        QCOMPARE(d.layer(red).visible, shown);
        // Supprimer
        list->setCurrentRow(2);
        panel->findChild<QToolButton*>(QStringLiteral("compDelete"))->click();
        QCOMPARE(d.comps.list.size(), size_t(1));
    }

    void artboardExport()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        QVERIFY(!w.command(QStringLiteral("file.export.artboardsToFiles"))->isEnabled()); // pas de plan
        QVERIFY(!w.command(QStringLiteral("file.export.artboardsToPdf"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("view.fitArtboardOnScreen"))->isEnabled());
        // Deux plans, le second au-dessus et noir
        const auto run = [&](const char* id, std::function<void(QDialog*)> set = {}) {
            QTimer::singleShot(0, &w, [set] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    if (set) set(dlg);
                    dlg->accept();
                }
            });
            w.command(QLatin1String(id))->trigger();
        };
        run("layer.new.artboard");
        run("layer.new.artboard", [](QDialog* dlg) {
            dlg->findChild<QComboBox*>(QStringLiteral("artboardDialogBackground"))->setCurrentIndex(1); // Noir
        });
        QVERIFY(w.command(QStringLiteral("file.export.artboardsToFiles"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("view.fitArtboardOnScreen"))->isEnabled());
        // Affichage › Ajuster le plan de travail à l'écran : le plan actif (le second, à droite) au centre de la vue
        w.command(QStringLiteral("view.fitArtboardOnScreen"))->trigger();
        const img::Rect r = d.layer(d.active()).artboard->rect;
        const QPointF centre = canvas->fromDoc(QPointF(r.x + r.w / 2.0, r.y + r.h / 2.0));
        // (à quelques pixels près : la hauteur de la vue peut changer après le zoom)
        QVERIFY(std::abs(centre.x() - canvas->width() / 2.0) < 10 && std::abs(centre.y() - canvas->height() / 2.0) < 10);
        QVERIFY(canvas->zoom() > 4); // le plan de 200 × 100 remplit la vue

        // Repères de plan de travail : un repère dans le second plan (300..500), un hors des plans
        s->setGuides({{true, 350, {}}, {true, 250, {}}}, QStringLiteral("Repères"));
        QVERIFY(canvas->guideShown(d.guides[0]) && canvas->guideShown(d.guides[1]));
        w.command(QStringLiteral("view.show.artboardGuides"))->setChecked(false);
        QVERIFY(!canvas->guideShown(d.guides[0]) && canvas->guideShown(d.guides[1]));
        w.command(QStringLiteral("view.show.canvasGuides"))->setChecked(false);
        QVERIFY(!canvas->guideShown(d.guides[1]));
        w.command(QStringLiteral("view.show.all"))->trigger();
        QVERIFY(canvas->guideShown(d.guides[0]) && canvas->guideShown(d.guides[1]));
        // Effacer les repères du plan de travail sélectionné
        QVERIFY(w.command(QStringLiteral("view.clearSelectedArtboardGuides"))->isEnabled());
        w.command(QStringLiteral("view.clearSelectedArtboardGuides"))->trigger();
        QCOMPARE(d.guides.size(), size_t(1));
        QCOMPARE(d.guides[0].position, 250.0);
        QVERIFY(!w.command(QStringLiteral("view.clearSelectedArtboardGuides"))->isEnabled());

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // Le message de fin de l'export se ferme tout seul
        QTimer closer;
        connect(&closer, &QTimer::timeout, &w, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        closer.start(20);
        // Plans de travail vers fichiers… : PNG-24, un fichier par plan, « <préfixe><nom> » avec des tirets
        run("file.export.artboardsToFiles", [&](QDialog* dlg) {
            QCOMPARE(dlg->objectName(), QStringLiteral("artboardsToFilesDialog"));
            dlg->findChild<QLineEdit*>(QStringLiteral("artboardsDir"))->setText(dir.path());
            dlg->findChild<QLineEdit*>(QStringLiteral("artboardsPrefix"))->setText(QStringLiteral("doc_"));
            auto* type = dlg->findChild<QComboBox*>(QStringLiteral("artboardsType"));
            type->setCurrentIndex(type->findData(QStringLiteral("png")));
            dlg->findChild<QCheckBox*>(QStringLiteral("artboardsSelected"))->setChecked(false);
            dlg->findChild<QRadioButton*>(QStringLiteral("artboardsContentOnly"))->setChecked(true);
        });
        const QImage first(dir.filePath(QStringLiteral("doc_Plan-de-travail-1.png")));
        const QImage second(dir.filePath(QStringLiteral("doc_Plan-de-travail-2.png")));
        QCOMPARE(first.size(), QSize(200, 100));
        QCOMPARE(first.pixelColor(10, 10), QColor(Qt::white));
        QCOMPARE(second.pixelColor(10, 10), QColor(Qt::black));
        // Exporter les plans de travail sélectionnés, sans l'arrière-plan, avec le nom du plan
        run("file.export.artboardsToFiles", [&](QDialog* dlg) {
            dlg->findChild<QLineEdit*>(QStringLiteral("artboardsDir"))->setText(dir.path());
            dlg->findChild<QLineEdit*>(QStringLiteral("artboardsPrefix"))->setText(QStringLiteral("sel_"));
            dlg->findChild<QCheckBox*>(QStringLiteral("artboardsSelected"))->setChecked(true);
            dlg->findChild<QCheckBox*>(QStringLiteral("artboardsBackground"))->setChecked(false);
            dlg->findChild<QCheckBox*>(QStringLiteral("artboardsName"))->setChecked(true);
        });
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("sel_Plan-de-travail-1.png"))));
        const QImage named(dir.filePath(QStringLiteral("sel_Plan-de-travail-2.png")));
        QCOMPARE(named.size(), QSize(200 + 2 * 15, 100 + 2 * 15)); // bordure de (200 + 100) / 20 px
        QCOMPARE(named.pixelColor(2, named.height() - 2), QColor(Qt::white)); // extension blanche
        QCOMPARE(named.pixelColor(20, 20), QColor(Qt::black)); // fond noir gardé
        // Plans de travail vers PDF… : un document à plusieurs pages, puis un par plan
        run("file.export.artboardsToPdf", [&](QDialog* dlg) {
            QCOMPARE(dlg->objectName(), QStringLiteral("artboardsToPdfDialog"));
            dlg->findChild<QLineEdit*>(QStringLiteral("artboardsDir"))->setText(dir.path());
            dlg->findChild<QLineEdit*>(QStringLiteral("artboardsPrefix"))->setText(QStringLiteral("livre"));
            dlg->findChild<QCheckBox*>(QStringLiteral("artboardsSelected"))->setChecked(false);
            dlg->findChild<QRadioButton*>(QStringLiteral("artboardsMultiPage"))->setChecked(true);
        });
        QFile pdf(dir.filePath(QStringLiteral("livre.pdf")));
        QVERIFY(pdf.open(QIODevice::ReadOnly));
        const QByteArray bytes = pdf.readAll();
        QVERIFY(bytes.startsWith("%PDF") && bytes.contains("/Count 2") && bytes.contains("/DCTDecode"));
        run("file.export.artboardsToPdf", [&](QDialog* dlg) {
            dlg->findChild<QLineEdit*>(QStringLiteral("artboardsDir"))->setText(dir.path());
            dlg->findChild<QLineEdit*>(QStringLiteral("artboardsPrefix"))->setText(QStringLiteral("p "));
            dlg->findChild<QRadioButton*>(QStringLiteral("artboardsPerArtboard"))->setChecked(true);
            auto* enc = dlg->findChild<QComboBox*>(QStringLiteral("artboardsEncoding"));
            enc->setCurrentIndex(enc->findData(true)); // ZIP
        });
        QFile one(dir.filePath(QStringLiteral("p Plan de travail 1.pdf")));
        QVERIFY(one.open(QIODevice::ReadOnly));
        const QByteArray onePdf = one.readAll();
        QVERIFY(onePdf.contains("/Count 1") && onePdf.contains("/FlateDecode") && !onePdf.contains("/DCTDecode"));
        QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("p Plan de travail 2.pdf"))));
        closer.stop();
    }

    void artboardAndFrameCommands()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto label = [&] { return s->history().label(s->history().index()); };
        // Valide la boîte ouverte par la commande, après set (réglages)
        const auto run = [&](const char* id, std::function<void(QDialog*)> set = {}) {
            QTimer::singleShot(0, &w, [set] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    if (set) set(dlg);
                    dlg->accept();
                }
            });
            w.command(QLatin1String(id))->trigger();
        };
        QVERIFY(!w.command(QStringLiteral("view.show.artboardNames"))->isEnabled()); // pas de plan
        QVERIFY(!w.command(QStringLiteral("layer.frame.convert"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("layer.new.artboardFromGroup"))->isEnabled());

        // Calque › Nouveau › Plan de travail… : la taille du canevas à l'origine, puis à droite du premier
        run("layer.new.artboard");
        QCOMPARE(d.layerCount(), 2);
        QVERIFY(d.layer(1).artboard && d.layer(1).artboard->rect == (img::Rect{0, 0, 200, 100}));
        QCOMPARE(label(), QStringLiteral("Nouveau plan de travail"));
        QVERIFY(w.command(QStringLiteral("view.show.artboardNames"))->isEnabled());
        run("layer.new.artboard", [](QDialog* dlg) {
            dlg->findChild<QComboBox*>(QStringLiteral("artboardDialogPreset"))->setCurrentIndex(4); // Android 1080p
            dlg->findChild<QComboBox*>(QStringLiteral("artboardDialogBackground"))->setCurrentIndex(1); // Noir
        });
        const int second = d.active();
        QCOMPARE(d.layer(second).name, std::string("Plan de travail 2"));
        QVERIFY(d.layer(second).artboard->rect == (img::Rect{300, 0, 360, 640}) && d.layer(second).artboard->background == img::Artboard::Background::Black);
        QCOMPARE(d.width(), 660);
        s->undo();
        s->undo();
        QCOMPARE(d.layerCount(), 1);

        // Plan de travail d'après un groupe
        s->setActiveLayer(0);
        s->newLayer(QStringLiteral("Calque 1"), 0, img::BlendMode::Normal, 100, false, std::nullopt);
        const int px = d.active();
        d.layer(px).pixels.fillRect({20, 20, 40, 30}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 200, 100));
        s->commit(QStringLiteral("Remplir"));
        s->groupSelected(QStringLiteral("Groupe 1"), img::BlendMode::PassThrough, 100);
        QVERIFY(w.command(QStringLiteral("layer.new.artboardFromGroup"))->isEnabled());
        w.command(QStringLiteral("layer.new.artboardFromGroup"))->trigger();
        QVERIFY(d.activeLayer()->artboard && d.activeLayer()->artboard->rect == (img::Rect{20, 20, 40, 30}));
        QCOMPARE(label(), QStringLiteral("Plan de travail d'après un groupe"));
        s->undo();
        s->undo();

        // Cadre d'après des calques : le calque devient l'image d'un cadre de taille choisie
        s->setActiveLayer(px);
        run("layer.new.frameFromLayers", [](QDialog* dlg) { dlg->findChild<QDoubleSpinBox*>(QStringLiteral("frameWidth"))->setValue(20); });
        const int f = d.active();
        QVERIFY(d.layer(f).frame && img::frameContent(d, f) == px);
        QCOMPARE(d.layer(f).name, std::string("Cadre 1"));
        QCOMPARE(label(), QStringLiteral("Ajouter un cadre aux calques"));
        const auto cb = d.layer(f).vmask->path.controlBounds();
        QVERIFY(cb && (*cb)[0] == 30 && (*cb)[2] == 50);
        s->undo();

        // Convertir en cadre : un calque de forme devient un cadre vide de sa forme
        s->setActiveLayer(px);
        s->newShapeLayer(img::ellipseShape(100, 10, 50, 40), img::Rgba8{0, 0, 255, 255}, QStringLiteral("Ellipse"));
        QVERIFY(w.command(QStringLiteral("layer.frame.convert"))->isEnabled());
        run("layer.frame.convert");
        QVERIFY(d.activeLayer()->frame && !d.activeLayer()->shape);
        QCOMPARE(d.activeLayer()->name, std::string("Ellipse 1"));
        QCOMPARE(label(), QStringLiteral("Convertir en cadre"));

        // Affichage › Afficher › Noms des plans de travail
        QAction* names = w.command(QStringLiteral("view.show.artboardNames"));
        QVERIFY(names->isCheckable() && names->isChecked());
    }

    void artHistoryBrush()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true); // arrière-plan blanc : l'instantané d'ouverture
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 200, 100}, {0, 0, 255, 255});
        s->notifyPixels(QRect(0, 0, 200, 100));
        s->commit(QStringLiteral("Pinceau"));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        w.setTool(Tool::ArtHistoryBrush);
        QCOMPARE(w.tools().tool, Tool::ArtHistoryBrush);
        // Barre d'options : Style (dix styles, les deux « long » bouclés grisés), Zone 50 px
        auto* style = w.findChild<QComboBox*>(QStringLiteral("artStyle"));
        QVERIFY(style && style->isVisible() && style->count() == 10);
        QCOMPARE(style->currentText(), QStringLiteral("Serré court"));
        auto* model = qobject_cast<QStandardItemModel*>(style->model());
        QVERIFY(model && !model->item(7)->isEnabled() && model->item(6)->isEnabled());
        QCOMPARE(w.tools().artArea, 50);
        w.tools().artHistoryBrush.size = 20;
        w.tools().artHistoryBrush.hardness = 1;
        // Un trait horizontal : le blanc de l'instantané revient le long du trait
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(40, 50));
        for (int x = 45; x <= 160; x += 5) {
            QMouseEvent move(QEvent::MouseMove, QPointF(at(x, 50)), canvas->mapToGlobal(QPointF(at(x, 50))), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(canvas, &move);
        }
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(160, 50));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Forme d'historique artistique"));
        QVERIFY(d.layer(0).pixels.pixel(100, 50) == (img::Rgba8{255, 255, 255, 255}));
        QVERIFY(d.layer(0).pixels.pixel(100, 10) == (img::Rgba8{0, 0, 255, 255}));
        // Tolérance élevée : seules les zones très différentes de la source sont peintes (gris presque blanc à
        // gauche : laissé ; bleu à droite : repeint)
        s->undo();
        d.layer(0).pixels.fillRect({0, 0, 100, 100}, {250, 250, 250, 255});
        s->notifyPixels(QRect(0, 0, 200, 100));
        s->commit(QStringLiteral("Pinceau"));
        w.tools().artTolerance = 50;
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(20, 50));
        for (int x = 25; x <= 180; x += 5) {
            QMouseEvent move(QEvent::MouseMove, QPointF(at(x, 50)), canvas->mapToGlobal(QPointF(at(x, 50))), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(canvas, &move);
        }
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(180, 50));
        QVERIFY(d.layer(0).pixels.pixel(50, 50) == (img::Rgba8{250, 250, 250, 255}));
        QVERIFY(d.layer(0).pixels.pixel(150, 50) == (img::Rgba8{255, 255, 255, 255}));
        w.tools().artTolerance = 0;
    }

    void backgroundEraserOnBackground()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        QVERIFY(s->doc().layer(0).background);
        w.setTool(Tool::BackgroundEraser);
        const QPoint p = canvas->fromDoc({100, 50}).toPoint();
        const int states = s->history().count();
        QTest::mousePress(canvas, Qt::LeftButton, {}, p);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, p);
        // L'arrière-plan devient « Calque 0 » dans le même état que le trait
        QVERIFY(!s->doc().layer(0).background);
        QCOMPARE(s->doc().layer(0).name, std::string("Calque 0"));
        QCOMPARE(s->doc().layer(0).pixels.pixel(100, 50).a, 0);
        QCOMPARE(s->history().count(), states + 1);
        s->undo();
        QVERIFY(s->doc().layer(0).background);
    }

    void redEyeTool()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({40, 40, 20, 20}, {240, 20, 20, 255});
        s->commit("Pinceau");
        w.setTool(Tool::RedEye);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({50, 50}).toPoint());
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Outil Œil rouge"));
        QVERIFY(s->doc().layer(0).pixels.pixel(50, 50).r < 150);
        // Pas de rouge près du clic (taille de pupille 1 : rayon de 8 px) : aucun état
        w.tools().redEye.pupil = 1;
        const int states = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({5, 5}).toPoint());
        QCOMPARE(s->history().count(), states);
        // Un rectangle tracé autour de l'œil : la recherche couvre tout le rectangle (Photoshop)
        s->doc().layer(0).pixels.fillRect({5, 70, 20, 20}, {240, 20, 20, 255});
        s->commit("Pinceau");
        QTest::mousePress(canvas, Qt::LeftButton, {}, canvas->fromDoc({2, 65}).toPoint());
        QTest::mouseMove(canvas, canvas->fromDoc({30, 80}).toPoint());
        QTest::mouseMove(canvas, canvas->fromDoc({30, 95}).toPoint());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->fromDoc({30, 95}).toPoint());
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Outil Œil rouge"));
        QVERIFY(s->doc().layer(0).pixels.pixel(15, 80).r < 150);
    }

    void ruler()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::Ruler);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](Qt::KeyboardModifiers mods, QPointF a, QPointF b) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(a.x(), a.y()));
            QTest::mouseMove(canvas, at(b.x(), b.y()));
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(b.x(), b.y()));
        };
        drag({}, {20, 50}, {180, 40});
        QVERIFY(canvas->ruler());
        // La ligne est gardée dans le document (et le fichier), hors de l'historique (règle de PhotoCraft)
        {
            QVERIFY(s->doc().ruler);
            QCOMPARE(s->doc().ruler->x2, canvas->ruler()->end.x());
            const std::vector<uint8_t> bytes = img::encodeDocument(s->doc());
            img::Document back(1, 1);
            std::string error;
            QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), back, error));
            QVERIFY(back.ruler && back.ruler->x1 == s->doc().ruler->x1 && !back.ruler->protractor);
            QCOMPARE(s->history().count(), 1); // pas d'état d'historique
            Session reopened(std::move(back), QStringLiteral("Ouvrir"));
            CanvasWidget view(&reopened, &w.tools());
            QVERIFY(view.ruler() && view.ruler()->start == canvas->ruler()->start);
        }
        auto* angle = w.findChild<QLabel*>(QStringLiteral("ruler4"));
        QVERIFY(angle && angle->text().startsWith(QStringLiteral("3.")));
        // « Utiliser l'échelle de mesure » : longueurs dans les unités de l'échelle
        s->doc().scale = {10, 1, "mm"};
        auto* l1 = w.findChild<QLabel*>(QStringLiteral("ruler5"));
        QVERIFY(l1->text().endsWith(QStringLiteral(" px")));
        w.findChild<QCheckBox*>(QStringLiteral("rulerUseScale"))->setChecked(true);
        QCOMPARE(l1->text(), QStringLiteral("%1 mm").arg(QString::number(std::hypot(160.0, 10.0) / 10, 'f', 2)));
        w.findChild<QCheckBox*>(QStringLiteral("rulerUseScale"))->setChecked(false);
        s->doc().scale = {};
        // Rapporteur : Alt depuis l'origine
        drag(Qt::AltModifier, {20, 50}, {20, 10});
        QVERIFY(canvas->ruler()->protractor);
        QVERIFY(!w.findChild<QLabel*>(QStringLiteral("ruler6"))->text().isEmpty());
        // Redresser l'arrière-plan : le document tourne puis est recadré, en un seul état
        const int states = s->history().count();
        QVERIFY(canvas->straightenLayer(false));
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Redresser le calque"));
        QVERIFY(s->doc().width() < 200 && s->doc().width() > 150);
        QVERIFY(!canvas->ruler());
        QVERIFY(!s->doc().ruler);
        s->undo();
        QCOMPARE(s->doc().width(), 200);
        // Un calque ordinaire tourne seul, la taille reste
        s->addLayer();
        s->doc().layer(1).pixels.fillRect({50, 40, 100, 20}, {255, 0, 0, 255});
        drag({}, {20, 50}, {180, 40});
        QVERIFY(canvas->straightenLayer(false));
        QCOMPARE(s->doc().width(), 200);
        QVERIFY(s->doc().layer(1).bounds().h > 20);
        // Un clic sans glisser efface la ligne
        drag({}, {20, 50}, {180, 40});
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(100, 80));
        QVERIFY(!canvas->ruler());
    }

    void longMenusScroll()
    {
        // Un menu plus haut que l'écran défile (flèches en haut et en bas) au lieu de dépasser, comme Photoshop
        const QString sheet = qApp->styleSheet();
        const auto restore = qScopeGuard([&] { qApp->setStyleSheet(sheet); });
        theme::apply(*qApp);
        QMenu menu;
        for (int i = 0; i < 300; ++i) menu.addAction(QStringLiteral("Commande %1").arg(i));
        QVERIFY(menu.style()->styleHint(QStyle::SH_Menu_Scrollable, nullptr, &menu));
        const QRect screen = QGuiApplication::primaryScreen()->availableGeometry();
        menu.popup(screen.topLeft());
        QVERIFY(QTest::qWaitForWindowExposed(&menu));
        QTRY_VERIFY2(menu.geometry().bottom() <= screen.bottom(),
                      qPrintable(QStringLiteral("%1,%2 %3x%4 écran %5").arg(menu.x()).arg(menu.y()).arg(menu.width())
                                     .arg(menu.height()).arg(screen.height())));
        // Changement de thème après l'ouverture (X11) : le menu reste dans l'écran
        QEvent theme(QEvent::StyleChange);
        QApplication::sendEvent(&menu, &theme);
        QVERIFY(menu.geometry().bottom() <= screen.bottom());
        QVERIFY(menu.height() > screen.height() / 2);
        QVERIFY(menu.width() < 400); // une seule colonne
        menu.close();
    }

    void beautyRetouchLayer()
    {
        const QString dir = QStringLiteral(IMAGINE_TEST_FIXTURES "/../../examples/plugins/beauty-retouch-c");
        QSettings().setValue(QStringLiteral("prefs/extraPluginsOn"), true);
        QSettings().setValue(QStringLiteral("prefs/extraPluginsFolder"), dir);
        const auto restore = qScopeGuard([] {
            QSettings().remove(QStringLiteral("prefs/extraPluginsOn"));
            QSettings().remove(QStringLiteral("prefs/extraPluginsFolder"));
            QSettings().remove(QStringLiteral("plugins/params/org.imagine.beauty-retouch"));
            img::plugin::registry::clear();
        });
        MainWindow w;
        Session* s = w.newDocument(40, 30, false)->session();
        img::Document& doc = s->doc();
        doc.layer(0).pixels.fillRect(doc.bounds(), {100, 75, 58, 128});
        const img::Rgba8 red{113, 70, 56, 128};
        doc.layer(0).pixels.fillRect({10, 12, 2, 2}, red);
        doc.layer(0).pixels.fillRect({24, 12, 2, 2}, red);
        doc.setSelection(img::Mask::rect(40, 30, {5, 5, 15, 20}));
        doc.layer(0).mask.emplace(210);
        s->commit(QStringLiteral("Portrait"));
        const int initial = s->history().index();
        const auto source = doc.layer(0).pixels;
        const QString id = QStringLiteral("org.imagine.beauty-retouch");
        QVERIFY(img::plugin::registry::get(id.toStdString()));
        auto run = [&](bool accept, bool neutral) {
            QTimer::singleShot(0, [=] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                const QList<QDoubleSpinBox*> tones{dlg->findChild<QDoubleSpinBox*>(QStringLiteral("plugin_lissage_fin")),
                                                   dlg->findChild<QDoubleSpinBox*>(QStringLiteral("plugin_lissage_moyen")),
                                                   dlg->findChild<QDoubleSpinBox*>(QStringLiteral("plugin_lissage_large"))};
                auto* redness = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("plugin_corriger_les_rougeurs"));
                QVERIFY(!tones.contains(nullptr) && redness);
                QVERIFY(dlg->findChild<QComboBox*>(QStringLiteral("plugin_affichage")));
                for (QDoubleSpinBox* tone : tones) tone->setValue(neutral ? 0 : 60);
                redness->setValue(neutral ? 0 : 100);
                if (accept) dlg->accept();
                else dlg->reject();
            });
            w.runPlugin(id);
        };
        run(false, false);
        run(true, true);
        QCOMPARE(doc.layerCount(), 1);
        QCOMPARE(s->history().index(), initial);
        QVERIFY(doc.layer(0).pixels.sameTiles(source));
        run(true, false);
        QCOMPARE(doc.layerCount(), 2);
        QCOMPARE(doc.active(), 1);
        QCOMPARE(s->history().index(), initial + 1);
        QVERIFY(doc.layer(0).pixels.sameTiles(source));
        QVERIFY(!doc.layer(0).visible && doc.layer(1).visible);
        QVERIFY(doc.layer(1).mask && doc.layer(1).mask->outside() == 210);
        const auto corrected = doc.layer(1).pixels.pixel(10, 12);
        QVERIFY(corrected.r < red.r && corrected.a == red.a);
        QCOMPARE(doc.layer(1).pixels.pixel(24, 12), red);
        const auto saved = img::encodeDocument(doc);
        img::Document reopened;
        std::string error;
        QVERIFY(img::decodeDocument(saved.data(), saved.size(), reopened, error));
        QCOMPARE(reopened.layerCount(), 2);
        QCOMPARE(reopened.layer(0).pixels.pixel(10, 12), red);
        QCOMPARE(reopened.layer(1).pixels.pixel(10, 12), corrected);
        s->undo();
        QCOMPARE(doc.layerCount(), 1);
        QVERIFY(doc.layer(0).visible);
        w.command(QStringLiteral("filter.lastFilter"))->trigger();
        QCOMPARE(doc.layerCount(), 2);
        QCOMPARE(doc.layer(1).pixels.pixel(10, 12), corrected);
        QVERIFY(doc.layer(0).pixels.sameTiles(source));
    }

    // Aperçu des modules externes : zone visible calculée à la résolution affichée, zoom, déplacement, séparateur
    void pluginPreview()
    {
        img::plugin::Error e;
        const auto plugin = img::plugin::registry::loadFile(IMAGINE_TEST_FIXTURES "/../../examples/plugins/beauty-retouch-c/beauty-retouch.wasm", {}, &e);
        QVERIFY2(plugin, e.message.c_str());
        const auto params = [](const char* text) { return *img::json::parse(text); };

        // Longueurs « px » à l'échelle de l'aperçu, jamais sous un minimum positif
        const auto bounded = img::plugin::Manifest::parse(
            R"({"id":"a","name":"A","kind":"filter","params":{"r":{"type":"int","min":2,"max":40,"default":8,"unit":"px"},"n":{"type":"int","min":1,"max":9,"default":3}}})", &e);
        QVERIFY(bounded);
        QCOMPARE(bounded->previewScale(params("{}"), 0.1), 0.25);
        QCOMPARE(bounded->previewScale(params(R"({"r":40})"), 0.1), 0.1);
        QCOMPARE(bounded->scaled(params(R"({"r":40,"n":3})"), 0.25).find("r")->toNumber(), 10.0);
        QCOMPARE(bounded->scaled(params(R"({"r":40,"n":3})"), 0.25).find("n")->toNumber(), 3.0);

        MainWindow w;
        Session* s = w.newDocument(3000, 2000, false)->session();
        img::Document& doc = s->doc();
        doc.layer(0).pixels.fillRect(doc.bounds(), {200, 150, 120, 255});
        doc.layer(0).pixels.fillRect({1000, 900, 40, 40}, {190, 142, 114, 255}); // plaque plus sombre
        doc.setSelection(img::Mask::rect(3000, 2000, {500, 0, 1500, 2000}));
        s->commit(QStringLiteral("Portrait"));
        const auto source = doc.layer(0).pixels;

        PluginPreview view(s, plugin);
        view.resize(620, 420);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const char* mask = R"({"affichage":"Masque de peau"})";
        view.setParams(params(mask));
        QTRY_VERIFY(view.settled());
        QVERIFY(!view.error());
        QCOMPARE(view.zoom(), 0.2);
        // Le masque de peau est blanc dans la sélection, l'image est intacte dehors et dans le document
        QCOMPARE(view.resultAt({1500, 1000}), QColor(255, 255, 255));
        QCOMPARE(view.resultAt({200, 1000}), QColor(200, 150, 120));
        QVERIFY(doc.layer(0).pixels.sameTiles(source));

        // Séparateur au milieu : avant à gauche, après à droite
        const auto at = [&](QPoint p) { return view.grab().toImage().pixelColor(p * view.devicePixelRatioF()); };
        QCOMPARE(at({250, 100}), QColor(200, 150, 120));
        QCOMPARE(at({360, 100}), QColor(255, 255, 255));
        const QPoint grip(310, 210);
        QTest::mousePress(&view, Qt::LeftButton, {}, grip);
        QTest::mouseMove(&view, QPoint(155, 210));
        QTest::mouseRelease(&view, Qt::LeftButton, {}, QPoint(155, 210));
        QCOMPARE(view.split(), 0.25);
        QCOMPARE(at({250, 100}), QColor(255, 255, 255));
        QTest::mouseDClick(&view, Qt::LeftButton, {}, QPoint(155, 100));
        QCOMPARE(view.split(), 0.5);
        view.setCompared(false);
        QCOMPARE(at({250, 100}), QColor(255, 255, 255));
        view.setEffectShown(false);
        QCOMPARE(at({360, 100}), QColor(200, 150, 120));
        view.setEffectShown(true);

        // À 100 %, l'aperçu rend les pixels qu'OK appliquera ; un déplacement calcule la nouvelle zone
        const char* smooth = R"({"lissage_large":100,"lissage_moyen":100,"rayon":10})";
        view.setParams(params(smooth));
        view.zoomTo(1);
        QTRY_VERIFY(view.settled());
        QTest::mousePress(&view, Qt::LeftButton, {}, QPoint(50, 50));
        QTest::mouseMove(&view, QPoint(530, 130));
        QTest::mouseRelease(&view, Qt::LeftButton, {}, QPoint(530, 130));
        QTRY_VERIFY(view.settled());
        auto error = std::make_shared<std::optional<img::plugin::Error>>();
        auto fn = pluginFilterFn(plugin, params(smooth), QSize(3000, 2000), error);
        img::Plane whole = doc.layer(0), cropped = doc.layer(0);
        makePluginFilter(s, fn, error, true)(whole, doc.bounds(), doc.selection());
        makePluginFilter(s, fn, error, true, plugin->manifest().overlap)(cropped, doc.bounds(), doc.selection());
        for (const QPoint p : {QPoint(1002, 920), QPoint(1020, 920), QPoint(995, 899), QPoint(1100, 920)}) {
            const auto px = whole.pixels.pixel(p.x(), p.y());
            QCOMPARE(view.resultAt(p), QColor(px.r, px.g, px.b));
            QCOMPARE(cropped.pixels.pixel(p.x(), p.y()), px); // sélection : même résultat sans calculer toute l'image
        }
        QVERIFY(whole.pixels.pixel(1002, 920) != source.pixel(1002, 920));

        // Fermer pendant un calcul est sans danger
        for (int i = 0; i < 5; ++i) {
            PluginPreview closing(s, plugin);
            closing.resize(600, 400);
            closing.show();
            closing.setParams(params(smooth));
            QCoreApplication::processEvents();
        }
    }

    void filterFactoryPlugins()
    {
        // Filtres Filter Factory dans le dossier supplémentaire : un .8bf avec boîte (catégorie « Essais »), un .8bf
        // sans boîte rangé dans la catégorie « Bruit » (sous-menu de Photoshop qui existe déjà), un .afs
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto write = [&](const QString& name, const std::vector<uint8_t>& bytes) {
            QFile f(dir.filePath(name));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<qint64>(bytes.size()));
        };
        ffbuild::Spec boxed;
        boxed.title = "Décalage";
        boxed.ctlUsed[0] = true;
        boxed.ctlLabel[0] = "Quantité";
        boxed.val[0] = 40;
        boxed.formula = {"x * 6 + ctl(0) - 40", "a", "255 - b", "a"};
        write(QStringLiteral("decalage.8bf"), ffbuild::plugin(boxed));
        ffbuild::Spec quiet;
        quiet.category = "Bruit";
        quiet.title = "Rouge plein";
        quiet.popDialog = false;
        quiet.formula = {"255", "g", "b", "a"};
        write(QStringLiteral("rouge.8bf"), ffbuild::plugin(quiet));
        const std::string afs = ffbuild::settings({}, {"r", "g", "b", "a"});
        write(QStringLiteral("Identique.afs"), std::vector<uint8_t>(afs.begin(), afs.end()));
        QSettings().setValue(QStringLiteral("prefs/extraPluginsOn"), true);
        QSettings().setValue(QStringLiteral("prefs/extraPluginsFolder"), dir.path());
        QSettings().remove(QStringLiteral("plugins/params"));
        const auto restore = qScopeGuard([] {
            QSettings().remove(QStringLiteral("prefs/extraPluginsOn"));
            QSettings().remove(QStringLiteral("prefs/extraPluginsFolder"));
            QSettings().remove(QStringLiteral("plugins/params"));
            img::plugin::registry::clear();
        });

        MainWindow w;
        w.resize(1000, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QCOMPARE(img::plugin::registry::list().size(), size_t(3));
        CanvasWidget* canvas = w.newDocument(40, 30, true); // arrière-plan : trois couches, sans alpha
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 40, 30}, {60, 120, 200, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };

        // Menu Filtre : un sous-menu par catégorie avant « Modules externes » ; une catégorie qui porte le nom d'un
        // sous-menu existant s'y ajoute, après un séparateur ; « Modules externes » reste vide
        QMenu* filterMenu = nullptr;
        for (QAction* m : w.menuBar()->actions())
            if (m->menu() && m->menu()->title() == QStringLiteral("Filtre")) filterMenu = m->menu();
        QVERIFY(filterMenu);
        emit filterMenu->aboutToShow();
        auto* pluginMenu = w.findChild<QMenu*>(QStringLiteral("pluginMenu"));
        QVERIFY(pluginMenu);
        const QList<QAction*> top = filterMenu->actions();
        QCOMPARE(top.last()->menu(), pluginMenu);
        QCOMPARE(top[top.size() - 2]->menu() ? top[top.size() - 2]->menu()->title() : QString(), QStringLiteral("Filter Factory"));
        QCOMPARE(top[top.size() - 3]->menu() ? top[top.size() - 3]->menu()->title() : QString(), QStringLiteral("Essais"));
        QVERIFY(top[top.size() - 4]->isSeparator());
        QMenu* essais = top[top.size() - 3]->menu();
        QCOMPARE(essais->actions().size(), 1);
        QAction* boxedItem = essais->actions().first();
        QCOMPARE(boxedItem->text(), QStringLiteral("Décalage…"));
        QCOMPARE(boxedItem->toolTip(), QStringLiteral("(c) Imagine\nLes tests"));
        QVERIFY(top[top.size() - 2]->menu()->findChild<QAction*>(QStringLiteral("plugin:ff.Identique")));
        QMenu* noise = nullptr;
        for (QAction* a : top)
            if (a->menu() && a->menu()->title() == QStringLiteral("Bruit")) noise = a->menu();
        QVERIFY(noise && noise->actions().size() >= 2);
        QVERIFY(noise->actions()[noise->actions().size() - 2]->isSeparator());
        QAction* quietItem = noise->actions().last();
        QCOMPARE(quietItem->text(), QStringLiteral("Rouge plein"));
        QVERIFY(pluginMenu->actions().first()->isVisible()); // « Aucun module externe installé »
        int pluginItems = 0;
        for (QAction* a : pluginMenu->actions()) pluginItems += a->objectName().startsWith(QStringLiteral("plugin:"));
        QCOMPARE(pluginItems, 0);
        emit filterMenu->aboutToShow(); // sans changement : rien n'est refait
        QCOMPARE(filterMenu->actions().size(), top.size());

        // Sans boîte : appliqué tout de suite ; Dernier filtre le refait
        quietItem->trigger();
        QCOMPARE(label(), QStringLiteral("Rouge plein"));
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{255, 120, 200, 255}));
        s->undo();

        // Boîte : curseur nommé d'après le filtre ; aperçu échantillonné égal au résultat ; alpha absent (a = 0)
        d.setSelection(img::Mask::rect(40, 30, {10, 0, 20, 30})); // X = 20, x = 0 au bord gauche de la sélection
        const auto whenDialog = [](const QString& title, std::function<void(QDialog*)> act) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, [timer, title, act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg || dlg->windowTitle() != title) return;
                timer->stop();
                timer->deleteLater();
                act(dlg);
            });
            timer->start(10);
        };
        bool seen = false;
        whenDialog(QStringLiteral("Décalage"), [&](QDialog* box) {
            const auto close = qScopeGuard([box] { if (box->isVisible()) box->reject(); });
            auto* amount = box->findChild<QDoubleSpinBox*>(QStringLiteral("plugin_ctl0"));
            QVERIFY(amount);
            QCOMPARE(amount->value(), 40.0);
            bool labelled = false;
            for (QLabel* l : box->findChildren<QLabel*>()) labelled |= l->text() == QStringLiteral("Quantité :");
            QVERIFY(labelled);
            amount->setValue(43);
            auto* view = box->findChild<PluginPreview*>();
            QVERIFY(view);
            QTRY_VERIFY(view->settled() && view->resultAt({15, 5}) == QColor(5 * 6 + 3, 0, 55));
            QCOMPARE(view->resultAt({5, 5}), QColor(60, 120, 200)); // hors de la sélection
            seen = true;
            box->accept();
        });
        boxedItem->trigger();
        QVERIFY(seen);
        QCOMPARE(label(), QStringLiteral("Décalage…"));
        QCOMPARE(d.layer(0).pixels.pixel(15, 5), (img::Rgba8{33, 0, 55, 255}));
        QCOMPARE(d.layer(0).pixels.pixel(29, 5), (img::Rgba8{19 * 6 + 3, 0, 55, 255}));
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{60, 120, 200, 255}));
        s->undo();

        // Dernier filtre sur un calque transparent : quatre couches (a lu)
        s->addLayer();
        QVERIFY(!d.activeLayer()->background);
        d.activeLayer()->pixels.fillRect({0, 0, 40, 30}, {10, 20, 30, 128});
        s->commit(QStringLiteral("Remplir"));
        w.command(QStringLiteral("filter.lastFilter"))->trigger();
        QCOMPARE(label(), QStringLiteral("Décalage…"));
        const img::Rgba8 p = d.activeLayer()->pixels.pixel(15, 5); // prémultiplié dans le calque
        QCOMPARE(int(p.a), 128);
        QVERIFY(std::abs(int(p.g) - 64) <= 1); // vert : a = 128, prémultiplié par 128 / 255
    }

    void wasmPlugins()
    {
        // Dossier de modules externes supplémentaires (Préférences › Modules externes) : Invert de PhotoCraft,
        // Postérisation d'Imagine (réglages), un module qui échoue toujours, un fichier qui n'est pas un module
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString fixtures = QStringLiteral(IMAGINE_TEST_FIXTURES);
        QVERIFY(QFile::copy(fixtures + QStringLiteral("/invert.wasm"), dir.filePath(QStringLiteral("invert.wasm"))));
        QVERIFY(QFile::copy(fixtures + QStringLiteral("/posterize.wasm"), dir.filePath(QStringLiteral("posterize.wasm"))));
        wasmtest::Options failing;
        failing.manifest = R"({"id":"test.failing","name":"Échoue toujours","kind":"filter"})";
        failing.filter = {0x00, 0x0B}; // unreachable
        const wasmtest::Bytes failingBytes = wasmtest::module(failing);
        {
            QFile f(dir.filePath(QStringLiteral("failing.wasm")));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(reinterpret_cast<const char*>(failingBytes.data()), static_cast<qint64>(failingBytes.size()));
            QFile bad(dir.filePath(QStringLiteral("bad.wasm")));
            QVERIFY(bad.open(QIODevice::WriteOnly));
            bad.write("MZ pas un module");
        }
        QSettings().setValue(QStringLiteral("prefs/extraPluginsOn"), true);
        QSettings().setValue(QStringLiteral("prefs/extraPluginsFolder"), dir.path());
        const auto restore = qScopeGuard([] {
            QSettings().remove(QStringLiteral("prefs/extraPluginsOn"));
            QSettings().remove(QStringLiteral("prefs/extraPluginsFolder"));
            QSettings().remove(QStringLiteral("plugins/disabled"));
            QFile::remove(MainWindow::pluginsFolder() + QStringLiteral("/generator.wasm")); // même après un échec
            img::plugin::registry::clear();
        });
        QFile::remove(MainWindow::pluginsFolder() + QStringLiteral("/generator.wasm"));

        MainWindow w;
        w.resize(1000, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QCOMPARE(img::plugin::registry::list().size(), size_t(3));
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("bad.wasm")));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 40, 30}, {60, 120, 200, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };

        // En bas du menu Filtre : le sous-menu Modules externes (par nom) ; l'installation est dans le menu
        // Modules externes, comme dans Photoshop
        QMenu* filterMenu = nullptr;
        for (QAction* m : w.menuBar()->actions())
            if (m->menu() && m->menu()->title() == QStringLiteral("Filtre")) filterMenu = m->menu();
        QVERIFY(filterMenu);
        emit filterMenu->aboutToShow();
        auto* pluginMenu = w.findChild<QMenu*>(QStringLiteral("pluginMenu"));
        QVERIFY(pluginMenu);
        QCOMPARE(filterMenu->actions().last()->menu(), pluginMenu);
        QCOMPARE(filterMenu->actions()[filterMenu->actions().size() - 2]->isSeparator(), true);
        const QList<QAction*> all = pluginMenu->actions();
        QList<QAction*> items;
        for (QAction* a : all)
            if (a->objectName().startsWith(QStringLiteral("plugin:"))) items << a;
        QCOMPARE(items.size(), 3);
        QCOMPARE(items[0]->text(), QStringLiteral("Échoue toujours"));
        QCOMPARE(items[1]->text(), QStringLiteral("Invert (WebAssembly)"));
        QCOMPARE(items[2]->text(), QStringLiteral("Postérisation (WebAssembly)…"));
        QVERIFY(items.last()->isEnabled());
        QCOMPARE(all.last()->objectName(), QStringLiteral("pluginNone"));
        QVERIFY(!all.last()->isVisible());
        const auto item = [&](int fromEnd) { return items[items.size() - fromEnd]; };

        // Sans réglage : appliqué tout de suite, un état d'historique ; Dernier filtre le refait
        item(2)->trigger();
        QCOMPARE(label(), QStringLiteral("Invert (WebAssembly)"));
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{195, 135, 55, 255}));
        w.command(QStringLiteral("filter.lastFilter"))->trigger();
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{60, 120, 200, 255}));
        s->undo();
        s->undo();

        // Avec réglages : boîte générée d'après le manifeste, aperçu en direct, valeurs retenues
        const auto whenDialog = [](const QString& title, std::function<void(QDialog*)> act) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, [timer, title, act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg || dlg->windowTitle() != title) return;
                timer->stop();
                timer->deleteLater();
                act(dlg);
            });
            timer->start(10);
        };
        bool seen = false;
        QSettings().remove(QStringLiteral("plugins/params")); // valeurs retenues d'une autre exécution
        whenDialog(QStringLiteral("Postérisation (WebAssembly)"), [&](QDialog* box) {
            const auto close = qScopeGuard([box] { if (box->isVisible()) box->reject(); }); // même après un échec
            auto* levels = box->findChild<QDoubleSpinBox*>(QStringLiteral("plugin_niveaux"));
            auto* gray = box->findChild<QCheckBox*>(QStringLiteral("plugin_gris"));
            auto* channels = box->findChild<QComboBox*>(QStringLiteral("plugin_couches"));
            QVERIFY(levels && gray && channels && box->findChild<QDoubleSpinBox*>(QStringLiteral("plugin_intensite")));
            QCOMPARE(levels->value(), 4.0);
            QCOMPARE(channels->count(), 4);
            levels->setValue(2);
            auto* view = box->findChild<PluginPreview*>();
            QVERIFY(view);
            QTRY_VERIFY(view->settled() && view->resultAt({5, 5}) == QColor(0, 0, 255));
            QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{60, 120, 200, 255})); // le document attend OK
            seen = true;
            box->accept();
        });
        items.last()->trigger();
        QVERIFY(seen);
        QCOMPARE(label(), QStringLiteral("Postérisation (WebAssembly)…"));
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{0, 0, 255, 255}));
        whenDialog(QStringLiteral("Postérisation (WebAssembly)"), [&](QDialog* box) {
            const auto close = qScopeGuard([box] { if (box->isVisible()) box->reject(); });
            QCOMPARE(box->findChild<QDoubleSpinBox*>(QStringLiteral("plugin_niveaux"))->value(), 2.0); // retenu
            box->reject();
        });
        items.last()->trigger();
        s->undo();

        // Un module qui échoue : message, pas d'état d'historique, pixels intacts
        const int states = s->history().count();
        bool warned = false;
        QTimer::singleShot(50, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            warned = box->text().contains(QStringLiteral("unreachable"));
            box->accept();
        });
        item(3)->trigger();
        QVERIFY(warned);
        QCOMPARE(s->history().count(), states);
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{60, 120, 200, 255}));

        // Installer un module externe : vérifié, copié dans le dossier d'Imagine, ajouté au menu ; un fichier qui
        // n'est pas un module est refusé (message)
        QTemporaryDir other;
        const QString sample = other.filePath(QStringLiteral("generator.wasm"));
        wasmtest::Options gen;
        gen.manifest = R"({"id":"test.installed","name":"Installé","kind":"filter"})";
        const wasmtest::Bytes genBytes = wasmtest::module(gen);
        {
            QFile f(sample);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(reinterpret_cast<const char*>(genBytes.data()), static_cast<qint64>(genBytes.size()));
        }
        QVERIFY(w.installPlugins({sample}));
        const QString copied = MainWindow::pluginsFolder() + QStringLiteral("/generator.wasm");
        QVERIFY(QFile::exists(copied));
        QVERIFY(img::plugin::registry::get("test.installed"));
        QCOMPARE(img::plugin::registry::list().size(), size_t(4));
        emit filterMenu->aboutToShow();
        QVERIFY(pluginMenu->findChild<QAction*>(QStringLiteral("plugin:test.installed")));
        bool refused = false;
        QTimer::singleShot(50, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            refused = box->text().contains(QStringLiteral("bad.wasm"));
            box->accept();
        });
        QVERIFY(!w.installPlugins({dir.filePath(QStringLiteral("bad.wasm"))}));
        QVERIFY(refused);

        // Menu Modules externes, entre Affichage et Fenêtre comme dans Photoshop : le panneau et la boutique (modules
        // UXP, Creative Cloud) grisés, « Gérer les modules externes… » actif même sans document
        QStringList bar;
        for (QAction* m : w.menuBar()->actions()) bar << m->text().remove(QLatin1Char('&'));
        const qsizetype pluginsAt = bar.indexOf(QStringLiteral("Modules externes"));
        QVERIFY(pluginsAt > 0);
        QCOMPARE(bar[pluginsAt - 1], QStringLiteral("Affichage"));
        QCOMPARE(bar[pluginsAt + 1], QStringLiteral("Fenêtre"));
        QVERIFY(!w.command(QStringLiteral("plugins.panel"))->isEnabled());
        QVERIFY(!w.command(QStringLiteral("plugins.browse"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("plugins.manage"))->isEnabled());
        QCOMPARE(w.command(QStringLiteral("plugins.manage"))->text(), QStringLiteral("Gérer les modules externes…"));

        // Gérer les modules externes : la liste, une case Activé par module ; Désinstaller seulement pour un module du
        // dossier d'Imagine (pas d'un dossier supplémentaire)
        const QString fromExtra = [&] {
            for (const auto& p : img::plugin::registry::list())
                if (QFileInfo(QString::fromStdString(p->source())).fileName() == QStringLiteral("invert.wasm")) return QString::fromStdString(p->id());
            return QString();
        }();
        QVERIFY(!fromExtra.isEmpty());
        bool managed = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("managePluginsDialog"));
            const auto close = qScopeGuard([dlg] { dlg->accept(); });
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Gérer les modules externes"));
            auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("pluginList"));
            auto* uninstall = dlg->findChild<QPushButton*>(QStringLiteral("pluginUninstall"));
            QVERIFY(tree && uninstall && dlg->findChild<QPushButton*>(QStringLiteral("pluginInstall")) && dlg->findChild<QPushButton*>(QStringLiteral("pluginFolder")));
            QCOMPARE(tree->topLevelItemCount(), 4);
            const auto find = [tree](const QString& id) -> QTreeWidgetItem* {
                for (int i = 0; i < tree->topLevelItemCount(); ++i)
                    if (tree->topLevelItem(i)->data(0, Qt::UserRole).toString() == id) return tree->topLevelItem(i);
                return nullptr;
            };
            QTreeWidgetItem* installed = find(QStringLiteral("test.installed"));
            QVERIFY(installed && installed->checkState(0) == Qt::Checked);
            QCOMPARE(installed->text(1), QStringLiteral("WebAssembly"));
            QCOMPARE(installed->text(4), QStringLiteral("generator.wasm"));
            tree->setCurrentItem(installed);
            QVERIFY(uninstall->isEnabled());
            tree->setCurrentItem(find(fromExtra));
            QVERIFY(!uninstall->isEnabled());
            // Décocher : retiré du registre (et du menu Filtre), mais toujours dans la liste
            find(QStringLiteral("test.installed"))->setCheckState(0, Qt::Unchecked);
            QVERIFY(!img::plugin::registry::get("test.installed"));
            QTRY_VERIFY(find(QStringLiteral("test.installed")) && find(QStringLiteral("test.installed"))->checkState(0) == Qt::Unchecked);
            QCOMPARE(tree->topLevelItemCount(), 4);
            managed = true;
        });
        w.command(QStringLiteral("plugins.manage"))->trigger();
        QVERIFY(managed);
        // Désactivé : hors du menu Filtre, et le reste au prochain chargement
        emit filterMenu->aboutToShow();
        for (QAction* a : pluginMenu->actions()) QVERIFY(a->objectName() != QStringLiteral("plugin:test.installed"));
        w.loadPlugins(true);
        QVERIFY(!img::plugin::registry::get("test.installed"));
        QCOMPARE(w.pluginList().size(), size_t(4));
        w.setPluginEnabled(QStringLiteral("test.installed"), true);
        QVERIFY(img::plugin::registry::get("test.installed"));
        QVERIFY(!QSettings().contains(QStringLiteral("plugins/disabled")));
        // Désinstaller : le fichier quitte le dossier d'Imagine ; un module d'un dossier supplémentaire est gardé
        QVERIFY(!w.uninstallPlugin(fromExtra));
        QVERIFY(QFile::exists(dir.filePath(QStringLiteral("invert.wasm"))));
        QVERIFY(w.uninstallPlugin(QStringLiteral("test.installed")));
        QVERIFY(!QFile::exists(copied));
        QVERIFY(!img::plugin::registry::get("test.installed"));
        QCOMPARE(img::plugin::registry::list().size(), size_t(3));
    }

    void filters()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        // Moitié gauche noire, moitié droite blanche
        d.layer(0).pixels.fillRect({0, 0, 20, 30}, {0, 0, 0, 255});
        d.layer(0).pixels.fillRect({20, 0, 20, 30}, {255, 255, 255, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const auto whenDialog = [](const QString& title, std::function<void(QDialog*)> act) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, [timer, title, act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg || dlg->windowTitle() != title) return;
                timer->stop();
                timer->deleteLater();
                act(dlg);
            });
            timer->start(10);
        };
        QVERIFY(!w.command(QStringLiteral("filter.lastFilter"))->isEnabled());

        // Flou : le bord s'adoucit
        w.command(QStringLiteral("filter.blur.blur"))->trigger();
        QCOMPARE(label(), QStringLiteral("Flou"));
        QVERIFY(d.layer(0).pixels.pixel(19, 5).r > 0 && d.layer(0).pixels.pixel(20, 5).r < 255);
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{0, 0, 0, 255}));
        QVERIFY(w.command(QStringLiteral("filter.lastFilter"))->isEnabled());
        s->undo();

        // Flou gaussien : Annuler rend les pixels ; OK garde le flou
        whenDialog(QStringLiteral("Flou gaussien"), [&](QDialog* box) {
            box->findChild<QDoubleSpinBox*>()->setValue(3);
            QTest::qWait(30);
            QVERIFY(d.layer(0).pixels.pixel(18, 5).r > 0); // aperçu
            box->reject();
        });
        w.command(QStringLiteral("filter.blur.gaussianBlur"))->trigger();
        QCOMPARE(d.layer(0).pixels.pixel(18, 5), (img::Rgba8{0, 0, 0, 255}));
        QCOMPARE(label(), QStringLiteral("Remplir"));
        whenDialog(QStringLiteral("Flou gaussien"), [&](QDialog* box) {
            box->findChild<QDoubleSpinBox*>()->setValue(3);
            box->accept();
        });
        w.command(QStringLiteral("filter.blur.gaussianBlur"))->trigger();
        QCOMPARE(label(), QStringLiteral("Flou gaussien"));
        const uint8_t once = d.layer(0).pixels.pixel(16, 5).r;
        QVERIFY(once > 0);
        // Dernier filtre : le même flou, une seconde fois, sans boîte
        w.command(QStringLiteral("filter.lastFilter"))->trigger();
        QCOMPARE(label(), QStringLiteral("Flou gaussien"));
        QVERIFY(d.layer(0).pixels.pixel(16, 5).r > once);
        s->undo();
        s->undo();

        // Avec une sélection, seule la zone sélectionnée change
        d.setSelection(img::Mask::rect(40, 30, {0, 0, 40, 10}));
        w.command(QStringLiteral("filter.blur.blurMore"))->trigger();
        QVERIFY(d.layer(0).pixels.pixel(19, 5).r > 0);
        QCOMPARE(d.layer(0).pixels.pixel(19, 20), (img::Rgba8{0, 0, 0, 255}));
        // Moyenne : la couleur moyenne de la sélection (moitié noire, moitié blanche : gris)
        w.command(QStringLiteral("filter.blur.average"))->trigger();
        QVERIFY(std::abs(d.layer(0).pixels.pixel(2, 2).r - 128) <= 2 && d.layer(0).pixels.pixel(2, 2) == d.layer(0).pixels.pixel(38, 8));
        QCOMPARE(d.layer(0).pixels.pixel(38, 20), (img::Rgba8{255, 255, 255, 255}));
        QCOMPARE(label(), QStringLiteral("Moyenne"));
        s->undo();
        s->undo();
        d.setSelection(img::Mask());

        // Solarisation : le blanc devient noir ; Tracé des contours : l'aplat noir devient blanc
        w.command(QStringLiteral("filter.stylize.solarize"))->trigger();
        QCOMPARE(d.layer(0).pixels.pixel(30, 5), (img::Rgba8{0, 0, 0, 255}));
        s->undo();
        w.command(QStringLiteral("filter.stylize.findEdges"))->trigger();
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{255, 255, 255, 255}));
        s->undo();
        // Maximum (rayon 2, Équerrage) : le blanc gagne 2 pixels sur le noir
        whenDialog(QStringLiteral("Maximum"), [&](QDialog* box) {
            box->findChild<QDoubleSpinBox*>()->setValue(2);
            box->findChild<QComboBox*>()->setCurrentIndex(0);
            box->accept();
        });
        w.command(QStringLiteral("filter.other.maximum"))->trigger();
        QCOMPARE(d.layer(0).pixels.pixel(18, 5).r, uint8_t(255));
        QCOMPARE(d.layer(0).pixels.pixel(17, 5).r, uint8_t(0));
        s->undo();
        // Translation de 5 pixels vers la droite, en boucle : la bande de gauche reçoit le blanc de droite
        whenDialog(QStringLiteral("Translation"), [&](QDialog* box) {
            box->findChildren<QSpinBox*>().at(0)->setValue(5);
            box->findChildren<QSpinBox*>().at(1)->setValue(0);
            for (auto* b : box->findChildren<QRadioButton*>())
                if (b->text() == QStringLiteral("Boucler")) b->setChecked(true);
            box->accept();
        });
        w.command(QStringLiteral("filter.other.offset"))->trigger();
        QCOMPARE(d.layer(0).pixels.pixel(2, 5).r, uint8_t(255));
        QCOMPARE(d.layer(0).pixels.pixel(22, 5).r, uint8_t(0));
        QCOMPARE(label(), QStringLiteral("Translation"));
        s->undo();

        // Chaque boîte, réglages par défaut : OK change l'image (bord vertical noir/blanc, carré blanc décentré) et
        // garde un état
        d.layer(0).pixels.fillRect({6, 6, 6, 6}, {255, 255, 255, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Carré"));
        const std::vector<std::pair<const char*, const char*>> boxes = {
            {"filter.blur.motionBlur", "Flou directionnel"}, {"filter.blur.radialBlur", "Flou radial"},
            {"filter.distort.twirl", "Tourbillon"},          {"filter.distort.pinch", "Contraction"},
            {"filter.distort.spherize", "Sphérisation"},     {"filter.distort.ripple", "Ondulation"},
            {"filter.distort.wave", "Onde"},                 {"filter.distort.polarCoordinates", "Coordonnées polaires"},
            {"filter.pixelate.mosaic", "Mosaïque"},          {"filter.stylize.emboss", "Estampage"},
            {"filter.other.highPass", "Passe-haut"},         {"filter.blur.boxBlur", "Flou par moyenne"},
            {"filter.noise.median", "Médiane"},              {"filter.noise.addNoise", "Ajout de bruit"},
            {"filter.stylize.diffuse", "Diffusion"},         {"filter.stylize.traceContour", "Courbes de niveau"},
            {"filter.stylize.wind", "Soufflerie"}, {"filter.stylize.oilPaint", "Peinture à l'huile"}, {"filter.render.lensFlare", "Halo"}, {"filter.blur.shapeBlur", "Flou de forme"}, {"filter.render.lightingEffects", "Eclairage"}, {"filter.blur.lensBlur", "Flou de l'objectif"}, {"filter.blurGallery.fieldBlur", "Galerie d'effets de flou"}, {"filter.blurGallery.irisBlur", "Galerie d'effets de flou"},
            {"filter.blurGallery.tiltShift", "Galerie d'effets de flou"}, {"filter.blurGallery.pathBlur", "Galerie d'effets de flou"},
            {"filter.blurGallery.spinBlur", "Galerie d'effets de flou"},           {"filter.video.deInterlace", "Désentrelacement"},
            {"filter.other.hsbHsl", "Paramètres TSL/TSI"},   {"filter.pixelate.crystallize", "Cristallisation"},
            {"filter.pixelate.pointillize", "Pointillisme"},
            {"filter.pixelate.colorHalftone", "Demi-teintes couleur"}, {"filter.distort.zigZag", "Zigzag"},
            {"filter.render.fibers", "Fibres"}};
        for (const auto& [id, title] : boxes) {
            whenDialog(QString::fromUtf8(title), [title](QDialog* box) {
                if (qEnvironmentVariableIsSet("IMAGINE_CAPTURES"))
                    box->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/filtre-") + QString::fromUtf8(title) + QStringLiteral(".png"));
                box->accept();
            });
            const img::TileBuffer before = d.layer(0).pixels;
            w.command(QString::fromLatin1(id))->trigger();
            QVERIFY2(QString::fromUtf8(title).endsWith(label()), id); // état d'historique : nom du filtre
            bool changed = false;
            for (int y = 0; y < 30 && !changed; ++y)
                for (int x = 0; x < 40 && !changed; ++x) changed = before.pixel(x, y) != d.layer(0).pixels.pixel(x, y);
            QVERIFY2(changed, id);
            s->undo();
        }
        // Affichage › Afficher › Modifier les épingles : décochée, l'épingle de la Galerie d'effets de flou n'est plus
        // dessinée et un clic ne la déplace pas ; le réglage est retenu
        {
            QAction* editPins = w.command(QStringLiteral("view.show.editPins"));
            QVERIFY(editPins->isEnabled() && editPins->isChecked());
            const auto placerShot = [&](bool click) {
                QImage shot;
                whenDialog(QStringLiteral("Galerie d'effets de flou"), [&shot, click](QDialog* box) {
                    auto* placer = box->findChild<QWidget*>(QStringLiteral("galleryPlacer"));
                    if (click) QTest::mouseClick(placer, Qt::LeftButton, {}, QPoint(5, 5));
                    shot = placer->grab().toImage();
                    box->reject();
                });
                w.command(QStringLiteral("filter.blurGallery.fieldBlur"))->trigger();
                return shot;
            };
            const QImage shown = placerShot(false);
            editPins->trigger();
            QVERIFY(!QSettings().value(QStringLiteral("view/editPins")).toBool());
            const QImage hidden = placerShot(false);
            QVERIFY(!shown.isNull() && shown != hidden);
            QCOMPARE(placerShot(true), hidden); // le clic ne place pas d'épingle (rien n'est dessiné non plus)
            editPins->trigger();
            QCOMPARE(placerShot(false), shown);
        }
        // Dispersion : une carte rouge pleine (255) décale tout vers la gauche (on lit 10 % × 128 ≈ 13 px à droite) ;
        // un fichier illisible est refusé
        {
            QTemporaryDir dir;
            QImage mapImage(8, 8, QImage::Format_RGB32);
            mapImage.fill(QColor(255, 128, 128));
            const QString mapPath = dir.filePath(QStringLiteral("carte.png"));
            QVERIFY(mapImage.save(mapPath));
            whenDialog(QStringLiteral("Dispersion"), [](QDialog* box) { box->accept(); });
            const img::Rgba8 source = d.layer(0).pixels.pixel(32, 15);
            QVERIFY(w.displaceWith(mapPath));
            QCOMPARE(label(), QStringLiteral("Dispersion"));
            QCOMPARE(d.layer(0).pixels.pixel(19, 15), source);
            s->undo();
            whenDialog(QStringLiteral("Imagine"), [](QDialog* box) { box->accept(); });
            QVERIFY(!w.displaceWith(dir.filePath(QStringLiteral("absent.png"))));
        }
        // Extrusion en pyramides (déterministe) : les faces ombrées changent l'image
        QSettings().setValue(QStringLiteral("filter/extrudePyramids"), 1);
        QSettings().setValue(QStringLiteral("filter/extrudeSize"), 10);
        {
            whenDialog(QStringLiteral("Extrusion"), [](QDialog* box) { box->accept(); });
            const img::TileBuffer before = d.layer(0).pixels;
            w.command(QStringLiteral("filter.stylize.extrude"))->trigger();
            QCOMPARE(label(), QStringLiteral("Extrusion"));
            bool changed = false;
            for (int y = 0; y < 30 && !changed; ++y)
                for (int x = 0; x < 40 && !changed; ++x) changed = before.pixel(x, y) != d.layer(0).pixels.pixel(x, y);
            QVERIFY(changed);
            s->undo();
        }
        // Réduction du bruit : un damier gris fin est lissé
        for (int y = 0; y < 30; ++y)
            for (int x = 0; x < 40; ++x) {
                const uint8_t v = ((x + y) % 2) ? 132 : 124;
                d.layer(0).pixels.fillRect({x, y, 1, 1}, {v, v, v, 255});
            }
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Damier"));
        whenDialog(QStringLiteral("Réduction du bruit"), [](QDialog* box) { box->accept(); });
        w.command(QStringLiteral("filter.noise.reduceNoise"))->trigger();
        QCOMPARE(label(), QStringLiteral("Réduction du bruit"));
        QVERIFY(std::abs(int(d.layer(0).pixels.pixel(20, 15).r) - 128) < 3);
        s->undo();
        s->undo();
        // Cisaillement : un clic à droite du milieu de la courbe courbe l'image
        whenDialog(QStringLiteral("Cisaillement"), [](QDialog* box) {
            auto* curve = box->findChild<QWidget*>(QStringLiteral("curve"));
            QTest::mouseClick(curve, Qt::LeftButton, {}, QPoint(curve->width() * 3 / 4, curve->height() / 2));
            box->accept();
        });
        {
            const img::TileBuffer before = d.layer(0).pixels;
            w.command(QStringLiteral("filter.distort.shear"))->trigger();
            QCOMPARE(label(), QStringLiteral("Cisaillement"));
            QVERIFY(before.pixel(19, 15) != d.layer(0).pixels.pixel(19, 15) || before.pixel(22, 15) != d.layer(0).pixels.pixel(22, 15));
            s->undo();
        }
        // Carrelage : 2 carreaux décalés jusqu'à 50 % laissent des vides de la couleur d'arrière-plan
        whenDialog(QStringLiteral("Carrelage"), [](QDialog* box) {
            box->findChildren<QSpinBox*>().at(0)->setValue(2);
            box->findChildren<QSpinBox*>().at(1)->setValue(50);
            box->accept();
        });
        {
            const img::TileBuffer before = d.layer(0).pixels;
            w.command(QStringLiteral("filter.stylize.tiles"))->trigger();
            QCOMPARE(label(), QStringLiteral("Carrelage"));
            bool changed = false;
            for (int y = 0; y < 30 && !changed; ++y)
                for (int x = 0; x < 40 && !changed; ++x) changed = before.pixel(x, y) != d.layer(0).pixels.pixel(x, y);
            QVERIFY(changed);
            s->undo();
        }
        // Filtres sans réglage : Nuages, Fragmentation (Facettes garde les aplats nets)
        for (const char* id : {"filter.render.clouds", "filter.render.differenceClouds", "filter.pixelate.fragment"}) {
            const img::TileBuffer before = d.layer(0).pixels;
            w.command(QString::fromLatin1(id))->trigger();
            bool changed = false;
            for (int y = 0; y < 30 && !changed; ++y)
                for (int x = 0; x < 40 && !changed; ++x) changed = before.pixel(x, y) != d.layer(0).pixels.pixel(x, y);
            QVERIFY2(changed, id);
            s->undo();
        }
    }

    // Pipettes de Niveaux et de Courbes : elles prélèvent sur l'image, même depuis une boîte modale
    void pointPickers()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 20, 30}, {60, 80, 100, 255});
        d.layer(0).pixels.fillRect({20, 0, 20, 30}, {200, 150, 120, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        // Le point de l'écran au milieu du pixel (x, y) (vers le bas : à 100 %, un arrondi passerait au pixel suivant)
        const auto screenAt = [&](int x, int y) {
            const QPointF c = canvas->fromDoc({x + 0.5, y + 0.5});
            return canvas->mapToGlobal(QPoint(static_cast<int>(std::floor(c.x())), static_cast<int>(std::floor(c.y()))));
        };
        // Niveaux (boîte modale) : point noir sur la moitié gauche, puis point blanc sur la droite
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto closeAnyway = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            auto* black = dlg->findChild<QToolButton*>(QStringLiteral("pickBlack"));
            QVERIFY(black);
            black->click();
            QVERIFY(imagepick::active() && black->isChecked());
            imagepick::clickAt(screenAt(5, 5));
            QTRY_COMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{0, 0, 0, 255})); // aperçu en direct
            imagepick::clickAt(screenAt(6, 5)); // la pipette reste armée : même couleur, même résultat
            QTest::qWait(10);
            QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{0, 0, 0, 255}));
            dlg->findChild<QToolButton*>(QStringLiteral("pickWhite"))->click();
            QVERIFY(!black->isChecked());
            imagepick::clickAt(screenAt(30, 5)); // prélevé avant l'aperçu
            QTRY_COMPARE(d.layer(0).pixels.pixel(30, 5), (img::Rgba8{255, 255, 255, 255}));
            imagepick::stop();
            QVERIFY(!dlg->findChild<QToolButton*>(QStringLiteral("pickWhite"))->isChecked());
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.levels"))->trigger();
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{0, 0, 0, 255}));
        QCOMPARE(d.layer(0).pixels.pixel(30, 5), (img::Rgba8{255, 255, 255, 255}));
        s->undo();
        // Calque de réglage Courbes, dans Propriétés : point gris sur la droite ; il prélève sous le calque
        QTimer::singleShot(0, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
        });
        w.command(QStringLiteral("layer.newAdjustmentLayer.curves"))->trigger();
        AdjustDialog* editor = w.propertiesPanel()->adjustmentEditor();
        QVERIFY(editor);
        QTest::qWait(50); // le panneau Propriétés s'ouvre : la vue se redimensionne
        editor->findChild<QToolButton*>(QStringLiteral("pickGray"))->click();
        // Un vrai clic : la fenêtre surgissante posée sur la vue le reçoit
        QWidget* overlay = QApplication::activePopupWidget();
        QVERIFY(overlay);
        QTRY_VERIFY(overlay->isVisible());
        QTest::mouseClick(overlay, Qt::LeftButton, {}, overlay->mapFromGlobal(screenAt(30, 5)));
        QVERIFY(imagepick::active());
        QTest::qWait(10);
        std::vector<uint8_t> px(4);
        d.composite({30, 5, 1, 1}, px.data(), 4);
        QVERIFY(std::abs(px[0] - px[1]) <= 3 && std::abs(px[1] - px[2]) <= 3); // la dominante est partie
        imagepick::clickAt(screenAt(30, 5)); // prélevé sous le calque : le résultat ne bouge pas
        QTest::qWait(10);
        std::vector<uint8_t> again(4);
        d.composite({30, 5, 1, 1}, again.data(), 4);
        QCOMPARE(again, px);
        imagepick::stop();
        QTRY_COMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Modifier le calque Courbes"));
        s->undo();
        s->undo();
        QCOMPARE(d.layerCount(), 1);
        // Plage de couleurs : la pipette prend aussi sur l'image (la moitié droite)
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto closeAnyway = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            // La boîte garde le dernier choix : on revient aux couleurs échantillonnées
            auto* select = dlg->findChild<QComboBox*>(QStringLiteral("rangeSelect"));
            select->setCurrentIndex(select->findText(QStringLiteral("Couleurs échantillonnées")));
            dlg->findChild<QToolButton*>(QStringLiteral("rangePick0"))->click();
            QVERIFY(imagepick::active());
            imagepick::clickAt(screenAt(30, 5));
            dlg->accept();
        });
        w.command(QStringLiteral("select.colorRange"))->trigger();
        QVERIFY(!imagepick::active());
        QCOMPARE(int(d.selection().at(30, 20)), 255);
        QCOMPARE(int(d.selection().at(5, 20)), 0);
        s->deselect();
        // Remplacement de couleur : la pipette prend la gauche sur l'image, Maj + clic ajoute la droite ; les deux
        // moitiés tournent de 180°. Couleurs localisées à 10 % : seule la colonne proche du clic change
        const img::TileBuffer before = d.layer(0).pixels;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto closeAnyway = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            dlg->findChild<QToolButton*>(QStringLiteral("replacePick0"))->click();
            imagepick::clickAt(screenAt(5, 5));
            QTest::qWait(10);
            dlg->findChild<QToolButton*>(QStringLiteral("replacePick1"))->click();
            imagepick::clickAt(screenAt(30, 5));
            QTest::qWait(10);
            imagepick::stop();
            const QList<QDoubleSpinBox*> spins = dlg->findChildren<QDoubleSpinBox*>();
            for (QDoubleSpinBox* b : spins)
                if (b->minimum() == -180) b->setValue(180);
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("replaceRange"))->setValue(10);
            QTRY_VERIFY(d.layer(0).pixels.pixel(5, 5) != before.pixel(5, 5) && d.layer(0).pixels.pixel(30, 5) != before.pixel(30, 5));
            // Localisé : un clic à gauche seulement, le rayon (10 % de 40 = 4 px) ne touche pas la droite
            dlg->findChild<QToolButton*>(QStringLiteral("replacePick0"))->click();
            imagepick::clickAt(screenAt(2, 5));
            imagepick::stop();
            dlg->findChild<QCheckBox*>(QStringLiteral("replaceLocalized"))->setChecked(true);
            QTRY_VERIFY(d.layer(0).pixels.pixel(30, 5) == before.pixel(30, 5));
            QVERIFY(d.layer(0).pixels.pixel(2, 5) != before.pixel(2, 5));
            QVERIFY(d.layer(0).pixels.pixel(15, 5) == before.pixel(15, 5));
            // Résultat : le sélecteur règle les curseurs pour mener la couleur choisie sur la sienne
            auto* result = static_cast<ColorSwatch*>(dlg->findChild<QPushButton*>(QStringLiteral("replaceResult")));
            result->setColor(QColor(60, 100, 80));
            auto* color = static_cast<ColorSwatch*>(dlg->findChild<QPushButton*>(QStringLiteral("color")));
            QCOMPARE(color->color(), QColor(60, 80, 100));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.replaceColor"))->trigger();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Remplacement de couleur"));
        const img::Rgba8 got = d.layer(0).pixels.pixel(2, 5);
        QVERIFY2(std::abs(got.r - 60) <= 3 && std::abs(got.g - 100) <= 3 && std::abs(got.b - 80) <= 3, qPrintable(QStringLiteral("%1 %2 %3").arg(got.r).arg(got.g).arg(got.b)));
        QCOMPARE(d.layer(0).pixels.pixel(30, 5), before.pixel(30, 5));
    }

    // Niveaux et Courbes › Auto et Options… (options de correction automatique des couleurs)
    void autoOptions()
    {
        for (const char* k : {"autoAlgorithm", "autoSnapNeutral", "autoShadowClip", "autoHighlightClip", "autoShadow", "autoMidtone", "autoHighlight"})
            QSettings().remove(QStringLiteral("adjust/") + QLatin1String(k));
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 20, 30}, {60, 80, 100, 255});
        d.layer(0).pixels.fillRect({20, 0, 20, 30}, {200, 150, 120, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        const auto left = [&] { return d.layer(0).pixels.pixel(5, 5); };
        const auto right = [&] { return d.layer(0).pixels.pixel(30, 5); };
        // Contraste par couche (par défaut) : chaque couche s'étire, la gauche devient noire et la droite blanche
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto closeAnyway = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            dlg->findChild<QPushButton*>(QStringLiteral("levelsAuto"))->click();
            QTRY_COMPARE(left(), (img::Rgba8{0, 0, 0, 255}));
            QCOMPARE(right(), (img::Rgba8{255, 255, 255, 255}));
            // Options… : contraste monochrome en direct ; Annuler revient au résultat d'avant
            QTimer::singleShot(0, [&] {
                auto* options = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(options && options->objectName() == QStringLiteral("autoOptions"));
                const auto closeOptions = qScopeGuard([options] {
                    if (options->isVisible()) options->reject();
                });
                QVERIFY(!options->findChild<QRadioButton*>(QStringLiteral("autoAlgorithm3"))->isEnabled());
                if (qEnvironmentVariableIsSet("IMAGINE_CAPTURES"))
                    options->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/options-auto.png"));
                options->findChild<QRadioButton*>(QStringLiteral("autoAlgorithm0"))->click();
                QTRY_VERIFY(left().g > 20);
                options->reject();
            });
            dlg->findChild<QPushButton*>(QStringLiteral("levelsAutoOptions"))->click();
            QTRY_COMPARE(left(), (img::Rgba8{0, 0, 0, 255}));
            // Options… : cible des ombres gris 40, enregistrée par défaut
            QTimer::singleShot(0, [&] {
                auto* options = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(options);
                const auto closeOptions = qScopeGuard([options] {
                    if (options->isVisible()) options->reject();
                });
                static_cast<ColorSwatch*>(options->findChild<QPushButton*>(QStringLiteral("autoShadow")))->setColor(QColor(40, 40, 40));
                QTRY_COMPARE(left(), (img::Rgba8{40, 40, 40, 255}));
                options->findChild<QCheckBox*>(QStringLiteral("autoSave"))->setChecked(true);
                options->accept();
            });
            dlg->findChild<QPushButton*>(QStringLiteral("levelsAutoOptions"))->click();
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.levels"))->trigger();
        QCOMPARE(left(), (img::Rgba8{40, 40, 40, 255}));
        s->undo();
        // Courbes › Auto : les options enregistrées valent aussi ici
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto closeAnyway = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            dlg->findChild<QPushButton*>(QStringLiteral("curvesAuto"))->click();
            QTRY_COMPARE(left(), (img::Rgba8{40, 40, 40, 255}));
            QCOMPARE(right(), (img::Rgba8{255, 255, 255, 255}));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.curves"))->trigger();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Courbes"));
        for (const char* k : {"autoAlgorithm", "autoSnapNeutral", "autoShadowClip", "autoHighlightClip", "autoShadow", "autoMidtone", "autoHighlight"})
            QSettings().remove(QStringLiteral("adjust/") + QLatin1String(k));
    }

    // Courbes au crayon : un trait horizontal en haut met tout au blanc ; Lisser ; retour aux points
    void curvesPencil()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(20, 10, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 20, 10}, {200, 100, 0, 255});
        s->pixelsChanged(QRect(0, 0, 20, 10));
        s->commit(QStringLiteral("Remplir"));
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto closeAnyway = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            auto* smooth = dlg->findChild<QPushButton*>(QStringLiteral("curvesSmooth"));
            QVERIFY(smooth && !smooth->isEnabled());
            dlg->findChild<QToolButton*>(QStringLiteral("curvePencilMode"))->click();
            QVERIFY(smooth->isEnabled());
            QWidget* curve = dlg->findChild<QWidget*>(QStringLiteral("curve"));
            // Un trait de gauche à droite, tout en haut : tout devient blanc
            QTest::mousePress(curve, Qt::LeftButton, {}, QPoint(1, 1));
            for (int x = 20; x < curve->width(); x += 20) {
                QMouseEvent move(QEvent::MouseMove, QPointF(x, 1), curve->mapToGlobal(QPointF(x, 1)), Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(curve, &move);
            }
            QTest::mouseRelease(curve, Qt::LeftButton, {}, QPoint(curve->width() - 2, 1));
            QTRY_COMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{255, 255, 255, 255}));
            // Maj + clic en bas à droite : un segment droit, du blanc au noir ; 200 descend
            QTest::mouseClick(curve, Qt::LeftButton, {}, QPoint(curve->width() / 2, 1));
            QTest::mouseClick(curve, Qt::LeftButton, Qt::ShiftModifier, QPoint(curve->width() - 2, curve->height() - 2));
            QTRY_VERIFY(d.layer(0).pixels.pixel(5, 5).r < 150);
            const int before = d.layer(0).pixels.pixel(5, 5).r;
            smooth->click(); // 200 est sur la partie droite du segment : il ne bouge pas
            QTest::qWait(20);
            QVERIFY(std::abs(d.layer(0).pixels.pixel(5, 5).r - before) <= 1);
            // Retour aux points : la courbe garde à peu près la même forme
            dlg->findChild<QToolButton*>(QStringLiteral("curvePointsMode"))->click();
            QVERIFY(!smooth->isEnabled());
            QTRY_VERIFY(std::abs(d.layer(0).pixels.pixel(5, 5).r - before) <= 8);
            if (qEnvironmentVariableIsSet("IMAGINE_CAPTURES")) {
                dlg->findChild<QToolButton*>(QStringLiteral("curvePencilMode"))->click();
                dlg->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/courbes-crayon.png"));
            }
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.curves"))->trigger();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Courbes"));
        QVERIFY(d.layer(0).pixels.pixel(5, 5).r < 150);
    }

    // Éditeur de dégradé : ouvert depuis l'outil Dégradé, la Courbe de transfert et le remplissage en dégradé
    void gradientEditor()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        QTest::keyClick(&w, Qt::Key_G);
        w.tools().tool = Tool::Gradient;
        w.tools().foreground = Qt::black;
        w.tools().background = Qt::white;
        auto* preview = w.findChild<OptionsBar*>()->findChild<QToolButton*>(QStringLiteral("gradientPreview"));
        QVERIFY(preview);
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("gradientEditor"));
            const auto closeAnyway = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            if (qEnvironmentVariableIsSet("IMAGINE_CAPTURES"))
                dlg->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/editeur-degrade.png"));
            auto* bar = dlg->findChild<GradientBar*>(QStringLiteral("gradientBar"));
            QVERIFY(bar);
            QCOMPARE(bar->gradient().colors.size(), size_t{2});
            // Un clic sous la barre, aux deux tiers (au milieu se trouve le losange du milieu) : un arrêt de couleur
            const QRect r = bar->barRect();
            QTest::mouseClick(bar, Qt::LeftButton, {}, QPoint(r.left() + r.width() * 2 / 3, r.bottom() + 8));
            QCOMPARE(bar->gradient().colors.size(), size_t{3});
            QCOMPARE(bar->selection().index, 1);
            static_cast<ColorSwatch*>(dlg->findChild<QPushButton*>(QStringLiteral("stopColor")))->setColor(QColor(255, 0, 0));
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("colorLocation"))->setValue(25);
            QCOMPARE(bar->gradient().colors[1].source, img::GradientPreset::Source::Rgb);
            QVERIFY(std::abs(bar->gradient().colors[1].location - 0.25f) < 1e-4f);
            // Milieu du premier segment à 30 %
            bar->select({GradientBar::Row::Color, 0, true});
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("colorLocation"))->setValue(30);
            QVERIFY(std::abs(bar->gradient().colorMidpoints[0] - 0.3f) < 1e-4f);
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("gradientSmoothness"))->setValue(50);
            // Un arrêt d'opacité à 40 % au milieu, puis tiré loin de la barre : supprimé
            QTest::mouseClick(bar, Qt::LeftButton, {}, QPoint(r.left() + r.width() * 2 / 3, r.top() - 6));
            QCOMPARE(bar->gradient().opacity.size(), size_t{3});
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("stopOpacity"))->setValue(40);
            QVERIFY(std::abs(bar->gradient().opacity[1].second - 0.4f) < 1e-4f);
            const QPoint at = bar->markerPoint(bar->selection());
            QTest::mousePress(bar, Qt::LeftButton, {}, at);
            QMouseEvent move(QEvent::MouseMove, QPointF(at.x(), at.y() - 60), bar->mapToGlobal(QPointF(at.x(), at.y() - 60)), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(bar, &move);
            QTest::mouseRelease(bar, Qt::LeftButton, {}, QPoint(at.x(), at.y() - 60));
            QCOMPARE(bar->gradient().opacity.size(), size_t{2});
            dlg->accept();
        });
        preview->click();
        const img::GradientPreset& g = w.tools().gradient.preset;
        QCOMPARE(g.colors.size(), size_t{3});
        QCOMPARE(g.colors[1].rgb, (std::array<float, 3>{1, 0, 0}));
        QVERIFY(std::abs(g.smoothness - 0.5f) < 1e-4f && std::abs(g.colorMidpoints[0] - 0.3f) < 1e-4f);
        // Courbe de transfert : un dégradé prédéfini choisi dans l'éditeur, puis la méthode Perceptive
        d.layer(0).pixels.fillRect({0, 0, 40, 30}, {128, 128, 128, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto closeAnyway = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            QTRY_VERIFY(std::abs(d.layer(0).pixels.pixel(5, 5).r - 128) <= 2); // noir → blanc : le gris reste
            auto* method = dlg->findChild<QComboBox*>(QStringLiteral("gradientMethod"));
            QVERIFY(method && method->isEnabled() && method->count() == 4);
            method->setCurrentIndex(0); // Perceptive : plus sombre au milieu
            QTRY_VERIFY(d.layer(0).pixels.pixel(5, 5).r < 110);
            method->setCurrentIndex(2);
            QTRY_VERIFY(std::abs(d.layer(0).pixels.pixel(5, 5).r - 128) <= 2);
            QTimer::singleShot(0, [&] {
                auto* editor = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(editor && editor->objectName() == QStringLiteral("gradientEditor"));
                const auto closeEditor = qScopeGuard([editor] {
                    if (editor->isVisible()) editor->reject();
                });
                auto* bar = editor->findChild<GradientBar*>(QStringLiteral("gradientBar"));
                bar->select({GradientBar::Row::Color, 0, true});
                editor->findChild<QDoubleSpinBox*>(QStringLiteral("colorLocation"))->setValue(25); // le gris du milieu s'éclaircit
                QTRY_VERIFY(d.layer(0).pixels.pixel(5, 5).r > 150);
                editor->accept();
            });
            dlg->findChild<QWidget*>(QStringLiteral("gradientStrip"))->setFocus();
            QTest::mouseClick(dlg->findChild<QWidget*>(QStringLiteral("gradientStrip")), Qt::LeftButton);
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.gradientMap"))->trigger();
        QVERIFY(d.layer(0).pixels.pixel(5, 5).r > 150);
    }

    // Noir et blanc › Auto : le rouge et le vert, du même gris avec les poids par défaut, sont séparés
    void blackWhiteAuto()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 20, 30}, {204, 51, 51, 255});
        d.layer(0).pixels.fillRect({20, 0, 20, 30}, {51, 204, 51, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        const auto grays = [&] { return std::pair(d.layer(0).pixels.pixel(5, 5).r, d.layer(0).pixels.pixel(30, 5).r); };
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto closeAnyway = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            QTRY_COMPARE(grays().first, grays().second); // même gris avec les poids par défaut
            auto* autoButton = dlg->findChild<QPushButton*>(QStringLiteral("bwAuto"));
            QVERIFY(autoButton && autoButton->isEnabled());
            autoButton->click();
            QTRY_VERIFY(std::abs(grays().first - grays().second) > 8);
            // Deuxième clic : même résultat (l'image d'avant l'aperçu)
            const auto first = grays();
            autoButton->click();
            QTest::qWait(20);
            QCOMPARE(grays(), first);
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.blackWhite"))->trigger();
        QVERIFY(std::abs(grays().first - grays().second) > 8);
    }

    void clippingMask()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        s->addLayer();
        d.layer(1).pixels.fillRect({0, 0, 20, 30}, {0, 0, 255, 255});
        s->addLayer();
        d.layer(2).pixels.fillRect({0, 0, 40, 30}, {255, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        QAction* clip = w.command(QStringLiteral("layer.createClippingMask"));
        QVERIFY(clip->isEnabled());
        QCOMPARE(clip->text(), QStringLiteral("Créer un masque d'écrêtage"));
        QTest::keyClick(&w, Qt::Key_G, Qt::ControlModifier | Qt::AltModifier);
        QVERIFY(d.layer(2).clipped);
        QCOMPARE(clip->text(), QStringLiteral("Annuler le masque d'écrêtage"));
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Créer un masque d'écrêtage"));
        const QImage shown = s->render();
        QCOMPARE(shown.pixelColor(5, 5), QColor(255, 0, 0));
        QCOMPARE(shown.pixelColor(30, 5).alpha(), 0); // hors de la base : rien
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
            QTest::qWait(50);
            w.findChild<QListWidget*>()->parentWidget()->grab().save(shots + QStringLiteral("/ecretage.png"));
        }
        // Alt + clic sur la ligne entre deux calques (Photoshop) : annule, puis écrête de nouveau ; sur le nom : rien
        auto* list = w.findChild<QListWidget*>();
        QTest::qWait(20);
        const QRect row = list->visualItemRect(list->item(0));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::AltModifier, QPoint(row.left() + 160, row.bottom() - 1));
        QTRY_VERIFY(!d.layer(2).clipped);
        const QRect below = list->visualItemRect(list->item(1));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::AltModifier, QPoint(below.left() + 160, below.top() + 1));
        QTRY_VERIFY(d.layer(2).clipped);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::AltModifier, QPoint(row.left() + 160, row.center().y()));
        QTest::qWait(20);
        QVERIFY(d.layer(2).clipped);
        s->setActiveLayer(2);
        s->toggleClipping();
        QVERIFY(!d.layer(2).clipped);
        // Le calque le plus bas ne peut pas être écrêté
        s->setActiveLayer(0);
        QVERIFY(!clip->isEnabled());

        // Fond du panneau Calques : opacité de fond du calque actif, un état « Opacité du fond »
        s->setActiveLayer(2);
        QTest::qWait(20);
        auto* fill = w.findChild<QSpinBox*>(QStringLiteral("fill"));
        QVERIFY(fill && fill->isEnabled());
        fill->setValue(50);
        QCOMPARE(int(d.layer(2).fillOpacity), 127);
        QTRY_COMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Opacité du fond"));
        QCOMPARE(int(d.layer(2).opacity), 255);
    }

    void adjustments()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 40, 30}, {200, 100, 0, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        QVERIFY(w.command(QStringLiteral("image.adjustments.invert"))->isEnabled());
        QTest::keyClick(&w, Qt::Key_I, Qt::ControlModifier);
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{55, 155, 255, 255}));
        QCOMPARE(label(), QStringLiteral("Négatif"));
        w.command(QStringLiteral("image.adjustments.desaturate"))->trigger();
        const img::Rgba8 grey = d.layer(0).pixels.pixel(5, 5);
        QVERIFY(grey.r == grey.g && grey.g == grey.b);
        QCOMPARE(label(), QStringLiteral("Désaturation"));
        s->undo();
        s->undo();
        const int states = s->history().count();

        // Isohélie : l'aperçu suit le champ ; Annuler rend les pixels sans état d'historique
        const auto inDialog = [](std::function<void(QDialog*)> act) {
            QTimer::singleShot(0, [act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                act(dlg);
            });
        };
        inDialog([&](QDialog* dlg) {
            auto* levels = dlg->findChild<QDoubleSpinBox*>();
            levels->setValue(2);
            QTest::qWait(20); // l'aperçu part au tour de boucle suivant
            QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{255, 0, 0, 255})); // aperçu : 200 → 255, 100 → 0
            dlg->reject();
        });
        w.command(QStringLiteral("image.adjustments.posterize"))->trigger();
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{200, 100, 0, 255}));
        QCOMPARE(s->history().count(), states);
        QVERIFY(!s->previewing());

        // Teinte/Saturation validée : un état « Teinte/Saturation »
        inDialog([&](QDialog* dlg) {
            for (QDoubleSpinBox* f : dlg->findChildren<QDoubleSpinBox*>())
                if (f->accessibleName() == QStringLiteral("Saturation :")) f->setValue(-100);
            const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
            if (!shots.isEmpty()) dlg->grab().save(shots + QStringLiteral("/teinte-saturation.png"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.hueSaturation"))->trigger();
        const img::Rgba8 hs = d.layer(0).pixels.pixel(5, 5);
        QVERIFY(hs.r == hs.g && hs.g == hs.b);
        QCOMPARE(label(), QStringLiteral("Teinte/Saturation"));

        // Niveaux : noir d'entrée à 100, le rouge 200 baisse, le vert 100 devient noir
        s->undo();
        inDialog([&](QDialog* dlg) {
            dlg->findChildren<QSpinBox*>().at(0)->setValue(100);
            const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
            if (!shots.isEmpty()) dlg->grab().save(shots + QStringLiteral("/niveaux.png"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.levels"))->trigger();
        QCOMPARE(label(), QStringLiteral("Niveaux"));
        QVERIFY(std::abs(d.layer(0).pixels.pixel(5, 5).r - 165) <= 1 && d.layer(0).pixels.pixel(5, 5).g == 0);
        s->undo();
        // Courbes : un point au milieu, tiré vers le haut, éclaircit
        inDialog([&](QDialog* dlg) {
            auto* curve = dlg->findChild<QWidget*>(QStringLiteral("curve"));
            QTest::mousePress(curve, Qt::LeftButton, {}, QPoint(129, 129));
            QTest::mouseMove(curve, QPoint(129, 60));
            QTest::mouseRelease(curve, Qt::LeftButton, {}, QPoint(129, 60));
            const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
            if (!shots.isEmpty()) dlg->grab().save(shots + QStringLiteral("/courbes.png"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.curves"))->trigger();
        QCOMPARE(label(), QStringLiteral("Courbes"));
        QVERIFY(d.layer(0).pixels.pixel(5, 5).g > 150);
        s->undo();
        s->commit(QStringLiteral("Remplir"));

        // Les cinq boîtes suivantes : chacune valide un état à son nom ; capture de chaque boîte
        const auto shoot = [](QDialog* dlg, const QString& name) {
            const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
            if (!shots.isEmpty()) dlg->grab().save(shots + QLatin1Char('/') + name + QStringLiteral(".png"));
        };
        // Mélangeur de couches monochrome : gris d'après le rouge seul
        inDialog([&](QDialog* dlg) {
            dlg->findChild<QCheckBox*>(QStringLiteral("monochrome"))->setChecked(true);
            shoot(dlg, QStringLiteral("melangeur"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.channelMixer"))->trigger();
        QCOMPARE(label(), QStringLiteral("Mélangeur de couches"));
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{200, 200, 200, 255}));
        s->undo();
        // Balance des couleurs : tons moyens, Cyan–Rouge +50 relève le rouge… mais le préserve de luminosité
        // baisse le vert et le bleu
        inDialog([&](QDialog* dlg) {
            dlg->findChild<QSpinBox*>(QStringLiteral("balance2"))->setValue(100);
            shoot(dlg, QStringLiteral("balance"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.colorBalance"))->trigger();
        QCOMPARE(label(), QStringLiteral("Balance des couleurs"));
        QVERIFY(d.layer(0).pixels.pixel(5, 5) != (img::Rgba8{200, 100, 0, 255}));
        s->undo();
        // Noir et blanc, Filtre photo, Vibrance : un état chacun
        const std::pair<const char*, const char*> others[] = {{"image.adjustments.blackWhite", "noir-et-blanc"},
                                                              {"image.adjustments.photoFilter", "filtre-photo"},
                                                              {"image.adjustments.vibrance", "vibrance"}};
        for (const auto& [id, shot] : others) {
            const QString name = QString::fromLatin1(shot);
            inDialog([&, name](QDialog* dlg) {
                if (auto* tint = dlg->findChild<QCheckBox*>(QStringLiteral("tint"))) tint->setChecked(true);
                for (QDoubleSpinBox* f : dlg->findChildren<QDoubleSpinBox*>())
                    if (f->accessibleName() == QStringLiteral("Vibrance :")) f->setValue(-100);
                shoot(dlg, name);
                dlg->accept();
            });
            w.command(QLatin1String(id))->trigger();
            QVERIFY2(d.layer(0).pixels.pixel(5, 5) != (img::Rgba8{200, 100, 0, 255}), id);
            s->undo();
        }
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{200, 100, 0, 255}));
        // Courbe de transfert de dégradé : du premier plan (noir) à l'arrière-plan (blanc), soit la luminosité
        inDialog([&](QDialog* dlg) {
            shoot(dlg, QStringLiteral("degrade"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.gradientMap"))->trigger();
        QCOMPARE(label(), QStringLiteral("Courbe de transfert de dégradé"));
        QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{119, 119, 119, 255}));
        s->undo();
        // Correction sélective : Rouges, Cyan +100 en absolu retire du rouge
        inDialog([&](QDialog* dlg) {
            dlg->findChild<QRadioButton*>(QStringLiteral("absolute"))->setChecked(true);
            for (QDoubleSpinBox* f : dlg->findChildren<QDoubleSpinBox*>())
                if (f->accessibleName() == QStringLiteral("Cyan :")) f->setValue(100);
            shoot(dlg, QStringLiteral("selective"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.selectiveColor"))->trigger();
        QCOMPARE(label(), QStringLiteral("Correction sélective"));
        QVERIFY(d.layer(0).pixels.pixel(5, 5).r < 200);
        s->undo();

        // Tons foncés/Tons clairs : par défaut, éclaircit les tons foncés (le vert 100 remonte) ; plus d'options
        inDialog([&](QDialog* dlg) {
            shoot(dlg, QStringLiteral("tons-reduit"));
            dlg->findChild<QCheckBox*>(QStringLiteral("more"))->setChecked(true);
            shoot(dlg, QStringLiteral("tons"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.shadowsHighlights"))->trigger();
        QCOMPARE(label(), QStringLiteral("Tons foncés/Tons clairs"));
        QVERIFY(d.layer(0).pixels.pixel(5, 5) != (img::Rgba8{200, 100, 0, 255}));
        s->undo();
        // Aperçu décoché : les pixels d'avant pendant la boîte
        inDialog([&](QDialog* dlg) {
            dlg->findChild<QCheckBox*>(QStringLiteral("preview"))->setChecked(false);
            QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{200, 100, 0, 255}));
            dlg->reject();
        });
        w.command(QStringLiteral("image.adjustments.vibrance"))->trigger();

        // Correspondance de couleurs : une table .cube chargée (négatif), retenue dans la liste
        {
            const QString cube = QDir::temp().filePath(QStringLiteral("imagine-negatif.cube"));
            QFile f(cube);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("LUT_3D_SIZE 2\n1 1 1\n0 1 1\n1 0 1\n0 0 1\n1 1 0\n0 1 0\n1 0 0\n0 0 0\n");
            f.close();
            QSettings().setValue(QStringLiteral("adjust/luts"), QStringList{cube});
            inDialog([&](QDialog* dlg) {
                auto* luts = dlg->findChild<QComboBox*>(QStringLiteral("luts"));
                QCOMPARE(luts->count(), 3); // Charger…, séparateur, le fichier
                emit luts->activated(2);
                for (QCheckBox* c : dlg->findChildren<QCheckBox*>())
                    if (c->text() == QStringLiteral("Simuler")) c->setChecked(false);
                shoot(dlg, QStringLiteral("lut"));
                dlg->accept();
            });
            w.command(QStringLiteral("image.adjustments.colorLookup"))->trigger();
            QCOMPARE(label(), QStringLiteral("Correspondance de couleurs"));
            QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{55, 155, 255, 255}));
            s->undo();
            QFile::remove(cube);
            QSettings().remove(QStringLiteral("adjust/luts"));
        }
        // Remplacement de couleur : la couleur de premier plan est la couleur choisie ; Teinte +120°
        w.tools().foreground = QColor(200, 100, 0);
        inDialog([&](QDialog* dlg) {
            for (QDoubleSpinBox* f : dlg->findChildren<QDoubleSpinBox*>())
                if (f->accessibleName() == QStringLiteral("Teinte :")) f->setValue(120);
            shoot(dlg, QStringLiteral("remplacement"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.replaceColor"))->trigger();
        QCOMPARE(label(), QStringLiteral("Remplacement de couleur"));
        {
            const img::Rgba8 q = d.layer(0).pixels.pixel(5, 5);
            QVERIFY(q.g > q.r && q.g > q.b); // orange → vert
        }
        s->undo();
        w.tools().foreground = Qt::black;
        // Correspondance de la couleur : Neutraliser retire la dominante orange
        inDialog([&](QDialog* dlg) {
            QCOMPARE(dlg->findChild<QComboBox*>(QStringLiteral("source"))->count(), 2); // Aucun, ce document
            dlg->findChild<QCheckBox*>(QStringLiteral("neutralize"))->setChecked(true);
            shoot(dlg, QStringLiteral("correspondance"));
            dlg->accept();
        });
        w.command(QStringLiteral("image.adjustments.matchColor"))->trigger();
        QCOMPARE(label(), QStringLiteral("Correspondance de la couleur"));
        {
            const img::Rgba8 q = d.layer(0).pixels.pixel(5, 5);
            QVERIFY(std::abs(q.r - q.g) <= 3 && std::abs(q.g - q.b) <= 3);
        }
        s->undo();

        // Virage HDR : annulé, le calque revient ; validé, l'image est aplatie en un seul état « Virage HDR »
        {
            const int before = s->history().index();
            inDialog([&](QDialog* dlg) {
                QVERIFY(d.layer(0).background); // aperçu sur l'image aplatie
                dlg->reject();
            });
            w.command(QStringLiteral("image.adjustments.hdrToning"))->trigger();
            QVERIFY(!d.layer(0).background);
            QCOMPARE(d.layer(0).pixels.pixel(5, 5), (img::Rgba8{200, 100, 0, 255}));
            inDialog([&](QDialog* dlg) {
                shoot(dlg, QStringLiteral("hdr"));
                dlg->accept();
            });
            w.command(QStringLiteral("image.adjustments.hdrToning"))->trigger();
            QCOMPARE(label(), QStringLiteral("Virage HDR"));
            QCOMPARE(s->history().index(), before + 1);
            QVERIFY(d.layer(0).background && d.layerCount() == 1);
            QVERIFY(d.layer(0).pixels.pixel(5, 5) != (img::Rgba8{200, 100, 0, 255}));
            s->undo();
            QVERIFY(!d.layer(0).background);
            // Grisé avec une sélection
            s->selectAll();
            QVERIFY(!w.command(QStringLiteral("image.adjustments.hdrToning"))->isEnabled());
            s->deselect();
        }

        // Egaliser avec une sélection : la boîte demande la zone
        d.layer(0).pixels.fillRect({0, 0, 20, 30}, {50, 50, 50, 255});
        s->selectAll();
        inDialog([](QDialog* dlg) { dlg->accept(); });
        w.command(QStringLiteral("image.adjustments.equalize"))->trigger();
        QCOMPARE(label(), QStringLiteral("Egaliser"));

        // Un groupe n'a pas de pixels : les réglages sont grisés
        s->newGroup(QStringLiteral("Groupe 1"));
        QVERIFY(!w.command(QStringLiteral("image.adjustments.invert"))->isEnabled());
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Fenêtre comme PhotoCraft : barre de titre d'Imagine (menus, titre du document, boutons), colonne de panneaux
    // réduits en icônes à la place des onglets du bord, ombre sous l'image.
    void windowChrome()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QVERIFY(w.windowFlags() & Qt::FramelessWindowHint);
        QCOMPARE(w.menuWidget(), static_cast<QWidget*>(w.titleBar()));
        QVERIFY(w.titleBar()->isAncestorOf(w.menuBar()));
        QCOMPARE(w.findChildren<CaptionButton*>().size(), 3);
        QCOMPARE(w.windowTitle(), QStringLiteral("Imagine"));
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        QCOMPARE(w.windowTitle(), canvas->session()->title());
        canvas->session()->addLayer();
        QVERIFY(w.windowTitle().endsWith(QStringLiteral("  \u2022"))); // modifié : un point, comme PhotoCraft

        // Fenêtre › Historique ouvre le volet de son groupe à gauche de la colonne ; Échap le referme
        PanelIcons* icons = w.panelIcons();
        QVERIFY(icons->isVisible());
        QVERIFY(icons->width() <= 40);
        QVERIFY(w.findChildren<ads::CAutoHideTab*>().isEmpty()); // plus d'onglets verticaux sur le bord
        w.command(QStringLiteral("window.panel.history"))->trigger();
        QCOMPARE(icons->openPanel(), QStringLiteral("history"));
        QWidget* flyout = icons->flyout();
        QVERIFY(flyout && flyout->isVisible());
        QVERIFY(w.command(QStringLiteral("window.panel.history"))->isChecked());
        QVERIFY(flyout->geometry().right() < icons->mapTo(&w, QPoint(0, 0)).x());
        auto* tabs = flyout->findChild<QTabBar*>();
        QCOMPARE(tabs->count(), 3); // Historique, Actions, Compositions de calques
        QCOMPARE(tabs->tabText(tabs->currentIndex()), QStringLiteral("Historique"));
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) w.grab().save(shots + QStringLiteral("/volet.png"));
        QTest::keyClick(&w, Qt::Key_Escape);
        QVERIFY(!icons->flyout());
        QVERIFY(!w.command(QStringLiteral("window.panel.history"))->isChecked());
        // Un clic ailleurs laisse le volet ouvert (« Réduire automatiquement les panneaux d'icônes » est désactivé par
        // défaut, comme dans Photoshop et PhotoCraft) ; un clic sur son icône le referme
        QVERIFY(!Preferences().autoCollapseIconPanels);
        w.command(QStringLiteral("window.panel.navigator"))->trigger();
        QVERIFY(icons->flyout());
        QTest::mouseClick(canvas, Qt::LeftButton, {}, QPoint(5, 5));
        QVERIFY(icons->flyout());
        w.command(QStringLiteral("window.panel.navigator"))->trigger();
        QVERIFY(!icons->flyout());
        // Préférence activée : un clic ailleurs le referme
        icons->setAutoCollapse(true);
        w.command(QStringLiteral("window.panel.navigator"))->trigger();
        QVERIFY(icons->flyout());
        QTest::mouseClick(canvas, Qt::LeftButton, {}, QPoint(5, 5));
        QVERIFY(!icons->flyout());
        icons->setAutoCollapse(false);
        // Groupe masqué (un espace qui ne le montre pas) : Fenêtre › Navigation fait reparaître son icône et ouvre
        // le volet à côté d'elle
        icons->setShown({QStringLiteral("history")});
        QVERIFY(!icons->isRevealed(QStringLiteral("navigator")));
        w.command(QStringLiteral("window.panel.navigator"))->trigger();
        QVERIFY(icons->isRevealed(QStringLiteral("navigator")));
        QCOMPARE(icons->openPanel(), QStringLiteral("navigator"));
        QTest::keyClick(&w, Qt::Key_Escape);
        QVERIFY(!icons->flyout());

        // La colonne occupe toute la place que le séparateur lui réserve : pas d'espace vide à sa droite
        {
            QWidget* area = icons->parentWidget();
            while (area && !qobject_cast<ads::CDockAreaWidget*>(area)) area = area->parentWidget();
            QVERIFY(area);
            auto* splitter = qobject_cast<QSplitter*>(area->parentWidget());
            QVERIFY(splitter);
            QTRY_COMPARE(splitter->sizes()[splitter->indexOf(area)], area->width());
        }
        // Glisser l'icône Navigation hors de la colonne : le panneau devient un panneau ordinaire (flottant) ;
        // l'icône disparaît, ses voisines restent. Fermé, il revient dans la colonne.
        // (une fenêtre flottante n'est pas une enfant de la fenêtre : on passe par le gestionnaire)
        const auto dockOf = [&](const char* id) { return w.findChild<ads::CDockManager*>()->findDockWidget(QLatin1String(id)); };
        const auto iconOf = [&](const QString& title) -> QToolButton* {
            for (auto* b : icons->findChildren<QToolButton*>())
                if (b->accessibleName() == title) return b;
            return nullptr;
        };
        const auto drag = [&](QWidget* from, QPoint at) {
            QTest::mousePress(from, Qt::LeftButton, {}, at);
            QTest::mouseMove(from, at + QPoint(-40, 10));
            QTest::mouseMove(icons, icons->mapFromGlobal(from->mapToGlobal(at + QPoint(-200, 60))));
            QTest::mouseRelease(icons, Qt::LeftButton, {}, icons->mapFromGlobal(from->mapToGlobal(at + QPoint(-200, 60))));
        };
        ads::CDockWidget* navigatorDock = dockOf("navigator");
        QVERIFY(navigatorDock && navigatorDock->isClosed());
        for (QWidget* top : QApplication::topLevelWidgets()) QVERIFY(!qobject_cast<ads::CFloatingDockContainer*>(top) || !top->isVisible());
        QToolButton* navigatorIcon = iconOf(QStringLiteral("Navigation"));
        QVERIFY(navigatorIcon && navigatorIcon->isVisible());
        drag(navigatorIcon, QPoint(15, 15));
        QVERIFY(icons->isDetached(QStringLiteral("navigator")));
        QVERIFY(!navigatorDock->isClosed());
        QVERIFY(navigatorDock->isFloating());
        QVERIFY(navigatorDock->widget() && qobject_cast<NavigatorPanel*>(navigatorDock->widget()));
        QVERIFY(navigatorDock->widget()->isVisibleTo(navigatorDock)); // pas un panneau vide
        QVERIFY(navigatorDock->widget()->isVisible());
        // Tab deux fois : les panneaux reviennent, Navigation toujours hors de la colonne, avec son contenu
        w.togglePanels(false);
        w.togglePanels(false);
        QVERIFY(icons->isDetached(QStringLiteral("navigator")));
        QVERIFY(!navigatorDock->isClosed());
        QVERIFY(navigatorDock->widget()->isVisibleTo(navigatorDock));
        QVERIFY(!navigatorIcon->isVisible());
        QVERIFY(iconOf(QStringLiteral("Histogramme"))->isVisible());
        QVERIFY(w.command(QStringLiteral("window.panel.navigator"))->isChecked());
        w.command(QStringLiteral("window.panel.histogram"))->trigger(); // le volet n'a plus que ses deux voisins
        QCOMPARE(icons->flyout()->findChild<QTabBar*>()->count(), 2);
        // Un onglet du volet se tire aussi : Informations sort à son tour
        {
            auto* bar = icons->flyout()->findChild<QTabBar*>();
            drag(bar, bar->tabRect(1).center());
            QVERIFY(icons->isDetached(QStringLiteral("info")));
            QVERIFY(!icons->flyout());
            QVERIFY(!dockOf("info")->isClosed());
        }
        navigatorDock->toggleView(false); // fermé : retour dans la colonne
        QVERIFY(!icons->isDetached(QStringLiteral("navigator")));
        QVERIFY(navigatorIcon->isVisible());
        QVERIFY(!w.command(QStringLiteral("window.panel.navigator"))->isChecked());
        w.command(QStringLiteral("window.panel.navigator"))->trigger();
        QCOMPARE(icons->openPanel(), QStringLiteral("navigator"));
        QCOMPARE(icons->flyout()->findChild<QTabBar*>()->count(), 2); // Navigation, Histogramme
        QTest::keyClick(&w, Qt::Key_Escape);
        // Espace verrouillé : rien ne sort de la colonne
        w.command(QStringLiteral("workspace.lock"))->trigger();
        drag(navigatorIcon, QPoint(15, 15));
        QVERIFY(!icons->isDetached(QStringLiteral("navigator")));
        w.command(QStringLiteral("workspace.lock"))->trigger();
        // Réinitialiser l'espace remet tout dans la colonne
        w.command(QStringLiteral("workspace.reset"))->trigger();
        QVERIFY(!icons->isDetached(QStringLiteral("info")));
        QVERIFY(dockOf("info")->isClosed());
        QVERIFY(iconOf(QStringLiteral("Informations"))->isVisible());

        // Ombre : nulle loin de l'image, 27 % environ au milieu d'un côté, plus forte dessous que dessus
        const QRectF doc(100, 100, 400, 300);
        QVERIFY(CanvasWidget::shadowAlpha(doc, 60, 250) < 0.01);
        QVERIFY(std::abs(CanvasWidget::shadowAlpha(doc, 500.5, 250) - 0.27) < 0.03);
        QVERIFY(CanvasWidget::shadowAlpha(doc, 300, 401) > 2 * CanvasWidget::shadowAlpha(doc, 300, 99));
        canvas->session()->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Un panneau tiré hors de la colonne d'icônes y reste au lancement suivant, avec son contenu
    void detachedIconPanelPersists()
    {
        QSettings().remove(QStringLiteral("window/docks"));
        {
            MainWindow w;
            w.resize(1300, 850);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            PanelIcons* icons = w.panelIcons();
            QToolButton* icon = nullptr;
            for (auto* b : icons->findChildren<QToolButton*>())
                if (b->accessibleName() == QStringLiteral("Historique")) icon = b;
            QVERIFY(icon);
            QTest::mousePress(icon, Qt::LeftButton, {}, QPoint(15, 15));
            QTest::mouseMove(icon, QPoint(-30, 25));
            QTest::mouseRelease(icons, Qt::LeftButton, {}, QPoint(-150, 80));
            QVERIFY(icons->isDetached(QStringLiteral("history")));
            w.close();
        }
        MainWindow w;
        w.resize(1300, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        ads::CDockWidget* d = w.findChild<ads::CDockManager*>()->findDockWidget(QStringLiteral("history"));
        QVERIFY(d && !d->isClosed());
        QVERIFY(w.panelIcons()->isDetached(QStringLiteral("history")));
        QVERIFY(qobject_cast<HistoryPanel*>(d->widget()));
        QVERIFY(d->widget()->isVisibleTo(d));
        // Sa fenêtre flottante le contient bien, ouvert (sans contenu au relancement, ADS le laissait caché). La
        // fenêtre elle-même n'est pas contrôlée : hors écran, ADS la cache en la mettant au premier plan.
        QVERIFY(d->dockContainer()->isFloating());
        QCOMPARE(d->dockContainer()->openedDockWidgets().size(), 1);
        QVERIFY(d->isVisibleTo(d->dockContainer()->floatingWidget()));
        QVERIFY(w.command(QStringLiteral("window.panel.history"))->isChecked());
        QVERIFY(d->widget()->minimumHeight() >= 100); // ancré, il ne peut pas être écrasé à zéro
        w.command(QStringLiteral("workspace.reset"))->trigger();
        QVERIFY(!w.panelIcons()->isDetached(QStringLiteral("history")));
        w.close();
    }

    // Panneaux flottants rattachés à la fenêtre principale (xdg_toplevel.set_parent sous Wayland) : ils
    // restent devant elle, comme dans Photoshop, même quand elle est activée
    void floatingPanelsStayInFront()
    {
        QSettings().remove(QStringLiteral("window/docks"));
        MainWindow w;
        w.resize(1300, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* dm = w.findChild<ads::CDockManager*>();
        ads::CDockWidget* d = dm->findDockWidget(QStringLiteral("history"));
        QVERIFY(d);
        d->setFloating();
        ads::CFloatingDockContainer* floating = d->dockContainer()->floatingWidget();
        QVERIFY(floating);
        floating->show();
        QVERIFY(floating->windowHandle());
        QCOMPARE(floating->windowHandle()->transientParent(), w.windowHandle());
        // Panneau tiré de la colonne d'icônes : fenêtre flottante neuve, rattachée elle aussi
        PanelIcons* icons = w.panelIcons();
        QToolButton* icon = nullptr;
        for (auto* b : icons->findChildren<QToolButton*>())
            if (b->accessibleName() == QStringLiteral("Navigation")) icon = b;
        QVERIFY(icon);
        QTest::mousePress(icon, Qt::LeftButton, {}, QPoint(15, 15));
        QTest::mouseMove(icon, QPoint(-30, 25));
        QTest::mouseRelease(icons, Qt::LeftButton, {}, QPoint(-150, 80));
        ads::CDockWidget* nav = dm->findDockWidget(QStringLiteral("navigator"));
        QVERIFY(nav && nav->dockContainer()->isFloating());
        QWindow* navWindow = nav->dockContainer()->floatingWidget()->windowHandle();
        QVERIFY(navWindow);
        QCOMPARE(navWindow->transientParent(), w.windowHandle());
        w.close();
    }

    // Crayon (B) : bord net, effacement automatique ; gomme : modes Pinceau, Crayon et Pavé.
    // Paramètres de forme (F5) : sections de Photoshop, réglages de la forme de l'outil actif, trait elliptique
    void brushSettingsPanel()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        Session* s = canvas->session();
        s->addLayer();
        QTRY_VERIFY(canvas->width() > 50);
        QTest::keyClick(&w, Qt::Key_B);
        for (int i = 0; i < 5 && w.tools().tool != Tool::Brush; ++i) QTest::keyClick(&w, Qt::Key_B, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::Brush);
        // F5 ouvre le volet ; il est rangé avec Formes
        QAction* f5 = w.command(QStringLiteral("window.panel.brushSettings"));
        QVERIFY(f5 && f5->isEnabled());
        QCOMPARE(f5->shortcut(), QKeySequence(Qt::Key_F5));
        f5->trigger();
        QCOMPARE(w.panelIcons()->openPanel(), QStringLiteral("brushSettings"));
        auto* panel = w.findChild<BrushSettingsPanel*>();
        QVERIFY(panel && panel->isVisible());
        auto* sections = panel->findChild<QListWidget*>(QStringLiteral("brushSettingsSections"));
        QCOMPARE(sections->count(), 13);
        QCOMPARE(sections->item(0)->text(), QStringLiteral("Forme de la pointe"));
        QCOMPARE(sections->item(12)->text(), QStringLiteral("Protéger la texture"));
        QVERIFY(!(sections->item(3)->flags() & Qt::ItemIsEnabled)); // Texture : grisée
        // Forme de la pointe : la taille suit la barre d'options ; l'angle et l'arrondi vont à la forme du pinceau
        w.tools().brush.size = 40;
        w.tools().brush.hardness = 1;
        w.tools().brush.pressureSize = false;
        panel->refresh();
        QCOMPARE(panel->findChild<QSpinBox*>(QStringLiteral("tipSize"))->value(), 40);
        panel->findChild<QSpinBox*>(QStringLiteral("tipRoundness"))->setValue(25);
        panel->findChild<QSpinBox*>(QStringLiteral("tipAngle"))->setValue(90);
        QCOMPARE(w.tools().brush.roundness, 0.25f);
        QCOMPARE(w.tools().brush.angle, 90.0f);
        // Un clic : pointe verticale (axe long vertical)
        w.tools().foreground = QColor(0, 0, 0);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(100.5, 100.5));
        const img::Layer& l = s->doc().layer(1);
        QVERIFY(l.pixels.pixel(100, 115).a == 255 && l.pixels.pixel(110, 100).a == 0);
        // Les sections à case : cocher Dynamique de forme active ses réglages ; le pinceau les garde
        sections->item(1)->setCheckState(Qt::Checked);
        QVERIFY(w.tools().brush.shapeDynamics.enabled);
        panel->showSection(1);
        panel->findChild<QSpinBox*>(QStringLiteral("sizeJitter"))->setValue(80);
        auto* control = panel->findChild<QComboBox*>(QStringLiteral("sizeControl"));
        control->setCurrentIndex(control->findText(QStringLiteral("Fondu")));
        QCOMPARE(w.tools().brush.shapeDynamics.size.control, img::BrushControl::Fade);
        QCOMPARE(w.tools().brush.shapeDynamics.size.jitter, 0.8f);
        QVERIFY(panel->findChild<QSpinBox*>(QStringLiteral("sizeControlSteps"))->isEnabled());
        // Un autre outil : le panneau relit sa forme (la gomme n'a pas de dynamique)
        QTest::keyClick(&w, Qt::Key_E);
        QVERIFY(sections->item(1)->checkState() == Qt::Unchecked);
        QCOMPARE(panel->findChild<QSpinBox*>(QStringLiteral("tipRoundness"))->value(), 100);
        QTest::keyClick(&w, Qt::Key_B);
        QVERIFY(sections->item(1)->checkState() == Qt::Checked);
        // Diffusion et Transfert
        sections->item(2)->setCheckState(Qt::Checked);
        panel->showSection(2);
        panel->findChild<QSpinBox*>(QStringLiteral("scatterCount"))->setValue(3);
        QCOMPARE(w.tools().brush.scattering.count, 3);
        sections->item(6)->setCheckState(Qt::Checked);
        QVERIFY(w.tools().brush.transfer.enabled);
        // Le bouton de la barre d'options ouvre et referme le volet
        if (w.panelIcons()->openPanel() == QStringLiteral("brushSettings")) f5->trigger();
        QToolButton* toggle = nullptr;
        for (QToolButton* b : w.findChild<OptionsBar*>()->findChildren<QToolButton*>(QStringLiteral("brushSettingsToggle")))
            if (b->isVisible()) toggle = b;
        QVERIFY(toggle && toggle->isEnabled());
        toggle->click();
        QCOMPARE(w.panelIcons()->openPanel(), QStringLiteral("brushSettings"));
        // Aérographe : la case du panneau et le bouton de la barre d'options vont ensemble
        QVERIFY(sections->item(10)->flags() & Qt::ItemIsEnabled);
        sections->item(10)->setCheckState(Qt::Checked);
        QVERIFY(w.tools().brush.buildUp);
        QToolButton* air = nullptr;
        for (QToolButton* b : w.findChild<OptionsBar*>()->findChildren<QToolButton*>(QStringLiteral("airbrush")))
            if (b->isVisible()) air = b;
        QVERIFY(air && air->isEnabled() && air->isChecked());
        air->click();
        QVERIFY(!w.tools().brush.buildUp && sections->item(10)->checkState() == Qt::Unchecked);
        // Maintenu sans bouger, l'aérographe accumule : flux 10 %, la couleur fonce avec le temps
        air->click();
        w.tools().brush.flow = 0.1f;
        w.tools().brush.roundness = 1;
        w.tools().brush.shapeDynamics.enabled = w.tools().brush.scattering.enabled = w.tools().brush.transfer.enabled = false;
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(50.5, 50.5));
        const int first = l.pixels.pixel(50, 50).a;
        QTRY_VERIFY_WITH_TIMEOUT(l.pixels.pixel(50, 50).a > first + 60, 3000);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(50.5, 50.5));
        // Lissage : la case du panneau coupe le lissage de la barre d'options sans changer son taux
        QVERIFY(sections->item(11)->checkState() == Qt::Checked);
        sections->item(11)->setCheckState(Qt::Unchecked);
        QVERIFY(!w.tools().brush.smoothing.enabled && w.tools().brush.smoothing.amount == 0.1f);
        sections->item(11)->setCheckState(Qt::Checked);
        // Aperçu du trait dessiné
        QVERIFY(!panel->findChild<QLabel*>(QStringLiteral("brushSettingsPreview"))->pixmap().isNull());
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            if (!panel->isVisible()) f5->trigger();
            panel->showSection(1);
            w.grab().save(shots + QStringLiteral("/parametres-forme.png"));
        }
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Panneau Formes : groupe « Formes générales » ; un clic choisit la forme de l'outil actif, sa taille reste pour
    // les formes rondes ; le bouton du bas ouvre Paramètres de forme
    void brushesPanel()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(200, 200, true);
        w.setTool(Tool::Brush);
        QAction* cmd = w.command(QStringLiteral("window.panel.brushes"));
        QVERIFY(cmd && cmd->isEnabled());
        cmd->trigger();
        QCOMPARE(w.panelIcons()->openPanel(), QStringLiteral("brushes"));
        auto* panel = w.findChild<BrushesPanel*>();
        QVERIFY(panel && panel->isVisible());
        QTreeWidget* list = panel->list();
        QVERIFY(list->topLevelItemCount() >= 1); // puis les formes définies par l'utilisateur
        QTreeWidgetItem* general = list->topLevelItem(0);
        QCOMPARE(general->text(0), QStringLiteral("Formes générales"));
        QCOMPARE(general->childCount(), 13);
        QCOMPARE(general->child(0)->text(0), QStringLiteral("Rond flou"));
        QVERIFY(!general->child(0)->icon(0).isNull());
        w.tools().brush.size = 64;
        w.tools().brush.opacity = 0.5f;
        // Clic sur Rond dur : dureté 100 %, pas de 5 %, taille et opacité gardées
        const QRect r = list->visualItemRect(general->child(1));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, r.center());
        QCOMPARE(w.tools().brush.hardness, 1.0f);
        QCOMPARE(w.tools().brush.spacing, 0.05f);
        QCOMPARE(w.tools().brush.size, 64.0f);
        QCOMPARE(w.tools().brush.opacity, 0.5f);
        // La taille du panneau change celle de l'outil ; la barre d'options suit
        panel->findChild<QSpinBox*>(QStringLiteral("brushesSize"))->setValue(120);
        QCOMPARE(w.tools().brush.size, 120.0f);
        // Calligraphie plate : sa taille et son angle
        QVERIFY(panel->choose(QStringLiteral("Calligraphie plate")));
        QCOMPARE(w.tools().brush.angle, 45.0f);
        QCOMPARE(panel->findChild<QSpinBox*>(QStringLiteral("brushesSize"))->value(), 28);
        // Le sélecteur de la barre d'options montre les mêmes formes ; un clic choisit Rond flou
        QTreeWidget* picker = nullptr;
        for (QTreeWidget* t : w.findChild<OptionsBar*>()->findChildren<QTreeWidget*>(QStringLiteral("brushPresetList")))
            if (t->topLevelItemCount() >= 1) picker = t;
        QVERIFY(picker);
        QCOMPARE(picker->topLevelItem(0)->childCount(), 13);
        emit picker->itemClicked(picker->topLevelItem(0)->child(0), 0);
        QCOMPARE(w.tools().brush.hardness, 0.0f);
        QCOMPARE(w.tools().brush.roundness, 1.0f);
        QVERIFY(panel->choose(QStringLiteral("Calligraphie plate")));
        // Le bouton du bas ouvre Paramètres de forme, qui montre l'arrondi de la forme choisie
        panel->findChild<QToolButton*>(QStringLiteral("brushesSettings"))->click();
        QCOMPARE(w.panelIcons()->openPanel(), QStringLiteral("brushSettings"));
        QCOMPARE(w.findChild<BrushSettingsPanel*>()->findChild<QSpinBox*>(QStringLiteral("tipRoundness"))->value(), 20);
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            cmd->trigger();
            w.grab().save(shots + QStringLiteral("/formes.png"));
        }
        w.close();
    }

    // Edition › Définir une forme prédéfinie… : la sélection devient une pointe (noir = peinture), choisie pour l'outil
    // et ajoutée en fin de liste du panneau Formes
    void defineBrushPreset()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        Session* s = canvas->session();
        QTRY_VERIFY(canvas->width() > 50);
        // Un carré noir de 20 px dans la sélection de 60 px : la pointe fait 20 × 20
        s->doc().layer(0).pixels.fillRect({50, 50, 20, 20}, {0, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 200, 200));
        s->combineSelection(img::Mask::rect(200, 200, {30, 30, 60, 60}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        QAction* define = w.command(QStringLiteral("edit.defineBrushPreset"));
        QVERIFY(define && define->isEnabled());
        w.setTool(Tool::Brush);
        const QString name = QStringLiteral("Carré essai %1").arg(QDateTime::currentMSecsSinceEpoch());
        w.defineBrushName_ = name;
        define->trigger();
        const img::BrushSettings& b = w.tools().brush;
        QVERIFY(b.tip && b.tip->width == 20 && b.tip->height == 20);
        QCOMPARE(b.size, 20.0f);
        QCOMPARE(QString::fromStdString(BrushLibrary::instance().user().back().name), name);
        auto* panel = w.findChild<BrushesPanel*>();
        QTreeWidgetItem* last = panel->list()->topLevelItem(panel->list()->topLevelItemCount() - 1);
        QCOMPARE(last->text(0), name);
        // Peindre avec : un tampon carré plein
        s->deselect();
        s->addLayer();
        w.tools().brush.smoothing.amount = 0;
        w.tools().foreground = QColor(255, 0, 0);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(150, 150));
        const img::Layer& l = s->doc().layer(1);
        QVERIFY(l.pixels.pixel(142, 142).a > 200 && l.pixels.pixel(157, 157).a > 200 && l.pixels.pixel(163, 150).a == 0);
        // Rien de peint (tout blanc) : refusé, la forme ne change pas
        s->combineSelection(img::Mask::rect(200, 200, {0, 0, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        const size_t before = BrushLibrary::instance().user().size();
        QTimer::singleShot(0, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        define->trigger();
        QCOMPARE(BrushLibrary::instance().user().size(), before);
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Symétrie de peinture : menu du papillon (ordre de Photoshop), trait copié de l'autre côté de l'axe, radial à 4
    // segments, désactivation
    void paintSymmetry()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        Session* s = canvas->session();
        s->addLayer();
        QTRY_VERIFY(canvas->width() > 50);
        w.setTool(Tool::Brush);
        QToolButton* butterfly = nullptr;
        for (QToolButton* b : w.findChild<OptionsBar*>()->findChildren<QToolButton*>(QStringLiteral("symmetry")))
            if (b->isVisible()) butterfly = b;
        QVERIFY(butterfly && butterfly->isEnabled() && butterfly->menu());
        const QList<QAction*> acts = butterfly->menu()->actions();
        QCOMPARE(acts[0]->text(), QStringLiteral("Verticale"));
        QCOMPARE(acts[9]->text(), QStringLiteral("Mandala"));
        QVERIFY(!acts[4]->isEnabled()); // Ondulation : pas encore faite
        acts[0]->trigger();
        QVERIFY(w.tools().symmetry && w.tools().symmetry->mode == img::SymmetryMode::Vertical);
        QVERIFY(butterfly->isChecked());
        w.tools().brush.size = 10;
        w.tools().brush.hardness = 1;
        w.tools().brush.smoothing.amount = 0;
        w.tools().foreground = QColor(0, 0, 0);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(40.5, 60.5));
        const img::Layer& l = s->doc().layer(1);
        QVERIFY(l.pixels.pixel(40, 60).a == 255 && l.pixels.pixel(159, 60).a == 255);
        QCOMPARE(s->history().count(), 3); // un seul état pour le trait et sa copie
        // Radial à 4 segments : quatre tampons autour du centre
        w.chooseSymmetry(static_cast<int>(img::SymmetryMode::Radial), 4);
        QCOMPARE(w.tools().symmetry->axes, 4);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(100.5, 30.5));
        QVERIFY(l.pixels.pixel(100, 30).a == 255 && l.pixels.pixel(169, 100).a == 255 && l.pixels.pixel(100, 169).a == 255 && l.pixels.pixel(30, 100).a == 255);
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) w.grab().save(shots + QStringLiteral("/symetrie.png"));
        // Désactiver : la gomme et le pinceau peignent seuls
        acts.last()->trigger();
        QVERIFY(!w.tools().symmetry && !butterfly->isChecked());
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Lissage (barre d'options) : 10 % par défaut ; le pinceau suit le pointeur avec retard, puis le rattrape quand le
    // pointeur s'arrête ; « Rattrapage à la fin du trait » finit au point relâché ; Corde tendue
    void strokeSmoothing()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 200, true);
        Session* s = canvas->session();
        s->addLayer();
        QTRY_VERIFY(canvas->width() > 50);
        w.setTool(Tool::Brush);
        QCOMPARE(w.tools().brush.smoothing.amount, 0.1f);
        QCOMPARE(w.tools().eraser.smoothing.amount, 0.0f); // gomme : sans lissage au départ (règle de PhotoCraft)
        QSpinBox* amount = nullptr;
        for (QSpinBox* b : w.findChild<OptionsBar*>()->findChildren<QSpinBox*>(QStringLiteral("smoothing")))
            if (b->isVisible()) amount = b;
        QVERIFY(amount && amount->isEnabled());
        QCOMPARE(amount->value(), 10);
        amount->setValue(50);
        QCOMPARE(w.tools().brush.smoothing.amount, 0.5f);
        QToolButton* options = nullptr;
        for (QToolButton* b : w.findChild<OptionsBar*>()->findChildren<QToolButton*>(QStringLiteral("smoothingOptions")))
            if (b->isVisible()) options = b;
        QVERIFY(options && options->menu());
        const QList<QAction*> acts = options->menu()->actions();
        QCOMPARE(acts.size(), 4);
        QCOMPARE(acts[0]->text(), QStringLiteral("Mode Corde tendue"));
        QVERIFY(!acts[0]->isChecked() && acts[1]->isChecked() && !acts[2]->isChecked() && acts[3]->isChecked());

        w.tools().brush.size = 10;
        w.tools().brush.hardness = 1;
        w.tools().foreground = QColor(0, 0, 0);
        const img::Layer& l = s->doc().layer(1);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        // Un trait rapide : le pinceau reste en arrière ; maintenu, il rattrape le pointeur
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(50, 100));
        QTest::qWait(20);
        QTest::mouseMove(canvas, at(350, 100));
        QVERIFY(l.pixels.pixel(345, 100).a == 0);
        QTRY_VERIFY_WITH_TIMEOUT(l.pixels.pixel(345, 100).a == 255, 5000);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(350, 100));
        // Rattrapage à la fin du trait : relâché tout de suite, le trait finit au point relâché
        acts[2]->setChecked(true);
        QVERIFY(w.tools().brush.smoothing.catchUpOnEnd);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(50, 150));
        QTest::qWait(20);
        QTest::mouseMove(canvas, at(350, 150));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(350, 150));
        QVERIFY(l.pixels.pixel(345, 150).a == 255);
        // Corde tendue à 50 % (150 px à 100 %) : un mouvement plus court ne peint pas
        acts[0]->setChecked(true);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(50, 50));
        QTest::mouseMove(canvas, at(150, 50));
        QVERIFY(l.pixels.pixel(100, 50).a == 0);
        QTest::mouseMove(canvas, at(300, 50)); // tendue : le pinceau va jusqu'à 150 px du pointeur
        QVERIFY(l.pixels.pixel(140, 50).a == 255 && l.pixels.pixel(160, 50).a == 0);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(300, 50));
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    void pencilAndEraserModes()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true);
        Session* s = canvas->session();
        s->addLayer();
        QTRY_VERIFY(canvas->width() > 50);
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };

        QTest::keyClick(&w, Qt::Key_B);
        for (int i = 0; i < 5 && w.tools().tool != Tool::Pencil; ++i) QTest::keyClick(&w, Qt::Key_B, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::Pencil);
        QCOMPARE(w.tools().pencil.size, 1.0f); // 1 px par défaut, comme Photoshop
        QCheckBox* autoErase = nullptr;
        for (QCheckBox* c : w.findChild<OptionsBar*>()->findChildren<QCheckBox*>())
            if (c->text() == QStringLiteral("Effacement automatique") && c->isVisible()) autoErase = c;
        QVERIFY(autoErase);
        // Trait de 5 px : aucun pixel à demi peint
        w.tools().pencil.size = 5;
        w.tools().foreground = QColor(0, 0, 255);
        w.tools().background = QColor(255, 255, 0);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(30.4, 30.6));
        int partial = 0, full = 0;
        for (int y = 20; y < 40; ++y)
            for (int x = 20; x < 40; ++x) {
                const uint8_t a = d.layer(1).pixels.pixel(x, y).a;
                partial += a != 0 && a != 255;
                full += a == 255;
            }
        QVERIFY(partial == 0 && full > 9);
        // Effacement automatique : parti du bleu (premier plan), le trait peint le jaune (arrière-plan)
        autoErase->setChecked(true);
        QVERIFY(w.tools().autoErase);
        w.tools().pencil.size = 5; // la barre a repris sa propre taille en appliquant la case
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(31.5, 31.5)); // dans le bleu, pas au même point (double-clic)
        QCOMPARE(s->render().pixelColor(31, 31), QColor(255, 255, 0));
        // ... parti d'ailleurs, il peint le premier plan
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(70.5, 70.5));
        QCOMPARE(s->render().pixelColor(70, 70), QColor(0, 0, 255));

        // Gomme en mode Pavé : carré de 16 pixels d'écran, opacité grisée
        d.layer(1).pixels.fillRect({0, 0, 100, 100}, {255, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 100, 100));
        w.setTool(Tool::Eraser);
        QComboBox* mode = nullptr;
        for (QComboBox* c : w.findChild<OptionsBar*>()->findChildren<QComboBox*>())
            if (c->isVisible() && c->findText(QStringLiteral("Pavé")) >= 0) mode = c;
        QVERIFY(mode);
        mode->setCurrentIndex(mode->findText(QStringLiteral("Pavé")));
        QCOMPARE(w.tools().eraserMode, EraserMode::Block);
        w.tools().eraser.opacity = 0.2f; // ignorée par le pavé
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 50));
        const double side = 16.0 / canvas->zoom();
        QCOMPARE(d.layer(1).pixels.pixel(50, 50).a, uint8_t(0));
        QCOMPARE(d.layer(1).pixels.pixel(static_cast<int>(50 - side), 50).a, uint8_t(255));
        // Mode Crayon : bord net
        mode->setCurrentIndex(mode->findText(QStringLiteral("Crayon")));
        w.tools().eraser.opacity = 1;
        w.tools().eraser.size = 9;
        w.tools().eraser.hardness = 0;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20.5, 80.5));
        partial = 0;
        for (int y = 70; y < 90; ++y)
            for (int x = 10; x < 30; ++x) {
                const uint8_t a = d.layer(1).pixels.pixel(x, y).a;
                partial += a != 0 && a != 255;
            }
        QCOMPARE(partial, 0);
        QCOMPARE(d.layer(1).pixels.pixel(20, 80).a, uint8_t(0));

        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!shots.isEmpty()) {
            w.setTool(Tool::Pencil);
            QTest::qWait(100);
            w.grab().save(shots + QStringLiteral("/crayon.png"));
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
        // Sans rééchantillonnage : la résolution seule change (300 ppp), les pixels restent ; 400 px = 1,33 pouce
        accept([](QDialog* dlg) {
            dlg->findChild<QCheckBox*>(QStringLiteral("imageResample"))->setChecked(false);
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("imageResolution"))->setValue(300);
            dlg->findChild<QComboBox*>(QStringLiteral("imageUnit"))->setCurrentIndex(2);
            QVERIFY(std::abs(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("imageWidth"))->value() - 1.33) < 0.01);
        });
        run("image.imageSize");
        QCOMPARE(size(), QSize(400, 300));
        QCOMPARE(s->doc().resolution, 300.0);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Taille de l'image"));
        // Avec rééchantillonnage, en pouces : 2 pouces à 300 ppp donnent 600 px
        accept([](QDialog* dlg) {
            dlg->findChild<QComboBox*>(QStringLiteral("imageUnit"))->setCurrentIndex(2);
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("imageWidth"))->setValue(2);
        });
        run("image.imageSize");
        QCOMPARE(size(), QSize(600, 450));
        s->undo();
        s->undo();
        QCOMPARE(s->doc().resolution, 72.0);
        QCOMPARE(size(), QSize(400, 300));

        // Taille de la zone de travail : 500 × 400 autour du centre ; la marge du calque Arrière-plan prend la
        // couleur choisie (noir), celle des autres calques reste transparente
        accept([](QDialog* dlg) {
            const QList<QDoubleSpinBox*> fields{dlg->findChild<QDoubleSpinBox*>(QStringLiteral("canvasWidth")),
                                                dlg->findChild<QDoubleSpinBox*>(QStringLiteral("canvasHeight"))};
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
        // En pourcentage, relative : +50 % en largeur donne 600 × 300
        accept([](QDialog* dlg) {
            dlg->findChild<QComboBox*>(QStringLiteral("canvasUnit"))->setCurrentIndex(0);
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("canvasWidth"))->value(), 100.0);
            for (QCheckBox* c : dlg->findChildren<QCheckBox*>())
                if (c->text() == QStringLiteral("Relative")) c->setChecked(true);
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("canvasWidth"))->setValue(50);
        });
        run("image.canvasSize");
        QCOMPARE(size(), QSize(600, 300));
        s->undo();
        // Plus petite, ancrée en haut à gauche : Photoshop prévient, on confirme
        accept([&w](QDialog* dlg) {
            const QList<QDoubleSpinBox*> fields{dlg->findChild<QDoubleSpinBox*>(QStringLiteral("canvasWidth")),
                                                dlg->findChild<QDoubleSpinBox*>(QStringLiteral("canvasHeight"))};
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


    void distortTransform()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer();
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const auto alpha = [&](int x, int y) { return s->doc().layer(1).pixelAt(x, y).a; };
        TransformState& t = w.tools().transform;
        // Carré opaque de 100 × 100 en (100, 100)
        s->doc().layer(1).pixels.fillRect({100, 100, 100, 100}, {255, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 400, 300));
        s->commit(QStringLiteral("Carré"));
        QTRY_VERIFY(w.command(QStringLiteral("edit.transform.distort"))->isEnabled());
        // Torsion : le coin haut droit tiré de (200, 100) à (260, 60), les autres restent
        w.command(QStringLiteral("edit.transform.distort"))->trigger();
        QVERIFY(canvas->isTransforming() && t.quad);
        drag(at(200, 100), at(260, 60));
        QVERIFY(std::abs((*t.quad)[1].x() - 260) < 1 && std::abs((*t.quad)[1].y() - 60) < 1);
        QVERIFY(std::abs((*t.quad)[0].x() - 100) < 1e-6 && std::abs((*t.quad)[2].y() - 200) < 1e-6);
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(label(), QStringLiteral("Transformation manuelle"));
        QCOMPARE(int(alpha(230, 95)), 255); // dans le nouveau coin
        QCOMPARE(int(alpha(110, 110)), 255);
        QCOMPARE(int(alpha(105, 199)), 255);
        s->undo();
        QCOMPARE(int(alpha(230, 95)), 0);
        // Perspective : tirer le coin haut gauche vers la droite rapproche aussi le coin haut droit
        w.command(QStringLiteral("edit.transform.perspective"))->trigger();
        drag(at(100, 100), at(130, 100));
        QVERIFY(std::abs((*t.quad)[0].x() - 130) < 1 && std::abs((*t.quad)[1].x() - 170) < 1);
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(int(alpha(110, 101)), 0);   // le haut s'est resserré
        QCOMPARE(int(alpha(150, 101)), 255);
        QCOMPARE(int(alpha(102, 198)), 255); // le bas reste large
        // Répéter rejoue la même forme
        s->undo();
        w.command(QStringLiteral("edit.transform.again"))->trigger();
        QCOMPARE(int(alpha(110, 101)), 0);
        QCOMPARE(int(alpha(150, 101)), 255);
    }

    void warpTransform()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer();
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const auto alpha = [&](int x, int y) { return s->doc().layer(1).pixelAt(x, y).a; };
        TransformState& t = w.tools().transform;
        s->doc().layer(1).pixels.fillRect({100, 100, 100, 100}, {255, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 400, 300));
        s->commit(QStringLiteral("Carré"));
        // Déformation : une grille d'un carreau sur le carré ; la barre d'options montre la page Déformation
        QTRY_VERIFY(w.command(QStringLiteral("edit.transform.warp"))->isEnabled());
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        QVERIFY(canvas->isTransforming() && t.warp && t.warp->mesh && t.warp->mesh->points.size() == 16);
        auto* style = w.findChild<QComboBox*>(QStringLiteral("warpStyle"));
        QVERIFY(style && style->isVisible());
        QVERIFY(!w.command(QStringLiteral("edit.transform.removeWarpSplit"))->isEnabled());
        // Le coin haut droit tiré de (200, 100) à (240, 80)
        drag(at(200, 100), at(240, 80));
        drag(at(150, 150), at(160, 170)); // tirer dans le carreau
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) w.grab().save(shots + QStringLiteral("/deformation.png"));
        const img::P2 c = t.warp->mesh->points[3];
        QVERIFY(std::abs(c[0] - 240) < 1 && std::abs(c[1] - 80) < 1);
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(label(), QStringLiteral("Déformation"));
        QCOMPARE(int(alpha(230, 88)), 255); // dans le coin emmené
        QCOMPARE(int(alpha(150, 150)), 255);
        QCOMPARE(int(alpha(105, 195)), 255); // le coin bas gauche reste
        s->undo();
        QCOMPARE(int(alpha(230, 88)), 0);
        // Fractionner transversalement : armé par le menu, placé au clic suivant ; la grille passe à 3 × 3 carreaux
        // (les tiers de la grille par défaut deviennent réels, règle de PhotoCraft) + la croix placée
        w.command(QStringLiteral("edit.transform.splitWarpCrosswise"))->trigger();
        QVERIFY(canvas->isTransforming() && t.pendingSplit == img::WarpSplit::Crosswise);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(125, 125));
        QVERIFY(!t.pendingSplit);
        QCOMPARE(t.warp->mesh->us.size(), size_t(5));
        QCOMPARE(t.warp->mesh->vs.size(), size_t(5));
        QVERIFY(w.command(QStringLiteral("edit.transform.removeWarpSplit"))->isEnabled());
        // Supprimer le fractionnement au point cliqué
        w.command(QStringLiteral("edit.transform.removeWarpSplit"))->trigger();
        QVERIFY(t.warp->mesh->us.size() == 4 || t.warp->mesh->vs.size() == 4);
        // Grille 4 × 4, puis un style : Arc à 50 %, la poignée d'inflexion règle la courbure
        auto* grid = w.findChild<QComboBox*>(QStringLiteral("warpGrid"));
        grid->setCurrentIndex(grid->findData(4));
        QCOMPARE(t.warp->mesh->us.size(), size_t(5));
        style->setCurrentIndex(style->findData(int(img::WarpStyle::Arc)));
        QVERIFY(t.warp->style == img::WarpStyle::Arc && t.warp->bend == 50 && !t.warp->mesh);
        auto* bend = w.findChild<QDoubleSpinBox*>(QStringLiteral("warpBend"));
        QVERIFY(bend->isEnabled() && !grid->isEnabled());
        const auto h = t.warp->bendHandle();
        QVERIFY(h);
        drag(at((*h)[0], (*h)[1]), at((*h)[0], (*h)[1] + 15));
        QVERIFY(t.warp->bend < 50);
        QCOMPARE(bend->value(), t.warp->bend);
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(label(), QStringLiteral("Déformation"));
        QCOMPARE(int(alpha(150, 150)), 255);
        s->undo();
        // Passer de la transformation manuelle à la déformation et retour, sans rien changer
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        auto* toWarp = w.findChild<QToolButton*>(QStringLiteral("toWarp"));
        QVERIFY(toWarp && toWarp->isEnabled());
        toWarp->click();
        QVERIFY(t.warp && style->isVisible());
        w.findChild<QToolButton*>(QStringLiteral("toFreeTransform"))->click();
        QVERIFY(canvas->isTransforming() && !t.warp);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isTransforming());
        // Répéter rejoue la dernière déformation
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        drag(at(200, 100), at(240, 80));
        QTest::keyClick(canvas, Qt::Key_Return);
        s->undo();
        QCOMPARE(int(alpha(230, 88)), 0);
        w.command(QStringLiteral("edit.transform.again"))->trigger();
        QCOMPARE(int(alpha(230, 88)), 255);
    }

    void cropAndStraightenPhotos()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(600, 440, true);
        Session* s = canvas->session();
        // Deux « photos » tournées sur le fond blanc du scan
        img::Layer& bg = s->doc().layer(0);
        for (const auto& [cx, cy, a, color] : {std::tuple{170.0, 150.0, 8.0, img::Rgba8{40, 90, 160, 255}}, std::tuple{430.0, 290.0, -5.0, img::Rgba8{180, 60, 40, 255}}}) {
            const double r = a * std::numbers::pi / 180;
            for (int y = 0; y < 440; ++y)
                for (int x = 0; x < 600; ++x) {
                    const double dx = x + 0.5 - cx, dy = y + 0.5 - cy;
                    const double u = std::cos(r) * dx + std::sin(r) * dy, v = -std::sin(r) * dx + std::cos(r) * dy;
                    if (std::abs(u) < 100 && std::abs(v) < 60) bg.pixels.fillRect({x, y, 1, 1}, color);
                }
        }
        s->pixelsChanged(QRect(0, 0, 600, 440));
        s->commit(QStringLiteral("Scan"));
        const int before = s->history().index();
        QTRY_VERIFY(w.command(QStringLiteral("file.automate.cropAndStraightenPhotos"))->isEnabled());
        w.command(QStringLiteral("file.automate.cropAndStraightenPhotos"))->trigger();
        // Deux nouveaux documents, droits, de la taille des photos ; le scan ne change pas
        QTabWidget* tabs = w.findChild<QTabWidget*>(QStringLiteral("documentTabs"));
        QCOMPARE(tabs->count(), 3);
        QCOMPARE(s->history().index(), before);
        Session* last = w.currentSession();
        QVERIFY(last != s && last->title().endsWith(QStringLiteral(" copie 2")));
        QVERIFY(std::abs(last->doc().width() - 200) <= 4 && std::abs(last->doc().height() - 120) <= 4);
        QVERIFY(last->doc().layer(0).background);
        const img::Rgba8 mid = last->doc().layer(0).pixelAt(last->doc().width() / 2, last->doc().height() / 2);
        QVERIFY(mid.r > 150 && mid.b < 80);
        // Un fond uni : rien à découper
        w.newDocument(300, 200, true);
        bool told = false;
        const auto whenDialog = [](const QString& title, std::function<void(QDialog*)> act) {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, [timer, title, act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg || dlg->windowTitle() != title) return;
                timer->stop();
                timer->deleteLater();
                act(dlg);
            });
            timer->start(10);
        };
        whenDialog(QStringLiteral("Imagine"), [&](QDialog* dlg) {
            told = true;
            dlg->accept();
        });
        w.command(QStringLiteral("file.automate.cropAndStraightenPhotos"))->trigger();
        QVERIFY(told);
        QCOMPARE(tabs->count(), 4);
    }

    void contentAwareScale()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        canvas->session()->addLayer();
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const auto pixel = [&](int x, int y) { return s->doc().layer(1).pixelAt(x, y); };
        TransformState& t = w.tools().transform;
        // Bande grise de 200 × 50 en (100, 100) avec une barre rouge de 10 px au milieu
        s->doc().layer(1).pixels.fillRect({100, 100, 200, 50}, {128, 128, 128, 255});
        for (int x = 195; x < 205; ++x) // barre rayée : chaque colonne a de l'énergie
            s->doc().layer(1).pixels.fillRect({x, 100, 1, 50}, x % 2 ? img::Rgba8{255, 0, 0, 255} : img::Rgba8{200, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 400, 300));
        s->commit(QStringLiteral("Bande"));
        QTRY_VERIFY(w.command(QStringLiteral("edit.contentAwareScale"))->isEnabled());
        w.command(QStringLiteral("edit.contentAwareScale"))->trigger();
        QVERIFY(canvas->isTransforming() && t.contentAware);
        auto* amount = w.findChild<QSpinBox*>(QStringLiteral("casAmount"));
        QVERIFY(amount && amount->isVisible() && amount->value() == 100);
        // La poignée de droite tirée de 100 px vers la gauche : la bande passe à 100 px de large
        drag(at(300, 125), at(200, 125));
        QVERIFY(std::abs(t.scaleX - 0.5) < 0.01 && t.angle == 0);
        drag(at(150, 160), at(150, 175)); // hors de la boîte : pas de rotation en homothétie
        QCOMPARE(t.angle, 0.0);
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(label(), QStringLiteral("Echelle basée sur le contenu"));
        QCOMPARE(int(pixel(250, 125).a), 0); // la place laissée est vide
        int red = 0;
        for (int x = 100; x < 200; ++x) red += pixel(x, 125).r >= 200 && pixel(x, 125).g == 0;
        QCOMPARE(red, 10); // la barre rouge garde sa largeur
        s->undo();
        // Quantité 0 : une mise à l'échelle simple, la barre se rétrécit
        w.command(QStringLiteral("edit.contentAwareScale"))->trigger();
        amount->setValue(0);
        QCOMPARE(t.casAmount, 0.0);
        drag(at(300, 125), at(200, 125));
        QTest::keyClick(canvas, Qt::Key_Return);
        red = 0;
        for (int x = 100; x < 200; ++x) red += pixel(x, 125).r >= 190 && pixel(x, 125).g < 30;
        QVERIFY(red < 8);
        // La transformation manuelle remontre l'angle et l'interpolation, pas la Quantité
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(!t.contentAware && !amount->isVisible());
        QTest::keyClick(canvas, Qt::Key_Escape);
    }

    void imageProcessor()
    {
        QCOMPARE(jpegQuality(0), 1);
        QCOMPARE(jpegQuality(12), 100);
        QCOMPARE(jpegQuality(5), 42);
        QTemporaryDir dir;
        QDir(dir.path()).mkpath(QStringLiteral("src/sous"));
        QImage a(400, 300, QImage::Format_RGB32);
        a.fill(Qt::red);
        QImage b(100, 50, QImage::Format_RGB32);
        b.fill(Qt::green);
        QVERIFY(a.save(dir.filePath(QStringLiteral("src/a.png"))));
        QVERIFY(b.save(dir.filePath(QStringLiteral("src/sous/b.png"))));
        QCOMPARE(processorFolderFiles(dir.filePath(QStringLiteral("src")), false).size(), 1);
        QCOMPARE(processorFolderFiles(dir.filePath(QStringLiteral("src")), true).size(), 2);

        MainWindow w;
        ImageProcessorSettings st;
        st.useOpen = false;
        st.inputDir = dir.filePath(QStringLiteral("src"));
        st.subfolders = true;
        st.sameLocation = false;
        st.outputDir = dir.filePath(QStringLiteral("out"));
        QDir(dir.path()).mkpath(QStringLiteral("out"));
        st.keepStructure = true;
        st.jpegResize = true;
        st.jpegWidth = 200;
        st.jpegHeight = 200;
        st.copyright = QStringLiteral("© Test");
        QStringList written, errors;
        processImages(st, w.processorSources(st), written, errors);
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char('\n'))));
        QCOMPARE(written.size(), 2);
        // Ajusté à 200 × 200 sans être agrandi, dans un sous-dossier JPEG, structure conservée
        QImage outA(dir.filePath(QStringLiteral("out/JPEG/a.jpg")));
        QCOMPARE(outA.size(), QSize(200, 150));
        QVERIFY(qRed(outA.pixel(100, 75)) > 240);
        QCOMPARE(QImage(dir.filePath(QStringLiteral("out/sous/JPEG/b.jpg"))).size(), QSize(100, 50));
        QImageReader meta(dir.filePath(QStringLiteral("out/JPEG/a.jpg")));
        QVERIFY(meta.text(QStringLiteral("Copyright")).contains(QStringLiteral("© Test")));
        // Une seconde passe n'écrase rien : « a_1.jpg »
        written.clear();
        processImages(st, w.processorSources(st), written, errors);
        QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("out/JPEG/a_1.jpg"))));
        // Exécuter l'action : chaque image passe par l'action (Négatif) avant d'être enregistrée
        {
            ActionsPanel* panel = w.findChild<ActionsPanel*>();
            QVERIFY(panel);
            panel->resetActions(false);
            img::Action invert;
            invert.name = "Négatif";
            invert.steps.push_back({"image.adjustments.invert", "Négatif", true, false, false, {}, {}});
            panel->sets()[0].actions = {invert};
            ImageProcessorSettings acted = st;
            acted.subfolders = false;
            acted.jpegResize = false;
            acted.runAction = true;
            acted.outputDir = dir.filePath(QStringLiteral("acted"));
            QDir(dir.path()).mkpath(QStringLiteral("acted"));
            written.clear();
            errors.clear();
            processImages(acted, w.processorSources(acted), written, errors, w.processorAction(acted));
            QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char('\n'))));
            QCOMPARE(written.size(), 1);
            const QImage inverted(dir.filePath(QStringLiteral("acted/JPEG/a.jpg")));
            QVERIFY(qRed(inverted.pixel(100, 75)) < 15 && qGreen(inverted.pixel(100, 75)) > 240);
            QCOMPARE(w.findChildren<CanvasWidget*>().size(), qsizetype(0)); // la fenêtre de l'action est refermée
            // Une action qui échoue : l'image est signalée, pas enregistrée
            panel->sets()[0].actions[0].steps.insert(panel->sets()[0].actions[0].steps.begin(),
                                                     img::ActionStep{"commande.inconnue", "Inconnue", true, false, false, {}, {}});
            written.clear();
            processImages(acted, w.processorSources(acted), written, errors, w.processorAction(acted));
            QCOMPARE(written.size(), 0);
            QCOMPARE(errors.size(), 1);
            panel->resetActions(false);
        }
        // Images ouvertes au même emplacement ; un document jamais enregistré est signalé
        w.newDocument(30, 20, true);
        ImageProcessorSettings open;
        written.clear();
        errors.clear();
        processImages(open, w.processorSources(open), written, errors);
        QCOMPARE(written.size(), 0);
        QCOMPARE(errors.size(), 1);
        // La boîte : sans type de fichier, Exécuter refuse ; Annuler ferme
        bool done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<ImageProcessorDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Processeur d'images"));
            QVERIFY(dlg->findChild<QRadioButton*>(QStringLiteral("ipUseOpen"))->isEnabled());
            QVERIFY(!dlg->findChild<QSpinBox*>(QStringLiteral("ipJpegWidth"))->isEnabled() ||
                    dlg->findChild<QCheckBox*>(QStringLiteral("ipJpegResize"))->isChecked());
            dlg->findChild<QCheckBox*>(QStringLiteral("ipJpeg"))->setChecked(false);
            QVERIFY(!dlg->findChild<QSpinBox*>(QStringLiteral("ipQuality"))->isEnabled());
            done = true;
        });
        w.command(QStringLiteral("file.scripts.imageProcessor"))->trigger();
        QVERIFY(done);
    }

    void loadFilesIntoStack()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTemporaryDir dir;
        QImage red(40, 30, QImage::Format_RGBA8888);
        red.fill(Qt::red);
        QImage blue(60, 20, QImage::Format_RGBA8888);
        blue.fill(Qt::blue);
        QVERIFY(red.save(dir.filePath(QStringLiteral("rouge.png"))));
        QVERIFY(blue.save(dir.filePath(QStringLiteral("bleu.png"))));
        // Le premier fichier en haut, les calques nommés d'après les fichiers, la zone de travail la plus grande
        CanvasWidget* c = w.loadFilesIntoStack({dir.filePath(QStringLiteral("rouge.png")), dir.filePath(QStringLiteral("bleu.png"))});
        QVERIFY(c);
        const img::Document& d = c->session()->doc();
        QCOMPARE(d.width(), 60);
        QCOMPARE(d.height(), 30);
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(d.layer(1).name, std::string("rouge.png"));
        QCOMPARE(d.layer(0).name, std::string("bleu.png"));
        QCOMPARE(int(d.layer(1).pixelAt(5, 5).r), 255);
        QCOMPARE(int(d.layer(1).pixelAt(50, 5).a), 0); // le calque rouge ne couvre pas toute la largeur
        QCOMPARE(int(d.layer(0).pixelAt(50, 5).b), 255);
        QVERIFY(c->session()->path().isEmpty()); // un nouveau document sans titre
        QVERIFY(w.command(QStringLiteral("file.scripts.loadFilesIntoStack"))->isEnabled());
        // Créer un objet dynamique après le chargement des calques : un seul calque, l'objet avec les deux fichiers
        c = w.loadFilesIntoStack({dir.filePath(QStringLiteral("rouge.png")), dir.filePath(QStringLiteral("bleu.png"))}, true);
        QVERIFY(c);
        const img::Document& e = c->session()->doc();
        QCOMPARE(e.layerCount(), 1);
        QVERIFY(e.layer(0).smart && !e.layer(0).smart->stackMode && e.layer(0).smart->contents->layerCount() == 2);
        QCOMPARE(e.layer(0).name, std::string("rouge.png"));
        QCOMPARE(int(e.layer(0).pixelAt(5, 5).r), 255);
        QCOMPARE(int(e.layer(0).pixelAt(50, 5).b), 255);
    }

    void package()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTemporaryDir dir;
        CanvasWidget* canvas = w.newDocument(40, 30, true);
        QVERIFY(w.writeFile(canvas, dir.filePath(QStringLiteral("affiche.imagine"))));
        QVERIFY(w.command(QStringLiteral("file.package"))->isEnabled());
        // Un dossier « affiche » avec le document et Links ; un second assemblage prend « affiche 2 »
        QVERIFY(w.packageTo(canvas, dir.path()));
        QVERIFY(QFileInfo(dir.filePath(QStringLiteral("affiche/affiche.imagine"))).isFile());
        QVERIFY(QFileInfo(dir.filePath(QStringLiteral("affiche/Links"))).isDir());
        QVERIFY(w.packageTo(canvas, dir.path()));
        QVERIFY(QFileInfo(dir.filePath(QStringLiteral("affiche 2/affiche.imagine"))).isFile());
        // Le document assemblé se rouvre
        QVERIFY(w.openFile(dir.filePath(QStringLiteral("affiche/affiche.imagine"))));
        QCOMPARE(w.currentCanvas()->session()->doc().width(), 40);
        // Un objet lié : son fichier est copié dans Links, le document assemblé est lié à la copie
        QImage im(8, 8, QImage::Format_RGB32);
        im.fill(Qt::red);
        QVERIFY(im.save(dir.filePath(QStringLiteral("logo.png"))));
        w.command(QStringLiteral("file.close"))->trigger();
        QCOMPARE(w.currentCanvas(), canvas);
        w.placeFile(true, dir.filePath(QStringLiteral("logo.png")));
        canvas->commitTransform();
        QVERIFY(w.packageTo(canvas, dir.path()));
        const QString copy = QFileInfo(dir.filePath(QStringLiteral("affiche 3/Links/logo.png"))).absoluteFilePath();
        QVERIFY(QFileInfo(copy).isFile());
        QVERIFY(w.openFile(dir.filePath(QStringLiteral("affiche 3/affiche.imagine"))));
        const img::Layer* placed = w.currentCanvas()->session()->doc().activeLayer();
        QVERIFY(placed->smart && placed->smart->linkedPath == copy.toStdString() && linkState(*placed->smart) == LinkState::UpToDate);
    }

    void searchCommands()
    {
        QCOMPARE(searchKey(QStringLiteral("Taille de l'Image…")), QStringLiteral("taille de l'image"));
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(100, 80, true);
        // Les commandes de menu et les outils ; accents et casse ignorés ; les entrées grisées après les autres
        const std::vector<SearchEntry> entries = w.searchEntries();
        const auto first = [&](const QString& q) {
            const std::vector<int> m = searchMatches(entries, q);
            return m.empty() ? QString() : entries[size_t(m[0])].title;
        };
        QCOMPARE(first(QStringLiteral("taille image")), QStringLiteral("Taille de l'image…"));
        {
            bool tool = false, menu = false;
            for (int i : searchMatches(entries, QStringLiteral("DEGRADE"))) {
                tool = tool || (entries[size_t(i)].title == QStringLiteral("Outil Dégradé") && entries[size_t(i)].where == QStringLiteral("Outils"));
                menu = menu || entries[size_t(i)].where.startsWith(QStringLiteral("Calque"));
            }
            QVERIFY(tool && menu);
        }
        const std::vector<int> brush = searchMatches(entries, QStringLiteral("pinceau"));
        QVERIFY(!brush.empty());
        for (size_t k = 1; k < brush.size(); ++k) QVERIFY(entries[size_t(brush[k - 1])].enabled || !entries[size_t(brush[k])].enabled);
        QVERIFY(searchMatches(entries, QStringLiteral("zzzz introuvable")).empty());
        // Ctrl+F, « pinceau », Entrée : l'outil Pinceau
        w.setTool(Tool::Move);
        bool done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<SearchDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Rechercher"));
            dlg->setQuery(QStringLiteral("pinceau"));
            QVERIFY(dlg->resultCount() > 0);
            QVERIFY(dlg->runCurrent());
            done = true;
        });
        w.command(QStringLiteral("edit.search"))->trigger();
        QVERIFY(done);
        QCOMPARE(w.tools().tool, Tool::Brush);
    }

    void findAndReplaceText()
    {
        // Règles de correspondance (PhotoCraft) : casse, mot entier, accents
        const auto m = [](const QString& t, const QString& f, bool c, bool w, bool a) { return findTextMatches(t, f, c, w, a); };
        QCOMPARE(m(QStringLiteral("Chat chat CHAT"), QStringLiteral("chat"), false, false, false).size(), 3);
        QCOMPARE(m(QStringLiteral("Chat chat CHAT"), QStringLiteral("chat"), true, false, false).size(), 1);
        QCOMPARE(m(QStringLiteral("chaton chat"), QStringLiteral("chat"), false, true, false), (QList<QPair<int, int>>{{7, 11}}));
        QCOMPARE(m(QStringLiteral("café cafe"), QStringLiteral("cafe"), false, false, false).size(), 1);
        QCOMPARE(m(QStringLiteral("café cafe"), QStringLiteral("cafe"), false, false, true).size(), 2);
        QCOMPARE(m(QStringLiteral("aaaa"), QStringLiteral("aa"), false, false, false).size(), 2);

        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        Session* s = canvas->session();
        img::TextContent t;
        t.text = "Bonjour le chat";
        const int low = s->newTextLayer(t);
        t.text = "Un chat, deux chats";
        const int high = s->newTextLayer(t);
        s->commit(QStringLiteral("Texte"));
        QVERIFY(low < high);
        s->setActiveLayer(0);
        const int states = s->history().count();
        QVERIFY(w.command(QStringLiteral("edit.findAndReplaceText"))->isEnabled());
        bool done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<FindReplaceDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->accept(); });
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Rechercher et remplacer du texte"));
            dlg->findChild<QLineEdit*>(QStringLiteral("findWhat"))->setText(QStringLiteral("chat"));
            dlg->findChild<QLineEdit*>(QStringLiteral("changeTo"))->setText(QStringLiteral("chien"));
            dlg->findChild<QCheckBox*>(QStringLiteral("findWhole"))->setChecked(true);
            // Vers l'avant, du bas vers le haut : d'abord le calque du bas, puis celui du haut
            QVERIFY(dlg->findNext());
            QCOMPARE(dlg->foundLayer(), low);
            QCOMPARE(s->doc().active(), low);
            QVERIFY(dlg->replaceFind()); // remplace et trouve la suivante
            QCOMPARE(dlg->foundLayer(), high);
            QCOMPARE(s->doc().layer(low).text->text, std::string("Bonjour le chien"));
            QVERIFY(dlg->replace());
            QCOMPARE(s->doc().layer(high).text->text, std::string("Un chien, deux chats"));
            QVERIFY(!dlg->findNext()); // « chats » n'est pas un mot entier « chat »
            // Tout remplacer sans « Mot entier »
            dlg->findChild<QCheckBox*>(QStringLiteral("findWhole"))->setChecked(false);
            QCOMPARE(dlg->replaceAll(), 1);
            QCOMPARE(s->doc().layer(high).text->text, std::string("Un chien, deux chiens"));
            done = true;
        });
        w.command(QStringLiteral("edit.findAndReplaceText"))->trigger();
        QVERIFY(done);
        // Un seul état d'historique pour toute la boîte ; l'annuler rend les deux textes
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Rechercher et remplacer"));
        s->undo();
        QCOMPARE(s->doc().layer(low).text->text, std::string("Bonjour le chat"));
        QCOMPARE(s->doc().layer(high).text->text, std::string("Un chat, deux chats"));
        // Tout le texte verrouillé : commande grisée
        s->doc().layer(low).locks = img::LockAll;
        s->doc().layer(high).locks = img::LockAll;
        s->commit(QStringLiteral("Verrou"));
        QTRY_VERIFY(!w.command(QStringLiteral("edit.findAndReplaceText"))->isEnabled());
    }

    void copyCss()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        Session* s = canvas->session();
        QAction* copy = w.command(QStringLiteral("layer.copyCSS"));
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({5, 6, 20, 10}, {0, 0, 255, 255});
        s->pixelsChanged(QRect(0, 0, 100, 80));
        s->commit(QStringLiteral("Bleu"));
        QTRY_VERIFY(copy->isEnabled());
        QGuiApplication::clipboard()->clear();
        copy->trigger();
        const QString css = QGuiApplication::clipboard()->text();
        QVERIFY(css.startsWith(QStringLiteral(".Calque_1 {\n  background-image: url(\"Calque 1.png\");")));
        QVERIFY(css.contains(QStringLiteral("left: 5px;\n  top: 6px;\n  width: 20px;\n  height: 10px;\n  z-index: 2;")));
    }

    void interfaceLanguage()
    {
        // Traduction anglaise compilée dans la ressource :/i18n (translations/imagine_en.ts)
        QTranslator english;
        QVERIFY(english.load(QStringLiteral(":/i18n/imagine_en.qm")));
        QCOMPARE(english.translate("Preferences", "Langue de l'interface :"), QStringLiteral("UI Language:"));
        // Textes du cœur, traduits par la fonction installée au démarrage (contexte « core »)
        QCoreApplication::installTranslator(&english);
        img::setTranslator([](const char* context, const char* text) { return QCoreApplication::translate(context, text).toStdString(); });
        QCOMPARE(QString::fromStdString(img::translate("core", "Ombre portée")), QStringLiteral("Drop Shadow"));
        QCoreApplication::removeTranslator(&english);
        QCOMPARE(QString::fromStdString(img::translate("core", "Ombre portée")), QStringLiteral("Ombre portée"));
        img::setTranslator(nullptr);

        // Menus en anglais : libellés de la version anglaise de Photoshop
        i18n::setLanguage(QStringLiteral("en"));
        {
            MainWindow w;
            QCOMPARE(w.command(QStringLiteral("file.new"))->text(), QStringLiteral("New…"));
            QCOMPARE(w.command(QStringLiteral("layer.mergeVisible"))->text(), QStringLiteral("Merge Visible"));
        }
        i18n::setLanguage(QStringLiteral("fr"));
        MainWindow w;
        QCOMPARE(w.command(QStringLiteral("file.new"))->text(), QStringLiteral("Nouveau…"));

        // Préférences › Interface : la langue choisie est enregistrée pour le prochain lancement
        QSettings().remove(QStringLiteral("prefs"));
        bool done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            auto* language = dlg->findChild<QComboBox*>(QStringLiteral("prefsLanguage"));
            QVERIFY(language && language->isEnabled() && language->isVisible());
            QCOMPARE(language->count(), 2);
            language->setCurrentIndex(language->findData(QStringLiteral("en")));
            done = true;
            dlg->accept();
        });
        w.command(QStringLiteral("edit.preferences.interface"))->trigger();
        QVERIFY(done);
        QCOMPARE(QSettings().value(QStringLiteral("prefs/language")).toString(), QStringLiteral("en"));
        QCOMPARE(i18n::savedLanguage(), QStringLiteral("en"));
        QCOMPARE(i18n::language(), QStringLiteral("fr")); // au prochain lancement seulement
        QSettings().remove(QStringLiteral("prefs"));
    }

    void exportPreferences()
    {
        QSettings().remove(QStringLiteral("prefs"));
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTemporaryDir dir;
        CanvasWidget* canvas = w.newDocument(30, 20, true);
        Session* s = canvas->session();
        const QString doc = dir.filePath(QStringLiteral("photo.imagine"));
        QVERIFY(w.writeFile(canvas, doc));
        QAction* quick = w.command(QStringLiteral("file.export.quickExportAsPng"));
        QCOMPARE(quick->text(), QStringLiteral("Exportation rapide au format PNG"));
        // Fichier › Exportation › Préférences d'exportation : la page Exportation ; JPG, dossier de ressources
        bool done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            auto* format = dlg->findChild<QComboBox*>(QStringLiteral("prefsQuickFormat"));
            QVERIFY(format && format->isVisible()); // la page affichée est Exportation
            format->setCurrentIndex(1);
            QVERIFY(dlg->findChild<QSpinBox*>(QStringLiteral("prefsQuickQuality"))->isVisible());
            dlg->findChild<QRadioButton*>(QStringLiteral("prefsQuickAssets"))->setChecked(true);
            done = true;
            dlg->accept();
        });
        w.command(QStringLiteral("file.export.exportPreferences"))->trigger();
        QVERIFY(done);
        QCOMPARE(quick->text(), QStringLiteral("Exportation rapide au format JPG"));
        // L'exportation rapide écrit photo-assets/photo.jpg sans rien demander
        quick->trigger();
        const QImage jpg(dir.filePath(QStringLiteral("photo-assets/photo.jpg")));
        QVERIFY(!jpg.isNull());
        QCOMPARE(jpg.size(), QSize(30, 20));
        QSettings().remove(QStringLiteral("prefs"));
        (void)s;
    }

    void fileInfo()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, true);
        Session* s = canvas->session();
        QVERIFY(!s->isModified());
        const int states = s->history().count();
        bool done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<FileInfoDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            QCOMPARE(dlg->windowTitle(), s->title());
            // Seules Élémentaire et Données brutes sont actives
            auto* categories = dlg->findChild<QListWidget*>(QStringLiteral("fileInfoCategories"));
            QCOMPARE(categories->count(), 12);
            QVERIFY(categories->item(0)->flags() & Qt::ItemIsEnabled);
            QVERIFY(!(categories->item(1)->flags() & Qt::ItemIsEnabled));
            dlg->findChild<QLineEdit*>(QStringLiteral("fileInfoTitle"))->setText(QStringLiteral("Lever de soleil"));
            dlg->findChild<QLineEdit*>(QStringLiteral("fileInfoAuthor"))->setText(QStringLiteral("Élise"));
            dlg->findChild<QPlainTextEdit*>(QStringLiteral("fileInfoDescription"))->setPlainText(QStringLiteral("Vue depuis la colline"));
            dlg->findChild<QPlainTextEdit*>(QStringLiteral("fileInfoKeywords"))->setPlainText(QStringLiteral("soleil; matin"));
            dlg->findChild<QComboBox*>(QStringLiteral("fileInfoCopyrightStatus"))->setCurrentIndex(1);
            dlg->findChild<QPlainTextEdit*>(QStringLiteral("fileInfoCopyright"))->setPlainText(QStringLiteral("© 2026 Élise"));
            categories->setCurrentRow(11);
            const QString raw = dlg->findChild<QPlainTextEdit*>(QStringLiteral("fileInfoRaw"))->toPlainText();
            QVERIFY(raw.contains(QStringLiteral("<dc:title>")) && raw.contains(QStringLiteral("<rdf:li>matin</rdf:li>")));
            QVERIFY(raw.contains(QStringLiteral("<xmpRights:Marked>True</xmpRights:Marked>")));
            done = true;
            dlg->accept();
        });
        w.command(QStringLiteral("file.fileInfo"))->trigger();
        QVERIFY(done);
        QCOMPARE(s->doc().info.title, std::string("Lever de soleil"));
        QCOMPARE(s->doc().info.copyrightStatus, 1);
        QVERIFY(s->isModified());
        QCOMPARE(s->history().count(), states); // hors de l'historique
        // Le paquet XMP se relit tel quel
        QVERIFY(fileInfoFromXmp(fileInfoXmp(s->doc().info)) == s->doc().info);
        // Enregistré dans un PNG puis rouvert : les informations reviennent
        QTemporaryDir dir;
        const QString png = dir.filePath(QStringLiteral("soleil.png"));
        QVERIFY(w.writeFile(canvas, png, true));
        QVERIFY(w.openFile(png));
        QVERIFY(w.currentCanvas()->session()->doc().info == s->doc().info);
        // Exporter sous, « Copyright et coordonnées » : le copyright et l'auteur, pas la description
        QSettings().remove(QStringLiteral("exportAs"));
        ExportAsDialog exporter(&w, s);
        exporter.findChild<QRadioButton*>(QStringLiteral("exportCopyright"))->setChecked(true);
        QVERIFY(exporter.exportTo(dir.filePath(QStringLiteral("export.png"))));
        const img::Document::FileInfo exported = fileInfoFromFile(dir.filePath(QStringLiteral("export.png")), QImage());
        QCOMPARE(exported.copyright, s->doc().info.copyright);
        QCOMPARE(exported.author, s->doc().info.author);
        QVERIFY(exported.description.empty() && exported.title.empty());
        // Imprimer : la case Description est active, et la description est sous l'image
        PrintDialog printer(&w, s);
        auto* description = printer.findChild<QCheckBox*>(QStringLiteral("printDescription"));
        QVERIFY(description->isEnabled());
        description->setChecked(true);
        QVERIFY(printer.options().description);
    }

    void print()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(720, 360, true); // 10 × 5 pouces à 72 ppp
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 360, 360}, {0, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 720, 360));
        s->commit(QStringLiteral("Noir"));
        QSettings().remove(QStringLiteral("print"));
        QTemporaryDir dir;
        QVERIFY(w.command(QStringLiteral("file.print"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("file.printOneCopy"))->isEnabled());
        bool done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<PrintDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { dlg->reject(); });
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Paramètres d'impression Photoshop"));
            // Centré à 100 % : 25,4 × 12,7 cm, résolution d'impression 72 ppp
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("printWidth"))->value(), 25.4);
            QCOMPARE(dlg->findChild<QLabel*>(QStringLiteral("printResolution"))->text(), QStringLiteral("72 ppp"));
            auto* warning = dlg->findChild<QLabel*>(QStringLiteral("printWarning"));
            QVERIFY(!warning->text().isEmpty()); // 25,4 cm ne tiennent pas sur un A4 en portrait
            // Echelle 50 % : la largeur suit, la résolution double, l'image tient
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("printScale"))->setValue(50);
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("printWidth"))->value(), 12.7);
            QCOMPARE(dlg->findChild<QLabel*>(QStringLiteral("printResolution"))->text(), QStringLiteral("144 ppp"));
            QVERIFY(warning->text().isEmpty());
            // Mise à l'échelle du support, en paysage, avec les repères
            dlg->findChild<QRadioButton*>(QStringLiteral("printLandscape"))->setChecked(true);
            dlg->findChild<QCheckBox*>(QStringLiteral("printFit"))->setChecked(true);
            dlg->findChild<QCheckBox*>(QStringLiteral("printCornerCrop"))->setChecked(true);
            dlg->findChild<QCheckBox*>(QStringLiteral("printRegistration"))->setChecked(true);
            dlg->findChild<QCheckBox*>(QStringLiteral("printLabels"))->setChecked(true);
            QVERIFY(!dlg->findChild<QDoubleSpinBox*>(QStringLiteral("printScale"))->isEnabled());
            const PrintOptions o = dlg->options();
            QVERIFY(o.orientation == QPageLayout::Landscape && o.settings.scaleToFit && o.settings.marks.cornerCrop && o.labels);
            // L'aperçu : la moitié gauche de l'image est noire, la feuille blanche autour
            const QImage page = dlg->pagePreview();
            QVERIFY(page.width() > page.height());
            QCOMPARE(QColor(page.pixel(page.width() / 3, page.height() / 2)), QColor(Qt::black));
            QCOMPARE(QColor(page.pixel(page.width() * 2 / 3, page.height() / 2)), QColor(Qt::white));
            QCOMPARE(QColor(page.pixel(2, 2)), QColor(Qt::white));
            if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty())
                dlg->grab().save(shots + QStringLiteral("/imprimer.png"));
            // Terminé : les réglages sont retenus sans imprimer
            dlg->findChild<QPushButton*>(QStringLiteral("printDone"))->click();
            done = true;
        });
        QVERIFY(!w.command(QStringLiteral("file.print"))->isChecked());
        w.command(QStringLiteral("file.print"))->trigger();
        QVERIFY(done);
        QVERIFY(QSettings().value(QStringLiteral("print/scaleToFit")).toBool());
        QVERIFY(QSettings().value(QStringLiteral("print/landscape")).toBool());
        // Impression dans un fichier PDF avec les réglages retenus
        PrintOptions o;
        o.load();
        o.printer = QString::fromLatin1(kPdfPrinter);
        const QString pdf = dir.filePath(QStringLiteral("page.pdf"));
        QString error;
        QVERIFY2(printDocument(&w, s, o, pdf, &error), qPrintable(error));
        QFile f(pdf);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray bytes = f.readAll();
        QVERIFY(bytes.startsWith("%PDF") && bytes.size() > 1000);
        QVERIFY(bytes.contains("/MediaBox [0 0 841") || bytes.contains("/MediaBox [0 0 842")); // A4 en paysage
        // Fond perdu impossible : l'impression est refusée avec un message
        o.settings.marks.bleed = 10000;
        QVERIFY(!printDocument(&w, s, o, pdf, &error) && !error.isEmpty());
    }

    void exportAs()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(80, 60, false);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 40, 60}, {255, 0, 0, 255}); // moitié gauche rouge, droite transparente
        s->pixelsChanged(QRect(0, 0, 80, 60));
        s->commit(QStringLiteral("Rouge"));
        QSettings().remove(QStringLiteral("exportAs"));
        QTemporaryDir dir;
        QVERIFY(w.command(QStringLiteral("file.export.exportAs"))->isEnabled());
        bool done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<ExportAsDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { dlg->reject(); }); // la boîte se ferme même si une vérification échoue
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Exporter sous"));
            QVERIFY(dlg->findChild<QLabel*>(QStringLiteral("exportPreview"))->pixmap().width() > 0);
            if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty())
                dlg->grab().save(shots + QStringLiteral("/exporter-sous.png"));
            // PNG avec transparence, à 50 %
            dlg->findChild<QSpinBox*>(QStringLiteral("exportScale"))->setValue(50);
            QCOMPARE(dlg->findChild<QSpinBox*>(QStringLiteral("exportWidth"))->value(), 40);
            QVERIFY(dlg->exportTo(dir.filePath(QStringLiteral("a.png"))));
            QImage png(dir.filePath(QStringLiteral("a.png")));
            QCOMPARE(png.size(), QSize(40, 30));
            QCOMPARE(qAlpha(png.pixel(35, 15)), 0);
            QCOMPARE(QColor(png.pixel(5, 15)), QColor(255, 0, 0));
            // JPG : pas de transparence, fond blanc
            auto* format = dlg->findChild<QComboBox*>(QStringLiteral("exportFormat"));
            format->setCurrentIndex(format->findData(QStringLiteral("jpg")));
            QVERIFY(dlg->findChild<QSpinBox*>(QStringLiteral("exportQuality"))->isVisible());
            QVERIFY(dlg->exportTo(dir.filePath(QStringLiteral("b"))));
            QImage jpg(dir.filePath(QStringLiteral("b.jpg")));
            QVERIFY(!jpg.isNull() && QColor(jpg.pixel(35, 15)).lightness() > 240);
            // GIF : la moitié transparente reste transparente
            format->setCurrentIndex(format->findData(QStringLiteral("gif")));
            QVERIFY(dlg->exportTo(dir.filePath(QStringLiteral("c.gif"))));
            QFile gf(dir.filePath(QStringLiteral("c.gif")));
            QVERIFY(gf.open(QIODevice::ReadOnly));
            const QByteArray g = gf.readAll();
            int gw = 0, gh = 0, tr = -1;
            std::vector<uint8_t> idx;
            std::vector<img::Rgba8> pal;
            QVERIFY(img::decodeGif(std::vector<uint8_t>(g.begin(), g.end()), gw, gh, idx, pal, tr));
            QVERIFY(gw == 40 && gh == 30 && tr >= 0);
            QCOMPARE(int(idx[15 * 40 + 35]), tr);
            QVERIFY(pal[idx[15 * 40 + 5]].r > 200);
            // Tout mettre à l'échelle : deux tailles dans un dossier, avec leur suffixe
            format->setCurrentIndex(format->findData(QStringLiteral("png")));
            dlg->findChild<QToolButton*>(QStringLiteral("addScale"))->click();
            QVERIFY(dlg->exportTo(dir.path()));
            const QString base = s->title();
            QCOMPARE(QImage(dir.filePath(base + QStringLiteral(".png"))).width(), 40);
            QCOMPARE(QImage(dir.filePath(base + QStringLiteral("@2x.png"))).width(), 80);
            done = true;
        });
        w.command(QStringLiteral("file.export.exportAs"))->trigger();
        QVERIFY(done);
        // Calque › Exporter sous : le calque seul, rogné à ses pixels visibles (40 × 60), sous le nom du calque
        done = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<ExportAsDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { dlg->reject(); });
            QCOMPARE(dlg->findChild<QSpinBox*>(QStringLiteral("exportWidth"))->value(), 40);
            QVERIFY(dlg->exportTo(dir.filePath(QStringLiteral("calque"))));
            QCOMPARE(QImage(dir.filePath(QStringLiteral("calque.png"))).size(), QSize(40, 60));
            done = true;
        });
        w.command(QStringLiteral("layer.exportAs"))->trigger();
        QVERIFY(done);
        QCOMPARE(QSettings().value(QStringLiteral("exportAs/format")).toString(), QStringLiteral("png"));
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
        QVERIFY(w.command(QStringLiteral("edit.transform.warp"))->isEnabled());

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
        s->addLayer();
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


    // Masque de fusion à l'affichage : seul en gris, en surimpression (touche « \\ »), Options d'affichage
    void maskView()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        Session* s = canvas->session();
        s->addLayer();
        QVERIFY(s->addMask(Session::MaskKind::HideAll));
        s->setEditingMask(false);
        // « \\ » : la surimpression, puis l'image
        QTest::keyClick(&w, Qt::Key_Backslash);
        QCOMPARE(s->maskView(), 2);
        QVERIFY(!img::viewIsPlain(s->doc()));
        QTest::keyClick(&w, Qt::Key_Backslash);
        QCOMPARE(s->maskView(), 0);
        // Masque seul : il devient la cible ; un clic sur la vignette du calque rend l'image
        s->setMaskView(1);
        QVERIFY(s->editingMask());
        uint8_t px[4];
        img::compositeView(s->doc(), {10, 10, 1, 1}, px, 4);
        QCOMPARE(int(px[0]), 0); // tout masqué : noir
        s->setEditingMask(false);
        QCOMPARE(s->maskView(), 0);
        // Changer de calque rend l'image
        s->setMaskView(2);
        s->setActiveLayer(0);
        QCOMPARE(s->doc().maskView, 0);
        s->setActiveLayer(1);
        // Options d'affichage : couleur et opacité, gardées pour les documents suivants, pas dans l'historique
        const int states = s->history().count();
        QTimer::singleShot(0, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("maskDisplayOptions"));
            dlg->findChild<QSpinBox*>(QStringLiteral("maskOverlayOpacity"))->setValue(70);
            dlg->accept();
        });
        w.maskDisplayOptions();
        QCOMPARE(int(s->doc().maskOverlayOpacity), 70);
        QCOMPARE(s->history().count(), states);
        // Panneau Couches : la couche provisoire « Calque 1 Masque » après les couleurs (PhotoCraft)
        ChannelsPanel* panel = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (x->objectName() == QStringLiteral("channelsPanel")) panel = qobject_cast<ChannelsPanel*>(x);
        QVERIFY(panel);
        auto* list = panel->findChild<QListWidget*>(QStringLiteral("channelList"));
        QTRY_COMPARE(list->count(), 5);
        QCOMPARE(list->item(4)->text(), QStringLiteral("Calque 1 Masque"));
        // Un clic la cible ; Ctrl + clic en fait la sélection (tout masqué : rien)
        panel->click(4, {});
        QVERIFY(s->editingMask());
        panel->click(0, {});
        QVERIFY(!s->editingMask());
        // Son œil : la surimpression
        const auto clickEye = [&](int row) {
            const QRect r = list->visualItemRect(list->item(row));
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(r.left() + 8, r.center().y()));
            QApplication::processEvents();
        };
        clickEye(4);
        QTRY_COMPARE(s->maskView(), 2);
        QTRY_COMPARE(list->count(), 5);
        clickEye(4);
        QTRY_COMPARE(s->maskView(), 0);
        // Masque seul en gris : l'œil du composite rend la surimpression
        s->setMaskView(1);
        QTRY_VERIFY(!list->item(0)->data(Qt::UserRole + 1).toBool());
        clickEye(0);
        QTRY_COMPARE(s->maskView(), 2);
        // Dupliquer la couche : le masque devient une couche alpha
        QTimer::singleShot(0, [] {
            auto* dlg = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            QCOMPARE(dlg->textValue(), QStringLiteral("Calque 1 Masque copie"));
            dlg->accept();
        });
        panel->contextChoice_ = 0;
        const QPoint at = list->visualItemRect(list->item(4)).center();
        QContextMenuEvent ev(QContextMenuEvent::Mouse, at, list->viewport()->mapToGlobal(at));
        QApplication::sendEvent(list->viewport(), &ev);
        QCOMPARE(s->doc().channels.size(), size_t(1));
        QCOMPARE(s->doc().channels[0].name, std::string("Calque 1 Masque copie"));
        QTRY_COMPARE(list->count(), 6);
        // Un calque sans masque : pas de ligne de masque
        s->setActiveLayer(0);
        QTRY_COMPARE(list->count(), 5);
        CanvasWidget* other = w.newDocument(50, 50, true);
        QCOMPARE(int(other->session()->doc().maskOverlayOpacity), 70);
        QSettings().remove(QStringLiteral("masks"));
    }

    // Transformation manuelle et masque (règles de PhotoCraft) : un masque délié ciblé se transforme seul ; un masque
    // lié suit les pixels, et avec une sélection sa partie sélectionnée seulement
    void transformMaskTarget()
    {
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(100, 100, false);
        Session* s = canvas->session();
        img::Layer* l = s->doc().activeLayer();
        l->pixels.fillRect({10, 10, 20, 10}, {255, 0, 0, 255});
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        s->doc().activeLayer()->mask->pixels.fillRect({10, 10, 10, 10}, {0, 0, 0, 255});
        s->setMaskLinked(false);
        s->setEditingMask(true);
        const int states = s->history().count();
        QVERIFY(s->beginTransform());
        const img::Affine move = img::Affine::translation(40, 50);
        s->endTransform(&move, img::Resample::Bicubic, QString());
        l = s->doc().activeLayer();
        QCOMPARE(img::contentBounds(*l), (img::Rect{10, 10, 20, 10})); // les pixels restent
        QVERIFY(l->mask->value(55, 65) < 3 && l->mask->value(15, 15) > 252);
        QCOMPARE(s->history().count(), states + 1);
        s->undo();
        QVERIFY(s->doc().activeLayer()->mask->value(15, 15) < 3);
        // Avec une sélection : seulement sa partie du masque, et la sélection suit
        s->combineSelection(img::Mask::rect(100, 100, {10, 10, 5, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(s->beginTransform());
        const img::Affine down = img::Affine::translation(0, 50);
        s->endTransform(&down, img::Resample::Bicubic, QString());
        l = s->doc().activeLayer();
        QVERIFY(l->mask->value(12, 65) < 3 && l->mask->value(12, 15) > 252 && l->mask->value(17, 15) < 3);
        QCOMPARE(img::contentBounds(*l), (img::Rect{10, 10, 20, 10}));
        QCOMPARE(s->doc().selection().bounds(), (img::Rect{10, 60, 5, 10}));
        // Masque lié, cible : il suit son calque (Photoshop) ; avec une sélection, sa partie sélectionnée suit les pixels
        s->undo();
        s->setMaskLinked(true);
        s->setEditingMask(false);
        QVERIFY(s->beginTransform());
        s->endTransform(&down, img::Resample::Bicubic, QString());
        l = s->doc().activeLayer();
        QVERIFY(l->mask->value(12, 65) < 3 && l->mask->value(12, 15) > 252);
        QVERIFY(l->mask->value(17, 15) < 3 && l->mask->value(17, 65) > 252);
        QCOMPARE(l->pixelAt(12, 65).a, uint8_t(255));
        QCOMPARE(l->pixelAt(12, 15).a, uint8_t(0));

        // Calque de réglage : Ctrl+T et les rotations transforment son masque (lié ou non)
        s->undo();
        s->deselect();
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
        img::Layer* adj = s->doc().activeLayer();
        QVERIFY(adj->adjustment && adj->mask);
        adj->mask->pixels.fillRect({10, 10, 10, 10}, {0, 0, 0, 255});
        QVERIFY(w.command(QStringLiteral("edit.freeTransform"))->isEnabled());
        QVERIFY(s->beginTransform());
        s->endTransform(&move, img::Resample::Bicubic, QString());
        adj = s->doc().activeLayer();
        QVERIFY(adj->mask->value(55, 65) < 3 && adj->mask->value(15, 15) > 252);
        w.command(QStringLiteral("edit.transform.flipHorizontal"))->trigger();
        QVERIFY(s->doc().activeLayer()->mask->value(55, 65) < 3); // le carré tourne autour de son propre centre
        QVERIFY(!w.command(QStringLiteral("edit.contentAwareScale"))->isEnabled());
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


    // Plusieurs calques sélectionnés : mode, opacité, fond et verrous du panneau changent chacun d'eux, en un état
    void selectedLayersSettings()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        s->addLayer();
        s->addLayer();
        s->addLayer();
        QCOMPARE(d.layerCount(), 4);
        s->setActiveLayer(3);
        d.setLayerSelected(1, true); // calques 1 et 3, pas 2 ni l'arrière-plan
        emit s->layersChanged();
        auto* panel = w.findChild<LayersPanel*>();
        const int states = s->history().count();
        QComboBox* blend = nullptr;
        for (QComboBox* c : panel->findChildren<QComboBox*>())
            if (c->findData(static_cast<int>(img::BlendMode::Multiply)) >= 0) blend = c;
        QVERIFY(blend);
        blend->setCurrentIndex(blend->findData(static_cast<int>(img::BlendMode::Multiply)));
        emit blend->activated(blend->currentIndex());
        QCOMPARE(d.layer(1).blend, img::BlendMode::Multiply);
        QCOMPARE(d.layer(3).blend, img::BlendMode::Multiply);
        QCOMPARE(d.layer(2).blend, img::BlendMode::Normal);
        QCOMPARE(s->history().count(), states + 1);
        QList<QSpinBox*> spins = panel->findChildren<QSpinBox*>();
        QVERIFY(spins.size() >= 2);
        spins[0]->setValue(40); // Opacité
        QTRY_COMPARE(s->history().count(), states + 2);
        QCOMPARE(d.layer(1).opacity, 102);
        QCOMPARE(d.layer(3).opacity, 102);
        QCOMPARE(d.layer(2).opacity, 255);
        spins[1]->setValue(50); // Fond
        QTRY_COMPARE(s->history().count(), states + 3);
        QCOMPARE(d.layer(1).fillOpacity, 127);
        QCOMPARE(d.layer(3).fillOpacity, 127);
        QCOMPARE(d.layer(2).fillOpacity, 255);
        // Verrouiller la position : les deux
        QToolButton* lockPosition = nullptr;
        for (QToolButton* b : panel->findChildren<QToolButton*>())
            if (b->toolTip() == QStringLiteral("Verrouiller la position")) lockPosition = b;
        QVERIFY(lockPosition);
        lockPosition->click();
        QVERIFY((d.layer(1).locks & img::LockPosition) && (d.layer(3).locks & img::LockPosition));
        QVERIFY(!(d.layer(2).locks & img::LockPosition));
        QCOMPARE(s->history().count(), states + 4);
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
        QVERIFY(!w.command(QStringLiteral("edit.fill"))->isEnabled());
        QVERIFY(w.command(QStringLiteral("edit.freeTransform"))->isEnabled()); // tout le contenu, comme Photoshop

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
                auto* tree = dlg->findChild<QTreeWidget*>(QStringLiteral("shortcutsTree"));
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

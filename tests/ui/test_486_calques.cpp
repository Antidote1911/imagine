#include "common.h"

#include "dropmarks.h"
#include "i18n.h"
#include "mainwindow_p.h"
#include "optionsbar.h"
#include "screenfit.h"
#include "toolbox.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QScrollArea>

// Fenêtres et panneaux vus sur un vrai écran X11, lot 486
class UiTest486Calques : public UiTests {
    Q_OBJECT

private slots:
    void init() { QSettings().clear(); }

    // Le carré entre les deux barres de défilement cache l'image, comme elles ; il part avec elles
    void scrollBarsCornerIsFilled()
    {
        MainWindow w;
        w.resize(1000, 700);
        w.show();
        CanvasWidget* c = w.newDocument(3000, 3000, true);
        c->zoomTo(1, {0, 0});
        QTRY_VERIFY(c->horizontalScrollBar()->isVisible());
        auto* corner = c->findChild<QWidget*>(QStringLiteral("canvasScrollCorner"));
        QVERIFY(corner && corner->isVisible());
        const auto fits = [&] {
            return corner->geometry() == QRect(c->verticalScrollBar()->x(), c->horizontalScrollBar()->y(), c->verticalScrollBar()->width(), c->horizontalScrollBar()->height()) &&
                   corner->geometry().bottomRight() == c->rect().bottomRight();
        };
        QVERIFY(fits());
        w.resize(800, 600);
        QTRY_VERIFY(fits());
        const QColor shown = c->grab().toImage().pixelColor(corner->geometry().center());
        QCOMPARE(shown, corner->palette().color(QPalette::Window));
        c->setScreenMode(1);
        QVERIFY(!corner->isVisible());
        c->setScreenMode(0);
        QVERIFY(corner->isVisible());
    }

    // Un champ sans flèches donne toute sa place au nombre : « 100 % » se lit en entier à côté de la flèche du curseur
    void sliderFieldsShowTheirText()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        w.newDocument(40, 40, true);
        int seen = 0;
        for (const Tool tool : {Tool::SelectionBrush, Tool::Brush, Tool::Gradient, Tool::PaintBucket}) {
            w.setTool(tool);
            QCoreApplication::processEvents();
            for (const QSpinBox* box : w.findChildren<QSpinBox*>()) {
                if (!box->isVisible() || box->buttonSymbols() != QAbstractSpinBox::NoButtons || !box->findChild<QAction*>(QStringLiteral("sliderArrow"))) continue;
                const QLineEdit* line = box->findChild<QLineEdit*>();
                int arrow = line->width();
                for (const auto* b : line->findChildren<QToolButton*>())
                    if (b->isVisible()) arrow = std::min(arrow, b->x());
                const int text = line->fontMetrics().horizontalAdvance(box->prefix() + QString::number(box->maximum()) + box->suffix());
                QVERIFY2(text + 4 <= arrow, qPrintable(QStringLiteral("%1 : %2 dans %3").arg(box->objectName()).arg(text).arg(arrow)));
                ++seen;
            }
        }
        QVERIFY(seen >= 4);
    }

    // Un panneau seul dans sa fenêtre garde son onglet et son menu, donc Réduire en icônes ; la colonne d'icônes n'en a pas
    void lonePanelKeepsItsMenu()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(40, 40, true);
        auto* manager = w.findChild<ads::CDockManager*>();
        ads::CDockWidget* layers = manager->findDockWidget(QStringLiteral("layers"));
        QVERIFY(layers);
        ads::CFloatingDockContainer* window = manager->addDockWidgetFloating(layers);
        QTRY_VERIFY(layers->isVisible() && layers->isInFloatingContainer());
        ads::CDockAreaWidget* area = layers->dockAreaWidget();
        QTRY_VERIFY(area->titleBar()->isVisible());
        auto* menu = area->titleBar()->findChild<QToolButton*>(QStringLiteral("panelMenuButton"));
        QVERIFY(menu && menu->isVisible());
        window->hide(); // cachée avec la principale puis remontrée
        window->show();
        QTRY_VERIFY(area->titleBar()->isVisible());
        w.collapseFloating(window);
        PanelIcons* icons = w.iconColumn(1);
        QTRY_VERIFY(icons->isVisible());
        QTest::qWait(50);
        for (ads::CDockAreaWidget* a : window->dockContainer()->openedDockAreas()) QVERIFY(!a->titleBar()->isVisible());
        // Le volet d'une icône touche la colonne, restée au bord de la fenêtre même quand celle-ci est plus large
        window->resize(window->width() + 60, window->height());
        QToolButton* icon = nullptr;
        for (auto* b : icons->findChildren<QToolButton*>())
            if (b->accessibleName() == icons->title(QStringLiteral("layers")) && !b->isHidden()) icon = b;
        QVERIFY(icon);
        const int left = icons->mapTo(window, QPoint()).x();
        QVERIFY(left < 10);
        icon->click();
        QTRY_VERIFY(icons->flyout() && icons->flyout()->isVisible());
        QTest::qWait(50);
        QCOMPARE(icons->mapTo(window, QPoint()).x(), left);
        QVERIFY(icons->flyout()->x() <= left + icons->width() + 2);
    }

    // Le volet d'une icône passe au-dessus de l'image flottante qu'il croise, puis revient dans la fenêtre
    void flyoutAboveAFloatingDocument()
    {
        MainWindow w;
        w.show();
        w.newDocument(100, 80, true);
        PanelIcons* icons = w.panelIcons();
        QTRY_VERIFY(icons->isVisible());
        icons->open(QStringLiteral("history"));
        QVERIFY(icons->flyout() && !icons->flyout()->isWindow());
        const QPoint at = icons->flyout()->mapToGlobal(QPoint(0, 0));
        icons->close();
        auto* area = w.findChild<DocumentArea*>();
        area->floatDocument(w.currentCanvas());
        QWidget* frame = w.currentCanvas()->window();
        QVERIFY(frame != &w);
        frame->move(at - QPoint(30, 30));
        icons->open(QStringLiteral("history"));
        QVERIFY(icons->flyout() && icons->flyout()->isWindow());
        QCOMPARE(icons->flyout()->pos().y(), at.y());
        QCOMPARE(icons->flyout()->geometry().right() + 2, icons->mapToGlobal(QPoint(0, 0)).x()); // contre la colonne
        QTest::keyClick(icons->flyout(), Qt::Key_Escape);
        QVERIFY(!icons->flyout());
        area->arrange(DocumentArea::Layout::Tabs);
        icons->open(QStringLiteral("history"));
        QVERIFY(icons->flyout() && !icons->flyout()->isWindow());
        icons->close();
    }

    // Fenêtre basse : le panneau Couleur garde sa rangée de valeurs entière
    void colorPanelIsNotCutInALowWindow()
    {
        MainWindow w;
        w.resize(1280, 720);
        w.show();
        w.newDocument(100, 80, true);
        auto* color = w.findChild<ColorPanel*>();
        QTRY_VERIFY(color->isVisible());
        QTest::qWait(300);
        QCOMPARE(color->visibleRegion().boundingRect().height(), color->height());
    }

    // Panneau Couleur étroit : le code hexadécimal passe au-dessus des trois valeurs, rien ne se recouvre
    void narrowColorPanelStacksItsFields()
    {
        ToolState tools;
        QWidget host; // une fenêtre ne descendrait pas sous sa largeur minimale, un panneau ancré si
        host.resize(500, 300);
        auto& panel = *new ColorPanel(&tools, &host);
        panel.setMode(ColorPanel::HueCube);
        host.show();
        const auto* hex = panel.findChild<QLineEdit*>(QStringLiteral("colorHex"));
        QVERIFY(hex);
        const auto apart = [&] {
            const QWidget* last = hex;
            for (int i = 0; i < 3; ++i) {
                const auto* s = panel.findChild<QSpinBox*>(QStringLiteral("colorChannel%1").arg(i));
                if (!s || s->geometry().intersects(last->geometry()) || s->geometry().right() >= s->parentWidget()->width()) return false;
                last = s;
            }
            return true;
        };
        const auto* first = panel.findChild<QSpinBox*>(QStringLiteral("colorChannel0"));
        panel.resize(420, 230);
        QTRY_VERIFY(apart() && first->y() < hex->geometry().bottom());
        panel.resize(235, 230);
        QTRY_VERIFY(apart() && first->y() > hex->geometry().bottom());
        panel.resize(420, 230);
        QTRY_VERIFY(apart() && first->y() < hex->geometry().bottom());
    }

    // La barre d'options flottante est opaque sur l'image
    void floatingOptionsBarIsOpaque()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        CanvasWidget* c = w.newDocument(3000, 3000, true);
        c->session()->doc().activeLayer()->pixels.fillRect({0, 0, 3000, 3000}, {255, 0, 0, 255});
        c->session()->commit(QStringLiteral("Rouge"));
        c->zoomTo(1, {0, 0});
        auto* bar = w.findChild<OptionsBar*>();
        emit bar->gripDragged(w.mapToGlobal(QPoint(155, 410)), {5, 10}, true); // la poignée lâchée sur l'image
        QTRY_VERIFY(bar->isVisible() && bar->geometry().topLeft() == QPoint(150, 400));
        const QImage shown = w.grab().toImage();
        const qreal dpr = shown.devicePixelRatio();
        for (const QPoint& at : {QPoint(1, 1), QPoint(2, bar->height() / 2), QPoint(bar->width() - 3, bar->height() - 2)})
            QCOMPARE(shown.pixelColor(((bar->pos() + at) * dpr)), bar->palette().color(QPalette::Window));
    }

    // La barre des tâches d'une forme se retire pendant un geste sur l'image : elle couvrait la forme déplacée ; elle revient
    // sous la forme au relâchement
    void shapeTaskBarLeavesDuringAGesture()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        CanvasWidget* c = w.newDocument(400, 300, true);
        w.setTool(Tool::Rectangle);
        QTRY_VERIFY(c->isVisible());
        const auto send = [&](QEvent::Type type, QPointF at) {
            const QPointF p = c->fromDoc(at);
            QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, {});
            QApplication::sendEvent(c, &e);
        };
        send(QEvent::MouseButtonPress, {40, 40});
        send(QEvent::MouseMove, {120, 90});
        send(QEvent::MouseButtonRelease, {120, 90});
        w.setTool(Tool::Move);
        const auto bar = [&]() -> ContextTaskBar* {
            for (auto* b : c->findChildren<ContextTaskBar*>())
                if (b->isVisible()) return b;
            return nullptr;
        };
        QTRY_VERIFY(bar());
        const QPoint before = bar()->pos();
        send(QEvent::MouseButtonPress, {80, 60});
        QVERIFY(!bar());
        send(QEvent::MouseMove, {95, 80});
        send(QEvent::MouseMove, {110, 100});
        QVERIFY(!bar());
        send(QEvent::MouseButtonRelease, {110, 100});
        QTRY_VERIFY(bar() && bar()->pos() != before);
    }

    // Les repères d'ancrage ne couvrent que ce qu'ils dessinent : sans compositeur, leurs fenêtres seraient noires
    void dropMarksAreCutOut()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        auto* manager = w.findChild<ads::CDockManager*>();
        ads::CDockWidget* layers = manager->findDockWidget(QStringLiteral("layers"));
        auto* place = manager->findChild<ads::CDockOverlay*>();
        auto* cross = manager->findChild<ads::CDockOverlayCross*>(); // les deux premiers vont ensemble
        QVERIFY(layers && place && cross);
        QCursor::setPos(w.mapToGlobal(QPoint(5, 5)));
        place->showOverlay(layers->dockAreaWidget());
        QTRY_VERIFY(!cross->mask().isEmpty() && !place->mask().isEmpty());
        QCOMPARE(place->mask().boundingRect().size(), QSize(1, 1)); // rien n'est visé
        QVERIFY(!cross->mask().contains(QPoint(1, 1)));
        QWidget* centre = nullptr;
        for (QLabel* icon : cross->findChildren<QLabel*>())
            if (icon->property("dockWidgetArea").toInt() == ads::CenterDockWidgetArea) centre = icon;
        QVERIFY(centre);
        QTRY_VERIFY(cross->mask().contains(centre->geometry()));
        place->hideOverlay();
    }

    // Une boîte plus grande que l'écran s'y réduit, et défile si elle ne peut pas ; ses boutons restent en vue
    void dialogsStayOnTheScreen()
    {
        const QRect screen = QGuiApplication::primaryScreen()->availableGeometry();
        MainWindow w;
        w.resize(700, 600);
        w.show();
        for (const bool form : {false, true}) {
            QDialog d(&w);
            auto* list = new QVBoxLayout;
            auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
            QLineEdit* last = nullptr;
            const auto fill = [&](const auto& add) {
                for (int i = 0; i < 80; ++i) add(last = new QLineEdit(QString::number(i)));
            };
            if (form) {
                delete list;
                auto* rows = new QFormLayout(&d);
                fill([&](QLineEdit* e) { rows->addRow(QStringLiteral("Champ"), e); });
                rows->addRow(buttons);
            } else {
                d.setLayout(list);
                fill([&](QLineEdit* e) { list->addWidget(e); });
                auto* row = new QHBoxLayout;
                row->addWidget(new QCheckBox(QStringLiteral("Aperçu")));
                row->addWidget(buttons);
                list->addLayout(row);
            }
            last->setFocus();
            d.show();
            QCoreApplication::processEvents();
            QVERIFY2(screen.contains(d.geometry()), qPrintable(QStringLiteral("%1x%2").arg(d.width()).arg(d.height())));
            QVERIFY(buttons->isVisible() && d.rect().contains(QRect(buttons->mapTo(&d, QPoint()), buttons->size())));
            QCOMPARE(d.focusWidget(), last);
            QVERIFY(!last->visibleRegion().isEmpty() || last->isVisible());
            auto* scroll = d.findChild<QScrollArea*>(QStringLiteral("dialogScroll"));
            QVERIFY(scroll && !scroll->isAncestorOf(buttons));
            scroll->ensureWidgetVisible(last);
            QVERIFY(!last->visibleRegion().isEmpty());
        }
        // Une boîte qui tient reste comme elle est
        QDialog small(&w);
        auto* rows = new QVBoxLayout(&small);
        rows->addWidget(new QLineEdit);
        small.show();
        QCoreApplication::processEvents();
        QVERIFY(!small.findChild<QScrollArea*>());
        QCOMPARE(small.layout(), rows);
    }

    // Les grandes boîtes d'Imagine : tout tient sur l'écran, les boutons compris
    void largeDialogsStayOnTheScreen()
    {
        // Un petit écran, mais plus large que le minimum de la fenêtre principale
        if (qEnvironmentVariableIsEmpty("IMAGINE_PROBE")) {
            QTemporaryDir dir;
            const QString path = dir.filePath(QStringLiteral("ecran.json"));
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(R"({"screens":[{"name":"petit","x":0,"y":0,"width":1100,"height":760,"logicalDpi":96,"dpr":1}]})");
            file.close();
            QProcess again;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen:configfile=") + path);
            env.insert(QStringLiteral("IMAGINE_PROBE"), QStringLiteral("1"));
            again.setProcessEnvironment(env);
            again.setProcessChannelMode(QProcess::MergedChannels);
            again.start(QCoreApplication::applicationFilePath(), {QStringLiteral("largeDialogsStayOnTheScreen")});
            QVERIFY(again.waitForFinished(120000));
            QVERIFY2(again.exitCode() == 0, again.readAll().constData());
            return;
        }
        const QRect screen = QGuiApplication::primaryScreen()->availableGeometry();
        MainWindow w;
        w.resize(1000, 700);
        w.show();
        w.newDocument(200, 150, false);
        for (const char* id : {"edit.preferences.general", "edit.colorSettings", "file.automate.batch", "filter.blurGallery.fieldBlur", "filter.blurGallery.irisBlur",
                               "filter.render.lightingEffects", "filter.lensCorrection", "file.export.saveForWebLegacy", "filter.cameraRaw"}) {
            QAction* command = w.command(QLatin1String(id));
            QVERIFY2(command && command->isEnabled(), id);
            QRect size;
            bool ok = false, seen = false;
            QTimer::singleShot(150, &w, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!d) return;
                seen = true;
                size = d->geometry();
                ok = screen.contains(d->geometry());
                if (qstrncmp(id, "filter.blurGallery", 18) == 0) QVERIFY2(size.height() <= 700, id); // la hauteur de ses réglages
                d->reject();
            });
            command->trigger();
            QTRY_VERIFY2(seen, id);
            QVERIFY2(ok, qPrintable(QStringLiteral("%1 : %2,%3 %4x%5").arg(QLatin1String(id)).arg(size.x()).arg(size.y()).arg(size.width()).arg(size.height())));
        }
    }

    // La boîte de fichiers de Qt est en français jusqu'à ses raccourcis
    void fileDialogIsInFrench()
    {
        const QLocale before;
        i18n::install(*qApp);
        const auto undo = qScopeGuard([&] {
            for (QTranslator* t : qApp->findChildren<QTranslator*>()) delete t; // se retire en partant
            QLocale::setDefault(before);
        });
        QCOMPARE(QCoreApplication::translate("QFileDialog", "&Look in:"), QStringLiteral("&Voir dans :"));
        QCOMPARE(QCoreApplication::translate("QFileDialog", "Files of &type:"), QStringLiteral("Fichiers de &type :"));
        QCOMPARE(QCoreApplication::translate("QAbstractFileIconProvider", "Folder"), QStringLiteral("Dossier"));
    }

    // Réinitialiser l'espace de travail montre de nouveau la barre d'options et la barre d'outils
    void resetWorkspaceShowsBothBars()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        w.newDocument(100, 80, true);
        auto* options = w.findChild<OptionsBar*>();
        w.command(QStringLiteral("window.panel.tools"))->trigger();
        options->toggleViewAction()->trigger();
        QVERIFY(!options->isVisible() && !w.toolBox()->isVisible());
        w.command(QStringLiteral("workspace.reset"))->trigger();
        QVERIFY(options->isVisible());
        QVERIFY(w.toolBox()->isVisible());
        QVERIFY(w.command(QStringLiteral("window.panel.tools"))->isChecked());
    }

    // Fenêtre étroite : le volet d'un panneau réduit recouvre la colonne, il ne sort pas par le bord
    void flyoutStaysInANarrowWindow()
    {
        MainWindow w;
        w.resize(780, 700);
        w.show();
        w.newDocument(100, 80, true);
        w.command(QStringLiteral("window.panel.brushSettings"))->trigger();
        QWidget* flyout = nullptr;
        QTRY_VERIFY([&] {
            for (auto* icons : w.findChildren<PanelIcons*>())
                if (icons->flyout() && icons->flyout()->isVisible()) flyout = icons->flyout();
            return flyout != nullptr;
        }());
        QVERIFY(w.rect().contains(flyout->geometry()));
    }

    // Au premier lancement sur un petit écran, la fenêtre s'ouvre agrandie
    void windowLargerThanTheScreenOpensMaximized()
    {
        const QSize screen = QGuiApplication::primaryScreen()->availableGeometry().size();
        QWidget w;
        w.resize(500, 400);
        screenfit::fitWindow(&w);
        QVERIFY(!w.isMaximized());
        QCOMPARE(w.size(), QSize(500, 400));
        w.resize(screen.width() + 100, 400);
        screenfit::fitWindow(&w);
        QVERIFY(w.isMaximized());
        QVERIFY(w.width() <= screen.width());
    }

    // Un panneau déposé seul au bord des documents a son menu
    void lonePanelDockedHasItsMenu()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        w.newDocument(100, 80, true);
        auto* manager = w.findChild<ads::CDockManager*>();
        ads::CDockAreaWidget* centre = nullptr;
        for (int i = 0; i < manager->dockAreaCount(); ++i)
            if (manager->dockArea(i)->isCentralWidgetArea()) centre = manager->dockArea(i);
        QVERIFY(centre);
        ads::CDockAreaWidget* area = manager->addDockWidget(ads::BottomDockWidgetArea, manager->findDockWidget(QStringLiteral("color")), centre);
        auto* menu = area->titleBar()->findChild<QToolButton*>(QStringLiteral("panelMenuButton"));
        QTRY_VERIFY(menu && menu->isVisible());
    }

    // Aucun calque choisi : le titre de l'onglet n'a ni nom vide ni virgule
    void tabTitleWithoutALayer()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(60, 40, true)->session();
        s->addLayer();
        s->deselectLayers();
        QVERIFY(!s->doc().activeLayer());
        QTabWidget* tabs = w.findChild<QTabWidget*>();
        QTRY_VERIFY2(tabs->tabText(0).contains(QStringLiteral("(RVB/8")), qPrintable(tabs->tabText(0)));
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest486Calques> registered;
#include "test_486_calques.moc"

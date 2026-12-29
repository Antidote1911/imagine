#include "common.h"

// Règles reprises de PhotoCraft : règles qui bordent la vue, barre des tâches contextuelle, zoom tapé, barre de l'outil Règle,
// défilement au-delà des bords, menu d'un onglet flottant, tranches divisées
class UiTest419ObjetsB : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.resize(1200, 900);
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }

private slots:
    // Les règles bordent la vue : son centre et le zoom se comptent dans ce qu'elles laissent
    void rulersBorderTheView()
    {
        MainWindow w;
        QVERIFY(shown(w));
        QAction* rulers = w.command(QStringLiteral("view.rulers"));
        rulers->setChecked(false);
        CanvasWidget* c = w.newDocument(4000, 3000, true);
        QCoreApplication::processEvents();
        QCOMPARE(c->viewRect(), c->rect());
        c->zoomTo(1, QPointF(c->viewRect().center()));
        c->centerOn({2000, 1500});
        const QPointF centre = c->toDoc(QPointF(c->viewRect().center()));
        const QPointF corner = c->fromDoc({0, 0});
        rulers->trigger();
        QCoreApplication::processEvents();
        QCOMPARE(c->viewRect(), c->rect().adjusted(16, 16, 0, 0));
        QVERIFY(QLineF(c->toDoc(QPointF(c->viewRect().center())), centre).length() < 1.5);
        QCOMPARE(c->fromDoc({0, 0}) - corner, QPointF(8, 8));
        // Un cran de zoom garde ce centre
        c->zoomStep(true, QPointF(c->viewRect().center()));
        QVERIFY(QLineF(c->toDoc(QPointF(c->viewRect().center())), centre).length() < 1.5);
        c->zoomTo(1, QPointF(c->viewRect().center()));
        rulers->trigger();
        QCoreApplication::processEvents();
        QVERIFY(QLineF(c->toDoc(QPointF(c->viewRect().center())), centre).length() < 1.5);
        c->session()->setUnsaved(false);
    }

    // Barre des tâches : jamais sur les règles ni sur les barres de défilement ; épinglée, sa place vaut pour chaque vue et revient au
    // lancement suivant (PhotoCraft #16231, #19762)
    void taskBarPlace()
    {
        const auto bar = [](MainWindow& w) {
            QCoreApplication::processEvents();
            for (ContextTaskBar* b : w.findChildren<ContextTaskBar*>())
                if (b->isVisible()) return b;
            return static_cast<ContextTaskBar*>(nullptr);
        };
        QPoint kept;
        {
            MainWindow w;
            QVERIFY(shown(w));
            w.command(QStringLiteral("window.panel.contextualTaskBar"))->setChecked(true);
            w.command(QStringLiteral("view.rulers"))->setChecked(true);
            CanvasWidget* c = w.newDocument(300, 200, true);
            c->session()->selectAll();
            QTRY_VERIFY(bar(w));
            ContextTaskBar* b = bar(w);
            const QRect open = c->openArea().toRect();
            QVERIFY(open.top() >= 16 && open.right() < c->width() - 5);
            b->dragTo({0, 0});
            QVERIFY(b->x() >= open.x() && b->y() >= open.y());
            b->dragTo({5000, 5000});
            QVERIFY(open.contains(b->geometry()));
            b->dragTo(open.topLeft() + QPoint(70, 50));
            b->setPinned(true);
            kept = b->pos() - open.topLeft();
            QCOMPARE(kept, QPoint(70, 50));
            // Les règles cachées, la place reste la même dans la vue
            w.command(QStringLiteral("view.rulers"))->trigger();
            QTRY_COMPARE(bar(w)->pos() - c->openArea().toRect().topLeft(), kept);
            c->session()->setUnsaved(false);
        }
        ContextTaskBar::sharedPlace() = {}; // un autre lancement
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(500, 400, true);
        c->session()->selectAll();
        QTRY_VERIFY(bar(w));
        ContextTaskBar* b = bar(w);
        QVERIFY(b->pinned());
        QCOMPARE(b->pos() - c->openArea().toRect().topLeft(), kept);
        b->resetPosition();
        QVERIFY(!QSettings().contains(QStringLiteral("taskBar/at")) && !QSettings().value(QStringLiteral("taskBar/pinned")).toBool());
        c->session()->setUnsaved(false);
    }

    // Zoom de la barre d'état : un pourcentage ou un rapport ; hors des bornes, la plus proche et une alerte ; illisible, rien
    void typedZoom()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        auto* field = w.findChild<QLineEdit*>(QStringLiteral("statusZoom"));
        QVERIFY(field);
        const auto type = [&](const QString& text) {
            field->setText(text);
            emit field->editingFinished();
            auto* alert = w.findChild<QMessageBox*>(QStringLiteral("invalidZoomAlert"));
            const QString said = alert ? alert->text() : QString();
            delete alert;
            return said;
        };
        for (const auto& [text, zoom] : std::initializer_list<std::pair<const char*, double>>{
                 {"50", .5}, {"33,3 %", .333}, {"25.5", .255}, {"1/4", .25}, {"3:2", 1.5}, {"12800", 128}}) {
            QCOMPARE(type(QString::fromLatin1(text)), QString());
            QVERIFY2(std::abs(c->zoom() - zoom) < 1e-9, text);
        }
        const QString range = QStringLiteral("Un nombre compris entre 0,67 % et %1 % est requis. La valeur la plus proche a été insérée.").arg(QLocale().toString(12800., 'f', 2));
        for (const auto& [text, zoom] : std::initializer_list<std::pair<const char*, double>>{{"20000", 128}, {"0", 2. / 300}, {"-5", 2. / 300}, {"0,1", 2. / 300}}) {
            c->zoomTo(1, QPointF(c->viewRect().center()));
            const QString said = type(QString::fromLatin1(text));
            QVERIFY2(QString(said).remove(QChar(0xA0)).remove(QChar(0x202F)).remove(QLatin1Char(' ')).replace(QLatin1Char('.'), QLatin1Char(',')) ==
                         QString(range).remove(QChar(0xA0)).remove(QChar(0x202F)).remove(QLatin1Char(' ')).replace(QLatin1Char('.'), QLatin1Char(',')),
                     qPrintable(said));
            QCOMPARE(c->zoom(), zoom);
        }
        c->zoomTo(1. / 3, QPointF(c->viewRect().center()));
        const double third = c->zoom();
        for (const char* text : {"abc", "", "1/0", "5/x"}) {
            QCOMPARE(type(QString::fromLatin1(text)), QString());
            QCOMPARE(c->zoom(), third);
        }
        // Le champ quitté sans rien taper ne ramène pas le zoom à ses deux décimales
        emit field->editingFinished();
        QCOMPARE(c->zoom(), third);
    }

    // Redresser le calque est grisé pour ce qu'il ne tourne pas ; sans ligne, des zéros (PhotoCraft #12033, #11989)
    void rulerOptionsBar()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        Session* s = c->session();
        w.setTool(Tool::Ruler);
        const auto value = [&](int i) { return w.findChild<QLabel*>(QStringLiteral("ruler%1").arg(i))->text(); };
        auto* turn = w.findChild<QPushButton*>(QStringLiteral("rulerStraighten"));
        auto* clear = w.findChild<QPushButton*>(QStringLiteral("rulerClear"));
        QVERIFY(turn && clear);
        for (const int i : {0, 1, 2, 3, 5}) QCOMPARE(value(i), QStringLiteral("0.00"));
        QCOMPARE(value(4), QStringLiteral("0.0") + QChar(0xB0));
        QVERIFY(value(6).isEmpty() && !turn->isEnabled() && !clear->isEnabled());
        const auto at = [c](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        QTest::mousePress(c, Qt::LeftButton, {}, at(40, 60));
        QTest::mouseMove(c, at(200, 90));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(200, 90));
        QVERIFY(c->ruler());
        QVERIFY(clear->isEnabled() && !turn->isEnabled()); // l'arrière-plan
        s->addLayer();
        const int one = s->doc().active();
        QCoreApplication::processEvents();
        QVERIFY(turn->isEnabled());
        for (const int lock : {int(img::LockAll), int(img::LockPosition)}) {
            s->setLayerLocks(one, static_cast<uint8_t>(lock));
            QCoreApplication::processEvents();
            QVERIFY(!turn->isEnabled());
        }
        s->setLayerLocks(one, img::LockPixels);
        QCoreApplication::processEvents();
        QVERIFY(turn->isEnabled());
        s->setLayerLocks(one, 0);
        // Masqué : le bouton reste, l'alerte dit pourquoi
        s->setLayerVisible(one, false);
        QCoreApplication::processEvents();
        QVERIFY(turn->isEnabled());
        s->setLayerVisible(one, true);
        w.command(QStringLiteral("layer.groupLayers"))->trigger();
        const int group = s->doc().active();
        QVERIFY(s->doc().isGroup(group));
        QCoreApplication::processEvents();
        QVERIFY(!turn->isEnabled());
        s->setLayerLocks(group, img::LockPosition);
        s->setActiveLayer(s->doc().childrenOf(group).front());
        QCoreApplication::processEvents();
        QVERIFY(!turn->isEnabled());
        s->setUnsaved(false);
    }

    // La taille des marqueurs et celle des étiquettes ont chacune leur nom dans l'Historique (PhotoCraft #11763)
    void countSizeNames()
    {
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(100, 80, true)->session();
        w.setTool(Tool::Count);
        auto* bar = w.findChild<OptionsBar*>();
        const auto last = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        emit bar->countSizesEdited(7, Session::countDefaults().labelSize == 20 ? 20 : Session::countDefaults().labelSize);
        const img::CountGroup g = s->doc().countGroups.empty() ? Session::countDefaults() : s->doc().countGroups[0];
        emit bar->countSizesEdited(g.markerSize == 5 ? 6 : 5, g.labelSize);
        QCOMPARE(last(), QStringLiteral("Taille des marqueurs de comptage"));
        const int marker = s->doc().countGroups[0].markerSize;
        emit bar->countSizesEdited(marker, g.labelSize == 30 ? 31 : 30);
        QCOMPARE(last(), QStringLiteral("Taille des étiquettes de comptage"));
        s->setUnsaved(false);
    }

    // Préférences › Outils › Défilement au-delà des bords : une image entière se déplace aussi, 100 pixels au moins restent ; décoché,
    // elle revient au centre
    void overscrollPreference()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        QCoreApplication::processEvents();
        c->zoomTo(1, QPointF(c->viewRect().center()));
        const QPointF centred = c->fromDoc({0, 0});
        c->panBy({40, 30});
        QCOMPARE(c->fromDoc({0, 0}), centred);
        w.tools().overscroll = true;
        c->panBy({40, 30});
        QCOMPARE(c->fromDoc({0, 0}), centred + QPointF(40, 30));
        c->panBy({-5000, 5000});
        const QRectF open = c->openArea();
        QCOMPARE(c->fromDoc({300, 0}).x(), open.left() + 100);
        QCOMPARE(c->fromDoc({0, 0}).y(), open.bottom() - 100);
        w.tools().overscroll = false;
        c->overscrollChanged();
        QCOMPARE(c->fromDoc({0, 0}), centred);
        Preferences p = Preferences::load();
        QVERIFY(!p.overscroll);
        p.overscroll = true;
        p.save();
        QVERIFY(Preferences::load().overscroll);
        c->session()->setUnsaved(false);
    }

    // Un onglet d'une fenêtre flottante a le menu des onglets ; Tout regrouper ici amène tous les documents dans cette fenêtre
    // (PhotoCraft #20773)
    void floatingTabMenu()
    {
        MainWindow w;
        QVERIFY(shown(w));
        auto* area = w.findChild<DocumentArea*>();
        QVERIFY(area);
        std::vector<CanvasWidget*> docs;
        for (int i = 0; i < 4; ++i) docs.push_back(w.newDocument(100 + i, 80, true));
        area->tabs()->setCurrentIndex(area->indexOf(docs[1]));
        w.command(QStringLiteral("window.arrange.floatInWindow"))->trigger();
        QCoreApplication::processEvents();
        QVERIFY(area->isFloating(docs[1]) && !area->isFloating(docs[0]));
        QWidget* frame = area->floatingFrame(docs[1]);
        auto* pane = frame->findChild<QTabWidget*>(QStringLiteral("floatingTabs"));
        QVERIFY(pane);
        QVERIFY(area->gatherInto(docs[1], docs[3]));
        QCoreApplication::processEvents();
        QCOMPARE(pane->count(), 4);
        const QList<QWidget*> order{pane->widget(0), pane->widget(1), pane->widget(2), pane->widget(3)};
        QCOMPARE(order, (QList<QWidget*>{docs[0], docs[2], docs[3], docs[1]})); // les ancrés, puis la fenêtre
        QCOMPARE(pane->currentWidget(), docs[3]);
        QCOMPARE(w.currentCanvas(), docs[3]);
        for (CanvasWidget* c : docs) QCOMPARE(area->floatingFrame(c), frame);
        // Le clic droit demande le menu de cet onglet
        QSignalSpy asked(area, &DocumentArea::tabMenuRequested);
        QTimer::singleShot(0, &w, [] {
            if (QWidget* menu = QApplication::activePopupWidget()) menu->close();
        });
        emit pane->tabBar()->customContextMenuRequested(pane->tabBar()->tabRect(2).center());
        QCOMPARE(asked.count(), 1);
        QCOMPARE(asked[0][0].value<QWidget*>(), docs[3]);
        // Ancré : le regroupement ordinaire
        w.command(QStringLiteral("window.arrange.consolidateAllToTabs"))->trigger();
        QCoreApplication::processEvents();
        QCOMPARE(area->floatingCount(), 0);
        QVERIFY(!area->gatherInto(docs[0], docs[0]));
    }

    // Une division en plus de 10 000 tranches est refusée d'un bloc (PhotoCraft #1020)
    void dividedSlicesLimit()
    {
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(400, 400, true)->session();
        QVERIFY(s->addSlice({0, 0, 400, 400}, QStringLiteral("t")));
        const uint32_t id = s->doc().slices[0].id;
        const auto cuts = [](int n) {
            std::vector<int> v;
            for (int i = 1; i < n; ++i) v.push_back(i);
            return v;
        };
        QVERIFY(!s->dividedSlices(id, cuts(101), cuts(100)));
        QVERIFY(!s->divideSlice(id, cuts(100), cuts(101)));
        QCOMPARE(s->doc().slices.size(), size_t(1));
        const auto most = s->dividedSlices(id, cuts(100), cuts(100));
        QVERIFY(most);
        QCOMPARE(most->size(), size_t(10000));
        s->setUnsaved(false);
    }
};
static const UiTestsIn<UiTest419ObjetsB> registered;
#include "test_419_objetsb.moc"

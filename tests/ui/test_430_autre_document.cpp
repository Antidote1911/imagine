#include "common.h"

#include "../../src/ui/layercompspanel.h"

// Un geste ou une saisie des panneaux quand le document change : lot 430
class UiTest430AutreDocument : public UiTests {
    Q_OBJECT

    static void mouse(QListWidget* list, QEvent::Type type, QPoint at)
    {
        const bool move = type == QEvent::MouseMove, up = type == QEvent::MouseButtonRelease;
        QMouseEvent e(type, QPointF(at), QPointF(list->viewport()->mapToGlobal(at)), move ? Qt::NoButton : Qt::LeftButton, up ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(list->viewport(), &e);
    }
    static QPoint eye(const QListWidget* list, int row) { return {list->visualItemRect(list->item(row)).left() + 12, list->visualItemRect(list->item(row)).center().y()}; }
    static void escape(QWidget* w)
    {
        QKeyEvent down(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(w, &down);
    }
    // Deux calques pleins au-dessus de l'arrière-plan
    static Session* filled(MainWindow& w)
    {
        Session* s = w.newDocument(60, 40, true)->session();
        for (int i = 0; i < 2; ++i) {
            s->addLayer();
            s->doc().layer(s->doc().active()).pixels.fillRect({10, 10, 20, 20}, {200, 40, 30, 255});
            s->commit(QStringLiteral("Remplir"));
        }
        return s;
    }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // Ctrl + Tab pendant un glisser sur les yeux : le glisser s'arrête dans son document, et la modification suivante de
    // celui-ci fait son propre état ; le nouveau document n'est pas touché
    void eyeSweepEndsWithItsDocument()
    {
        MainWindow w;
        w.show();
        Session* one = filled(w);
        Session* two = filled(w);
        auto* panel = w.findChild<LayersPanel*>();
        auto* list = panel->findChild<QListWidget*>();
        panel->setSession(one);
        QTRY_COMPARE(list->count(), 3);
        const int steps = one->history().index(), other = two->history().index();
        mouse(list, QEvent::MouseButtonPress, eye(list, 0));
        QTRY_VERIFY(!one->doc().layer(2).visible);
        QCOMPARE(one->history().index(), steps + 1);
        panel->setSession(two);
        QTRY_COMPARE(list->count(), 3);
        mouse(list, QEvent::MouseMove, eye(list, 1));
        QTest::qWait(10);
        QVERIFY2(two->doc().layer(1).visible, "le glisser a continué dans l'autre document");
        escape(list);
        mouse(list, QEvent::MouseButtonRelease, eye(list, 1));
        QTest::qWait(10);
        QCOMPARE(two->history().index(), other);
        QVERIFY(!one->doc().layer(2).visible);
        one->addLayer();
        QCOMPARE(one->history().index(), steps + 2);
        one->undo();
        QVERIFY(one->doc().layerCount() == 3 && !one->doc().layer(2).visible);
    }

    // De même pour les marques des compositions de calques
    void compSweepEndsWithItsDocument()
    {
        MainWindow w;
        w.show();
        const auto make = [&] {
            Session* s = filled(w);
            s->editLayers([](img::Document& d) { return img::newLayerComp(d, "Un", "", true, true, true) && img::newLayerComp(d, "Deux", "", true, true, true); }, QStringLiteral("Test"));
            return s;
        };
        Session *one = make(), *two = make();
        LayerCompsPanel panel;
        panel.resize(320, 200);
        panel.setSession(one);
        panel.show();
        QListWidget* list = panel.list();
        const auto mark = [&](int row) { // la marque Visibilité, là où un appui change la composition
            const QRect r = list->visualItemRect(list->item(row));
            return QPoint(r.right() - 58, r.center().y());
        };
        const int steps = one->history().index(), other = two->history().index();
        const int last = list->count() - 1;
        mouse(list, QEvent::MouseButtonPress, mark(last));
        QVERIFY2(one->history().index() == steps + 1, "la marque n'est pas sous l'appui");
        panel.setSession(two);
        mouse(list, QEvent::MouseMove, mark(last - 1));
        escape(list);
        mouse(list, QEvent::MouseButtonRelease, mark(last - 1));
        QCOMPARE(two->history().index(), other);
        one->addLayer();
        QCOMPARE(one->history().index(), steps + 2);
    }

    // Et pour les yeux du panneau Couches
    void channelSweepEndsWithItsDocument()
    {
        MainWindow w;
        w.show();
        Session* one = w.newDocument(40, 30, true)->session();
        Session* two = w.newDocument(40, 30, true)->session();
        QTabWidget* tabs = w.documentArea()->tabs();
        tabs->setCurrentIndex(0);
        w.showPanel(QStringLiteral("channels"));
        auto* list = w.findChild<QListWidget*>(QStringLiteral("channelList"));
        QVERIFY(list);
        QTRY_VERIFY(list->isVisible() && list->count() == 4);
        const auto shown = [](Session* s) { return std::array{s->doc().colorShown[0], s->doc().colorShown[1], s->doc().colorShown[2]}; };
        const std::array all{true, true, true};
        two->setChannelVisible(1, false); // Échap remontrerait cette couche
        mouse(list, QEvent::MouseButtonPress, eye(list, 1));
        QTRY_VERIFY(!one->doc().colorShown[0]);
        tabs->setCurrentIndex(1);
        QTest::qWait(20);
        const auto before = shown(two);
        QVERIFY(before != all && list->count() == 4);
        mouse(list, QEvent::MouseMove, eye(list, 3));
        QTest::qWait(10);
        QVERIFY2(shown(two) == before, "le glisser a continué dans l'autre document");
        escape(list);
        QTest::qWait(10);
        QVERIFY2(shown(two) == before, "Échap a rendu les yeux de l'autre document");
        mouse(list, QEvent::MouseButtonRelease, eye(list, 3));
    }

    // Une opacité tapée sans Entrée, puis un autre onglet : la valeur et son état vont au document où elle a été tapée
    void typedOpacityStaysInItsDocument()
    {
        for (const char* name : {"panelOpacity", "fill"}) {
            MainWindow w;
            w.show();
            Session* one = filled(w);
            Session* two = filled(w);
            QTabWidget* tabs = w.documentArea()->tabs();
            tabs->setCurrentIndex(0);
            QVERIFY(w.currentSession() == one);
            w.activateWindow();
            QVERIFY(QTest::qWaitForWindowActive(&w));
            auto* field = w.findChild<LayersPanel*>()->findChild<QSpinBox*>(QLatin1String(name));
            QVERIFY(field);
            const auto value = [name](Session* s) { const img::Layer& l = s->doc().layer(2); return qRound((qstrcmp(name, "fill") ? l.opacity : l.fillOpacity) * 100 / 255.); };
            const int steps = one->history().index(), other = two->history().index();
            field->setFocus();
            field->selectAll();
            QTest::keyClicks(field, QStringLiteral("40"));
            tabs->setCurrentIndex(1);
            QTest::qWait(600);
            QCOMPARE(value(two), 100);
            QCOMPARE(two->history().index(), other);
            QCOMPARE(value(one), 40);
            QCOMPARE(one->history().index(), steps + 1);
            one->undo();
            QCOMPARE(value(one), 100);
            // La valeur déjà donnée, son état encore attendu
            tabs->setCurrentIndex(0);
            field->setValue(60);
            tabs->setCurrentIndex(1);
            QTest::qWait(600);
            QCOMPARE(two->history().index(), other);
            QCOMPARE(one->history().index(), steps + 1);
        }
    }
};

static const UiTestsIn<UiTest430AutreDocument> registered;

#include "test_430_autre_document.moc"

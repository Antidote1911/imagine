#include "common.h"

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
};

static const UiTestsIn<UiTest430AutreDocument> registered;

#include "test_430_autre_document.moc"

#include "common.h"

#include "../../src/ui/documentio.h"
#include "../../src/ui/fileinfodialog.h"
#include "../../src/ui/lensbatch.h"

// Ce qu'un geste ou une exportation pourrait perdre sans le dire, lot 431
class UiTest431Pertes : public UiTests {
    Q_OBJECT

    static void press(QListWidget* list, QPoint at, Qt::KeyboardModifiers mods)
    {
        for (const QEvent::Type type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent e(type, QPointF(at), QPointF(list->viewport()->mapToGlobal(at)), Qt::LeftButton, type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, mods);
            QApplication::sendEvent(list->viewport(), &e);
        }
    }
    static Session* masked(MainWindow& w)
    {
        Session* s = w.newDocument(60, 40, true)->session();
        s->addLayer();
        s->doc().layer(s->doc().active()).pixels.fillRect({10, 10, 20, 20}, {200, 40, 30, 255});
        s->commit(QStringLiteral("Remplir"));
        s->addMask(Session::MaskKind::RevealAll);
        return s;
    }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // Un clic sur une vignette agit après l'appui : si le document a changé entre les deux, l'autre reste tel quel
    void aLayerClickStaysInItsDocument()
    {
        MainWindow w;
        w.show();
        Session* one = masked(w);
        Session* two = masked(w);
        auto* panel = w.findChild<LayersPanel*>();
        auto* list = panel->findChild<QListWidget*>();
        const auto enabled = [](Session* s) { return s->doc().layer(1).mask && s->doc().layer(1).mask->enabled; };
        panel->setSession(one);
        QTRY_COMPARE(list->count(), 2);
        QVERIFY(enabled(one) && enabled(two));
        // La vignette du masque, là où Maj + clic désactive le masque
        const QRect row = list->visualItemRect(list->item(0));
        QPoint thumb;
        for (int x = row.left() + 60; x < row.right() && enabled(one); x += 6) {
            press(list, thumb = {x, row.center().y()}, Qt::ShiftModifier);
            QTest::qWait(5);
        }
        QVERIFY(!enabled(one));
        one->undo();
        QTest::qWait(20);
        const int steps = two->history().index();
        press(list, thumb, Qt::ShiftModifier);
        panel->setSession(two);
        QTest::qWait(20);
        QVERIFY2(enabled(two) && two->history().index() == steps, "le clic a agi sur l'autre document");
    }
};

static const UiTestsIn<UiTest431Pertes> registered;
#include "test_431_pertes.moc"

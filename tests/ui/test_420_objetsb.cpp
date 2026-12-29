#include "common.h"

// Règles reprises de PhotoCraft : « Comparer avec l'original » d'un historique relu, titres des onglets, Même position, Lasso
// magnétique hors du RVB, menu du Comptage
class UiTest420ObjetsB : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.resize(1200, 900);
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }

    // Un calque plein de cette zone, au-dessus du fond
    static int block(Session* s, img::Rect r)
    {
        s->addLayer();
        img::Layer& l = *s->doc().activeLayer();
        l.pixels.fillRect({r.x - l.x, r.y - l.y, r.w, r.h}, {200, 40, 40, 255});
        emit s->pixelsChanged(QRect(0, 0, s->doc().width(), s->doc().height()));
        return s->doc().active();
    }

    static void send(CanvasWidget* c, QEvent::Type type, QPointF doc)
    {
        const QPointF p = c->fromDoc(doc);
        QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                      type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(c, &e);
    }

private slots:
    // L'historique relu garde la place de l'image d'origine dans chaque état
    void compareInStoredHistory()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("a.imagine"));
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(200, 100, true);
        Session* s = c->session();
        s->setHistoryStored(true);
        s->resizeCanvas(QRect(-10, -20, 220, 140), {255, 255, 255, 255});
        s->turn(img::Turn::FlipHorizontal);
        QVERIFY(w.writeFile(c, path));
        s->setUnsaved(false);
        QVERIFY(w.closeDocumentView(c));
        QVERIFY(w.openFile(path));
        c = w.currentCanvas();
        s = c->session();
        QTRY_VERIFY(!s->loadingHistory());
        QCOMPARE(s->history().count(), 3);
        const auto at = [&](double x, double y) {
            const auto [a, b] = img::Homography{*s->doc().fromOpened}.apply(x, y);
            return QPointF(std::round(a * 100) / 100, std::round(b * 100) / 100);
        };
        // L'original est l'image ouverte : 220 × 140, retournée
        QVERIFY(c->canCompare());
        QCOMPARE(at(20, 30), QPointF(20, 30));
        s->undo();
        QVERIFY(c->canCompare());
        QCOMPARE(at(20, 30), QPointF(200, 30));
        s->undo();
        QVERIFY(c->canCompare());
        QCOMPARE(at(20, 30), QPointF(190, 10));
        s->setUnsaved(false);
    }
};
static const UiTestsIn<UiTest420ObjetsB> registered;
#include "test_420_objetsb.moc"

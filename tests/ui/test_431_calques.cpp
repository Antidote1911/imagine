#include "common.h"

// Panneau Calques, lot 431
class UiTest431Calques : public UiTests {
    Q_OBJECT

    static void press(QListWidget* list, int row)
    {
        const QRect r = list->visualItemRect(list->item(row));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, {r.left() + 110, r.center().y()});
        QTest::qWait(10);
    }
    static int rowOf(QListWidget* list, const QString& name)
    {
        for (int k = 0; k < list->count(); ++k)
            if (list->item(k)->text() == name) return k;
        return -1;
    }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // Un clic sur un calque laisse le clavier à la liste : Suppr et Retour arrière suppriment quand même (PhotoCraft #1534)
    void deleteKeyInTheLayersList()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(80, 60, true)->session();
        for (int i = 0; i < 4; ++i) s->addLayer();
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 5);
        const auto name = [&](int row) { return list->item(row)->text(); };
        const QString second = name(1), third = name(2);
        press(list, 1);
        QTest::keyClick(list, Qt::Key_Delete);
        QTRY_COMPARE(list->count(), 4);
        QCOMPARE(rowOf(list, second), -1);
        press(list, rowOf(list, third));
        QTest::keyClick(list, Qt::Key_Backspace);
        QTRY_COMPARE(list->count(), 3);
        QCOMPARE(rowOf(list, third), -1);
        // Avec une sélection, les pixels, pas le calque
        press(list, 0);
        s->doc().activeLayer()->pixels.fillRect({0, 0, 80, 60}, {200, 40, 30, 255});
        s->commit(QStringLiteral("Remplir"));
        s->selectAll();
        QTest::keyClick(list, Qt::Key_Backspace);
        QCOMPARE(s->doc().layerCount(), 3);
        QCOMPARE(int(s->doc().activeLayer()->pixelAt(5, 5).a), 0);
        // Pendant une transformation, rien
        s->undo();
        s->deselect();
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(w.currentCanvas()->isTransforming());
        QTest::keyClick(list, Qt::Key_Delete);
        QVERIFY(s->doc().layerCount() == 3 && w.currentCanvas()->isTransforming());
        w.currentCanvas()->cancelTransform();
        w.dropDocuments();
    }
};

static const UiTestsIn<UiTest431Calques> registered;
#include "test_431_calques.moc"

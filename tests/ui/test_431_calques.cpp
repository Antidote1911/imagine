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

    // Suppr, Retour arrière ou la corbeille, une ligne de filtre dynamique choisie : le filtre s'en va, pas l'objet (PhotoCraft #4751)
    void deleteRemovesThePickedFilter()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(80, 60, true)->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({10, 10, 40, 30}, {200, 40, 30, 255});
        s->commit(QStringLiteral("Remplir"));
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        const int object = s->doc().active();
        QVERIFY(s->doc().layer(object).smart);
        const auto fill = [&] {
            s->editSmartFilters(object, QStringLiteral("Filtres"), [](img::SmartObject& sm) {
                sm.filters.clear();
                for (const char* name : {"Un", "Deux", "Trois"}) {
                    img::SmartFilter f;
                    f.command = "filter.blur.average";
                    f.name = name;
                    sm.filters.push_back(f);
                }
            });
            QTest::qWait(20);
        };
        const auto names = [&] {
            QStringList out;
            for (const auto& f : s->doc().layer(object).smart->filters) out << QString::fromStdString(f.name);
            return out.join(u' ');
        };
        fill();
        auto* panel = w.findChild<LayersPanel*>();
        auto* list = panel->findChild<QListWidget*>();
        auto* trash = panel->findChild<QToolButton*>(QStringLiteral("deleteLayerButton"));
        QTRY_VERIFY(rowOf(list, QStringLiteral("Deux")) > 0);
        const int layers = s->doc().layerCount();
        const auto key = [&](Qt::Key k) {
            QWidget* target = QApplication::focusWidget() ? QApplication::focusWidget() : list;
            QTest::keyClick(target, k);
            QTest::qWait(20);
        };
        press(list, rowOf(list, QStringLiteral("Deux")));
        key(Qt::Key_Delete);
        QCOMPARE(s->doc().layerCount(), layers);
        QCOMPARE(names(), QStringLiteral("Un Trois"));
        // La corbeille de même, puis « Filtres dynamiques » : tous
        press(list, rowOf(list, QStringLiteral("Un")));
        trash->click();
        QCOMPARE(names(), QStringLiteral("Trois"));
        fill();
        press(list, rowOf(list, QStringLiteral("Filtres dynamiques")));
        key(Qt::Key_Backspace);
        QVERIFY(names().isEmpty() && s->doc().layerCount() == layers);
        // Un calque verrouillé garde son filtre, et n'est pas supprimé
        fill();
        press(list, rowOf(list, QStringLiteral("Deux")));
        s->doc().layer(object).locks = img::LockAll;
        key(Qt::Key_Delete);
        QVERIFY(s->doc().layerCount() == layers && names() == QStringLiteral("Un Deux Trois"));
        s->doc().layer(object).locks = 0;
        // Un clic sur l'objet lui-même oublie la ligne : Suppr supprime le calque
        press(list, rowOf(list, QStringLiteral("Deux")));
        press(list, rowOf(list, QString::fromStdString(s->doc().layer(object).name)));
        key(Qt::Key_Delete);
        QCOMPARE(s->doc().layerCount(), layers - 1);
        w.dropDocuments();
    }

    // Revenir du mode Multicouche garde la couche alpha ciblée ; une encre ciblée redevient l'image (PhotoCraft #7002)
    void multichannelKeepsTheAlphaTarget()
    {
        MainWindow w;
        Session* s = w.newDocument(40, 30, true)->session();
        const img::Document& d = s->doc();
        QVERIFY(s->newChannel(QStringLiteral("A")) && s->newChannel(QStringLiteral("B")));
        s->selectChannel(img::alphaBase(d) + 1, false);
        QCOMPARE(s->alphaTarget(), 1);
        w.command(QStringLiteral("image.mode.multichannel"))->trigger();
        QCOMPARE(s->alphaTarget(), 4);
        w.command(QStringLiteral("image.mode.rgb"))->trigger();
        QCOMPARE(d.color.format.mode, img::ColorMode::Rgb);
        QCOMPARE(s->alphaTarget(), 1);
        QVERIFY(d.channels[1].name == "B" && !s->allColorsTargeted());
        s->undo();
        QCOMPARE(s->alphaTarget(), 4);
        s->selectChannel(img::alphaBase(d) + 1, false);
        QCOMPARE(s->alphaTarget(), 1);
        w.command(QStringLiteral("image.mode.rgb"))->trigger();
        QCOMPARE(s->alphaTarget(), -1);
        QVERIFY(s->allColorsTargeted());
        w.dropDocuments();
    }

    // Remplacement de couleur : l'alerte dit ce que la cible a, avant l'œil et les verrous (PhotoCraft #17782, #17783)
    void colorReplacementNamesItsTarget()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        Session* s = canvas->session();
        QTRY_VERIFY(canvas->width() > 50);
        w.setTool(Tool::ColorReplacement);
        const auto press = [&] {
            const QPoint at = canvas->fromDoc({100, 50}).toPoint();
            const int step = s->history().index();
            QString text;
            QTest::mousePress(canvas, Qt::LeftButton, {}, at);
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                text = box->text();
                box->accept();
                QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at);
            return s->history().index() == step ? text : QStringLiteral("peint");
        };
        const auto alert = [](const char* why) { return QStringLiteral("Impossible d'utiliser l'outil Remplacement de couleur, car %1.").arg(QString::fromUtf8(why)); };
        const QString full = alert("il ne fonctionne que dans les modes à couleurs complètes"), alpha = alert("il ne fonctionne pas avec les couches alpha");
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 200, 100}, {200, 40, 30, 255});
        s->commit(QStringLiteral("Remplir"));
        s->selectChannel(0, false);
        QCOMPARE(press(), full);
        s->selectChannel(1, true);
        QCOMPARE(press(), alert("les couches cibles ne couvrent pas l'image composite"));
        s->selectChannel(-1, false);
        s->toggleQuickMask();
        QCOMPARE(press(), alpha);
        s->toggleQuickMask();
        QVERIFY(s->newChannel(QStringLiteral("A")));
        s->selectChannel(img::alphaBase(s->doc()), false);
        QCOMPARE(press(), alpha);
        s->selectChannel(-1, false);
        // Le masque d'un calque, même masqué
        w.command(QStringLiteral("layer.layerMask.revealAll"))->trigger();
        QVERIFY(s->editingMask());
        QCOMPARE(press(), full);
        s->setLayerVisible(s->doc().active(), false);
        QCOMPARE(press(), full);
        s->setLayerVisible(s->doc().active(), true);
        s->setEditingMask(false);
        QCOMPARE(press(), QStringLiteral("peint"));
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
        QVERIFY(s->doc().activeLayer()->adjustment);
        QCOMPARE(press(), alert("la cible est un calque de réglage"));
        w.dropDocuments();
    }
};

static const UiTestsIn<UiTest431Calques> registered;
#include "test_431_calques.moc"

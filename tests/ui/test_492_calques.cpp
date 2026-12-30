#include "common.h"

#include "imagedialogs.h"
#include "mainwindow_p.h"
#include "propertiespanel.h"

#include <QDoubleSpinBox>

class UiTest492Calques : public UiTests {
    Q_OBJECT

private slots:
    void init() { QSettings().clear(); }

    // Nouveau plan de travail : de 4 à 32000 px, avec les unités (PhotoCraft #25783)
    void newArtboardSizes()
    {
        const auto ask = [](QSize size, const QString& width, const QString& height) {
            QTimer::singleShot(0, qApp, [&] {
                QWidget* dlg = QApplication::activeModalWidget();
                QVERIFY(dlg);
                const auto type = [&](const char* name, const QString& text) {
                    auto* field = dlg->findChild<QDoubleSpinBox*>(QLatin1String(name));
                    QVERIFY(field);
                    if (text.isNull()) return;
                    field->setFocus();
                    field->selectAll();
                    QTest::keyClicks(field->findChild<QLineEdit*>(), text);
                };
                type("artboardDialogWidth", width);
                type("artboardDialogHeight", height);
                dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            });
            const auto c = askArtboard(nullptr, QStringLiteral("Essai"), QStringLiteral("Plan"), size, 72);
            return c ? QSize(c->width, c->height) : QSize();
        };
        QCOMPARE(ask({99999, 1}, {}, {}), QSize(32000, 4));
        QCOMPARE(ask({100, 100}, QStringLiteral("2 cm"), QStringLiteral("120,6")), QSize(57, 121));
        QCOMPARE(ask({100, 100}, QStringLiteral("99999"), QStringLiteral("0")), QSize(32000, 4));
        QCOMPARE(ask({100, 80}, QStringLiteral("abc"), QStringLiteral("1080")), QSize(100, 1080)); // un texte sans taille garde la valeur
    }

    // Une image fixe sans numéro n'est pas un calque vidéo (PhotoCraft #30185)
    void videoStillNeedsANumber()
    {
        QTemporaryDir dir;
        QImage grey(4, 4, QImage::Format_RGB32);
        grey.fill(Qt::gray);
        const QString plain = dir.filePath(QStringLiteral("cover.final.png")), numbered = dir.filePath(QStringLiteral("cover7.final.png"));
        QVERIFY(grey.save(plain) && grey.save(numbered));
        MainWindow w;
        Session* s = w.newDocument(8, 8, true)->session();
        const int steps = s->history().count();
        QString said;
        expectBox(w, &said);
        QVERIFY(!w.newVideoLayerFromFile(plain));
        QVERIFY(said.contains(QStringLiteral("cover.final.png")) && said.contains(QStringLiteral("suite numérotée")));
        QVERIFY(s->doc().layerCount() == 1 && !s->doc().timeline && s->history().count() == steps);
        QVERIFY(w.newVideoLayerFromFile(numbered));
        QCOMPARE(s->doc().layerCount(), 2);
        s->setUnsaved(false);
    }

    // Sans sélection, Copier prend le calque même quand son masque est ciblé, et Coller en fait un calque (PhotoCraft #22344)
    void copyKeepsTheMaskedLayer()
    {
        for (const bool adjustment : {true, false}) {
            MainWindow w;
            w.show();
            Session* s = w.newDocument(60, 40, true)->session();
            if (adjustment) s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
            else {
                s->addLayer();
                s->doc().activeLayer()->pixels.fillRect({0, 0, 60, 40}, {200, 10, 20, 255});
            }
            if (!s->hasMask()) QVERIFY(s->addMask(Session::MaskKind::RevealAll));
            s->doc().activeLayer()->mask->pixels.fillRect({10, 10, 20, 15}, {0, 0, 0, 255});
            s->setEditingMask(true);
            s->maskChosenInChannels();
            s->commit(QStringLiteral("Masque"));
            const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
            run("edit.copy");
            for (const char* paste : {"edit.paste", "edit.pasteSpecial.pasteInPlace"}) {
                const img::Layer below = *s->doc().activeLayer();
                const int count = s->doc().layerCount();
                run(paste);
                QCOMPARE(s->doc().layerCount(), count + 1);
                const img::Layer& got = *s->doc().activeLayer();
                QCOMPARE(bool(got.adjustment), adjustment);
                QVERIFY(got.mask && got.mask->pixels.pixel(15 - got.mask->x, 15 - got.mask->y).r == 0 && got.uid != below.uid);
                const img::LayerMask& kept = *s->doc().layer(s->doc().active() - 1).mask; // rien n'est écrit dans le masque ciblé
                QVERIFY(kept.pixels.pixel(15 - kept.x, 15 - kept.y).r == 0 && kept.outside() == below.mask->outside());
                s->setEditingMask(true);
            }
            // Le masque montré reste la cible
            s->setMaskView(1);
            run("edit.copy");
            const int count = s->doc().layerCount();
            run("edit.paste");
            QCOMPARE(s->doc().layerCount(), count);
            s->setUnsaved(false);
        }
    }

    // Négatif : Réglage et Masque en icônes dans la rangée du titre (PhotoCraft #25754)
    void invertTabsInTheHeader()
    {
        MainWindow w;
        w.resize(1500, 920);
        w.show();
        Session* s = w.newDocument(200, 100, true)->session();
        PropertiesPanel* p = w.propertiesPanel();
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
        p->kind();
        auto* title = p->findChild<QLabel*>(QStringLiteral("propertiesName"));
        QPointer<QTabBar> tabs = p->findChild<QTabBar*>(QStringLiteral("invertTabs"));
        QVERIFY(tabs);
        QTRY_VERIFY(tabs->isVisible() && tabs->width() > 20);
        QCoreApplication::processEvents();
        const auto box = [&](QWidget* x) { return QRect(x->mapTo(p, QPoint(0, 0)), x->size()); };
        QVERIFY(std::abs(box(tabs).center().y() - box(title).center().y()) <= 1);
        QVERIFY(!box(tabs).intersects(box(title)));
        for (int i = 0; i < 2; ++i) QVERIFY(tabs->tabText(i).isEmpty() && !tabs->tabIcon(i).isNull() && !tabs->accessibleTabName(i).isEmpty());
        for (int i = 0; i < 2; ++i) QVERIFY2(tabs->tabRect(i).width() == 28, qPrintable(QString::number(tabs->tabRect(i).width())));
        QVERIFY(tabs->width() == 56 && tabs->tabRect(0).left() == 0 && tabs->rect().contains(tabs->tabRect(1)));
        tabs->setFocus();
        QTest::keyClick(tabs, Qt::Key_Right);
        QVERIFY(p->findChild<QToolButton*>(QStringLiteral("maskLoadSelection")));
        QPointer<QTabBar> next = p->findChild<QTabBar*>(QStringLiteral("invertTabs"));
        QVERIFY(next && next != tabs && next->currentIndex() == 1);
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Threshold}, QStringLiteral("Seuil 1"), QStringLiteral("Seuil"));
        p->kind();
        QTRY_VERIFY(!next);
        QVERIFY(!p->findChild<QTabBar*>(QStringLiteral("invertTabs")));
        s->setUnsaved(false);
    }

    // Un panneau jamais montré flotte à la taille de son contenu, pas aux 640 × 480 de Qt
    void panelsFloatAtTheirSize()
    {
        MainWindow w;
        w.resize(1500, 920);
        w.show();
        w.newDocument(100, 80, true);
        int floating = 0;
        const auto docks = w.findChild<ads::CDockManager*>()->dockWidgetsMap();
        for (ads::CDockWidget* d : docks) {
            QAction* a = w.command(QStringLiteral("window.panel.") + d->objectName());
            if (!a) continue;
            if (!a->isChecked()) a->trigger();
            if (!d->isClosed() && !d->isInFloatingContainer()) d->setFloating();
            QCoreApplication::processEvents();
            const auto* f = d->floatingDockContainer();
            if (!f) continue;
            ++floating;
            QVERIFY2(f->size() != QSize(640, 480), qPrintable(d->objectName()));
        }
        QVERIFY(floating > 20);
        w.currentSession()->setUnsaved(false);
    }

    // L'onglet actif d'un groupe flottant se distingue des autres, comme dans une colonne
    void floatingGroupShowsItsActiveTab()
    {
        MainWindow w;
        w.resize(1500, 920);
        w.show();
        w.newDocument(100, 80, true);
        const auto docks = w.findChild<ads::CDockManager*>()->dockWidgetsMap();
        ads::CDockWidget *layers = docks[QStringLiteral("layers")], *channels = docks[QStringLiteral("channels")];
        const auto shade = [](ads::CDockWidget* d) { return d->tabWidget()->grab().toImage().pixelColor(2, 2); };
        const QColor active = shade(layers), other = shade(channels);
        QVERIFY(active != other);
        layers->dockAreaWidget()->setFloating();
        QTRY_VERIFY(layers->isInFloatingContainer() && channels->isInFloatingContainer());
        QTRY_COMPARE(shade(layers), active);
        QCOMPARE(shade(channels), other);
        w.currentSession()->setUnsaved(false);
    }

    // Un fichier déposé sur un panneau flottant s'ouvre
    void fileDroppedOnAFloatingPanel()
    {
        QTemporaryDir dir;
        QImage grey(12, 7, QImage::Format_RGB32);
        grey.fill(Qt::gray);
        const QString file = dir.filePath(QStringLiteral("gris.png"));
        QVERIFY(grey.save(file));
        MainWindow w;
        w.show();
        w.newDocument(100, 80, true);
        ads::CDockWidget* layers = w.findChild<ads::CDockManager*>()->dockWidgetsMap()[QStringLiteral("layers")];
        layers->setFloating();
        QTRY_VERIFY(layers->isInFloatingContainer());
        QWidget* frame = layers->floatingDockContainer();
        QMimeData data;
        data.setUrls({QUrl::fromLocalFile(file)});
        QDragEnterEvent enter(QPoint(40, 60), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(frame, &enter);
        QVERIFY(enter.isAccepted() && frame->acceptDrops());
        QDropEvent drop(QPointF(40, 60), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(frame, &drop);
        QTRY_COMPARE(w.currentSession()->docRect().size(), QSize(12, 7));
        w.currentSession()->setUnsaved(false);
    }

    // Un vrai double-clic : son premier clic choisit la ligne et peut refaire la liste, le second doit encore y compter
    void doubleClickAfterARebuiltList_data()
    {
        QTest::addColumn<QString>("panel");
        for (const char* id : {"channels", "paths", "history", "layers"}) QTest::newRow(id) << QString::fromLatin1(id);
    }
    void doubleClickAfterARebuiltList()
    {
        QFETCH(QString, panel);
        MainWindow w;
        w.resize(1500, 1200);
        w.show();
        Session* s = w.newDocument(100, 80, true)->session();
        QString name = QStringLiteral("Essai B");
        QVERIFY(s->newChannel(name));
        s->selectChannel(-1, false);
        s->newPath(QStringLiteral("T1"));
        s->newPath(name);
        s->newPath(QStringLiteral("T3"));
        s->newSnapshot(name);
        s->newSnapshot(QStringLiteral("I2"));
        for (const char* id : {"C1", "Essai B", "C3"})
            s->editLayers([&](img::Document& d) {
                d.addLayer(id);
                return true;
            }, QStringLiteral("Calque"));
        QAction* a = w.command(QStringLiteral("window.panel.") + panel);
        if (a->isChecked()) a->trigger(); // peut-être derrière un autre onglet
        a->trigger();
        const QHash<QString, QString> lists{{"channels", "channelList"}, {"paths", "pathsList"}, {"history", "historyList"}, {"layers", ""}};
        QAbstractItemView* view = nullptr;
        QTRY_VERIFY(([&] {
            for (QWidget* x : QApplication::allWidgets())
                if (auto* v = qobject_cast<QAbstractItemView*>(x); v && v->isVisible() && v->objectName() == lists[panel] && v->model()->rowCount() > 0) view = v;
            return view != nullptr;
        })());
        QTest::qWait(50);
        const auto line = [&] {
            const auto named = view->model()->match(view->model()->index(0, 0), Qt::DisplayRole, name);
            return !named.isEmpty() ? named[0] : view->model()->index(panel == QLatin1String("channels") ? view->model()->rowCount() - 1 : 0, 0);
        };
        const auto spot = [&] {
            const QRect r = view->visualRect(line());
            return QPoint(r.left() + std::min(r.width() / 2, 110), r.center().y());
        };
        view->scrollTo(line());
        const QPoint at = spot();
        bool boxed = false;
        QTimer::singleShot(600, &w, [&] {
            if (QWidget* m = QApplication::activeModalWidget()) boxed = true, m->close();
        });
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, at);
        QTest::qWait(60);
        QCOMPARE(spot(), at);
        QTest::mouseDClick(view->viewport(), Qt::LeftButton, {}, at);
        QTRY_VERIFY(boxed || view->viewport()->findChild<QLineEdit*>() || view->findChild<QLineEdit*>());
        if (auto* e = view->findChild<QLineEdit*>()) QTest::keyClick(e, Qt::Key_Escape);
        QTest::qWait(20);
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest492Calques> registered;
#include "test_492_calques.moc"

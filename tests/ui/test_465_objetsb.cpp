#include "common.h"

#include "actionspanel.h"
#include "batchdialog.h"
#include "core/memory.h"
#include "documentarea.h"
#include "filebands.h"
#include "layerstyledialog.h"
#include "optionsbar.h"

#include <QTabBar>
#include <QWindow>

// Les morceaux de cran d'une souris à défilement fin, Remplir loin de la zone de travail (PhotoCraft #17466), et ce qui arrive à la
// fenêtre pendant que Tout enregistrer, une action ou un lot attendent leur fichier
class UiTest465ObjetsB : public UiTests {
    Q_OBJECT

    static void turn(QWidget* on, int angle)
    {
        const QPointF p(5, 5);
        QWheelEvent e(p, on->mapToGlobal(p), {}, {0, angle}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(on, &e);
    }

    static CanvasWidget* document(MainWindow& w, const QString& path, uint32_t v)
    {
        CanvasWidget* c = w.newDocument(700, 600, true);
        Session* s = c->session();
        for (int y = 0; y < 600; ++y)
            for (int x = 0; x < 700; ++x) {
                v = v * 1664525 + 1013904223;
                s->doc().activeLayer()->pixels.fillRect({x, y, 1, 1}, {uint8_t(v >> 24), uint8_t(x), uint8_t(y), 255});
            }
        s->commit(QStringLiteral("Bruit"));
        return w.writeFile(c, path) ? c : nullptr;
    }
    static void edit(Session* s)
    {
        s->doc().activeLayer()->pixels.fillRect({40, 50, 120, 90}, {250, 10, 20, 255});
        s->commit(QStringLiteral("Retouche"));
    }

    bool native_ = false;

private slots:
    void init()
    {
        MainWindow::saveWaitMs = 0;
        native_ = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    }
    void cleanup()
    {
        MainWindow::saveWaitMs = 60000;
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native_);
        filebands::beforeReplacing = {};
    }

    // Barre d'options : huit morceaux de 15, quatre de 30 ou un cran de 120 font un pas. L'autre sens et un autre champ repartent de zéro
    void wheelBitsAddUp()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(300, 200, true);
        w.setTool(Tool::Brush);
        QList<QAbstractSpinBox*> fields;
        for (auto* f : w.findChild<OptionsBar*>()->findChildren<QSpinBox*>())
            if (f->isVisible() && f->isEnabled() && f->singleStep() == 1 && f->maximum() >= 100) fields << f;
        QVERIFY(fields.size() >= 2);
        auto *field = qobject_cast<QSpinBox*>(fields[0]), *other = qobject_cast<QSpinBox*>(fields[1]);
        const int was = field->value(), otherWas = other->value();
        const auto restore = qScopeGuard([&] { field->setValue(was), other->setValue(otherWas); });
        field->setFocus();
        field->setValue(50);
        for (const int bit : {15, 30, 120}) {
            field->setValue(50);
            const int bits = 120 / bit;
            for (int i = 0; i < bits - 1; ++i) turn(field, bit);
            QCOMPARE(field->value(), 50);
            turn(field, bit);
            QCOMPARE(field->value(), 51);
            for (int i = 0; i < 2 * bits; ++i) turn(field, -bit);
            QCOMPARE(field->value(), 49);
        }
        field->setValue(50);
        for (int i = 0; i < 7; ++i) turn(field, 15);
        for (int i = 0; i < 7; ++i) turn(field, -15); // l'autre sens ne rend pas ce qui attendait
        QCOMPARE(field->value(), 50);
        turn(field, -15);
        QCOMPARE(field->value(), 49);
        for (int i = 0; i < 7; ++i) turn(field, 15);
        other->setFocus();
        other->setValue(50);
        turn(other, 15);
        QCOMPARE(other->value(), 50);
        turn(other, 135); // 15 et 135 font un cran et un morceau
        QCOMPARE(other->value(), 51);
    }

    // Fusionner si : la poignée active avance d'un niveau par cran, non par morceau
    void wheelBitsMoveBlendIf()
    {
        img::BlendRange last;
        BlendIfSlider bar(QStringLiteral("Ce calque"), [&](const img::BlendRange& r) { last = r; });
        bar.resize(523, 40);
        bar.show();
        QVERIFY(QTest::qWaitForWindowExposed(&bar));
        bar.activateWindow();
        auto* handle = bar.findChildren<QSlider*>().first();
        handle->setFocus();
        QTRY_VERIFY(handle->hasFocus());
        const int from = handle->value();
        int steps = 0;
        for (const int bit : {15, 30, 120}) {
            for (int i = 0; i < 120 / bit - 1; ++i) turn(&bar, bit);
            QCOMPARE(handle->value(), from + steps);
            turn(&bar, bit);
            QCOMPARE(handle->value(), from + ++steps);
        }
        turn(&bar, 240);
        QCOMPARE(handle->value(), from + 5);
    }

    // Sans sélection, les pixels du calque loin de la zone de travail sont remplis aussi, jusqu'à 2^29 ; au-delà, la barre d'état le dit
    void fillFarPixels()
    {
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(100, 100, false);
        Session* s = c->session();
        const auto spots = [&](int x, int y) {
            auto& px = s->doc().activeLayer()->pixels;
            px = img::TileBuffer();
            px.fillRect({10, 10, 5, 5}, {255, 0, 0, 255});
            px.fillRect({x, y, 5, 5}, {255, 0, 0, 255});
            s->commit(QStringLiteral("Points"));
        };
        const auto at = [&](int x, int y) { return s->doc().activeLayer()->pixelAt(x, y); };
        const img::Rgba8 red{255, 0, 0, 255}, blue{0, 0, 255, 255}, none{};
        QSignalSpy told(s, &Session::refused);
        spots(19000, 9000); // 1,7 × 10^8 pixels : plus que 2^27
        if (img::measureMemory().available > uint64_t(4) << 30) {
            QVERIFY(s->fill(blue, {}, QStringLiteral("Remplir")));
            QVERIFY(at(19002, 9002) == blue && at(9000, 4000) == blue && at(50, 50) == blue);
            QCOMPARE(told.size(), 0);
            s->undo();
        }
        spots(90000, 40000);
        QVERIFY(s->fill(blue, {}, QStringLiteral("Remplir")));
        QVERIFY(at(90002, 40002) == red && at(9000, 4000) == none && at(50, 50) == blue);
        QCOMPARE(told.size(), 1);
        QVERIFY2(w.statusBar()->currentMessage().contains(QStringLiteral("zone de travail")), qPrintable(w.statusBar()->currentMessage()));
        s->setUnsaved(false);
    }

    // Pendant la boîte : la croix de la fenêtre, un onglet et Quitter ne font rien ; une autre demande d'enregistrement attend la première
    void savesHoldTheWindow_data()
    {
        QTest::addColumn<int>("what");
        QTest::addColumn<int>("during");
        const char* const names[] = {"tout enregistrer", "action", "lot"};
        const char* const acts[] = {"fermer", "enregistrer", "onglet"};
        for (int k = 0; k < 3; ++k)
            for (int a = 0; a < 3; ++a) QTest::addRow("%s, %s", names[k], acts[a]) << k << a;
    }
    void savesHoldTheWindow()
    {
        QFETCH(int, what);
        QFETCH(int, during);
        QTemporaryDir dir, out;
        MainWindow w;
        w.resize(1300, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QStringList paths;
        QList<Session*> all;
        for (int i = 0; i < 3; ++i) {
            paths << dir.filePath(QStringLiteral("image%1.png").arg(i + 1));
            CanvasWidget* c = document(w, paths.last(), 100 + i);
            QVERIFY(c);
            all << c->session();
        }
        for (Session* s : all) edit(s);
        QTabBar* const tabs = w.documentArea()->tabs()->tabBar();
        CanvasWidget* const front = w.currentCanvas();
        const int index = tabs->currentIndex();
        QVERIFY(index != 0);
        int boxes = 0;
        QStringList wrong;
        QTimer timer;
        timer.callOnTimeout(&timer, [&] {
            const QWidget* box = QApplication::activeModalWidget();
            if (!box || !box->objectName().startsWith(QLatin1String("save")) || boxes) return;
            ++boxes;
            const auto check = [&](bool ok, const char* why) {
                if (!ok) wrong << QLatin1String(why);
            };
            const int count = tabs->count(), at = tabs->currentIndex();
            if (during == 0) {
                w.windowHandle()->close(); // la croix : la boîte la retient
                check(w.isVisible() && tabs->count() == count, "croix");
                check(!w.close() && w.isVisible() && tabs->count() == count, "quitter"); // ce que fait la fin de la séance
            } else if (during == 1) {
                QTest::keyClick(w.windowHandle(), Qt::Key_S, Qt::ControlModifier);
                check(w.savingLate(), "raccourci");
                w.command(QStringLiteral("file.save"))->trigger(); // au pire : la commande même
                check(!w.savingLate(), "deuxième demande");
            } else {
                QTest::mouseClick(w.windowHandle(), Qt::LeftButton, {}, tabs->mapTo(&w, tabs->tabRect(0).center()));
                QTest::keyClick(w.windowHandle(), Qt::Key_Tab, Qt::ControlModifier);
                check(tabs->currentIndex() == at, "onglet");
            }
        });
        timer.start(5);
        filebands::beforeReplacing = [](const QString&) { QThread::msleep(300); };
        auto* panel = w.findChild<ActionsPanel*>();
        if (what == 0) w.command(QStringLiteral("file.saveAll"))->trigger();
        else if (what == 1) QVERIFY(panel->playSteps({img::ActionStep{.command = "file.save"}, img::ActionStep{.command = "image.adjustments.invert"}}));
        else {
            panel->setSets(ActionsPanel::defaultSets());
            img::Action invert;
            invert.name = "Négatif";
            invert.steps.push_back({"image.adjustments.invert", "Négatif", true, false, false, {}, {}});
            panel->sets()[0].actions = {invert};
            QTemporaryDir in;
            QVERIFY(QFile::copy(paths[0], in.filePath(QStringLiteral("a.png"))) && QFile::copy(paths[1], in.filePath(QStringLiteral("b.png"))));
            BatchSettings st;
            st.set = st.action = 0;
            st.inputDir = in.path();
            st.destination = BatchSettings::Destination::Folder;
            st.outputDir = out.path();
            st.naming = {{img::BatchName::DocName, {}}, {img::BatchName::Extension, {}}};
            QStringList errors;
            QCOMPARE(w.runBatch(st, &errors), 2);
            QVERIFY2(errors.isEmpty(), qPrintable(errors.join('\n')));
            QCOMPARE(QDir(out.path()).entryList(QDir::Files | QDir::Hidden).size(), 2);
        }
        timer.stop();
        QCOMPARE(boxes, 1);
        QVERIFY2(wrong.isEmpty(), qPrintable(wrong.join(' ')));
        QVERIFY(w.isVisible() && !w.savingLate());
        QCOMPARE(tabs->count(), 3);
        QCOMPARE(w.currentCanvas(), front);
        const auto written = [&](int i) { return QImage(paths[i]).pixelColor(60, 70) == QColor(250, 10, 20); };
        if (what == 0)
            for (int i = 0; i < 3; ++i) QVERIFY(written(i) && !all[i]->isModified());
        if (what == 1) { // l'étape d'après a touché le document enregistré, pas un autre
            QVERIFY(written(2) && !written(0) && all[2]->isModified());
            QCOMPARE(all[2]->doc().activeLayer()->pixels.pixel(60, 70).r, uint8_t(5));
            QCOMPARE(all[0]->doc().activeLayer()->pixels.pixel(60, 70).r, uint8_t(250));
        }
        for (const QString& folder : {dir.path(), out.path()})
            for (const QString& name : QDir(folder).entryList(QDir::Files | QDir::Hidden)) QVERIFY2(!QImage(QDir(folder).filePath(name)).isNull(), qPrintable(name));
        for (Session* s : all) s->setUnsaved(false);
        filebands::beforeReplacing = {};
        QVERIFY(w.close()); // l'attente finie, la fenêtre se ferme
    }
};

static const UiTestsIn<UiTest465ObjetsB> registered;
#include "test_465_objetsb.moc"

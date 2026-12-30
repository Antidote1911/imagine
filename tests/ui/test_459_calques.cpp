#include "common.h"

#include "../../src/core/smartobject.h"
#include "../../src/ui/actionspanel.h"
#include "../../src/ui/aligndialogs.h"
#include "../../src/ui/patternpicker.h"

#include <random>

// Case Pas décochée, transformation trop grande, fichiers de réglages trop gros, mémoire de Photomerge, lot 459
class UiTest459Calques : public UiTests {
    Q_OBJECT

    static CanvasWidget* opened(MainWindow& w, int width, int height)
    {
        w.resize(1200, 800);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true);
        c->zoomTo(1, QRectF(c->rect()).center());
        c->session()->addLayer();
        return c;
    }
    static void stroke(CanvasWidget* c, int y, int wait)
    {
        const auto at = [&](int x) { return c->fromDoc(QPointF(x + .5, y + .5)).toPoint(); };
        QTest::mousePress(c, Qt::LeftButton, {}, at(20));
        for (int x = 26; x <= 140; x += 6) {
            QTest::qWait(wait);
            QTest::mouseMove(c, at(x));
        }
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(140));
        QTest::qWaitFor([&] { return !c->isStroking(); });
    }

private slots:
    // Un trait lent se charge bien plus qu'avec le Pas coché ; une ligne à la touche Maj n'a pas de temps ; l'étape d'une action rejoue les
    // mêmes tampons (PhotoCraft #23527)
    void spacingFollowsTime()
    {
        MainWindow w;
        CanvasWidget* c = opened(w, 160, 160);
        QVERIFY(c);
        Session* s = c->session();
        w.setTool(Tool::Brush);
        w.tools().foreground = Qt::black;
        img::BrushSettings& b = w.tools().brush;
        b = img::BrushSettings();
        b.size = 20;
        b.hardness = 1;
        b.spacing = 0.25f;
        b.flow = 0.04f;
        b.pressureSize = false;
        b.spacingEnabled = false;
        const auto ink = [&](int y) {
            int sum = 0;
            for (int x = 40; x < 120; ++x) sum += s->doc().activeLayer()->pixels.pixel(x, y).a;
            return sum / 80;
        };
        for (const bool smoothed : {false, true}) {
            b.smoothing.enabled = smoothed;
            b.spacingEnabled = true;
            stroke(c, 30, 60);
            b.spacingEnabled = false;
            stroke(c, 80, 60);
            QVERIFY2(ink(80) > 2 * ink(30), qPrintable(QStringLiteral("%1 et %2").arg(ink(80)).arg(ink(30))));
            s->undo();
            s->undo();
        }
        // La ligne : espacée comme avec la case cochée
        const auto line = [&](int y) {
            QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc(QPointF(20.5, y + .5)).toPoint());
            QTest::qWait(60);
            QTest::mouseClick(c, Qt::LeftButton, Qt::ShiftModifier, c->fromDoc(QPointF(140.5, y + .5)).toPoint());
            return ink(y);
        };
        const int free = line(30);
        b.spacingEnabled = true;
        QCOMPARE(line(80), free);
        QVERIFY(free > 0);
        // L'étape enregistrée
        b.spacingEnabled = false;
        ActionsPanel* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        ActionsPanel::setToolRecording(true);
        const auto off = qScopeGuard([] { ActionsPanel::setToolRecording(false); });
        panel->setSets({img::ActionSet{.name = "Essai", .actions = {img::Action{.name = "Trait"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        stroke(c, 130, 20);
        panel->stop();
        const auto pixels = [&] {
            std::vector<int> out;
            for (int x = 0; x < 160; ++x) out.push_back(s->doc().activeLayer()->pixels.pixel(x, 130).a);
            return out;
        };
        const std::vector<int> drawn = pixels();
        s->undo();
        QVERIFY(pixels() != drawn);
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(pixels(), drawn);
    }

    // Une échelle dont le résultat dépasse la mémoire, ou la portée d'une projection : la boîte reste et le dit ; jouée par une
    // action, elle ne change rien (PhotoCraft #6493, #7807)
    void hugeTransformRefused()
    {
        MainWindow w;
        CanvasWidget* c = opened(w, 1000, 800);
        QVERIFY(c);
        Session* s = c->session();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 1000, 800}, {200, 30, 30, 255});
        s->notifyPixels(QRect(0, 0, 1000, 800));
        const int steps = s->history().count();
        QStringList told;
        connect(c, &CanvasWidget::message, &w, [&](const QString& text) { told << text; });
        connect(s, &Session::refused, &w, [&](const QString& text) { told << text; });
        QVERIFY(c->beginTransform());
        w.tools().transform.scaleX = w.tools().transform.scaleY = 1000;
        QVERIFY(!c->commitTransform());
        QVERIFY(c->isTransforming());
        QVERIFY2(told.size() == 1 && told[0].contains(QLocale().toString(1000000)) && told[0].contains(QLocale().toString(800000)), qPrintable(told.join(u'\n')));
        w.tools().transform.scaleX = 3000; // tient en mémoire, mais trop loin
        w.tools().transform.scaleY = 0.002;
        QVERIFY(!c->commitTransform());
        QVERIFY2(told.size() == 2 && told[1].contains(QLocale().toString(1 << 20)), qPrintable(told.join(u'\n')));
        w.tools().transform.scaleX = w.tools().transform.scaleY = 0.5;
        QVERIFY(c->commitTransform());
        QTRY_VERIFY(!c->isTransforming());
        QCOMPARE(s->history().count(), steps + 1);
        QCOMPARE(img::contentBounds(*s->doc().activeLayer()).w, 500);
        // Par la session, comme une action
        QVERIFY(s->beginTransform());
        const img::Affine huge{5000, 0, 0, 5000, 0, 0};
        s->endTransform(&huge, img::Resample::Bicubic);
        QCOMPARE(told.size(), 3);
        QCOMPARE(s->history().count(), steps + 1);
        QCOMPARE(img::contentBounds(*s->doc().activeLayer()).w, 500);
        QVERIFY(s->beginTransform());
        s->endTransformProjective(img::Homography{{5000, 0, 0, 0, 5000, 0, 1e-9, 0, 1}}, img::Resample::Bicubic);
        QCOMPARE(told.size(), 4);
        QCOMPARE(s->history().count(), steps + 1);
        // Très loin mais seulement déplacé : permis
        QVERIFY(s->beginTransform());
        const img::Affine away = img::Affine::translation(300, 0);
        s->endTransform(&away, img::Resample::Bicubic);
        QCOMPARE(told.size(), 4);
        QCOMPARE(s->history().count(), steps + 2);
    }



    // Photomerge : un panorama qui demande plus de mémoire qu'il n'en reste n'est pas commencé, et le message dit combien
    void panoramaNeedsMemory()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        std::mt19937 dice(5);
        std::vector<std::pair<img::Rect, img::Rgba8>> blocks;
        for (int k = 0; k < 4000; ++k)
            blocks.push_back({{int(dice() % 640), int(dice() % 320), int(4 + dice() % 16), int(4 + dice() % 16)}, {uint8_t(dice()), uint8_t(dice()), uint8_t(dice()), 255}});
        for (const int left : {0, 130}) {
            Session* s = w.newDocument(400, 300, false)->session();
            img::Layer& l = s->doc().layer(0);
            for (const auto& [r, c] : blocks) l.pixels.fillRect(r.translated(-left, 0).intersected({0, 0, 400, 300}), c);
            s->notifyPixels(QRect(0, 0, 400, 300));
        }
        PhotomergeChoice choice;
        choice.useOpen = true;
        choice.options.room = 1 << 20;
        QString error;
        QVERIFY(!w.photomerge(choice, error));
        QVERIFY2(error.contains(QLocale().formattedDataSize(1 << 20)) && error.contains(QStringLiteral("mémoire")), qPrintable(error));
        choice.options.room = 0;
        QVERIFY2(w.photomerge(choice, error), qPrintable(error));
    }

    // Un .shh trop gros, et une bibliothèque de motifs, se refusent en nommant leur taille et la limite (PhotoCraft #22061)
    void bigPresetNamesLimit()
    {
        QTemporaryDir dir;
        struct Case {
            const char *command, *file, *load;
            qint64 limit;
        };
        for (const Case& k : {Case{"image.adjustments.shadowsHighlights", "gros.shh", "shadowsLoad", 64 * 1024}}) {
            const QString path = dir.filePath(QLatin1String(k.file));
            QFile big(path);
            QVERIFY(big.open(QIODevice::WriteOnly) && big.resize(k.limit + 1234));
            big.close();
            MainWindow w;
            QVERIFY(opened(w, 40, 40));
            w.currentSession()->doc().activeLayer()->pixels.fillRect({0, 0, 40, 40}, {90, 90, 90, 255});
            QString told;
            QTimer answers;
            connect(&answers, &QTimer::timeout, &w, [&] {
                QWidget* top = QApplication::activeModalWidget();
                if (auto* box = qobject_cast<QMessageBox*>(top)) {
                    told = box->text();
                    box->accept();
                } else if (auto* files = qobject_cast<QFileDialog*>(top)) {
                    files->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))->setText(path);
                    QMetaObject::invokeMethod(files, "accept", Qt::QueuedConnection);
                }
            });
            QTimer::singleShot(0, &w, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                const auto close = qScopeGuard([&] { dialog->reject(); });
                QObject* load = dialog->findChild<QObject*>(QLatin1String(k.load));
                QVERIFY(load);
                answers.start(20);
                if (auto* action = qobject_cast<QAction*>(load)) action->trigger();
                else static_cast<QPushButton*>(load)->click();
                answers.stop();
            });
            QVERIFY(w.command(QLatin1String(k.command)));
            w.command(QLatin1String(k.command))->trigger();
            QVERIFY2(told.contains(QLocale().toString(k.limit + 1234)) && told.contains(QLocale().toString(k.limit)), qPrintable(QLatin1String(k.file) + QStringLiteral(" : ") + told));
        }
        QFile motifs(dir.filePath(QStringLiteral("gros.pat")));
        QVERIFY(motifs.open(QIODevice::WriteOnly) && motifs.resize((qint64(1) << 30) + 7)); // creux : rien sur le disque
        motifs.close();
        QString why;
        QVERIFY(!PatternLibrary::instance().importFile(motifs.fileName(), why));
        QVERIFY2(why.contains(QLocale().toString((qint64(1) << 30) + 7)) && why.contains(QLocale().toString(qint64(1) << 30)), qPrintable(why));
    }
};

static const UiTestsIn<UiTest459Calques> registered;

#include "test_459_calques.moc"

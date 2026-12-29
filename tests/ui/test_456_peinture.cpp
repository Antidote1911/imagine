#include "common.h"

#include "mainwindow_p.h"

#include <QProgressDialog>

// Règles reprises de PhotoCraft : le remplissage d'après le contenu d'une grande image finit dans un autre fil
class UiTest456Peinture : public UiTests {
    Q_OBJECT

    static bool same(const img::Document& a, const img::Document& b)
    {
        if (a.layerCount() != b.layerCount() || a.bounds() != b.bounds()) return false;
        for (int y = 0; y < a.height(); ++y)
            for (int x = 0; x < a.width(); ++x)
                if (a.layer(0).pixelAt(x, y) != b.layer(0).pixelAt(x, y)) return false;
        return a.selection().bounds() == b.selection().bounds();
    }

private slots:
    // Remplir › Contenu pris en compte, puis Supprimer et remplir : boîte d'attente, même image, un état, abandon (PhotoCraft #22244)
    void contentAwareFillApart456()
    {
        const auto clean = qScopeGuard([wait = Session::wholeWaitMs] { Session::wholeWaitMs = wait; });
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(900, 700, true)->session();
        s->editLayers([](img::Document& d) {
            for (int y = 0; y < 700; y += 7)
                for (int x = 0; x < 900; x += 7) d.layer(0).pixels.fillRect({x, y, 7, 7}, {uint8_t(x / 4), uint8_t(y / 3), uint8_t(x * y % 97 + 80), 255});
            d.layer(0).pixels.fillRect({400, 300, 60, 50}, {255, 0, 0, 255});
            return true;
        }, QStringLiteral("Test"));
        s->combineSelection(img::Mask::rect(900, 700, {250, 180, 380, 330}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        const img::Document start = s->doc();
        const int first = s->history().index();
        const auto progress = [&] { return w.findChild<QProgressDialog*>(QStringLiteral("wholeProgress")); };
        for (const char* id : {"edit.fill", "edit.deleteAndFillSelection"}) {
            const auto run = [&] {
                if (QLatin1String(id) == QLatin1String("edit.fill"))
                    QTimer::singleShot(0, &w, [] {
                        auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                        QVERIFY(dlg);
                        auto* contents = dlg->findChild<QComboBox*>();
                        contents->setCurrentIndex(contents->findText(QStringLiteral("Contenu pris en compte")));
                        dlg->accept();
                    });
                w.command(QLatin1String(id))->trigger();
            };
            // Court : fini avant de rendre la main, sans boîte
            Session::wholeWaitMs = 60000;
            run();
            QVERIFY(!s->isLate() && !progress());
            QCOMPARE(s->history().index(), first + 1);
            const img::Document wanted = s->doc();
            const std::string label = s->history().label(first + 1);
            QVERIFY(!same(wanted, start) && wanted.layer(0).pixelAt(430, 325).g > 0);
            s->jumpTo(first);
            QVERIFY(same(s->doc(), start));
            // Long : l'image reste telle quelle jusqu'au résultat, le même
            Session::wholeWaitMs = 0;
            run();
            QVERIFY(s->isLate());
            QVERIFY(progress() && progress()->isVisible());
            QVERIFY(same(s->doc(), start));
            QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
            QCOMPARE(s->history().index(), first + 1);
            QCOMPARE(s->history().label(first + 1), label);
            QVERIFY(same(s->doc(), wanted));
            QTRY_VERIFY(!progress());
            s->jumpTo(first);
            // Abandonné : rien ne change
            run();
            QVERIFY(progress());
            progress()->findChild<QPushButton*>()->click();
            QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
            QTRY_VERIFY(!progress());
            QCOMPARE(s->history().index(), first);
            QVERIFY(same(s->doc(), start));
        }
        // Le masque du calque se remplit lui aussi à part
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        s->setEditingMask(true);
        QVERIFY(s->editingMask());
        s->doc().chosenMask()->pixels.fillRect({0, 0, 900, 700}, {0, 0, 0, 200});
        s->commit(QStringLiteral("Test"));
        s->doc().chosenMask()->pixels.fillRect({400, 300, 60, 50}, {0, 0, 0, 20});
        s->commit(QStringLiteral("Test"));
        s->combineSelection(img::Mask::rect(900, 700, {250, 180, 380, 330}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        {
            const Session::Later later(s);
            QVERIFY(s->contentAwareFill(img::BlendMode::Normal, 1, false, QStringLiteral("Remplir")));
            QVERIFY(s->isLate());
            s->finishLate();
        }
        QVERIFY(s->doc().chosenMask()->pixelAt(430, 325).a > 190);
        QVERIFY(s->doc().layer(0).pixelAt(430, 325).g == start.layer(0).pixelAt(430, 325).g);
    }
};

static const UiTestsIn<UiTest456Peinture> registered;
#include "test_456_peinture.moc"

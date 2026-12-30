#include "common.h"

#include "colorpicker.h"
#include "contentawarefilldialog.h"
#include "mainwindow_p.h"

#include <QLineEdit>
#include <QMessageBox>
#include <QProgressDialog>
#include <QSpinBox>
#include <QStyle>

// Règles reprises de PhotoCraft : l'outil Supprimer et l'espace Remplissage d'après le contenu finissent dans un autre fil
class UiTest462Peinture : public UiTests {
    Q_OBJECT

    static bool same(const img::Document& a, const img::Document& b)
    {
        if (a.layerCount() != b.layerCount() || a.bounds() != b.bounds() || a.active() != b.active()) return false;
        for (int i = 0; i < a.layerCount(); ++i) {
            if (a.layer(i).name != b.layer(i).name) return false;
            for (int y = 0; y < a.height(); ++y)
                for (int x = 0; x < a.width(); ++x)
                    if (a.layer(i).pixelAt(x, y) != b.layer(i).pixelAt(x, y)) return false;
        }
        return true;
    }
    static CanvasWidget* open(MainWindow& w)
    {
        CanvasWidget* canvas = w.newDocument(900, 700, true);
        canvas->session()->editLayers([](img::Document& d) {
            for (int y = 0; y < 700; y += 7)
                for (int x = 0; x < 900; x += 7) d.layer(0).pixels.fillRect({x, y, 7, 7}, {uint8_t(x / 4), uint8_t(y / 3), uint8_t(x * y % 97 + 80), 255});
            d.layer(0).pixels.fillRect({400, 300, 60, 50}, {255, 0, 0, 255});
            return true;
        }, QStringLiteral("Test"));
        return canvas;
    }
    static QProgressDialog* progress(const MainWindow& w) { return w.findChild<QProgressDialog*>(QStringLiteral("wholeProgress")); }

private slots:
    void cleanup() { Session::wholeWaitMs = wait_; }

    // Un trait de l'outil Supprimer : boîte d'attente, même image, un état, abandon ; les traits en attente reviennent (PhotoCraft #22244)
    void removeToolApart462()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = open(w);
        Session* s = canvas->session();
        w.setTool(Tool::Remove);
        w.tools().remove.brush.size = 300;
        w.tools().remove.afterEach = true;
        const img::Document start = s->doc();
        const int first = s->history().index();
        const auto stroke = [&] { QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({430, 325}).toPoint()); };
        for (const bool added : {false, true}) {
            w.tools().remove.newLayer = added;
            Session::wholeWaitMs = 60000 * kPatience;
            stroke();
            QVERIFY(!s->isLate() && !progress(w));
            QCOMPARE(s->history().index(), first + 1);
            const img::Document wanted = s->doc();
            QCOMPARE(wanted.layerCount(), added ? 2 : 1);
            QVERIFY(!same(wanted, start) && wanted.layer(added ? 1 : 0).pixelAt(430, 325).g > 0);
            s->jumpTo(first);
            Session::wholeWaitMs = 0;
            stroke();
            QVERIFY(s->isLate());
            QVERIFY(progress(w) && progress(w)->isVisible());
            QVERIFY(same(s->doc(), start));
            QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000 * kPatience);
            QCOMPARE(s->history().index(), first + 1);
            QVERIFY(same(s->doc(), wanted));
            QTRY_VERIFY(!progress(w));
            s->jumpTo(first);
            stroke();
            QVERIFY(progress(w));
            progress(w)->findChild<QPushButton*>()->click();
            QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000 * kPatience);
            QTRY_VERIFY(!progress(w));
            QCOMPARE(s->history().index(), first);
            QVERIFY(same(s->doc(), start));
        }
        // Des traits en attente, abandonnés en route, attendent de nouveau
        w.tools().remove.afterEach = false;
        stroke();
        QCOMPARE(canvas->removeWaiting(), 1);
        QVERIFY(canvas->commitRemove());
        QVERIFY(progress(w) && canvas->removeWaiting() == 0);
        progress(w)->findChild<QPushButton*>()->click();
        QTRY_COMPARE_WITH_TIMEOUT(canvas->removeWaiting(), 1, 60000 * kPatience);
        QVERIFY(!s->isLate() && s->history().index() == first);
        QVERIFY(canvas->commitRemove());
        QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000 * kPatience);
        QCOMPARE(s->history().index(), first + 1);
        QCoreApplication::processEvents();
        QCOMPARE(canvas->removeWaiting(), 0);
        // Le masque du calque aussi
        s->jumpTo(first);
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        s->setEditingMask(true);
        s->setMaskView(1);
        s->doc().chosenMask()->pixels.fillRect({400, 300, 60, 50}, {0, 0, 0, 20});
        s->commit(QStringLiteral("Test"));
        stroke();
        QVERIFY(canvas->commitRemove());
        QVERIFY(s->isLate());
        s->finishLate();
        QVERIFY(s->doc().chosenMask()->pixelAt(430, 325).a > 200);
        QCOMPARE(s->doc().layer(0).pixelAt(430, 325).g, uint8_t(0));
        s->markSaved(QStringLiteral("/tmp/essai.png"));
    }

    // Appliquer et OK de l'espace de travail : Annuler laisse l'espace ouvert et l'image telle quelle (PhotoCraft #22244)
    void contentAwareWorkspaceApart462()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = open(w)->session();
        s->combineSelection(img::Mask::rect(900, 700, {250, 180, 380, 330}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        const img::Document start = s->doc();
        const int first = s->history().index();
        img::Document wanted = start;
        bool boxed = false;
        // wait : le temps laissé sur place ; cancel : Annuler dès que la boîte d'avancement est là
        const auto run = [&](int wait, bool cancel, const std::function<void(QDialog&)>& then) {
            Session::wholeWaitMs = wait;
            boxed = false;
            QTimer::singleShot(0, &w, [&, cancel] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                QTimer look;
                connect(&look, &QTimer::timeout, dlg, [&] {
                    auto* box = progress(w);
                    if (!box || boxed) return;
                    boxed = true;
                    if (cancel) box->findChild<QPushButton*>()->click();
                });
                look.start(1);
                dlg->findChild<QPushButton*>(QStringLiteral("cafApply"))->click();
                look.stop();
                QVERIFY(!s->isLate() && dlg->isVisible());
                then(*dlg);
                dlg->reject();
            });
            w.command(QStringLiteral("edit.contentAwareFill"))->trigger();
        };
        run(60000 * kPatience, false, [&](QDialog&) { wanted = s->doc(); });
        QVERIFY(!boxed);
        QCOMPARE(s->history().index(), first + 1);
        QCOMPARE(wanted.layerCount(), 2);
        s->jumpTo(first);
        run(0, false, [](QDialog&) {});
        QVERIFY(boxed);
        QCOMPARE(s->history().index(), first + 1);
        QVERIFY(same(s->doc(), wanted));
        s->jumpTo(first);
        run(0, true, [&](QDialog& dlg) {
            QCOMPARE(s->history().index(), first);
            QVERIFY(same(s->doc(), start));
            // L'espace sert encore : OK remplit et ferme
            dlg.findChild<QPushButton*>(QStringLiteral("cafOk"))->click();
            QVERIFY(!dlg.isVisible());
        });
        QVERIFY(boxed);
        QCOMPARE(s->history().index(), first + 1);
        QVERIFY(same(s->doc(), wanted));
        s->markSaved(QStringLiteral("/tmp/essai.png"));
    }

    // Les champs du sélecteur : code court, 7 chiffres, nombre hors plage, 360°, minuscules (PhotoCraft #16739 à #16743)
    void pickerFields462()
    {
        ColorPickerDialog dlg(QColor(0xff, 0x80, 0), nullptr, QStringLiteral("Couleur d'essai"));
        dlg.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dlg));
        auto* hex = dlg.findChild<QLineEdit*>(QStringLiteral("pickerHex"));
        const auto box = [&] { return dlg.findChild<QMessageBox*>(QStringLiteral("rangeAlert")); };
        const auto type = [&](QWidget* field, const char* text, Qt::Key end) {
            field->setFocus();
            QTest::keyClick(field, Qt::Key_A, Qt::ControlModifier);
            QTest::keyClicks(field, QLatin1String(text));
            QTest::keyClick(field, end);
        };
        const auto closeBox = [&] {
            const auto* b = box();
            const QString text = b ? b->windowTitle() + u'|' + b->text() : QString();
            if (b) box()->accept();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            dlg.activateWindow(); // le champ quitté ne le sait que dans la fenêtre active
            [&] { QVERIFY(QTest::qWaitForWindowActive(&dlg)); }();
            return text;
        };
        QCOMPARE(hex->text(), QStringLiteral("ff8000"));
        const ColorPickerDialog plain(Qt::red, nullptr, {}); // sans titre donné : celui de la boîte
        QVERIFY(!plain.windowTitle().isEmpty());
        QCOMPARE(plain.findChild<QSpinBox*>(QStringLiteral("pickerR"))->property("rangeAlert").toString(), plain.windowTitle());
        for (const auto& [typed, wanted] : {std::pair{"abc", "aabbcc"}, {"12", "000012"}, {"1234", "001234"}, {"336699", "336699"}}) {
            type(hex, typed, Qt::Key_Tab);
            QTest::qWait(20);
            QCOMPARE(dlg.color().name(), QLatin1Char('#') + QLatin1String(wanted));
            QCOMPARE(hex->text(), QLatin1String(wanted));
            QVERIFY(!box());
        }
        type(hex, "1234567", Qt::Key_Return);
        QTRY_VERIFY(box());
        QVERIFY(dlg.isVisible());
        QCOMPARE(dlg.color().name(), QStringLiteral("#ffffff"));
        const QString words = closeBox();
        QVERIFY2(words.startsWith(QStringLiteral("Couleur d'essai|")) && words.contains(QLatin1String("000000")) && words.contains(QLatin1String("ffffff")), qPrintable(words));
        // Un nombre hors plage : le plus proche, l'alerte, et Entrée ne valide pas
        dlg.setColor(QColor(0x33, 0x66, 0x99));
        type(dlg.findChild<QSpinBox*>(QStringLiteral("pickerR")), "300", Qt::Key_Return);
        QTRY_VERIFY(box());
        QVERIFY(dlg.isVisible());
        QCOMPARE(dlg.color().name(), QStringLiteral("#ff6699"));
        QVERIFY(closeBox().contains(QLatin1String("255")));
        type(dlg.findChild<QSpinBox*>(QStringLiteral("pickerLabB")), "-200", Qt::Key_Tab);
        QTRY_VERIFY(box());
        QCOMPARE(dlg.findChild<QSpinBox*>(QStringLiteral("pickerLabB"))->value(), -128);
        closeBox();
        auto* hue = dlg.findChild<QSpinBox*>(QStringLiteral("pickerH"));
        dlg.setColor(QColor(0x33, 0x66, 0x99));
        type(hue, "360", Qt::Key_Tab);
        QTest::qWait(20);
        QVERIFY(!box());
        QCOMPARE(hue->value(), 0);
        // Dans la plage, Entrée valide
        type(hex, "336699", Qt::Key_Return);
        QVERIFY(!dlg.isVisible());
        QCOMPARE(dlg.result(), int(QDialog::Accepted));
    }

    // Le carré : son rond s'efface sous le bouton tenu, Échap laisse le glisser, la couleur Web marque le point cliqué
    // (PhotoCraft #19724, #19726, #19727)
    void pickerFieldDrag462()
    {
        ColorPickerDialog dlg(QColor(0x33, 0x66, 0x99), nullptr, QStringLiteral("Essai"));
        dlg.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dlg));
        dlg.findChild<QAbstractButton*>(QStringLiteral("pickerWeb"))->setChecked(false);
        QWidget* field = nullptr;
        for (QWidget* w : dlg.findChildren<QWidget*>())
            if (w->size() == QSize(256, 256)) field = w;
        QVERIFY(field);
        const auto shown = [&] { return field->grab().toImage().convertToFormat(QImage::Format_RGB32); };
        const auto ring = [&](QPoint at) { // les pixels du rond, à 5 points du centre
            const QImage img = shown();
            const double k = img.devicePixelRatio();
            int marks = 0;
            for (int i = 0; i < 16; ++i) {
                const QPointF p = QPointF(at) + 5 * QPointF(std::cos(i * M_PI / 8), std::sin(i * M_PI / 8));
                const QColor c = img.pixelColor((p * k).toPoint()), wanted = dlg.colorAtField(p.x() / 256, p.y() / 256);
                marks += std::abs(c.red() - wanted.red()) + std::abs(c.green() - wanted.green()) + std::abs(c.blue() - wanted.blue()) > 60;
            }
            return marks;
        };
        const QPoint a(80, 90), b(150, 120);
        QTest::mousePress(field, Qt::LeftButton, {}, a);
        QVERIFY(ring(a) <= 2);
        QTest::keyClick(&dlg, Qt::Key_Escape);
        QVERIFY(dlg.isVisible());
        QTest::mouseMove(field, b);
        QMouseEvent move(QEvent::MouseMove, b, field->mapToGlobal(b), Qt::NoButton, Qt::LeftButton, {});
        QApplication::sendEvent(field, &move);
        QTest::mouseRelease(field, Qt::LeftButton, {}, b);
        QVERIFY(std::abs(dlg.fieldPosition().x() - b.x() / 256.0) < 0.01);
        QVERIFY(ring(b) >= 10);
        // Couleurs Web : la couleur est ramenée, le rond reste au point cliqué
        dlg.findChild<QAbstractButton*>(QStringLiteral("pickerWeb"))->setChecked(true);
        const QPoint c(96, 111);
        QTest::mouseClick(field, Qt::LeftButton, {}, c);
        const QColor web = dlg.color();
        QVERIFY(web.red() % 51 == 0 && web.green() % 51 == 0 && web.blue() % 51 == 0);
        QCOMPARE(dlg.fieldPosition(), QPointF(96 / 256.0, 111 / 256.0));
        dlg.setColor(QColor(0xcc, 0x33, 0x33));
        QVERIFY(dlg.fieldPosition() != QPointF(96 / 256.0, 111 / 256.0));
        QTest::keyClick(&dlg, Qt::Key_Escape);
        QVERIFY(!dlg.isVisible());
        // La liste d'une case d'outils s'ouvre après 0,15 s (PhotoCraft #4788)
        QCOMPARE(qApp->style()->styleHint(QStyle::SH_ToolButton_PopupDelay), 150);
    }

private:
    const int wait_ = Session::wholeWaitMs;
};

static const UiTestsIn<UiTest462Peinture> registered;
#include "test_462_peinture.moc"

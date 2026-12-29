#include "common.h"

#include "adjustdialogs.h"
#include "brushsettingspanel.h"
#include "camerarawdialog.h"
#include "fieldcalc.h"
#include "scaledslider.h"
#include "unitspin.h"

// Champs numériques, curseurs, sauvegardes et raccourcis : suites du lot de décembre
class UiTest440Fichiers : public UiTests {
    Q_OBJECT

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // Le premier nombre d'un calcul peut dépasser la limite du champ : la plage compte à la validation (PhotoCraft #2252)
    void calculationsStartPastTheLimit()
    {
        FieldCalc::install();
        QWidget box;
        QHBoxLayout row(&box);
        QSpinBox whole;
        whole.setRange(0, 1000);
        QDoubleSpinBox real;
        real.setRange(-100, 1000);
        real.setDecimals(2);
        UnitSpin length(2);
        length.setRange(0, 1000);
        length.setUnit(0);
        WholeFilterField filter;
        filter.setRange(1, 100);
        filter.setProperty("rangeAlert", QStringLiteral("Essai"));
        for (QWidget* f : {static_cast<QWidget*>(&whole), static_cast<QWidget*>(&real), static_cast<QWidget*>(&length), static_cast<QWidget*>(&filter)}) row.addWidget(f);
        box.show();
        QVERIFY(QTest::qWaitForWindowActive(&box));
        int alerts = 0;
        const auto typed = [&](auto& field, const char* text, Qt::Key end = Qt::Key_Return) {
            field.setLocale(QLocale(QLocale::English, QLocale::UnitedStates));
            field.setValue(7);
            field.setFocus();
            field.selectAll();
            QTest::keyClicks(&field, QString::fromLatin1(text));
            QTimer watch;
            QObject::connect(&watch, &QTimer::timeout, &box, [&] {
                if (auto* told = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    ++alerts;
                    told->accept();
                }
            });
            watch.start(10);
            QTest::keyClick(&field, end);
            QTest::qWait(40);
            return double(field.value());
        };
        QCOMPARE(typed(whole, "1920/2"), 960.0);
        QCOMPARE(typed(whole, "1920/2", Qt::Key_Tab), 960.0);
        QCOMPARE(typed(whole, "1920"), 1000.0); // seul, il prend la limite
        QCOMPARE(typed(whole, "12.5*2"), 25.0);
        QCOMPARE(typed(whole, "-5"), 5.0); // un champ sans valeur négative refuse le signe
        QCOMPARE(typed(real, "1920/2"), 960.0);
        QCOMPARE(typed(real, "-500/10"), -50.0);
        QCOMPARE(typed(real, "1.239*100"), 123.9);
        QCOMPARE(typed(length, "1920/2"), 960.0);
        QCOMPARE(typed(length, "1920"), 1000.0);
        QCOMPARE(alerts, 0);
        QCOMPARE(typed(filter, "1920/20"), 96.0);
        QCOMPARE(alerts, 0);
        QCOMPARE(typed(filter, "1920"), 100.0); // son alerte reste
        QCOMPARE(alerts, 1);
        QCOMPARE(typed(filter, "1920/2"), 100.0);
        QCOMPARE(alerts, 2);
        // La lettre d'accès d'un bouton lit la valeur du champ sans le quitter
        QPushButton ok(QStringLiteral("&OK"));
        row.addWidget(&ok);
        QTRY_VERIFY(ok.isVisible());
        box.activateWindow(); // les alertes fermées, la fenêtre n'est pas toujours rendue active
        QVERIFY(QTest::qWaitForWindowActive(&box));
        double read = 0;
        QObject::connect(&ok, &QPushButton::clicked, &box, [&] { read = whole.value(); });
        whole.setFocus();
        whole.selectAll();
        QTest::keyClicks(&whole, QStringLiteral("1920/2"));
        QCOMPARE(QApplication::focusWidget(), &whole);
        QTest::keyClick(&whole, Qt::Key_O, Qt::AltModifier);
        QTRY_COMPARE(read, 960.0);
    }

    // Maj + flèche avance de dix ; Ctrl + flèche d'un dixième, sans effet dans un champ entier (PhotoCraft #11825)
    void arrowSteps()
    {
        FieldCalc::install();
        QWidget box;
        QHBoxLayout row(&box);
        QSpinBox whole;
        whole.setRange(0, 1000);
        whole.setValue(32);
        QDoubleSpinBox real;
        real.setRange(-100, 1000);
        real.setDecimals(2);
        real.setValue(1.23);
        row.addWidget(&whole);
        row.addWidget(&real);
        box.show();
        QTest::keyClick(&whole, Qt::Key_Up, Qt::ShiftModifier);
        QCOMPARE(whole.value(), 42);
        QTest::keyClick(&whole, Qt::Key_Down, Qt::ControlModifier);
        QCOMPARE(whole.value(), 42);
        QTest::keyClick(&whole, Qt::Key_Down);
        QCOMPARE(whole.value(), 41);
        QTest::keyClick(&real, Qt::Key_Up, Qt::ControlModifier);
        QCOMPARE(real.value(), 1.3);
        QTest::keyClick(&real, Qt::Key_Down, Qt::ShiftModifier);
        QCOMPARE(real.value(), -8.7);
    }

    // Paramètres de forme : le double-clic d'un curseur remet la valeur d'une forme neuve (PhotoCraft #3099)
    void doubleClickBringsABrushSliderHome()
    {
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(40, 40, true);
        auto* panel = w.findChild<BrushSettingsPanel*>();
        QVERIFY(panel);
        auto* spin = panel->findChild<QSpinBox*>(QStringLiteral("tipRoundness"));
        QVERIFY(spin);
        QCOMPARE(spin->property("homeValue").toInt(), 100);
        QCOMPARE(panel->findChild<QSpinBox*>(QStringLiteral("dualSpacing"))->property("homeValue").toInt(), 25);
        auto* slider = spin->parentWidget()->findChild<ScaledSlider*>();
        QVERIFY(slider);
        spin->setValue(40);
        QCOMPARE(slider->value(), 40);
        QTest::mouseDClick(slider, Qt::LeftButton, {}, QPoint(2, slider->height() / 2));
        QTest::mouseRelease(slider, Qt::LeftButton, {}, QPoint(2, slider->height() / 2));
        QCOMPARE(spin->value(), 100);
    }

    // Un fichier de courbes refusé pour sa taille dit cette taille et la limite (PhotoCraft #19829)
    void curveFilesNameTheirLimit()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("Gros.pcrv"));
        QFile big(path);
        QVERIFY(big.open(QIODevice::WriteOnly) && big.resize((1 << 20) + 5));
        big.close();
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(20, 20, false);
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
            answers.start(20);
            dialog->findChild<QAction*>(QStringLiteral("curvePresetLoad"))->trigger();
            answers.stop();
            QCOMPARE(dialog->findChild<QComboBox*>(QStringLiteral("curvePreset"))->currentIndex(), 0);
        });
        w.command(QStringLiteral("image.adjustments.curves"))->trigger();
        QVERIFY2(told.contains(QLocale().toString((1 << 20) + 5)) && told.contains(QLocale().toString(1 << 20)), qPrintable(told));
        QString why;
        QVERIFY(!loadCameraRawXmp(QByteArray(4 * 1024 * 1024 + 1, ' '), {}, nullptr, &why));
        QVERIFY2(why.contains(QStringLiteral("4 Mio")), qPrintable(why));
    }
};

static const UiTestsIn<UiTest440Fichiers> registered;
#include "test_440_fichiers.moc"

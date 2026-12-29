#include "common.h"

#include "mainwindow_p.h"

#include "adjustdialogs.h"
#include "angledial.h"
#include "core/colormanage.h"
#include "core/colormode.h"
#include "core/exif.h"
#include "paintcursors.h"

// Règles reprises de PhotoCraft : alertes des Yeux rouges, cadran des angles de filtre, balise EXIF sRVB, Annuler dans une boîte
class UiTest441Peinture : public UiTests {
    Q_OBJECT

    static CanvasWidget* open(MainWindow& w, int width = 200, int height = 150)
    {
        w.resize(1500, 1000);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true);
        c->zoomTo(1., QRectF(c->rect()).center());
        return c;
    }

    // Lance la commande et fait agir body sur sa boîte, une fois les valeurs d'ouverture posées ; faux si elle n'est pas venue
    static bool withDialog(MainWindow& w, const char* id, const std::function<void(AdjustDialog*)>& body)
    {
        bool seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<AdjustDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            QTest::qWait(30);
            body(dlg);
            seen = true;
            if (dlg->isVisible()) dlg->reject();
        });
        w.command(QLatin1String(id))->trigger();
        return seen;
    }

    static QDoubleSpinBox* number(QDialog* dlg, const char* label)
    {
        for (auto* f : dlg->findChildren<QDoubleSpinBox*>())
            if (f->accessibleName() == QString::fromUtf8(label)) return f;
        return nullptr;
    }

private slots:
    // Yeux rouges sur un masque, un calque de réglage ou plusieurs calques : une alerte, et rien ne change (PhotoCraft #12574, #15964)
    void redEyeRefusedTargets441()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({90, 65, 20, 20}, {240, 20, 20, 255});
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::RedEye);
        const auto told = [&] {
            const int states = s->history().count();
            const QPoint at = c->fromDoc({100, 75}).toPoint();
            QTest::mouseClick(c, Qt::LeftButton, {}, at);
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            const QString text = box ? box->text() : QString();
            const QPointer<QMessageBox> gone(box);
            if (box) box->accept();
            return QTest::qWaitFor([&] { return !gone; }) && s->history().count() == states ? text : QStringLiteral("l'historique a changé");
        };
        const int hue = s->doc().addLayer("teinte");
        s->doc().layer(hue).adjustment = std::make_shared<const img::Adjustment>(img::Adjustment{.kind = img::Adjustment::Kind::HueSaturation, .hue = 20});
        s->doc().setActive(hue);
        s->commit(QStringLiteral("Teinte/Saturation"));
        QCOMPARE(told(), QStringLiteral("Impossible d'utiliser l'outil Yeux rouges : la cible n'est pas un calque de pixels."));
        s->doc().removeLayer(hue);
        s->doc().addLayer("dessus");
        s->doc().setLayerSelected(0, true);
        s->commit(QStringLiteral("Calque"));
        QCOMPARE(told(), QStringLiteral("Impossible d'utiliser l'outil Yeux rouges : plusieurs calques sont sélectionnés."));
        s->doc().setActive(0);
        s->doc().layer(0).mask.emplace(255);
        s->commit(QStringLiteral("Masque"));
        s->setEditingMask(true);
        QCOMPARE(told(), QStringLiteral("Impossible d'utiliser l'outil Yeux rouges : la cible n'est pas un calque de pixels."));
        s->setUnsaved(false);
    }

    // L'angle de quatre filtres se règle au cadran, comme dans Photoshop, et les flèches gardent le tour du champ (PhotoCraft #3152, #3407)
    void filterAngleDials441()
    {
        QSettings().remove(QStringLiteral("filter"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("filter")); });
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        for (const char* id : {"filter.blur.motionBlur", "filter.stylize.emboss", "filter.stylize.oilPaint", "filter.render.relight"}) {
            const bool seen = withDialog(w, id, [&](AdjustDialog* dlg) {
                auto* dial = dlg->findChild<AngleDial*>(QStringLiteral("filterAngleDial"));
                QDoubleSpinBox* angle = number(dlg, "Angle :");
                QVERIFY2(dial && dial->isVisible() && angle, id);
                for (auto* slider : dlg->findChildren<QSlider*>())
                    if (slider->accessibleName() == angle->accessibleName()) QVERIFY2(!slider->isVisible(), id);
                // Le haut du cadran : 90 degrés
                QTest::mouseClick(dial, Qt::LeftButton, {}, {dial->width() / 2, 3});
                QVERIFY2(qAbs(angle->value() - 90) <= 3, qPrintable(QString::number(angle->value())));
                const double wide = angle->maximum() > 180 ? 270 : -90;
                angle->setValue(wide);
                QTest::keyClick(dial, Qt::Key_Right);
                QCOMPARE(angle->value(), wide + 1);
                QTest::keyClick(dial, Qt::Key_Down, Qt::ShiftModifier);
                QCOMPARE(angle->value(), wide - 9);
                angle->setValue(angle->maximum());
                QTest::keyClick(dial, Qt::Key_Right);
                QVERIFY(angle->value() < angle->maximum()); // au bout, le même angle un tour plus bas
            });
            QVERIFY2(seen, id);
        }
        // Peinture à l'huile sans éclairage : le cadran s'éteint avec le champ
        QVERIFY(withDialog(w, "filter.stylize.oilPaint", [&](AdjustDialog* dlg) {
            auto* dial = dlg->findChild<AngleDial*>(QStringLiteral("filterAngleDial"));
            QCheckBox* lighting = nullptr;
            for (auto* box : dlg->findChildren<QCheckBox*>())
                if (box->text() == QStringLiteral("Éclairage")) lighting = box;
            QVERIFY(lighting);
            lighting->setChecked(false);
            QVERIFY(!dial->isEnabled());
            lighting->setChecked(true);
            QVERIFY(dial->isEnabled());
        }));
        c->session()->setUnsaved(false);
    }

    // Ctrl+Z et Maj+Ctrl+Z remontent les réglages de la boîte ouverte, pas l'historique du document (PhotoCraft #4697)
    void undoInsideDialogs441()
    {
        QSettings().remove(QStringLiteral("filter"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("filter")); });
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({20, 20, 60, 60}, {240, 20, 20, 255});
        s->commit(QStringLiteral("Pinceau"));
        const int state = s->history().index();
        const auto settled = [] { QTest::qWait(20); };
        QVERIFY(withDialog(w, "filter.blur.motionBlur", [&](AdjustDialog* dlg) {
            QDoubleSpinBox *angle = number(dlg, "Angle :"), *distance = number(dlg, "Distance :");
            const double was = angle->value(), far = distance->value();
            dlg->previewBox()->setChecked(false); // pas un réglage
            settled();
            angle->setValue(30);
            settled();
            distance->setValue(50);
            settled();
            distance->setFocus();
            QTest::keyClick(distance, Qt::Key_Z, Qt::ControlModifier);
            QCOMPARE(distance->value(), far);
            QCOMPARE(angle->value(), 30.);
            settled();
            QTest::keyClick(distance, Qt::Key_Z, Qt::ControlModifier);
            QCOMPARE(angle->value(), was);
            QTest::keyClick(distance, Qt::Key_Z, Qt::ControlModifier); // plus rien à défaire
            QCOMPARE(angle->value(), was);
            QTest::keyClick(distance, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
            QCOMPARE(angle->value(), 30.);
            QCOMPARE(distance->value(), far);
            distance->setValue(70); // un nouveau réglage oublie ce qui était défait
            settled();
            QTest::keyClick(distance, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
            QCOMPARE(distance->value(), 70.);
            QVERIFY(!dlg->previewBox()->isChecked());
            QVERIFY(!dlg->property("recordedValues").toBool());
        }));
        QVERIFY(withDialog(w, "image.adjustments.brightnessContrast", [&](AdjustDialog* dlg) {
            auto* field = dlg->findChild<QDoubleSpinBox*>();
            const double was = field->value();
            field->setValue(was + 20);
            settled();
            QTest::keyClick(field, Qt::Key_Z, Qt::ControlModifier);
            QCOMPARE(field->value(), was);
        }));
        QCOMPARE(s->history().index(), state);
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest441Peinture> registered;
#include "test_441_peinture.moc"

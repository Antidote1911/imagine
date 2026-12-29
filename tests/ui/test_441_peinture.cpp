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
};

static const UiTestsIn<UiTest441Peinture> registered;
#include "test_441_peinture.moc"

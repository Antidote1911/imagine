#include "common.h"


class UiTest432ObjetsA : public UiTests {
    Q_OBJECT
    static CanvasWidget* open(MainWindow& w, int width = 400, int height = 300)
    {
        w.resize(1800, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true);
        if (!QTest::qWaitFor([&] { return c->width() > 100; })) return nullptr;
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        c->setFocus();
        return c;
    }
    static void mouse(CanvasWidget* c, QEvent::Type type, QPointF doc, Qt::KeyboardModifiers mods = {})
    {
        const QPointF p = c->fromDoc(doc);
        const bool move = type == QEvent::MouseMove;
        QMouseEvent e(type, p, c->mapToGlobal(p), move ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
        QApplication::sendEvent(c, &e);
    }
    static void click(CanvasWidget* c, QPointF at)
    {
        mouse(c, QEvent::MouseMove, at);
        mouse(c, QEvent::MouseButtonPress, at);
        mouse(c, QEvent::MouseButtonRelease, at);
        QTest::qWait(QApplication::doubleClickInterval() / 40);
    }
    static img::TextContent content(const std::string& text, double x = 40, double y = 100, float size = 40)
    {
        img::TextContent t;
        t.text = text;
        t.size = size;
        t.m = {1, 0, 0, 1, x, y};
        return t;
    }
    static int addText(Session* s, const img::TextContent& t)
    {
        const int i = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        return i;
    }
    static QString label(const Session* s) { return QString::fromStdString(s->history().label(s->history().index())); }

private slots:
    // Texte déformé, OK sur un champ vidé : l'alerte de valeur non valide, la valeur d'avant, et la boîte reste ouverte
    // (PhotoCraft #32429)
    void warpTextEmptyField432()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        img::TextContent t = content("Vague");
        t.warpStyle = uint8_t(img::WarpStyle::Flag);
        t.warpBend = -30, t.warpHDistort = 20, t.warpVDistort = -10;
        const int i = addText(s, t);
        const int states = s->history().count();
        int alerts = 0;
        bool stayed = true, restored = true, closed = false;
        QTimer::singleShot(0, this, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg || dlg->objectName() != QLatin1String("warpTextDialog")) return;
            auto* ok = dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            const auto alerted = [&] {
                QMessageBox* box = nullptr;
                if (!QTest::qWaitFor([&] { return (box = dlg->findChild<QMessageBox*>(QStringLiteral("rangeAlert"))) && box->isVisible(); }, 2000)) return false;
                const bool said = box->text().startsWith(QStringLiteral("Saisie numérique incorrecte")) && box->text().contains(QStringLiteral("100")) && box->text().contains(QStringLiteral("rétablie"));
                const QPointer<QMessageBox> gone(box);
                box->accept();
                return QTest::qWaitFor([&] { return !gone; }, 2000) && said;
            };
            for (const auto& [name, was] : {std::pair{"warpTextBend", -30}, {"warpTextHDistort", 20}, {"warpTextVDistort", -10}})
                for (const bool enter : {false, true}) {
                    auto* field = dlg->findChild<QSpinBox*>(QLatin1String(name));
                    field->setFocus();
                    field->selectAll();
                    QTest::keyClick(field, Qt::Key_Backspace);
                    if (enter) QTest::keyClick(field, Qt::Key_Return);
                    else QTest::mouseClick(ok, Qt::LeftButton);
                    alerts += alerted();
                    stayed = stayed && dlg->isVisible();
                    restored = restored && field->value() == was && field->text().startsWith(field->locale().toString(was));
                }
            QTest::mouseClick(ok, Qt::LeftButton); // tous remplis
            closed = !dlg->isVisible();
            if (!closed) dlg->reject();
        });
        w.command(QStringLiteral("type.warpText"))->trigger();
        QCOMPARE(alerts, 6);
        QVERIFY(stayed && restored && closed);
        QCOMPARE(s->history().count(), states); // rien n'a changé
        QCOMPARE(s->doc().layer(i).text->warpBend, -30.f);
        s->setUnsaved(false);
    }

    // Ctrl + Entrée juste après un trait de Plume libre : une sélection, dans un état nommé comme celui de la boîte, et le tracé de
    // travail reste (PhotoCraft #22326)
    void controlEnterAfterStroke432()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        for (const auto& mods : {Qt::KeyboardModifiers(Qt::ControlModifier), Qt::ControlModifier | Qt::ShiftModifier}) {
            w.setTool(Tool::FreeformPen);
            mouse(c, QEvent::MouseMove, {60, 60});
            mouse(c, QEvent::MouseButtonPress, {60, 60});
            for (const QPointF p : {QPointF(120, 50), QPointF(200, 80), QPointF(190, 180), QPointF(80, 170)}) mouse(c, QEvent::MouseMove, p);
            mouse(c, QEvent::MouseButtonRelease, {80, 170});
            const int states = s->history().count();
            QTest::keyClick(c, Qt::Key_Return, mods);
            QVERIFY(s->doc().hasSelection());
            QCOMPARE(s->history().count(), states + 1);
            QCOMPARE(label(s), QStringLiteral("Modification de la sélection"));
            QCOMPARE(s->paths().size(), size_t(1));
            QVERIFY(s->activePath() < 0);
        }
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest432ObjetsA> registered;
#include "test_432_objetsa.moc"

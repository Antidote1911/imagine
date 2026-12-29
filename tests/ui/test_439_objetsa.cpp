#include "common.h"

#include "glyphspanel.h"
#include "psdfiles.h"
#include "spellingdialog.h"
#include "textstylespanel.h"

// Masque de texte hors de l'image, étapes d'action et restes de texte comparés à PhotoCraft
class UiTest439ObjetsA : public UiTests {
    Q_OBJECT
    static CanvasWidget* open(MainWindow& w, int width = 600, int height = 400)
    {
        w.resize(1800, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true, Qt::white, 72);
        if (!QTest::qWaitFor([&] { return c->width() > 100; })) return nullptr;
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        c->setFocus();
        return c;
    }
    static img::TextContent content(const std::string& text, float size, double x, double y)
    {
        img::TextContent t;
        t.text = text;
        t.size = size;
        t.m = {1, 0, 0, 1, x, y};
        return t;
    }

private slots:
    // Masque de texte : les lettres hors de l'image restent au contour, que montre un déplacement (PhotoCraft #12074)
    void typeMaskOutside439()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        using Op = img::Mask::Op;
        const QString label = QStringLiteral("Outil Masque de texte");
        const auto moved = [&](int dx, int dy) {
            s->moveOutlineTo(img::Mask(s->doc().selection()), dx, dy);
            s->endMoveOutline();
            return img::Mask(s->doc().selection());
        };
        const auto alone = [&](const img::TextContent& t) { return textMask(t, 600, 400); };
        // Vers la gauche, puis tapé là où il arrive : pixel pour pixel
        s->combineText(content("MASQUE", 60, -100, 300), Op::Replace, label);
        const img::Mask shown = s->doc().selection();
        QVERIFY(shown == alone(content("MASQUE", 60, -100, 300)));
        QVERIFY(shown.bounds().x == 0);
        QVERIFY(moved(150, 0) == alone(content("MASQUE", 60, 50, 300)));
        s->undo();
        QVERIFY(s->doc().selection() == shown);
        QVERIFY(moved(150, -20) == alone(content("MASQUE", 60, 50, 280)));
        // Texte vertical, coupé en bas
        img::TextContent down = content("MAS", 60, 300, 250), up = content("MAS", 60, 300, 50);
        down.vertical = up.vertical = true;
        s->combineText(down, Op::Replace, label);
        QVERIFY(s->doc().selection().bounds().y + s->doc().selection().bounds().h > 350);
        QVERIFY(moved(0, -200) == alone(up));
        // Ajouté ou retiré, le contour d'avant garde sa partie du dehors ; remplacé, non
        for (const Op op : {Op::Add, Op::Subtract, Op::Replace}) {
            s->combineText(content("MASQUE", 60, -100, 300), Op::Replace, label);
            s->combineText(content("I", 60, 500, 100), op, label);
            img::Mask want = op == Op::Replace ? img::Mask(600, 400) : alone(content("MASQUE", 60, 10, 300));
            if (op != Op::Subtract) want.combine(alone(content("I", 60, 610, 100)), Op::Add);
            QVERIFY2(moved(110, 0) == want, QByteArray::number(int(op)));
        }
        // Tout entier dans l'image : rien ne change
        s->combineText(content("MASQUE", 60, 50, 300), Op::Replace, label);
        QVERIFY(s->doc().selection() == alone(content("MASQUE", 60, 50, 300)));
        // Avec l'outil lui-même
        s->deselect();
        w.setTool(Tool::HorizontalTypeMask);
        const QPointF at = c->fromDoc({560, 200});
        for (const auto type : {QEvent::MouseMove, QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent e(type, at, c->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, {});
            QApplication::sendEvent(c, &e);
        }
        QVERIFY(c->editingTextMask());
        QTest::keyClicks(c, QStringLiteral("MMMMMMMM"));
        c->commitText();
        QVERIFY(s->doc().hasSelection());
        const img::Rect cut = s->doc().selection().bounds();
        moved(-300, 0);
        QVERIFY(s->doc().selection().bounds().w > cut.w);
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest439ObjetsA> registered;
#include "test_439_objetsa.moc"

#include "common.h"

#include "core/colormanage.h"
#include "core/psd/psd.h"
#include "historypanel.h"
#include "i18n.h"
#include "imageio.h"
#include "saveformats.h"
#include "spellingdialog.h"
// Restes des numéros de texte et cases ouvertes de l'affichage comparés à PhotoCraft
class UiTest443ObjetsA : public UiTests {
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

private slots:
    // Tamponner les calques visibles pose le résultat au-dessus du groupe ouvert actif ; un groupe verrouillé ne prend pas
    // non plus ce qui se retouche aussitôt (PhotoCraft #4329)
    void stampAboveGroup443()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const auto group = [&](uint8_t locks) {
            while (s->history().index() > 0) s->undo();
            s->addLayer();
            s->groupSelected(QStringLiteral("Groupe"));
            const int g = s->doc().active();
            s->doc().layer(g).expanded = true;
            s->doc().layer(g).locks = locks;
            s->doc().refreshGroupLocks();
            return s->doc().layer(g).uid;
        };
        const auto above = [&](uint64_t uid) { // le calque actif est juste au-dessus du groupe, pas dedans
            const int at = s->doc().active();
            return at > 0 && s->doc().layer(at - 1).uid == uid && s->doc().depth(at) == 0;
        };
        const uint64_t plain = group(0);
        img::Document stamped = s->doc();
        QVERIFY(stamped.stampVisible("Tampon"));
        QCOMPARE(stamped.layer(stamped.active()).name, std::string("Tampon"));
        QCOMPARE(stamped.depth(stamped.active()), 0);
        QCOMPARE(stamped.layer(stamped.active() - 1).uid, plain);
        // Coller : dans un groupe ouvert libre, au-dessus de lui s'il est verrouillé
        QImage image(20, 20, QImage::Format_RGBA8888_Premultiplied);
        image.fill(Qt::red);
        s->pasteImage(image, Session::PastePlacement{});
        QCOMPARE(s->doc().depth(s->doc().active()), 1);
        for (const uint8_t lock : {img::LockAll, img::LockPixels, img::LockTransparency, img::LockPosition}) {
            const uint64_t locked = group(lock);
            s->pasteImage(image, Session::PastePlacement{});
            QVERIFY(above(locked));
        }
        // Nouveau calque y entre toujours : il est verrouillé par lui
        const uint64_t locked = group(img::LockAll);
        s->addLayer();
        QVERIFY(!above(locked));
        QCOMPARE(s->doc().depth(s->doc().active()), 1);
        QVERIFY(s->doc().activeLayer()->groupLocks & img::LockAll);
    }
};

static const UiTestsIn<UiTest443ObjetsA> registered;

#include "test_443_objetsa.moc"

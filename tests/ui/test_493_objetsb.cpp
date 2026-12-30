#include "common.h"

#include "mainwindow_p.h"

// Contracter hors de l'image et aide de l'échelle basée sur le contenu, lot 493
class UiTest493ObjetsB : public UiTests {
    Q_OBJECT

private slots:
    void init() { QSettings().clear(); }

    // Aux limites de la zone de travail, Contracter part du vrai contour, même hors de l'image : là où il la traverse, il n'y a pas
    // de bord. Case décochée, rien ne change ; ce qui dépasse encore suit la sélection (PhotoCraft #26970)
    void contractFollowsOutlineBeyondCanvas()
    {
        const auto polygon = [](QRect r) { return img::Mask::rect(r.width(), r.height(), {0, 0, r.width(), r.height()}); };
        const QRect image(0, 0, 400, 300);
        for (const QRect bounds : {QRect(300, -30, 80, 70), QRect(300, 260, 80, 70), QRect(-30, 100, 70, 80), QRect(360, 100, 70, 80)}) {
            for (const bool checked : {false, true}) {
                Session s(img::Document(400, 300), QStringLiteral("Nouveau"));
                const QRect in = bounds.intersected(image);
                s.combineSelection(img::Mask::rect(400, 300, {in.x(), in.y(), in.width(), in.height()}), img::Mask::Op::Replace, QStringLiteral("Lasso polygonal"), polygon(bounds), bounds.topLeft());
                s.modifySelection(Session::Modify::Contract, 10, checked);
                const auto got = [&] {
                    const img::Rect b = s.doc().selection().bounds();
                    return QRect(b.x, b.y, b.w, b.h);
                };
                const QRect left = bounds.adjusted(10, 10, -10, -10);
                QCOMPARE(got(), left.intersected(image));
                if (!checked) continue;
                // Une seconde fois : le contour retenu a suivi
                s.modifySelection(Session::Modify::Contract, 5, true);
                QCOMPARE(got(), left.adjusted(5, 5, -5, -5).intersected(image));
                // Ramenée dans l'image, elle montre ce qui dépassait
                const QPoint by = QPoint(150, 120) - left.topLeft();
                s.moveOutlineTo(s.doc().selection(), by.x(), by.y(), false);
                QCOMPARE(got(), left.adjusted(5, 5, -5, -5).translated(by));
            }
        }
        // Un contour plus grand que l'image ne passe pas à « Tout sélectionner », égal dans l'image
        Session s(img::Document(400, 300), QStringLiteral("Nouveau"));
        s.combineSelection(img::Mask::all(400, 300), img::Mask::Op::Replace, QStringLiteral("Lasso polygonal"), polygon({-50, -50, 500, 400}), {-50, -50});
        s.modifySelection(Session::Modify::Contract, 10, true);
        QCOMPARE(s.doc().selection().bounds(), (img::Rect{0, 0, 400, 300}));
        s.selectAll();
        s.modifySelection(Session::Modify::Contract, 10, true);
        QCOMPARE(s.doc().selection().bounds(), (img::Rect{10, 10, 380, 280}));
    }
};

static const UiTestsIn<UiTest493ObjetsB> registered;
#include "test_493_objetsb.moc"

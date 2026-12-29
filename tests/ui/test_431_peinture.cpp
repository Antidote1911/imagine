#include "common.h"

#include "mainwindow_p.h"

#include "core/smartobject.h"

// Corrections automatiques gardées sur un objet dynamique ; colonnes d'icônes sans limite et panneau rouvert à sa place flottante
class UiTest431Peinture : public UiTests {
    Q_OBJECT

    static img::Document twoGrays()
    {
        img::Document doc(40, 20);
        img::Layer l;
        l.pixels.fillRect({0, 0, 20, 20}, {120, 100, 80, 255});
        l.pixels.fillRect({20, 0, 20, 20}, {160, 130, 100, 255});
        doc.restore({l}, 0);
        return doc;
    }

private slots:
    // Ton, Contraste et Couleur automatiques changent l'aspect d'un objet dynamique, pas son contenu, et un nouveau rendu garde
    // la correction (PhotoCraft #30443)
    void autoAdjustStaysOnSmartObject()
    {
        using A = img::AutoLevels;
        for (const A kind : {A::Tone, A::Contrast, A::Color}) {
            Session plain(twoGrays(), QStringLiteral("Ouvrir")), s(twoGrays(), QStringLiteral("Ouvrir"));
            QVERIFY(plain.autoAdjust(kind));
            QVERIFY(img::convertToSmartObject(s.doc()));
            const auto contents = s.doc().layer(0).smart->contents;
            const auto at = [](Session& of, int x) { return of.doc().layer(0).pixelAt(x, 10); };
            const auto first = at(s, 5);
            const int steps = s.history().index();
            QVERIFY(s.canAutoAdjust(kind));
            QVERIFY(s.autoAdjust(kind));
            QCOMPARE(s.history().index(), steps + 1);
            QCOMPARE(s.doc().layer(0).smart->contents, contents);
            QCOMPARE(int(s.doc().layer(0).smart->filters.size()), 1);
            for (const int x : {5, 30}) QVERIFY(at(s, x) == at(plain, x));
            QVERIFY(at(s, 5) != first);
            img::renderSmartObject(s.doc().layer(0));
            for (const int x : {5, 30}) QVERIFY(at(s, x) == at(plain, x));
            s.undo();
            QVERIFY(at(s, 5) == first);
        }
        // Avec une sélection, seule sa zone change, et le masque filtrant la garde
        Session part(twoGrays(), QStringLiteral("Ouvrir"));
        QVERIFY(img::convertToSmartObject(part.doc()));
        part.doc().setSelection(img::Mask::rect(40, 20, {0, 0, 30, 20}));
        QVERIFY(part.autoAdjust(A::Tone));
        QVERIFY(part.doc().layer(0).pixelAt(25, 10) == (img::Rgba8{255, 255, 255, 255}));
        QVERIFY(part.doc().layer(0).pixelAt(35, 10) == (img::Rgba8{160, 130, 100, 255}));
        // Un autre filtre dynamique, un verrou ou un calque masqué la refusent
        for (int why = 0; why < 3; ++why) {
            Session no(twoGrays(), QStringLiteral("Ouvrir"));
            QVERIFY(img::convertToSmartObject(no.doc()));
            QVERIFY(no.canAutoAdjust(A::Tone));
            if (why == 0)
                img::editSmartFilters(no.doc().layer(0), no.doc().bounds(), [](img::SmartObject& sm) {
                    sm.filters.push_back({.command = "image.adjustments.invert", .name = "Négatif"});
                });
            else if (why == 1) no.setLayerLocks(0, img::LockPixels);
            else no.setLayerVisible(0, false);
            QVERIFY(!no.canAutoAdjust(A::Tone));
            QVERIFY(!no.autoAdjust(A::Tone));
        }
    }
};

static const UiTestsIn<UiTest431Peinture> registered;
#include "test_431_peinture.moc"

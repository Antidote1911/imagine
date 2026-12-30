#include "common.h"

#include "textrender.h"

#include "../../src/core/channels.h"
#include "../../src/core/colormode.h"
#include "../../src/core/effects.h"
#include "../../src/core/fileformat.h"
#include "../../src/core/layermask.h"
#include "../../src/core/psd/psd.h"
#include "../../src/core/psd/psddata.h"
#include "../../src/core/smartobject.h"
#include "../../src/core/tifflayers.h"
#include "../../src/core/transform.h"
#include "../../src/core/warp.h"

// Méthode de dessin des objets dynamiques, leurs masques, lot 437
class UiTest437Calques : public UiTests {
    Q_OBJECT

    using R = img::Resample;

    // 400 × 300, un objet dynamique de 200 × 150 en (100, 75) : gris 128, une ligne noire tous les 10 pixels (mesures de PhotoCraft)
    static img::Document lined()
    {
        img::Document d(400, 300);
        d.addLayer("Lignes");
        auto& px = d.layer(0).pixels;
        px.fillRect({100, 75, 200, 150}, {128, 128, 128, 255});
        for (int x = 100; x < 300; x += 10) px.fillRect({x, 75, 1, 150}, {0, 0, 0, 255});
        for (int y = 75; y < 225; y += 10) px.fillRect({100, y, 200, 1}, {0, 0, 0, 255});
        img::convertToSmartObject(d);
        return d;
    }

    static img::Homography about(double sx, double sy) { return img::homographyOf(img::Affine{sx, 0, 0, sy, 200 - 200 * sx, 150 - 150 * sy}); }

    static img::Layer drawn(const img::Document& d, const img::Homography& h, R method)
    {
        img::Layer l = d.layer(0);
        img::transformSmartLayer(l, h, method);
        return l;
    }

    // Les valeurs de rouge sur du blanc
    static std::vector<int> row(const img::Layer& l, int x, int y, int n, bool down = false)
    {
        std::vector<int> v;
        for (int i = 0; i < n; ++i) {
            const img::Rgba8 p = l.pixelAt(down ? x : x + i, down ? y + i : y);
            v.push_back(p.r + 255 - p.a); // valeurs prémultipliées
        }
        return v;
    }

    static int farthest(const std::vector<int>& a, const std::vector<int>& b)
    {
        int d = 0;
        for (size_t i = 0; i < a.size(); ++i) d = std::max(d, std::abs(a[i] - b[i]));
        return d;
    }

    // Un masque de fusion, un masque filtrant et un masque vectoriel, tous au bord de l'objet
    static void maskAll(img::Layer& l, const img::Rect& r)
    {
        img::LayerMask m(0);
        m.pixels.fillRect(r, {255, 255, 255, 255});
        l.mask = m;
        auto sm = std::make_shared<img::SmartObject>(*l.smart);
        sm->filterMask = m;
        l.smart = sm;
        img::VectorMask v;
        const double x0 = r.x, y0 = r.y, x1 = r.right(), y1 = r.bottom();
        img::Subpath box{.closed = true};
        for (const auto& [x, y] : {std::pair{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}) box.knots.push_back(img::Knot::corner(x, y));
        v.path.subpaths = {box};
        l.vmask = v;
    }

    static int maskAt(const img::LayerMask& m, int x, int y)
    {
        uint8_t v = 0;
        img::readMaskRow(m, x, y, 1, &v);
        return v;
    }

    static bool masksOnTheObject(const img::Layer& l)
    {
        const img::Rect b = img::contentBounds(l);
        const int x = b.x + b.w / 2, y = b.y + b.h / 2;
        const img::LayerMask filter = img::placedFilterMask(l);
        for (const img::LayerMask* m : {static_cast<const img::LayerMask*>(&*l.mask), &filter}) {
            if (maskAt(*m, b.x, y) < 153 || maskAt(*m, b.x - 1, y) > 102 || maskAt(*m, b.right() - 1, y) < 153 || maskAt(*m, b.right(), y) > 102) return false;
            if (maskAt(*m, x, b.y) < 153 || maskAt(*m, x, b.y - 1) > 102 || maskAt(*m, x, b.bottom() - 1) < 153 || maskAt(*m, x, b.bottom()) > 102) return false;
        }
        const auto v = *l.vmask->path.controlBounds();
        return std::abs(v[0] - b.x) <= 0.5 && std::abs(v[1] - b.y) <= 0.5 && std::abs(v[2] - b.right()) <= 0.5 && std::abs(v[3] - b.bottom()) <= 0.5;
    }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // Les variantes du bicubique dessinent l'objet comme l'application de référence (PhotoCraft #28339)
    void smartObjectsKeepTheBicubicVariants()
    {
        const img::Document d = lined();
        struct Case {
            int scale, y;
            R method;
            std::vector<int> want;
        };
        for (const Case& c : {Case{173, 200, R::Bicubic, {128, 128, 128, 128, 128, 128, 142, 109, 17, 23, 115, 141}},
                              Case{173, 200, R::BicubicSmoother, {128, 128, 128, 128, 128, 131, 138, 99, 29, 33, 104, 138}},
                              Case{173, 200, R::BicubicSharper, {128, 128, 128, 128, 128, 129, 146, 101, 19, 23, 107, 146}},
                              Case{57, 150, R::BicubicSmoother, {255, 255, 255, 76, 137, 128, 128, 136, 83, 86, 136, 128}},
                              Case{57, 150, R::BicubicSharper, {255, 255, 255, 68, 149, 128, 128, 144, 75, 77, 144, 128}}}) {
            const img::Layer l = drawn(d, about(c.scale / 100.0, c.scale / 100.0), c.method);
            const std::vector<int> got = row(l, 140, c.y, 12);
            QVERIFY2(farthest(got, c.want) <= 3, qPrintable(QStringLiteral("%1 % %2").arg(c.scale).arg(int(c.method))));
        }
        // Automatique : chaque axe a sa méthode
        const img::Layer both = drawn(d, about(1.73, 0.57), R::BicubicAutomatic);
        QVERIFY(farthest(row(both, 140, 150, 12), {128, 128, 128, 128, 128, 131, 138, 99, 29, 33, 104, 138}) <= 3);
        QVERIFY(farthest(row(both, 145, 140, 12, true), {143, 63, 106, 138, 131, 134, 117, 59, 134, 131, 131, 144}) <= 3);
        // Le placement entier décide, pas le dernier pas
        img::Layer twice = drawn(d, img::homographyOf(img::Affine{3, 0, 0, 3, -400, -300}), R::BicubicAutomatic);
        img::transformSmartLayer(twice, img::homographyOf(img::Affine{0.5, 0, 0, 0.5, 100, 75}), R::BicubicAutomatic);
        const img::Homography whole = img::homographyOf(img::Affine{1.5, 0, 0, 1.5, -100, -75});
        QCOMPARE(row(twice, 60, 120, 60), row(drawn(d, whole, R::BicubicSmoother), 60, 120, 60));
        QVERIFY(row(twice, 60, 120, 60) != row(drawn(d, whole, R::BicubicSharper), 60, 120, 60));
        // En niveaux de gris, les variantes valent le Bicubique
        img::DocumentColor gray;
        gray.format.mode = img::ColorMode::Grayscale;
        QCOMPARE(img::placementMethod(R::BicubicSharper, &gray), R::Bicubic);
    }

    // Les masques liés et le masque filtrant vont sur les pixels entiers où l'objet se dessine, et les quittent avec lui
    void smartObjectMasksFollowItsPixels()
    {
        img::Layer l = lined().layer(0);
        maskAll(l, {100, 75, 200, 150});
        img::transformSmartLayer(l, img::homographyOf(img::Affine{0.555, 0, 0, 0.555, 20.3, 20.3}), R::BicubicSmoother);
        QVERIFY(masksOnTheObject(l));
        // Redessiné sur place avec une autre méthode, son placement est exact, et le masque vectoriel aussi
        img::Layer exact = l;
        QVERIFY(img::setSmartInterpolation(exact, R::Bicubic));
        const auto v = *exact.vmask->path.controlBounds();
        QVERIFY(std::abs(v[0] - (0.555 * 100 + 20.3)) < 1e-6 && std::abs(v[2] - (0.555 * 300 + 20.3)) < 1e-6);
        // En perspective
        img::Layer bent = lined().layer(0);
        maskAll(bent, {100, 75, 200, 150});
        img::transformSmartLayer(bent, img::Homography{{1, 0, 0, 0, 1, 0, 0.0005, 0, 1}}, R::BicubicSmoother);
        const img::LayerMask filter = img::placedFilterMask(bent);
        const img::Rect b = img::contentBounds(bent);
        for (int x = b.x + 2; x < b.right() - 2; x += 9) QVERIFY(std::abs(maskAt(filter, x, b.y + b.h / 2) - maskAt(*bent.mask, x, b.y + b.h / 2)) <= 1);
        // Un contenu d'une autre taille garde le cadre, et les masques dessus
        img::Document d = lined();
        d.layer(0) = l;
        img::Document half = *l.smart->contents;
        img::resizeDocument(half, half.width() / 2, half.height() / 2, R::Bicubic);
        QCOMPARE(img::replaceSmartContents(d, l.smart->contentsId, std::make_shared<const img::Document>(half), false, R::BicubicSmoother), 1);
        QVERIFY(masksOnTheObject(d.layer(0)));
    }

    // Transformation manuelle et rotation de 180° emportent le masque filtrant ; la vue garde ses filtres au même endroit
    void freeTransformMovesTheFilterMask()
    {
        MainWindow w;
        w.show();
        CanvasWidget* canvas = w.newDocument(40, 30, true);
        Session* s = canvas->session();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 40, 30}, {200, 40, 40, 255});
        s->commit(QStringLiteral("Remplir"));
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        s->combineSelection(img::Mask::rect(40, 30, {0, 0, 10, 30}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        w.command(QStringLiteral("image.adjustments.invert"))->trigger();
        s->deselect();
        const auto red = [&](int x, int y) { return int(mergedAt(s->doc(), x, y).r); };
        QCOMPARE(red(5, 15), 55);
        QCOMPARE(red(15, 15), 200);
        QVERIFY(canvas->beginTransform());
        w.tools().transform.scaleX = 0.5; // depuis le centre : la limite passe de 10 à 15
        emit canvas->transformChanged();
        canvas->commitTransform();
        QCOMPARE(red(12, 15), 55);
        QCOMPARE(red(20, 15), 200);
        s->undo();
        w.command(QStringLiteral("edit.transform.rotate180"))->trigger();
        QCOMPARE(red(35, 15), 55);
        QCOMPARE(red(5, 15), 200);
        s->setUnsaved(false);
    }

    // Convertir en calques garde les pixels que montrait l'objet, et le masque d'un groupe du contenu suit la mise à l'échelle
    void convertToLayersKeepsThePixels()
    {
        for (const R method : {R::Nearest, R::Bicubic, R::BicubicAutomatic, R::BicubicSharper})
            for (const double scale : {0.57, 1.73}) {
                img::Document d = lined();
                img::transformSmartLayer(d.layer(0), about(scale, scale), method);
                const img::Layer before = d.layer(0);
                QCOMPARE(img::convertSmartToLayers(d, 0), 0);
                QVERIFY(!d.layer(0).smart);
                for (const int y : {120, 150, 180})
                    QVERIFY2(farthest(row(d.layer(0), 140, y, 12), row(before, 140, y, 12)) <= 1, qPrintable(QStringLiteral("%1 %2").arg(int(method)).arg(scale)));
                QCOMPARE(img::contentBounds(d.layer(0)), img::contentBounds(before));
            }
        // Un groupe masqué dans le contenu
        img::Document in(40, 40);
        in.addLayer("Fond");
        in.layer(0).pixels.fillRect({0, 0, 40, 40}, {200, 0, 0, 255});
        in.groupLayers(0, 0, "Groupe");
        img::LayerMask half(0);
        half.pixels.fillRect({0, 0, 20, 40}, {255, 255, 255, 255});
        in.layer(1).mask = half;
        img::Document d(80, 80);
        d.restore({img::smartLayerFromDocument(in, "Objet", "Objet", img::homographyOf(img::Affine{2, 0, 0, 2, 0, 0}))}, 0);
        QCOMPARE(int(d.layer(0).pixelAt(30, 40).a), 255);
        QVERIFY(img::convertSmartToLayers(d, 0) >= 0);
        const auto group = std::ranges::find_if(d.layers(), [](const img::Layer& l) { return l.group && l.mask; });
        QVERIFY(group != d.layers().end());
        QVERIFY(maskAt(*group->mask, 34, 40) > 200 && maskAt(*group->mask, 46, 40) < 50);
    }

    // La méthode revient d'un PSD et d'un fichier .imagine, et les Propriétés la nomment
    void smartObjectMethodIsSavedAndNamed()
    {
        for (const R method : {R::Nearest, R::Bilinear, R::Bicubic, R::BicubicSmoother, R::BicubicSharper, R::BicubicAutomatic}) {
            img::Document d = lined();
            img::transformSmartLayer(d.layer(0), about(0.57, 0.57), method);
            std::string error;
            const auto bytes = img::writePsd(d, error);
            img::Document back(1, 1);
            QVERIFY(img::readPsd(bytes, back, error));
            const img::Layer* l = back.activeLayer();
            QVERIFY(l && l->smart);
            QVERIFY(!l->smart->method && l->smart->drawn == method);
            // Relu puis enregistré sans changement
            const auto again = img::writePsd(back, error);
            img::Document second(1, 1);
            QVERIFY(img::readPsd(again, second, error));
            QVERIFY(second.activeLayer()->smart && second.activeLayer()->smart->drawn == method);
            const auto own = img::encodeDocument(d);
            QVERIFY(img::decodeDocument(own.data(), own.size(), second, error));
            QVERIFY(second.activeLayer()->smart->drawn == method);
        }
        MainWindow w;
        w.show();
        Session* s = w.newDocument(60, 40, false)->session();
        s->doc().activeLayer()->pixels.fillRect({10, 10, 20, 20}, {200, 40, 40, 255});
        s->commit(QStringLiteral("Remplir"));
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        s->editLayers([](img::Document& d) { return img::transformSmartLayer(*d.activeLayer(), img::homographyOf(img::Affine{1.5, 0, 0, 1.5, 0, 0}), R::BicubicAutomatic); },
                      QStringLiteral("Échelle"));
        const auto combo = [&] { return w.propertiesPanel()->findChild<QComboBox*>(QStringLiteral("propertiesSmartInterpolation")); };
        QTRY_VERIFY(combo() && combo()->placeholderText() == QStringLiteral("Bicubique automatique"));
        QCOMPARE(combo()->count(), 3);
        s->setUnsaved(false);
    }

    // Les calques d'un TIFF sont suivis de l'incrustation des masques, sans laquelle Photoshop ne lit que l'image fusionnée
    // (PhotoCraft #9095) ; elle revient à l'ouverture
    void tiffLayersCarryTheMaskOverlay()
    {
        for (const bool blue : {false, true}) {
            img::Document d = lined();
            img::transformSmartLayer(d.layer(0), about(0.57, 0.57), R::BicubicSharper);
            if (blue) d.maskOverlayColor = {0, 0, 255}, d.maskOverlayOpacity = 60;
            std::string error;
            std::vector<std::string> notes;
            img::TiffLayers layers;
            QVERIFY(img::tiffLayerData(d, false, false, true, layers, error, notes, {}, false, false, true));
            const std::string all(layers.layers.begin(), layers.layers.end());
            const size_t at = all.find("8BIMLMsk");
            QVERIFY(at != std::string::npos);
            const std::vector<uint8_t> got(layers.layers.begin() + static_cast<std::ptrdiff_t>(at + 8), layers.layers.begin() + static_cast<std::ptrdiff_t>(at + 26));
            QCOMPARE(got, blue ? std::vector<uint8_t>({0, 0, 0, 14, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 0, 0, 0, 60, 128, 0})
                               : std::vector<uint8_t>({0, 0, 0, 14, 0, 0, 0xff, 0xff, 0, 0, 0, 0, 0, 0, 0, 50, 128, 0}));
            for (const bool intel : {false, true}) {
                if (intel) QVERIFY(img::setTiffLayerByteOrder(layers, false));
                img::Document flat(400, 300);
                flat.addLayer("Fond");
                QVERIFY(img::restoreTiffLayers(layers, flat, notes, {}));
                QCOMPARE(flat.maskOverlayColor, (blue ? std::array<uint8_t, 3>{0, 0, 255} : std::array<uint8_t, 3>{255, 0, 0}));
                QCOMPARE(int(flat.maskOverlayOpacity), blue ? 60 : 50);
                QVERIFY(flat.activeLayer()->smart && flat.activeLayer()->smart->drawn == R::BicubicSharper);
            }
        }
    }

    // Un objet dynamique ou un texte lu d'un PSD puis pixellisé s'enregistre en pixels (PhotoCraft #4034)
    void rasterizedPsdLayerStaysPixels()
    {
        MainWindow w;
        w.show();
        for (const bool smart : {true, false}) {
            img::Document d = smart ? lined() : img::Document(400, 300);
            if (!smart) {
                img::TextContent t;
                t.text = "Mot";
                t.size = 40;
                t.m = {1, 0, 0, 1, 60, 150};
                img::Layer l;
                l.name = "Mot";
                l.text = std::make_shared<const img::TextContent>(t);
                renderTextLayer(l);
                d.restore({l}, 0);
            }
            std::string error;
            Session* s = w.newDocument(400, 300, false)->session();
            QVERIFY(img::readPsd(img::writePsd(d, error), s->doc(), error));
            s->commit(QStringLiteral("Lu"));
            QVERIFY(smart ? bool(s->doc().activeLayer()->smart) : bool(s->doc().activeLayer()->text));
            // Intact, il reste modifiable
            img::Document back(1, 1);
            QVERIFY(img::readPsd(img::writePsd(s->doc(), error), back, error));
            QVERIFY(smart ? bool(back.activeLayer()->smart) : bool(back.activeLayer()->text));
            w.command(QStringLiteral("layer.rasterize.layer"))->trigger();
            QVERIFY(!s->doc().activeLayer()->smart && !s->doc().activeLayer()->text);
            const auto own = img::encodeDocument(s->doc());
            img::Document saved(1, 1);
            QVERIFY(img::decodeDocument(own.data(), own.size(), saved, error));
            for (const img::Document* from : {static_cast<const img::Document*>(&s->doc()), static_cast<const img::Document*>(&saved)}) {
                QVERIFY(img::readPsd(img::writePsd(*from, error), back, error));
                QVERIFY(!back.activeLayer()->smart && !back.activeLayer()->text);
                QCOMPARE(img::contentBounds(*back.activeLayer()), img::contentBounds(*s->doc().activeLayer()));
            }
            s->setUnsaved(false);
        }
    }

    // Tout faire apparaître déplace la sélection avec l'image (PhotoCraft #30426)
    void revealAllKeepsTheSelection()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(40, 30, false)->session();
        s->doc().activeLayer()->pixels.fillRect({-10, -5, 60, 40}, {200, 40, 40, 255});
        s->commit(QStringLiteral("Remplir"));
        s->combineSelection(img::Mask::rect(40, 30, {5, 6, 10, 8}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        w.command(QStringLiteral("image.revealAll"))->trigger();
        QCOMPARE(s->doc().width(), 60);
        QCOMPARE(s->doc().height(), 40);
        QVERIFY(s->doc().hasSelection());
        QCOMPARE(s->doc().selection().bounds(), (img::Rect{15, 11, 10, 8}));
        s->setUnsaved(false);
    }

    // Un objet dynamique aux pixels verrouillés ne prend pas de nouveau filtre ni de réglage (PhotoCraft #5655)
    void pixelLockRefusesANewSmartFilter()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(60, 40, false)->session();
        s->doc().activeLayer()->pixels.fillRect({10, 10, 20, 20}, {200, 40, 40, 255});
        s->commit(QStringLiteral("Remplir"));
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        const char* ids[] = {"filter.blur.average", "filter.stylize.solarize", "image.adjustments.invert", "image.adjustments.hueSaturation"};
        for (const char* id : ids) QVERIFY2(w.command(QLatin1String(id))->isEnabled(), id);
        w.command(QStringLiteral("filter.stylize.solarize"))->trigger();
        QCOMPARE(s->doc().activeLayer()->smart->filters.size(), size_t(1));
        for (const int lock : {int(img::LockPixels), int(img::LockAll)}) {
            s->doc().activeLayer()->locks = static_cast<uint8_t>(lock);
            s->commit(QStringLiteral("Verrou"));
            for (const char* id : ids) QVERIFY2(!w.command(QLatin1String(id))->isEnabled(), id);
            QVERIFY(!s->takesSmartFilter());
            QCOMPARE(s->smartFilterTarget(), lock == img::LockPixels); // le filtre en place se modifie encore
            QVERIFY(!w.command(QStringLiteral("filter.lastFilter"))->isEnabled());
            QCOMPARE(s->doc().activeLayer()->smart->filters.size(), size_t(1));
        }
        s->setUnsaved(false);
    }

    // Un texte de PSD enregistré sans pixels se dessine à l'ouverture (PhotoCraft #1406)
    void psdTextWithoutPixelsIsDrawn()
    {
        QTemporaryDir dir;
        img::Document d(300, 200);
        img::TextContent t;
        t.text = "Mot";
        t.size = 40;
        t.m = {1, 0, 0, 1, 60, 100};
        img::Layer l;
        l.name = "Mot";
        l.text = std::make_shared<const img::TextContent>(t);
        d.restore({l}, 0);
        std::string error;
        const auto bytes = img::writePsd(d, error);
        const QString path = dir.filePath(QStringLiteral("texte.psd"));
        QVERIFY(writeFile(path, QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()))));
        MainWindow w;
        w.show();
        QVERIFY(w.openFile(path));
        Session* s = w.currentCanvas()->session();
        const img::Layer& r = *s->doc().activeLayer();
        QVERIFY(r.text);
        const img::Rect b = img::contentBounds(r);
        QVERIFY2(b.w > 20 && b.h > 10 && b.x >= 55 && b.x < 80, qPrintable(QStringLiteral("%1 %2 %3").arg(b.x).arg(b.w).arg(b.h)));
        QVERIFY(!s->isModified());
    }

    // Gomme en Bitmap : un disque net, du blanc ou rien, selon l'opacité, à tout flux et à toute dureté (PhotoCraft #17703)
    void bitmapEraserIsASwitch()
    {
        MainWindow w;
        w.resize(1000, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true);
        Session* s = canvas->session();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 100, 100}, {0, 0, 0, 255});
        img::convertToBitmap(s->doc(), img::BitmapScreen{}, "Fond");
        s->commit(QStringLiteral("Bitmap"));
        w.setTool(Tool::Eraser);
        w.tools().background = Qt::white;
        img::BrushSettings& e = w.tools().eraser;
        const auto drag = [&](float opacity, float flow) {
            e = img::BrushSettings{};
            e.size = 20;
            e.hardness = 0;
            e.smoothing.amount = 0; // son retard dépend du temps entre les points
            e.pressureSize = false;
            e.opacity = opacity;
            e.flow = flow;
            QTest::mousePress(canvas, Qt::LeftButton, {}, canvas->fromDoc({30, 50}).toPoint());
            QTest::mouseMove(canvas, canvas->fromDoc({50, 50}).toPoint());
            QTest::mouseMove(canvas, canvas->fromDoc({70, 50}).toPoint());
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->fromDoc({70, 50}).toPoint());
            int white = 0;
            for (int y = 0; y < 100; ++y) {
                const int v = mergedAt(s->doc(), 50, y).r;
                if (v != 0 && v != 255) return -1;
                white += v == 255;
            }
            return white;
        };
        QCOMPARE(drag(0.4f, 1), 0);
        const int wide = drag(0.6f, 0.01f);
        QVERIFY2(wide >= 19 && wide <= 21, qPrintable(QString::number(wide)));
        s->setUnsaved(false);
    }

    // Un réglage que nous ne savons pas lire porte un triangle d'alerte qui le dit (PhotoCraft #6541)
    void unreadAdjustmentCarriesAWarning()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(60, 40, true)->session();
        img::Layer l;
        l.name = "Mystère";
        auto data = std::make_shared<img::psd::LayerData>();
        data->blocks = {{"8BIM", "xyzw", img::psd::share({1, 2, 3, 4})}};
        data->frozen = true;
        data->revision = l.pixels.revision();
        l.psd = data;
        s->doc().restore({s->doc().layer(0), l}, 1);
        s->commit(QStringLiteral("Lu"));
        const auto bytes = img::encodeDocument(s->doc());
        img::Document back(1, 1);
        std::string error;
        QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), back, error));
        QCOMPARE(img::psd::keptAdjustment(back.layer(1)), std::string("xyzw"));
        QCOMPARE(img::psd::keptAdjustment(back.layer(0)), std::string());
        const auto said = [&] {
            int n = 0;
            for (const auto* list : w.findChildren<QListWidget*>())
                for (int i = 0; i < list->count(); ++i) n += list->item(i)->toolTip() == QStringLiteral("Sans effet : ce réglage (xyzw) est gardé tel qu'il a été lu.");
            return n;
        };
        QTRY_COMPARE(said(), 1);
        // Peint, c'est un calque de pixels
        s->doc().layer(1).pixels.fillRect({5, 5, 10, 10}, {200, 40, 40, 255});
        s->commit(QStringLiteral("Peint"));
        QTRY_COMPARE(said(), 0);
        s->setUnsaved(false);
    }

    // Un dégradé montré avec les pixels de Photoshop se redessine quand le masque qui le cadre est transformé (PhotoCraft #6808)
    void transformedFillDropsItsStoredPixels()
    {
        MainWindow w;
        w.show();
        CanvasWidget* canvas = w.newDocument(60, 40, false);
        Session* s = canvas->session();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 40, 40}, {0, 0, 200, 255});
        s->commit(QStringLiteral("Remplir"));
        img::FillContent f;
        f.kind = img::FillContent::Kind::Gradient;
        s->combineSelection(img::Mask::rect(60, 40, {0, 0, 20, 40}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        s->newFillLayer(f, QStringLiteral("Dégradé"), QStringLiteral("Dégradé"));
        s->deselect();
        img::Layer& l = *s->doc().activeLayer();
        QVERIFY(l.mask && l.fill);
        img::Plane p;
        p.pixels.fillRect({0, 0, 60, 40}, {0, 200, 0, 255});
        l.fillRendering = std::make_shared<const img::Layer::FillRendering>(img::Layer::FillRendering{l.fill, p});
        s->commit(QStringLiteral("Rendu"));
        QVERIFY(l.showsFillRendering());
        // Un remplissage seul n'a pas de boîte : il se transforme avec d'autres calques
        s->selectAllLayers();
        w.command(QStringLiteral("layer.groupLayers"))->trigger();
        QVERIFY(s->doc().activeLayer()->group);
        QVERIFY(canvas->beginTransform());
        // En perspective : une échelle l'enlevait déjà
        TransformState& t = w.tools().transform;
        t.makeQuad();
        (*t.quad)[0] += QPointF(4, 0);
        (*t.quad)[1] -= QPointF(4, 0);
        emit canvas->transformChanged();
        canvas->commitTransform();
        QVERIFY(!s->doc().layer(1).showsFillRendering());
        const auto shown = mergedAt(s->doc(), 12, 25);
        QVERIFY(shown.a > 0 && shown.r == shown.g && shown.g == shown.b); // le dégradé noir et blanc
        s->undo();
        QVERIFY(s->doc().layer(1).showsFillRendering());
        s->setUnsaved(false);
    }

    // Un objet dynamique et ses masques, seul ou avec un dégradé, transformés à part ou tout de suite : le même document
    void smartObjectMasksAreTheSameApart_data()
    {
        QTest::addColumn<QByteArray>("how");
        QTest::addColumn<bool>("several");
        for (const char* how : {"echelle", "perspective", "grille"})
            for (const bool several : {false, true})
                if (!several || how != QByteArray("grille")) // la Déformation ne prend qu'un calque
                    QTest::newRow(QByteArray(how) + (several ? " a plusieurs" : " seul")) << QByteArray(how) << several;
    }
    void smartObjectMasksAreTheSameApart()
    {
        QFETCH(QByteArray, how);
        QFETCH(bool, several);
        const auto clean = qScopeGuard([wait = Session::wholeWaitMs] { Session::wholeWaitMs = wait; });
        MainWindow w;
        w.show();
        CanvasWidget* canvas = w.newDocument(900, 700, false); // assez grand pour un calcul à part
        Session* s = canvas->session();
        w.tools().imageInterpolation = R::BicubicSharper;
        s->editLayers([](img::Document& d) {
            const img::Document made = lined();
            img::Layer l = made.layer(0), fill;
            maskAll(l, {100, 75, 200, 150});
            fill.name = "Dégradé", fill.uid = l.uid + 1;
            img::FillContent f;
            f.kind = img::FillContent::Kind::Gradient;
            fill.fill = std::make_shared<const img::FillContent>(f);
            fill.mask = *l.mask;
            img::Plane p;
            p.pixels.fillRect({0, 0, 900, 700}, {0, 200, 0, 255});
            fill.fillRendering = std::make_shared<const img::Layer::FillRendering>(img::Layer::FillRendering{fill.fill, p});
            d.restore({fill, l}, 1);
            return true;
        }, QStringLiteral("Objet"));
        QVERIFY(s->doc().layer(0).showsFillRendering() && s->doc().layer(1).smart);
        if (several) s->setLayerSelection({0, 1}, 1);
        TransformState& t = w.tools().transform;
        const auto bend = [&] {
            w.command(QLatin1String(how == "grille" ? "edit.transform.warp" : how == "perspective" ? "edit.transform.perspective" : "edit.transform.scale"))->trigger();
            if (!canvas->isTransforming()) return false;
            if (how == "echelle") t.scaleX = 0.573, t.scaleY = 0.731;
            else if (how == "perspective") t.makeQuad(), (*t.quad)[0] += QPointF(30, 0), (*t.quad)[1] -= QPointF(30, 0);
            else t.warp->style = img::WarpStyle::Arc, t.warp->bend = 25, emit canvas->transformChanged();
            return canvas->applyTransform();
        };
        const auto start = img::encodeDocument(s->doc());
        Session::wholeWaitMs = 60000;
        QVERIFY(bend());
        QVERIFY(!s->isLate());
        const auto wanted = img::encodeDocument(s->doc());
        QVERIFY(wanted != start);
        QCOMPARE(s->doc().layer(0).showsFillRendering(), !several);
        if (how == "echelle") {
            QVERIFY(s->doc().layer(1).smart->drawn == R::BicubicSharper);
            QVERIFY(masksOnTheObject(s->doc().layer(1)));
        }
        s->undo();
        QVERIFY(img::encodeDocument(s->doc()) == start);
        Session::wholeWaitMs = 0;
        QVERIFY(bend());
        QVERIFY(s->isLate());
        QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
        QVERIFY(img::encodeDocument(s->doc()) == wanted);
        s->setUnsaved(false);
    }

    // Réinitialiser les transformations ramène aussi les masques de l'objet
    void resetTransformMovesTheMasksBack()
    {
        img::Layer l = lined().layer(0);
        maskAll(l, {100, 75, 200, 150});
        img::transformSmartLayer(l, img::homographyOf(img::Affine{0.5, 0, 0, 0.5, 0, 0.5}), R::Bicubic);
        QVERIFY(masksOnTheObject(l));
        QVERIFY(img::resetSmartTransform(l));
        QCOMPARE(img::contentBounds(l).w, 200);
        QVERIFY(masksOnTheObject(l));
    }
};

static const UiTestsIn<UiTest437Calques> registered;
#include "test_437_calques.moc"
